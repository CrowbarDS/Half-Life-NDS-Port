#pragma once

// The front end's pictures -- PROFILE's figure, the lobby's map card --
// written to video memory in the vertical blank, not as they are made.
//
// Making a texture or a palette writes video memory at once, and the bank it
// writes is the CPU's for that time: what the 3D engine draws from the bank
// meanwhile comes out wrong (the menus' background, the title, the figure),
// a frame of small flaws. Here a texture is given its memory with nothing
// written (NEA_TextureSetPlainDeferred), a palette memory of its own
// (NEA_PaletteRegionReserve); what goes in them is copied, and VramWriter
// writes it in the blanks. What was made is drawn once done() says it is there.
//
// Textures that are not 4x4 only (a 4x4 one is made as before), and only in
// the menus: a map's own are TextureStream's. (A DS sent the game makes them
// at once, as before: its program has not the room.)

#include <cstdint>

#include <NEAMain.h>

namespace hlrt::lobbyVram
{
    /// While one of these lives, TextureCache::create makes a 256-colour or
    /// A3I5 texture this way (its palette too).
    class InBlank
    {
    public:
        InBlank();
        ~InBlank();
        InBlank(const InBlank &) = delete;
        InBlank &operator=(const InBlank &) = delete;
    };
    bool inBlank();

    /// `bytes` of texels into a new texture of `material` (nothing drawn from
    /// it until done). False, with nothing taken, if there is no room.
    bool texture(NEA_Material *material, NEA_TextureFormat format, int width, int height, NEA_TextureFlags flags,
                 const void *texels, std::uint32_t bytes);
    /// `count` colours into a palette of its own. False if there is no room
    /// (the palette is then let go of with paletteDelete, as it would be).
    bool palette(NEA_Palette *palette, const void *colours, int count, NEA_TextureFormat format);
    /// New colours for one made by palette() (as many, and as it was made):
    /// false if it is not one.
    bool recolour(NEA_Palette *palette, const void *colours, int count, NEA_TextureFormat format);
    /// A texture and its palette (texels, then colours): by the two above if
    /// `blank`, else at once, as NEA makes them.
    bool make(NEA_Material *material, NEA_Palette *palette, NEA_TextureFormat format, int width, int height,
              NEA_TextureFlags flags, const void *texels, std::uint32_t bytes, const void *colours, int count,
              bool blank);
    /// The last of those queued: done once VramWriter::done says so.
    std::uint32_t last();
    bool done(std::uint32_t ticket);

    /// Before anything made here is let go: what is still to be written to it
    /// written (a few blanks at most), so that no write lands on memory given
    /// to something else.
    void settle();
    /// A palette let go of: its own memory too, if it was made here.
    void paletteDelete(NEA_Palette *palette);
} // namespace hlrt::lobbyVram
