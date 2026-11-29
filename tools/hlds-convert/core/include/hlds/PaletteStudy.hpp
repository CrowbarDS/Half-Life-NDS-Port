#pragma once

// What a map's 4x4 palettes would come to as one pool. A measure for the
// report; nothing on the card is made this way.
//
// Each 4x4 block's index word is a palette offset (14 bits, in steps of two
// colours) and a mode (2 bits), counted from the texture's palette base. The
// mode says how many colours the block reads there: two (modes 1 and 3,
// the others made between them), three (mode 0, the fourth is a hole) or
// four (mode 2). Every 4x4 texture of a map could point at one base, each
// block's offset rewritten into one palette. 14 bits reach 32768 colours,
// all of bank E.
//
// The encoder already lays a texture's entries over each other (a block's
// four colours are often another's two and a third's two), so its palette
// is smaller than its distinct entries end to end. The pool therefore keeps
// each palette whole: one the pool holds already (at an even place) is
// pointed into, else it is put on the end, as far over the end as the
// colours there match its start. The distinct entries one by one are
// counted too, to show what the encoder's overlaps are worth.
//
// The pool is built for real -- the palette and every rewritten index --
// and each texture is decoded through it and compared with its own decode,
// so a figure here is one the hardware would draw identically.

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "hlds/TextureEncoder.hpp"

namespace hlds
{
    /// Where a 4x4 texture's palette lives on the console today.
    enum class PaletteClass
    {
        Streamed, ///< in palette memory while the texture is (kTextureStreamed)
        World,    ///< a world texture loaded with the map, for good
        Sky,
        Skin,     ///< a model's skin (weapons' too: their palettes stay)
        Coloured, ///< a skin whose palette is rewritten in play (players' colours): never pooled
        Count
    };

    enum class PoolMode
    {
        Palettes, ///< each palette whole, contained or overlapping the end
        Entries,  ///< each distinct entry once, end to end
        EntriesAndPairs, ///< ... and a pair may be either half of a four already there
    };

    struct PalettePool
    {
        std::vector<std::uint8_t> palette;            ///< RGB555, two bytes a colour
        std::vector<std::vector<std::uint8_t>> index; ///< each texture's index, its offsets into `palette`
        int entries = 0;       ///< blocks' entries read, one a distinct offset of a texture
        int distinct = 0;      ///< ... of them, different in their colours
        bool offsetsFit = true; ///< every rewritten offset within 14 bits
    };

    /// Fails (false) only on a texture that is not well-formed 4x4.
    bool buildPalettePool(const std::vector<const CookedTexture *> &textures, PoolMode mode, PalettePool &pool,
                          std::string &error);

    /// Each texture decoded through the pool, against its own decode.
    bool poolDecodesSame(const std::vector<const CookedTexture *> &textures, const PalettePool &pool,
                         std::string &error);

    struct PaletteFigures
    {
        int textures = 0;
        std::size_t todayBytes = 0;   ///< what the console gives their palettes (each rounded to 4)
        std::size_t poolBytes = 0;    ///< one pool of whole palettes (PoolMode::Palettes)
        std::size_t entryBytes = 0;   ///< one pool entry by entry (PoolMode::EntriesAndPairs)
        int entries = 0, distinct = 0;
        bool offsetsFit = true;
        bool checked = false;  ///< decoded through the pools (only when the offsets fit)
        bool lossless = true;  ///< ... and every texture drew the same
    };

    struct PaletteStudyTexture
    {
        std::string name;
        PaletteClass kind = PaletteClass::World;
        bool ds = true, dsi = true; ///< which console loads it (a DSi may have its own skin)
        CookedTexture texture;
    };

    struct PaletteStudy
    {
        bool done = false;
        PaletteFigures byClass[static_cast<int>(PaletteClass::Count)];
        /// Every pooled 4x4 texture a DS / a DSi has, as one pool.
        PaletteFigures wholeDs, wholeDsi;
        /// Palette memory the converter can tell is taken by something
        /// else: A3I5, A5I3 and 256-colour textures, the sprites' colours,
        /// the lazy weapons' slots, NEA's 512, the players' coloured skins.
        std::size_t otherBytes = 0;
        std::size_t lazyBytes = 0;
        std::string error; ///< a texture the study could not read
    };

    /// `otherTextureBytes`: the map's textures that are not 4x4 (their
    /// palettes); `lazyBytes`: the weapons read when taken up (0 if none).
    PaletteStudy studyPalettes(const std::vector<PaletteStudyTexture> &textures, std::size_t otherTextureBytes,
                               std::size_t lazyBytes);

    inline constexpr std::size_t kPaletteBankBytes = 64 * 1024;

    /// What is left of bank E for the 4x4 textures, as the converter sees it.
    inline std::size_t paletteRoom(const PaletteStudy &study)
    {
        return study.otherBytes < kPaletteBankBytes ? kPaletteBankBytes - study.otherBytes : 0;
    }

    /// The report's line, and a CSV row (and its header) for many maps.
    std::string paletteStudyLine(const PaletteStudy &study);
    std::string paletteStudyCsvHeader();
    std::string paletteStudyCsvRow(const std::string &map, const PaletteStudy &study);
} // namespace hlds
