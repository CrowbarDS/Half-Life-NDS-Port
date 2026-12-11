#pragma once

// A model's skin: all its textures in one picture, the atlas (ModelCook).
//
// The textures are packed by free rectangles, each one lying on its side if
// that fits it better, all at the one scale that fills the atlas best: the
// atlas packing study (tests/atlas_study.cpp, AtlasStudy.hpp) measured that
// keeping about a third more of what is seen than rows of textures at a few
// fixed scales did.
//
// Every rectangle starts on 8 texels and is a whole number of 8 across, its
// border included, so the atlas and the atlas halved are both in whole 4 x 4
// blocks of the compression: no block holds two textures. The border, 2
// texels of the texture's own edge, is only for a coordinate that lands a hair
// outside.
//
// THE SAME BYTES ON EVERY MACHINE. Everything here is done in integers: the
// scale (kAtlasScaleOne is the game's size), the averaging that makes a
// texture smaller, the texture coordinates. Doubles would be rounded
// differently where a compiler fuses a multiply and an add (GCC on arm64, by
// default). Every choice the packer makes has a full order, so nothing
// depends on how a library sorts things that tie. test_atlas holds a
// fingerprint of the result for every machine CI builds on.

#include <cstdint>
#include <vector>

#include "hlds/MdlFile.hpp"
#include "hlds/TextureImage.hpp"

namespace hlds
{
    /// Where a texture is in the atlas.
    struct AtlasRect
    {
        int x = 0, y = 0, w = 4, h = 4; ///< its texels in the atlas (border not counted)
        bool flat = false;              ///< chrome: one colour, every corner at its middle
        /// Lying on its side: the texture's x goes down the atlas, its y
        /// across (w is then its height scaled, h its width).
        bool rotated = false;
    };

    inline constexpr int kAtlasBorder = 2;
    inline constexpr int kAtlasAlign = 8;
    /// The scale, in 1024ths: the game's size.
    inline constexpr int kAtlasScaleOne = 1024;
    /// The smallest atlas that holds the textures at three quarters of their
    /// size or more is chosen (ModelCook.hpp's kAtlasMinScale); none holding
    /// them so, the largest allowed, at whatever scale fits.
    inline constexpr int kAtlasScaleEnough = 768;
    /// Below an eighth, the model has no skin.
    inline constexpr int kAtlasScaleLeast = 128;

    /// All of `textures` in one image of at most `mostTexels` (a power of two
    /// each way, 32 x 32 at least, 256 x 256 at most) -- or more, if only
    /// more holds them at an eighth of their size. Empty if 256 x 256 does
    /// not. `scale`, if given, gets the one used, in 1024ths. The textures
    /// `onHead` marks, if given, are at twice that scale (up to their own
    /// size), and the rest the smaller for it: a face is what a model is
    /// looked at for.
    void buildModelAtlas(const std::vector<MdlTexture> &textures, RgbaImage &atlas, std::vector<AtlasRect> &rects,
                         int mostTexels, int *scale = nullptr, const std::vector<bool> *onHead = nullptr);

    /// A corner's place in the atlas, in sixteenths of a texel (as the
    /// hardware takes it), from its texel (s, t) in a texture of `width` x
    /// `height` in `rect`: half a texel in, as the game samples it.
    void atlasTexCoord(const AtlasRect &rect, int width, int height, int s, int t, std::int16_t &s16,
                       std::int16_t &t16);

    /// `image` made `width` x `height` by area averaging, in integers. Colour
    /// is averaged over the opaque pixels only; a pixel is opaque where half
    /// its area or more was (resample's hard alpha).
    RgbaImage resampleExact(const RgbaImage &image, int width, int height);
} // namespace hlds
