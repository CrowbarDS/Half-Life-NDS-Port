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
//   uniform  the largest factor whose pool fits the budget, for every texture
//   greedy   texture by texture, the step buying the most error per byte of
//            pool, the pool built again exactly after each step
//
// usage: palette_study <game folder> <map> <stage data folder> <out folder> <budget bytes> [threads]
//
// The budget is what the world textures' pool may take of palette memory:
// the report's room less today's sky and skins (pack --palette-csv:
// room - sky_today - skin_today). Out: summary.txt, and crops/ of the four
// textures gaining most (picture | today | after, four times as large).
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
#include "hlds/BspFile.hpp"
#include "hlds/EntityParser.hpp"
#include "hlds/PaletteStudy.hpp"
#include "hlds/TextureCook.hpp"
#include "hlds/TextureEncoder.hpp"
#include "hlds/TextureImage.hpp"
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

    double totalError(const std::vector<Texture> &textures, const std::vector<int> &level)
    {
        double sum = 0;
        for (std::size_t t = 0; t < textures.size(); ++t)
            sum += textures[t].levels[level[t]].error;
        return sum;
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

    // The world's 4x4 textures, each once, with their pictures made again.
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
        if (!readFile(stage / "tex" / fileName, staged, error) || !unpackTexture(staged, today, header) ||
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
        if (readFile(stage / "tex" / t.name, staged, error) && unpackTexture(staged, today, header))
            t.sameAsStage = today.palette == t.levels[kToday].texture.palette &&
                            today.index == t.levels[kToday].texture.index &&
                            today.texels == t.levels[kToday].texture.texels;
        same += t.sameAsStage ? 1 : 0;
    }

    double samples = 0;
    for (const Texture &t : textures)
        samples += 3.0 * t.width * t.height;
    std::vector<int> today(textures.size(), kToday);
    const std::size_t todayPool = poolBytes(textures, today);

    // Uniform: the largest factor that fits.
    std::FILE *summary = std::fopen((out / "summary.txt").string().c_str(), "w");
    auto both = [&](const char *format, auto... values)
    {
        std::printf(format, values...);
        if (summary != nullptr)
            std::fprintf(summary, format, values...);
    };
    both("%s: %zu textures, %d encoded at their cap exactly as staged; budget %zu bytes\n", map.c_str(),
         textures.size(), same, budget);
    both("  %-10s %10s %8s\n", "caps", "pool", "PSNR");
    int uniformBest = -1;
    for (int l = 0; l < kLevels; ++l)
    {
        std::vector<int> at(textures.size(), l);
        const std::size_t bytes = poolBytes(textures, at);
        if (bytes <= budget)
            uniformBest = l;
        char label[16];
        if (l < kLevels - 1)
            std::snprintf(label, sizeof(label), "x%.2g", kFactors[l]);
        else
            std::snprintf(label, sizeof(label), "no cap");
        both("  %-10s %10zu %8.2f%s\n", label, bytes, psnr(totalError(textures, at), samples),
             bytes <= budget ? "" : "  (over)");
    }

    // Greedy, texture by texture.
    // Greedy: from `start`, the step buying the most error per byte of pool,
    // the pool built again exactly after each, until nothing more fits `limit`.
    auto greedy = [&](std::vector<int> level, std::size_t limit, std::size_t &bytesOut)
    {
        std::vector<char> frozen(textures.size(), 0);
        bytesOut = poolBytes(textures, level);
        for (;;)
        {
            int best = -1;
            double bestRate = -1;
            for (std::size_t t = 0; t < textures.size(); ++t)
            {
                if (frozen[t] || level[t] + 1 >= kLevels)
                    continue;
                const Level &now = textures[t].levels[level[t]], &up = textures[t].levels[level[t] + 1];
                const double gain = now.error - up.error;
                const double cost = std::max(1.0, double(up.apart) - double(now.apart));
                if (gain <= 0)
                    continue;
                if (gain / cost > bestRate)
                {
                    bestRate = gain / cost;
                    best = static_cast<int>(t);
                }
            }
            if (best < 0)
                break;
            ++level[best];
            const std::size_t bytes = poolBytes(textures, level);
            if (bytes > limit)
            {
                --level[best];
                frozen[best] = 1;
                continue;
            }
            bytesOut = bytes;
        }
        return level;
    };
    // (a) more colours where the budget leaves room above today's;
    // (b) today's memory shared out again: every texture from half its cap.
    const bool greedyRan = todayPool <= budget;
    std::size_t moreBytes = 0, sameBytes = 0;
    std::vector<int> level = today;
    if (greedyRan)
    {
        level = greedy(today, budget, moreBytes);
        both("  %-10s %10zu %8.2f\n", "greedy", moreBytes, psnr(totalError(textures, level), samples));
    }
    else
        both("  greedy: today's caps are over the budget already (%zu > %zu)\n", todayPool, budget);
    const std::vector<int> rebalanced = greedy(std::vector<int>(textures.size(), 0), todayPool, sameBytes);
    int fewer = 0;
    double worstLoss = 0;
    for (std::size_t t = 0; t < textures.size(); ++t)
    {
        if (rebalanced[t] >= kToday)
            continue;
        ++fewer;
        const double n = 3.0 * textures[t].width * textures[t].height;
        worstLoss = std::max(worstLoss, psnr(textures[t].levels[kToday].error, n) -
                                            psnr(textures[t].levels[rebalanced[t]].error, n));
    }
    both("  %-10s %10zu %8.2f  (today's memory shared out again: %d textures given fewer colours, the worst "
         "losing %.2f dB)\n",
         "rebalanced", sameBytes, psnr(totalError(textures, rebalanced), samples), fewer, worstLoss);
    both("  today's pool of these textures %zu bytes (as they are staged: %s)\n", todayPool,
         same == static_cast<int>(textures.size()) ? "all the same" : "some differ");

    // The textures gaining most under the greedy choice.
    std::vector<int> order(textures.size());
    for (std::size_t t = 0; t < order.size(); ++t)
        order[t] = static_cast<int>(t);
    // (If today's caps are over the budget already, the greedy pass has
    // nothing to give: the textures gaining most when rebalanced are shown.)
    const std::vector<int> shown = greedyRan ? level : rebalanced;
    auto gainOf = [&](int t) { return textures[t].levels[kToday].error - textures[t].levels[shown[t]].error; };
    std::sort(order.begin(), order.end(), [&](int a, int b) { return gainOf(a) > gainOf(b); });
    both("  %-28s %7s %5s %11s %15s %s\n", greedyRan ? "most gained (greedy)" : "most gained (rebalanced)", "size",
         "cap", "colours", "PSNR", "");
    for (std::size_t k = 0; k < order.size() && k < 15; ++k)
    {
        const Texture &t = textures[order[k]];
        const Level &a = t.levels[kToday], &b = t.levels[shown[order[k]]];
        const double n = 3.0 * t.width * t.height;
        both("  %-28s %3dx%-3d %5d %5d->%-5d %6.2f->%-6.2f %s\n", t.name.c_str(), t.width, t.height, t.cap,
             a.texture.paletteColours(), b.texture.paletteColours(), psnr(a.error, n), psnr(b.error, n),
             t.streamed ? "streamed" : "resident");
    }
    if (uniformBest >= 0)
    {
        if (uniformBest < kLevels - 1)
            both("  uniform: every cap x%.2g fits\n", kFactors[uniformBest]);
        else
            both("  uniform: no cap at all fits%s\n", "");
    }
    else
        both("  uniform: not even half of today's caps fit the budget\n");
    if (summary != nullptr)
        std::fclose(summary);

    // Crops of the four that gain most: where in each the error drops most.
    fs::create_directories(out / "crops");
    for (std::size_t k = 0; k < order.size() && k < 4; ++k)
    {
        const Texture &t = textures[order[k]];
        if (gainOf(order[k]) <= 0)
            break;
        RgbaImage before, after;
        if (!decodeTexture(t.levels[kToday].texture, before, error) ||
            !decodeTexture(t.levels[shown[order[k]]].texture, after, error))
            continue;
        const int w = std::min(64, t.width), h = std::min(64, t.height);
        int bx = 0, by = 0;
        double most = -1;
        for (int y = 0; y + h <= t.height; y += 8)
            for (int x = 0; x + w <= t.width; x += 8)
            {
                const double drop = squaredError(t.picture, before, x, y, w, h) - squaredError(t.picture, after, x, y, w, h);
                if (drop > most)
                {
                    most = drop;
                    bx = x;
                    by = y;
                }
            }
        RgbaImage crop;
        crop.width = w * 4 * 3 + 8;
        crop.height = h * 4;
        crop.rgba.assign(static_cast<std::size_t>(crop.width) * crop.height * 4, 255);
        blit(crop, t.picture, bx, by, w, h, 0, 0);
        blit(crop, before, bx, by, w, h, w * 4 + 4, 0);
        blit(crop, after, bx, by, w, h, w * 8 + 8, 0);
        const fs::path png = out / "crops" / (map + "_" + fs::path(t.name).stem().string() + ".png");
        if (!writePng(png, crop, error))
            std::fprintf(stderr, "%s: %s\n", png.string().c_str(), error.c_str());
    }
    std::error_code ec;
    fs::remove_all(out / "tmp", ec);
    return 0;
}
