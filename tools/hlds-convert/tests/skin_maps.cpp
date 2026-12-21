// skin_maps: what other ways of laying out a person's skin would give each
// map (the texture and skin study's second part). Not a suite: a measure, made
// before any skin changes on the card.
//
// For every map of a cook's stage folder and every model its actors wear, the
// skin is laid out at the size that map's cook gave it, each of these ways:
//
//   today       the cook's (ModelAtlas.cpp, done again here and checked
//               against it): one scale for all, the head's textures at twice
//               it, free rectangles by the best short side fit
//   best5       the same, with the free rectangles' five fits each tried
//               (best short side, best long side, best area, bottom left,
//               contact point; a tie to the first in that order)
//   density     each texture at the scale that gives it as many texels a
//               unit of the model as every other (none above the game's)
//   density2    the same, the head's at twice the body's
//   used        today's, with only the textures the map's actors can wear:
//               the heads their bodies give (all of them where the map asks
//               for any: "body" -1, a soldier's "head" -1; and a soldier's
//               squad leader's), every sub-model of the other body parts
//               (a gun drawn, a needle), the skin families they start in (all
//               of them for one that blinks)
//   used+near   the same, with what the maps next to it (a changelevel
//               either way) can send along
//   used+best5, used+density2: both together
//   rolled      used, with a random head's the one the cook rolled for it
//               (the same every cook) rather than every head
//   rolled+density2
//
// For each: the scale (1024ths; for the density ways the body's mean), the
// body's share of the skin's texels, the body's texels a unit (the full skin
// and its resident half; a DS and a DSi have the same files, the DSi reads
// the full one sooner), the head's, and what the map's own skins would cost on
// the card (the used ways make a skin of its own for a map).
//
// usage: skin_maps <out.csv> <stage data folder> <game folder> [<map> ...]
//
// The stage folder is a cook's (<card>-stage/_nds/hl_nds/data, or the
// converter's cache): maps/<map>.hlm and .ent, mdl/<map>/<model>.hmd.

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "../../../shared/HlLevelReader.hpp"
#include "../../../shared/HlModel.hpp"
#include "hlds/AtlasStudy.hpp"
#include "hlds/EntityCook.hpp"
#include "hlds/EntityParser.hpp"
#include "hlds/MdlFile.hpp"
#include "hlds/ModelAtlas.hpp"
#include "hlds/ModelCook.hpp"
#include "hlds/ModelMesh.hpp"

namespace fs = std::filesystem;
using namespace hlds;

namespace
{
    std::string lower(std::string text)
    {
        for (char &c : text)
            c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        return text;
    }

    bool readAll(const fs::path &path, std::vector<std::uint8_t> &out)
    {
        FILE *f = std::fopen(path.string().c_str(), "rb");
        if (f == nullptr)
            return false;
        std::fseek(f, 0, SEEK_END);
        out.resize(static_cast<std::size_t>(std::ftell(f)));
        std::fseek(f, 0, SEEK_SET);
        const bool ok = std::fread(out.data(), 1, out.size(), f) == out.size();
        std::fclose(f);
        return ok;
    }

    fs::path findModel(const fs::path &game, const std::string &name)
    {
        for (const fs::path &folder : {game / "models", game.parent_path() / "valve" / "models"})
        {
            std::error_code ec;
            for (const auto &entry : fs::directory_iterator(folder, ec))
            {
                if (lower(entry.path().filename().string()) == name + ".mdl")
                    return entry.path();
            }
        }
        return {};
    }

    // ---- the packer: the cook's (ModelAtlas.cpp), with the other fits

    enum Fit
    {
        kShortSide,
        kLongSide,
        kArea,
        kBottomLeft,
        kContact,
        kFits
    };
    const char *const kFitNames[kFits] = {"short", "long", "area", "bottomleft", "contact"};

    struct Box
    {
        int w = 0, h = 0;
    };
    struct Free
    {
        int x, y, w, h;
    };

    int overlap(int a0, int a1, int b0, int b1) { return std::max(0, std::min(a1, b1) - std::max(a0, b0)); }

    bool pack(const std::vector<Box> &boxes, int width, int height, Fit fit, std::vector<Free> *placed = nullptr)
    {
        std::vector<int> order;
        for (std::size_t i = 0; i < boxes.size(); ++i)
            if (boxes[i].w > 0)
                order.push_back(static_cast<int>(i));
        std::sort(order.begin(), order.end(),
                  [&](int a, int b)
                  {
                      const Box &p = boxes[static_cast<std::size_t>(a)], &q = boxes[static_cast<std::size_t>(b)];
                      const int sp = std::max(p.w, p.h), sq = std::max(q.w, q.h);
                      if (sp != sq)
                          return sp > sq;
                      if (p.w * p.h != q.w * q.h)
                          return p.w * p.h > q.w * q.h;
                      if (p.w != q.w)
                          return p.w > q.w;
                      return a < b;
                  });
        std::vector<Free> free = {{0, 0, width, height}}, next, used;
        for (int i : order)
        {
            const Box &box = boxes[static_cast<std::size_t>(i)];
            bool found = false;
            long long bestA = 0, bestB = 0;
            Free best = {0, 0, 0, 0};
            bool bestRotated = false;
            for (const Free &f : free)
            {
                for (int turn = 0; turn < (box.w == box.h ? 1 : 2); ++turn)
                {
                    const int w = turn ? box.h : box.w, h = turn ? box.w : box.h;
                    if (w > f.w || h > f.h)
                        continue;
                    const int shortSide = std::min(f.w - w, f.h - h), longSide = std::max(f.w - w, f.h - h);
                    long long a = 0, b = 0; // (the smaller the better)
                    switch (fit)
                    {
                    case kShortSide: a = shortSide, b = longSide; break;
                    case kLongSide: a = longSide, b = shortSide; break;
                    case kArea: a = static_cast<long long>(f.w) * f.h - static_cast<long long>(w) * h, b = shortSide; break;
                    case kBottomLeft: a = f.y + h, b = f.x; break;
                    case kContact:
                    {
                        long long contact = 0;
                        if (f.x == 0 || f.x + w == width)
                            contact += h;
                        if (f.y == 0 || f.y + h == height)
                            contact += w;
                        for (const Free &u : used)
                        {
                            if (u.x == f.x + w || u.x + u.w == f.x)
                                contact += overlap(u.y, u.y + u.h, f.y, f.y + h);
                            if (u.y == f.y + h || u.y + u.h == f.y)
                                contact += overlap(u.x, u.x + u.w, f.x, f.x + w);
                        }
                        a = -contact, b = shortSide;
                        break;
                    }
                    default: break;
                    }
                    const bool better =
                        !found || a < bestA ||
                        (a == bestA &&
                         (b < bestB || (b == bestB && (f.y < best.y || (f.y == best.y && (f.x < best.x ||
                                                                                          (f.x == best.x && turn == 0 &&
                                                                                           bestRotated)))))));
                    if (better)
                    {
                        found = true;
                        bestA = a, bestB = b;
                        best = {f.x, f.y, w, h};
                        bestRotated = turn != 0;
                    }
                }
            }
            if (!found)
                return false;
            used.push_back(best);
            next.clear();
            for (const Free &f : free)
            {
                if (best.x >= f.x + f.w || best.x + best.w <= f.x || best.y >= f.y + f.h || best.y + best.h <= f.y)
                {
                    next.push_back(f);
                    continue;
                }
                if (best.x > f.x)
                    next.push_back({f.x, f.y, best.x - f.x, f.h});
                if (best.x + best.w < f.x + f.w)
                    next.push_back({best.x + best.w, f.y, f.x + f.w - best.x - best.w, f.h});
                if (best.y > f.y)
                    next.push_back({f.x, f.y, f.w, best.y - f.y});
                if (best.y + best.h < f.y + f.h)
                    next.push_back({f.x, best.y + best.h, f.w, f.y + f.h - best.y - best.h});
            }
            free.clear();
            for (std::size_t a = 0; a < next.size(); ++a)
            {
                bool within = false;
                for (std::size_t b = 0; b < next.size() && !within; ++b)
                {
                    if (a == b)
                        continue;
                    const Free &p = next[a], &q = next[b];
                    const bool in = p.x >= q.x && p.y >= q.y && p.x + p.w <= q.x + q.w && p.y + p.h <= q.y + q.h;
                    const bool same = p.x == q.x && p.y == q.y && p.w == q.w && p.h == q.h;
                    within = in && (!same || b < a);
                }
                if (!within)
                    free.push_back(next[a]);
            }
        }
        if (placed != nullptr)
            *placed = used;
        return true;
    }

    std::int64_t nearest(std::int64_t n, std::int64_t d) { return n >= 0 ? (2 * n + d) / (2 * d) : -((-2 * n + d) / (2 * d)); }
    int scaled(int size, int scale) { return std::max(4, static_cast<int>(nearest(static_cast<std::int64_t>(size) * scale, kAtlasScaleOne))); }

    /// One texture's place in a way: kept or not, its scale (1024ths).
    struct Plan
    {
        std::vector<int> scale; ///< 0: not in the skin
    };

    std::vector<Box> boxesOf(const MdlFile &mdl, const Plan &plan)
    {
        constexpr int mask = kAtlasAlign - 1;
        std::vector<Box> boxes(mdl.textures.size());
        for (std::size_t t = 0; t < mdl.textures.size(); ++t)
        {
            if (plan.scale[t] <= 0)
                continue;
            const int w = scaled(mdl.textures[t].width, plan.scale[t]), h = scaled(mdl.textures[t].height, plan.scale[t]);
            boxes[t] = {(w + 2 * kAtlasBorder + mask) & ~mask, (h + 2 * kAtlasBorder + mask) & ~mask};
        }
        return boxes;
    }

    /// The largest `level` (from `least` to `most`) whose plan fits, by any
    /// of `fits` (the first that does); -1: none.
    template <class MakePlan>
    int largest(const MdlFile &mdl, int width, int height, int least, int most, const std::vector<Fit> &fits,
                MakePlan make, Fit *which)
    {
        auto fitsAt = [&](int level, Fit *got)
        {
            const std::vector<Box> boxes = boxesOf(mdl, make(level));
            for (Fit f : fits)
            {
                if (pack(boxes, width, height, f))
                {
                    if (got != nullptr)
                        *got = f;
                    return true;
                }
            }
            return false;
        };
        Fit got = fits.front();
        if (fitsAt(most, &got))
        {
            if (which != nullptr)
                *which = got;
            return most;
        }
        if (!fitsAt(least, &got))
            return -1;
        int ok = least, bad = most;
        while (bad - ok > 1)
        {
            const int mid = (ok + bad) / 2;
            if (fitsAt(mid, nullptr))
                ok = mid;
            else
                bad = mid;
        }
        fitsAt(ok, &got);
        if (which != nullptr)
            *which = got;
        return ok;
    }

    // ---- what a model's textures cover

    struct ModelInfo
    {
        MdlFile mdl;
        AtlasStudyModel study;
        std::vector<bool> head;          ///< a texture of the head (the cook's)
        std::vector<double> gameTpu;     ///< the game's texels a unit, by texture (0: not seen)
        std::vector<int> headPart;       ///< body parts holding heads (more than one sub-model, a head's texture)
        bool ok = false;
    };

    void textureOfMeshes(const MdlFile &mdl, const MdlSubModel &sub, const std::vector<int> &families,
                         std::vector<bool> &used)
    {
        for (const MdlMesh &mesh : sub.meshes)
        {
            for (int f : families)
            {
                int t = mesh.skinRef;
                if (!mdl.skins.empty())
                {
                    const std::vector<int> &skin = mdl.skins[static_cast<std::size_t>(std::min<std::size_t>(f, mdl.skins.size() - 1))];
                    t = mesh.skinRef >= 0 && mesh.skinRef < static_cast<int>(skin.size()) ? skin[static_cast<std::size_t>(mesh.skinRef)] : -1;
                }
                if (t >= 0 && t < static_cast<int>(used.size()))
                    used[static_cast<std::size_t>(t)] = true;
            }
        }
    }

    ModelInfo loadInfo(const fs::path &game, const std::string &name)
    {
        ModelInfo info;
        const fs::path file = findModel(game, name);
        std::string error;
        if (file.empty() || !info.mdl.load(file, error) || info.mdl.textures.empty())
            return info;
        info.study = atlasStudyModel(info.mdl);
        info.head = modelHeadTextures(info.mdl);
        info.gameTpu.assign(info.mdl.textures.size(), 0);
        for (std::size_t t = 0; t < info.mdl.textures.size(); ++t)
        {
            const AtlasStudyTexture &s = info.study.textures[t];
            if (s.area > 0 && s.seenTexels > 0)
                info.gameTpu[t] = std::sqrt(s.seenTexels / s.area);
        }
        for (std::size_t p = 0; p < info.mdl.bodyParts.size(); ++p)
        {
            const MdlBodyPart &part = info.mdl.bodyParts[p];
            if (part.models.size() < 2)
                continue;
            std::vector<bool> used(info.mdl.textures.size(), false);
            for (const MdlSubModel &sub : part.models)
                textureOfMeshes(info.mdl, sub, {0}, used);
            bool head = false;
            for (std::size_t t = 0; t < used.size(); ++t)
                head = head || (used[t] && t < info.head.size() && info.head[t]);
            if (head)
                info.headPart.push_back(static_cast<int>(p));
        }
        info.ok = true;
        return info;
    }

    /// What one map's actors of a model can wear.
    struct Wear
    {
        std::set<int> bodies;
        std::set<int> skins;
        bool anyHead = false;   ///< a map's random head
        bool blinks = false;    ///< a skin that changes as it plays
        bool leader = false;    ///< a soldier: a squad's leader takes head 1
    };

    std::vector<bool> usedTextures(const ModelInfo &info, const Wear &wear)
    {
        const MdlFile &mdl = info.mdl;
        std::vector<int> families;
        const int count = std::max<int>(1, static_cast<int>(mdl.skins.size()));
        for (int f = 0; f < count; ++f)
            if (wear.blinks || wear.skins.count(f) || wear.skins.empty())
                families.push_back(f);
        std::vector<bool> used(mdl.textures.size(), false);
        for (std::size_t p = 0; p < mdl.bodyParts.size(); ++p)
        {
            const MdlBodyPart &part = mdl.bodyParts[p];
            const bool heads = std::find(info.headPart.begin(), info.headPart.end(), static_cast<int>(p)) != info.headPart.end();
            const int n = static_cast<int>(part.models.size());
            for (int m = 0; m < n; ++m)
            {
                bool keep = !heads || wear.anyHead || wear.bodies.empty();
                for (int body : wear.bodies)
                    keep = keep || (body / std::max(1, part.base)) % n == m;
                keep = keep || (wear.leader && m == 1);
                if (keep)
                    textureOfMeshes(mdl, part.models[static_cast<std::size_t>(m)], families, used);
            }
        }
        return used;
    }

    struct Result
    {
        double scale = 0;      ///< 1024ths (mean over the body's textures, by area)
        double bodyShare = 0;  ///< of the skin's texels holding a texture
        double bodyTpu = 0;    ///< full skin, by area
        double headTpu = 0;
        int textures = 0;
        const char *fit = "";
        bool ok = false;
    };

    /// Whether the heads `wear` keeps (the cook's rolled ones) hold the
    /// head `body` names.
    bool headKept(const ModelInfo &info, const Wear &wear, int body)
    {
        if (wear.bodies.empty())
            return true;
        for (int p : info.headPart)
        {
            const MdlBodyPart &part = info.mdl.bodyParts[static_cast<std::size_t>(p)];
            const int n = static_cast<int>(part.models.size());
            const int want = (body / std::max(1, part.base)) % n;
            bool kept = wear.leader && want == 1;
            for (int b : wear.bodies)
                kept = kept || (b / std::max(1, part.base)) % n == want;
            if (!kept)
                return false;
        }
        return true;
    }

    Result measure(const ModelInfo &info, const Plan &plan, Fit fit)
    {
        Result r;
        r.ok = true;
        r.fit = kFitNames[fit];
        double bodyTexels = 0, allTexels = 0, bodyArea = 0, headArea = 0, bodyTpu = 0, headTpu = 0, bodyScale = 0;
        for (std::size_t t = 0; t < info.mdl.textures.size(); ++t)
        {
            if (plan.scale[t] <= 0)
                continue;
            ++r.textures;
            const MdlTexture &tex = info.mdl.textures[t];
            const double w = scaled(tex.width, plan.scale[t]), h = scaled(tex.height, plan.scale[t]);
            allTexels += w * h;
            const double area = info.study.textures[t].area;
            if (info.gameTpu[t] <= 0)
                continue;
            const double tpu = info.gameTpu[t] * std::sqrt((w / tex.width) * (h / tex.height));
            if (info.head[t])
            {
                headArea += area;
                headTpu += tpu * area;
            }
            else
            {
                bodyTexels += w * h;
                bodyArea += area;
                bodyTpu += tpu * area;
                bodyScale += plan.scale[t] * area;
            }
        }
        r.bodyShare = allTexels > 0 ? bodyTexels / allTexels : 0;
        r.bodyTpu = bodyArea > 0 ? bodyTpu / bodyArea : 0;
        r.headTpu = headArea > 0 ? headTpu / headArea : 0;
        r.scale = bodyArea > 0 ? bodyScale / bodyArea : 0;
        return r;
    }

    Plan uniform(const ModelInfo &info, const std::vector<bool> &used, int scale)
    {
        Plan p;
        p.scale.assign(info.mdl.textures.size(), 0);
        for (std::size_t t = 0; t < p.scale.size(); ++t)
            if (used[t])
                p.scale[t] = info.head[t] ? std::min(kAtlasScaleOne, 2 * scale) : scale;
        return p;
    }

    /// `level`: the body's texels a unit, in 1024ths.
    Plan density(const ModelInfo &info, const std::vector<bool> &used, int level, bool headTwice)
    {
        Plan p;
        p.scale.assign(info.mdl.textures.size(), 0);
        for (std::size_t t = 0; t < p.scale.size(); ++t)
        {
            if (!used[t])
                continue;
            if (info.gameTpu[t] <= 0)
            {
                p.scale[t] = kAtlasScaleLeast; // (nothing reaches it)
                continue;
            }
            const double want = level / 1024.0 * (headTwice && info.head[t] ? 2 : 1);
            p.scale[t] = std::clamp(static_cast<int>(std::lround(want / info.gameTpu[t] * kAtlasScaleOne)), 32, kAtlasScaleOne);
        }
        return p;
    }
} // namespace

int main(int argc, char **argv)
{
    if (argc < 4)
    {
        std::fprintf(stderr, "usage: skin_maps <out.csv> <stage data folder> <game folder> [<map> ...]\n");
        return 2;
    }
    const fs::path stage = argv[2], game = argv[3];
    std::vector<std::string> maps;
    for (int a = 4; a < argc; ++a)
        maps.push_back(argv[a]);
    if (maps.empty())
    {
        std::error_code ec;
        for (const auto &entry : fs::directory_iterator(stage / "maps", ec))
            if (entry.path().extension() == ".hlm")
                maps.push_back(entry.path().stem().string());
        std::sort(maps.begin(), maps.end());
    }

    // Every map's actors, and where its changelevels go.
    struct MapWear
    {
        std::map<std::string, Wear> models;
        std::set<std::string> near;
        std::map<std::string, std::pair<int, int>> size; ///< a model's full skin there
        /// Those who may follow the player out (anywhere in the map, as the
        /// cook counts them): model and head.
        std::vector<std::pair<std::string, int>> followers;
    };
    std::map<std::string, MapWear> all;
    std::map<std::string, ModelInfo> infos;
    for (const std::string &map : maps)
    {
        std::vector<std::uint8_t> bytes;
        hldata::LevelView view;
        if (!readAll(stage / "maps" / (map + ".hlm"), bytes) ||
            view.open(bytes.data(), static_cast<std::uint32_t>(bytes.size())) != hldata::LevelError::Ok)
            continue;
        MapWear &mw = all[map];
        for (std::uint32_t i = 0; i < view.actorCount; ++i)
        {
            const hldata::ActorRecord &a = view.actors[i];
            if (a.model >= view.modelRefCount)
                continue;
            char name[25] = {};
            std::copy(view.modelRefs[a.model].name, view.modelRefs[a.model].name + 23, name);
            const std::string model = name;
            if (model.empty() || model[0] == '*' || model.rfind("v_", 0) == 0 || model.rfind("w_", 0) == 0 ||
                model.rfind("p_", 0) == 0)
                continue;
            Wear &w = mw.models[model];
            w.bodies.insert(a.body);
            const auto kind = static_cast<hldata::ActorKind>(a.kind);
            if (keepsSkin(kind))
            {
                const int skin = static_cast<int>(a.item >> hldata::kActorSkinShift) & 0xFF;
                w.skins.insert(skin);
                // (Luther's darker skin: a scientist's third head.)
                if (model == "scientist" && a.body % 4 == 2)
                    w.skins.insert(skin | 1);
            }
            else
                w.blinks = true;
            w.leader = w.leader || kind == hldata::ActorKind::Grunt;
            using K = hldata::ActorKind;
            if (kind == K::Scientist || kind == K::Guard || kind == K::Otis || kind == K::GruntAlly ||
                kind == K::MedicAlly || kind == K::TorchAlly || kind == K::DrillSergeant || kind == K::Recruit)
                mw.followers.emplace_back(model, a.body);
        }
        // The map's random heads, and its ways out.
        std::vector<std::uint8_t> text;
        std::vector<Entity> entities;
        std::string error;
        if (readAll(stage / "maps" / (map + ".ent"), text) &&
            parseEntities(std::string(text.begin(), text.end()), entities, error))
        {
            for (const Entity &e : entities)
            {
                if (lower(std::string(e.value("classname"))) == "trigger_changelevel")
                    mw.near.insert(lower(std::string(e.value("map"))));
                const std::string body = std::string(e.value("body")), head = std::string(e.value("head"));
                const bool random = (!body.empty() && std::atoi(body.c_str()) < 0) || (!head.empty() && std::atoi(head.c_str()) < 0);
                if (!random)
                    continue;
                const std::vector<ModelNeed> needs = collectModelNeeds({e});
                if (!needs.empty() && mw.models.count(needs.front().name))
                    mw.models[needs.front().name].anyHead = true;
            }
        }
        for (auto &[model, w] : mw.models)
        {
            std::vector<std::uint8_t> m;
            hldata::ModelView mv;
            if (readAll(stage / "mdl" / map / (model + ".hmd"), m) &&
                mv.open(m.data(), static_cast<std::uint32_t>(m.size())))
            {
                int w2 = mv.header->atlasWidth, h2 = mv.header->atlasHeight;
                if (mv.header->flags & hldata::kModelSkinHalved)
                    w2 *= 2, h2 *= 2;
                mw.size[model] = {w2, h2};
            }
        }
    }

    FILE *out = std::fopen(argv[1], "w");
    if (out == nullptr)
        return 1;
    std::fprintf(out, "map,model,actors_bodies,skin,way,fit,textures,scale,body_share,body_tpu,body_tpu_half,head_tpu,rows,set,check\n");
    for (const auto &[map, mw] : all)
    {
        for (const auto &[model, wear] : mw.models)
        {
            const auto size = mw.size.find(model);
            if (size == mw.size.end() || size->second.first == 0)
                continue;
            auto it = infos.find(model);
            if (it == infos.end())
                it = infos.emplace(model, loadInfo(game, model)).first;
            const ModelInfo &info = it->second;
            if (!info.ok)
                continue;
            const int width = size->second.first, height = size->second.second;
            const std::vector<bool> every(info.mdl.textures.size(), true);
            Wear near = wear;
            for (const std::string &other : mw.near)
            {
                const auto o = all.find(other);
                if (o == all.end())
                    continue;
                const auto ow = o->second.models.find(model);
                if (ow == o->second.models.end())
                    continue;
                near.bodies.insert(ow->second.bodies.begin(), ow->second.bodies.end());
                near.skins.insert(ow->second.skins.begin(), ow->second.skins.end());
                near.anyHead = near.anyHead || ow->second.anyHead;
                near.blinks = near.blinks || ow->second.blinks;
            }
            const std::vector<bool> used = usedTextures(info, wear), usedNear = usedTextures(info, near);
            // (The heads the cook rolled for the map's random ones -- the
            // same every cook -- rather than all a roll could give.)
            Wear rolled = wear;
            rolled.anyHead = false;
            const std::vector<bool> usedRolled = usedTextures(info, rolled);
            const std::vector<Fit> cook = {kShortSide}, five = {kShortSide, kLongSide, kArea, kBottomLeft, kContact};

            // (Today's, done again: checked against the cook's own.)
            RgbaImage atlas;
            std::vector<AtlasRect> rects;
            int cookScale = 0;
            const std::vector<bool> head = info.head;
            buildModelAtlas(info.mdl.textures, atlas, rects, width * height, &cookScale, &head);

            std::string bodies;
            for (int b : wear.bodies)
                bodies += (bodies.empty() ? "" : " ") + std::to_string(b);
            if (wear.anyHead)
                bodies += " any";
            std::uint32_t set = 0; // (which textures: the way's, for the used ways)
            auto setOf = [](const std::vector<bool> &keep)
            {
                std::uint32_t h = 2166136261u;
                for (bool k : keep)
                    h = (h ^ (k ? 1u : 0u)) * 16777619u;
                return h;
            };
            auto row = [&](const char *way, const Result &r, bool check, int rows = 0, int across = 0)
            {
                std::fprintf(out, "%s,%s,%s,%dx%d,%s,%s,%d,%.0f,%.3f,%.3f,%.3f,%.3f,%d,%08x,%s\n", map.c_str(), model.c_str(),
                             bodies.c_str(), across != 0 ? across : width, rows != 0 ? rows : height, way,
                             r.ok ? r.fit : "none", r.textures, r.scale, r.bodyShare, r.bodyTpu, r.bodyTpu / 2, r.headTpu,
                             rows != 0 ? rows : height, set, check ? "" : "MISMATCH");
            };
            // (The cook starts from three quarters where that fits, and keeps
            // a smaller skin where it fits there: only the same size checks.)
            const bool sameSize = atlas.width == width && atlas.height == height;
            auto uniformWay = [&](const char *way, const std::vector<bool> &keep, const std::vector<Fit> &fits, bool check)
            {
                set = setOf(keep);
                Fit which = kShortSide;
                const int least = check && cookScale >= kAtlasScaleEnough ? kAtlasScaleEnough : kAtlasScaleLeast;
                const int s = largest(info.mdl, width, height, least, kAtlasScaleOne, fits,
                                      [&](int level) { return uniform(info, keep, level); }, &which);
                Result r = s > 0 ? measure(info, uniform(info, keep, s), which) : Result();
                row(way, r, !check || !sameSize || s == cookScale);
            };
            auto densityWay = [&](const char *way, const std::vector<bool> &keep, bool headTwice)
            {
                set = setOf(keep);
                Fit which = kShortSide;
                const int level = largest(info.mdl, width, height, 16, 16 * 1024, five,
                                          [&](int l) { return density(info, keep, l, headTwice); }, &which);
                row(way, level > 0 ? measure(info, density(info, keep, level, headTwice), which) : Result(), true);
            };
            uniformWay("today", every, cook, true);
            uniformWay("best5", every, five, false);
            densityWay("density", every, false);
            densityWay("density2", every, true);
            uniformWay("used", used, cook, false);
            uniformWay("used+near", usedNear, cook, false);
            uniformWay("used+best5", used, five, false);
            densityWay("used+density2", used, true);
            uniformWay("rolled", usedRolled, cook, false);
            // A skin as high as what it holds (ptexconv's -tt: the rows past
            // the last texture's are not sent; the skin never wraps down):
            // today's at today's scale, in the fewest rows any fit gives
            // (on 8, for the half's 4 x 4 blocks).
            {
                const Plan plan = uniform(info, every, std::max(cookScale, kAtlasScaleLeast));
                const std::vector<Box> boxes = boxesOf(info.mdl, plan);
                int rows = height;
                Fit which = kShortSide;
                for (Fit f : five)
                {
                    std::vector<Free> placed;
                    if (!pack(boxes, width, height, f, &placed))
                        continue;
                    int most = 0;
                    for (const Free &p : placed)
                        most = std::max(most, p.y + p.h);
                    most = (most + 7) & ~7;
                    if (most < rows)
                        rows = most, which = f;
                }
                row("trim", measure(info, plan, which), true, rows);
            }
            // ... and, below the largest, the next size up of that kind: half
            // as high again (a square one: twice as wide, three quarters as
            // high) -- half as many texels again.
            if (width * height < kModelSkinTexels)
            {
                const int across = height < width ? width : 2 * width, down = height < width ? height * 3 / 2 : width * 3 / 4;
                Fit which = kShortSide;
                const int s = largest(info.mdl, across, down, kAtlasScaleLeast, kAtlasScaleOne, five,
                                      [&](int level) { return uniform(info, every, level); }, &which);
                row("npot", s > 0 ? measure(info, uniform(info, every, s), which) : Result(), true, down, across);
            }
            densityWay("rolled+density2", usedRolled, true);
            // The pick: rolled heads, density with the head at twice, and
            // the next size up where the map's memory held it below the cap.
            if (width * height < kModelSkinTexels)
            {
                const int across = height < width ? width : 2 * width, down = height < width ? height * 3 / 2 : width * 3 / 4;
                set = setOf(usedRolled);
                Fit which = kShortSide;
                const int level = largest(info.mdl, across, down, 16, 16 * 1024, five,
                                          [&](int l) { return density(info, usedRolled, l, true); }, &which);
                row("pick+npot", level > 0 ? measure(info, density(info, usedRolled, level, true), which) : Result(), true,
                    down, across);
            }
        }
        std::fflush(out);
    }
    std::fclose(out);

    // Who could come in with a head the map did not cook: each follower of
    // a map next door (either way), into a map whose own actors wear that
    // model. (A model a map has for visitors alone keeps every head.)
    FILE *vis = std::fopen((std::string(argv[1]) + ".visitors.csv").c_str(), "w");
    if (vis == nullptr)
        return 1;
    std::fprintf(vis, "map,from,model,body,kept\n");
    for (const auto &[map, mw] : all)
    {
        std::set<std::string> from = mw.near;
        for (const auto &[other, ow] : all)
            if (ow.near.count(map))
                from.insert(other);
        for (const std::string &other : from)
        {
            const auto o = all.find(other);
            if (o == all.end() || other == map)
                continue;
            for (const auto &[model, body] : o->second.followers)
            {
                const auto here = mw.models.find(model);
                auto it = infos.find(model);
                if (it == infos.end())
                    it = infos.emplace(model, loadInfo(game, model)).first;
                if (!it->second.ok || it->second.headPart.empty())
                    continue;
                Wear rolled = here != mw.models.end() ? here->second : Wear();
                rolled.anyHead = false;
                const bool kept = here == mw.models.end() || headKept(it->second, rolled, body);
                std::fprintf(vis, "%s,%s,%s,%d,%d\n", map.c_str(), other.c_str(), model.c_str(), body, kept ? 1 : 0);
            }
        }
    }
    std::fclose(vis);
    return 0;
}
