// What gives way before the world's far end is cut (shared/HlYield.hpp):
// the ladder's step between passes, and the far pieces' choice. Thumb: it
// runs once a pass, and a Download Play child has little room.

#include "global_header.hpp"
#include "render/WorldDraw.hpp"

#include "data/LevelFile.hpp"
#include "render/HudDraw.hpp"

namespace hlrt
{
    using namespace hldata;

    bool WorldDraw::stepYield(bool overflow)
    {
        YieldReport report;
        report.cut = stats_.budgetHit || stats_.brushCut;
        report.overflow = overflow;
        // (What the pass had to spare, by the scarcer of the two.)
        const int sparePolygons = polygonBudget() * 15 / 16 - (stats_.polygons + stats_.droppedPolygons);
        const int spareVertices = (vertexBudget() * 15 / 16 - (stats_.vertices + stats_.droppedVertices)) / 3;
        report.spare = sparePolygons < spareVertices ? sparePolygons : spareVertices;
        report.freed = stats_.yieldFreed;
        report.steps = yieldSteps(level.loaded() && level.fineSurfaces() > 0, hudDraw.lampAlight());
        // (Down on its own word: room for what its step gave back. Waiting
        // for World detail's pressure to go first held it at its top on
        // c1a2, whose pressure never relaxes -- docs/TECHNICAL.md.)
        const bool took = yieldStep(yield_, report);
        level.holdDsiLight(yield_.level >= kYieldOverlay);
        yieldSteps_ = report.steps;
        if (took)
            yieldRose_ = yield_.why;
        return took;
    }

    int fitNearest(std::uint32_t *keys, int count, const std::int16_t (*cost)[2], int room, int yield,
                   std::uint8_t *order, int &found, int &polygons, int &vertices)
    {
        // (Nearest first: the key is the distance over the slot.)
        for (int i = 1; i < count; ++i)
        {
            const std::uint32_t key = keys[i];
            int at = i;
            while (at > 0 && keys[at - 1] > key)
            {
                keys[at] = keys[at - 1];
                --at;
            }
            keys[at] = key;
        }
        const int full = room;
        room = yieldMarksRoom(room, yield);
        int fullPolygons = polygons;
        for (int i = 0; i < count; ++i)
        {
            const int slot = static_cast<int>(keys[i] & 0xFF);
            const int p = cost[slot][0], v = cost[slot][1];
            if (fullPolygons + p <= full)
                fullPolygons += p;
            if (polygons + p > room || vertices + v > room * 3)
                continue;
            polygons += p;
            vertices += v;
            order[found++] = static_cast<std::uint8_t>(slot);
        }
        return fullPolygons > polygons ? fullPolygons - polygons : 0;
    }
} // namespace hlrt
