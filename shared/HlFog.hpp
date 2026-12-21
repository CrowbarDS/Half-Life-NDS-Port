#pragma once

// What the player may say about how the picture is drawn: the fog, and how
// much detail is given up for speed. The numbers each choice stands for are
// here, where the host tests can see them; who uses them is the console's
// renderer (WorldDraw, ModelDraw, Camera).
//
// The fog is the hardware's: by depth, in 32 steps of density over a band,
// towards one colour. It was only ever there to hide where a view too heavy
// to draw is cut short, and was solid black up to the cut -- a wall. Now it
// is the player's: off, there when a view is cut ("when needed"), or always
// there at a distance of their choosing; as solid as they like at its far
// end; and in a colour.
//
// std-only and inline.

#include <cstdint>

namespace hldata
{
    inline constexpr std::uint8_t kFogOff = 0;
    inline constexpr std::uint8_t kFogWhenNeeded = 1;
    inline constexpr std::uint8_t kFogAlways = 2;
    inline constexpr int kFogTypes = 3;
    inline constexpr int kFogColours = 5;
    inline constexpr int kDetailLevels = 4; ///< low, normal, high, full
    /// Full: model detail, every model at its finest wherever it is, the
    /// world's far end giving way first; world detail, the world before
    /// the models' growth into it (models win when both are full).
    inline constexpr std::uint8_t kDetailHigh = 2;
    inline constexpr std::uint8_t kDetailFull = 3;
    inline constexpr int kDrawDistances = 4; ///< far, medium, near, auto
    /// Auto: as far as the passes have room for (WorldDraw's AutoDistance).
    inline constexpr std::uint8_t kDistanceAuto = 3;
    inline constexpr int kGraphicsMost = 10; ///< a slider's top
    /// Who keeps their detail when the models have no room for all of it
    /// (HlDrawPlan.hpp planModels): as it always was -- the weapon in hand
    /// first to give way with someone close, after the far ones otherwise --
    /// the people and enemies, or the weapon in hand.
    inline constexpr std::uint8_t kFavourBalanced = 0;
    inline constexpr std::uint8_t kFavourNpcs = 1;
    inline constexpr std::uint8_t kFavourWeapon = 2;
    inline constexpr int kFavourChoices = 3;
    /// How many marks on the walls and pieces (gibs, casings) are
    /// kept (HlYield.hpp debrisRoom): half as many, as they always were, or
    /// all there is room for -- a DSi's more, and never given up before the
    /// world's far end is.
    inline constexpr std::uint8_t kDebrisReduced = 0;
    inline constexpr std::uint8_t kDebrisHigh = 1;
    inline constexpr std::uint8_t kDebrisFull = 2;
    inline constexpr int kDebrisChoices = 3;
    /// The water (HlRipple.hpp): still, or rippling as the game's; or, until
    /// chosen, as good for the console (a DSi's ripples, a DS's is still:
    /// Settings::waterRipples).
    inline constexpr std::uint8_t kWaterStill = 0;
    inline constexpr std::uint8_t kWaterRipple = 1;
    inline constexpr std::uint8_t kWaterAsConsole = 2;
    inline constexpr int kWaterChoices = 3;

    struct GraphicsSettings
    {
        /// Off unless asked for: it hid what the cut had left at the edge of
        /// the view.
        std::uint8_t fog = kFogOff;
        std::uint8_t fogStrength = 7; ///< 0..10: how solid it is at its far end
        std::uint8_t fogDistance = 5; ///< 0..10: how far off (see fogAlwaysEnd, fogCutEnd)
        std::uint8_t fogColour = 0;   ///< into kFogColour
        std::uint8_t modelDetail = 1; ///< 0 low, 1 normal, 2 high, 3 full
        /// The same steps; high unless asked otherwise (a card's settings
        /// already written keep theirs).
        std::uint8_t worldDetail = 2;
        std::uint8_t modelLimit = 0;  ///< how many models at once; 0: as many as the machine is good for
        /// 0 far, 1 medium, 2 near, 3 auto: far unless asked otherwise (a
        /// card's settings already written keep theirs).
        std::uint8_t drawDistance = 0;
        /// A DSi's finer light on walls (the light laid over them: HlDsiGx.hpp),
        /// 0 off or 1 on; off unless asked for (settings version 31).
        std::uint8_t dsiLight = 0;
        /// kFavour* (settings version 33): the people and enemies, unless
        /// asked otherwise (a card's settings already written keep theirs).
        std::uint8_t favour = kFavourNpcs;
        std::uint8_t debris = kDebrisHigh;     ///< kDebris* (settings version 33)
        std::uint8_t water = kWaterAsConsole;  ///< kWater* (settings version 34)

        constexpr bool valid() const
        {
            return fog < kFogTypes && fogStrength <= kGraphicsMost && fogDistance <= kGraphicsMost &&
                   fogColour < kFogColours && modelDetail < kDetailLevels && worldDetail < kDetailLevels &&
                   (modelLimit == 0 || (modelLimit >= 4 && modelLimit <= 12)) && drawDistance < kDrawDistances &&
                   dsiLight <= 1 && favour < kFavourChoices && debris < kDebrisChoices && water < kWaterChoices;
        }
    };

    /// The colours the fog may be (five bits each of red, green, blue). The
    /// menu's names for them, and for the other graphics settings' values,
    /// are in text/ui/options.txt.
    inline constexpr std::uint16_t kFogColour[kFogColours] = {
        0, 10 | 10 << 5 | 11 << 10, 6 | 9 << 5 | 14 << 10, 12 | 9 << 5 | 6 << 10, 5 | 10 << 5 | 6 << 10};

    /// The hardware's 32 densities (0..127) for a fog of `strength` (0..10):
    /// none at its near edge, `strength` tenths of whole at its far one,
    /// coming on slowly at first (a curve: a straight ramp reads as a wall).
    /// `solidEnd`: a fog there to hide an edge (a view cut off, the end of
    /// what is drawn) is whole at its end, whatever its strength -- past it
    /// there is nothing to be seen through it.
    inline constexpr void fogTable(int strength, std::uint8_t *out, bool solidEnd = false)
    {
        strength = strength < 0 ? 0 : (strength > kGraphicsMost ? kGraphicsMost : strength);
        const int top = (127 * strength) / kGraphicsMost;
        for (int i = 0; i < 32; ++i)
            out[i] = static_cast<std::uint8_t>((top * i * i) / (31 * 31));
        if (solidEnd && strength > 0)
            out[30] = out[31] = 127;
    }

    /// The fog over the view while the eye is in a liquid, as the game's
    /// GL renderer lays it: the liquid's colour, as thick as `density` (its
    /// texture's palette entry 4's red: 1 - e^(-density * z / 40000) of
    /// the colour at z units), from the eye on. The hardware's band from the
    /// eye (512 units by 2^(10 - shift)) is the narrowest that is nearly
    /// whole at its end; returns its shift (7..10) and fills the 32
    /// densities (0..127) of `out`. (Once each time the eye goes in, not a
    /// frame's work: a power series for each step's share, no divide but
    /// by a constant.)
    inline constexpr int liquidFogTable(int density, std::uint8_t *out)
    {
        density = density < 0 ? 0 : (density > 255 ? 255 : density);
        int shift = 10, band = 512;
        // (Nearly whole: e^-4, 2% left, at the band's end.)
        while (shift > 7 && density * band < 160000)
        {
            band *= 2;
            --shift;
        }
        // One step's thickness, y = density * (band / 32) / 40000, in
        // sixteenths of a sixteen-bit one (Q16): never more than a quarter.
        const std::int32_t y = (density * band * 32) / 625;
        const std::int64_t y2 = (static_cast<std::int64_t>(y) * y) >> 16;
        const std::int64_t y3 = (y2 * y) >> 16;
        const std::int64_t y4 = (y3 * y) >> 16;
        const std::int64_t q = 65536 - y + y2 / 2 - y3 / 6 + y4 / 24; // e^-y
        std::int64_t through = 65536; // how much of what is behind shows
        for (int i = 0; i < 32; ++i)
        {
            const int fogged = 127 - static_cast<int>((127 * through + 32768) >> 16);
            out[i] = static_cast<std::uint8_t>(i == 0 ? 0 : (fogged < 0 ? 0 : (fogged > 127 ? 127 : fogged)));
            through = (through * q) >> 16;
        }
        return shift;
    }

    /// How far the world is drawn at all (units). (Auto: as far as far, at
    /// most; the passes then bring it in -- autoDistanceStep.)
    inline constexpr int drawDistanceUnits(int setting)
    {
        return setting == 2 ? 1536 : (setting == 1 ? 3072 : 8192);
    }
    /// ... and on a map that can be seen no farther than `mapFar` (the
    /// level's LevelHeader::farUnits; 0: not known), no farther than that.
    inline constexpr int drawDistanceFor(int setting, int mapFar)
    {
        const int far = drawDistanceUnits(setting);
        return mapFar > 0 && mapFar < far ? mapFar : far;
    }

    /// Where a fog that is always there is at its most (units): from 768
    /// to 6144 by `distance` (0..10), and never past what is drawn.
    inline constexpr int fogAlwaysEnd(int distance, int drawDistance, int mapFar = 0)
    {
        distance = distance < 0 ? 0 : (distance > kGraphicsMost ? kGraphicsMost : distance);
        const int end = 768 + (distance * (6144 - 768)) / kGraphicsMost;
        const int far = drawDistanceFor(drawDistance, mapFar);
        return end > far ? far : end;
    }

    /// Draw distance auto: how far the world is drawn, brought in when the
    /// passes have no room for the view and let out again, slowly, when they
    /// have -- a steady edge (under fog, if there is fog) rather than a view
    /// cut short here and there, pass by pass; and the walk, stopped at it,
    /// spared the far end. Never nearer than kAutoNearest; never farther
    /// than the map is seen.
    inline constexpr int kAutoNearest = 1024;
    inline constexpr int kAutoFarthest = 8192;
    /// Passes on end cut before it comes in; passes with room, at the least
    /// and the most, before it goes out a step (an eighth).
    inline constexpr int kAutoCutPasses = 3;
    inline constexpr int kAutoWait = 90, kAutoWaitMost = kAutoWait * 16;
    /// The room a pass must have had (polygons) to go out a step.
    inline constexpr int kAutoSpare = 96;
    /// Brought in by the models, the brushes and the lamps (their share of
    /// the pass), not by the world: once that share has dropped by
    /// kAutoShareDrop polygons from when it came in, and a pass has
    /// kAutoFastSpare to spare, it goes out a step every kAutoFastWait
    /// passes -- what crowded the view has gone, the view has not changed.
    inline constexpr int kAutoShareDrop = 240, kAutoFastSpare = 384, kAutoFastWait = 12;
    struct AutoDistanceState
    {
        int far = kAutoFarthest; ///< units
        int cutPasses = 0;
        int easy = 0;
        int wait = kAutoWait;
        int sinceOut = 0xFFFF; ///< passes since it last went out (at most that)
        int sinceIn = 0;       ///< ... since it last came in
        int inShare = 0;       ///< the share (AutoDistanceReport) when it last came in; 0: none
    };
    /// What a pass said, for it.
    struct AutoDistanceReport
    {
        bool cut = false;      ///< the world's walk ran out of room
        int cutDistance = 0;   ///< ... where (units in front of the eye)
        bool brushCut = false; ///< a brush entity had none left
        bool overflow = false; ///< the hardware ran out of it
        bool yielded = false;  ///< something else gave way for it (HlYield's ladder)
        int spare = 0;         ///< what the pass had to spare (polygons)
        int mapFar = 0;        ///< how far the map is seen (0: not known)
        int share = 0;         ///< the models', brushes' and lamps' share of the pass (polygons)
    };
    /// Where it starts on a map: as far as the map is seen.
    inline constexpr int autoDistanceTop(int mapFar)
    {
        return mapFar > 0 && mapFar < kAutoFarthest ? (mapFar < kAutoNearest ? kAutoNearest : mapFar) : kAutoFarthest;
    }
    inline constexpr void autoDistanceStep(AutoDistanceState &s, const AutoDistanceReport &r)
    {
        const int top = autoDistanceTop(r.mapFar);
        if (s.far > top)
            s.far = top;
        if (s.sinceOut < 0xFFFF)
            ++s.sinceOut;
        if (++s.sinceIn >= 1800)
        {
            // (A long while with no pull in: as ready to go out as at first.)
            s.sinceIn = 0;
            if (s.wait > kAutoWait)
                s.wait = s.wait / 2;
        }
        // (The walk goes nearest first: brought in past where it stopped,
        // the far end gives it nothing, and for a cut nearer than the far
        // end at its least can reach -- the models' room, something close
        // and costly -- it is not the far end's to answer: brought in for
        // one, it gave the far end of a hall away and the cut stayed, c1a2
        // on a DS. The brush entities come after the world, in what it
        // leaves: the far end brought in, an eighth, gives them room
        // wherever they are; the hardware's overflow likewise.)
        const bool reach = r.cut && r.cutDistance > 0 && r.cutDistance + r.cutDistance / 8 >= kAutoNearest;
        if ((reach || r.brushCut || r.overflow) && !r.yielded)
        {
            s.easy = 0;
            if (++s.cutPasses < kAutoCutPasses)
                return;
            s.cutPasses = 0;
            int to = reach ? r.cutDistance + r.cutDistance / 8 : s.far - s.far / 8;
            if (reach && (r.brushCut || r.overflow) && s.far - s.far / 8 < to)
                to = s.far - s.far / 8;
            to = to < kAutoNearest ? kAutoNearest : to;
            if (to >= s.far)
                return;
            s.far = to;
            s.sinceIn = 0;
            s.inShare = r.share;
            // (Straight back in after going out: out less readily.)
            if (s.sinceOut < 600 && s.wait < kAutoWaitMost)
                s.wait = s.wait * 2;
            return;
        }
        s.cutPasses = 0;
        if (s.far >= top || r.cut || r.brushCut || r.overflow || r.spare < kAutoSpare)
        {
            s.easy = 0;
            return;
        }
        const bool fast = s.inShare > 0 && r.share + kAutoShareDrop <= s.inShare && r.spare >= kAutoFastSpare;
        if (++s.easy < (fast ? kAutoFastWait : s.wait))
            return;
        s.easy = 0;
        s.sinceOut = 0;
        const int step = s.far / 8 < 64 ? 64 : s.far / 8;
        s.far = s.far + step > top ? top : s.far + step;
        if (s.far >= top)
            s.inShare = 0;
    }

    /// A fog distance that is no fog.
    inline constexpr int kFogNone = 8192;
    /// A cut view nearer than this is fogged from seven eighths of it out,
    /// not nearer: pulling the fog in any closer turns the whole screen to
    /// its colour (a thing near and costly, cut first, used to bring it to a
    /// few steps from the eye). What is cut nearer still shows a little.
    inline constexpr int kFogCutNearest = 512;

    /// Where the fog that hides a cut is at its most, for a view cut off
    /// `cut` units away: from seven eighths of the way there to all of it,
    /// by `distance` (0..10) -- the farther, the less of the view is lost
    /// to fog and the harder the edge behind it; never nearer than seven
    /// eighths of kFogCutNearest.
    inline constexpr int fogCutEnd(int cut, int distance)
    {
        cut = cut < 0 ? 0 : cut;
        distance = distance < 0 ? 0 : (distance > kGraphicsMost ? kGraphicsMost : distance);
        const int end = (cut * (280 + distance * 4)) / 320;
        return end < kFogCutNearest * 7 / 8 ? kFogCutNearest * 7 / 8 : end;
    }

    /// The fog a pass wants: where it is whole (kFogNone: no fog), and
    /// whether it is there to hide an edge -- and so is to be solid there.
    struct FogWant
    {
        int end = kFogNone;
        bool hidesEdge = false;
        int strength = 0; ///< how solid at its end (fogTable): the player's
        bool fromCut = false; ///< its end is where the view is cut
    };
    /// As the player has it: none; only where it hides an edge; or always,
    /// at their distance (and nearer for an edge). An edge is a view cut off
    /// (`cut`, at `cutDistance`: fogCutEnd), or where what is drawn ends
    /// short of what could be seen -- a nearer draw distance than the map is
    /// seen to (`mapFar`), or a map seen no farther than it is drawn: whole
    /// by then, so that where it ends is never seen. A `heavy` map has it
    /// always: most of its views are cut, and fog that came and went with
    /// the cut would pump. With the fog off (or at nothing) there is none at
    /// all, cut or not: the player said so, and the edge of a cut shows.
    inline constexpr FogWant fogWanted(const GraphicsSettings &say, bool heavy, int mapFar, bool cut, int cutDistance,
                                       int autoFar = 0)
    {
        // (Draw distance auto: drawn no farther than it is now, as a map seen
        // no farther.)
        if (say.drawDistance == kDistanceAuto && autoFar > 0 && (mapFar <= 0 || autoFar < mapFar))
            mapFar = autoFar;
        FogWant want;
        want.strength = say.fogStrength;
        if (say.fog == kFogOff || say.fogStrength == 0)
            return want;
        if (say.fog == kFogAlways || heavy)
            want.end = fogAlwaysEnd(say.fogDistance, say.drawDistance, mapFar);
        const int far = drawDistanceFor(say.drawDistance, mapFar);
        if (far < kFogNone && far <= want.end)
        {
            want.end = far;
            want.hidesEdge = true;
        }
        if (cut)
        {
            const int end = fogCutEnd(cutDistance, say.fogDistance);
            if (end < want.end)
            {
                want.end = end;
                want.fromCut = true;
            }
            // (A fog nearer than the cut, and not solid at its end, would let
            // the cut show through it: solid there while it is cut.)
            want.hidesEdge = true;
        }
        return want;
    }

    /// Model detail: a model may be drawn at a coarser level while that
    /// level's error (sixteenths of a unit) times this is no more than its
    /// distance (units) times 6 -- 16 is the rule the levels were made
    /// for; low gives up detail at half the distance, high at twice.
    inline constexpr int modelDetailWeight(int setting)
    {
        return setting == 0 ? 8 : (setting >= kDetailHigh ? 32 : 16);
    }

    /// Nothing nearer than this is left out for being small (units): a wall
    /// at arm's length with a hole in it is worse than any far thing missing.
    inline constexpr int kDetailNearest = 256;

    /// Whether a surface of `radius` at `distance` (units, the same however
    /// the eye is turned) is kept under World detail's `ratio` (0: all are).
    /// With a margin each way (`wasKept`: what it was the last time it was
    /// asked), so that one at the edge does not come and go as the eye moves
    /// a step: kept, it goes only past nine eighths of radius times ratio;
    /// left out, it comes back only within seven eighths.
    inline constexpr bool detailKeeps(int distance, int radius, int ratio, bool wasKept)
    {
        if (ratio == 0 || distance <= kDetailNearest)
            return true;
        const int reach = radius * ratio;
        return wasKept ? distance * 8 <= reach * 9 : distance * 8 <= reach * 7;
    }

    /// How far World detail's pressure goes (0: none). It moves a step at a
    /// time, and each step changes few surfaces: what is left out grows a
    /// little, not all at once.
    inline constexpr int kPressureMost = 6;

    /// World detail: under `pressure` (0..kPressureMost), something smaller
    /// than its distance over this is left out; 0: nothing is. Low leaves the
    /// smallest out even with no pressure; high never leaves anything out
    /// (and the view is cut shorter instead); full, nor does it.
    /// (Out here, not in the function: a table in it was copied onto the
    /// stack each call.)
    inline constexpr std::uint8_t kWorldDetailRatio[kDetailLevels][kPressureMost + 1] = {
        {64, 52, 44, 36, 28, 22, 16}, {0, 64, 52, 44, 36, 29, 22}, {0, 0, 0, 0, 0, 0, 0}, {0, 0, 0, 0, 0, 0, 0}};
    inline constexpr int worldDetailRatio(int setting, int pressure)
    {
        return kWorldDetailRatio[setting < 0 || setting >= kDetailLevels ? 1 : setting]
                                [pressure < 0 ? 0 : (pressure > kPressureMost ? kPressureMost : pressure)];
    }
    /// What the hardware's word on the passes leaves the next one: how much
    /// more (or less, held back) than the pass's own budget may be counted,
    /// for what is counted but clipped away off the screen, and for when the
    /// hardware strains (WorldDraw::govern).
    /// The most budgetStep adds for what the hardware threw away off the
    /// screen, and how much it climbs a pass towards that (polygons; three
    /// times as many vertices).
    inline constexpr int kBudgetMostSparePolygons = 600, kBudgetMostSpareVertices = 1500;
    inline constexpr int kBudgetClimb = 10;
    /// The rasteriser's lead (of 46 lines) under which a pass is strained:
    /// a line or two more and it leaves lines unfinished.
    inline constexpr int kBudgetLowLines = 6;
    /// What the hardware's polygon list holds. It is 40 KB: 20 bytes a
    /// triangle, 24 a quad, and 4 more for each clip -- so 2048 triangles,
    /// but only 1706 quads, fewer still when much is clipped, and the walk's
    /// surfaces are mostly quads. Where a
    /// pass ran out of it is where it holds no more, for what that pass was
    /// made of: there the most the hardware is let hold is set, a little
    /// under, and from there it creeps back up a polygon every so many
    /// passes, to the 2048 the list holds at best.
    inline constexpr int kListMostPolygons = 2040;
    inline constexpr int kListQuadPolygons = 1706 - 16; ///< where it starts: a pass of quads
    inline constexpr int kListUnder = 16;    ///< how far under where it ran out
    inline constexpr int kListLeast = 1200;  ///< ... never lower than this
    inline constexpr int kListCreepPasses = 64;
    /// A pass out of vertices, not polygons: the vertex RAM near full.
    inline constexpr int kVerticesFull = 6000;
    struct BudgetState
    {
        int extra = 0, extraVertices = 0;        ///< added to the budget (less than 0: held back)
        /// ... and for what is drawn after the world, near first (the brush
        /// entities: walls, floors, lifts, water): the same, but all of the
        /// spare, slow passes or not. What is counted and clipped away off
        /// the screen costs the hardware nothing, and those are what the
        /// eye is on; only the world's far end waits for quick passes.
        int extraNear = 0, extraNearVertices = 0;
        /// Where it last strained: not gone past at once.
        int ceiling = kBudgetMostSparePolygons, ceilingVertices = kBudgetMostSpareVertices;
        int unusedPolygons = 0, unusedVertices = 0; ///< what the pass before did not use
        /// The most polygons the hardware is let hold (kListQuadPolygons).
        int listMost = kListQuadPolygons;
        int creep = 0; ///< passes towards listMost's next step up
    };
    /// What the hardware said of a pass, and what was counted for it.
    struct BudgetReport
    {
        bool overflow = false, underflow = false;
        int lines = 46;                    ///< the least lead the rasteriser had (of 46)
        int hwPolygons = 0, hwVertices = 0; ///< what it used
        int polygons = 0, vertices = 0;     ///< what was counted
        int spareQuarters = 4;              ///< how much of the spare may be taken (0..4)
    };

    /// How much of the spare (budgetStep) slow passes leave the world, in
    /// quarters. A slow pass counts two, a quick one takes one back: a
    /// quarter goes when the slow have been the more for a while (four on
    /// end, or more than a pass in three) -- not for one long think, nor for
    /// a view that takes three blanks a pass now and then, which took them
    /// all on c1a2's first passes on a DS and never gave them back, the
    /// quick passes never sixty on end. A quarter comes back after a long
    /// while with the slow the fewer.
    inline constexpr int kPaceSlow = 2, kPaceTake = 8, kPaceCalm = 120;
    struct SparePace
    {
        int quarters = 4;
        int score = 0; ///< the slow passes' weight, lately
        int calm = 0;  ///< passes on end with it under half of kPaceTake
    };
    inline constexpr void sparePaceStep(SparePace &s, bool slow)
    {
        s.score = slow ? s.score + kPaceSlow : (s.score > 0 ? s.score - 1 : 0);
        if (s.score >= kPaceTake)
        {
            s.score = 0;
            s.calm = 0;
            if (s.quarters > 0)
                --s.quarters;
            return;
        }
        if (s.score * 2 >= kPaceTake)
        {
            s.calm = 0;
            return;
        }
        if (++s.calm < kPaceCalm)
            return;
        s.calm = 0;
        if (s.quarters < 4)
            ++s.quarters;
    }

    /// A pass's word taken in. Strained (out of polygon or vertex room,
    /// lines left unfinished, or nearly), a step is taken off at once, and
    /// where that was becomes a ceiling, raised a little each pass after.
    /// At ease, the budget climbs back a few polygons a pass towards what was
    /// counted and not used -- never past the ceiling in one go. (Thrown away
    /// whole at the first strain and taken back whole as soon as it passed,
    /// as it was, it went round and round: up, strained, down, up.)
    inline void budgetStep(BudgetState &s, const BudgetReport &r)
    {
        constexpr int kMostSparePolygons = kBudgetMostSparePolygons, kMostSpareVertices = kBudgetMostSpareVertices;
        constexpr int kMostHeld = 900;
        constexpr int kLowLines = kBudgetLowLines, kEasyLines = 14;
        constexpr int kClimb = kBudgetClimb;
        int drop = 0;
        // Out of polygon room: the registers stopped where the list was full,
        // and the hardware holds no more than that for a pass like it.
        if (r.overflow && r.hwVertices < kVerticesFull)
        {
            const int most = r.hwPolygons - kListUnder;
            s.listMost = most < kListLeast ? kListLeast : (most < s.listMost ? most : s.listMost);
            s.creep = 0;
        }
        // Held more than that without running out: it holds that much.
        else if (!r.overflow && r.hwPolygons > s.listMost)
        {
            s.listMost = r.hwPolygons < kListMostPolygons ? r.hwPolygons : kListMostPolygons;
            s.creep = 0;
        }
        else if (s.listMost < kListMostPolygons && ++s.creep >= kListCreepPasses)
        {
            s.creep = 0;
            ++s.listMost;
        }
        if (r.overflow || r.hwPolygons > kListMostPolygons || r.hwVertices > 6100)
            drop = 240;
        else if (r.underflow)
            drop = 120;
        else if (r.lines < kLowLines)
            drop = 40;

        // What was counted and not used: the lesser of the last two passes,
        // and three quarters of that (the view may be turning towards
        // somewhere with less off the screen).
        int polygons = r.polygons - r.hwPolygons;
        int vertices = r.vertices - r.hwVertices;
        polygons = polygons < 0 ? 0 : polygons;
        vertices = vertices < 0 ? 0 : vertices;
        const int p = polygons < s.unusedPolygons ? polygons : s.unusedPolygons;
        const int v = vertices < s.unusedVertices ? vertices : s.unusedVertices;
        s.unusedPolygons = polygons;
        s.unusedVertices = vertices;
        const int nearPolygons = p * 3 / 4 > kMostSparePolygons ? kMostSparePolygons : p * 3 / 4;
        const int nearVertices = v * 3 / 4 > kMostSpareVertices ? kMostSpareVertices : v * 3 / 4;
        const int targetPolygons = nearPolygons * r.spareQuarters / 4;
        const int targetVertices = nearVertices * r.spareQuarters / 4;

        if (drop != 0)
        {
            s.extra -= drop;
            s.extraVertices -= drop * 3;
            s.extra = s.extra < -kMostHeld ? -kMostHeld : s.extra;
            s.extraVertices = s.extraVertices < -kMostHeld * 3 ? -kMostHeld * 3 : s.extraVertices;
            s.ceiling = s.extra;
            s.ceilingVertices = s.extraVertices;
            s.extraNear = s.extra;
            s.extraNearVertices = s.extraVertices;
            return;
        }
        s.ceiling += s.ceiling < kMostSparePolygons ? 1 : 0;
        s.ceilingVertices += s.ceilingVertices < kMostSpareVertices ? 3 : 0;
        const int aim = targetPolygons < s.ceiling ? targetPolygons : s.ceiling;
        const int aimVertices = targetVertices < s.ceilingVertices ? targetVertices : s.ceilingVertices;
        const bool easy = r.lines >= kEasyLines && r.hwPolygons < s.listMost - 140;
        // (Less off the screen now: down to it at once -- what was counted
        // away is not there to be counted. More: climbed to, a little a pass.)
        if (s.extra > aim)
            s.extra = aim;
        else if (easy)
            s.extra += aim - s.extra < kClimb ? aim - s.extra : kClimb;
        if (s.extraVertices > aimVertices)
            s.extraVertices = aimVertices;
        else if (easy)
            s.extraVertices += aimVertices - s.extraVertices < kClimb * 3 ? aimVertices - s.extraVertices : kClimb * 3;
        // (The same for what is drawn near, unpaced: BudgetState::extraNear.)
        const int aimNear = nearPolygons < s.ceiling ? nearPolygons : s.ceiling;
        const int aimNearVertices = nearVertices < s.ceilingVertices ? nearVertices : s.ceilingVertices;
        if (s.extraNear > aimNear)
            s.extraNear = aimNear;
        else if (easy)
            s.extraNear += aimNear - s.extraNear < kClimb ? aimNear - s.extraNear : kClimb;
        if (s.extraNearVertices > aimNearVertices)
            s.extraNearVertices = aimNearVertices;
        else if (easy)
            s.extraNearVertices +=
                aimNearVertices - s.extraNearVertices < kClimb * 3 ? aimNearVertices - s.extraNearVertices : kClimb * 3;
    }
} // namespace hldata
