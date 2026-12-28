// Textures: from the game's indexed pixels to the DS's compressed blocks.
//
// The decoder is checked against blocks written out by hand from the hardware
// documentation, because it is what everything else here is measured with: the
// encoder is an external program, and the only way to know it produced the
// texture that was asked for is to decode its output and look.
//
// The encoder tests need ptexconv and are skipped, loudly, without it.

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <memory>
#include <thread>

#include "TestBspBuilder.hpp"
#include "hlds/AtomicWrite.hpp"
#include "hlds/PaletteStudy.hpp"
#include "hlds/TextureVariants.hpp"
#include "hlds/TextureEncoder.hpp"
#include "hlds/TextureBudget.hpp"
#include "hlds/TextureCook.hpp"

namespace fs = std::filesystem;
using namespace hlds;
using namespace hldstest;

namespace
{
    void testIndexedAndResample()
    {
        IndexedImage img;
        img.width = 4;
        img.height = 2;
        img.pixels = {0, 1, 255, 255, 1, 1, 255, 0};
        img.palette.assign(768, 0);
        img.palette[0] = 200; // index 0: red 200
        img.palette[3 + 1] = 100; // index 1: green 100
        img.palette[255 * 3 + 2] = 255; // index 255: pure blue, the key colour

        RgbaImage opaque = toRgba(img, false);
        check(opaque.at(2, 0)[2] == 255 && opaque.at(2, 0)[3] == 255,
              "without a colour key, index 255 is just blue");
        RgbaImage keyed = toRgba(img, true);
        check(keyed.at(2, 0)[3] == 0 && keyed.at(2, 0)[2] == 0, "with one, it is a hole");
        check(keyed.at(0, 0)[0] == 200 && keyed.at(0, 0)[3] == 255, "other indices are colours");

        // Halve: each output pixel is a 2x2 average.
        RgbaImage half = resample(keyed, 2, 1);
        // Left: red, green, green, green -> opaque, R 50, G 75.
        check(half.at(0, 0)[3] == 255 && half.at(0, 0)[0] == 50 && half.at(0, 0)[1] == 75,
              "a 2x2 block averages");
        // Right: hole, hole, hole, red -> three quarters empty: a hole.
        check(half.at(1, 0)[3] == 0, "a mostly-empty block stays a hole");

        // Half empty counts as there, and takes its colour from the opaque
        // half only -- no blue fringe from the key colour.
        IndexedImage edge = img;
        edge.pixels = {0, 255, 0, 255, 0, 255, 0, 255};
        RgbaImage edgeHalf = resample(toRgba(edge, true), 2, 1);
        check(edgeHalf.at(0, 0)[3] == 255 && edgeHalf.at(0, 0)[0] == 200 &&
                  edgeHalf.at(0, 0)[2] == 0,
              "an edge pixel keeps the opaque colour, not a mix with the key");

        RgbaImage same = resample(opaque, 4, 2);
        check(same.rgba == opaque.rgba, "resampling to the same size changes nothing");
        RgbaImage doubled = resample(opaque, 8, 4);
        check(doubled.at(1, 1)[0] == 200 && doubled.at(2, 0)[1] == 100,
              "enlarging repeats pixels");
    }

    void put16(std::vector<std::uint8_t> &v, std::size_t at, std::uint16_t x)
    {
        v[at] = static_cast<std::uint8_t>(x);
        v[at + 1] = static_cast<std::uint8_t>(x >> 8);
    }

    void testDecoder()
    {
        // 16 x 4: four blocks, one in each of the format's four modes, sharing
        // a 6-colour palette.
        CookedTexture tex;
        tex.width = 16;
        tex.height = 4;
        tex.texels.assign(16, 0);
        tex.index.assign(8, 0);
        tex.palette.assign(12, 0);
        put16(tex.palette, 0, hldata::rgb555(248, 0, 0));   // 0 red
        put16(tex.palette, 2, hldata::rgb555(0, 0, 248));   // 1 blue
        put16(tex.palette, 4, hldata::rgb555(0, 248, 0));   // 2 green
        put16(tex.palette, 6, hldata::rgb555(248, 248, 248)); // 3 white
        // Every block: texels 0,1,2,3 across the top row, then all zero.
        for (int b = 0; b < 4; ++b)
            tex.texels[b * 4] = 0xE4; // 11 10 01 00
        put16(tex.index, 0, 0x0000 | 0); // mode 0: three colours + transparent
        put16(tex.index, 2, 0x4000 | 0); // mode 1: two colours, their mean, transparent
        put16(tex.index, 4, 0x8000 | 0); // mode 2: four colours
        put16(tex.index, 6, 0xC000 | 0); // mode 3: two colours and two blends

        RgbaImage out;
        std::string error;
        check(decodeTexture(tex, out, error), "the four-mode texture decodes");
        auto is = [&](int x, int r, int g, int b, int a)
        {
            const std::uint8_t *p = out.at(x, 0);
            return p[0] == r && p[1] == g && p[2] == b && p[3] == a;
        };
        check(is(0, 248, 0, 0, 255) && is(1, 0, 0, 248, 255) && is(2, 0, 248, 0, 255) &&
                  is(3, 0, 0, 0, 0),
              "mode 0: colours 0, 1, 2 and transparent");
        check(is(6, 124, 0, 124, 255) && is(7, 0, 0, 0, 0),
              "mode 1: the third value is the mean, the fourth transparent");
        check(is(10, 0, 248, 0, 255) && is(11, 248, 248, 248, 255), "mode 2: four colours");
        check(is(14, 155, 0, 93, 255) && is(15, 93, 0, 155, 255),
              "mode 3: 5/8 - 3/8 blends both ways");
        check(out.at(0, 1)[0] == 248, "texel order is row by row");

        // The palette offset counts PAIRS of colours.
        put16(tex.index, 0, 0x8000 | 1);
        check(decodeTexture(tex, out, error) && is(0, 0, 248, 0, 255),
              "a palette offset of 1 starts at colour 2");
        put16(tex.index, 0, 0x8000 | 2);
        check(!decodeTexture(tex, out, error), "a block reaching past the palette is refused");
        tex.index.pop_back();
        check(!decodeTexture(tex, out, error), "data that does not match the size is refused");
    }

    /// One pool for several textures' palettes (PaletteStudy.hpp): what it
    /// merges, where the blocks point after, and that they draw the same.
    void testPalettePool()
    {
        const std::uint16_t red = hldata::rgb555(248, 0, 0), blue = hldata::rgb555(0, 0, 248),
                            green = hldata::rgb555(0, 248, 0), white = hldata::rgb555(248, 248, 248),
                            yellow = hldata::rgb555(248, 248, 0), cyan = hldata::rgb555(0, 248, 248);
        auto make = [](int blocks, std::initializer_list<std::uint16_t> colours,
                       std::initializer_list<unsigned> words)
        {
            CookedTexture tex;
            tex.width = blocks * 4;
            tex.height = 4;
            tex.texels.assign(static_cast<std::size_t>(blocks) * 4, 0);
            for (int b = 0; b < blocks; ++b)
                tex.texels[b * 4] = 0xE4;
            tex.palette.assign(colours.size() * 2, 0);
            int i = 0;
            for (std::uint16_t c : colours)
                put16(tex.palette, i++ * 2, c);
            tex.index.assign(static_cast<std::size_t>(blocks) * 2, 0);
            i = 0;
            for (unsigned w : words)
                put16(tex.index, i++ * 2, w);
            return tex;
        };
        // A: a four (mode 2) and its second half as a pair (mode 3).
        const CookedTexture a = make(2, {red, blue, green, white}, {0x8000 | 0, 0xC000 | 1});
        // B: the same pair (mode 3, and mode 1: the same two colours), a new
        // four, and a three (mode 0) that is that four's start.
        const CookedTexture b = make(4, {green, white, red, blue, yellow, cyan},
                                     {0xC000 | 0, 0x8000 | 1, 0x4000 | 0, 0x0000 | 1});
        const std::vector<const CookedTexture *> both = {&a, &b};

        PalettePool exact, pairs;
        std::string error;
        check(buildPalettePool(both, PoolMode::Entries, exact, error), "a pool is built");
        check(exact.distinct == 4 && exact.palette.size() == 14 * 2,
              "exact: the four, the pair, the new four and the three (in four slots), once each");
        check(exact.entries == 5, "five entries are read: two in A, three in B (modes 1 and 3 at one offset are one)");
        check(buildPalettePool(both, PoolMode::EntriesAndPairs, pairs, error), "a pool sharing pairs is built");
        check(pairs.palette.size() == 8 * 2, "with pairs: two fours hold the pair and the three as well");
        auto word = [](const PalettePool &p, int t, int block)
        { return static_cast<unsigned>(p.index[t][block * 2] | (p.index[t][block * 2 + 1] << 8)); };
        check(word(pairs, 0, 1) == (0xC000u | 1) && word(pairs, 1, 0) == (0xC000u | 1) &&
                  word(pairs, 1, 2) == (0x4000u | 1),
              "the pair points at the first four's second half, its mode kept");
        check(word(pairs, 1, 1) == (0x8000u | 2) && word(pairs, 1, 3) == (0x0000u | 2),
              "the three points at the four it starts");
        check(poolDecodesSame(both, exact, error) && poolDecodesSame(both, pairs, error),
              "every texture draws the same through either pool");

        // Whole palettes: C is inside A (at an even place), D's start is A's end.
        const CookedTexture c = make(1, {green, white}, {0xC000 | 0});
        const CookedTexture d = make(2, {green, white, yellow, cyan}, {0x8000 | 0, 0xC000 | 1});
        const CookedTexture odd = make(1, {yellow, cyan, red}, {0x0000 | 0});
        const std::vector<const CookedTexture *> whole = {&c, &a, &d, &odd};
        PalettePool palettes;
        check(buildPalettePool(whole, PoolMode::Palettes, palettes, error), "a pool of whole palettes is built");
        // Largest first: A at 0; D over A's end by a pair (from 2); the odd
        // one (made four) over D's end (from 4); C inside A (at 2).
        check(palettes.palette.size() == 8 * 2, "whole palettes: A, D and the odd one overlapping, C inside");
        check(word(palettes, 0, 0) == (0xC000u | 1), "C points at A's second half");
        check(word(palettes, 2, 1) == (0xC000u | 2), "D's blocks move by where D begins");
        check(poolDecodesSame(whole, palettes, error), "whole palettes draw the same through the pool");

        std::vector<PaletteStudyTexture> study(2);
        study[0].kind = PaletteClass::Streamed;
        study[0].texture = a;
        study[1].kind = PaletteClass::World;
        study[1].texture = b;
        const PaletteStudy s = studyPalettes(study, 64, 0);
        check(s.done && s.error.empty() && s.wholeDs.todayBytes == 8 + 12 && s.wholeDs.entryBytes == 16 &&
                  s.wholeDs.poolBytes == 20 && s.wholeDs.checked && s.wholeDs.lossless,
              "the study's figures: today, entry by entry, whole palettes");
        check(s.byClass[static_cast<int>(PaletteClass::Streamed)].poolBytes == 8,
              "each class is a pool of its own as well");
        check(s.otherBytes == 64 + kSpriteColourBudget * 2 + 512, "what else palette memory holds");

        CookedTexture outside = a;
        put16(outside.index, 2, 0x8000 | 1); // a four from colour 2: past the palette
        check(!buildPalettePool({&outside}, PoolMode::Entries, exact, error), "a block reading past its palette is refused");
    }

    /// Today's palette memory shared out again from the curves: a big
    /// floor that loses little gives to a sign that gains much; one that
    /// would lose more than 1 dB, or go under 16 colours, keeps what it has;
    /// neither the streamed nor the resident palettes grow, and the plan's
    /// colour budget holds.
    void testColourPlan()
    {
        // error -> PSNR: 10 log10(255^2 * 3 * texels / error). For a 64x64
        // texture (4096 texels), error e = 3*4096*65025 / 10^(dB/10).
        const auto errorAt = [](int texels, double db)
        { return 255.0 * 255.0 * 3.0 * texels / std::pow(10.0, db / 10.0); };
        const auto curve = [&](int texels, int today, std::initializer_list<std::pair<int, double>> points)
        {
            ColourCurve c;
            c.texels = texels;
            c.today = today;
            for (const auto &p : points)
            {
                ColourPoint point;
                point.cap = p.first;
                point.colours = p.first;
                point.bytes = static_cast<std::uint32_t>(p.first * 2);
                point.error = errorAt(texels, p.second);
                c.points.push_back(point);
            }
            return c;
        };
        TexturePlan plan;
        plan.sizes.assign(4, TextureSize{64, 64});
        plan.paletteColours = {256, 40, 64, 16};
        plan.streamed = {1, 1, 1, 0};
        plan.streamedViews = {{}, {0, 1, 2}};
        plan.alphaColours = 32;
        plan.colourBudget = 100000;
        plan.fits = true;
        std::vector<ColourCurve> curves = {
            curve(4096, 256, {{128, 34.9}, {256, 35.0}, {512, 35.1}}), // a floor: colours buy little
            curve(4096, 40, {{20, 25.0}, {40, 28.0}, {80, 31.0}}),     // a sign: they buy much
            curve(4096, 64, {{32, 30.0}, {64, 32.0}, {128, 32.2}}),    // half would lose 2 dB
            curve(4096, 16, {{16, 33.0}, {32, 34.0}}),                 // resident, at the least
        };
        ColourPlanReport report;
        std::vector<int> colours = rebalanceColours(plan, curves, report);
        check(report.applied && report.textures == 4, "the four textures are planned");
        check(colours[0] == 128 && colours[1] == 80, "the floor gives, the sign takes");
        check(colours[2] >= 64, "one that would lose more than 1 dB keeps its colours");
        check(colours[3] == 16, "a resident one cannot take the streamed ones' bytes");
        check(report.streamedAfter <= report.streamedBefore && report.residentAfter <= report.residentBefore,
              "neither the streamed nor the resident palettes grow");
        check(report.psnrAfter > report.psnrBefore && report.worstLossDb >= -1.0 && report.up >= 1 &&
                  report.down >= 1,
              "better in all, none worse by more than 1 dB");

        // The plan's budget: no room for the worst view to grow at all.
        plan.colourBudget = 32 + 16 + 256 + 40 + 64;
        colours = rebalanceColours(plan, curves, report);
        long worst = 0;
        for (int t : plan.streamedViews[1])
            worst += colours[t];
        check(32 + colours[3] + worst <= plan.colourBudget, "the plan's colour budget holds");

        plan.fits = false;
        colours = rebalanceColours(plan, curves, report);
        check(!report.applied && colours == plan.paletteColours, "a plan that does not fit keeps the rule's colours");
    }

    void testA3I5Decoder()
    {
        // 4 x 1: alpha 0, 3 and 7 (of 7) on colour 1, and colour 2 at alpha 7.
        CookedTexture tex;
        tex.width = 4;
        tex.height = 1;
        tex.format = TextureFormat::A3I5;
        tex.texels = {1 | (0 << 5), 1 | (3 << 5), 1 | (7 << 5), 2 | (7 << 5)};
        tex.palette.assign(6, 0);
        put16(tex.palette, 2, hldata::rgb555(248, 0, 0));
        put16(tex.palette, 4, hldata::rgb555(0, 248, 0));

        RgbaImage out;
        std::string error;
        check(decodeTexture(tex, out, error), "an A3I5 texture decodes");
        check(out.at(0, 0)[3] == 0, "alpha 0 is a hole");
        // 3 widens to 3*4 + 3/2 = 13 of 31.
        check(out.at(1, 0)[3] == 13 * 255 / 31 && out.at(1, 0)[0] == 248,
              "alpha 3 is 13/31, as the hardware widens it");
        check(out.at(2, 0)[3] == 255 && out.at(3, 0)[1] == 248, "alpha 7 is opaque; colour index");

        tex.texels[0] = 3; // colour 3 of a 3-colour palette
        check(!decodeTexture(tex, out, error), "a texel past the palette is refused");
        tex.texels = {1, 1, 1};
        check(!decodeTexture(tex, out, error), "data that does not match the size is refused");

        // Packed, it is marked as A3I5 whatever the caller passes, and comes
        // back as A3I5.
        tex.texels.assign(16 * 16, 1 | (7 << 5));
        tex.width = tex.height = 16;
        const auto bytes = packTexture(tex, 0, 7);
        CookedTexture back;
        hldata::TextureHeader header;
        check(unpackTexture(bytes, back, header), "an A3I5 file unpacks");
        check((header.flags & hldata::kTextureA3I5) && header.indexBytes == 0 &&
                  header.texelBytes == 256 && back.format == TextureFormat::A3I5 &&
                  back.texels == tex.texels,
              "with its format, a byte a texel and no index piece");
        auto bad = bytes;
        bad[16] = 0; // clear the format flag: now the sizes are a 4x4 texture's, and wrong
        bad[17] = bad[18] = bad[19] = 0;
        std::memcpy(bad.data() + 24, "\0\0\0\0", 4);
        check(!unpackTexture(bad, back, header), "a file whose sizes do not fit its format is refused");
    }

    void testSoftResample()
    {
        // A 4x4 image whose left half is a hole, halved: the middle column's
        // pixels are half covered.
        RgbaImage image;
        image.width = 4;
        image.height = 2;
        image.rgba.assign(4 * 2 * 4, 0);
        for (int y = 0; y < 2; ++y)
            for (int x = 1; x < 4; ++x)
            {
                image.at(x, y)[0] = 200;
                image.at(x, y)[3] = 255;
            }
        const RgbaImage hard = resample(image, 2, 1);
        const RgbaImage soft = resample(image, 2, 1, true);
        check(hard.at(0, 0)[3] == 255 && soft.at(0, 0)[3] == 128,
              "a half-covered pixel is opaque when hard, half alpha when soft");
        check(soft.at(0, 0)[0] == 200, "and takes its colour from the covered half only");
        check(soft.at(1, 0)[3] == 255, "a fully covered pixel is opaque either way");
    }

    void testPackAndNames()
    {
        CookedTexture tex;
        tex.width = 16;
        tex.height = 32;
        tex.texels.assign(16 * 32 / 4, 0x11);
        tex.index.assign(16 * 32 / 8, 0);
        tex.palette.assign(6, 0x22); // three colours: padded to 8 bytes in the file
        for (std::size_t i = 0; i + 1 < tex.index.size(); i += 2)
            put16(tex.index, i, 0x0000); // mode 0 needs three colours
        const std::vector<std::uint8_t> bytes = packTexture(tex, hldata::kTextureColourKey, 0xABCD);
        check(bytes.size() == 32 + 128 + 64 + 8, "header, texels, index, padded palette");

        CookedTexture back;
        hldata::TextureHeader header;
        check(unpackTexture(bytes, back, header), "unpacks");
        check(back.width == 16 && back.height == 32 && back.texels == tex.texels &&
                  back.index == tex.index && back.palette == tex.palette,
              "round trip, with the padding dropped again");
        check(header.sourceHash == 0xABCD && header.flags == hldata::kTextureColourKey &&
                  header.paletteColours == 3,
              "header fields");

        auto bad = bytes;
        bad.pop_back();
        check(!unpackTexture(bad, back, header), "a truncated file is refused");
        bad = bytes;
        bad[8] = 20; // width 20: not a power of two
        check(!unpackTexture(bad, back, header), "a size the DS cannot use is refused");
        bad = bytes;
        bad[0] = 'X';
        check(!unpackTexture(bad, back, header), "wrong magic is refused");

        char name[40];
        hldata::textureFileName("{grate1", 64, 128, false, name);
        check(std::string(name) == "{grate1_64x128.htx", "file name carries the size");
        hldata::textureFileName("a*b?c:d", 16, 16, false, name);
        check(std::string(name) == "a_b_c_d_16x16.htx", "characters FAT refuses are replaced");
        hldata::textureFileName("sixteencharsname", 1024, 512, true, name);
        check(std::string(name) == "sixteencharsname_1024x512a.htx",
              "the longest name fits, with the A3I5 mark");
        hldata::textureFileName("{grate1", 64, 128, true, name);
        check(std::string(name) == "{grate1_64x128a.htx", "the A3I5 form has its own file");
        hldata::textureFileName("c1a3yellow", 64, 64, true, name, true);
        check(std::string(name) == "c1a3yellow_64x64l.htx", "and the light form another");
    }

    void testBudget()
    {
        BspFile bsp;
        std::string error;
        BoxRoom room;
        room.externalTextureName = "unused";
        check(bsp.parse(buildBoxRoom(room), error), "box room parses");

        TexturePlan plan = planTextures(bsp);
        check(plan.fits && plan.usedTextures == 1 && plan.shrunk == 0, "one texture, in budget");
        check(plan.sizes[0].width == 16 && plan.sizes[0].height == 16 && plan.texels == 256,
              "at its default size");
        check(plan.sizes[1].width == 0 && plan.paletteColours[1] == 0,
              "a texture no face uses is not planned");
        check(plan.paletteColours[0] == 16, "256 texels get 16 colours");

        // Two used textures: a big one on five walls, a big one on one small
        // wall. Give the second face its own texinfo and shrink that face.
        bsp.textures[0].width = bsp.textures[0].height = 256; // cooks to 128 x 128
        bsp.textures[1].width = 256;
        bsp.textures[1].height = 128; // cooks to 128 x 64
        BspTexInfo second = bsp.texInfos[bsp.faces[5].texInfo];
        second.miptex = 1;
        bsp.texInfos.push_back(second);
        bsp.faces[5].texInfo = static_cast<std::int16_t>(bsp.texInfos.size() - 1);

        plan = planTextures(bsp);
        check(plan.usedTextures == 2 && plan.texels == 128 * 128 + 128 * 64, "both planned");

        // Room for the first and half the second: the one covering less wall
        // per texel gives way, along its longer side, and only as far as needed.
        plan = planTextures(bsp, 128 * 128 + 64 * 64);
        check(plan.fits && plan.shrunk == 1, "over budget: one texture shrinks");
        check(plan.sizes[0].width == 128 && plan.sizes[0].height == 128,
              "the texture on five walls is left alone");
        check(plan.sizes[1].width == 64 && plan.sizes[1].height == 64,
              "the one on a single wall is halved along its longer side");

        plan = planTextures(bsp, 100);
        check(!plan.fits && plan.sizes[0].width == 16 && plan.sizes[1].height == 16,
              "an impossible budget stops at the minimum size and says so");

        plan = planTextures(bsp, kWorldTexelBudget, 40);
        check(plan.colours <= 40 || !plan.fits, "the palette budget scales colours down");
        // 16384 and 8192 texels. At one colour per 16 texels both would sit at
        // the 512 ceiling (1024 in all); 800 forces one per 32: 512 and 256.
        plan = planTextures(bsp, kWorldTexelBudget, 800);
        check(plan.fits && plan.colours == 768 && plan.paletteColours[0] == 512 &&
                  plan.paletteColours[1] == 256,
              "a tight palette budget scales every texture, the bigger keeping more");

        // Streamed, both are cooked at 128 x 128 and 256 x 128 (the game's own
        // size, 128 at most): 16384 and 16384 texels. The room left for them
        // (a tenth kept back) holds one and not both.
        const TextureNeeds needs = textureNeeds(bsp, {}, {});
        StreamOptions stream;
        stream.enabled = true;
        const int budget = 24000;
        plan = planTextures(bsp, needs, budget, kPaletteColourBudget, kAlphaTexelBudget, stream);
        check(plan.streamedTextures == 2 && plan.shrunk >= 1 && plan.worstViewTexels <= plan.regionTexels,
              "streamed by the PVS: the leaf lists both, and one is made smaller");
        // Its one leaf sees only the first all round (as seenAllRound would
        // say were the second behind it): that fits the room less the margin,
        // and nothing is made smaller -- though its PVS still lists both.
        const std::vector<std::vector<int>> seen = {{}, {0}};
        stream.seenRound = &seen;
        plan = planTextures(bsp, needs, budget, kPaletteColourBudget, kAlphaTexelBudget, stream);
        check(plan.fits && plan.shrunk == 0 && plan.sizes[1].width == 128 && plan.sizes[1].height == 128,
              "sized by what is seen all round: nothing is made smaller");
        check(plan.worstViewTexels == 128 * 128 && plan.pvsWorstViewTexels == 2 * 128 * 128,
              "the worst view is what is seen all round; the PVS's is told beside it");
        // Their colours: by the PVS both palettes count, and there are too few
        // for one a 16 texels; by what is seen all round only the first does.
        // (The same margin is taken off the budget.)
        const int fewColours = 700;
        plan = planTextures(bsp, needs, budget, fewColours, kAlphaTexelBudget, stream);
        check(plan.fits && plan.texelsPerColour > 16 && plan.paletteColours[0] < 512,
              "colours counted by the PVS: both textures go with fewer");
        stream.coloursByRound = true;
        plan = planTextures(bsp, needs, budget, fewColours, kAlphaTexelBudget, stream);
        check(plan.fits && plan.texelsPerColour == 16 && plan.paletteColours[0] == 512 && plan.colours <= fewColours * 88 / 100,
              "counted by what is seen all round: each has all of its own");
        plan = planTextures(bsp, needs, budget, 540, kAlphaTexelBudget, stream);
        check(plan.fits && plan.texelsPerColour > 16, "... with the margin kept");
        stream.coloursByRound = false;
        // A margin that leaves less than one: it is made smaller after all.
        stream.roundMarginPercent = 30;
        plan = planTextures(bsp, needs, budget, kPaletteColourBudget, kAlphaTexelBudget, stream);
        check(plan.shrunk >= 1 && plan.worstViewTexels <= plan.regionTexels * 70 / 100,
              "the margin is kept");

        // A DSi's finer copies: of the textures named, twice as fine on each
        // side the picture has that much on. The second made 256 by 64:
        // 128 by 64 on a DS, and as high on a DSi (it has no more).
        bsp.textures[1].height = 64;
        const TextureNeeds wideNeeds = textureNeeds(bsp, {}, {});
        stream = StreamOptions{};
        stream.enabled = true;
        plan = planTextures(bsp, wideNeeds, kWorldTexelBudget, kPaletteColourBudget, kAlphaTexelBudget, stream);
        check(plan.sizes[1].width == 128 && plan.sizes[1].height == 64 && plan.finerSizes[1].width == 0,
              "named nowhere: no finer copy");
        const std::vector<std::string> sharp = {bsp.textures[1].name};
        stream.sharp = &sharp;
        plan = planTextures(bsp, wideNeeds, kWorldTexelBudget, kPaletteColourBudget, kAlphaTexelBudget, stream);
        check(plan.sizes[1].width == 128 && plan.sizes[1].height == 64 && plan.finerSizes[1].width == 256 &&
                  plan.finerSizes[1].height == 64 && plan.finerSizes[0].width == 0,
              "named: finer on the side its picture has more on, the other kept");
        // A picture with no more on either side than a DS has: none.
        bsp.textures[1].width = 128;
        plan = planTextures(bsp, textureNeeds(bsp, {}, {}), kWorldTexelBudget, kPaletteColourBudget,
                            kAlphaTexelBudget, stream);
        check(plan.sizes[1].width == 128 && plan.sizes[1].height == 64 && plan.finerSizes[1].width == 0,
              "a picture no finer than a DS has it: no finer copy");
        // No room in the worst view for it: none either.
        bsp.textures[1].width = 256;
        plan = planTextures(bsp, wideNeeds, 128 * 128 + 128 * 64 + 6000, kPaletteColourBudget,
                            kAlphaTexelBudget, stream);
        check(plan.finerSizes[1].width == 0, "no room for it in the worst view: no finer copy");

        // Halved last on a DS (sharp), or sized there as any other
        // (dsiSharp): both 128 on a side again, room for one only, and the
        // second covering less wall -- the one a DS halves, unless it is
        // kept.
        bsp.textures[1].height = 256;
        const TextureNeeds bothNeeds = textureNeeds(bsp, {}, {});
        stream = StreamOptions{};
        stream.enabled = true;
        const TexturePlan unlisted =
            planTextures(bsp, bothNeeds, 24000, kPaletteColourBudget, kAlphaTexelBudget, stream);
        stream.sharp = &sharp;
        const TexturePlan kept = planTextures(bsp, bothNeeds, 24000, kPaletteColourBudget, kAlphaTexelBudget, stream);
        stream.sharp = nullptr;
        stream.dsiSharp = &sharp;
        const TexturePlan dsiOnly =
            planTextures(bsp, bothNeeds, 24000, kPaletteColourBudget, kAlphaTexelBudget, stream);
        auto sameSizes = [](const TexturePlan &a, const TexturePlan &b)
        {
            for (std::size_t t = 0; t < a.sizes.size(); ++t)
            {
                if (a.sizes[t].width != b.sizes[t].width || a.sizes[t].height != b.sizes[t].height)
                    return false;
            }
            return true;
        };
        check(unlisted.sizes[1].width * unlisted.sizes[1].height < 128 * 128 &&
                  kept.sizes[1].width == 128 && kept.sizes[1].height == 128,
              "halved last on a DS: kept whole where it would have been halved");
        check(sameSizes(unlisted, dsiOnly), "finer on a DSi alone: a DS has every texture as if it were not named");

        // Each game's list: c2a5g's screen Half-Life's, ba_hazard2's dome
        // Blue Shift's as well, They Hunger's posters its own.
        auto has = [](hldata::GameId game, const char *name)
        {
            const std::vector<std::string> names = sharpTextures(game);
            return std::find(names.begin(), names.end(), name) != names.end();
        };
        check(has(hldata::kGameHalfLife, "c2a5g_map") && !has(hldata::kGameOpFor, "c2a5g_map") &&
                  has(hldata::kGameHalfLife, "c1a4_dome") && has(hldata::kGameBlueShift, "c1a4_dome") &&
                  has(hldata::kGameHunger, "nm_pic5") && !has(hldata::kGameHalfLife, "nm_pic5"),
              "each game has its own textures finer");
        const std::vector<std::string> shiftDsi = sharpTextures(hldata::kGameBlueShift, true);
        const auto finer = [&](const char *name) { return std::count(shiftDsi.begin(), shiftDsi.end(), name) == 1; };
        check(finer("signc1a1_1") && finer("lab1_flr4d") && !finer("ba_propaganda1") && !has(hldata::kGameBlueShift, "signc1a1_1"),
              "Blue Shift's map of the facility and its seal are finer on a DSi, not its posters");
        const std::vector<std::string> decaySigns = sharpTextures(hldata::kGameDecay, true);
        check(sharpTextures(hldata::kGameDecay).empty() && decaySigns.size() == 8 &&
                  std::count(decaySigns.begin(), decaySigns.end(), "tram_map_01") == 1 &&
                  has(hldata::kGameBlueShift, "tram_map_01"),
              "Decay's signs are finer on a DSi alone, the tram's map Blue Shift's on a DS too");
    }

    /// A charger's picture and the one it shows used up: one size, however
    /// often a full view has them halved. (The wall has one set of
    /// coordinates for both: of two sizes, the second would be stretched.)
    void testFamilySizes()
    {
        BspFile bsp;
        std::string error;
        BoxRoom room;
        room.externalTextureName = "unused";
        check(bsp.parse(buildBoxRoom(room), error), "box room parses");
        bsp.textures[0].width = bsp.textures[0].height = 128;
        bsp.textures[1].name = "+0kit";
        bsp.textures[1].width = 64;
        bsp.textures[1].height = 96;
        bsp.textures.push_back(bsp.textures[1]);
        bsp.textures.back().name = "+akit";
        const std::size_t used = bsp.textures.size() - 1;
        BspTexInfo second = bsp.texInfos[bsp.faces[5].texInfo];
        second.miptex = 1;
        bsp.texInfos.push_back(second);
        bsp.faces[5].texInfo = static_cast<std::int16_t>(bsp.texInfos.size() - 1);

        StreamOptions stream;
        stream.enabled = true;
        stream.families = true;
        const TextureNeeds needs = textureNeeds(bsp, {}, {});
        int halved = 0;
        bool same = true;
        for (int budget = 48000; budget >= 20000; budget -= 1000)
        {
            const TexturePlan plan =
                planTextures(bsp, needs, budget, kPaletteColourBudget, kAlphaTexelBudget, stream);
            same = same && plan.streamed[1] && plan.streamed[used] && plan.sizes[1].width == plan.sizes[used].width &&
                   plan.sizes[1].height == plan.sizes[used].height;
            halved += plan.sizes[1].width * plan.sizes[1].height < 64 * 128;
        }
        check(halved > 0 && same, "a texture's two faces are halved together");
    }

    /// A texture that is all holes is left out of the plan, and with it the
    /// faces that wear it; the retail maps' "{blue" is one.
    void testHiddenTextures()
    {
        BoxRoom room;
        room.textureName = "{blue";
        BspFile bsp;
        std::string error;
        check(bsp.parse(buildBoxRoom(room), error), "parses");
        WadSet none;
        check(findHiddenTextures(bsp, none)[0] == 0, "a keyed texture with pixels is not hidden");

        std::fill(bsp.textures[0].pixels.begin(), bsp.textures[0].pixels.end(), 255);
        const std::vector<char> hidden = findHiddenTextures(bsp, none);
        check(hidden[0] == 1, "a keyed texture that is all key is hidden");
        const TexturePlan plan = planTextures(bsp, kWorldTexelBudget, kPaletteColourBudget, hidden);
        check(plan.usedTextures == 0 && plan.sizes[0].width == 0, "and left out of the plan");

        bsp.textures[0].name = "blue"; // no '{': 255 is a colour, not a hole
        check(findHiddenTextures(bsp, none)[0] == 0, "without the key prefix it is just a colour");

        RgbaImage empty;
        empty.width = empty.height = 16;
        empty.rgba.assign(16 * 16 * 4, 0);
        CookedTexture tex;
        PtexconvEncoder encoder("unused", fs::temp_directory_path() / "hlds_unused");
        check(!encoder.encode(empty, 16, TextureFormat::Tex4x4, tex, error) &&
                  error.find("transparent") != std::string::npos,
              "the encoder refuses an empty image instead of running the tool on it");
    }

    /// Mean squared error between two images, opaque pixels only; -1 if their
    /// alpha differs anywhere.
    double difference(const RgbaImage &a, const RgbaImage &b)
    {
        double sum = 0;
        int count = 0;
        for (int i = 0; i < a.width * a.height; ++i)
        {
            if (a.rgba[i * 4 + 3] != b.rgba[i * 4 + 3])
                return -1;
            if (a.rgba[i * 4 + 3] == 0)
                continue;
            for (int c = 0; c < 3; ++c)
            {
                const double d = double(a.rgba[i * 4 + c]) - b.rgba[i * 4 + c];
                sum += d * d;
            }
            ++count;
        }
        return count ? sum / (count * 3) : 0;
    }

    void testEncoder()
    {
        const fs::path exe = findPtexconv({});
        if (exe.empty())
        {
            std::printf("test_texture: ptexconv not found, encoder checks SKIPPED\n");
            return;
        }
        const fs::path dir = fs::temp_directory_path() / "hlds_test_texture";
        fs::remove_all(dir);
        PtexconvEncoder encoder(exe, dir / "tmp");
        std::string error;

        // A smooth gradient with a hole in one corner.
        RgbaImage image;
        image.width = 32;
        image.height = 32;
        image.rgba.resize(32 * 32 * 4);
        for (int y = 0; y < 32; ++y)
            for (int x = 0; x < 32; ++x)
            {
                std::uint8_t *p = image.at(x, y);
                const bool hole = x < 8 && y < 8;
                p[0] = hole ? 0 : static_cast<std::uint8_t>(x * 8);
                p[1] = hole ? 0 : static_cast<std::uint8_t>(y * 8);
                p[2] = hole ? 0 : 128;
                p[3] = hole ? 0 : 255;
            }

        CookedTexture tex;
        check(encoder.encode(image, 64, TextureFormat::Tex4x4, tex, error),
              "ptexconv encodes a 32x32 texture");
        check(tex.width == 32 && tex.texels.size() == 256 && tex.index.size() == 128,
              "with the sizes the format dictates");
        check(tex.paletteColours() > 0 && tex.paletteColours() <= 64, "within the palette cap");

        RgbaImage decoded;
        check(decodeTexture(tex, decoded, error), "and what it wrote decodes");
        const double mse = difference(image, decoded);
        check(mse >= 0, "the hole comes back as a hole, exactly");
        check(mse >= 0 && mse < 150, "and the picture comes back recognisably (MSE < 150)");
        check(fs::is_empty(dir / "tmp"), "no temporary files are left behind");

        // A skin between two powers of two high (256 x 192, a map's people's):
        // its own rows, not the next power of two's.
        RgbaImage between;
        between.width = 64;
        between.height = 48;
        between.rgba.assign(64 * 48 * 4, 255);
        for (int y = 0; y < 48; ++y)
            for (int x = 0; x < 64; ++x)
            {
                between.at(x, y)[0] = static_cast<std::uint8_t>(x * 4);
                between.at(x, y)[1] = static_cast<std::uint8_t>(y * 5);
            }
        CookedTexture betweenTex;
        RgbaImage betweenBack;
        check(encoder.encode(between, 64, TextureFormat::Tex4x4, betweenTex, error) &&
                  betweenTex.height == 48 && betweenTex.texels.size() == 64 * 48 / 4 &&
                  betweenTex.index.size() == 64 * 48 / 8 && decodeTexture(betweenTex, betweenBack, error) &&
                  difference(between, betweenBack) >= 0 && difference(between, betweenBack) < 150,
              "a 4x4 texture 48 high is made 48 high, and decodes");

        // The same picture as A3I5, with a soft edge to its hole.
        RgbaImage softImage = image;
        for (int y = 0; y < 32; ++y)
            softImage.at(8, y)[3] = 128;
        CookedTexture alphaTex;
        check(encoder.encode(softImage, 0, TextureFormat::A3I5, alphaTex, error),
              "ptexconv encodes an A3I5 texture");
        check(alphaTex.format == TextureFormat::A3I5 && alphaTex.texels.size() == 32 * 32 &&
                  alphaTex.index.empty() && alphaTex.paletteColours() == 32,
              "a byte a texel, 32 colours, no index piece");
        RgbaImage alphaBack;
        check(decodeTexture(alphaTex, alphaBack, error), "and it decodes");
        check(alphaBack.at(2, 2)[3] == 0 && alphaBack.at(20, 20)[3] == 255, "hole and solid");
        check(alphaBack.at(8, 20)[3] > 60 && alphaBack.at(8, 20)[3] < 200,
              "and the half-alpha column comes back half alpha");

        // The whole path for a map, twice: the second run must reuse the file.
        BspFile bsp;
        check(bsp.parse(buildBoxRoom(), error), "box room parses");
        const TexturePlan plan = planTextures(bsp);
        WadSet none;
        TextureCookReport report;
        check(cookTextures(bsp, none, plan, encoder, dir / "tex", report, error),
              "the box room's texture cooks");
        check(report.encoded == 1 && report.reused == 0 && report.missing.empty(), "one encoded");
        const fs::path named = dir / "tex" / stagedTextureName("testwall_16x16.htx", plan.paletteColours[0]);
        check(fs::exists(named) && !fs::exists(dir / "tex" / "testwall_16x16.htx") &&
                  report.variants.size() == 1 && report.variants.begin()->first == "testwall_16x16.htx" &&
                  report.variants.begin()->second == plan.paletteColours[0],
              "under a name with its size and colours, and said so");
        check(cookTextures(bsp, none, plan, encoder, dir / "tex", report, error) &&
                  report.encoded == 0 && report.reused == 1,
              "a second cook reuses it");
        // A stage from before the colours' names: the same file under the
        // plain name is put under the new one, not encoded again.
        fs::rename(named, dir / "tex" / "testwall_16x16.htx");
        check(cookTextures(bsp, none, plan, encoder, dir / "tex", report, error) && report.encoded == 0 &&
                  report.reused == 1 && fs::exists(named),
              "an old stage's file is taken over, not encoded again");

        // The colour curve: today's colours among the caps, each point a
        // stage file under its colours' name, found again the next time;
        // and today's is the very file the cook then reuses.
        {
            check(curveCaps(64, 4096) == std::vector<int>({32, 64, 128}), "a curve's caps: half, today's, twice");
            check(curveCaps(400, 16384) == std::vector<int>({200, 400, 512}), "none over 512");
            check(curveCaps(16, 256) == std::vector<int>({16, 32}), "none under 16");
            check(curveCaps(40, 64) == std::vector<int>({16, 40}), "none past four colours a block; today's kept");
            const fs::path curveDir = dir / "curves";
            std::vector<ColourCurve> curves;
            ColourCurveReport curveReport;
            check(measureColourCurves(bsp, none, plan, encoder, curveDir, curves, curveReport, error) &&
                      curves.size() == bsp.textures.size() && curveReport.textures == 1 &&
                      curveReport.encoded == static_cast<int>(curves[0].points.size()) && curveReport.reused == 0,
                  "the box room's texture is measured, each point encoded");
            const ColourCurve &curve = curves[0];
            bool files = !curve.points.empty(), todays = false;
            for (const ColourPoint &point : curve.points)
            {
                files = files && fs::exists(curveDir / stagedTextureName("testwall_16x16.htx", point.cap)) &&
                        point.colours > 0 && point.colours <= std::max(point.cap, 2) && point.bytes > 0;
                todays = todays || point.cap == plan.paletteColours[0];
            }
            check(files && todays && curve.today == plan.paletteColours[0],
                  "each point is a stage file, today's colours among them");
            check(curveReport.extraBytes < curveReport.stageBytes, "the files beyond today's are counted apart");
            check(measureColourCurves(bsp, none, plan, encoder, curveDir, curves, curveReport, error) &&
                      curveReport.encoded == 0 && curveReport.reused == static_cast<int>(curve.points.size()),
                  "measured again, every point is found in the stage");
            TextureCookReport after;
            check(cookTextures(bsp, none, plan, encoder, curveDir, after, error) && after.encoded == 0 &&
                      after.reused == 1,
                  "the cook then finds today's point: nothing encoded twice");
        }

        // Change one source pixel: the hash differs, so it is made again.
        bsp.textures[0].pixels[0] ^= 1;
        check(cookTextures(bsp, none, plan, encoder, dir / "tex", report, error) &&
                  report.encoded == 1,
              "changed pixels are re-encoded");

        // A texture that is nowhere is reported, not fatal.
        BoxRoom room;
        room.textureName = "absent";
        std::vector<std::uint8_t> bytes = buildBoxRoom(room);
        check(bsp.parse(bytes, error), "parses");
        bsp.textures[0].embedded = false;
        check(cookTextures(bsp, none, planTextures(bsp), encoder, dir / "tex", report, error) &&
                  report.missing.size() == 1 && report.missing[0] == "absent",
              "a texture found nowhere is listed as missing");

        PtexconvEncoder broken(dir / "no-such-program", dir / "tmp");
        check(!broken.encode(image, 64, TextureFormat::Tex4x4, tex, error), "a missing encoder is an error");
        check(findPtexconv(dir / "no-such-program").empty(),
              "an explicit path that does not exist is not replaced by a guess");

        // A user name with an accent and a space in it.
        PtexconvEncoder accented(exe, dir / fs::path(L"caf\u00e9 tmp"));
        check(accented.encode(image, 64, TextureFormat::Tex4x4, tex, error), "a temp folder with an accent and a space");

        std::atomic<bool> stop{true};
        PtexconvEncoder stopped(exe, dir / "stopped", &stop);
        check(!stopped.encode(image, 64, TextureFormat::Tex4x4, tex, error) && error == "stopped",
              "once stopped, nothing more is encoded");
        fs::remove_all(dir);
    }

    /// Records what it is given; makes a plain 4x4 texture of the size.
    class RecordingEncoder : public ITextureEncoder
    {
    public:
        std::vector<RgbaImage> seen;
        bool encode(const RgbaImage &image, int, TextureFormat format, CookedTexture &out,
                    std::string &) override
        {
            seen.push_back(image);
            out = CookedTexture{};
            out.width = image.width;
            out.height = image.height;
            out.format = format;
            out.texels.assign(static_cast<std::size_t>(image.width / 4) * (image.height / 4) * 4, 0);
            out.index.assign(static_cast<std::size_t>(image.width / 4) * (image.height / 4) * 2, 0);
            out.palette.assign(8, 0);
            return true;
        }
        std::uint32_t version() const override { return 1; }
    };

    void writeBytes(const fs::path &file, const std::vector<std::uint8_t> &bytes)
    {
        fs::create_directories(file.parent_path());
        std::ofstream out(file, std::ios::binary);
        out.write(reinterpret_cast<const char *>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    }

    /// A 24-bit uncompressed TGA of one colour, bottom row first.
    std::vector<std::uint8_t> tgaOf(int side, std::uint8_t r, std::uint8_t g, std::uint8_t b)
    {
        std::vector<std::uint8_t> bytes(18, 0);
        bytes[2] = 2;
        bytes[12] = static_cast<std::uint8_t>(side);
        bytes[13] = static_cast<std::uint8_t>(side >> 8);
        bytes[14] = bytes[12];
        bytes[15] = bytes[13];
        bytes[16] = 24;
        for (int n = 0; n < side * side; ++n)
        {
            bytes.push_back(b);
            bytes.push_back(g);
            bytes.push_back(r);
        }
        return bytes;
    }

    /// An 8-bit bitmap of one colour (palette index 0).
    std::vector<std::uint8_t> bmpOf(int side, std::uint8_t r, std::uint8_t g, std::uint8_t b)
    {
        const std::uint32_t pixels = 14 + 40 + 1024;
        std::vector<std::uint8_t> bytes(pixels + static_cast<std::size_t>(side) * side, 0);
        auto put32 = [&](std::size_t at, std::uint32_t v)
        {
            for (int k = 0; k < 4; ++k)
                bytes[at + k] = static_cast<std::uint8_t>(v >> (8 * k));
        };
        bytes[0] = 'B';
        bytes[1] = 'M';
        put32(2, static_cast<std::uint32_t>(bytes.size()));
        put32(10, pixels);
        put32(14, 40);
        put32(18, static_cast<std::uint32_t>(side));
        put32(22, static_cast<std::uint32_t>(side));
        bytes[26] = 1;
        bytes[28] = 8;
        bytes[54] = b;
        bytes[55] = g;
        bytes[56] = r;
        return bytes;
    }

    void testSkyPictures()
    {
        const fs::path dir = fs::temp_directory_path() / "hlds_test_sky";
        fs::remove_all(dir);
        const fs::path env = dir / "game" / "gfx" / "env";
        // xen8 as the game has it: TGA only. mixed: bitmaps but one TGA side.
        // half: one side missing.
        for (const char *side : kSkySides)
        {
            writeBytes(env / (std::string("xen8") + side + ".tga"), tgaOf(64, 10, 200, 30));
            if (std::string(side) == "up")
                writeBytes(env / (std::string("mixed") + side + ".tga"), tgaOf(64, 1, 2, 3));
            else
                writeBytes(env / (std::string("mixed") + side + ".bmp"), bmpOf(64, 90, 80, 70));
            if (std::string(side) != "dn")
                writeBytes(env / (std::string("half") + side + ".bmp"), bmpOf(64, 9, 9, 9));
        }
        check(skyExists(dir / "game", "xen8"), "a sky of TGA pictures only is found");
        check(skyExists(dir / "game", "mixed"), "and one of bitmaps and a TGA");
        check(!skyExists(dir / "game", "half") && !skyExists(dir / "game", "nothing"),
              "a sky missing a side, or missing, is not");

        RecordingEncoder encoder;
        std::string error;
        check(cookSky(dir / "game", "xen8", encoder, dir / "tex", error), "the TGA sky cooks");
        check(encoder.seen.size() == 6 && encoder.seen[0].width == kSkySize &&
                  encoder.seen[0].at(5, 5)[0] == 10 && encoder.seen[0].at(5, 5)[1] == 200 &&
                  encoder.seen[0].at(5, 5)[2] == 30,
              "six sides, at the sky's size, in the TGA's colours");
        char name[40];
        hldata::textureFileName("xen8up", kSkySize, kSkySize, false, name);
        check(fs::exists(dir / "tex" / name), "under the sky's texture names");
        encoder.seen.clear();
        check(cookSky(dir / "game", "mixed", encoder, dir / "tex", error) && encoder.seen.size() == 6 &&
                  encoder.seen[0].at(0, 0)[0] == 90 && encoder.seen[4].at(0, 0)[2] == 3,
              "a bitmap side and a TGA side each read as their own kind");
        // For a DSi with room: the sides round the horizon at twice the size
        // as well, up and down not.
        encoder.seen.clear();
        check(cookSky(dir / "game", "xen8", encoder, dir / "tex", error, true) &&
                  encoder.seen.size() == static_cast<std::size_t>(hldata::kSkyFinerSides) &&
                  encoder.seen.front().width == 2 * kSkySize && encoder.seen.back().height == 2 * kSkySize,
              "a finer sky cooks its four horizon sides at twice the size (the others, made already, kept)");
        bool finerFiles = true;
        for (int side = 0; side < 6; ++side)
        {
            hldata::textureFileName((std::string("xen8") + kSkySides[side]).c_str(), 2 * kSkySize, 2 * kSkySize,
                                    false, name);
            finerFiles = finerFiles && fs::exists(dir / "tex" / name) == (side < hldata::kSkyFinerSides);
        }
        check(finerFiles, "under their own names, beside the others; none for up and down");
        // A side all one colour, if it is asked for so: one small picture, and
        // no finer one.
        for (const char *side : kSkySides)
        {
            std::vector<std::uint8_t> picture = tgaOf(64, 0, 0, 0);
            if (std::string(side) == "dn")
                picture.back() = 9;
            writeBytes(env / (std::string("night") + side + ".tga"), picture);
        }
        int all = 0;
        for (int side = 0; side < 6; ++side)
            all |= std::string(kSkySides[side]) == "dn" ? 0 : 1 << side;
        check(plainSkySides(dir / "game", "night") == all, "the sides of one colour are told from one with a single other texel");
        check(plainSkySides(dir / "game", "nothing") == 0, "a sky that is not there has none");
        encoder.seen.clear();
        check(cookSky(dir / "game", "night", encoder, dir / "tex", error, false, all) && encoder.seen.size() == 6,
              "a sky with plain sides cooks");
        bool plainFiles = true;
        for (int side = 0; side < 6; ++side)
        {
            const int size = (all >> side) & 1 ? kSkyPlainSize : kSkySize;
            hldata::textureFileName((std::string("night") + kSkySides[side]).c_str(), size, size, false, name);
            plainFiles = plainFiles && fs::exists(dir / "tex" / name) && encoder.seen[side].width == size;
        }
        check(plainFiles, "the plain ones small, the other at the sky's size");
        fs::remove_all(dir);
    }

    void testWriteOverOpenFile()
    {
        // On Windows the replacing has to wait for the reader to go.
        const fs::path dir = fs::temp_directory_path() / "hlds_test_write_open";
        fs::remove_all(dir);
        const fs::path file = dir / "shared.bin";
        std::string error;
        check(writeFileAtomic(file, {1, 2, 3}, error), "the first write");
        std::thread reader;
        {
            auto held = std::make_shared<std::ifstream>(file, std::ios::binary);
            check(static_cast<bool>(*held), "the reader has it open");
            reader = std::thread([held]() { std::this_thread::sleep_for(std::chrono::seconds(1)); });
        }
        check(writeFileAtomic(file, {4, 5}, error), "a write while another has it open");
        reader.join();
        std::ifstream in(file, std::ios::binary);
        check(in.get() == 4 && in.get() == 5 && in.get() == EOF, "the new bytes are there");
        in.close();
        fs::remove_all(dir);
    }
} // namespace

int main()
{
    testIndexedAndResample();
    testDecoder();
    testPalettePool();
    testColourPlan();
    testA3I5Decoder();
    testSoftResample();
    testPackAndNames();
    testBudget();
    testFamilySizes();
    testHiddenTextures();
    testSkyPictures();
    testEncoder();
    testWriteOverOpenFile();
    if (g_failures == 0)
        std::printf("test_texture: ok\n");
    return g_failures == 0 ? 0 : 1;
}
