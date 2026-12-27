#pragma once

// Who is drawn, of the map's actors, when not everything fits a frame.
//
// The hardware takes so many polygons a frame and no more, and the models
// have a share of that. The rule here: an enemy that is alive and in view
// is ALWAYS drawn, and so are the people of the place; what gives way for
// them is, in order, what matters least -- furniture, bodies, things to
// pick up, the far enemies' detail, the nearest's, the detail of the weapon
// in hand, and at the last a little of the world's far end. (It used to be
// "nearest first, whatever it is": a medkit at the player's feet could cost
// them the sight of the headcrab behind it.)
//
// A body that is drawn stays drawn: it gives its place to an enemy or one
// of the people, not to a new thing to pick up or another body, and not to
// a frame under pressure. (A body was the first thing to go, and came and
// went as the view turned and enemies came into it.)
//
// And what "in view" means follows the shape of the thing: a barnacle is a
// mouth on the ceiling and a tongue that hangs to the floor, and is in view
// if any of that is.
//
// std-only and inline: the host tests run it (test_drawplan).

#include <cstdint>

#include "HlActors.hpp"
#include "HlCull.hpp"
#include "HlFog.hpp"
#include "HlMonsters.hpp"

namespace hldata
{
    // ------------------------------------------------------------ what it is

    inline constexpr int kDrawEnemy = 0;  ///< alive, and fights: never left out
    inline constexpr int kDrawPerson = 1; ///< alive, one of the people; or in a scene
    inline constexpr int kDrawPickup = 2; ///< something to take, or a wall unit to use (Decay)
    inline constexpr int kDrawBody = 3;   ///< dead: kept while it was drawn
    inline constexpr int kDrawProp = 4;   ///< furniture, the rest: first to go
    /// How many passes a body drawn keeps its place after it was last drawn:
    /// turned away from and back to (some three seconds at 30 a second), it
    /// is drawn again, not left out for whatever came into view meanwhile.
    inline constexpr std::uint16_t kDrawBodyHeld = 90;
    inline constexpr int kDrawClasses = 5;

    /// One of Decay's two doctors, alive or a monster_generic in their model.
    inline bool drawnDoctor(const ActorState &actor)
    {
#if HLDS_WITH(DECAY)
        return activeGame == kGameDecay &&
               ((actor.kind == static_cast<std::uint8_t>(ActorKind::Generic) && (actor.item & kGenericDoctor)) ||
                (actor.kind == static_cast<std::uint8_t>(ActorKind::Scientist) &&
                 (actor.item & (kPersonRosenberg | kPersonKeller))));
#else
        (void)actor;
        return false;
#endif
    }

    inline int drawClass(const ActorState &actor)
    {
        const bool dead = actor.ai == kAiDead;
        // (A roach or a leech is a few pixels: the first to go, not an
        // enemy that never is.)
        if (actor.kind == static_cast<std::uint8_t>(ActorKind::Cockroach) ||
            actor.kind == static_cast<std::uint8_t>(ActorKind::Leech) ||
            actor.kind == static_cast<std::uint8_t>(ActorKind::Rat) ||
            actor.kind == static_cast<std::uint8_t>(ActorKind::Boid))
            return kDrawProp;
        if (fights(actor.kind))
            return dead ? kDrawBody : kDrawEnemy;
        // (Another player is never left out either: they shoot back.)
        if (actor.kind == static_cast<std::uint8_t>(ActorKind::Player))
            return kDrawEnemy;
        // (And one of Blue Shift's people made of a monster_generic -- a
        // head that turns to whom it talks, kActorHeadTurns: two of them
        // ride ba_elevator's lift with the player, between their scripts.)
        // (One of the map's dead -- a scientist lying where the disaster
        // left him -- is a body, not furniture: he does not vanish as the
        // view turns. A charger or an eye scanner of Decay's is a thing to
        // use, looked for as a medkit is: always drawn, however simply.)
        if (actor.kind == static_cast<std::uint8_t>(ActorKind::Pose))
            return poseIsUnit(actor) ? kDrawPickup : kDrawBody;
        if (isPerson(actor.kind) || actor.kind == static_cast<std::uint8_t>(ActorKind::Gman) ||
            (actor.kind == static_cast<std::uint8_t>(ActorKind::Generic) && (actor.flags & kActorHeadTurns)) ||
            drawnDoctor(actor)) // (dy_accident2's wait with still heads)
            return dead ? kDrawBody : kDrawPerson;
        // (Whatever a scene has taken is what the scene is about.)
        if (actor.script >= 0 && actor.scriptPhase != kActorFree)
            return kDrawPerson;
        if (actor.kind == static_cast<std::uint8_t>(ActorKind::Item))
            return kDrawPickup;
        return kDrawProp;
    }

    /// Whether `a` (a class, and how far off) is drawn before `b`.
    inline constexpr bool drawBefore(int classA, std::int32_t farA, int classB, std::int32_t farB)
    {
        return classA != classB ? classA < classB : farA < farB;
    }

    // ---------------------------------------------------------- where it is

    /// The middles of the balls (of the model's radius) an actor is in view
    /// by: in view if any is. In whole units.
    struct DrawPoints
    {
        static constexpr int kMost = 8;
        std::int16_t at[kMost][3] = {};
        int count = 0;
    };

    /// `top` is the model's height (its bounds' top), `radius` its radius.
    /// `clipDown` (whole units, at most 0): how far below where it stands
    /// the clip it plays takes it -- a scientist's fall down a shaft, all of
    /// it in the animation: in view while any of that is.
    inline DrawPoints actorViewPoints(const ActorState &actor, int top, int radius, int clipDown = 0)
    {
        DrawPoints points;
        const std::int16_t x = static_cast<std::int16_t>(fxToInt(actor.pos[0]));
        const std::int16_t y = static_cast<std::int16_t>(fxToInt(actor.pos[1]));
        const int z = fxToInt(actor.pos[2]);
        auto add = [&](int height)
        {
            if (points.count >= DrawPoints::kMost)
                return;
            std::int16_t *p = points.at[points.count++];
            p[0] = x;
            p[1] = y;
            p[2] = static_cast<std::int16_t>(height);
        };
        if (actor.kind == static_cast<std::uint8_t>(ActorKind::Barnacle))
        {
            // Its mouth is where it is, on the ceiling; the rest of it is
            // its tongue, as far down as that hangs. A ball at the mouth
            // and one every radius down to the tongue's end.
            const int hang = fxToInt(actor.reach) > 0 ? fxToInt(actor.reach) : 0;
            const int most = DrawPoints::kMost - 1;
            int step = radius > 16 ? radius : 16;
            if (hang > step * most)
                step = (hang + most - 1) / most;
            add(z);
            for (int down = step; down < hang + step && points.count < DrawPoints::kMost; down += step)
                add(z - (down < hang ? down : hang));
            return points;
        }
        // Something standing: a ball round its middle, which is about half
        // its height up, and one round its head -- someone in a doorway has
        // their middle in the frame and their head in the room. (Hung from
        // a ceiling, it is all below where it is fixed.)
        const int up = actorHungOver(actor.kind, actor.flags) ? -top : top;
        add(z + up / 2);
        add(z + up);
        if (clipDown < -radius)
        {
            // (A ball every radius or so down to where the clip ends.)
            const int left = DrawPoints::kMost - points.count;
            int step = radius > 16 ? radius : 16;
            if (-clipDown > step * left)
                step = (-clipDown + left - 1) / left;
            for (int down = step; points.count < DrawPoints::kMost; down += step)
            {
                add(z + (down < -clipDown ? -down : clipDown));
                if (down >= -clipDown)
                    break;
            }
        }
        return points;
    }

    /// How much of a box (whole units) is inside the view's four side
    /// planes (left, right, bottom, top: cullNormals), in eighths rounded
    /// up: 8 when all of it is, never under 1 -- and never less than is
    /// there. Along each plane's normal, how far past it the box reaches,
    /// out of all it spans; across and up apart, then the two together. The hardware throws away a polygon
    /// wholly off the screen, and of someone close to the eye -- in the
    /// Osprey's cabin -- most is: this is about what of them it keeps.
    inline int boxShownEighths(const CullPlane *planes, const std::int16_t *mins, const std::int16_t *maxs)
    {
        int in[4];
        for (int p = 0; p < 4; ++p)
        {
            const CullPlane &plane = planes[p];
            // (In 64 bits: a normal is up to 12288, a place up to 32767.)
            std::int64_t middle = -static_cast<std::int64_t>(plane.dist) * 2, reach = 0;
            for (int a = 0; a < 3; ++a)
            {
                const std::int64_t n = plane.normal[a];
                middle += n * (mins[a] + maxs[a]);
                reach += (n < 0 ? -n : n) * (maxs[a] - mins[a]);
            }
            // (Both doubled: the middle's distance from the plane, and how
            // far the box reaches either side of it.)
            if (middle >= reach)
                in[p] = 8;
            else if (middle <= -reach)
                in[p] = 0;
            else
            {
                // The least k with (middle + reach) / (2 reach) <= k / 8.
                in[p] = 1;
                while (in[p] < 8 && (middle + reach) * 4 > reach * in[p])
                    ++in[p];
            }
        }
        // (What is inside both edges is no more than what is inside either:
        // the less of the two. Not what the two leave out added up -- the
        // edges meet at the eye, and of a box the eye is in or beside, much
        // more is inside both than that says.)
        int across = in[0] < in[1] ? in[0] : in[1], high = in[2] < in[3] ? in[2] : in[3];
        across = across < 1 ? 1 : across;
        high = high < 1 ? 1 : high;
        const int shown = (across * high + 7) >> 3;
        return shown < 1 ? 1 : shown;
    }

    /// boxShownEighths of an actor standing at its place: its model's box
    /// at rest (`mins`, `maxs`, its own space), turned as it is turned (the
    /// box round that), or the ball of `radius` round its place, whichever
    /// shows more; as far down as its clip takes it (`clipDown`,
    /// negative). 8 for what is hung from a ceiling and a barnacle: their
    /// boxes are not where they hang. And 8 for a box that reaches back past
    /// the eye (`eye`, whole units; `forward`, Q12, the view's): what is
    /// beside the eye fills the picture with the part of it nearest, and
    /// its share of the box says little of its share of the polygons.
    inline int actorShownEighths(const ActorState &actor, const std::int16_t *mins, const std::int16_t *maxs,
                                 int radius, int clipDown, const CullPlane *planes, const std::int32_t *eye,
                                 const std::int32_t *forward)
    {
        if (actor.kind == static_cast<std::uint8_t>(ActorKind::Barnacle) || actorHungOver(actor.kind, actor.flags))
            return 8;
        // (Its middle and half its size across, turned: Q12 by whole units.)
        fx sine = 0, cosine = 0;
        fxSinCos(actor.yaw, sine, cosine);
        const std::int32_t mx = mins[0] + maxs[0], my = mins[1] + maxs[1]; // (doubled)
        const std::int32_t hx = maxs[0] - mins[0], hy = maxs[1] - mins[1];  // (doubled)
        const std::int32_t as = sine < 0 ? -sine : sine, ac = cosine < 0 ? -cosine : cosine;
        const std::int32_t cx = (mx * cosine - my * sine) >> 13, cy = (mx * sine + my * cosine) >> 13;
        const std::int32_t wx = (hx * ac + hy * as + 8191) >> 13, wy = (hx * as + hy * ac + 8191) >> 13;
        const int x = fxToInt(actor.pos[0]) + cx, y = fxToInt(actor.pos[1]) + cy, z = fxToInt(actor.pos[2]);
        auto clamp16 = [](int v) { return static_cast<std::int16_t>(v < -32768 ? -32768 : (v > 32767 ? 32767 : v)); };
        const std::int16_t lo[3] = {clamp16(x - wx), clamp16(y - wy),
                                    clamp16(z + mins[2] + (clipDown < 0 ? clipDown : 0))};
        const std::int16_t hi[3] = {clamp16(x + wx), clamp16(y + wy), clamp16(z + maxs[2])};
        std::int32_t ahead = 0;
        for (int k = 0; k < 3; ++k)
        {
            const std::int32_t f = forward[k];
            ahead += ((lo[k] + hi[k]) / 2 - eye[k]) * f - (f < 0 ? -f : f) * ((hi[k] - lo[k] + 1) / 2);
        }
        if (ahead <= 0)
            return 8;
        // (A pose can take the body out of the box it has at rest -- sitting
        // at a desk, a scripted clip -- but never out of the ball round its
        // place that holds it in any pose (ModelHeader::radius): of the two,
        // whichever has more on the screen. No radius: the box alone.)
        const int x0 = fxToInt(actor.pos[0]), y0 = fxToInt(actor.pos[1]);
        const std::int16_t ballLo[3] = {clamp16(x0 - radius), clamp16(y0 - radius),
                                        clamp16(z - radius + (clipDown < 0 ? clipDown : 0))};
        const std::int16_t ballHi[3] = {clamp16(x0 + radius), clamp16(y0 + radius), clamp16(z + radius)};
        const int atRest = boxShownEighths(planes, lo, hi);
        const int anyPose = radius > 0 ? boxShownEighths(planes, ballLo, ballHi) : 0;
        return atRest > anyPose ? atRest : anyPose;
    }

    // ------------------------------------------------------- who gets drawn

    inline constexpr int kDrawLevels = 4;  ///< the most levels of detail a model has
    inline constexpr int kDrawMost = 16;   ///< the most actors drawn at once (a DSi; a DS fewer)
    /// How far the models' share may grow for an enemy's sake, out of the
    /// world's far end.
    inline constexpr int kDrawGrowPolygons = 300;
    inline constexpr int kDrawGrowVertices = 850;
    /// Close to the eye (DrawCandidate::close): within so many times a
    /// model's radius.
    inline constexpr int kDrawClose = 5;
    /// How planModels weighs the models against the world (the player's
    /// Model and World detail, HlFog.hpp): as it always was; the models at
    /// their finest, growing into the world before any is made coarser
    /// (Model detail full); or the world first, the models all made as
    /// coarse as they go before they grow into it (World detail full).
    inline constexpr int kPlanUsual = 0;
    inline constexpr int kPlanFinest = 1;
    inline constexpr int kPlanWorldFirst = 2;

    /// One actor in view. They are given in the order they would be drawn
    /// (drawBefore).
    struct DrawCandidate
    {
        std::uint8_t kind = kDrawProp; ///< kDraw*
        std::uint8_t levels = 1;
        std::uint8_t want = 0; ///< the level its distance asks for
        /// Close to the eye: big in the picture, where a coarse mesh shows.
        /// The frame's pressure does not make an enemy coarser (one of the
        /// people, a level), and a lack of room no coarser than level 1 (an
        /// enemy or one of the people).
        bool close = false;
        /// Saying something, or was a moment ago (an enemy or one of the
        /// people): kept as if close to the eye, since a face that talks is
        /// looked at, wherever it is.
        bool speaking = false;
        /// Nothing seen of it from the eye: behind a wall or a door, though
        /// in the view's cone. Of the enemies, one so is made coarser, and
        /// left out, before one that is seen (ModelDraw looks, when a pass
        /// has lately been short of room).
        bool hidden = false;
        /// Drawn the pass before: kept rather than swapped for another as
        /// far off (what there is to pick up and the rest, while the frame
        /// has no room for more of them).
        bool shown = false;
        /// The one given the game's own mesh the pass before: kept so while
        /// no other is a good deal nearer.
        bool wasNearest = false;
        std::int32_t far = 0; ///< how far off it is (whole units): the farthest give way first
        std::uint16_t polygons[kDrawLevels] = {};
        std::uint16_t vertices[kDrawLevels] = {};
    };

    /// Looks in a row that find a model behind a wall before it is hidden.
    inline constexpr std::uint8_t kHiddenLooks = 3;
    /// Frames a "hidden" stands without a look to say so again: past that it
    /// is drawn (a wall that hid it may be gone, and the frame's lines may
    /// all have gone to others -- what is drawn behind a wall is hidden by
    /// it anyway).
    inline constexpr std::uint16_t kHiddenStale = 16;
    /// Whether a model in view is behind a wall (ModelDraw), kept per
    /// actor: `run`, how many looks in a row found it so (kHiddenLooks:
    /// hidden); `lookedAt`, the frame of the last. Looked at again this frame
    /// if it was not seen last time (so it shows the frame it comes into
    /// sight) or not for eight frames -- while `linesLeft` lasts; `clear()`
    /// is one look (lines from the eye to it). True: hidden, not to be drawn.
    template <class Clear>
    inline bool drawHidden(std::uint8_t &run, std::uint16_t &lookedAt, std::uint16_t frame, int &linesLeft,
                           Clear &&clear)
    {
        const bool again = run != 0 || static_cast<std::uint16_t>(frame - lookedAt) >= 8;
        if (again && linesLeft > 0)
        {
            --linesLeft;
            lookedAt = frame;
            run = clear() ? 0 : static_cast<std::uint8_t>(run < kHiddenLooks ? run + 1 : kHiddenLooks);
        }
        return run >= kHiddenLooks && static_cast<std::uint16_t>(frame - lookedAt) < kHiddenStale;
    }

    struct DrawHeld
    {
        bool active = false;
        std::uint8_t levels = 1;
        std::uint8_t want = 0;
        std::uint16_t polygons[kDrawLevels] = {};
        std::uint16_t vertices[kDrawLevels] = {};
    };

    struct DrawPlan
    {
        bool drawn[kDrawMost * 2] = {};
        std::uint8_t level[kDrawMost * 2] = {};
        std::uint8_t heldLevel = 0;
        int polygons = 0, vertices = 0; ///< of everything drawn, the weapon with it
        int cut[kDrawClasses] = {};     ///< left out, by what they are
        int cutSeen = 0;                ///< ... of the enemies, those not hidden
        int grown = 0;                  ///< polygons over the share
        int nearest = -1;               ///< the one given the game's own mesh, if any might be
        /// An enemy or a person had to be made room for: the frame's
        /// effects give way next (stains, pieces).
        bool strained = false;
    };

    /// `count` candidates (at most kDrawMost * 2), in drawing order; no more
    /// than `limit` drawn -- but an enemy is, up to `enemyMost`. `pressure`
    /// (0..3) is how full the frame's passes have been lately; `whole` is
    /// the size over which a model's finest level is "the game's own mesh",
    /// kept for the nearest in a frame with room. The share may grow by up
    /// to `growPolygons` / `growVertices` out of the world's for the enemies
    /// and the people; past that the people give way, and an enemy only
    /// when the enemies alone cannot be had. What there is to pick up, given
    /// `pickupPolygons` (0: none), is drawn always: outside `limit`, and in
    /// that many polygons of its own (three vertices each) when the share
    /// has no room for it -- at the coarsest level that fits, rather than
    /// not at all. `favour` (kFavour*, HlFog.hpp) is the player's: as it
    /// always was; the weapon in hand coarser before anyone else, close or
    /// not; or the weapon in hand never made coarser for want of room.
    /// `mode` (kPlan*): which of the models and the world gives way first.
    inline DrawPlan planModels(const DrawCandidate *all, int count, int limit, const DrawHeld &held, int pressure,
                               int sharePolygons, int shareVertices, int whole, int enemyMost = 12,
                               int growPolygons = kDrawGrowPolygons, int growVertices = kDrawGrowVertices,
                               int pickupPolygons = 0, int favour = kFavourBalanced, int mode = kPlanUsual)
    {
        const bool finest = mode == kPlanFinest;
        // (At their finest, nothing about the frame makes them coarser.)
        if (finest)
            pressure = 0;
        DrawPlan plan;
        if (count > kDrawMost * 2)
            count = kDrawMost * 2;
        limit = limit < 1 ? 1 : (limit > kDrawMost ? kDrawMost : limit);
        enemyMost = enemyMost < limit ? limit : (enemyMost > kDrawMost ? kDrawMost : enemyMost);
        pressure = pressure < 0 ? 0 : (pressure > 3 ? 3 : pressure);

        // The weapon in hand is always in view.
        plan.heldLevel = held.active ? (held.want < held.levels ? held.want : held.levels - 1) : 0;
        auto heldCost = [&](bool vertices) -> int
        {
            if (!held.active)
                return 0;
            return vertices ? held.vertices[plan.heldLevel] : held.polygons[plan.heldLevel];
        };

        // The nearest of the enemies and the people: whatever the order
        // they are drawn in (an enemy's before a person's), it is the one
        // whose detail is seen most.
        // (Of those that can be seen: one behind a wall has no detail to
        // show.)
        int nearest = -1;
        for (int i = 0; i < count; ++i)
        {
            if (all[i].kind <= kDrawPerson &&
                (nearest < 0 || all[nearest].hidden > all[i].hidden ||
                 (all[nearest].hidden == all[i].hidden && all[i].far < all[nearest].far)))
                nearest = i;
        }
        // (The one that had it keeps it, while the nearest now is not a good
        // deal nearer -- two about as near do not trade it frame by frame.)
        for (int i = 0; nearest >= 0 && i < count; ++i)
        {
            if (all[i].wasNearest && i != nearest && all[i].kind <= kDrawPerson &&
                all[i].hidden == all[nearest].hidden && all[nearest].far * 100 > all[i].far * 85)
                nearest = i;
        }
        if (nearest < 0)
            nearest = 0;
        plan.nearest = nearest;
        // (Close to the eye, or talking: kept fine.)
        auto keptFine = [&](const DrawCandidate &one) { return one.close || one.speaking; };
        // How coarse an enemy or a person may be made for want of room:
        // close to the eye, level 1 at the coarsest.
        auto floorOf = [&](int i) -> int
        {
            const DrawCandidate &one = all[i];
            if (keptFine(one) && one.kind <= kDrawPerson)
                return one.levels > 1 ? 1 : 0;
            return one.levels - 1;
        };

        // Who has a place at all: the first `limit`; and every enemy. (A
        // body drawn the pass before keeps one: what is new of the things
        // to pick up and the bodies does not take it. So does a person: one
        // new in view, though nearer, does not take a person's place -- an
        // enemy does, the enemies coming first: a view turned past a crowd
        // does not swap who is drawn of the people pass by pass.)
        auto keptBody = [&](int i) { return all[i].kind == kDrawBody && all[i].shown; };
        auto keptPerson = [&](int i) { return all[i].kind == kDrawPerson && all[i].shown; };
        int bodiesWaiting = 0, peopleWaiting = 0;
        for (int i = 0; i < count; ++i)
        {
            bodiesWaiting += keptBody(i) ? 1 : 0;
            peopleWaiting += keptPerson(i) ? 1 : 0;
        }
        int kept = 0;
        for (int i = 0; i < count; ++i)
        {
            const DrawCandidate &one = all[i];
            const bool fresh = (one.kind == kDrawPickup || one.kind == kDrawBody) && !one.shown;
            const bool freshPerson = one.kind == kDrawPerson && !one.shown;
            bodiesWaiting -= keptBody(i) ? 1 : 0;
            peopleWaiting -= keptPerson(i) ? 1 : 0;
            // (What there is to pick up, with room of its own, is no part of
            // the limit.)
            const bool always = one.kind == kDrawPickup && pickupPolygons > 0;
            const bool place = always || (fresh         ? kept + bodiesWaiting < limit
                                          : freshPerson ? kept + peopleWaiting < limit
                                                        : kept < limit || (one.kind == kDrawEnemy && kept < enemyMost));
            if (!place)
            {
                ++plan.cut[one.kind];
                continue;
            }
            plan.drawn[i] = true;
            int level = one.want < one.levels ? one.want : one.levels - 1;
            // The game's own mesh is for whoever is nearest, in a frame
            // with room.
            if (!finest && level == 0 && one.levels > 1 && one.polygons[0] > whole && (i != nearest || pressure > 0))
                level = 1;
            // (Coarser again for each step of pressure -- not the nearest,
            // nor one close to the eye or talking. One of the people, though
            // nearest or close, a level coarser all the same -- close, no
            // coarser than level 1 -- before anything gives way for want of
            // room; but not while talking, a face that is looked at.)
            const int asked = one.want < one.levels ? one.want : one.levels - 1;
            if (i != nearest && !keptFine(one))
                level = level + pressure < one.levels ? level + pressure : one.levels - 1;
            else if (one.kind == kDrawPerson && pressure > 0 && !one.speaking && level == asked &&
                     level < floorOf(i))
                ++level;
            plan.level[i] = static_cast<std::uint8_t>(level);
            if (!always)
                ++kept;
        }

        // The enemies and the people first: all of them fit, whatever it
        // takes.
        auto sum = [&](bool vertices, int upTo) -> int
        {
            int total = heldCost(vertices);
            for (int i = 0; i < count; ++i)
            {
                if (plan.drawn[i] && all[i].kind <= upTo)
                    total += vertices ? all[i].vertices[plan.level[i]] : all[i].polygons[plan.level[i]];
            }
            return total;
        };
        int capPolygons = sharePolygons, capVertices = shareVertices;
        auto over = [&]() { return sum(false, kDrawPerson) > capPolygons || sum(true, kDrawPerson) > capVertices; };
        // (The growth out of the world's far end: once.)
        bool tight = false; // nothing is left over for what matters less
        bool grew = false;
        auto grow = [&]()
        {
            if (grew || !over())
                return;
            grew = true;
            const int needPolygons = sum(false, kDrawPerson) - capPolygons;
            const int needVertices = sum(true, kDrawPerson) - capVertices;
            const int morePolygons = needPolygons < 0 ? 0 : (needPolygons > growPolygons ? growPolygons : needPolygons);
            const int moreVertices = needVertices < 0 ? 0 : (needVertices > growVertices ? growVertices : needVertices);
            capPolygons += morePolygons;
            capVertices += moreVertices;
            plan.grown = morePolygons;
            plan.strained = true;
            tight = true;
        };
        if (finest)
            grow();
        // 0. With one close to the eye, big in the picture, the weapon in
        //    hand gives way first: a coarser gun shows less than a coarser
        //    face, or a face not there at all. (The player favouring the
        //    people: first whoever is close. The weapon, or all at their
        //    finest: never.)
        const bool heldGives = favour != kFavourWeapon && !finest;
        bool closeOne = favour == kFavourNpcs;
        for (int i = 0; i < count; ++i)
            closeOne = closeOne || (plan.drawn[i] && all[i].close && all[i].kind <= kDrawPerson);
        while (heldGives && closeOne && over() && held.active && plan.heldLevel + 1 < held.levels)
        {
            ++plan.heldLevel;
            plan.strained = true;
        }
        // 1. The far ones coarser, a step at a time, the farthest first;
        //    the nearest last of them -- and none close to the eye past
        //    its floor.
        while (over())
        {
            int who = -1;
            for (int i = 0; i < count; ++i)
            {
                if (!plan.drawn[i] || all[i].kind > kDrawPerson || i == nearest || plan.level[i] >= floorOf(i))
                    continue;
                // (What cannot be seen first; then the farthest -- of the
                // same, the last in order.)
                if (who < 0 || all[i].hidden > all[who].hidden ||
                    (all[i].hidden == all[who].hidden && all[i].far >= all[who].far))
                    who = i;
            }
            if (who < 0 && plan.drawn[nearest] && all[nearest].kind <= kDrawPerson &&
                plan.level[nearest] < floorOf(nearest))
                who = nearest;
            if (who < 0)
                break;
            ++plan.level[who];
            plan.strained = true;
        }
        // 2. The weapon in hand at its coarser level.
        while (heldGives && over() && held.active && plan.heldLevel + 1 < held.levels)
        {
            ++plan.heldLevel;
            plan.strained = true;
            tight = true;
        }
        // 3. A little of the world's far end. (At their finest, that before
        // anything else; the world first, only once all are as coarse as
        // they go -- rather than anyone left out.)
        if (mode == kPlanWorldFirst)
        {
            while (over())
            {
                int who = -1;
                for (int i = 0; i < count; ++i)
                {
                    if (plan.drawn[i] && all[i].kind <= kDrawPerson && plan.level[i] + 1 < all[i].levels &&
                        (who < 0 || all[i].far >= all[who].far))
                        who = i;
                }
                if (who < 0)
                    break;
                ++plan.level[who];
                plan.strained = true;
            }
        }
        if (!finest)
            grow();
        // 4. And if that is still not enough (a dozen soldiers at once):
        //    the people, the farthest first; and only then -- the enemies
        //    alone being more than can be had -- the farthest enemy.
        for (const int kind : {static_cast<int>(kDrawPerson), static_cast<int>(kDrawEnemy)})
        {
            // (Before an enemy is left out of the picture -- it still
            // fights -- whoever is close to the eye gives up the floor of
            // its detail: the farthest first.)
            // (... but before that, an enemy that cannot be seen is let go,
            // the farthest first: nothing is lost to the picture.)
            while (kind == kDrawEnemy && over())
            {
                int who = -1;
                for (int i = 0; i < count; ++i)
                {
                    if (plan.drawn[i] && all[i].kind == kDrawEnemy && all[i].hidden &&
                        (who < 0 || all[i].far >= all[who].far))
                        who = i;
                }
                if (who < 0)
                    break;
                plan.drawn[who] = false;
                ++plan.cut[kDrawEnemy];
            }
            // (No person goes while any of them can be made coarser either:
            // all to their coarsest, the farthest first, before the
            // farthest goes.)
            while (over())
            {
                int who = -1;
                for (int i = 0; i < count; ++i)
                {
                    if (plan.drawn[i] && all[i].kind <= kDrawPerson && all[i].kind >= kind &&
                        plan.level[i] + 1 < all[i].levels &&
                        (who < 0 || all[i].far >= all[who].far))
                        who = i;
                }
                if (who < 0)
                    break;
                ++plan.level[who];
            }
            while (over())
            {
                // (One that cannot be seen goes first, whatever its
                // distance: what is behind a wall is not missed.)
                int who = -1;
                for (int i = 0; i < count; ++i)
                {
                    if (plan.drawn[i] && all[i].kind == kind &&
                        (who < 0 || all[i].hidden > all[who].hidden ||
                         (all[i].hidden == all[who].hidden && all[i].far >= all[who].far)))
                        who = i;
                }
                if (who < 0)
                    break;
                // (One close to the eye, still at its floor: coarser before
                // it is gone.)
                if (plan.level[who] + 1 < all[who].levels)
                {
                    ++plan.level[who];
                    continue;
                }
                plan.drawn[who] = false;
                ++plan.cut[all[who].kind];
                if (all[who].kind == kDrawEnemy && !all[who].hidden)
                    ++plan.cutSeen;
            }
        }

        // Then the bodies that were drawn, for as long as they fit the share
        // (the whole of it: a frame under pressure does not take them); then
        // what there is to pick up, and the rest, for as long as they fit
        // what is left of it -- which under pressure is less.
        const int share = 4 - (pressure > 2 ? 2 : pressure);
        int polygons = sum(false, kDrawPerson), vertices = sum(true, kDrawPerson);
        int pickupUsed = 0, pickupVertices = 0; // (of their own room)
        bool any = held.active;
        for (int i = 0; i < count; ++i)
            any = any || (plan.drawn[i] && all[i].kind <= kDrawPerson);
        for (const bool bodies : {true, false})
        {
            for (int i = 0; i < count; ++i)
            {
                if (!plan.drawn[i] || all[i].kind <= kDrawPerson || keptBody(i) != bodies)
                    continue;
                const DrawCandidate &one = all[i];
                bool fits = false;
                int level = plan.level[i];
                // (Nothing new of theirs when the enemies have had to take
                // more than the share -- but what was shown stays while it
                // fits: they go as the room goes, not all at once.)
                for (; level < one.levels && (!tight || one.shown); ++level)
                {
                    const int p = polygons + one.polygons[level], v = vertices + one.vertices[level];
                    fits = p <= sharePolygons && v <= shareVertices &&
                           (bodies || !any || (p <= sharePolygons * share / 4 && v <= shareVertices * share / 4));
                    if (fits)
                        break;
                }
                if (!fits && one.kind == kDrawPickup && pickupPolygons > 0)
                {
                    // (Not in the share: in its own room, at the coarsest
                    // level that fits there.)
                    for (level = plan.level[i]; level < one.levels; ++level)
                    {
                        if (pickupUsed + one.polygons[level] <= pickupPolygons &&
                            pickupVertices + one.vertices[level] <= pickupPolygons * 3)
                            break;
                    }
                    if (level < one.levels)
                    {
                        plan.level[i] = static_cast<std::uint8_t>(level);
                        pickupUsed += one.polygons[level];
                        pickupVertices += one.vertices[level];
                        continue;
                    }
                }
                if (!fits)
                {
                    plan.drawn[i] = false;
                    ++plan.cut[one.kind];
                    continue;
                }
                plan.level[i] = static_cast<std::uint8_t>(level);
                polygons += one.polygons[level];
                vertices += one.vertices[level];
                any = true;
            }
        }
        plan.polygons = polygons + pickupUsed;
        plan.vertices = vertices + pickupVertices;
        return plan;
    }
} // namespace hldata
