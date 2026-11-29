// palette_study: what a map's world textures would look like with more
// colours, if their palettes were one pool (PaletteStudy.hpp) and the room
// that saves went to the encoder's -cm cap. Not a suite: a measure, made
// before anything on the card changes.
//
// For each 4x4 world texture of the staged level (sky and skins are kept as
// they are, their palettes counted at today's bytes): its picture is made
// again exactly as the cook makes it, and its cap found again from the
// staged file's hash. Then it is encoded at that cap times 1, 1.5, 2, 3 and
// 4, and with no cap at all, and each result is compared with the picture.
//
//   uniform     every cap times one factor
//   rebalanced  today's palette bytes shared out again: every texture from
//               half its cap, then the step buying the most error per byte,
//               error weighed by texels or by the area the texture is drawn
//               on, with and without the console's 512-colour limit
//
// usage: palette_study <game folder> <map> <stage data folder> <out folder> <budget bytes> [threads]
//
// The budget is what the world textures' pool may take of palette memory:
// the report's room less today's sky and skins (pack --palette-csv:
// room - sky_today - skin_today). Out: summary.txt, and crops/ of the four
// textures gaining and the four losing most (picture | today | after, four
// times as large), weighed by texels with no limit and by area within 512.
// The crops are made from the game's own textures: never put them in the
// repository.

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string>
#include <thread>
#include <vector>

#include "HlLevelReader.hpp"
#include "HlTexture.hpp"
#include "hlds/AtomicWrite.hpp"
#include "hlds/BrushInfo.hpp"
#include "hlds/BspFile.hpp"
#include "hlds/EntityParser.hpp"
#include "hlds/PaletteStudy.hpp"
#include "hlds/TextureBudget.hpp"
#include "hlds/TextureCook.hpp"
#include "hlds/TextureEncoder.hpp"
#include "hlds/TextureImage.hpp"
#include "hlds/TextureVariants.hpp"
#include "hlds/WadFile.hpp"

using namespace hlds;
namespace fs = std::filesystem;

namespace
{
    constexpr double kFactors[] = {0.5, 0.75, 1.0, 1.5, 2.0, 3.0, 4.0};
    constexpr int kLevels = 8; // the factors, then no cap
    constexpr int kToday = 2;  // x1: the cap the cook gave it
    constexpr int kNoCap = 32768;

    struct Level
    {
        int cap = 0;
        CookedTexture texture;
        double error = 0; ///< summed squared error over r, g, b
        std::size_t apart = 0; ///< its own distinct entries' bytes
        bool ok = false;
    };

    struct Texture
    {
        std::string name;
        int width = 0, height = 0;
        bool streamed = false;
        int todayColours = 0;
        int cap = 0; ///< found from the staged file's hash; 0 if not found
        bool sameAsStage = false; ///< the cap's encoding is the staged file
        double area = 0; ///< square units of the map's faces wearing it
        std::string lump; ///< its name in the map
        RgbaImage picture;
        Level levels[kLevels];
    };

    double squaredError(const RgbaImage &a, const RgbaImage &b, int x0 = 0, int y0 = 0, int w = -1, int h = -1)
    {
        if (w < 0)
        {
            w = a.width;
            h = a.height;
        }
        double sum = 0;
        for (int y = y0; y < y0 + h; ++y)
            for (int x = x0; x < x0 + w; ++x)
                for (int c = 0; c < 3; ++c)
                {
                    const double d = double(a.at(x, y)[c]) - b.at(x, y)[c];
                    sum += d * d;
                }
        return sum;
    }

    double psnr(double error, double samples)
    {
        if (error <= 0)
            return 99.0;
        return 10.0 * std::log10(255.0 * 255.0 / (error / samples));
    }

    /// The hash cookTextures records for a 4x4 texture of `colours`.
    std::uint32_t cookHash(const IndexedImage &source, int width, int height, int colours, std::uint32_t version)
    {
        std::uint32_t hash = hldata::crc32(source.pixels.data(), static_cast<std::uint32_t>(source.pixels.size()));
        hash ^= hldata::crc32(source.palette.data(), static_cast<std::uint32_t>(source.palette.size())) * 31u;
        const std::uint32_t settings[] = {source.width,
                                          source.height,
                                          static_cast<std::uint32_t>(width),
                                          static_cast<std::uint32_t>(height),
                                          static_cast<std::uint32_t>(colours),
                                          0,
                                          version};
        hash ^= hldata::crc32(reinterpret_cast<const std::uint8_t *>(settings), sizeof(settings)) * 131u;
        return hash;
    }

    std::size_t poolBytes(const std::vector<Texture> &textures, const std::vector<int> &level)
    {
        std::vector<const CookedTexture *> all;
        for (std::size_t t = 0; t < textures.size(); ++t)
            all.push_back(&textures[t].levels[level[t]].texture);
        PalettePool pool;
        std::string error;
        if (!buildPalettePool(all, PoolMode::Palettes, pool, error))
            return static_cast<std::size_t>(-1);
        return pool.palette.size();
    }

    /// Four times as large, nearest, into `out` at (ox, oy).
    void blit(RgbaImage &out, const RgbaImage &from, int x0, int y0, int w, int h, int ox, int oy)
    {
        for (int y = 0; y < h * 4; ++y)
            for (int x = 0; x < w * 4; ++x)
            {
                const std::uint8_t *p = from.at(x0 + x / 4, y0 + y / 4);
                std::uint8_t *q = out.at(ox + x, oy + y);
                q[0] = p[0];
                q[1] = p[1];
                q[2] = p[2];
                q[3] = 255;
            }
    }
} // namespace

int main(int argc, char **argv)
{
    if (argc < 6)
    {
        std::fprintf(stderr, "usage: palette_study <game folder> <map> <stage data folder> <out folder> "
                             "<budget bytes> [threads]\n");
        return 2;
    }
    const fs::path gameDir = argv[1];
    const std::string map = argv[2];
    const fs::path stage = argv[3];
    const fs::path out = argv[4];
    const std::size_t budget = static_cast<std::size_t>(std::atoll(argv[5]));
    const unsigned threads = argc > 6 ? static_cast<unsigned>(std::atoi(argv[6])) : 2u;
    std::string error;

    std::vector<std::uint8_t> levelBytes;
    hldata::LevelView view;
    if (!readFile(stage / "maps" / (map + ".hlm"), levelBytes, error) ||
        view.open(levelBytes.data(), static_cast<std::uint32_t>(levelBytes.size())) != hldata::LevelError::Ok)
    {
        std::fprintf(stderr, "the staged level does not open: %s\n", error.c_str());
        return 1;
    }
    BspFile bsp;
    std::vector<Entity> entities;
    if (!bsp.load(gameDir / "maps" / (map + ".bsp"), error) || !parseEntities(bsp.entities, entities, error))
    {
        std::fprintf(stderr, "the map does not load: %s\n", error.c_str());
        return 1;
    }
    std::vector<std::string> missingWads;
    WadSet wads;
    wads.openForMap(std::vector<fs::path>{gameDir}, entities.empty() ? "" : entities[0].value("wad"), missingWads);

    const fs::path ptexconv = findPtexconv({});
    if (ptexconv.empty())
    {
        std::fprintf(stderr, "ptexconv was not found\n");
        return 1;
    }
    setEncodeThreads(threads);
    PtexconvEncoder encoder(ptexconv, out / "tmp");

    // The world's 4x4 textures, each once, with their pictures made again:
    // from the stage file the map's archive packs (TextureVariants.hpp).
    TextureVariants variants;
    readTextureVariants(textureVariantsPath(stage, map), variants);
    auto stagedFile = [&](const std::string &fileName)
    {
        const fs::path named = stage / "tex" / stagedTextureFile(variants, TextureVariant::Card, fileName);
        std::error_code ec;
        return fs::is_regular_file(named, ec) ? named : stage / "tex" / fileName;
    };
    std::vector<Texture> textures;
    int notFound = 0, noCap = 0;
    for (std::uint32_t i = 0; i < view.textureCount; ++i)
    {
        const hldata::TextureRef &ref = view.textures[i];
        if ((ref.flags & (hldata::kTextureA3I5 | hldata::kTextureSky)) != 0)
            continue;
        const std::string refName(ref.name, strnlen(ref.name, sizeof(ref.name)));
        char fileName[40];
        hldata::textureFileName(refName.c_str(), ref.width, ref.height, false, fileName);
        if (std::any_of(textures.begin(), textures.end(), [&](const Texture &t) { return t.name == fileName; }))
            continue;
        std::vector<std::uint8_t> staged;
        CookedTexture today;
        hldata::TextureHeader header;
        if (!readFile(stagedFile(fileName), staged, error) || !unpackTexture(staged, today, header) ||
            today.alphaFormat())
            continue;

        IndexedImage source;
        bool have = false;
        for (const BspTexture &tex : bsp.textures)
        {
            if (tex.name != refName)
                continue;
            if (tex.embedded)
            {
                source.width = tex.width;
                source.height = tex.height;
                source.pixels = tex.pixels;
                source.palette = tex.palette;
                have = true;
            }
            else
                have = wads.read(tex.name, source, error);
            break;
        }
        if (!have)
        {
            ++notFound;
            continue;
        }
        Texture t;
        t.name = fileName;
        t.lump = refName;
        t.width = ref.width;
        t.height = ref.height;
        t.streamed = (ref.flags & hldata::kTextureStreamed) != 0;
        t.todayColours = header.paletteColours;
        for (int colours = 2; colours <= 4096 && t.cap == 0; colours += 2)
            if (cookHash(source, t.width, t.height, colours, encoder.version()) == header.sourceHash)
                t.cap = colours;
        if (t.cap == 0)
        {
            ++noCap;
            continue;
        }
        t.picture = resample(toRgba(source, false), t.width, t.height, false);
        brighten(t.picture);
        textures.push_back(std::move(t));
    }
    std::printf("%s: %zu world 4x4 textures (%d not found, %d whose cap the stage does not tell)\n", map.c_str(),
                textures.size(), notFound, noCap);

    // Every texture at every level, spread over the threads.
    std::atomic<std::size_t> next{0};
    auto worker = [&]()
    {
        for (;;)
        {
            const std::size_t job = next.fetch_add(1);
            if (job >= textures.size() * kLevels)
                return;
            Texture &t = textures[job / kLevels];
            const int l = static_cast<int>(job % kLevels);
            Level &level = t.levels[l];
            level.cap = l < kLevels - 1 ? std::max(2, static_cast<int>(t.cap * kFactors[l]) & ~1) : kNoCap;
            std::string why;
            RgbaImage decoded;
            PalettePool own;
            level.ok = encoder.encode(t.picture, level.cap, TextureFormat::Tex4x4, level.texture, why) &&
                       decodeTexture(level.texture, decoded, why) &&
                       buildPalettePool({&level.texture}, PoolMode::Palettes, own, why);
            if (!level.ok)
            {
                std::fprintf(stderr, "%s at %d: %s\n", t.name.c_str(), level.cap, why.c_str());
                continue;
            }
            level.error = squaredError(t.picture, decoded);
            level.apart = own.palette.size();
        }
    };
    std::vector<std::thread> pool;
    for (unsigned i = 0; i < std::max(1u, threads); ++i)
        pool.emplace_back(worker);
    for (std::thread &th : pool)
        th.join();
    textures.erase(std::remove_if(textures.begin(), textures.end(),
                                  [](const Texture &t)
                                  {
                                      for (const Level &l : t.levels)
                                          if (!l.ok)
                                              return true;
                                      return false;
                                  }),
                   textures.end());
    int same = 0;
    for (Texture &t : textures)
    {
        std::vector<std::uint8_t> staged;
        CookedTexture today;
        hldata::TextureHeader header;
        if (readFile(stagedFile(t.name), staged, error) && unpackTexture(staged, today, header))
            t.sameAsStage = today.palette == t.levels[kToday].texture.palette &&
                            today.index == t.levels[kToday].texture.index &&
                            today.texels == t.levels[kToday].texture.texels;
        same += t.sameAsStage ? 1 : 0;
    }

    // What each texture's error counts for: its texels (every texel alike),
    // or the area of the map's faces it is drawn on (what is seen).
    {
        const TextureNeeds needs = textureNeeds(bsp, analyseBrushes(bsp, entities), findHiddenTextures(bsp, wads));
        for (Texture &t : textures)
            for (std::size_t i = 0; i < bsp.textures.size() && i < needs.opaqueArea.size(); ++i)
                if (bsp.textures[i].name == t.lump)
                    t.area += needs.opaqueArea[i];
    }
    double allArea = 0;
    for (const Texture &t : textures)
        allArea += t.area;
    auto mse = [](const Texture &t, int l) { return t.levels[l].error / (3.0 * t.width * t.height); };
    auto texelWeight = [](const Texture &t) { return 3.0 * t.width * t.height; };
    auto areaWeight = [&](const Texture &t) { return std::max(t.area, 1e-6 * allArea); };
    auto weightedPsnr = [&](const std::vector<int> &at, bool byArea)
    {
        double sum = 0, weights = 0;
        for (std::size_t t = 0; t < textures.size(); ++t)
        {
            const double w = byArea ? areaWeight(textures[t]) : texelWeight(textures[t]);
            sum += w * mse(textures[t], at[t]);
            weights += w;
        }
        return psnr(sum / weights, 1.0);
    };
    auto texturePsnr = [&](const Texture &t, int l) { return psnr(mse(t, l), 1.0); };
    // What the console gives the palettes: each rounded to 4 (the pool
    // saves nothing worth having: pack --palettes).
    auto paletteSum = [&](const std::vector<int> &at)
    {
        std::size_t sum = 0;
        for (std::size_t t = 0; t < textures.size(); ++t)
            sum += (textures[t].levels[at[t]].texture.palette.size() + 3) & ~static_cast<std::size_t>(3);
        return sum;
    };
    const std::vector<int> today(textures.size(), kToday);
    const std::size_t todaySum = paletteSum(today), todayPool = poolBytes(textures, today);

    std::FILE *summary = std::fopen((out / "summary.txt").string().c_str(), "w");
    auto both = [&](const char *format, auto... values)
    {
        std::printf(format, values...);
        if (summary != nullptr)
            std::fprintf(summary, format, values...);
    };
    both("%s: %zu textures, %d encoded at their cap exactly as staged; palettes %zu bytes (one pool %zu); "
         "budget for a resident pool %zu\n",
         map.c_str(), textures.size(), same, todaySum, todayPool, budget);
    both("  %-10s %10s %12s %10s\n", "caps", "palettes", "PSNR texels", "PSNR area");
    for (int l = 0; l < kLevels; ++l)
    {
        const std::vector<int> at(textures.size(), l);
        char label[16];
        if (l < kLevels - 1)
            std::snprintf(label, sizeof(label), "x%.2g", kFactors[l]);
        else
            std::snprintf(label, sizeof(label), "no cap");
        both("  %-10s %10zu %12.2f %10.2f\n", label, paletteSum(at), weightedPsnr(at, false), weightedPsnr(at, true));
    }

    // Today's palette memory shared out again: every texture from half its
    // cap, then the step buying the most weighted error per byte, until the
    // palettes come to what they do today. `most`: no palette above it.
    // `guarded`: no texture under 16 colours (the cook's least today) nor
    // more than 1 dB worse than today.
    auto rebalance = [&](bool byArea, int most, bool guarded)
    {
        std::vector<int> level(textures.size(), 0);
        for (std::size_t t = 0; guarded && t < textures.size(); ++t)
        {
            const Texture &x = textures[t];
            while (level[t] < kToday && (x.levels[level[t]].cap < std::min(16, x.cap) ||
                                         texturePsnr(x, level[t]) < texturePsnr(x, kToday) - 1.0))
                ++level[t];
        }
        std::vector<char> frozen(textures.size(), 0);
        std::size_t bytes = paletteSum(level);
        for (;;)
        {
            int best = -1;
            double bestRate = -1;
            for (std::size_t t = 0; t < textures.size(); ++t)
            {
                const Texture &x = textures[t];
                if (frozen[t] || level[t] + 1 >= kLevels || x.levels[level[t] + 1].cap > most)
                    continue;
                const double w = byArea ? areaWeight(x) : texelWeight(x);
                const double gain = w * (mse(x, level[t]) - mse(x, level[t] + 1));
                const auto size = [&](int l) { return double((x.levels[l].texture.palette.size() + 3) & ~std::size_t(3)); };
                const double cost = std::max(4.0, size(level[t] + 1) - size(level[t]));
                if (gain > 0 && gain / cost > bestRate)
                {
                    bestRate = gain / cost;
                    best = static_cast<int>(t);
                }
            }
            if (best < 0)
                break;
            ++level[best];
            const std::size_t now = paletteSum(level);
            if (now > todaySum)
            {
                --level[best];
                frozen[best] = 1;
                continue;
            }
            bytes = now;
        }
        (void)bytes;
        return level;
    };
    struct Config
    {
        const char *name;
        bool byArea;
        int most;
        bool guarded;
        std::vector<int> level;
    };
    Config configs[] = {{"texels", false, kNoCap, false, {}},
                        {"texels<=512", false, 512, false, {}},
                        {"area", true, kNoCap, false, {}},
                        {"area<=512", true, 512, false, {}},
                        {"texels<=512g", false, 512, true, {}},
                        {"area<=512g", true, 512, true, {}}};
    both("  rebalanced within today's %zu bytes:\n", todaySum);
    both("  %-12s %10s %12s %10s %8s %10s %8s %10s\n", "weighed by", "palettes", "PSNR texels", "PSNR area", "fewer",
         "worst dB", "more", "best dB");
    both("  %-12s %10zu %12.2f %10.2f\n", "(today)", todaySum, weightedPsnr(today, false), weightedPsnr(today, true));
    for (Config &c : configs)
    {
        c.level = rebalance(c.byArea, c.most, c.guarded);
        int fewer = 0, more = 0;
        double worst = 0, best = 0;
        for (std::size_t t = 0; t < textures.size(); ++t)
        {
            const double d = texturePsnr(textures[t], c.level[t]) - texturePsnr(textures[t], kToday);
            if (c.level[t] < kToday)
                ++fewer;
            if (c.level[t] > kToday)
                ++more;
            worst = std::min(worst, d);
            best = std::max(best, d);
        }
        both("  %-12s %10zu %12.2f %10.2f %8d %10.2f %8d %10.2f\n", c.name, paletteSum(c.level),
             weightedPsnr(c.level, false), weightedPsnr(c.level, true), fewer, worst, more, best);
    }

    // Who gains and who loses, for the two that matter: the first study's
    // choice (texels, no cap) and the likely plan (area, at most 512).
    fs::create_directories(out / "crops");
    auto crop = [&](const Texture &t, int from, int to, bool loser, const std::string &tag)
    {
        RgbaImage before, after;
        if (!decodeTexture(t.levels[from].texture, before, error) || !decodeTexture(t.levels[to].texture, after, error))
            return;
        const int w = std::min(64, t.width), h = std::min(64, t.height);
        int bx = 0, by = 0;
        double most = -1e300;
        for (int y = 0; y + h <= t.height; y += 8)
            for (int x = 0; x + w <= t.width; x += 8)
            {
                double drop = squaredError(t.picture, before, x, y, w, h) - squaredError(t.picture, after, x, y, w, h);
                if (loser)
                    drop = -drop;
                if (drop > most)
                {
                    most = drop;
                    bx = x;
                    by = y;
                }
            }
        RgbaImage image;
        image.width = w * 4 * 3 + 8;
        image.height = h * 4;
        image.rgba.assign(static_cast<std::size_t>(image.width) * image.height * 4, 255);
        blit(image, t.picture, bx, by, w, h, 0, 0);
        blit(image, before, bx, by, w, h, w * 4 + 4, 0);
        blit(image, after, bx, by, w, h, w * 8 + 8, 0);
        const fs::path png = out / "crops" / (tag + "_" + map + "_" + fs::path(t.name).stem().string() + ".png");
        if (!writePng(png, image, error))
            std::fprintf(stderr, "%s: %s\n", png.string().c_str(), error.c_str());
    };
    // The ten most drawn, as each choice leaves them.
    {
        std::vector<int> byArea(textures.size());
        for (std::size_t t = 0; t < byArea.size(); ++t)
            byArea[t] = static_cast<int>(t);
        std::sort(byArea.begin(), byArea.end(), [&](int a, int b) { return textures[a].area > textures[b].area; });
        both("  the most drawn: colours and PSNR today, then texels<=512g, area<=512g\n");
        for (int k = 0; k < 10 && k < static_cast<int>(byArea.size()); ++k)
        {
            const int t = byArea[k];
            const Texture &x = textures[t];
            both("    %-28s %3dx%-3d %6.2f%%  %4d %6.2f | %4d %6.2f | %4d %6.2f\n", x.name.c_str(), x.width, x.height,
                 100.0 * x.area / std::max(allArea, 1e-9), x.levels[kToday].texture.paletteColours(),
                 texturePsnr(x, kToday), x.levels[configs[4].level[t]].texture.paletteColours(),
                 texturePsnr(x, configs[4].level[t]), x.levels[configs[5].level[t]].texture.paletteColours(),
                 texturePsnr(x, configs[5].level[t]));
        }
    }
    for (const Config *c : {&configs[4], &configs[5]})
    {
        std::vector<int> order(textures.size());
        for (std::size_t t = 0; t < order.size(); ++t)
            order[t] = static_cast<int>(t);
        auto delta = [&](int t) { return texturePsnr(textures[t], c->level[t]) - texturePsnr(textures[t], kToday); };
        std::sort(order.begin(), order.end(), [&](int a, int b) { return delta(a) > delta(b); });
        for (int side = 0; side < 2; ++side)
        {
            both("  %s, %s:\n", c->name, side == 0 ? "most gained" : "most lost");
            both("    %-28s %7s %7s %11s %15s %s\n", "", "size", "area %", "colours", "PSNR", "");
            for (int k = 0; k < 8 && k < static_cast<int>(order.size()); ++k)
            {
                const int t = side == 0 ? order[k] : order[order.size() - 1 - k];
                const Texture &x = textures[t];
                if ((side == 0) != (delta(t) > 0))
                    break;
                both("    %-28s %3dx%-3d %7.2f %5d->%-5d %6.2f->%-6.2f %s\n", x.name.c_str(), x.width, x.height,
                     100.0 * x.area / std::max(allArea, 1e-9), x.levels[kToday].texture.paletteColours(),
                     x.levels[c->level[t]].texture.paletteColours(), texturePsnr(x, kToday),
                     texturePsnr(x, c->level[t]), x.streamed ? "streamed" : "resident");
                if (k < 4)
                    crop(x, kToday, c->level[t], side == 1,
                         std::string(side == 0 ? "win_" : "lose_") + (c->byArea ? "area" : "texels"));
            }
        }
    }
    if (summary != nullptr)
        std::fclose(summary);
    std::error_code ec;
    fs::remove_all(out / "tmp", ec);
    return 0;
}
