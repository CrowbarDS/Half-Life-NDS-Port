#pragma once

// A model's skin atlas laid out other ways than the cook used to lay it out
// (rows of textures at fixed steps of scale), and each way measured: the atlas
// packing study (tests/atlas_study.cpp). Nothing here is cooked: what earned
// its place (MaxRects with rotation, the scale found finely) is in
// ModelAtlas.hpp, done again in integers.
//
// Every way but `shelves` keeps what a skin with two copies needs: the layout
// is chosen once at the larger size, and the smaller copy is the larger one
// halved, texel for texel, so the same texture coordinates serve both (halved
// by the texture matrix). For that, every rectangle starts on 8 texels and is
// a whole number of 8 across, border included, so that both copies are in
// whole 4 x 4 blocks of the compression: no block holds two textures, and the
// border (2 texels, 1 in the half copy) is only for a coordinate that lands a
// hair outside.
//
// What is measured is what the player sees: the texels of the game's own
// textures that a triangle's texture coordinates reach ("seen"), each shown
// as the console shows it, the nearest texel of the atlas, encoded.

#include <cstdint>
#include <string>
#include <vector>

#include "hlds/MdlFile.hpp"
#include "hlds/TextureImage.hpp"

namespace hlds
{
    struct AtlasStudyTexture
    {
        int width = 0;
        int height = 0;
        bool flat = false; ///< one colour (none since chrome is a picture of its own in the skin)
        RgbaImage picture; ///< brightened, as the cook sees it
        /// For each texel: whether a triangle's texture coordinates reach it.
        std::vector<std::uint8_t> seen;
        /// For each texel: how much it is seen. The area of the model it is
        /// spread over (in square units of the model standing, per texel),
        /// four times as much on the head, a half more facing forward.
        std::vector<float> weight;
        int seenTexels = 0;
        int seenX0 = 0, seenY0 = 0, seenX1 = 0, seenY1 = 0; ///< the seen texels' box (ends excluded)
        double importance = 0; ///< the weighted area of the model it is on, square units
        double area = 0;       ///< ... not weighed: square units of the model standing
        double headArea = 0;   ///< ... of that, on the head (a triangle of two corners there or more)
        /// The same picture as an earlier texture's, or that one mirrored:
        /// that one's index, and how (1: in x, 2: in y, 3: both). -1: none.
        int sameAs = -1;
        int flip = 0;
    };

    struct AtlasStudyModel
    {
        std::string name;
        std::vector<AtlasStudyTexture> textures;
    };

    /// What the study needs of `mdl`: its textures, which texels of each its
    /// meshes reach (every body part's every sub-model, every skin family's
    /// textures), and how much.
    AtlasStudyModel atlasStudyModel(const MdlFile &mdl);

    enum class AtlasPacker
    {
        Shelf,    ///< the cook's until the study: rows, tallest first
        MaxRects, ///< free rectangles, the best short side fit
        Skyline,  ///< the lowest place along a skyline
    };

    /// One way of laying the atlas out.
    struct AtlasWay
    {
        const char *name = "shelves";
        int border = 2; ///< texels of a texture's own edge round it
        int align = 4;  ///< where a rectangle may start, and what its size is a whole number of
        AtlasPacker packer = AtlasPacker::Shelf;
        bool rotate = false;     ///< a texture may lie on its side
        bool crop = false;       ///< only the box of the seen texels is kept
        /// Each texture scaled for how much it is seen: as many atlas texels
        /// for a square unit of the model (weighed: AtlasStudyTexture::weight)
        /// as every other, none larger than the game's.
        bool importance = false;
        bool fineScale = false;  ///< the scale found by halving the gap, not from steps
        bool merge = false;      ///< a texture the same as another, or its mirror, is not kept twice
    };

    /// The cook's way until the study, and the way every other starts from.
    AtlasWay atlasShelves();
    AtlasWay atlasBase();

    struct AtlasPlace
    {
        bool placed = false;
        int x = 0, y = 0, w = 0, h = 0;    ///< the texels in the atlas (border not counted)
        int sx = 0, sy = 0, sw = 0, sh = 0; ///< what of the texture they hold
        bool rotated = false;               ///< the texture's x down the atlas's y
    };

    struct AtlasLayout
    {
        int width = 0;
        int height = 0;
        double scale = 0; ///< the one every texture had (by importance: the least seen one's, which may be over 1)
        std::vector<AtlasPlace> places;
        bool ok() const { return width > 0; }
    };

    /// As the cook picks: the smallest atlas holding the textures at three
    /// quarters or better, else the largest of at most `mostTexels` at
    /// whatever scale fits.
    AtlasLayout atlasLayout(const AtlasStudyModel &model, const AtlasWay &way, int mostTexels);
    /// At `width` x `height`: the largest scale that fits (not ok if none).
    AtlasLayout atlasLayoutAt(const AtlasStudyModel &model, const AtlasWay &way, int width, int height);

    /// The atlas's picture, borders included.
    RgbaImage atlasPicture(const AtlasStudyModel &model, const AtlasWay &way, const AtlasLayout &layout);
    /// Half as wide and high: each texel the average of four.
    RgbaImage halveImage(const RgbaImage &image);

    struct AtlasScore
    {
        double error = 0;   ///< squared error over r, g, b, the seen texels'
        double samples = 0; ///< seen texels times three
        double weightedError = 0;
        double weightedSamples = 0;
        double psnr() const;
        double weightedPsnr() const;
        void add(const AtlasScore &other);
    };

    /// The seen texels as `shown` (the atlas as the console has it; `shrink`
    /// 1, or 2 for the half copy) shows them, against the game's.
    AtlasScore atlasScore(const AtlasStudyModel &model, const AtlasLayout &layout, const RgbaImage &shown,
                          int shrink);

    /// How many of the game's seen texels the atlas keeps: each seen texel
    /// counts what share of a texel of the atlas it has, one at most.
    double atlasKept(const AtlasStudyModel &model, const AtlasLayout &layout);
    /// The atlas's texels that hold a texture (borders not counted).
    double atlasUsed(const AtlasLayout &layout);
    /// ... of those, the ones holding texels no triangle reaches.
    double atlasUnseen(const AtlasStudyModel &model, const AtlasLayout &layout);
} // namespace hlds
