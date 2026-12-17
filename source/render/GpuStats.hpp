#pragma once

// What the 3D hardware says about the frames it was given.
//
// The renderer keeps to a budget of its own (WorldDraw), but that is a count
// made on the CPU before clipping. The hardware has the last word, in three
// places:
//
//  - the polygon and vertex RAM counters: what a frame really used;
//  - DISP3DCNT bit 13: a frame asked for more than the 2048 polygons or 6144
//    vertices there are, and the rest of it was dropped;
//  - DISP3DCNT bit 12 and RDLINES_COUNT: the rasteriser draws 48 lines ahead
//    of the screen, and a line with too much on it eats into that lead. The
//    counter is the smallest lead of the last frame (46 is a frame with time
//    to spare); the bit says it ran out, and lines were shown unfinished.
//
// Both bits stay set until they are written to, so they are read and cleared
// once a frame, in the vertical blank. An emulator may not model the line
// buffer at all: the numbers that matter are a console's, which is why they
// can be written to the card (perf.txt) as well as shown.

#include <cstdint>

#include "HlYield.hpp"

namespace hlrt
{
    class GpuStats
    {
    public:
        /// The game's pace: a pass every two blanks, 30 a second. A pass
        /// that takes longer is slow (WorldDraw::govern), and counted
        /// (perf.txt's over-target).
        static constexpr int kTargetBlanks = 2;

        /// What the hardware reported since the last call of frame().
        struct Frame
        {
            bool underflow = false; ///< lines were shown unfinished
            bool overflow = false;  ///< polygons or vertices were dropped
            int lines = 46;         ///< the smallest lead, 0..46
        };

        /// From the vertical blank interrupt.
        static void onVblank();

        /// Once per pass, after it has been sent: gathers what the interrupt
        /// saw, with what the pass used and how many blanks it took.
        void frame(int polygons, int vertices, int vblanks);
        /// What the view cost a pass: whether it was cut off at a distance
        /// (and fogged there), and whether small things were being left out.
        void view(bool cut, bool brushCut, bool pressed)
        {
            map_.cut += cut;
            map_.brushCut += brushCut;
            map_.pressed += pressed;
        }
        /// What a pass left out that should not be: enemies in view not
        /// drawn, and effects (blood, a flash) in view not taken.
        void losses(int enemies, int effects, int seenEnemies = 0, int hidden = 0)
        {
            map_.enemiesCutTotal += static_cast<std::uint32_t>(enemies);
            map_.modelsHidden += static_cast<std::uint32_t>(hidden);
            map_.enemiesCut += enemies != 0;
            map_.enemiesSeenCut += seenEnemies != 0;
            map_.effectsRefused += static_cast<std::uint32_t>(effects);
        }
        /// What the pass sent of the world and left out of it, and the heap
        /// still free: totals and worsts for the measurements (perf.txt).
        void world(int polygons, int surfacesCut, int detailCut, int brushesDropped, int brushesOverflow,
                   std::uint32_t heapFree)
        {
            map_.polygonsSum += static_cast<std::uint32_t>(polygons);
            map_.detailCutSum += static_cast<std::uint32_t>(detailCut);
            map_.surfacesCutSum += static_cast<std::uint32_t>(surfacesCut);
            map_.brushesDroppedSum += static_cast<std::uint32_t>(brushesDropped);
            map_.brushesOverflowSum += static_cast<std::uint32_t>(brushesOverflow);
            if (surfacesCut > map_.surfacesCutMost)
                map_.surfacesCutMost = surfacesCut;
            if (brushesDropped > map_.brushesDroppedMost)
                map_.brushesDroppedMost = brushesDropped;
            if (heapFree < map_.heapLeast)
                map_.heapLeast = heapFree;
        }
        /// What the walk counted for the pass (before clipping) beside what
        /// the hardware held (after): how far the second runs past the
        /// first, the worst and nineteen passes in twenty, and what the
        /// hardware held on the passes the walk filled. (What the pass's
        /// budget can be, under the hardware's 2048 and 6144.)
        /// (`farPolygons`: what of `polygons` was the world's far half, sent
        /// last.)
        /// The other way round, the gap: what was counted and clipped away
        /// -- room a tighter cull could give back -- its mean, most and
        /// nineteen passes in twenty, and its mean over the passes the walk
        /// filled, beside what those passes left out (`cutPolygons`): there,
        /// a polygon saved is one more drawn.
        /// (`worldPolygons`, `hwWorldPolygons`: the same for the world's
        /// surfaces alone, the hardware's -1 when not known: what of the gap
        /// is the world's, which a cull of the world can give back.)
        void clipping(int polygons, int vertices, int hwPolygons, int hwVertices, bool full, int farPolygons,
                      int cutPolygons, int worldPolygons, int hwWorldPolygons)
        {
            if (hwWorldPolygons >= 0)
            {
                const int worldGap = worldPolygons > hwWorldPolygons ? worldPolygons - hwWorldPolygons : 0;
                map_.worldGapSum += static_cast<std::uint32_t>(worldGap);
                map_.worldGapMost = worldGap > map_.worldGapMost ? worldGap : map_.worldGapMost;
                if (full)
                    map_.fullWorldGapSum += static_cast<std::uint32_t>(worldGap);
            }
            map_.farPolygonsSum += static_cast<std::uint32_t>(farPolygons);
            const int gap = polygons > hwPolygons ? polygons - hwPolygons : 0;
            map_.gapSum += static_cast<std::uint32_t>(gap);
            map_.gapMost = gap > map_.gapMost ? gap : map_.gapMost;
            ++map_.gaps[gap >= kBuckets * kGapStep ? kBuckets - 1 : gap >> kGapShift];
            if (full)
            {
                ++map_.fullPasses;
                map_.fullGapSum += static_cast<std::uint32_t>(gap);
                map_.fullCutSum += static_cast<std::uint32_t>(cutPolygons);
            }
            const int p = hwPolygons - polygons, v = hwVertices - vertices;
            map_.excessPolygonsMost = p > map_.excessPolygonsMost ? p : map_.excessPolygonsMost;
            map_.excessVerticesMost = v > map_.excessVerticesMost ? v : map_.excessVerticesMost;
            ++map_.excessPolygons[bucket(p, kPolygonStep)];
            ++map_.excessVertices[bucket(v, kVertexStep)];
            if (full)
            {
                map_.fullPolygonsMost = hwPolygons > map_.fullPolygonsMost ? hwPolygons : map_.fullPolygonsMost;
                map_.fullVerticesMost = hwVertices > map_.fullVerticesMost ? hwVertices : map_.fullVerticesMost;
            }
        }
        /// What the governor added to the pass's budget for what is thrown
        /// away off the screen (less than 0: held back), as it left it.
        void spare(int extra)
        {
            map_.spareSum += extra;
            ++map_.sparePasses;
        }
        /// What is in hand: as counted, and as the hardware kept it (-1: not
        /// known). Kept more than counted is a count too low -- or a
        /// triangle the converter left out that is seen (ViewModelTrim):
        /// how many passes, and by how much at most.
        void held(int counted, int kept)
        {
            if (kept < 0)
                return;
            ++map_.heldPasses;
            map_.heldCountedSum += static_cast<std::uint32_t>(counted);
            map_.heldKeptSum += static_cast<std::uint32_t>(kept);
            if (kept > counted)
            {
                ++map_.heldOver;
                map_.heldOverMost = kept - counted > map_.heldOverMost ? kept - counted : map_.heldOverMost;
            }
        }
        /// A pass the hardware ran out of room in (DISP3DCNT bit 13): what it
        /// held, what was counted and of what, and what the effects were.
        /// The one that held the fewest polygons is kept for perf.txt's
        /// "overflow-pass": the polygon list is 40 KB, 24 bytes a quad and 4
        /// more a clip, so it fills before 2048 when
        /// the pass is mostly quads, or much is clipped.
        struct OverflowPass
        {
            int hwPolygons = 0, hwVertices = 0;   ///< what it held (the registers stop at the overflow)
            int polygons = 0, vertices = 0;       ///< what was counted
            int world = 0, models = 0, rest = 0, held = 0; ///< counted, by part
            int hwWorld = -1, hwModels = -1, hwRest = -1, hwHeld = -1; ///< held, by part (profiling build)
            int items = 0;     ///< the effects' list: see-through things sent, each its own polygon ID
            int lateGlows = 0; ///< glows the models added after the pass was costed
            int nearPieces = 0; ///< beam pieces with an end nearer than a few units
            int spare = 0;     ///< what the budget took on beyond its own (WorldDraw::heldBack, negated)
        };
        void overflowPass(const OverflowPass &pass)
        {
#ifdef HLDS_CHILD
            (void)pass; // (nothing to write it to)
#else
            if (!last_.overflow)
                return;
            if (map_.overflowSeen == 0 || pass.hwPolygons < map_.worstOverflow.hwPolygons)
                map_.worstOverflow = pass;
            ++map_.overflowSeen;
#endif
        }
        /// The other models, and the rest (brushes, the lamp's light,
        /// effects): as counted, and as kept (-1: not known).
        void parts(int models, int modelsKept, int rest, int restKept)
        {
            if (modelsKept < 0 || restKept < 0)
                return;
            ++map_.partPasses;
            map_.modelsCountedSum += static_cast<std::uint32_t>(models);
            // (Counted for less than the hardware kept: ModelDraw::plan's
            // share of each model on the screen was short.)
            if (modelsKept > models)
            {
                ++map_.modelsOver;
                map_.modelsOverMost = modelsKept - models > map_.modelsOverMost ? modelsKept - models : map_.modelsOverMost;
            }
            map_.modelsKeptSum += static_cast<std::uint32_t>(modelsKept);
            map_.restCountedSum += static_cast<std::uint32_t>(rest);
            map_.restKeptSum += static_cast<std::uint32_t>(restKept);
        }
        /// What the view's planes, and the box test (HLDS_BOX_TEST), left
        /// out of the world this pass (the box test's in polygons too: what
        /// a tighter test of a surface could save); and whether the box
        /// test was not done.
        /// What gave way this pass before the world's far end (HlYield.hpp):
        /// the step it was drawn at, whether it was cut all the same and
        /// whether anything was still left above that step to give way
        /// (`optionalLeft`), why the ladder went up after it (kYieldWhy...,
        /// 0: it did not), what the DSi's light held back would have cost,
        /// what the step gave back, and the marks in view not drawn.
        void yield(int level, bool cut, bool optionalLeft, int rose, int overlayHeld, int freed, int marksCut)
        {
            ++map_.yieldPasses[level < 0 ? 0 : (level > hldata::kYieldMost ? hldata::kYieldMost : level)];
            if (cut && optionalLeft)
                ++map_.cutWhileOptional;
            if (cut && !optionalLeft)
                ++map_.cutAtYieldTop;
            map_.yieldRiseCut += rose == 1;
            map_.yieldRiseOverflow += rose == 2;
            map_.yieldRiseLines += rose == 3;
            map_.overlayHeldSum += static_cast<std::uint32_t>(overlayHeld);
            map_.yieldFreedSum += static_cast<std::uint32_t>(freed < 0 ? 0 : freed);
            map_.marksCutSum += static_cast<std::uint32_t>(marksCut);
        }
        void culls(int sphereOut, int boxOut, int boxOutPolygons, bool boxSkipped)
        {
            map_.sphereOutSum += static_cast<std::uint32_t>(sphereOut);
            map_.boxOutSum += static_cast<std::uint32_t>(boxOut);
            map_.boxOutPolygonsSum += static_cast<std::uint32_t>(boxOutPolygons);
            map_.boxSkipped += boxSkipped;
        }
        const Frame &last() const { return last_; }

        /// The lowest lead since this was last asked (the overlay asks).
        int takeLowLines();
        int underflows() const { return map_.underflows; }
        int overflows() const { return map_.overflows; }

        /// Start counting again, for a new map.
        void beginMap();
        /// Add a line about the map so far to perf.txt on the card.
        bool writeLog(const char *map, const char *mode) const;

    private:
        /// clipping()'s counts of passes by how far over they ran: steps of
        /// these, the first bucket all of sixteen steps under or more (the
        /// hardware's count is mostly well under the walk's).
        static constexpr int kBuckets = 32;
        static constexpr int kPolygonStep = 16, kVertexStep = 64;
        /// clipping()'s gap, by steps of this from 0 (the last bucket: all
        /// of 31 steps or more).
        static constexpr int kGapShift = 5, kGapStep = 1 << kGapShift;
        /// The gap nineteen passes in twenty stay at or under (the top of
        /// their bucket).
        static int gap95(const std::uint32_t *counts, std::uint32_t passes);
        static int bucket(int excess, int step)
        {
            // (Shifted up first: a division rounds towards 0, and a pass a
            // little under is to go with those under, not over.)
            const int up = excess + 16 * step;
            const int b = up < 0 ? 0 : up / step;
            return b >= kBuckets ? kBuckets - 1 : b;
        }
        /// The excess nineteen passes in twenty stay at or under (the top
        /// of their bucket).
        static int under95(const std::uint32_t *counts, std::uint32_t passes, int step);
        struct Totals
        {
            std::uint32_t frames = 0;
            int underflows = 0;
            int overflows = 0;
            int lowLines = 46;
            int polygons = 0; ///< the most in one pass
            int vertices = 0;
            int vblanks = 0;  ///< the longest pass
            std::uint32_t slow = 0; ///< passes that took more than one blank
            std::uint32_t overTarget = 0; ///< ... more than kTargetBlanks: under 30 a second
            std::int32_t spareSum = 0; ///< spare(): over the passes
            std::uint32_t sparePasses = 0;
            std::uint32_t cut = 0;     ///< passes cut off at a distance
            std::uint32_t brushCut = 0; ///< passes with a brush entity left out for room
            std::uint32_t pressed = 0; ///< passes with the small and far left out
            std::uint32_t enemiesCut = 0;     ///< passes with an enemy in view not drawn
            std::uint32_t enemiesSeenCut = 0; ///< ... one not behind a wall
            std::uint32_t modelsHidden = 0;   ///< models in view behind a wall, not drawn (all passes)
            std::uint32_t effectsRefused = 0; ///< effects in view not taken, in all
            std::uint32_t enemiesCutTotal = 0; ///< enemies in view not drawn, in all passes
            // (world(): sums over the passes, the worst of one pass.)
            std::uint32_t polygonsSum = 0;
            std::uint32_t surfacesCutSum = 0;
            std::uint32_t detailCutSum = 0; ///< left out as small and far (World detail)
            std::uint32_t brushesDroppedSum = 0;
            std::uint32_t brushesOverflowSum = 0;
            int surfacesCutMost = 0;
            int brushesDroppedMost = 0;
            std::uint32_t heapLeast = 0xFFFFFFFFu;
            // (clipping(): the hardware's count less the walk's.)
            int excessPolygonsMost = -100000, excessVerticesMost = -100000;
            std::uint32_t excessPolygons[kBuckets] = {}, excessVertices[kBuckets] = {};
            int fullPolygonsMost = 0, fullVerticesMost = 0;
            std::uint32_t farPolygonsSum = 0;
            std::uint32_t sphereOutSum = 0, boxOutSum = 0, boxOutPolygonsSum = 0, boxSkipped = 0;
            // (yield(): passes at each step, and why.)
            std::uint32_t yieldPasses[hldata::kYieldMost + 1] = {};
            std::uint32_t cutWhileOptional = 0, cutAtYieldTop = 0, yieldRiseCut = 0, yieldRiseOverflow = 0, yieldRiseLines = 0;
            std::uint32_t overlayHeldSum = 0, yieldFreedSum = 0, marksCutSum = 0;
            // (clipping(): the walk's count less the hardware's.)
            std::uint32_t gapSum = 0, gaps[kBuckets] = {};
            int gapMost = 0;
            std::uint32_t fullPasses = 0, fullGapSum = 0, fullCutSum = 0;
            std::uint32_t worldGapSum = 0, fullWorldGapSum = 0;
            int worldGapMost = 0;
            // (held(): over the passes it was measured.)
            std::uint32_t heldPasses = 0, heldCountedSum = 0, heldKeptSum = 0, heldOver = 0;
            int heldOverMost = 0;
            // (parts().)
            std::uint32_t partPasses = 0, modelsCountedSum = 0, modelsKeptSum = 0, restCountedSum = 0, restKeptSum = 0;
            std::uint32_t modelsOver = 0; ///< passes whose models kept more than was counted
            int modelsOverMost = 0;
#ifndef HLDS_CHILD
            // (overflowPass().)
            std::uint32_t overflowSeen = 0;
            OverflowPass worstOverflow;
#endif
        };
        Frame last_;
        Totals map_;
        int lowLines_ = 46;
    };

    extern GpuStats gpuStats;
} // namespace hlrt
