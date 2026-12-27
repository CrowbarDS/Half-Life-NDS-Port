#pragma once

// Drawing the world: which surfaces can be seen from here, and sending them.
//
// The cooked level already holds each surface as a finished run of
// geometry-engine commands, so "drawing" is choosing. Each frame:
//
//  1. Find the leaf the eye is in. If it changed, decode that leaf's PVS row
//     and stamp every visible leaf and the nodes above it.
//  2. Walk the BSP tree front to back, skipping branches with no stamp and
//     boxes outside the view. In each leaf reached, take the surfaces that face
//     the eye and are inside the view, until the frame's budget is spent.
//  3. Send the chosen surfaces in two goes, the near ones and then the far
//     ones (see THE ORDER below), each in index order -- they are stored
//     sorted by texture -- by copying their words to the geometry FIFO.
//
// THE BUDGET is the whole reason for the order of step 2. The hardware stops
// at 2048 polygons and 6144 vertices and simply drops the rest, in whatever
// order they were sent. Walking front to back and stopping at a budget of our
// own means that what gets left out is the farthest geometry, which the fog
// is already hiding, rather than whichever wall happened to come last.
//
// THE ORDER of step 3 is for when the budget is wrong. The walk counts a
// surface whole, before clipping; the hardware counts what is left of it
// after, and a polygon cut by the screen's edge can come out with more
// vertices than it went in with. When the hardware fills up, it is whatever
// was sent last that goes. Sent by texture alone, that could be a near
// ceiling. So the surfaces whose nearest point is past half the distance the
// view reaches (the fog's end, or the map's own farthest) go after all the
// others: what a full hardware drops is then far, and in the fog. (What is
// drawn after the world -- models, brushes, effects -- still comes after
// both; an overflow in the world's far half takes those too.)
//
// BRUSH ENTITIES -- doors, grates, glass -- are drawn after the world, each
// under its own translation, when one of the leaves it touches is visible and
// its box is in view. Opaque ones go straight out. The rest wait: the hardware
// draws every see-through polygon after every opaque one, in the order they
// were SENT and without sorting them, so they are sent far to near. That
// includes the cutout class, which looks opaque: a polygon with an A3I5
// texture is treated as see-through whatever its own alpha (measured, not
// assumed -- NEA's own header says otherwise).
//
// The walk and the send are in WorldDraw.itcm.arm.cpp: ARM code in ITCM.

#include <cstdint>

#include <nds.h>
#include <NEAMain.h>

#include "HlLogic.hpp"

#include "HlCull.hpp"
#include "HlFog.hpp"
#include "HlLightStyle.hpp"
#include "HlTexture.hpp"
#include "HlYield.hpp"
#include "Settings.hpp"
#include "render/LampCheck.hpp"

namespace hlrt
{
    struct WorldStats
    {
        int leaf = 0;        ///< the leaf the eye is in
        int surfaces = 0;    ///< surfaces sent
        int polygons = 0;    ///< as the level counts them, before clipping
        int vertices = 0;
        /// What the geometry engine says it used, read back once it had taken
        /// the frame's last command. Higher than the two above when polygons
        /// were clipped at the screen's edge.
        int hwPolygons = 0;
        int hwVertices = 0;
        /// Of those, the world's surfaces alone: as the walk counted them,
        /// and as the hardware held them (a profiling build's; -1 in any
        /// other).
        int worldPolygons = 0;
        int hwWorldPolygons = -1;
        /// ... and what is in hand: as the budget counted it (its clip's
        /// count of what it shows: kModelScreenCounts), and as the hardware
        /// kept it (a profiling build's; -1 in any other).
        int heldCounted = 0;
        int hwHeldPolygons = -1;
        /// ... the other models, and the rest (brushes, the lamp's light,
        /// effects): as counted and as kept (a profiling build's).
        int modelsCounted = 0, hwModelsPolygons = -1;
        int restCounted = 0, hwRestPolygons = -1;
        int brushes = 0;        ///< brush entities sent
        bool budgetHit = false; ///< the walk stopped early
        /// A brush entity had no room. (It does not bring the fog in: what is
        /// behind a door left out is the room there, not nothing.)
        bool brushCut = false;
        /// How far away the first thing left out was (whole units), when the
        /// walk stopped early.
        int cutDistance = 0;
        /// ... and the nearest brush entity left out (its middle), when one
        /// was (brushCut).
        int brushCutDistance = 0;
        /// Left out for being small and far (see WorldDraw::pressure), and
        /// what the surfaces among them would have cost.
        int dropped = 0;
        int droppedPolygons = 0;
        int droppedVertices = 0;
        int models = 0;         ///< actors drawn
        int modelsCut = 0;      ///< in view, but the pass had no room
        /// Surfaces in view that the walk had no room for (each time one did
        /// not fit; what was still to come when it gave up is not counted).
        int surfacesCut = 0;
        /// ... and what they would have cost (counted as often).
        int cutPolygons = 0;
        /// What of `polygons` was the world's far half, sent last (the
        /// part a full hardware drops).
        int farPolygons = 0;
        /// Surfaces the view's planes left out (each once a pass), and --
        /// in a build with HLDS_BOX_TEST -- those of the rest the hardware's
        /// box test left out; and whether the box test was not done this
        /// pass (the DSi's DMA was still feeding the geometry engine).
        int sphereOut = 0;
        int boxOut = 0;
        int boxOutPolygons = 0; ///< what the box test's would have cost
        bool boxSkipped = false;
        /// Brush entities in view not drawn: no room in the pass for them, or
        /// (`brushesOverflow`, counted in both) more of them than the lists
        /// hold.
        int brushesDropped = 0;
        int brushesOverflow = 0;
        /// The step of what gives way (HlYield.hpp) this pass was drawn at,
        /// and what that step gave back (polygons: what the light over the
        /// walls, the lamp, the marks and the pieces would have cost more).
        int yieldLevel = 0;
        int yieldFreed = 0;
        int overlaySkipped = 0; ///< of that, the DSi light over the walls held
    };

    /// Of `count` things, each `keys[i]` its distance (whole units) over
    /// its slot (the low 8 bits), costing `cost[slot]` (polygons, vertices):
    /// sorts `keys` nearest first and takes those that fit `room` -- less, at
    /// the step `yield` of what gives way (HlYield.hpp) -- into `order`
    /// (`found` of them), adding what they cost. Returns what the full room
    /// would have taken more (polygons). (WorldYield.cpp.)
    int fitNearest(std::uint32_t *keys, int count, const std::int16_t (*cost)[2], int room, int yield,
                   std::uint8_t *order, int &found, int &polygons, int &vertices);

    class WorldDraw
    {
    public:
        /// The texture matrix as liquids want it (it is also what slides a
        /// conveyor's belt, and the models' halved skins: each puts this back
        /// when it has done).
        void sway();
        // Kept under the hardware's 2048 / 6144: clipping against the screen's
        // edges turns one polygon into one with more vertices, and that is
        // counted against the same RAM.
        //
        // ... and above the level's own pass (what the converter judges a
        // map heavy by: kPassPolygons) by this much, at run time: what the
        // hardware was measured to hold of a pass the walk had filled (see
        // docs/TECHNICAL.md, "The pass's budget"). 0 puts it back.
        static constexpr int kHeadroomPolygons = 200;
        static constexpr int kHeadroomVertices = 600;
        static constexpr int kPolygonBudget = hldata::kPassPolygons + kHeadroomPolygons;
        static constexpr int kVertexBudget = hldata::kPassVertices + kHeadroomVertices;

        // How every polygon of a level is sent.
        //
        // The hardware is NOT asked to cull back faces. Every surface is one
        // plane and is tested against the eye before it is sent, so there is
        // nothing left for the hardware to reject -- and its own test goes by
        // a polygon's first three vertices after projection, where a sliver
        // or a far-off polygon can come out with the wrong sign and vanish.
        //
        // Polygons that cross the far plane are clipped to it. The default is
        // to drop them whole, which takes a long wall away all at once.
        /// The size of the display list a pass's surfaces are put in on a
        /// DSi (32-bit words). More than a pass ever is; if one were, it
        /// would go in two pieces.
        static constexpr int kListWords = 24 * 1024;
        static constexpr int kRelaxWait = 120;
        /// The most relaxWait_ is let grow to (it doubles each time the
        /// pressure has to go straight back up).
        static constexpr int kRelaxWaitMost = kRelaxWait * 16;
        /// Once the share that put the pressure up (the models', brushes'
        /// and lamps') has dropped by hldata::kAutoShareDrop, with room to
        /// spare: a step down every this many passes.
        static constexpr int kFastRelax = 16;
        /// Near is nearer than the view's reach shifted down by this (1: a
        /// half): what is sent first (THE ORDER, above).
        static constexpr int kNearShift = 1;
        /// THE CLOSE ZONE: what is nearer than this (whole units, its
        /// nearest point along the view) is what the eye is among -- the
        /// room it is in, the Osprey's cabin round the player. Its world
        /// surfaces and its brushes have their room first: the models do
        /// not grow into it, and the walk leaves out what is farther rather
        /// than spend what the close zone needed the pass before.
        static constexpr int kCloseZone = 512;
        /// Nearer than this (whole units, along the view), nothing is left
        /// out for being small: under pressure, only what is farther goes.
        static constexpr int kDetailNearest = hldata::kDetailNearest;
        static constexpr int kNoFog = hldata::kFogNone; ///< a fog distance that is no fog
        static constexpr NEA_CullingEnum kCull = NEA_CULL_NONE;
        /// A world surface the eye is behind by less than this (whole
        /// units) is drawn all the same. Seen so nearly edge-on, the side of
        /// a step between two walls lies just where the DS, which puts every
        /// corner on a whole pixel, can leave a line of background between
        /// the near wall's corner and the far wall's edge -- and it fills
        /// that line exactly, its corners being theirs. Seen from behind, a
        /// world surface is hidden by the solid it bounds; not one of water,
        /// sky or a see-through texture (kSeenThrough), which is left out.
        /// (ba_canal1 from 847 -771 -128: three cracks, then none, for 0 to
        /// 17 polygons more on its views, about 1%. 64 units cost up to a
        /// quarter more.)
        static constexpr int kSeenBehind = 16;
        static constexpr std::uint32_t kSeenThrough = hldata::kTextureColourKey | hldata::kTextureA3I5 |
                                                      hldata::kTextureA5I3 | hldata::kTextureLiquid |
                                                      hldata::kTextureSky;
        static constexpr NEA_OtherFormatEnum kPolygonMode =
            static_cast<NEA_OtherFormatEnum>(NEA_MODULATION | NEA_RENDER_FAR_CLIPPED);

        /// Allocate the per-level working arrays. Call after a level loads.
        bool create();
        void destroy();
#ifndef HLDS_CHILD
        /// The light styles `changed` (a bit each) are as strong as `values`
        /// says now (kept hold of): what they reach is worked out as it is
        /// drawn. False: the caller is to do it, for all of it.
        bool lightsChanged(std::uint64_t changed, const std::uint16_t *values);
#endif

        /// Choose and send the world's surfaces. Call inside the frame's draw
        /// callback, after Camera::apply().
        void draw();

        /// For what is drawn besides the world (models): whether a ball at
        /// `centre` (whole units) can be seen at all -- its leaf is one the
        /// eye's leaf can see, and it is in the view.
        bool ballVisible(const std::int16_t *centre, int radius, bool anyDistance = false) const;
        /// The leaf a point (whole units) is in, for what stays where it is
        /// and is asked about every pass (a mark on a wall); -1 with no map.
        int leafAt(const std::int16_t *at) const;
        /// ballVisible for a ball whose leaf is known (leafAt).
        bool ballVisibleIn(int leaf, const std::int16_t *centre, int radius) const;
        /// Take `polygons` and `vertices` from what is left of the pass.
        /// False, with nothing taken, if there is not that much.
        bool spend(int polygons, int vertices);

        const WorldStats &stats() const { return stats_; }
        /// On a DSi, for perf.txt: how the world's display list went over
        /// this map (reset by create).
        struct ListStats
        {
            bool on = false;        ///< there is a list (a DSi's)
            bool inNwram = false;   ///< ... in NWRAM C1-C3, not main memory
            std::uint32_t passes = 0;
            std::uint32_t most = 0;  ///< words in one pass, at most
            std::uint32_t wraps = 0; ///< passes that filled it and began again
            std::uint64_t words = 0; ///< in all
            std::uint64_t ticks = 0; ///< in emitList, in all (system counter)
        };
        const ListStats &listStats() const { return listStats_; }
        /// The leaves the eye's leaf can see: changes (to a number not had
        /// just before) each time they are found again, for a new leaf.
        std::uint16_t visStamp() const { return visFrame_; }
        /// Whether `leaf` is one of them.
        bool leafVisible(int leaf) const { return leafFrame_ != nullptr && leafFrame_[leaf] == visFrame_; }

        /// The budget, corrected by what the hardware said of the last pass
        /// (GpuStats): call once a pass, after it is sent.
        ///
        /// It goes both ways. The constants above are what the hardware is
        /// meant to end up holding, but the count the walk keeps is made
        /// before the hardware throws away what is off the screen, and that
        /// is often a fifth of it: so most of the difference seen in the
        /// last pass of this half is added to the next one's allowance. And
        /// a pass the hardware could not hold, or could not finish its lines
        /// for, takes some away -- the far end of the view goes -- which
        /// comes back slowly while the hardware has room to spare.
        ///
        /// `slow`: the pass took longer than the game's pace (GpuStats::
        /// kTargetBlanks: 30 a second). What is added
        /// is for a console with time to draw it: slow passes, when they
        /// have been the more for a while, take a quarter of it away, and a
        /// long while of fewer gives a quarter back (sparePaceStep).
        void govern(bool overflow, bool underflow, int lines, bool slow);
        /// How hard the view is to fit, 0 to 3: raised while passes run out
        /// of room, let down slowly when they have room to spare. What it
        /// costs first is what is least seen -- the far and small: surfaces
        /// and brushes a few pixels across, and the share of a pass the
        /// models may have. Only what is still too much is cut off at a
        /// distance, and that is faded into fog (below), not left as an edge.
        /// (0..3, for the models and effects: World detail's own steps, two
        /// to each of these.)
        int pressure() const { return (pressure_ + 1) / 2; }
        /// The ratio of distance to size past which something is left out,
        /// at this pressure (0: nothing is).
        int detailRatio() const
        {
            // (Normally nothing with no pressure, then about 2.5, 4 and 6
            // pixels across; the player may have it sooner, or never.)
            return hldata::worldDetailRatio(settings.graphics.worldDetail, pressure_);
        }
        /// The step of what gives way before the world's far end is cut
        /// (HlYield.hpp): the lamp, the marks and the pieces take it.
        int yieldLevel() const { return yield_.level; }
        /// Why the ladder last went up (kYieldWhy...).
        int yieldWhy() const { return yield_.why; }
        /// Whether anything is left to give way above the step it is on.
        bool yieldLeft() const { return hldata::yieldAbove(yield_.level, yieldSteps_) <= hldata::kYieldMost; }
        /// Why it went up after the last pass (kYieldWhy...; 0: it did not),
        /// once: for the log.
        int takeYieldRise()
        {
            const int rose = yieldRose_;
            yieldRose_ = 0;
            return rose;
        }
        /// What gave way at this pass's step gave back `polygons`: counted
        /// against coming down a step (only what the step it is on holds).
        void yieldGave(int polygons) { stats_.yieldFreed += polygons; }
        /// Where the fog is whole (whole units), or 0 with no fog.
        int fogDistance() const { return fogOn_ ? fogEnd_ : 0; }
        /// With draw distance auto, how far the world is drawn now (units);
        /// 0 otherwise.
        int autoDistance() const
        {
            return settings.graphics.drawDistance == hldata::kDistanceAuto ? autoFar_.far : 0;
        }
        /// What the world, the models and the brushes are drawn with: with
        /// the fog on them while there is fog.
        NEA_OtherFormatEnum polygonMode() const
        {
#ifdef HLDS_LAMPCHECK_ON
            if (check_ >= 0)
                return kPolygonMode; // (flat colours: no fog, no toon table)
#endif
#if HLDS_WITH(OPFOR)
            return static_cast<NEA_OtherFormatEnum>(
                kPolygonMode | (fogOn_ || nightFog_ || liquidFog_ != 0 ? NEA_FOG_ENABLE : 0) | nightMode_);
#else
            return static_cast<NEA_OtherFormatEnum>(kPolygonMode | (fogOn_ || liquidFog_ != 0 ? NEA_FOG_ENABLE : 0));
#endif
        }
        /// Opposing Force's night vision is on this pass (HudDraw's): what is
        /// drawn goes through the toon table's green (nightVisionToon).
        bool nightVision() const
        {
#if HLDS_WITH(OPFOR)
            return nightMode_ != 0;
#else
            return false;
#endif
        }
        /// Set the hardware's fog for the pass about to be drawn.
        void applyFog();
        int polygonBudget() const { return kPolygonBudget + budget_.extra; }
        int vertexBudget() const { return kVertexBudget + budget_.extraVertices; }
        /// What the brush entities, drawn after the world, fit against: the
        /// pass's budget with all of the spare, slow passes or not
        /// (BudgetState::extraNear).
        int nearPolygonBudget() const { return kPolygonBudget + budget_.extraNear; }
        int nearVertexBudget() const { return kVertexBudget + budget_.extraNearVertices; }
        /// For the overlay: what is being held back (negative: added).
        int heldBack() const { return -budget_.extra; }
        /// (... and how much of what may be added is let in, 0..4: govern.)
        int spareQuarters() const { return pace_.quarters; }
        /// (tools/emu's clip log, render/ClipLog.hpp: the surfaces drawn
        /// this pass, a bit each.)
        const std::uint32_t *chosenBits() const { return chosen_; }
        std::uint32_t chosenWordCount() const { return chosenWords_; }
        int modelShare() const { return modelPolygons_; }
        int brushShare() const { return brushPolygons_; }
        int lampShare() const { return lampPolygons_; }
        /// What the close zone (kCloseZone) needed last pass: the world's
        /// surfaces in it, had or left out for want of room, and the brushes
        /// in it (planBrushes). The models may not grow into it
        /// (ModelDraw::plan). A little short when the walk gave up early;
        /// right a few passes later, as there comes to be room for it. Held
        /// (nearHeld_), or a soldier's detail would go to and fro with it.
        int nearNeed() const { return nearHeld_ + brushNear_; }

        /// Where the brush entities are: one hldata::BrushState per Brush
        /// record, owned and moved by the game (Game::brushStates). Null
        /// draws them where the map built them.
        void setBrushStates(const hldata::BrushState *states) { brushState_ = states; }
        /// Whether brush entity `i` can be seen through (glass, a grate, one
        /// an env_render has made so): what is behind it is not hidden by it.
        bool brushSeeThrough(int i) const;
        /// Whether `to` can be seen from `from`: nothing of the world or
        /// of the brushes between, but what brushSeeThrough says.
        bool sightClear(const hldata::fx *from, const hldata::fx *to) const;
#ifdef HLDS_LAMPCHECK_ON
        /// The lamp check (render/LampCheck.hpp): the last pass sent again
        /// as `pass` (lampcheck::Pass) -- what it drew, each surface in its
        /// ID's flat colour, no texture, no fog -- and nothing the game
        /// keeps changed by it.
        void checkDraw(int pass);
        /// Whether brush `index` was drawn by the last kPassFull.
        bool checkBrushDrawn(std::uint32_t index) const
        {
            return index < kCheckBrushes && (checkBrushes_[index >> 5] >> (index & 31) & 1) != 0;
        }
        /// The colour behind everything as play has it, again.
        void checkClearBack() const { NEA_ClearColorSet(behind_, 31, 63); }
        /// What the lamp's light did at the check's lamp-over pass: for the
        /// log, beside what the captures show.
        struct CheckLampNote
        {
            int surfaces = 0;      ///< lit, world and brushes
            int brushSurfaces = 0; ///< of those, the brushes'
            int brushes = 0;       ///< solid brushes drawn (those it may fall on)
            int polygons = 0, most = 0;
            bool full = false; ///< it ran out of room before the end
        };
        const CheckLampNote &checkLampNote() const { return checkLampNote_; }
#endif

    private:
        /// The ladder of what gives way taken a step with this pass's word
        /// (HlYield.hpp): true when it took the cut. `strain`: the
        /// rasteriser (nearly) left lines unfinished. (WorldYield.cpp.)
        bool stepYield(bool overflow, bool strain);
        /// Draw distance auto's step between passes (WorldYield.cpp):
        /// `yielded`, whether the ladder took this pass's cut.
        void stepAutoDistance(bool overflow, bool yielded);
        /// The fog for what this pass cut (WorldYield.cpp): between passes
        /// (`now` false), in at once and out slowly; right after the walk
        /// (`now`), only in -- set for this very pass, when its cut is nearer
        /// than the fog was.
        void fogTake(bool now);
        void markVisible(int leaf);
        void walk();
        /// The far copies of the map's parts (kLeafFar) that this pass shows
        /// put in the tree in their parts' place, and taken out again: the
        /// walk goes to a copy as to any leaf.
        void farCopiesIn();
        void farCopiesOut();
        void emit();
        void emitList();
        void finishList();
        /// The brush entities this pass draws, chosen before the world is
        /// walked and their cost set aside (up to a third of the pass): a
        /// crate in front of the eye is not what the far end of a heavy view
        /// leaves no room for.
        void planBrushes();
        /// ... and drawn, each whole or not at all.
        void drawBrushes();
        /// True when the pass's room ran out partway through it (the rest of
        /// its surfaces left out).
        bool drawBrush(std::uint32_t index, int polygonId);
        /// The eye in brush `index`'s own space (and its turn, if it is
        /// turned: true).
        bool brushEye(std::uint32_t index, hldata::fx *eye, std::int32_t *axes) const;
        /// What brush `index` costs to draw from where the eye is: the
        /// surfaces that face it.
        void brushCost(std::uint32_t index, int &polygons, int &vertices) const;
        /// The view's planes in brush `index`'s own space (where its
        /// surfaces' balls are), as brushEye left it moved and `turned` by
        /// `axes`: each surface of it then has the world's test. False when
        /// a turn takes a plane past what the test multiplies
        /// (kCullNormalMost): then all of it is kept.
        bool brushPlanes(std::uint32_t index, bool turned, const std::int32_t *axes, hldata::CullPlane *out) const;
        /// What the world leaves for the brushes this pass: those in the
        /// close zone (planBrushes); the rest have what is left after it.
        int brushPolygons_ = 0;
        int brushVertices_ = 0;
        /// What the world leaves for the lamp's light this pass: what it
        /// lit the pass before, and a little (it is counted as it is drawn,
        /// so this is only room kept, not a cost).
        int lampPolygons_ = 0;
        int lampVertices_ = 0;
        int lampLastPolygons_ = -1; ///< what it lit last pass; -1: it was not lit
        int lampLastVertices_ = 0;
        /// What the lamp's grid and room go by (lampHold), held so that they
        /// do not change from pass to pass -- each change makes all of its
        /// light again, and what it costs then moves the frame's pressure:
        /// the yield level (its grid and room), coarser at once, finer only
        /// once asked for kLampFinerAfter passes in a row; and its room
        /// halved for the models (modelDraw.strained) once they have been
        /// short kLampStrainAfter passes running, whole again after
        /// kLampEaseAfter without.
        static constexpr int kLampFinerAfter = 45, kLampStrainAfter = 3, kLampEaseAfter = 30;
        struct alignas(4) LampHeld
        {
            std::uint8_t yield;     ///< the level its grid and room go by
            std::uint8_t finerFor;  ///< passes a finer one has been asked for
            std::uint8_t strainFor; ///< passes the models have been short
            std::uint8_t halvedFor; ///< passes its room stays halved
        };
        /// Once a pass, before its room is kept: lampHeld_.
        void lampHold();
        int nearNeed_ = 0;  ///< what the close zone's world surfaces needed last pass
        int nearHeld_ = 0;  ///< ... as the models are told it (nearNeed)
        int brushNear_ = 0; ///< ... and its brushes (planBrushes)
        /// The lamp's light, projected onto what of the world is in its
        /// beam (HlLamp.hpp): after everything solid, before what is
        /// see-through.
        void lampPass();
        /// The solid brushes drawn this pass: the lamp's pass lights them
        /// as it does the world.
        static constexpr int kMaxLampBrushes = 24;
        std::uint16_t lampBrushes_[kMaxLampBrushes];
        int lampBrushCount_ = 0;
        /// The sky, behind everything: how many of its tiles were sent.
        int drawSky();
#ifdef HLDS_LAMPCHECK_ON
        int check_ = -1;                    ///< the check's pass being drawn; -1: play
        std::uint16_t lampCheckColour_ = 0; ///< the lamp's surface's ID colour (in a check)
        CheckLampNote checkLampNote_;
        WorldStats checkStats_;             ///< as drawBrushes found them: what the check's brushes meet
        static constexpr std::uint32_t kCheckBrushes = 4096;
        std::uint32_t checkBrushes_[kCheckBrushes / 32] = {};
        /// Surface `index` sent in its check colour (and the DSi's light over
        /// it, `overlay`: as play sends it).
        void checkSurface(std::uint32_t index, bool overlay);
#endif
        /// The corners a tile of the sky costs a pass: its four, and what the
        /// screen's sides add to those at its edge.
        static constexpr int kSkyTileVertices = 5;

        std::uint16_t *nodeFrame_ = nullptr; ///< vis stamp per node
        std::uint16_t *leafFrame_ = nullptr; ///< vis stamp per leaf
        /// A part of the map that has far copies (kLeafFar).
        struct FarPart
        {
            std::uint16_t parent; ///< the node it hangs from
            std::int16_t branch;  ///< what hangs there: a child as Node has it
            std::uint16_t copy;   ///< the leaf of its first copy
            std::uint8_t copies : 6, back : 1, in : 1; ///< in: the copy is in the tree now
            std::uint8_t step;    ///< which copy the eye is far enough for (0: none)
        };
#ifndef HLDS_CHILD
        /// The changing lights, worked out for what is drawn as it is drawn
        /// (LightSurfaces; a DSi's), and how strong each is (Game's).
        hldata::LightSurfaces lights_;
        void *lightsBlock_ = nullptr;
        const std::uint16_t *lightValues_ = nullptr;
        void lightsSettle(int word, std::uint32_t drawn);
#endif
        FarPart *farParts_ = nullptr;
        int farCount_ = 0;
        /// The plane (as Surface::planeRef has it) of the surfaces with
        /// several of their own, joined or a far copy: kPlaneBelowAll. The
        /// walk can't tell which of their polygons look away, so the
        /// hardware leaves those out (emitList).
        std::uint16_t manyPlanes_ = 0xFFFF;
        /// The part whose distance is looked at next, and where the eye was
        /// when they last all were (units).
        int farNext_ = 0;
        std::int32_t farEye_[3] = {};
        /// On such a map, the leaves of the places last asked about
        /// (ballVisible), by place: its hundreds of glows and things to pick
        /// up stand still, and its tree is deep.
        struct LeafKept
        {
            std::int16_t at[3];
            std::int16_t leaf; ///< negative: none yet
        };
        static constexpr int kLeavesKept = 512; ///< (a power of two)
        LeafKept *leavesKept_ = nullptr;
        int keptLeaf(const std::int16_t *at) const;
        std::uint32_t *chosen_ = nullptr;    ///< one bit per surface
        std::uint32_t *far_ = nullptr;       ///< ... of those, the far ones: sent last
#ifdef HLDS_BOX_TEST
        /// THE BOX TEST (an experiment, off unless built with HLDS_BOX_TEST):
        /// after a surface's ball is found in the view, the geometry
        /// engine's own BOX_TEST is asked whether the box round its
        /// vertices is -- against the view as the hardware clips it, under
        /// the world's own matrix. A ball round a flat surface is far bigger
        /// than the surface; the box is not.
        ///
        /// The box is in the vertices' own numbers (quarter-units, read as
        /// 4.12: HlGxBounds.hpp), worked out at load from each surface's own
        /// commands, so the cooked level is as it was. Its corners are
        /// vertices, so they fit the test's 16 bits; its size could not,
        /// and such a surface (none on the game's maps: test_gxbounds) has
        /// no box and is judged by its ball alone.
        ///
        /// The test waits for the geometry engine's answer, so it is not
        /// asked while the DSi's DMA is still feeding it the last list
        /// (emitList): that pass is judged by balls alone. (finishList has
        /// always waited for the list before the walk comes round again;
        /// this only makes sure of it.)
        std::int16_t (*boxes_)[6] = nullptr; ///< per surface: mins, maxs; mins[0] > maxs[0]: none
        std::uint32_t *out_ = nullptr;       ///< left out this pass (tested once)
        bool boxTest_ = true;
        /// The geometry engine's BOX_TEST: whether any of the box (mins,
        /// maxs: vertex numbers) is in the view as the hardware clips it.
        /// Waits for the answer (GBATEK: about a hundred of its cycles).
        [[gnu::noinline]] static bool boxInView(const std::int16_t *box);
        /// The polygon format the test needs (on), or the world's again.
        [[gnu::noinline]] void boxTestFormat(bool on);
#endif
        /// ... whether World detail kept it the last time it was asked (kept
        /// while it is out of view: turned away from and back to, it is as
        /// it was). All kept again whenever detail is off.
        std::uint32_t *detailKept_ = nullptr;
        bool detailWasOn_ = false;
        /// On a DSi: a node gone through has its own surfaces drawn too (the
        /// game's rule: NodeMarks), not only those its seen leaves list.
        bool nodeSurfaces_ = false;
        std::uint32_t *skipped_ = nullptr;   ///< ... of those left out as small and far
        /// On a DSi: where a pass's surfaces are put together as one display
        /// list, which its other DMA (NDMA) feeds to the geometry engine
        /// while this processor gets on with something else. Null on a DS.
        std::uint32_t *list_ = nullptr;
        bool listSent_ = false; ///< this pass's world went that way
        ListStats listStats_;
        /// The DMA once did not finish what it was given (WorldDraw.itcm's
        /// listDone): the world is written to the geometry engine by this
        /// processor from then on, as on a DS.
        bool listStuck_ = false;
        const hldata::BrushState *brushState_ = nullptr;
        std::uint32_t chosenWords_ = 0;
        std::uint16_t visFrame_ = 0;
        int visLeaf_ = -1; ///< the leaf visFrame_ was built for
        /// Surface::flags that leave a surface out this pass: what lies
        /// under a liquid's top (kSurfaceUnderLiquid), while the eye is not
        /// in liquid itself; nothing, while it is.
        std::uint8_t hideFlags_ = 0;
        int modelPolygons_ = 0; ///< what this pass's models cost (ModelDraw::plan)
        int modelVertices_ = 0;
        int pressure_ = 0;
        int cutPasses_ = 0;   ///< passes on end that ran out of room
        int easyPasses_ = 0;  ///< ... that had room to spare
        int relaxWait_ = kRelaxWait; ///< how many of those let the pressure down
        int settle_ = 0;             ///< frames after a load that nothing is learnt from (govern)
        int riseShare_ = 0;          ///< that share when the pressure last went up; 0: none
        int sinceRise_ = 0;           ///< passes since the pressure last went up
        int sinceRelax_ = 0;
        hldata::YieldState yield_; ///< what gives way first (govern)
        /// Draw distance auto: how far the world is drawn now (govern).
        hldata::AutoDistanceState autoFar_;
        int yieldSpare_ = 0; ///< what the last pass had to spare, by stepYield's count
        std::uint8_t yieldSteps_ = 0; ///< the steps that changed anything, last pass
        std::uint8_t yieldRose_ = 0;  ///< takeYieldRise
        /// Where the fog is whole: just short of where the view is being cut
        /// off. Brought in at once, let out slowly.
        int fogEnd_ = kNoFog;
        bool fogSolid_ = false; ///< it hides an edge: whole at its end (fogTable)
        bool fogOn_ = false;
        /// (Night vision's bit of polygonMode: toon shading, or none.)
        int nightMode_ = 0;
        /// Night vision's fog is the hardware's this pass (not the map's).
        bool nightFog_ = false;
        void nightVisionToon();
        void nightFog();
        /// The eye is in a liquid that has a fog (LevelHeader::liquidFogs'
        /// word; 0 none): it is the fog, whatever the player's, and the
        /// sky and what is behind everything are in its colour.
        std::uint32_t liquidFog_ = 0;
        std::uint32_t liquidShown_ = 0; ///< the one whose table and colour are set
        std::uint8_t liquidTable_[32] = {};
        std::uint8_t liquidShift_ = 10;
        void liquidFog();
        int fogStrength_ = 0;  ///< how solid at its end (FogWant::strength)
        int fogSolidHold_ = 0; ///< passes it stays solid at its end after the last cut
        std::uint16_t behind_ = 0; ///< the colour behind everything, as last set
        hldata::BudgetState budget_; ///< held back from the budget, and spare added (govern)
        hldata::SparePace pace_; ///< how much of what could be added is, by the passes' pace
        WorldStats stats_;
        LampHeld lampHeld_{}; ///< (last: the rest keep their places, and their code its size)
    };

    extern WorldDraw worldDraw;

    // ---- Drawn nearer or farther than it is -----------------------------
    //
    // What is sent between projectionPull and projectionBack is drawn `pull`
    // 4096ths of the way nearer the eye (negative: farther): the view's space
    // is scaled before the projection, so every vertex goes along its own
    // line of sight -- nothing moves on the screen, no vertex is rounded, and
    // a polygon covers the very pixels it would have (tools/hwtest/lamppatch
    // P8). The projection's stack holds the one it was (it has room for one:
    // nothing else is pushed there while the world is drawn).

    /// How far a surface a DSi lays its light over is pushed away from the
    /// eye (of 4096): its light is drawn solid where the surface is, by the
    /// ordinary depth test, and the surface itself, under it, can never come
    /// through. Pushing what is not seen costs nothing that shows, where
    /// pulling the light nearer would cover what stands on a floor near the
    /// eye (P8: an eighth: the floor's light whole, nothing on the box).
    inline constexpr int kUnderPush = 512;

    inline void projectionPull(int pull)
    {
        MATRIX_CONTROL = GL_PROJECTION;
        MATRIX_PUSH = 0;
        const int scale = 4096 - pull;
        MATRIX_SCALE = scale;
        MATRIX_SCALE = scale;
        MATRIX_SCALE = scale;
        MATRIX_CONTROL = GL_MODELVIEW;
    }
    inline void projectionBack()
    {
        MATRIX_CONTROL = GL_PROJECTION;
        MATRIX_POP = 1;
        MATRIX_CONTROL = GL_MODELVIEW;
    }

    /// The same as packed command words, for a display list: `out` takes 6
    /// words; projectionBackWords 4.
    inline std::uint32_t *projectionPullWords(std::uint32_t *out, int pull)
    {
        *out++ = FIFO_COMMAND_PACK(REG2ID(MATRIX_CONTROL), REG2ID(MATRIX_PUSH), REG2ID(MATRIX_SCALE),
                                   REG2ID(MATRIX_CONTROL));
        *out++ = GL_PROJECTION;
        const std::uint32_t scale = static_cast<std::uint32_t>(4096 - pull);
        *out++ = scale;
        *out++ = scale;
        *out++ = scale;
        *out++ = GL_MODELVIEW;
        return out;
    }
    inline std::uint32_t *projectionBackWords(std::uint32_t *out)
    {
        // (The last command of a packed word must take a parameter.)
        *out++ = FIFO_COMMAND_PACK(REG2ID(MATRIX_CONTROL), REG2ID(MATRIX_POP), REG2ID(MATRIX_CONTROL), 0);
        *out++ = GL_PROJECTION;
        *out++ = 1;
        *out++ = GL_MODELVIEW;
        return out;
    }
} // namespace hlrt
