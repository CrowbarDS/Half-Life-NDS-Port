#pragma once

// What gives way, and in what order, when a pass has no room for all of it.
//
// The world's far end is what is cut last: before it, what is only there to
// look better gives way, a step at a time --
//
//   1. a DSi's finer light on the walls (when the player turned it on),
//   2. the water's ripples (when it ripples: it is still instead),
//   3. the lamp's light on a coarser grid, and less of it,
//   4. ... on its coarsest,
//   5. the far marks on the walls and the far pieces (half the marks' share
//      and the pieces' allowances: the nearest are kept),
//   6. ... down to a quarter,
//
// and only then the world: World detail's pressure (small, far surfaces
// left out), and last the cut at a distance, under fog. (With Decals/debris
// full, steps 5 and 6 are not there: the world goes first.)
//
// The ladder goes up a step for each pass that was cut, or whose lines the
// rasteriser (nearly) left unfinished, at once (either is seen); and down a
// step only after passes on end that would have had room
// for what that step gives back -- let down less readily each time it has to
// go straight back up, as the pressure is (WorldDraw::govern). Steps that
// change nothing (no DSi light, still water, no lamp lit) are passed over
// both ways.
//
// std-only and inline: the host tests drive it (test_ui).

#include <cstdint>

#include "HlFog.hpp"

namespace hldata
{
    inline constexpr int kYieldOverlay = 1;      ///< the DSi's light over the walls left off
    inline constexpr int kYieldWater = 2;        ///< the water still, not rippling
    inline constexpr int kYieldLampCoarse = 3;   ///< the lamp's grid a step coarser, 3/4 of its room
    inline constexpr int kYieldLampCoarsest = 4; ///< ... at its coarsest, half its room
    inline constexpr int kYieldMarksHalf = 5;    ///< the far marks and pieces: half their share
    inline constexpr int kYieldMarksLeast = 6;   ///< ... a quarter
    inline constexpr int kYieldMost = 6;

    /// Passes the ladder waits, at the least and at the most, with room for a
    /// step before it comes down that step.
    inline constexpr int kYieldWait = 60, kYieldWaitMost = kYieldWait * 16;

    /// Which steps change anything on this map, now (bit n: step n).
    /// `marks`: whether the marks and pieces may give way (not with
    /// Decals/debris full); `water`: whether its water ripples.
    inline constexpr std::uint8_t yieldSteps(bool overlay, bool lamp, bool marks = true, bool water = false)
    {
        return static_cast<std::uint8_t>((overlay ? 1u << kYieldOverlay : 0u) | (water ? 1u << kYieldWater : 0u) |
                                         (lamp ? (1u << kYieldLampCoarse) | (1u << kYieldLampCoarsest) : 0u) |
                                         (marks ? (1u << kYieldMarksHalf) | (1u << kYieldMarksLeast) : 0u));
    }

    struct YieldState
    {
        std::uint8_t level = 0;
        /// Why it last went up (kYieldWhy...), for the log.
        std::uint8_t why = 0;
        std::uint16_t easy = 0;      ///< passes on end with room for the step below
        std::uint16_t wait = kYieldWait;
        std::uint16_t sinceDrop = 0; ///< passes since it last came down
        std::uint16_t sinceRise = 0; ///< ... since it last went up
    };
    inline constexpr std::uint8_t kYieldWhyCut = 1;      ///< the walk ran out of room
    inline constexpr std::uint8_t kYieldWhyOverflow = 2; ///< the hardware did
    inline constexpr std::uint8_t kYieldWhyLines = 3;    ///< the rasteriser (nearly) left lines unfinished

    /// What a pass said, for the ladder.
    struct YieldReport
    {
        bool cut = false;      ///< the walk or the brushes ran out of room
        bool overflow = false; ///< the hardware ran out of it
        /// The rasteriser left lines unfinished, or nearly (kBudgetLowLines):
        /// too many polygons across some lines, not too many in all. What
        /// gives way first is what lies in many small pieces -- rippling
        /// water, the lamp's grid, marks -- before the world is cut for it.
        bool strain = false;
        /// What the pass had to spare (its budget's 15/16, less what was
        /// counted and what World detail left out); less than 0: none.
        int spare = 0;
        /// What the step the ladder is on gave back this pass (polygons):
        /// what it would cost to come down a step.
        int freed = 0;
        std::uint8_t steps = 0; ///< yieldSteps
    };

    /// The next step above `level` that changes anything; kYieldMost + 1 if
    /// none does.
    inline constexpr int yieldAbove(int level, std::uint8_t steps)
    {
        for (int n = level + 1; n <= kYieldMost; ++n)
            if (steps & (1u << n))
                return n;
        return kYieldMost + 1;
    }
    /// ... and below it (0: none, all back).
    inline constexpr int yieldBelow(int level, std::uint8_t steps)
    {
        for (int n = level - 1; n > 0; --n)
            if (steps & (1u << n))
                return n;
        return 0;
    }

    /// A pass taken in. True when the ladder took the cut -- went up a step
    /// -- so that nothing else has to give way for it this pass (World
    /// detail's pressure waits); false when it is at its top (or there was
    /// no cut). `mayDrop`: whether it may come down this pass (not while
    /// World detail is still under pressure: that is let go first).
    inline bool yieldStep(YieldState &s, const YieldReport &r, bool mayDrop = true)
    {
        if (s.sinceDrop < 0xFFFF)
            ++s.sinceDrop;
        if (++s.sinceRise >= 1800)
        {
            // (A long while with no rise: as ready to come down as at first.)
            s.sinceRise = 0;
            if (s.wait > kYieldWait)
                s.wait = static_cast<std::uint16_t>(s.wait / 2);
        }
        // (A step that no longer changes anything -- the lamp put out -- is
        // not stood on.)
        while (s.level > 0 && !(r.steps & (1u << s.level)))
            s.level = static_cast<std::uint8_t>(yieldBelow(s.level, r.steps));
        if (r.cut || r.overflow || r.strain)
        {
            s.easy = 0;
            const int up = yieldAbove(s.level, r.steps);
            if (up > kYieldMost)
                return false;
            s.level = static_cast<std::uint8_t>(up);
            s.why = r.overflow ? kYieldWhyOverflow : (r.cut ? kYieldWhyCut : kYieldWhyLines);
            s.sinceRise = 0;
            if (s.sinceDrop < 600 && s.wait < kYieldWaitMost)
                s.wait = static_cast<std::uint16_t>(s.wait * 2);
            return true;
        }
        if (s.level == 0 || !mayDrop || r.spare < r.freed)
        {
            s.easy = 0;
            return false;
        }
        if (++s.easy >= s.wait)
        {
            s.easy = 0;
            s.sinceDrop = 0;
            s.level = static_cast<std::uint8_t>(yieldBelow(s.level, r.steps));
        }
        return false;
    }

    /// The lamp's grid at step `level` (texels: 16 or 32 at none, 64 at its
    /// coarsest).
    inline constexpr int yieldLampStep(bool dsi, int level)
    {
        const int base = dsi ? 16 : 32;
        if (level >= kYieldLampCoarsest)
            return 64;
        if (level >= kYieldLampCoarse)
            return base * 2;
        return base;
    }
    /// The lamp's room at step `level`, of `most`.
    inline constexpr int yieldLampRoom(int most, int level)
    {
        return level >= kYieldLampCoarsest ? most / 2 : (level >= kYieldLampCoarse ? most * 3 / 4 : most);
    }
    /// What the marks and the far pieces may have at step `level`, of `most`.
    inline constexpr int yieldMarksRoom(int most, int level)
    {
        return level >= kYieldMarksLeast ? most / 4 : (level >= kYieldMarksHalf ? most / 2 : most);
    }
    /// ... and as the player has Decals/debris (kDebris*, HlFog.hpp), of
    /// what they always had (`most`): half, all of it, or -- full, on a
    /// DSi, which has room -- a third more.
    inline constexpr int debrisRoom(int most, int debris, bool dsi)
    {
        return debris == kDebrisReduced ? most / 2 : (debris == kDebrisFull && dsi ? most * 4 / 3 : most);
    }
} // namespace hldata
