#include "global_header.hpp"

#include "render/LobbyVram.hpp"

#include <nds.h>

#include <cstdlib>
#include <cstring>

#include "Global.hpp"
#include "HlFullGuest.hpp"
#include "Overlay.hpp"
#include "data/VramWriter.hpp"

// The work: the front end's, in its overlay (the program's gates below); in
// the child a DSi's (HL_FULL_CODE), a DS sent the game making its pictures
// at once, as before -- it has not the room for more code.
#ifdef HLDS_CHILD
#define HL_LOBBY_CODE HL_FULL_CODE
#else
#define HL_LOBBY_CODE HL_OVL_CODE(front)
#endif

namespace hlrt::lobbyVram
{
    namespace
    {
        int depth = 0;
        std::uint32_t lastTicket = 0;

        // The copies being written, each let go once its last piece is.
        struct Copy
        {
            std::uint32_t ticket;
            void *block;
        };
        constexpr int kCopies = 8;
        HL_FULL_BSS Copy copies[kCopies];

        // The palettes given memory of their own here.
        struct Own
        {
            NEA_Palette *palette;
            NEA_PaletteRegion region;
            int bytes;
        };
        constexpr int kOwn = 6;
        HL_FULL_BSS Own owned[kOwn];

        HL_FULL_CODE void letGoDone()
        {
            for (Copy &copy : copies)
            {
                if (copy.block != nullptr && vramWriter.done(copy.ticket))
                {
                    std::free(copy.block);
                    copy.block = nullptr;
                }
            }
        }

        HL_FULL_CODE Own *ownOf(NEA_Palette *palette)
        {
            for (Own &own : owned)
            {
                if (palette != nullptr && own.palette == palette)
                    return &own;
            }
            return nullptr;
        }

        /// `bytes` of `from`, copied, queued for `to`: false if there is no
        /// room for it (in the queue, or for its copy).
        HL_LOBBY_CODE bool queue(void *to, const void *from, std::uint32_t bytes)
        {
            letGoDone();
            Copy *free = nullptr;
            for (Copy &copy : copies)
                free = copy.block == nullptr ? &copy : free;
            if (free == nullptr)
            {
                settle();
                free = &copies[0];
            }
            void *block = std::malloc(bytes);
            if (block == nullptr)
                return false;
            std::memcpy(block, from, bytes);
            const std::uint32_t ticket = vramWriter.write(to, block, bytes);
            if (ticket == 0)
            {
                std::free(block);
                return false;
            }
            *free = Copy{ticket, block};
            lastTicket = ticket;
            return true;
        }

        HL_LOBBY_CODE bool textureBody(NEA_Material *material, NEA_TextureFormat format, int width, int height,
                                       NEA_TextureFlags flags, const void *texels, std::uint32_t bytes)
        {
            // Its memory, and none of it written: then where that is (the
            // texture memory's banks are A to C, one after the other, in the
            // menus: BankD).
            NEA_TextureSetPlainDeferred(true);
            const bool made = NEA_MaterialTexLoad(material, format, width, height, flags, texels) == 1;
            NEA_TextureSetPlainDeferred(false);
            const std::uint32_t param = made ? NEA_MaterialGetTexParam(material) : 0;
            if (param == 0)
                return false;
            auto *at = reinterpret_cast<void *>(0x06800000u + ((param & 0xFFFFu) << 3));
            return queue(at, texels, (bytes + 3u) & ~3u);
        }

        HL_LOBBY_CODE bool paletteBody(NEA_Palette *palette, const void *colours, int count, NEA_TextureFormat format)
        {
            Own *own = nullptr;
            for (Own &one : owned)
                own = one.palette == nullptr ? &one : own;
            const int bytes = count * 2;
            if (own == nullptr)
                return false;
            NEA_PaletteRegion region{};
            if (NEA_PaletteRegionReserve(bytes, &region) < bytes ||
                (reinterpret_cast<std::uintptr_t>(region.base) & 15) != 0 ||
                NEA_PaletteBindFixed(palette, region.base, static_cast<u16>(count), format) != 1)
            {
                if (region.base != nullptr)
                    NEA_PaletteRegionRelease(&region);
                return false;
            }
            // (Its memory is given back with it, by paletteDelete -- after it,
            // not before: the caller's to do if this fails as well.)
            *own = Own{palette, region, bytes};
            return queue(region.base, colours, static_cast<std::uint32_t>((bytes + 3) & ~3));
        }

        HL_LOBBY_CODE bool recolourBody(NEA_Palette *palette, const void *colours)
        {
            Own *own = ownOf(palette);
            return own != nullptr &&
                   queue(own->region.base, colours, static_cast<std::uint32_t>((own->bytes + 3) & ~3));
        }
    } // namespace

    InBlank::InBlank() { ++depth; }
    InBlank::~InBlank() { --depth; }
    bool inBlank() { return depth > 0; }

    HL_OVL_GATED bool texture(NEA_Material *material, NEA_TextureFormat format, int width, int height,
                              NEA_TextureFlags flags, const void *texels, std::uint32_t bytes)
    {
        if (!hldata::fullGuest())
            return NEA_MaterialTexLoad(material, format, width, height, flags, texels) == 1;
        HL_OVL_GATE(Front);
        return textureBody(material, format, width, height, flags, texels, bytes);
    }

    HL_OVL_GATED bool palette(NEA_Palette *palette, const void *colours, int count, NEA_TextureFormat format)
    {
        if (!hldata::fullGuest())
            return NEA_PaletteLoad(palette, colours, static_cast<u16>(count), format) == 1;
        HL_OVL_GATE(Front);
        return paletteBody(palette, colours, count, format);
    }

    HL_OVL_GATED bool recolour(NEA_Palette *palette, const void *colours, int count, NEA_TextureFormat format)
    {
        if (!hldata::fullGuest())
            return NEA_PaletteLoad(palette, colours, static_cast<u16>(count), format) == 1;
        HL_OVL_GATE(Front);
        return recolourBody(palette, colours);
    }

    std::uint32_t last() { return lastTicket; }
    bool done(std::uint32_t ticket) { return vramWriter.done(ticket); }

    bool make(NEA_Material *material, NEA_Palette *palette, NEA_TextureFormat format, int width, int height,
              NEA_TextureFlags flags, const void *texels, std::uint32_t bytes, const void *colours, int count,
              bool blank)
    {
        if (blank)
            return texture(material, format, width, height, flags, texels, bytes) &&
                   lobbyVram::palette(palette, colours, count, format);
        return NEA_MaterialTexLoad(material, format, width, height, flags, texels) == 1 &&
               NEA_PaletteLoad(palette, colours, static_cast<u16>(count), format) == 1;
    }

    namespace
    {
        // (A DSi's: a DS sent the game has made nothing here.)
        HL_FULL_CODE void settleBody()
        {
            for (int n = 0; n < 8 && !vramWriter.done(lastTicket); ++n)
                Global::waitVBlank();
            letGoDone();
        }
        HL_FULL_CODE void paletteDeleteBody(NEA_Palette *palette)
        {
            Own *own = ownOf(palette);
            if (own != nullptr)
                settleBody();
            NEA_PaletteDelete(palette);
            if (own != nullptr)
            {
                NEA_PaletteRegionRelease(&own->region);
                *own = Own();
            }
        }
    } // namespace

    void settle()
    {
        if (hldata::fullGuest())
            settleBody();
    }

    void paletteDelete(NEA_Palette *palette)
    {
        if (palette == nullptr)
            return;
        if (hldata::fullGuest())
        {
            paletteDeleteBody(palette);
            return;
        }
        NEA_PaletteDelete(palette);
    }
} // namespace hlrt::lobbyVram
