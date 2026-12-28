#pragma once

// The PlayStation 2 disc's pictures, as the PC game's files have them: its
// sprites (.spz) as .spr, its marks as decals.wad, its skies and menus (.psi)
// as .tga; and what its maps' and models' textures are read with.
//
// A picture is 8 bits a texel, with a palette of 256 colours in the console's
// own order: entries 8..15 and 16..23 of every 32 change places. Its colours
// are half as strong as the PC's, 128 being all there is; so is its alpha.
// One whose sides are no power of two is kept at one that is, beside the size
// it is to be shown at. A menu's may be 32 bits a texel instead, its colours
// whole.

#include <array>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace hlds
{
    struct Ps2Picture
    {
        std::string name;
        int width = 0, height = 0;         ///< as kept
        int shownWidth = 0, shownHeight = 0; ///< as the PC has it
        std::vector<std::uint8_t> pixels;  ///< an entry of the palette each
        std::array<std::uint8_t, 768> palette{}; ///< red, green, blue: in the PC's order, and as strong
        std::array<std::uint8_t, 256> alpha{};   ///< 255: solid
    };

    /// The entry of a palette kept on the disc that the PC's entry `i` is.
    inline constexpr int ps2PaletteEntry(int i)
    {
        return (i & 0xE7) | (i & 8) << 1 | (i & 16) >> 1;
    }
    /// A colour (or an alpha) of the disc's, as strong as the PC's.
    inline constexpr std::uint8_t ps2Strength(std::uint8_t c)
    {
        return static_cast<std::uint8_t>(c >= 128 ? 255 : c * 2);
    }

    /// `out`'s palette and alpha, from the 1024 bytes at `clut`. The colours
    /// of a map, a sprite or a picture are kept half as strong as the PC's;
    /// `whole`: a model's, or a map's liquid's, which are the PC's own. (The
    /// alpha is kept half as strong in all.)
    void ps2Palette(const std::uint8_t *clut, Ps2Picture &out, bool whole = false);

    /// Its pixels at the size it is shown at: each the entry nearest to the
    /// colour the kept ones make there. `wraps`: a texture's edges meet.
    /// `masked`: entry 255 is a hole, which no colour is mixed with.
    std::vector<std::uint8_t> ps2Shown(const Ps2Picture &picture, bool wraps, bool masked);

    /// A picture of a texture as a wad and a map have it (a "miptex"): its
    /// heading, four sizes and palette.
    std::vector<std::uint8_t> mipTexture(const std::string &name, int width, int height,
                                         const std::vector<std::uint8_t> &pixels,
                                         const std::array<std::uint8_t, 768> &palette);

    /// A .spz as a .spr. False, and why, if it is not one.
    bool ps2SpriteToSpr(const std::vector<std::uint8_t> &in, std::vector<std::uint8_t> &out, std::string &why);
    /// A mark of the disc's as a wad's texture.
    bool ps2DecalToMip(const std::vector<std::uint8_t> &in, std::string &name, std::vector<std::uint8_t> &out,
                       std::string &why);
    /// A wad of `textures` (a name and a miptex each).
    std::vector<std::uint8_t> wadOf(const std::vector<std::pair<std::string, std::vector<std::uint8_t>>> &textures);

    struct Ps2Image
    {
        int width = 0, height = 0;
        std::vector<std::uint8_t> rgba;
    };
    /// A .psi, whichever of the two kinds.
    bool ps2Image(const std::vector<std::uint8_t> &in, Ps2Image &out, std::string &why);
    /// The disc's one face of letters (.psf: the engine's font, 25 rows high,
    /// its palette the console's) made `rows` high, as a wad's font: its
    /// letters in two tones with a dark edge round each, as the PC's menu
    /// faces are, or (not `edged`) in shades, as its credits' is.
    bool ps2FontLump(const std::vector<std::uint8_t> &in, int rows, bool edged, std::vector<std::uint8_t> &out,
                     std::string &why);
    /// A picture in the middle of a black one, `width` by `height`, as a
    /// wad's picture (the PC's loading screen).
    std::vector<std::uint8_t> pictureLump(const Ps2Image &image, int width, int height);
    /// A piece of it as an uncompressed 24-bit .tga (32-bit with `alpha`).
    std::vector<std::uint8_t> tgaOf(const Ps2Image &image, int x, int y, int width, int height, bool alpha = false);
} // namespace hlds
