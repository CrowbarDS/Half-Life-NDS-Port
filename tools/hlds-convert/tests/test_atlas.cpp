// A model's skin atlas (ModelAtlas.hpp), with no game data.
//
//   BRIGHTENING  the written-out table is the game's gamma, worked out again
//   RESAMPLING   the integer area average is the same picture as resample's
//   PLACES       rectangles on 8 texels, whole 8s across, apart, inside
//   COORDINATES  at the game's size every texel of every texture -- upright
//                or on its side -- is reached by its own coordinate; smaller,
//                each lands in its own rectangle
//   FINGERPRINT  the atlas, its rectangles and every coordinate, as one CRC,
//                which must be the same on every machine CI builds on: a
//                card is the same bytes whichever made it

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <set>
#include <vector>

#include "HlLevel.hpp"
#include "hlds/MdlFile.hpp"
#include "hlds/ModelAtlas.hpp"
#include "hlds/ModelCook.hpp"
#include "hlds/TextureImage.hpp"

using namespace hlds;

namespace
{
    int failures = 0;
    void check(bool ok, const char *what)
    {
        if (!ok)
        {
            std::printf("FAIL: %s\n", what);
            ++failures;
        }
    }

    /// The same numbers on every machine.
    struct Lcg
    {
        std::uint32_t state;
        std::uint32_t next()
        {
            state = state * 1664525u + 1013904223u;
            return state >> 8;
        }
    };

    /// Colours that stay apart once brightened: entry i's three channels.
    std::array<std::uint8_t, 768> distinctPalette()
    {
        std::array<std::uint8_t, 768> palette{};
        for (int i = 0; i < 256; ++i)
        {
            palette[static_cast<std::size_t>(i * 3)] = static_cast<std::uint8_t>(i);
            palette[static_cast<std::size_t>(i * 3 + 1)] = static_cast<std::uint8_t>(255 - i);
            palette[static_cast<std::size_t>(i * 3 + 2)] = static_cast<std::uint8_t>((i * 37) & 255);
        }
        return palette;
    }

    MdlTexture texture(int width, int height, std::uint32_t seed, bool chrome = false)
    {
        MdlTexture out;
        out.width = width;
        out.height = height;
        out.flags = chrome ? kMdlTextureChrome : 0;
        out.palette = distinctPalette();
        out.pixels.resize(static_cast<std::size_t>(width) * height);
        Lcg lcg{seed};
        for (std::uint8_t &p : out.pixels)
            p = static_cast<std::uint8_t>(lcg.next());
        return out;
    }

    /// Small enough that every texel is its own palette entry (no more than
    /// 256 texels), to tell each texel from every other in the atlas.
    MdlTexture uniqueTexture(int width, int height, std::uint32_t seed)
    {
        MdlTexture out = texture(width, height, seed);
        Lcg lcg{seed};
        std::vector<int> order(256);
        for (int i = 0; i < 256; ++i)
            order[static_cast<std::size_t>(i)] = i;
        for (int i = 255; i > 0; --i)
            std::swap(order[static_cast<std::size_t>(i)], order[lcg.next() % static_cast<std::uint32_t>(i + 1)]);
        for (std::size_t i = 0; i < out.pixels.size(); ++i)
            out.pixels[i] = static_cast<std::uint8_t>(order[i]);
        return out;
    }

    /// A made-up model's textures: wide, tall, small, square, odd sizes, a
    /// chrome one.
    std::vector<MdlTexture> someTextures()
    {
        return {texture(128, 64, 1), texture(40, 160, 2),  texture(96, 96, 3),   texture(20, 50, 4),
                texture(64, 64, 5, true), texture(200, 24, 6), texture(16, 16, 7), texture(72, 120, 8),
                texture(33, 17, 9),  texture(112, 40, 10)};
    }

    void testBrightening()
    {
        bool same = true;
        for (int v = 0; v < 256; ++v)
        {
            const double exact = 255.0 * std::pow(v / 255.0, kTextureGamma);
            same = same && brightened(static_cast<std::uint8_t>(v)) == static_cast<int>(std::lround(exact));
        }
        check(same, "the brightening table is the game's gamma");
    }

    void testResampling()
    {
        RgbaImage image;
        image.width = 37;
        image.height = 23;
        image.rgba.resize(static_cast<std::size_t>(image.width) * image.height * 4);
        Lcg lcg{42};
        for (std::size_t i = 0; i < image.rgba.size(); ++i)
            image.rgba[i] = (i & 3) == 3 ? 255 : static_cast<std::uint8_t>(lcg.next());
        check(resampleExact(image, 37, 23).rgba == image.rgba, "the same size is the same picture");
        // Against the double average: within one step everywhere.
        int worst = 0;
        for (const auto &size : {std::array<int, 2>{18, 11}, {13, 9}, {29, 17}, {74, 46}, {5, 23}})
        {
            const RgbaImage ours = resampleExact(image, size[0], size[1]);
            const RgbaImage theirs = resample(image, size[0], size[1]);
            for (std::size_t i = 0; i < ours.rgba.size(); ++i)
                worst = std::max(worst, std::abs(static_cast<int>(ours.rgba[i]) - theirs.rgba[i]));
        }
        check(worst <= 1, "the integer average is within a step of the double one");
        // Four into one, exactly.
        RgbaImage two;
        two.width = 2;
        two.height = 2;
        two.rgba = {10, 20, 30, 255, 11, 21, 31, 255, 12, 22, 32, 255, 13, 23, 33, 255};
        const RgbaImage one = resampleExact(two, 1, 1);
        check(one.rgba[0] == 12 && one.rgba[1] == 22 && one.rgba[2] == 32 && one.rgba[3] == 255,
              "four texels average to their middle");
    }

    /// Rectangles on 8 texels, whole 8s across with their border, inside the
    /// atlas, and apart.
    void checkPlaces(const std::vector<AtlasRect> &rects, const RgbaImage &atlas, const char *what)
    {
        bool ok = atlas.width > 0;
        struct Box
        {
            int x0, y0, x1, y1;
        };
        std::vector<Box> boxes;
        for (const AtlasRect &rect : rects)
        {
            const int x0 = rect.x - kAtlasBorder, y0 = rect.y - kAtlasBorder;
            const int x1 = x0 + ((rect.w + 2 * kAtlasBorder + kAtlasAlign - 1) & ~(kAtlasAlign - 1));
            const int y1 = y0 + ((rect.h + 2 * kAtlasBorder + kAtlasAlign - 1) & ~(kAtlasAlign - 1));
            ok = ok && x0 % kAtlasAlign == 0 && y0 % kAtlasAlign == 0 && x0 >= 0 && y0 >= 0 && x1 <= atlas.width &&
                 y1 <= atlas.height;
            for (const Box &other : boxes)
                ok = ok && (x1 <= other.x0 || other.x1 <= x0 || y1 <= other.y0 || other.y1 <= y0);
            boxes.push_back({x0, y0, x1, y1});
        }
        char text[128];
        std::snprintf(text, sizeof(text), "%s: rectangles on whole blocks, inside, apart", what);
        check(ok, text);
    }

    void testCoordinates()
    {
        // At the game's size: every texel found again where its coordinate
        // points. The second set only fits a 64 x 32 atlas with its two tall
        // textures on their side (56 and 48 texels high, bordered).
        const std::vector<std::vector<MdlTexture>> sets = {
            {uniqueTexture(16, 8, 11), uniqueTexture(4, 60, 12), uniqueTexture(12, 20, 13), uniqueTexture(50, 5, 14),
             uniqueTexture(8, 8, 15), uniqueTexture(6, 40, 16)},
            {uniqueTexture(4, 52, 17), uniqueTexture(6, 40, 18), uniqueTexture(16, 8, 19)}};
        RgbaImage atlas;
        std::vector<AtlasRect> rects;
        int scale = 0, rotated = 0;
        bool found = true, gameSize = true;
        for (const std::vector<MdlTexture> &textures : sets)
        {
            buildModelAtlas(textures, atlas, rects, 256 * 256, &scale);
            gameSize = gameSize && scale == kAtlasScaleOne;
            checkPlaces(rects, atlas, "game's size");
            for (std::size_t t = 0; t < textures.size(); ++t)
            {
                const MdlTexture &texture = textures[t];
                rotated += rects[t].rotated ? 1 : 0;
                for (int y = 0; y < texture.height; ++y)
                    for (int x = 0; x < texture.width; ++x)
                    {
                        std::int16_t s16 = 0, t16 = 0;
                        atlasTexCoord(rects[t], texture.width, texture.height, x, y, s16, t16);
                        const std::uint8_t *at = atlas.at(s16 >> 4, t16 >> 4);
                        const std::uint8_t index = texture.pixels[static_cast<std::size_t>(y) * texture.width + x];
                        for (int c = 0; c < 3; ++c)
                            found = found &&
                                    at[c] == brightened(texture.palette[static_cast<std::size_t>(index * 3 + c)]);
                        // (Half a texel in, as the game samples it.)
                        found = found && (s16 & 15) == 8 && (t16 & 15) == 8;
                    }
            }
        }
        check(gameSize, "small textures are at the game's size");
        check(atlas.width == 64 && atlas.height == 32 && rotated >= 2, "tall textures lie on their side to fit");
        check(found, "every texel is where its coordinate points, on its side or not");

        // Smaller: each coordinate inside its own rectangle.
        const std::vector<MdlTexture> many = someTextures();
        buildModelAtlas(many, atlas, rects, 128 * 128, &scale);
        check(scale > kAtlasScaleLeast && scale < kAtlasScaleOne, "a tight atlas scales the textures down");
        checkPlaces(rects, atlas, "scaled");
        bool inside = true;
        for (std::size_t t = 0; t < many.size(); ++t)
        {
            if (rects[t].flat)
                continue;
            for (int y = 0; y < many[t].height; ++y)
                for (int x = 0; x < many[t].width; ++x)
                {
                    std::int16_t s16 = 0, t16 = 0;
                    atlasTexCoord(rects[t], many[t].width, many[t].height, x, y, s16, t16);
                    inside = inside && s16 >= rects[t].x * 16 && s16 < (rects[t].x + rects[t].w) * 16 &&
                             t16 >= rects[t].y * 16 && t16 < (rects[t].y + rects[t].h) * 16;
                }
        }
        check(inside, "every coordinate lands in its own rectangle");
    }

    std::uint32_t fingerprint(const std::vector<MdlTexture> &textures, int mostTexels)
    {
        RgbaImage atlas;
        std::vector<AtlasRect> rects;
        int scale = 0;
        buildModelAtlas(textures, atlas, rects, mostTexels, &scale);
        std::uint32_t crc = hldata::kCrcStart;
        auto add = [&](std::int32_t value)
        {
            std::uint8_t bytes[4];
            for (int b = 0; b < 4; ++b)
                bytes[b] = static_cast<std::uint8_t>(static_cast<std::uint32_t>(value) >> (8 * b));
            crc = hldata::crc32Update(crc, bytes, 4);
        };
        add(atlas.width);
        add(atlas.height);
        add(scale);
        crc = hldata::crc32Update(crc, atlas.rgba.data(), atlas.rgba.size());
        for (std::size_t t = 0; t < textures.size(); ++t)
        {
            const AtlasRect &rect = rects[t];
            add(rect.x);
            add(rect.y);
            add(rect.w);
            add(rect.h);
            add(rect.flat ? 1 : 0);
            add(rect.rotated ? 1 : 0);
            for (int y = 0; y < textures[t].height; ++y)
                for (int x = 0; x < textures[t].width; ++x)
                {
                    std::int16_t s16 = 0, t16 = 0;
                    atlasTexCoord(rect, textures[t].width, textures[t].height, x, y, s16, t16);
                    add(s16);
                    add(t16);
                }
        }
        return hldata::crc32Finish(crc);
    }

    void testFingerprint()
    {
        // Change these only with a change to how atlases are made (and
        // recook: the skins on the cards change with them).
        constexpr std::uint32_t kRoomy = 0xD889C8FDu, kTight = 0xE6004A0Bu, kTiny = 0xBD9533BCu;
        const std::vector<MdlTexture> textures = someTextures();
        const std::uint32_t roomy = fingerprint(textures, 256 * 256);
        const std::uint32_t tight = fingerprint(textures, 128 * 128);
        const std::uint32_t tiny = fingerprint(textures, 64 * 32);
        std::printf("atlas fingerprints: %08X %08X %08X\n", roomy, tight, tiny);
        check(roomy == kRoomy && tight == kTight && tiny == kTiny,
              "the atlas is the same bytes as on every other machine");
    }
    /// The half of a skin in two sizes (ModelCook's halfSkin): each texel
    /// the four under it averaged, over the opaque ones; opaque where two
    /// or more were.
    void testHalfSkin()
    {
        RgbaImage full;
        full.width = 4;
        full.height = 2;
        full.rgba.assign(4 * 2 * 4, 0);
        auto set = [&](int x, int y, int grey, int alpha)
        {
            std::uint8_t *p = full.at(x, y);
            p[0] = p[1] = p[2] = static_cast<std::uint8_t>(grey);
            p[3] = static_cast<std::uint8_t>(alpha);
        };
        // Left: four opaque, 10, 20, 30, 40. Right: two opaque, 100 and
        // 200, the others see-through.
        set(0, 0, 10, 255);
        set(1, 0, 20, 255);
        set(0, 1, 30, 255);
        set(1, 1, 40, 255);
        set(2, 0, 100, 255);
        set(3, 0, 0, 0);
        set(2, 1, 0, 0);
        set(3, 1, 200, 255);
        const RgbaImage half = halfSkin(full);
        check(half.width == 2 && half.height == 1, "the half is half each way");
        check(half.at(0, 0)[0] == 25 && half.at(0, 0)[3] == 255, "four opaque texels: their average");
        check(half.at(1, 0)[0] == 150 && half.at(1, 0)[3] == 255, "two of four opaque: opaque, their average alone");
        set(3, 1, 0, 0);
        check(halfSkin(full).at(1, 0)[3] == 0, "one of four: see-through");
    }
} // namespace

int main()
{
    testHalfSkin();
    testBrightening();
    testResampling();
    testCoordinates();
    testFingerprint();
    if (failures == 0)
        std::printf("test_atlas: all passed\n");
    return failures == 0 ? 0 : 1;
}
