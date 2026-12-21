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
#include <utility>
#include <vector>

#include "hlds/MdlFile.hpp"
#include "hlds/TextureImage.hpp"

namespace hlds
{
    /// Where a texture is in the atlas.
    struct AtlasRect
    {
        int x = 0, y = 0, w = 4, h = 4; ///< its texels in the atlas (border not counted)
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

    /// What one texture of a model covers, for the density share: the texels
    /// its triangles reach (each once), and the area of the model they lie
    /// on -- twice it, in 256ths of a square unit, of the triangles whose
    /// corners are all on one bone (what a pose does not stretch). Integers,
    /// as everything here.
    struct AtlasDensity
    {
        std::uint64_t seen = 0;
        std::uint64_t area2 = 0;
    };

    /// A skin laid out for a map (the other buildModelAtlas).
    struct AtlasChoice
    {
        /// The textures it holds (null: all). The rest have no place: their
        /// rects are left as they are made.
        const std::vector<bool> *used = nullptr;
        /// Each texture's, for the density share (null: the one scale): each
        /// texture as many texels to a unit of the model as the next, those
        /// `onHead` marks twice as many -- where that gives the body more
        /// than the one scale does (the area-weighted texels a unit of the
        /// textures not on the head), and otherwise the one scale.
        const std::vector<AtlasDensity> *density = nullptr;
        /// Sizes between two powers of two too, where the textures do not
        /// fit at three quarters (128 x 96, 256 x 96, 256 x 192: the
        /// hardware is told the next power of two up, and the rows past
        /// them are not in video memory).
        bool between = false;
        /// This size and no other (0: chosen as for all).
        int width = 0, height = 0;
    };
    /// As the first, for a map: `scale` is the one scale's, or the density
    /// share's level (texels a unit, in 1024ths) negated.
    void buildModelAtlas(const std::vector<MdlTexture> &textures, RgbaImage &atlas, std::vector<AtlasRect> &rects,
                         int mostTexels, int *scale, const std::vector<bool> *onHead, const AtlasChoice &choice);

    /// The sizes a skin may be, fewest texels first, as `between` allows:
    /// what a map short of video memory steps down through.
    std::vector<std::pair<int, int>> modelAtlasSizes(bool between);

    /// The integer square root: the largest r with r * r <= v.
    std::uint64_t atlasRoot(std::uint64_t v);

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
