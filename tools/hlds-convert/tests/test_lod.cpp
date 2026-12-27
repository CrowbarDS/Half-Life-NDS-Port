// Models made fewer and made into strips (hlds/ModelMesh.hpp), on the game's
// own models: HLDS_VALVE_DIR says where.
//
// Every level keeps only what the model had -- each corner one of its own,
// on its own bone, at its own texel; the levels fall in triangles and rise
// in error; a model's outline is kept; and no model is sent more vertices
// for its triangles than its own strips sent.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <set>
#include <string>

#include "TestBspBuilder.hpp"
#include "hlds/ModelCook.hpp"
#include "hlds/ModelMesh.hpp"

using namespace hlds;
using namespace hldstest;

namespace
{
    void testModel(const char *dir, const char *name, bool thinnedAtAll)
    {
        MdlFile mdl;
        std::string error;
        const bool loaded = mdl.load(std::string(dir) + "/models/" + name + ".mdl", error);
        char text[160];
        std::snprintf(text, sizeof(text), "%s reads", name);
        check(loaded, text);
        if (!loaded)
            return;
        std::vector<std::array<double, 12>> standing(mdl.bones.size(), {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0});
        if (!mdl.sequences.empty())
        {
            std::vector<MdlPose> poses;
            if (mdl.decode(0, poses, error))
                mdlBoneMatrices(mdl, poses.data(), standing);
        }
        // Body 0, its sub-models one after another, to the targets the
        // cooker gives them.
        int source = 0;
        for (const MdlSubModel *model : mdl.selectBody(0))
            source += model->triangleCount();
        const int allowed = source > kModelTriangleTarget ? std::max(kModelTriangleTarget, source / 4) : source;
        int had = 0, sentOwn = 0, sentNew = 0;
        int count[3] = {0, 0, 0}, sent[3] = {0, 0, 0};
        double worstError[3] = {0, 0, 0};
        float sourceCoverage[3] = {0, 0, 0}, levelCoverage[3][3] = {};
        bool honest = true, falling = true;
        int parts = 0;
        for (const MdlSubModel *model : mdl.selectBody(0))
        {
            std::vector<std::array<double, 3>> rest;
            const MeshInput input = meshInput(mdl, *model, standing, rest);
            const std::vector<MeshTriangle> triangles = meshTriangles(*model);
            const int mine = static_cast<int>(triangles.size());
            had += mine;
            ++parts;

            // Strips alone: the same triangles, corner for corner.
            const MdlSubModel again = restripped(*model);
            sentOwn += sentVertices(*model);
            sentNew += sentVertices(again);
            auto keyed = [](const std::vector<MeshTriangle> &list)
            {
                std::multiset<std::array<int, 13>> out;
                for (const MeshTriangle &tri : list)
                {
                    // (Whichever corner comes first: a strip may start a
                    // triangle anywhere.)
                    std::array<std::array<int, 4>, 3> c;
                    for (int k = 0; k < 3; ++k)
                        c[k] = {tri.c[k].vertex, tri.c[k].normal, tri.c[k].s, tri.c[k].t};
                    std::sort(c.begin(), c.end());
                    std::array<int, 13> key{};
                    key[0] = tri.mesh;
                    for (int k = 0; k < 3; ++k)
                    {
                        for (int j = 0; j < 4; ++j)
                            key[1 + k * 4 + j] = c[k][j];
                    }
                    out.insert(key);
                }
                return out;
            };
            honest = honest && keyed(meshTriangles(again)) == keyed(triangles);

            const std::vector<int> targets = {mine * allowed / source, mine * allowed / source / 2,
                                              mine * allowed / source * 35 / 100};
            const std::vector<MeshLevel> levels = meshLevels(input, targets);
            // What every corner of the model is: a level may use no other.
            std::set<std::array<int, 4>> own;
            for (const MeshTriangle &tri : triangles)
            {
                for (const MdlCorner &corner : tri.c)
                    own.insert({tri.mesh, corner.vertex, corner.s, corner.t});
            }
            for (std::size_t l = 0; l < levels.size() && l < 3; ++l)
            {
                const std::vector<MeshTriangle> thin = meshTriangles(levels[l].model);
                count[l] += static_cast<int>(thin.size());
                sent[l] += sentVertices(levels[l].model);
                worstError[l] = std::max(worstError[l], levels[l].error);
                honest = honest && static_cast<int>(thin.size()) == levels[l].triangles;
                for (const MeshTriangle &tri : thin)
                {
                    for (const MdlCorner &corner : tri.c)
                        honest = honest && own.count({tri.mesh, corner.vertex, corner.s, corner.t}) == 1;
                }
                falling = falling && (l == 0 || levels[l].triangles <= levels[l - 1].triangles) &&
                          (l == 0 || levels[l].error >= levels[l - 1].error);
                if (parts == 1)
                {
                    meshCoverage(triangles, rest, sourceCoverage);
                    meshCoverage(thin, rest, levelCoverage[l]);
                }
            }
        }
        std::printf("test_lod: %-10s %4d triangles, %4d vertices sent as it is, %4d in new strips (%.2f a triangle)\n",
                    name, had, sentOwn, sentNew, had > 0 ? static_cast<double>(sentNew) / had : 0.0);
        std::printf("          levels %d / %d / %d triangles, %d / %d / %d vertices, off by %.2f / %.2f / %.2f units\n",
                    count[0], count[1], count[2], sent[0], sent[1], sent[2], worstError[0], worstError[1], worstError[2]);
        // How much of its outline each level keeps, of its largest part
        // seen from three sides: the least of the three.
        double outline[3] = {1, 1, 1};
        for (int l = 0; l < 3; ++l)
        {
            for (int k = 0; k < 3; ++k)
            {
                if (sourceCoverage[k] > 0)
                    outline[l] = std::min(outline[l], static_cast<double>(levelCoverage[l][k]) / sourceCoverage[k]);
            }
        }
        std::printf("          outline kept: %.0f%% / %.0f%% / %.0f%%\n", outline[0] * 100, outline[1] * 100, outline[2] * 100);
        std::snprintf(text, sizeof(text), "%s: its outline is kept: nine tenths at the first level, half at the last", name);
        check(outline[0] >= 0.88 && outline[1] >= 0.70 && outline[2] >= 0.50, text);
        std::snprintf(text, sizeof(text), "%s: every level is made of the model's own corners, and counts what it has", name);
        check(honest, text);
        std::snprintf(text, sizeof(text), "%s: its levels fall in triangles and rise in error", name);
        check(falling, text);
        std::snprintf(text, sizeof(text), "%s: new strips send no more vertices than its own", name);
        check(sentNew <= sentOwn, text);
        if (thinnedAtAll)
        {
            std::snprintf(text, sizeof(text), "%s: the first level is at its target, or near", name);
            check(count[0] <= allowed + allowed / 8 + 8, text);
            // (The plain stripper this replaced sent about 1.72 for a thinned
            // person.)
            std::snprintf(text, sizeof(text), "%s: ... in no more than 1.8 vertices a triangle", name);
            check(sent[0] * 100 <= count[0] * 180, text);
            std::snprintf(text, sizeof(text), "%s: nearly all of it is within 6 units of the first level, 9 of the second", name);
            check(worstError[0] < 6.0 && worstError[1] < 9.0, text);
        }
    }
    /// What a batch's command stream really sends: vertices, and the
    /// triangles its strips and loose triangles make of them. -1 for a
    /// stream that is not one.
    bool countStream(const std::uint32_t *words, int count, int &vertices, int &polygons)
    {
        vertices = polygons = 0;
        int kind = -1, run = 0;
        auto close = [&]()
        {
            if (kind == 2 && run >= 3)
                polygons += run - 2;
            else if (kind == 0)
                polygons += run / 3;
            run = 0;
        };
        for (int at = 0; at < count;)
        {
            const std::uint32_t head = words[at++];
            for (int k = 0; k < 4; ++k)
            {
                const std::uint32_t code = (head >> (8 * k)) & 0xFF;
                if (code == 0)
                    continue;
                const int params = code == hldata::kGxVtx16 ? 2 : 1;
                if (at + params > count)
                    return false;
                if (code == hldata::kGxBegin)
                {
                    close();
                    kind = static_cast<int>(words[at] & 3);
                }
                else if (code == hldata::kGxVtx16)
                {
                    ++vertices;
                    ++run;
                }
                else if (code != hldata::kGxMtxRestore && code != hldata::kGxNormal && code != hldata::kGxTexCoord)
                {
                    return false;
                }
                at += params;
            }
        }
        close();
        return true;
    }

    /// The cooked file: its levels, each batch honest about what it sends,
    /// the same bytes every time; and a DSi's, with the game's own mesh on
    /// top.
    void testCooked(const char *dir, const char *name, int levelsWanted, bool thinned)
    {
        MdlFile mdl;
        std::string error;
        if (!mdl.load(std::string(dir) + "/models/" + name + ".mdl", error))
        {
            check(false, (std::string(dir) + "/models/" + name + ".mdl loads").c_str());
            return;
        }
        const std::vector<std::string> clips = {mdl.sequences.empty() ? std::string() : mdl.sequences[0].label};
        char text[160];
        std::vector<std::uint8_t> files[2];
        for (int full = 0; full < 2; ++full)
        {
            CookedModel cooked;
            ModelCookReport report;
            std::vector<std::uint8_t> &bytes = files[full];
            const bool made = cookModel(mdl, clips, cooked, report, error, kModelSkinTexels, full != 0) &&
                              writeModel(cooked, bytes, error);
            std::snprintf(text, sizeof(text), "%s cooks%s", name, full ? " with its own mesh on top" : "");
            check(made, text);
            if (!made)
                return;
            std::vector<std::uint32_t> aligned((bytes.size() + 3) / 4);
            std::memcpy(aligned.data(), bytes.data(), bytes.size());
            hldata::ModelView view;
            if (!view.open(reinterpret_cast<const std::uint8_t *>(aligned.data()), static_cast<std::uint32_t>(bytes.size())))
            {
                check(false, "the cooked model opens");
                return;
            }
            // In two sizes (kModelSkinHalved): the file says the half, and
            // still opens; once only; and only a skin large enough.
            {
                std::vector<std::uint8_t> halved = bytes;
                const bool large = view.header->atlasWidth * view.header->atlasHeight > kHalvedSkinLeast;
                const bool made = halveModelSkin(halved);
                std::vector<std::uint32_t> again((halved.size() + 3) / 4);
                std::memcpy(again.data(), halved.data(), halved.size());
                hldata::ModelView half;
                const bool opens =
                    half.open(reinterpret_cast<const std::uint8_t *>(again.data()), static_cast<std::uint32_t>(halved.size()));
                std::snprintf(text, sizeof(text), "%s: its skin is halved where large enough, and opens so", name);
                check(made == large && opens &&
                          (!made || ((half.header->flags & hldata::kModelSkinHalved) != 0 &&
                                     half.header->atlasWidth * 2 == view.header->atlasWidth &&
                                     half.header->atlasHeight * 2 == view.header->atlasHeight && !halveModelSkin(halved))),
                      text);
            }
            const int levels = view.levelCount();
            const int expected = levelsWanted + (full && thinned ? 1 : 0);
            std::printf("test_lod: %s%s: %d levels:", name, full ? " (a DSi's)" : "", levels);
            bool honest = levels == static_cast<int>(report.levels.size()), falls = true, counted = true;
            int before = 1 << 30, beforeError = -1;
            for (int level = 0; level < levels; ++level)
            {
                int polygons = 0, vertices = 0;
                for (int b = 0; b < view.header->batchCount; ++b)
                {
                    const hldata::ModelBatch &batch = view.batches[b];
                    int sent = 0, drawn = 0;
                    counted = counted && countStream(view.gx + batch.gxOfs, batch.gxWords, sent, drawn) &&
                              sent == batch.vertices && drawn == batch.polygons && batch.boneCount <= hldata::kModelBatchBones;
                    if (view.batchInBody(batch, 0, 0, level))
                    {
                        polygons += batch.polygons;
                        vertices += batch.vertices;
                    }
                }
                const int off = view.header->levelError[level];
                std::printf(" %d triangles in %d vertices, off by %.2f;", polygons, vertices, off / 16.0);
                honest = honest && level < static_cast<int>(report.levels.size()) &&
                         polygons == report.levels[level].triangles && vertices == report.levels[level].vertices;
                falls = falls && polygons < before && off >= beforeError;
                before = polygons;
                beforeError = off;
            }
            std::printf(" %zu KB\n", bytes.size() / 1024);
            std::snprintf(text, sizeof(text), "%s: the file has the levels it should", name);
            check(levels == expected, text);
            std::snprintf(text, sizeof(text), "%s: each level is what the cook said of it", name);
            check(honest, text);
            std::snprintf(text, sizeof(text), "%s: each batch sends exactly what it says, on no more bones than there are matrices", name);
            check(counted, text);
            std::snprintf(text, sizeof(text), "%s: each level is fewer triangles than the one before, and further off", name);
            check(falls, text);
            if (full && thinned)
            {
                int whole = 0;
                for (const MdlSubModel *model : mdl.selectBody(0))
                    whole += model->triangleCount();
                std::snprintf(text, sizeof(text), "%s: a DSi's finest level is the game's own mesh, every triangle", name);
                check(report.levels[0].triangles == whole && view.header->levelError[0] == 0, text);
            }
            // Again: the same bytes.
            CookedModel again;
            ModelCookReport ignored;
            std::vector<std::uint8_t> second;
            std::snprintf(text, sizeof(text), "%s: cooked twice, it is the same file", name);
            check(cookModel(mdl, clips, again, ignored, error, kModelSkinTexels, full != 0) &&
                      writeModel(again, second, error) && second == bytes,
                  text);
        }
        std::snprintf(text, sizeof(text), "%s: a DSi's file differs only where the model was thinned", name);
        check((files[0] == files[1]) == !thinned, text);
    }
} // namespace

namespace
{
    /// What is always drawn -- a casing, a pickup -- has a level coarser
    /// than the rest: 35% of its triangles, 8 at fewest, so that a tight
    /// frame draws it coarser rather than not at all.
    void testCoarse(const char *dir, const char *name)
    {
        MdlFile mdl;
        std::string error;
        if (!mdl.load(std::string(dir) + "/models/" + name + ".mdl", error))
        {
            check(false, (std::string(dir) + "/models/" + name + ".mdl loads").c_str());
            return;
        }
        const std::vector<std::string> clips = {mdl.sequences.empty() ? std::string() : mdl.sequences[0].label};
        CookedModel plain, coarse;
        ModelCookReport plainReport, coarseReport;
        ModelLean lean;
        lean.coarse = alwaysDrawnModel(name);
        const bool made = cookModel(mdl, clips, plain, plainReport, error, kModelSkinTexels, false) &&
                          cookModel(mdl, clips, coarse, coarseReport, error, kModelSkinTexels, false, lean);
        char text[160];
        std::snprintf(text, sizeof(text), "%s cooks with and without its coarse level", name);
        check(made && lean.coarse, text);
        if (!made)
            return;
        const int source = coarseReport.sourceTriangles;
        const int wanted = std::max(kCoarseLeast, source * kCoarseShare / 100);
        const int coarsest = coarseReport.levels.back().triangles;
        std::printf("test_lod: %s: %d triangles, levels %zu -> %zu, coarsest %d\n", name, source,
                    plainReport.levels.size(), coarseReport.levels.size(), coarsest);
        if (source <= kCoarseLeast)
        {
            // (Already as few as a coarse level would have: none added.)
            std::snprintf(text, sizeof(text), "%s: %d triangles, no coarser level needed", name, source);
            check(coarseReport.levels.size() == plainReport.levels.size(), text);
            return;
        }
        std::snprintf(text, sizeof(text), "%s: a coarser level, of about %d triangles (has %d)", name, wanted,
                      coarsest);
        // (The thinning stops where a mesh can lose no more without breaking:
        // within a quarter of what was asked.)
        check(coarseReport.levels.size() == plainReport.levels.size() + 1 && coarsest <= wanted * 5 / 4 + 2 &&
                  coarsest < plainReport.levels.back().triangles && coarsest >= kCoarseLeast - 2,
              text);
    }
    /// Triangles with a twin on the same corners facing the other way (a
    /// sheet of paper, both its pages) are in batches drawn with their back
    /// faces left out (kModelBatchFrontOnly), at every level; nothing else
    /// is. `pairs`: how many the model has, -1 if it is not to be counted.
    /// `pairs` twins on the same corners drawn front only, and with them
    /// those back to back with another a hair apart: `wanted` triangles in
    /// all, and nothing else.
    void testTwins(const std::string &path, const char *name, int pairs, int wanted)
    {
        MdlFile mdl;
        std::string error;
        if (!mdl.load(path, error))
        {
            check(false, (path + " loads").c_str());
            return;
        }
        const std::vector<std::string> clips = {mdl.sequences.empty() ? std::string() : mdl.sequences[0].label};
        for (const bool full : {false, true})
        {
            CookedModel cooked;
            ModelCookReport report;
            if (!cookModel(mdl, clips, cooked, report, error, kModelSkinTexels, full))
            {
                check(false, (std::string(name) + " cooks: " + error).c_str());
                return;
            }
            const int levels = static_cast<int>(report.levels.size());
            std::vector<int> front(levels, 0), all(levels, 0);
            for (const hldata::ModelBatch &batch : cooked.batches)
            {
                // (Body 0, the usual skin.)
                if (batch.level >= levels || batch.skin > 1 || batch.subModel != 0)
                    continue;
                all[batch.level] += batch.polygons;
                if (batch.flags & hldata::kModelBatchFrontOnly)
                    front[batch.level] += batch.polygons;
            }
            for (int l = 0; l < levels; ++l)
            {
                std::printf("test_lod: %s%s level %d: %d of %d triangles front only\n", name, full ? " (full)" : "", l,
                            front[l], all[l]);
                // (Its own, exactly, where it is not thinned; a thinned level
                // is only shown.)
                if (l != 0 || report.levels[0].triangles != report.sourceTriangles)
                    continue;
                char text[160];
                std::snprintf(text, sizeof(text),
                              "%s%s: its %d twin pairs and what is back to back drawn front only, and nothing else",
                              name, full ? " (full)" : "", pairs);
                check(front[l] == wanted && wanted >= 2 * pairs, text);
            }
        }
    }

    /// The mouth, at each level: with it open, how far its band is from the
    /// level's surface; how many triangles hold a lip to the face; how much
    /// of the jaw is left.
    void testMouth(const char *dir, const char *name)
    {
        MdlFile mdl;
        std::string error;
        if (!mdl.load(std::string(dir) + "/models/" + name + ".mdl", error))
        {
            check(false, "a talking model reads");
            return;
        }
        std::vector<std::array<double, 12>> standing(mdl.bones.size(), {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0}), open;
        std::vector<MdlPose> poses;
        if (mdl.decode(0, poses, error))
            mdlBoneMatrices(mdl, poses.data(), standing);
        char text[200];
        std::snprintf(text, sizeof(text), "%s has a mouth that opens", name);
        check(mdlMouthOpen(mdl, open), text);
        if (open.empty())
            return;
        int source = 0;
        for (const MdlSubModel *model : mdl.selectBody(0))
            source += model->triangleCount();
        const int allowed = source > kModelTriangleTarget ? std::max(kModelTriangleTarget, source / 4) : source;
        double worst[3] = {0, 0, 0}, jaw[3] = {0, 0, 0}, jawBefore = 0, shut[3] = {0, 0, 0};
        int torn[3] = {0, 0, 0}, tornBefore = 0, kept[3] = {0, 0, 0};
        for (const MdlSubModel *model : mdl.selectBody(0))
        {
            std::vector<std::array<double, 3>> rest, opened;
            const MeshInput input = meshInput(mdl, *model, standing, rest, open, opened);
            const std::vector<MeshTriangle> triangles = meshTriangles(*model);
            const int mine = static_cast<int>(triangles.size());
            const std::vector<int> targets = {mine * allowed / source, mine * allowed / source / 2,
                                              mine * allowed / source * 35 / 100};
            const std::vector<MeshLevel> levels = meshLevels(input, targets);
            for (std::size_t l = 0; l < levels.size() && l < 3; ++l)
            {
                const std::vector<MeshTriangle> thin = meshTriangles(levels[l].model);
                const MouthKept mouth = meshMouthKept(triangles, thin, rest, opened);
                worst[l] = std::max(worst[l], mouth.error);
                torn[l] += mouth.torn;
                jaw[l] += mouth.jawArea;
                shut[l] = std::max(shut[l], meshError(triangles, thin, rest));
                kept[l] += levels[l].triangles;
                if (l == 0)
                {
                    tornBefore += mouth.tornBefore;
                    jawBefore += mouth.jawAreaBefore;
                }
            }
        }
        std::printf("test_lod: %-10s mouth open: off by %.2f / %.2f / %.2f units; torn %d / %d / %d (had %d); "
                    "jaw %.0f%% / %.0f%% / %.0f%%\n",
                    name, worst[0], worst[1], worst[2], torn[0], torn[1], torn[2], tornBefore,
                    jawBefore > 0 ? 100 * jaw[0] / jawBefore : 0, jawBefore > 0 ? 100 * jaw[1] / jawBefore : 0,
                    jawBefore > 0 ? 100 * jaw[2] / jawBefore : 0);
        std::printf("          %d / %d / %d triangles, shut off by %.2f / %.2f / %.2f units\n", kept[0], kept[1], kept[2],
                    shut[0], shut[1], shut[2]);
        // The two finer levels keep the mouth: near where it is, the jaw
        // neither lost nor grown onto the face. The coarsest is no further
        // off at the mouth than it is anyway (it is drawn far away).
        bool mouthKept = jawBefore > 0;
        for (int l = 0; l < 2; ++l)
            mouthKept = mouthKept && worst[l] <= 0.5 && jaw[l] >= 0.8 * jawBefore && jaw[l] <= 1.25 * jawBefore;
        std::snprintf(text, sizeof(text), "%s: the two finer levels keep the mouth (within half a unit open, the jaw "
                                          "within a fifth)", name);
        check(mouthKept, text);
        std::snprintf(text, sizeof(text), "%s: the coarsest level is no further off at its mouth than elsewhere", name);
        check(worst[2] <= std::max(shut[2], 0.7), text);
    }
} // namespace

/// Keller in the wheelchair, the mod's model or the pack's: the head, the body
/// and the chair with budgets of their own, and the chair on its wheels at
/// every level. The mod's is made from his own coarser versions, and is never
/// more than a frame has for people.
void testChair(const std::string &path)
{
    MdlFile mdl;
    std::string error;
    if (!mdl.load(path, error))
    {
        std::printf("test_lod: no %s, not read\n", path.c_str());
        return;
    }
    hldata::activeGame = hldata::kGameDecay;
    mdl.gatherVersions();
    const bool versions = !mdl.bodyParts[0].models[0].coarser.empty();
    CookedModel cooked;
    ModelCookReport report;
    const bool made = cookModel(mdl, {mdl.sequences[0].label}, cooked, report, error, kModelSkinTexels, true);
    check(made && report.levels.size() == 4, (path + ": the whole and three levels").c_str());
    for (std::size_t l = 0; made && l < report.levels.size(); ++l)
        std::printf("test_lod: %s level %zu: %d triangles, %.1f off\n", path.c_str(), l, report.levels[l].triangles,
                    report.levels[l].error);
    check(made && report.levels[1].triangles <= 700 && report.levels[2].triangles <= 520 && report.levels[3].triangles <= 380,
          (path + ": each level within its budget").c_str());
    check(made && report.levels[1].triangles > 600, (path + ": and the first of them with most of it").c_str());
    check(!versions || (made && report.levels[0].triangles <= 1200), (path + ": the nearest one a frame has room for").c_str());
    hldata::activeGame = hldata::kGameHalfLife;

    // The chair by itself (the pack's: a part of its own).
    if (mdl.bodyParts.size() < 2)
        return;
    std::vector<std::array<double, 12>> standing(mdl.bones.size());
    std::vector<MdlPose> poses;
    mdl.decode(0, poses, error);
    mdlBoneMatrices(mdl, poses.data(), standing);
    const MdlSubModel &chair = mdl.bodyParts[1].models[0];
    std::vector<std::array<double, 3>> rest;
    const MeshInput input = meshInput(mdl, chair, standing, rest);
    auto lowest = [&](const MdlSubModel &model)
    {
        double low = 1e9;
        for (const MeshTriangle &tri : meshTriangles(model))
            for (const MdlCorner &corner : tri.c)
                low = std::min(low, rest[corner.vertex][2]);
        return low;
    };
    for (const MeshLevel &level : meshPieceLevels(input, {{350, 1.5}, {200, 1.5}, {100, 3.0}}))
    {
        std::printf("test_lod: the chair at %d triangles, %.1f off\n", level.triangles, level.error);
        check(lowest(level.model) < 1 && level.error < 3, "... by its pieces it stands on them");
    }
}

/// Decay's own guard comes with coarser versions of himself, made by hand:
/// a level is made from one of those, and is nearer him than one thinned from
/// his finest.
void testVersions(const std::string &path)
{
    FILE *probe = std::fopen(path.c_str(), "rb");
    if (probe == nullptr)
    {
        std::printf("test_lod: no Decay beside the game, its guard was not read\n");
        return;
    }
    std::fclose(probe);
    MdlFile mdl;
    std::string error;
    check(mdl.load(path, error), "Decay's guard reads");
    mdl.gatherVersions();
    const MdlSubModel *body = nullptr;
    for (const MdlSubModel *model : mdl.selectBody(0))
        body = body == nullptr || model->triangleCount() > body->triangleCount() ? model : body;
    check(body != nullptr && body->coarser.size() >= 2, "his body has coarser versions of its own");
    check(mdl.bodyParts.size() > 1 && mdl.bodyParts[1].models.size() == 3, "and his gun is holstered, drawn or gone");
    if (body == nullptr || body->coarser.empty())
        return;
    std::vector<std::array<double, 12>> standing(mdl.bones.size(), {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0});
    std::vector<MdlPose> poses;
    if (mdl.decode(0, poses, error))
        mdlBoneMatrices(mdl, poses.data(), standing);
    std::vector<std::vector<std::array<double, 3>>> rest(1 + body->coarser.size());
    std::vector<MeshInput> own = {meshInput(mdl, *body, standing, rest[0])};
    for (std::size_t v = 0; v < body->coarser.size(); ++v)
        own.push_back(meshInput(mdl, body->coarser[v], standing, rest[v + 1]));
    const std::vector<int> targets = {450, 220, 155};
    const std::vector<MeshLevel> with = meshLevels(own, targets), without = meshLevels(own[0], targets);
    check(with.size() == without.size() && !with.empty(), "as many levels either way");
    for (std::size_t l = 0; l < with.size() && l < without.size(); ++l)
    {
        std::printf("test_lod: Decay's guard, level %zu: %d triangles off by %.2f with his own versions, %d by %.2f without\n", l,
                    with[l].triangles, with[l].error, without[l].triangles, without[l].error);
        check(with[l].triangles <= targets[l] + targets[l] / 10, "no more triangles than asked for");
        check(with[l].error <= without[l].error, "and no further off than his finest thinned");
        check(l == 0 || (with[l].triangles <= with[l - 1].triangles && with[l].error >= with[l - 1].error),
              "the levels fall in triangles and rise in error");
    }
}

/// Decay's models have two to four thousand triangles: every level is one a
/// frame has room for, the nearest with them.
void testHeavy(const std::string &path, bool held, bool talks)
{
    FILE *probe = std::fopen(path.c_str(), "rb");
    if (probe == nullptr)
        return;
    std::fclose(probe);
    MdlFile mdl;
    std::string error;
    check(mdl.load(path, error), (path + " reads").c_str());
    if (mdl.sequences.empty())
        return;
    hldata::activeGame = hldata::kGameDecay;
    mdl.gatherVersions();
    const int nearest = held ? kHeavyHeld : kHeavyNearest;
    for (const bool full : {true, false})
    {
        CookedModel cooked;
        ModelCookReport report;
        const bool made = cookModel(mdl, {mdl.sequences[0].label}, cooked, report, error, kModelSkinTexels, full);
        // (The coarsest is left out where it would save next to nothing.)
        check(made && report.levels.size() >= (full ? 3u : 2u), (path + ": its levels").c_str());
        check(report.sourceTriangles > kHeavyNearest, (path + ": more triangles than a frame has room for").c_str());
        for (std::size_t l = 0; made && l < report.levels.size(); ++l)
        {
            const int most = full && l == 0 ? nearest : (talks ? kHeavyTalking : kHeavyLevels)[full ? l - 1 : l];
            std::printf("test_lod: %s%s level %zu: %d triangles of %d, %.1f off\n", path.c_str(), full ? " (full)" : "", l,
                        report.levels[l].triangles, report.sourceTriangles, report.levels[l].error);
            // (A little over: a part keeps what it cannot do without, and
            // that tells most on the coarsest.)
            const int over = l + 1 == report.levels.size() ? most * 3 / 5 : most / 5;
            check(report.levels[l].triangles <= most + over, (path + ": within its budget").c_str());
            check(l == 0 || report.levels[l].triangles <= report.levels[l - 1].triangles, (path + ": fewer each time").c_str());
        }
    }
    hldata::activeGame = hldata::kGameHalfLife;
}

/// A high definition pack's model: no more to draw, or for a DS to hold, than
/// the game's own would be.
void testHd(const std::string &path, bool small)
{
    FILE *probe = std::fopen(path.c_str(), "rb");
    if (probe == nullptr)
    {
        std::printf("test_lod: %s is not there, it was not read\n", path.c_str());
        return;
    }
    std::fclose(probe);
    MdlFile mdl;
    std::string error;
    check(mdl.load(path, error), (path + " reads").c_str());
    if (mdl.sequences.empty())
        return;
    const bool held = mdl.name.find("v_") != std::string::npos;
    for (const bool full : {true, false})
    {
        ModelLean lean;
        lean.hd = true;
        lean.small = small;
        lean.hdFor = 700;
        lean.coarse = small;
        CookedModel cooked;
        ModelCookReport report;
        const bool made = cookModel(mdl, {mdl.sequences[0].label}, cooked, report, error, kModelSkinTexels, full, lean);
        check(made && report.levels.size() >= 2, (path + ": its levels").c_str());
        for (std::size_t l = 0; made && l < report.levels.size(); ++l)
        {
            std::printf("test_lod: %s%s level %zu: %d triangles of %d, %.1f off\n", path.c_str(), full ? " (full)" : "", l,
                        report.levels[l].triangles, report.sourceTriangles, report.levels[l].error);
            check(l == 0 || report.levels[l].triangles <= report.levels[l - 1].triangles, (path + ": fewer each time").c_str());
        }
        if (!made || report.levels.empty())
            continue;
        const int most = small ? (full ? report.sourceTriangles : kHdSmall)
                         : full ? (held ? 875 : kHdNearest)
                                : kModelTriangleTarget;
        check(report.levels[0].triangles <= most + most / 5, (path + ": within its budget").c_str());
        if (small)
            check(report.levels.back().triangles <= kHdSmallCoarse * 3 / 2, (path + ": and light at its coarsest").c_str());
    }
}

int main()
{
    const char *dir = std::getenv("HLDS_VALVE_DIR");
    if (dir != nullptr && dir[0] != '\0')
    {
        for (const char *name : {"scientist", "barney", "zombie", "hgrunt", "islave", "gman", "bullsquid"})
            testModel(dir, name, true);
        for (const char *name : {"headcrab", "v_crowbar", "houndeye", "w_9mmar", "v_9mmar", "hgibs"})
            testModel(dir, name, false);
        for (const char *name : {"scientist", "barney", "gman"})
            testMouth(dir, name);
        testCooked(dir, "scientist", 3, true);
        testCooked(dir, "hgrunt", 3, true);
        testCooked(dir, "zombie", 3, true);
        testCooked(dir, "houndeye", 3, false);
        testCooked(dir, "hgibs", 1, false);
        testCooked(dir, "w_9mmar", 3, false);
        for (const char *name : {"shell", "shotgunshell", "w_9mmclip", "w_medkit", "w_battery", "woodgibs"})
            testCoarse(dir, name);
        testTwins(std::string(dir) + "/models/w_crossbow_clip.mdl", "w_crossbow_clip", 20, 45);
        testTwins(std::string(dir) + "/models/headcrab.mdl", "headcrab", 0, 0);
        // Blue Shift's, beside it: the newspaper a scientist reads (ba_maint)
        // and the guard's magazine (ba_security2).
        const std::string bshift = std::string(dir) + "/../bshift/models/";
        if (FILE *probe = std::fopen((bshift + "gun_mag.mdl").c_str(), "rb"))
        {
            std::fclose(probe);
            testTwins(bshift + "civ_paper_scientist.mdl", "civ_paper_scientist", 9, 38);
            testTwins(bshift + "gun_mag.mdl", "gun_mag", 8, 20);
        }
        else
            std::printf("test_lod: no Blue Shift beside the game, its models were not read\n");
        for (const char *folder : {"decay", "decay_addon"})
            testChair(std::string(dir) + "/../" + folder + "/models/wheelchair_sci.mdl");
        testVersions(std::string(dir) + "/../decay/models/barney.mdl");
        for (const char *name : {"barney", "scientist", "scientist_rosenberg"})
            testHeavy(std::string(dir) + "/../decay/models/" + name + ".mdl", false, true);
        for (const char *name : {"zombie", "agrunt", "hgrunt"})
            testHeavy(std::string(dir) + "/../decay/models/" + name + ".mdl", false, false);
        testHeavy(std::string(dir) + "/../decay/models/v_9mmhandgun.mdl", true, false);
        for (const char *name : {"valve_hd/models/scientist", "valve_hd/models/barney", "valve_hd/models/hgrunt",
                                 "valve_hd/models/agrunt", "valve_hd/models/zombie", "valve_hd/models/houndeye",
                                 "valve_hd/models/v_9mmhandgun", "valve_hd/models/v_9mmar", "gearbox_hd/models/hgrunt_opfor"})
            testHd(std::string(dir) + "/../" + name + ".mdl", false);
        for (const char *name : {"valve_hd/models/w_crowbar", "valve_hd/models/p_9mmar"})
            testHd(std::string(dir) + "/../" + name + ".mdl", true);
        // Opposing Force's crashed osprey (of1a2): its hull lined inside a
        // tenth of a unit under it, roof, sides and floor.
        const std::string gearbox = std::string(dir) + "/../gearbox/models/";
        if (FILE *probe = std::fopen((gearbox + "crashed_osprey.mdl").c_str(), "rb"))
        {
            std::fclose(probe);
            testTwins(gearbox + "crashed_osprey.mdl", "crashed_osprey", 0, 147);
        }
        else
            std::printf("test_lod: no Opposing Force beside the game, its models were not read\n");
    }
    else
    {
        std::printf("test_lod: HLDS_VALVE_DIR not set, the game's models were not read\n");
        return 77;
    }
    if (g_failures == 0)
        std::printf("test_lod: ok\n");
    return g_failures == 0 ? 0 : 1;
}
