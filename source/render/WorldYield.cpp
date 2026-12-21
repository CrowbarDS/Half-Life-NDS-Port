// What gives way before the world's far end is cut (shared/HlYield.hpp):
// the ladder's step between passes, and the far pieces' choice. Thumb: it
// runs once a pass, and a Download Play child has little room.

#include "global_header.hpp"
#include "render/WorldDraw.hpp"

#include "HlLevel.hpp"
#include "data/LevelFile.hpp"
#include "render/Camera.hpp"
#include "render/HudDraw.hpp"

namespace hlrt
{
    using namespace hldata;

    bool WorldDraw::stepYield(bool overflow, bool strain)
    {
        YieldReport report;
        report.cut = stats_.budgetHit || stats_.brushCut;
        report.overflow = overflow;
        report.strain = strain;
        // (What the pass had to spare, by the scarcer of the two.)
        const int sparePolygons = polygonBudget() * 15 / 16 - (stats_.polygons + stats_.droppedPolygons);
        const int spareVertices = (vertexBudget() * 15 / 16 - (stats_.vertices + stats_.droppedVertices)) / 3;
        report.spare = sparePolygons < spareVertices ? sparePolygons : spareVertices;
        yieldSpare_ = report.spare;
        report.freed = stats_.yieldFreed;
        report.steps = yieldSteps(level.loaded() && level.fineSurfaces() > 0, hudDraw.lampAlight(),
                                  settings.graphics.debris != kDebrisFull, level.waterRead());
        // (Down on its own word: room for what its step gave back. Waiting
        // for World detail's pressure to go first held it at its top on
        // c1a2, whose pressure never relaxes -- docs/TECHNICAL.md.)
        const bool took = yieldStep(yield_, report);
        level.holdDsiLight(yield_.level >= kYieldOverlay);
        level.holdWater(yield_.level >= kYieldWater);
        yieldSteps_ = report.steps;
        if (took)
            yieldRose_ = yield_.why;
        return took;
    }

    void WorldDraw::stepAutoDistance(bool overflow, bool yielded)
    {
        const int mapFar = level.loaded() ? static_cast<int>(level.view.header->farUnits) : 0;
        if (settings.graphics.drawDistance != kDistanceAuto)
        {
            // (Not asked for: back at the map's own far end, for when it is.)
            autoFar_ = AutoDistanceState{};
            autoFar_.far = autoDistanceTop(mapFar);
            camera.drawFarUnits = drawDistanceFor(settings.graphics.drawDistance, mapFar);
            return;
        }
        AutoDistanceReport report;
        report.cut = stats_.budgetHit;
        report.cutDistance = stats_.budgetHit ? stats_.cutDistance : 0;
        report.brushCut = stats_.brushCut;
        report.overflow = overflow;
        report.yielded = yielded;
        report.spare = yieldSpare_;
        report.mapFar = mapFar;
        report.share = modelPolygons_ + brushPolygons_ + lampPolygons_;
        autoDistanceStep(autoFar_, report);
        camera.drawFarUnits = autoFar_.far;
    }

    void WorldDraw::fogTake(bool now)
    {
        // (As the player has it: none; only where a view is cut; or always
        // there, at their distance -- and nearer for a cut. For heavy maps,
        // the middle one is the last: most views are cut, and fog that comes
        // and goes with the cut would pump. HlFog.hpp.)
        const GraphicsSettings &say = settings.graphics;
        const bool heavy =
            level.loaded() && levelIsHeavy(level.view.header->worstPolygons, level.view.header->worstVertices);
        const int mapFar = level.loaded() ? static_cast<int>(level.view.header->farUnits) : 0;
        // (Nor is the fog brought in by a cut in the frames after a load:
        // settle_.)
        const bool cut = settle_ == 0 && (stats_.budgetHit || stats_.brushCut);
        int cutDistance = stats_.budgetHit ? stats_.cutDistance : kNoFog;
        if (stats_.brushCut && stats_.brushCutDistance < cutDistance)
            cutDistance = stats_.brushCutDistance;
        const FogWant wanted = fogWanted(say, say.fog == kFogWhenNeeded && heavy, mapFar, cut, cutDistance, autoDistance());
        const int want = wanted.end > kNoFog ? kNoFog : wanted.end;
        if (now)
        {
            if (!cut || want >= fogEnd_)
                return;
            fogEnd_ = want;
        }
        else
        {
            // (Switched off: gone at once, a cut's too.)
            if (say.fog == kFogOff || say.fogStrength == 0)
                fogEnd_ = kNoFog;
            if (want < fogEnd_ && cut)
                fogEnd_ = want;
            else if (want < fogEnd_)
                fogEnd_ -= (fogEnd_ - want + 3) / 4;
            else if (want > fogEnd_)
                fogEnd_ += (fogEnd_ >> 7) + 1;
            if (fogEnd_ > kNoFog)
                fogEnd_ = kNoFog;
        }
        // (Going out, it stays the fog it was until it is gone. Solid at its
        // end for a cut, it stays so a second after the last: a view on the
        // edge of a cut does not make its far end flicker.)
        constexpr int kSolidHold = 30;
        if (wanted.end < kNoFog)
        {
            if (wanted.hidesEdge)
                fogSolidHold_ = kSolidHold;
            else if (!now && fogSolidHold_ > 0)
                --fogSolidHold_;
            fogSolid_ = wanted.hidesEdge || fogSolidHold_ > 0;
            fogStrength_ = wanted.strength;
            fogCut_ = cut; // (the sky with it: what is left out shows fog)
        }
        fogOn_ = fogEnd_ < kNoFog;
        if (!fogOn_)
            fogCut_ = false;
        // What is behind everything is the fog's colour while there is fog,
        // or the far end of a cut view would show against it; and black
        // otherwise.
        const std::uint16_t behind =
            fogOn_ ? kFogColour[say.fogColour < kFogColours ? say.fogColour : 0] : std::uint16_t(0);
        if (behind != behind_)
        {
            behind_ = behind;
            // (A liquid's colour while the eye is in one: liquidFog.)
            if (liquidFog_ == 0)
                NEA_ClearColorSet(behind, 31, 63);
        }
        if (now)
            applyFog();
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
