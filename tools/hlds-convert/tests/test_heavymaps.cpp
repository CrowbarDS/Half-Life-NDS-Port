// What the converter does to a map too heavy for a console (HeavyMaps.hpp),
// on the game's own maps:
//
//   - its shorter lists of what each leaf sees (StrictVis.hpp): nothing is on
//     one that the map did not have there but for what sharing a list adds, and hardly
//     a line of sight from places all over the map meets a leaf left off;
//   - its solid is what it was: the clip hulls, plane by plane, and every
//     brush that is in someone's way;
//   - its far copies (FarCells.hpp) come after the map's own leaves, nearest
//     first, stand for branches that hold none of each other, and list only
//     what is the world's;
//   - its glows: two alike become one, never through a wall, and each has
//     the distance it is seen from.
//
// Needs the game: HLDS_VALVE_DIR. Without it, nothing is run.

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include "HlLogic.hpp"
#include "hlds/Cooker.hpp"
#include "hlds/FarCells.hpp"
#include "hlds/HeavyMaps.hpp"
#include "hlds/StrictVis.hpp"

using namespace hlds;
using namespace hldata;

namespace
{
    int g_failures = 0;
    void check(bool ok, const std::string &what)
    {
        if (!ok)
        {
            ++g_failures;
            std::printf("FAILED: %s\n", what.c_str());
        }
    }

    bool has(const std::vector<std::uint8_t> &row, int leaf)
    {
        return (row[static_cast<std::size_t>(leaf - 1) >> 3] >> ((leaf - 1) & 7) & 1) != 0;
    }

    /// The leaves a line from `at` goes through until it meets solid or sky.
    void look(const BspFile &bsp, const double *at, const double *way, std::vector<int> &out)
    {
        struct Part
        {
            int child;
            double from, to;
        };
        std::vector<Part> waiting{{bsp.models[0].headNode[0], 0, 16384}};
        out.clear();
        while (!waiting.empty())
        {
            const Part part = waiting.back();
            waiting.pop_back();
            if (part.child < 0)
            {
                const int leaf = -(part.child + 1);
                if (leaf == 0 || bsp.leaves[leaf].contents == kContentsSolid)
                    return;
                out.push_back(leaf);
                if (bsp.leaves[leaf].contents == kContentsSky)
                    return;
                continue;
            }
            const BspNode &node = bsp.nodes[part.child];
            const BspPlane &plane = bsp.planes[node.plane];
            double off = -plane.dist, along = 0;
            for (int a = 0; a < 3; ++a)
                off += plane.normal[a] * at[a], along += plane.normal[a] * way[a];
            const double a = off + along * part.from, b = off + along * part.to;
            const int first = a >= 0 ? 0 : 1;
            if ((a >= 0) == (b >= 0))
            {
                waiting.push_back({node.children[first], part.from, part.to});
                continue;
            }
            const double t = -off / along;
            waiting.push_back({node.children[first ^ 1], t, part.to});
            waiting.push_back({node.children[first], part.from, t});
        }
    }

    void testSeen(const std::string &map, const BspFile &was, const BspFile &now)
    {
        const int leaves = was.visLeafCount();
        std::vector<std::vector<std::uint8_t>> before(1), after(1);
        for (int leaf = 1; leaf <= leaves; ++leaf)
        {
            before.push_back(was.decompressVis(leaf));
            after.push_back(now.decompressVis(leaf));
        }
        long long added = 0, oneWay = 0, listed = 0, left = 0;
        for (int from = 1; from <= leaves; ++from)
        {
            if (was.leaves[from].contents == kContentsSolid)
                continue;
            for (int to = 1; to <= leaves; ++to)
            {
                const bool sees = has(after[from], to);
                listed += has(before[from], to);
                left += sees;
                added += sees && !has(before[from], to);
                // (One way only where the map had it so.)
                oneWay += sees && has(before[to], from) && !has(after[to], from) &&
                          was.leaves[to].contents != kContentsSolid;
            }
        }
        // (Leaves that see nearly the same share one list, of what any of
        // them does: that adds a little, one way.)
        check(added * 20 <= left, map + ": " + std::to_string(added) + " leaves on lists the map did not have them on");
        check(oneWay * 10 <= left, map + ": " + std::to_string(oneWay) + " pairs seen one way only");
        // (A map with little listed for nothing has little to lose.)
        check(left - added < listed, map + ": the lists are no shorter");

        std::uint32_t dice = 12345;
        const auto unit = [&]() { return (dice = dice * 1664525u + 1013904223u) / 4294967296.0; };
        std::vector<int> met;
        long long lines = 0, missed = 0;
        int eyes = 0;
        for (int tries = 0; tries < 20000 && eyes < 200; ++tries)
        {
            const int leaf = 1 + static_cast<int>(unit() * leaves);
            const BspLeaf &l = was.leaves[leaf];
            double at[3];
            for (int a = 0; a < 3; ++a)
                at[a] = l.mins[a] + unit() * (l.maxs[a] - l.mins[a]);
            if (l.contents != kContentsEmpty || was.leafAt(at) != leaf)
                continue;
            ++eyes;
            constexpr int kLines = 5000;
            for (int n = 0; n < kLines; ++n)
            {
                const double z = 1 - 2 * (n + 0.5) / kLines, turn = n * 2.399963229728653, r = std::sqrt(1 - z * z);
                const double way[3] = {r * std::cos(turn), r * std::sin(turn), z};
                look(was, at, way, met);
                ++lines;
                missed += std::any_of(met.begin(), met.end(), [&](int other)
                                      { return other <= leaves && has(before[leaf], other) && !has(after[leaf], other); });
            }
        }
        check(eyes == 200, map + ": too few places to look from");
        check(missed * 20000 <= lines, map + ": " + std::to_string(missed) + " of " + std::to_string(lines) +
                                           " lines of sight meet a leaf left off");
        std::printf("%s: %lld pairs of leaves -> %lld, %lld of %lld lines missed; %lld added, %lld one way\n", map.c_str(), listed, left,
                    missed, lines, added, oneWay);
    }

    bool sameHull(const CookedLevel &a, int x, const CookedLevel &b, int y, long long &nodes)
    {
        if (x < 0 || y < 0)
            return x == y;
        ++nodes;
        const ClipNode &one = a.clipNodes[x], &two = b.clipNodes[y];
        const Plane &p = a.planes[one.plane], &q = b.planes[two.plane];
        return p.dist == q.dist && std::equal(p.normal, p.normal + 3, q.normal) &&
               sameHull(a, one.children[0], b, two.children[0], nodes) &&
               sameHull(a, one.children[1], b, two.children[1], nodes);
    }

    void testGlows()
    {
        const auto glow = [](const char *at, const char *amount, const char *name = "")
        {
            Entity e;
            e.pairs = {{"classname", "env_glow"}, {"model", "sprites/glow01.spr"}, {"origin", at},
                       {"rendermode", "3"},       {"renderamt", amount},           {"targetname", name}};
            return e;
        };
        // A room 1024 units across, with a wall of solid past x = 100.
        BspFile bsp;
        bsp.planes.resize(1);
        bsp.planes[0].normal[0] = 1;
        bsp.planes[0].dist = 100;
        bsp.nodes.resize(1);
        bsp.nodes[0].plane = 0;
        bsp.nodes[0].children[0] = -1;
        bsp.nodes[0].children[1] = -2;
        bsp.leaves.resize(2);
        bsp.leaves[0].contents = kContentsSolid;
        bsp.leaves[1].contents = kContentsEmpty;
        bsp.models.resize(1);
        std::vector<Entity> glows{glow("0 0 0", "128"), glow("32 0 0", "128"), glow("16 0 0", "128"),
                                  glow("0 0 200", "128"), glow("0 0 210", "128", "lamp"), glow("0 0 220", "64")};
        check(thinGlows(bsp, glows) == 2, "two glows of a pair become one, twice, and no more");
        double at[3] = {};
        check(glows[1].className() == "info_null" && glows[0].vec3("origin", at) && at[0] == 16,
              "the one that is left is halfway");
        check(std::atof(std::string(glows[0].value("renderamt")).c_str()) > 128, "... and brighter");
        check(glows[2].className() == "env_glow", "three do not become one");
        check(glows[5].className() == "info_null" && glows[4].className() == "env_glow",
              "one that can be switched is no part of a pair");
        check(!glows[3].value(kSpriteFarKey).empty() && glows[4].value(kSpriteFarKey).empty(),
              "one that can be switched is left alone");
        std::vector<Entity> walled{glow("98 0 0", "128"), glow("99 0 0", "128"), glow("140 0 0", "128")};
        check(thinGlows(bsp, walled) == 1 && walled[2].className() == "env_glow", "not through a wall");
        // What the converter writes is what the console reads.
        LogicRecord record = {};
        const std::int32_t d[3] = {300, 0, 400};
        check(!spriteTooFar(record, d), "no distance: always drawn");
        record.extra[3] = 2 | 500u << 16;
        check(!spriteTooFar(record, d), "drawn as far as it says");
        record.extra[3] = 2 | 499u << 16;
        check(spriteTooFar(record, d), "... and no further");
    }

    void testCook(const std::string &map, const BspFile &bsp)
    {
        CookedLevel plain, heavy;
        CookReport plainReport, heavyReport;
        CookOptions options;
        options.dsiRefine = false;
        std::string error;
        check(cookLevel(bsp, options, {}, plain, plainReport, error), map + ": " + error);
        options.heavyMap = true;
        check(cookLevel(bsp, options, {}, heavy, heavyReport, error), map + " (heavy): " + error);
        if (g_failures != 0)
            return;

        check(plain.models.size() == heavy.models.size(), map + ": models lost");
        long long nodes = 0;
        for (std::size_t m = 0; m < plain.models.size(); ++m)
            check(sameHull(plain, plain.models[m].clipStanding, heavy, heavy.models[m].clipStanding, nodes) &&
                      sameHull(plain, plain.models[m].clipCrouched, heavy, heavy.models[m].clipCrouched, nodes),
                  map + ": model " + std::to_string(m) + " is not as solid as it was");
        const auto solid = [](const CookedLevel &level)
        {
            std::vector<int> models;
            for (const Brush &brush : level.brushes)
                if ((brush.flags & kBrushSolid) != 0)
                    models.push_back(brush.model);
            std::sort(models.begin(), models.end());
            return models;
        };
        check(solid(plain) == solid(heavy), map + ": a brush in the way is gone");

        const std::size_t own = plain.leaves.size();
        const int world = heavy.models[0].surfaceCount;
        std::vector<char> taken(heavy.nodes.size() + own, 0);
        int copies = 0;
        for (std::size_t l = 0; l < heavy.leaves.size(); ++l)
        {
            const Leaf &leaf = heavy.leaves[l];
            const bool copy = (leaf.flags & kLeafFar) != 0;
            check(copy == (l >= own), map + ": a copy among the map's own leaves");
            if (!copy)
                continue;
            ++copies;
            check(leaf.parent < heavy.nodes.size() && leaf.visOfs > 0, map + ": a copy of nothing");
            for (int k = 0; k < leaf.markCount; ++k)
            {
                const Surface &surface = heavy.surfaces[heavy.marks[leaf.firstMark + k]];
                const int index = heavy.marks[leaf.firstMark + k];
                bool brush = false;
                for (std::size_t m = 1; m < heavy.models.size() && !brush; ++m)
                    brush = index >= heavy.models[m].firstSurface &&
                            index < heavy.models[m].firstSurface + heavy.models[m].surfaceCount;
                check(!brush && surface.gxWords != 0, map + ": a copy lists what is not the world's");
            }
            const Leaf &last = heavy.leaves[l - 1];
            if (l > own && last.parent == leaf.parent && last.flags == leaf.flags)
            {
                check(last.visOfs < leaf.visOfs, map + ": a part's copies out of order");
                continue;
            }
            // The whole of its branch, which no other part may hold.
            std::vector<int> under{heavy.nodes[leaf.parent].children[(leaf.flags & kLeafFarBack) != 0 ? 1 : 0]};
            while (!under.empty())
            {
                const int child = under.back();
                under.pop_back();
                char &mark = taken[child < 0 ? heavy.nodes.size() + static_cast<std::size_t>(-1 - child)
                                             : static_cast<std::size_t>(child)];
                if (child != -1) // (the one solid leaf is under many)
                {
                    check(mark == 0, map + ": two parts hold the same leaf");
                    mark = 1;
                }
                if (child >= 0)
                {
                    under.push_back(heavy.nodes[child].children[0]);
                    under.push_back(heavy.nodes[child].children[1]);
                }
            }
        }
        check(copies > 0, map + ": no far copies");
        std::printf("%s: %lld hull nodes the same, %d brushes merged, %d surfaces of the world, %d copies\n", map.c_str(),
                    nodes, heavyReport.mergedBrushes, world, copies);
    }
} // namespace

int main()
{
    testGlows();
    const char *dir = std::getenv("HLDS_VALVE_DIR");
    if (dir == nullptr || *dir == '\0')
    {
        std::printf("test_heavymaps: HLDS_VALVE_DIR not set, the game's maps were not read\n");
        return 77;
    }
    for (const char *map : {"contamination", "dy_uplink", "DY_DORMS"})
        check(isHeavyMap(map), std::string(map) + " is one of them");
    for (const char *map : {"crossfire", "dy_fubar", "uplink"})
        check(!isHeavyMap(map), std::string(map) + " is not one of them");
    // (contamination: one of the four. crossfire: one that never needed it.
    // dy_accident1: one of Decay's, if that is installed beside the game.)
    for (const std::string map : {"crossfire", "contamination", "dy_accident1"})
    {
        BspFile bsp;
        std::string error;
        const std::string folder = map.rfind("dy_", 0) == 0 ? std::string(dir) + "/../decay" : std::string(dir);
        if (!bsp.load(folder + "/maps/" + map + ".bsp", error))
        {
            std::printf("test_heavymaps: %s: %s (skipped)\n", map.c_str(), error.c_str());
            continue;
        }
        const BspFile was = bsp;
        tightenVisibility(bsp);
        testSeen(map, was, bsp);
        testCook(map, bsp);
    }
    if (g_failures == 0)
        std::printf("test_heavymaps: ok\n");
    return g_failures == 0 ? 0 : 1;
}
