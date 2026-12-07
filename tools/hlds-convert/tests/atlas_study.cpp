// atlas_study: how much of a model's skin atlas is spent on what is seen, and
// what other ways of laying it out would keep (AtlasStudy.hpp). Not a suite: a
// measure, made before any model's skin changes on the card.
//
// For every model each map names (collectModelNeeds; not what is held, not
// gibs or casings), its atlas is laid out:
//
//   today       as the cook does today (buildAtlas), checked against it
//   base        the same, with what two copies need: rectangles on 8 texels
//               (whole 4 x 4 blocks in the half copy too), a border of 2
//   border4     base, with a border of 4 (2 in the half copy)
//   crop        base, each texture only the box of the texels seen
//   importance  base, each texture scaled for how much of the model it is
//   maxrects    base, packed by free rectangles, a texture may lie on its side
//   skyline     base, packed along a skyline, likewise
//   fine        base, the scale found by halving the gap, not from steps
//   merge       base, a texture the same as another or its mirror kept once
//
// each at the atlas size `base` picks (as the cook picks: the smallest at
// three quarters or better, at most 256 x 256), and for each: the game's seen
// texels it keeps, the smallest atlas that keeps as many as base does, and how
// the seen texels look as the console shows them (encoded as the cook encodes
// a skin, nearest texel), whole and halved.
//
// usage: atlas_study <out folder> <threads> <game folder> <map> [<game folder> <map> ...]
//
// An expansion's models are looked for in its own folder, then in valve/ beside
// it. Out: summary.txt, models.csv, and atlases/ with the encoded atlases of a
// few models (ATLAS_CROPS="scientist,barney", the default) for each way. Those
// are made from the game's own textures: never put them in the repository.

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <map>
#include <mutex>
#include <set>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include "hlds/AtlasStudy.hpp"
#include "hlds/BspFile.hpp"
#include "hlds/EntityCook.hpp"
#include "hlds/EntityParser.hpp"
#include "hlds/MdlFile.hpp"
#include "hlds/ModelCook.hpp"
#include "hlds/TextureEncoder.hpp"
#include "hlds/TextureImage.hpp"

using namespace hlds;
namespace fs = std::filesystem;

namespace
{
    constexpr int kMostTexels = 256 * 256;
    constexpr int kSizes[][2] = {{32, 32}, {64, 32}, {64, 64}, {128, 64}, {128, 128}, {256, 128}, {256, 256}};

    std::vector<AtlasWay> ways()
    {
        std::vector<AtlasWay> out;
        out.push_back(atlasToday());
        out.push_back(atlasBase());
        AtlasWay way = atlasBase();
        way.name = "border4";
        way.border = 4;
        out.push_back(way);
        way = atlasBase();
        way.name = "crop";
        way.crop = true;
        out.push_back(way);
        way = atlasBase();
        way.name = "importance";
        way.importance = true;
        out.push_back(way);
        way = atlasBase();
        way.name = "maxrects";
        way.packer = AtlasPacker::MaxRects;
        way.rotate = true;
        out.push_back(way);
        way = atlasBase();
        way.name = "skyline";
        way.packer = AtlasPacker::Skyline;
        way.rotate = true;
        out.push_back(way);
        way = atlasBase();
        way.name = "fine";
        way.fineScale = true;
        out.push_back(way);
        way = atlasBase();
        way.name = "merge";
        way.merge = true;
        out.push_back(way);
        // The same, each with the scale found finely (against `fine`): what
        // each gains apart from crossing one of the steps.
        const std::size_t stepped = out.size();
        static const char *const kFine[] = {"crop+f", "importance+f", "maxrects+f", "skyline+f", "merge+f"};
        for (std::size_t w = 3, n = 0; w < stepped; ++w)
        {
            if (std::string(out[w].name) == "fine")
                continue;
            way = out[w];
            way.name = kFine[n++];
            way.fineScale = true;
            out.push_back(way);
        }
        return out;
    }

    /// What a way is held against: base, or fine for those with the scale
    /// found finely.
    std::size_t againstOf(const std::vector<AtlasWay> &all, std::size_t w)
    {
        const std::string name = all[w].name;
        if (name.size() < 2 || name.compare(name.size() - 2, 2, "+f") != 0)
            return 1;
        for (std::size_t f = 0; f < all.size(); ++f)
            if (std::string(all[f].name) == "fine")
                return f;
        return 1;
    }

    std::string lower(std::string text)
    {
        for (char &c : text)
            c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        return text;
    }

    fs::path findNoCase(const fs::path &folder, const std::string &relative)
    {
        fs::path at = folder;
        std::stringstream parts(relative);
        std::string part;
        while (std::getline(parts, part, '/'))
        {
            if (part.empty())
                continue;
            std::error_code ec;
            fs::path found;
            for (const auto &entry : fs::directory_iterator(at, ec))
            {
                if (lower(entry.path().filename().string()) == lower(part))
                {
                    found = entry.path();
                    break;
                }
            }
            if (found.empty())
                return {};
            at = found;
        }
        return at;
    }

    struct WayResult
    {
        int width = 0, height = 0;
        double scale = 0;
        double kept = 0, used = 0, unseen = 0;
        int smallest = 0; ///< texels of the smallest atlas keeping what base keeps; 0: none
        AtlasScore full, half;
        bool ok = false;
    };

    struct ModelResult
    {
        std::string name;
        fs::path file;
        int textures = 0;
        int seenTexels = 0, sourceTexels = 0;
        int merged = 0;
        bool todayMatches = false; ///< today's way is the cook's atlas, texel for texel
        std::string error;
        std::vector<WayResult> ways;
    };

    bool encodeAndScore(ITextureEncoder &encoder, const AtlasStudyModel &model, const AtlasLayout &layout,
                        const RgbaImage &picture, int shrink, AtlasScore &score, RgbaImage *decoded, std::string &error)
    {
        CookedTexture encoded;
        RgbaImage shown;
        if (!encoder.encode(picture, kModelSkinColours, TextureFormat::Tex4x4, encoded, error) ||
            !decodeTexture(encoded, shown, error))
            return false;
        score = atlasScore(model, layout, shown, shrink);
        if (decoded != nullptr)
            *decoded = std::move(shown);
        return true;
    }

    void study(ITextureEncoder &encoder, const MdlFile &mdl, const std::vector<AtlasWay> &all, bool crops,
               const fs::path &out, ModelResult &result)
    {
        const AtlasStudyModel model = atlasStudyModel(mdl);
        result.textures = static_cast<int>(model.textures.size());
        for (const AtlasStudyTexture &texture : model.textures)
        {
            if (texture.flat)
                continue;
            result.seenTexels += texture.seenTexels;
            result.sourceTexels += texture.width * texture.height;
            result.merged += texture.sameAs >= 0 ? 1 : 0;
        }

        // Today's way against the cook's own atlas.
        {
            CookedModel cooked;
            ModelCookReport report;
            std::string why;
            const AtlasLayout today = atlasLayout(model, all[0], kMostTexels);
            if (cookModel(mdl, {}, cooked, report, why, kMostTexels) && today.ok())
            {
                const RgbaImage mine = atlasPicture(model, all[0], today);
                result.todayMatches = cooked.atlas.width == mine.width && cooked.atlas.height == mine.height &&
                                      cooked.atlas.rgba == mine.rgba;
            }
        }

        const AtlasLayout base = atlasLayout(model, all[1], kMostTexels);
        if (!base.ok())
        {
            result.error = "no base layout";
            return;
        }
        const double baseKept = atlasKept(model, base);
        result.ways.resize(all.size());
        for (std::size_t w = 0; w < all.size(); ++w)
        {
            const AtlasWay &way = all[w];
            WayResult &r = result.ways[w];
            const AtlasLayout layout = w == 0   ? atlasLayout(model, way, kMostTexels)
                                       : w == 1 ? base
                                                : atlasLayoutAt(model, way, base.width, base.height);
            if (!layout.ok())
                continue;
            r.width = layout.width;
            r.height = layout.height;
            r.scale = layout.scale;
            r.kept = atlasKept(model, layout);
            r.used = atlasUsed(layout);
            r.unseen = atlasUnseen(model, layout);
            for (const auto &size : kSizes)
            {
                const AtlasLayout trial = atlasLayoutAt(model, way, size[0], size[1]);
                if (trial.ok() && atlasKept(model, trial) >= baseKept * 0.999)
                {
                    r.smallest = size[0] * size[1];
                    break;
                }
            }
            const RgbaImage picture = atlasPicture(model, way, layout);
            RgbaImage decoded;
            std::string why;
            if (!encodeAndScore(encoder, model, layout, picture, 1, r.full, crops ? &decoded : nullptr, why) ||
                !encodeAndScore(encoder, model, layout, halveImage(picture), 2, r.half, nullptr, why))
            {
                result.error = way.name + std::string(": ") + why;
                continue;
            }
            r.ok = true;
            if (crops)
            {
                fs::create_directories(out / "atlases");
                writePng(out / "atlases" / (result.name + "_" + way.name + ".png"), decoded, why);
            }
        }
    }

    struct Totals
    {
        double kept = 0, baseKept = 0, smallest = 0, baseSmallest = 0, atlas = 0, used = 0, unseen = 0;
        AtlasScore full, half;
        int models = 0, missed = 0;
    };

    void addTo(Totals &totals, const ModelResult &model, std::size_t way, std::size_t against)
    {
        const WayResult &r = model.ways[way];
        const WayResult &base = model.ways[against];
        if (!r.ok || !base.ok)
        {
            ++totals.missed;
            return;
        }
        ++totals.models;
        totals.kept += r.kept;
        totals.baseKept += base.kept;
        totals.smallest += r.smallest != 0 ? r.smallest : r.width * r.height;
        totals.baseSmallest += base.smallest != 0 ? base.smallest : base.width * base.height;
        totals.atlas += static_cast<double>(r.width) * r.height;
        totals.used += r.used;
        totals.unseen += r.unseen;
        totals.full.add(r.full);
        totals.half.add(r.half);
    }

    void printTable(std::FILE *out, const std::vector<AtlasWay> &all, const std::vector<const ModelResult *> &models)
    {
        std::fprintf(out, "  %-13s %6s %9s %8s %7s %8s %9s %7s %7s %7s %7s\n", "way", "models", "kept", "vs ref",
                     "fill", "unseen", "smallest", "vs ref", "PSNR", "half", "wPSNR");
        for (std::size_t w = 0; w < all.size(); ++w)
        {
            Totals t;
            for (const ModelResult *model : models)
                addTo(t, *model, w, againstOf(all, w));
            if (t.models == 0)
                continue;
            std::fprintf(out, "  %-13s %6d %9.0f %+7.1f%% %6.1f%% %7.1f%% %9.0f %+6.1f%% %7.2f %7.2f %7.2f\n",
                         all[w].name, t.models, t.kept, 100.0 * (t.kept / t.baseKept - 1), 100.0 * t.used / t.atlas,
                         100.0 * t.unseen / t.atlas, t.smallest, 100.0 * (t.smallest / t.baseSmallest - 1),
                         t.full.psnr(), t.half.psnr(), t.full.weightedPsnr());
        }
    }
} // namespace

int main(int argc, char **argv)
{
    if (argc < 5 || (argc - 3) % 2 != 0)
    {
        std::fprintf(stderr,
                     "usage: atlas_study <out folder> <threads> <game folder> <map> [<game folder> <map> ...]\n");
        return 2;
    }
    const fs::path out = argv[1];
    const unsigned threads = std::max(1, std::atoi(argv[2]));
    fs::create_directories(out);

    std::set<std::string> crops;
    {
        const char *list = std::getenv("ATLAS_CROPS");
        std::stringstream names(list != nullptr ? list : "scientist,barney");
        std::string name;
        while (std::getline(names, name, ','))
            if (!name.empty())
                crops.insert(lower(name));
    }

    // The maps' models, each file once.
    struct MapModels
    {
        std::string map;
        std::vector<std::size_t> models;
    };
    std::vector<MapModels> maps;
    std::vector<ModelResult> results;
    std::map<std::string, std::size_t> known;
    for (int a = 3; a + 1 < argc; a += 2)
    {
        const fs::path game = argv[a];
        const std::string map = argv[a + 1];
        BspFile bsp;
        std::vector<Entity> entities;
        std::string error;
        if (!bsp.load(game / "maps" / (map + ".bsp"), error) || !parseEntities(bsp.entities, entities, error))
        {
            std::fprintf(stderr, "%s does not load: %s\n", map.c_str(), error.c_str());
            return 1;
        }
        MapModels mine;
        mine.map = map;
        for (const ModelNeed &need : collectModelNeeds(entities))
        {
            const std::string name = lower(need.name);
            if (need.held || name.rfind("v_", 0) == 0 || name.rfind("w_", 0) == 0 || name.rfind("p_", 0) == 0 ||
                name.find("gib") != std::string::npos || name.find("shell") != std::string::npos)
                continue;
            fs::path file = findNoCase(game, need.file);
            if (file.empty())
                file = findNoCase(game.parent_path() / "valve", need.file);
            if (file.empty())
            {
                std::fprintf(stderr, "%s: %s not found\n", map.c_str(), need.file.c_str());
                continue;
            }
            const std::string key = fs::weakly_canonical(file).string();
            auto found = known.find(key);
            if (found == known.end())
            {
                found = known.insert({key, results.size()}).first;
                results.emplace_back();
                results.back().name = name;
                results.back().file = file;
            }
            if (std::find(mine.models.begin(), mine.models.end(), found->second) == mine.models.end())
                mine.models.push_back(found->second);
        }
        maps.push_back(std::move(mine));
    }

    const fs::path ptexconv = findPtexconv({});
    if (ptexconv.empty())
    {
        std::fprintf(stderr, "ptexconv was not found\n");
        return 1;
    }
    setEncodeThreads(threads);
    PtexconvEncoder encoder(ptexconv, out / "tmp");
    const std::vector<AtlasWay> all = ways();

    std::atomic<std::size_t> next{0};
    std::mutex said;
    std::vector<std::thread> workers;
    for (unsigned w = 0; w < threads; ++w)
        workers.emplace_back(
            [&]()
            {
                for (std::size_t m = next++; m < results.size(); m = next++)
                {
                    ModelResult &result = results[m];
                    MdlFile mdl;
                    std::string error;
                    if (!mdl.load(result.file, error))
                    {
                        result.error = "does not load: " + error;
                        continue;
                    }
                    study(encoder, mdl, all, crops.count(result.name) != 0, out, result);
                    const std::lock_guard<std::mutex> lock(said);
                    std::fprintf(stderr, "[%zu/%zu] %s%s\n", m + 1, results.size(), result.name.c_str(),
                                 result.error.empty() ? "" : (" -- " + result.error).c_str());
                }
            });
    for (std::thread &worker : workers)
        worker.join();

    // models.csv: a row a model a way.
    if (std::FILE *csv = std::fopen((out / "models.csv").string().c_str(), "w"))
    {
        std::fprintf(csv, "maps,model,textures,source_texels,seen_texels,merged,today_matches_cook,way,width,height,"
                          "scale,kept,used,unseen,smallest,psnr_full,psnr_half,wpsnr_full,wpsnr_half\n");
        for (std::size_t m = 0; m < results.size(); ++m)
        {
            const ModelResult &r = results[m];
            std::string in;
            for (const MapModels &map : maps)
                if (std::find(map.models.begin(), map.models.end(), m) != map.models.end())
                    in += (in.empty() ? "" : " ") + map.map;
            for (std::size_t w = 0; w < r.ways.size(); ++w)
            {
                const WayResult &way = r.ways[w];
                if (!way.ok)
                    continue;
                std::fprintf(csv, "%s,%s,%d,%d,%d,%d,%d,%s,%d,%d,%.4f,%.0f,%.0f,%.0f,%d,%.3f,%.3f,%.3f,%.3f\n",
                             in.c_str(), r.name.c_str(), r.textures, r.sourceTexels, r.seenTexels, r.merged,
                             r.todayMatches ? 1 : 0, all[w].name, way.width, way.height, way.scale, way.kept, way.used,
                             way.unseen, way.smallest, way.full.psnr(), way.half.psnr(), way.full.weightedPsnr(),
                             way.half.weightedPsnr());
            }
        }
        std::fclose(csv);
    }

    // summary.txt: each map, then all of them.
    std::FILE *summary = std::fopen((out / "summary.txt").string().c_str(), "w");
    for (std::FILE *to : {stdout, summary})
    {
        if (to == nullptr)
            continue;
        std::fprintf(to, "Atlas packing study. kept: the game's seen texels the atlas keeps (all at the size base "
                         "picks), and against what (vs ref: base; the +f ways, the scale found finely, against fine); fill: atlas texels holding a texture; unseen: atlas texels holding texels no "
                         "triangle reaches; smallest: atlas texels of the smallest atlas keeping what base keeps; "
                         "PSNR over the seen texels as the console shows them (encoded, nearest), whole and halved; "
                         "wPSNR weighed by how much each is seen.\n\n");
        int matches = 0, studied = 0;
        for (const ModelResult &r : results)
        {
            studied += r.ways.empty() ? 0 : 1;
            matches += r.todayMatches ? 1 : 0;
        }
        std::fprintf(to, "today's way is the cook's atlas, texel for texel, for %d of %d models\n\n", matches, studied);
        std::vector<const ModelResult *> every;
        for (const MapModels &map : maps)
        {
            std::vector<const ModelResult *> mine;
            for (std::size_t m : map.models)
                if (!results[m].ways.empty())
                    mine.push_back(&results[m]);
            std::fprintf(to, "%s (%zu models)\n", map.map.c_str(), mine.size());
            printTable(to, all, mine);
            std::fprintf(to, "\n");
        }
        for (const ModelResult &r : results)
            if (!r.ways.empty())
                every.push_back(&r);
        std::fprintf(to, "all maps (%zu models, each once)\n", every.size());
        printTable(to, all, every);

        // Per way, the models gaining and losing most kept texels.
        std::fprintf(to, "\nper way, most and least kept against its reference (base; fine for the +f ways) (model: kept change, PSNR change)\n");
        for (std::size_t w = 2; w < all.size(); ++w) // (not today, nor base itself)
        {
            const std::size_t ref = againstOf(all, w);
            std::vector<std::pair<double, const ModelResult *>> gains;
            for (const ModelResult *r : every)
            {
                if (!r->ways[w].ok || !r->ways[ref].ok || r->ways[ref].kept <= 0)
                    continue;
                gains.push_back({r->ways[w].kept / r->ways[ref].kept - 1, r});
            }
            std::sort(gains.begin(), gains.end(),
                      [](const auto &a, const auto &b) { return a.first > b.first; });
            std::fprintf(to, "  %-13s", all[w].name);
            for (std::size_t g = 0; g < gains.size() && g < 3; ++g)
                std::fprintf(to, " %s %+.0f%% %+.2f dB;", gains[g].second->name.c_str(), 100 * gains[g].first,
                             gains[g].second->ways[w].full.psnr() - gains[g].second->ways[ref].full.psnr());
            std::fprintf(to, " ...");
            for (std::size_t g = gains.size() > 2 ? gains.size() - 2 : 0; g < gains.size(); ++g)
                std::fprintf(to, " %s %+.0f%% %+.2f dB;", gains[g].second->name.c_str(), 100 * gains[g].first,
                             gains[g].second->ways[w].full.psnr() - gains[g].second->ways[ref].full.psnr());
            std::fprintf(to, "\n");
        }
    }
    if (summary != nullptr)
        std::fclose(summary);
    return 0;
}
