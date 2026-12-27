// Who is drawn when not everything fits (shared/HlDrawPlan.hpp): an enemy
// alive and in view always is; what gives way is what matters least; and a
// barnacle is in view by its tongue as much as by its mouth.

#include <array>
#include <cstdio>

#include "HlDrawPlan.hpp"
#include "HlModel.hpp"
#include "TestBspBuilder.hpp"

using namespace hldata;
using namespace hldstest;

namespace
{
    std::uint8_t kind(ActorKind k)
    {
        return static_cast<std::uint8_t>(k);
    }

    /// A model of `levels` levels, the finest of `finest` polygons, each
    /// level about two thirds of the one before (three vertices to two
    /// polygons, near enough).
    DrawCandidate model(int what, int finest, int levels = 3, int want = 0)
    {
        DrawCandidate one;
        one.kind = static_cast<std::uint8_t>(what);
        one.levels = static_cast<std::uint8_t>(levels);
        one.want = static_cast<std::uint8_t>(want);
        int p = finest;
        for (int l = 0; l < levels; ++l, p = p * 2 / 3)
        {
            one.polygons[l] = static_cast<std::uint16_t>(p);
            one.vertices[l] = static_cast<std::uint16_t>(p * 3 / 2);
        }
        return one;
    }
    DrawHeld weapon(int finest, int coarse)
    {
        DrawHeld held;
        held.active = true;
        held.levels = 2;
        held.polygons[0] = static_cast<std::uint16_t>(finest);
        held.vertices[0] = static_cast<std::uint16_t>(finest * 3 / 2);
        held.polygons[1] = static_cast<std::uint16_t>(coarse);
        held.vertices[1] = static_cast<std::uint16_t>(coarse * 3 / 2);
        return held;
    }
    int drawnOf(const DrawPlan &plan, const DrawCandidate *all, int count, int what)
    {
        int n = 0;
        for (int i = 0; i < count; ++i)
            n += plan.drawn[i] && all[i].kind == what ? 1 : 0;
        return n;
    }

    constexpr int kShare = 1200, kShareVertices = 3400, kWhole = 420;

    void testClasses()
    {
        ActorState a;
        a.kind = kind(ActorKind::Headcrab);
        check(drawClass(a) == kDrawEnemy, "a headcrab is an enemy");
        a.kind = kind(ActorKind::Barnacle);
        check(drawClass(a) == kDrawEnemy, "so is a barnacle");
        a.ai = kAiDying;
        check(drawClass(a) == kDrawEnemy, "... still, while it dies");
        a.ai = kAiDead;
        check(drawClass(a) == kDrawBody, "... and a body once it is dead");
        a = ActorState();
        a.kind = kind(ActorKind::Tripmine);
        check(drawClass(a) == kDrawEnemy, "a mine on a wall is to be seen");
        a.kind = kind(ActorKind::Sentry);
        check(drawClass(a) == kDrawEnemy, "and a gun on its legs");
        a.kind = kind(ActorKind::Scientist);
        check(drawClass(a) == kDrawPerson, "a scientist is one of the people");
        a.kind = kind(ActorKind::Gman);
        check(drawClass(a) == kDrawPerson, "and the man in the suit");
        a.kind = kind(ActorKind::Item);
        check(drawClass(a) == kDrawPickup, "a medkit is something to pick up");
        a.kind = kind(ActorKind::Furniture);
        check(drawClass(a) == kDrawProp, "a chair is a prop");
        ActorState dead{};
        dead.kind = kind(ActorKind::Pose);
        check(drawClass(dead) == kDrawBody, "one of the map's dead (monster_scientist_dead) is a body, not a prop");
        a.script = 3;
        a.scriptPhase = kActorPlaying;
        check(drawClass(a) == kDrawPerson, "... unless a scene is playing it");
        // Blue Shift's people made of monster_generic (a head that turns to
        // whom it talks): people, with a script or without.
        ActorState g{};
        g.kind = kind(ActorKind::Generic);
        check(drawClass(g) == kDrawProp, "a plain monster_generic is a prop");
        g.flags = kActorHeadTurns;
        check(drawClass(g) == kDrawPerson, "... one with a head that turns is one of the people");
        // Decay's two doctors, made of it too, with still heads.
        g.flags = 0;
        g.item = kGenericDoctor;
        check(drawClass(g) == kDrawProp, "a monster_generic nothing hurts is a prop still");
        const GameId was = activeGame;
        activeGame = kGameDecay;
        check(drawClass(g) == kDrawPerson && drawnDoctor(g), "... in Decay, a doctor is one of the people");
        g.item = 0;
        check(drawClass(g) == kDrawProp, "... and no other is");
        // Its wall units, of the kind the map's dead are.
        for (const PosePart part : {PosePart::HealthArm, PosePart::SuitArm, PosePart::Tank, PosePart::Scanner, PosePart::Still})
        {
            dead.item = static_cast<std::uint32_t>(part) << kPosePartShift;
            check(drawClass(dead) == kDrawPickup, "a charger or an eye scanner is always drawn, as a medkit is");
        }
        dead.item = static_cast<std::uint32_t>(PosePart::Hangs) << kPosePartShift;
        check(drawClass(dead) == kDrawBody, "... scenery on a wall is not");
        activeGame = was;
        check(drawBefore(kDrawEnemy, 900, kDrawProp, 10) && drawBefore(kDrawPerson, 500, kDrawPickup, 20) &&
                  drawBefore(kDrawEnemy, 100, kDrawEnemy, 200) && !drawBefore(kDrawProp, 10, kDrawEnemy, 900),
              "what it is comes before how far off it is");
    }

    void testPoints()
    {
        // A barnacle on a ceiling 400 units up, its tongue hung to 8 off
        // the floor: balls of its radius from the mouth to the tongue's end.
        ActorState b;
        b.kind = kind(ActorKind::Barnacle);
        b.pos[2] = fxFromInt(400);
        b.reach = fxFromInt(392);
        const DrawPoints hung = actorViewPoints(b, 2, 137);
        check(hung.count >= 3 && hung.at[0][2] == 400 && hung.at[hung.count - 1][2] == 8,
              "a barnacle is in view from its mouth to the end of its tongue");
        bool spaced = true;
        for (int i = 1; i < hung.count; ++i)
            spaced = spaced && hung.at[i - 1][2] - hung.at[i][2] <= 137 && hung.at[i][2] < hung.at[i - 1][2];
        check(spaced, "... with no gap between the balls");
        // Looking level from a head 64 up, 64 units off: the mouth's ball
        // is over the top of the view (39 degrees up), a ball lower down is
        // not. (The view's top plane: seen if h * cos39 - d * sin39 < r.)
        auto above = [](int height, int away, int radius)
        {
            return (height - 64) * 777 - away * 629 > radius * 1000;
        };
        check(above(hung.at[0][2], 64, 137), "its mouth alone is out of a level view under a high ceiling");
        bool some = false;
        for (int i = 0; i < hung.count; ++i)
            some = some || !above(hung.at[i][2], 64, 137);
        check(some, "... and its tongue is in it");
        // The longest tongue there is still ends where it ends.
        b.pos[2] = fxFromInt(1100);
        b.reach = fxFromInt(1024);
        const DrawPoints longest = actorViewPoints(b, 2, 137);
        check(longest.count == DrawPoints::kMost && longest.at[longest.count - 1][2] == 76,
              "a tongue of a thousand units is followed to its end");
        b.reach = 0;
        check(actorViewPoints(b, 2, 137).count == 1, "pulled right up, it is its mouth");
        // Someone standing: their middle and their head. A turret under a
        // ceiling: below where it is fixed.
        ActorState s;
        s.kind = kind(ActorKind::Scientist);
        s.pos[2] = fxFromInt(100);
        {
            // A clip that falls a long way: points all the way to its end.
            const DrawPoints falling = actorViewPoints(s, 72, 40, -1500);
            check(falling.count == DrawPoints::kMost &&
                      falling.at[falling.count - 1][2] == static_cast<std::int16_t>(fxToInt(s.pos[2]) - 1500),
                  "a body falling in its clip is in view all the way down");
        }
        const DrawPoints stood = actorViewPoints(s, 72, 40);
        check(stood.count == 2 && stood.at[0][2] == 136 && stood.at[1][2] == 172, "someone standing: middle and head");
        s.kind = kind(ActorKind::Miniturret);
        s.flags = kActorCeiling;
        const DrawPoints fixed = actorViewPoints(s, 40, 30);
        check(fixed.count == 2 && fixed.at[0][2] == 80 && fixed.at[1][2] == 60, "a gun under a ceiling hangs below it");
    }

    /// The guard close by: the frame's pressure, and a lack of room, do not
    /// take him to his coarsest mesh (a DSi's 785, 349, 172, 120).
    void testClose()
    {
        auto guard = [](bool close, std::int32_t far)
        {
            DrawCandidate one;
            one.kind = kDrawPerson;
            one.levels = 4;
            const int p[4] = {785, 349, 172, 120};
            for (int l = 0; l < 4; ++l)
            {
                one.polygons[l] = static_cast<std::uint16_t>(p[l]);
                one.vertices[l] = static_cast<std::uint16_t>(p[l] * 8 / 5);
            }
            one.close = close;
            one.far = far;
            return one;
        };
        // A far tripmine (an enemy: drawn first) and the guard at arm's
        // length, the frame under pressure: he keeps the level his distance
        // asks for, or the next.
        for (int pressure = 0; pressure <= 3; ++pressure)
        {
            DrawCandidate all[2] = {model(kDrawEnemy, 100, 2), guard(true, 60)};
            all[0].far = 900;
            const DrawPlan plan = planModels(all, 2, 8, DrawHeld(), pressure, kShare, kShareVertices, kWhole);
            check(plan.drawn[1] && plan.level[1] <= 1, "a guard close by, a far enemy, any pressure: level 1 or finer");
            check(pressure > 0 || plan.level[1] == 0, "... and with room, the game's own mesh");
        }
        // No room: the far ones give way first, the guard close by never
        // past level 1.
        {
            DrawCandidate all[4] = {model(kDrawEnemy, 500, 4), model(kDrawEnemy, 500, 4), guard(true, 50),
                                    guard(false, 1200)};
            all[0].far = 700;
            all[1].far = 300;
            const DrawPlan plan = planModels(all, 4, 8, DrawHeld(), 2, 900, 2600, kWhole, 12, 0, 0);
            check(plan.drawn[2] && plan.level[2] <= 1, "short of room, the guard close by stays at level 1");
            check(plan.level[3] >= plan.level[1] && plan.level[0] >= plan.level[1],
                  "... and the farther are made the coarser");
        }
        // Two of them at arm's length (ba_elevator's lift) and the weapon in
        // hand: the weapon gives way before either face does, and both are
        // drawn.
        {
            DrawCandidate all[2] = {guard(true, 40), guard(true, 50)};
            const DrawHeld held = weapon(700, 200);
            const DrawPlan plan = planModels(all, 2, 8, held, 0, 1400, 4000, kWhole, 12, 0, 0);
            check(plan.drawn[0] && plan.drawn[1] && plan.cut[kDrawPerson] == 0, "two people close by and a weapon: both drawn");
            check(plan.heldLevel == 1 && plan.level[0] == 0, "... the weapon coarser first, the nearest face whole");
        }
        // Even less room: no enemy is left out for the guard's floor -- he
        // gives it up first.
        {
            DrawCandidate all[3] = {model(kDrawEnemy, 500, 4), model(kDrawEnemy, 500, 4), guard(true, 50)};
            all[0].far = 700;
            all[1].far = 300;
            const DrawPlan plan = planModels(all, 3, 8, DrawHeld(), 3, 450, 1300, kWhole, 12, 0, 0);
            check(plan.drawn[0] && plan.drawn[1] && plan.cut[kDrawEnemy] == 0,
                  "no enemy is left out to keep the guard's floor");
        }
    }

    /// Model detail full: at their finest, the world's far end given up
    /// before anyone is made coarser. World detail full: everyone as coarse
    /// as they go before the world's far end is given up.
    void testModes()
    {
        auto people = [](DrawCandidate *all, int n)
        {
            for (int i = 0; i < n; ++i)
            {
                all[i] = model(kDrawPerson, 500, 3);
                all[i].far = 800 + 200 * i;
            }
        };
        {
            DrawCandidate all[3];
            people(all, 3);
            const DrawPlan usual = planModels(all, 3, 8, DrawHeld(), 0, kShare, kShareVertices, kWhole, 12, 400, 1200);
            const DrawPlan finest =
                planModels(all, 3, 8, DrawHeld(), 0, kShare, kShareVertices, kWhole, 12, 400, 1200, 0, kFavourBalanced, kPlanFinest);
            check(usual.grown == 0 && (usual.level[1] > 0 || usual.level[2] > 0),
                  "three people over the share: as usual, the far ones coarser, nothing taken from the world");
            check(finest.grown == 300 && finest.level[0] == 0 && finest.level[1] == 0 && finest.level[2] == 0,
                  "... at their finest: all of them whole, the world's far end giving the 300");
            const DrawPlan short_ =
                planModels(all, 3, 8, DrawHeld(), 0, kShare, kShareVertices, kWhole, 12, 100, 300, 0, kFavourBalanced, kPlanFinest);
            check(short_.grown == 100 && (short_.level[1] > 0 || short_.level[2] > 0) && short_.cut[kDrawPerson] == 0,
                  "... with less to take: all of it taken, then the far ones coarser, nobody left out");
        }
        {
            // The game's own mesh is for everyone at their finest, under
            // pressure or not.
            DrawCandidate all[2] = {model(kDrawPerson, 500, 3), model(kDrawPerson, 500, 3)};
            all[0].far = 300;
            all[1].far = 900;
            const DrawPlan plan = planModels(all, 2, 8, DrawHeld(), 3, kShare, kShareVertices, kWhole, 12, 0, 0, 0,
                                             kFavourBalanced, kPlanFinest);
            check(plan.level[0] == 0 && plan.level[1] == 0, "at their finest, the far one too keeps the game's own mesh");
            const DrawHeld held = weapon(700, 200);
            DrawCandidate close[2] = {model(kDrawPerson, 500, 3), model(kDrawPerson, 500, 3)};
            close[0].close = close[1].close = true;
            const DrawPlan withGun = planModels(close, 2, 8, held, 0, 1400, 4000, kWhole, 12, 0, 0, 0, kFavourBalanced,
                                                kPlanFinest);
            check(withGun.heldLevel == 0, "... and the weapon in hand too");
        }
        {
            DrawCandidate all[3];
            people(all, 3);
            const DrawPlan plan = planModels(all, 3, 8, DrawHeld(), 0, kShare, kShareVertices, kWhole, 12, 400, 1200, 0,
                                             kFavourBalanced, kPlanWorldFirst);
            check(plan.grown == 0 && plan.cut[kDrawPerson] == 0, "the world first: three people made coarser, the world kept");
            DrawCandidate six[6];
            people(six, 6);
            const DrawPlan crowd = planModels(six, 6, 8, DrawHeld(), 0, kShare, kShareVertices, kWhole, 12, 400, 1200, 0,
                                              kFavourBalanced, kPlanWorldFirst);
            bool coarsest = true;
            for (int i = 0; i < 6; ++i)
                coarsest = coarsest && crowd.drawn[i] && crowd.level[i] == 2;
            check(coarsest && crowd.grown == 6 * 222 - kShare,
                  "... six, too many at their coarsest: all at it, and only then the world's far end gives what is short");
        }
    }

    /// Someone talking, though not close: the frame's pressure does not make
    /// them coarser, nor a lack of room past level 1 -- as if close.
    void testSpeaking()
    {
        auto person = [](bool speaking, std::int32_t far)
        {
            DrawCandidate one = model(kDrawPerson, 349, 4, 1);
            one.speaking = speaking;
            one.far = far;
            return one;
        };
        // The nearest (kept anyway), then two as far off: one talking.
        for (int pressure = 1; pressure <= 3; ++pressure)
        {
            DrawCandidate all[3] = {person(false, 200), person(true, 400), person(false, 400)};
            const DrawPlan plan = planModels(all, 3, 8, DrawHeld(), pressure, kShare, kShareVertices, kWhole);
            check(plan.drawn[1] && plan.level[1] == 1, "under pressure, someone talking keeps the level their distance asks for");
            check(plan.level[2] > 1, "... and someone as far off, silent, is made coarser");
        }
        // No room: the silent one gives way to the coarsest first; the one
        // talking stops at level 1.
        {
            DrawCandidate all[3] = {person(false, 200), person(true, 400), person(false, 450)};
            all[1].want = 0;
            all[2].want = 0;
            const DrawPlan plan = planModels(all, 3, 8, DrawHeld(), 0, 500, 1900, kWhole, 12, 0, 0);
            check(plan.drawn[1] && plan.level[1] <= 1, "short of room, someone talking stays at level 1");
            check(plan.level[2] == 3, "... the silent one is made the coarsest first");
        }
        // Someone far off talking is not close: the weapon in hand does not
        // give way first for them.
        {
            DrawCandidate all[2] = {person(false, 200), person(true, 900)};
            all[1].want = 0;
            const DrawPlan plan = planModels(all, 2, 8, weapon(700, 200), 0, 1100, 4000, kWhole, 12, 0, 0);
            check(plan.heldLevel == 0 && plan.level[1] == 1, "a talker far off takes level 1 before the weapon is made coarser");
        }
    }

    /// An enemy behind a wall gives way before one that is seen -- made
    /// coarser first, and left out first, though it is nearer.
    void testHidden()
    {
        auto three = []()
        {
            std::array<DrawCandidate, 3> all = {model(kDrawEnemy, 500, 4), model(kDrawEnemy, 500, 4),
                                                model(kDrawEnemy, 500, 4)};
            all[0].far = 300;
            all[1].far = 200;
            all[1].hidden = true; // (nearer, but behind a wall)
            all[2].far = 900;
            return all;
        };
        {
            auto all = three();
            const DrawPlan plan = planModels(all.data(), 3, 8, DrawHeld(), 0, 1000, 3000, kWhole, 12, 0, 0);
            check(plan.drawn[0] && plan.drawn[1] && plan.drawn[2] && plan.cut[kDrawEnemy] == 0,
                  "with room for all three at a coarser level, none is left out");
            check(plan.level[1] > plan.level[0], "... and the one behind a wall is made coarser first");
        }
        {
            auto all = three();
            const DrawPlan plan = planModels(all.data(), 3, 8, DrawHeld(), 0, 300, 900, kWhole, 12, 0, 0);
            check(!plan.drawn[1] && plan.drawn[0] && plan.drawn[2], "room for two: the one behind a wall goes");
            check(plan.cut[kDrawEnemy] == 1 && plan.cutSeen == 0, "... and no enemy that can be seen is left out");
        }
        {
            auto all = three();
            all[1].hidden = false;
            const DrawPlan plan = planModels(all.data(), 3, 8, DrawHeld(), 0, 300, 900, kWhole, 12, 0, 0);
            check(!plan.drawn[2] && plan.cutSeen == 1, "all seen: the farthest goes, and is counted as seen");
        }
    }

    /// Behind a wall: hidden after three looks in a row, seen again at the
    /// first clear one; at most so many looks a frame.
    /// What there is to pick up is drawn always: outside the limit, and in
    /// room of its own when the enemies have taken the share -- coarser,
    /// rather than not at all.
    void testPickupsAlways()
    {
        // Twelve enemies, and a room's worth of things to pick up (an
        // armoury: a dozen boxes, 30 polygons each, 20 at their coarse level).
        std::array<DrawCandidate, 24> all{};
        for (int i = 0; i < 12; ++i)
        {
            all[i] = model(kDrawEnemy, 300, 3);
            all[i].far = 200 + i * 10;
        }
        for (int i = 12; i < 24; ++i)
        {
            all[i] = model(kDrawPickup, 30, 2);
            all[i].far = 100 + i * 10;
        }
        // The share no more than the enemies need, at their coarsest.
        const DrawPlan without = planModels(all.data(), 24, 12, DrawHeld(), 1, 1600, 4800, kWhole, 16, 0, 0);
        const DrawPlan with = planModels(all.data(), 24, 12, DrawHeld(), 1, 1600, 4800, kWhole, 16, 0, 0, 320);
        std::printf("test_drawplan: of 12 things to pick up beside 12 enemies, %d drawn before, %d now\n",
                    drawnOf(without, all.data(), 24, kDrawPickup), drawnOf(with, all.data(), 24, kDrawPickup));
        check(drawnOf(without, all.data(), 24, kDrawPickup) < 12, "(before: a crowded frame left things to pick up out)");
        check(drawnOf(with, all.data(), 24, kDrawEnemy) == 12 && drawnOf(with, all.data(), 24, kDrawPickup) == 12,
              "with room of their own, every enemy and every thing to pick up is drawn");
        check(with.polygons <= without.polygons + 320, "... in no more than its own room over what was drawn before");
        // More than the room holds: as many as fit, never past it.
        std::array<DrawCandidate, 32> many{};
        for (int i = 0; i < 12; ++i)
            many[i] = all[i];
        for (int i = 12; i < 32; ++i)
        {
            many[i] = model(kDrawPickup, 60, 2);
            many[i].far = 100 + i * 10;
        }
        const DrawPlan full = planModels(many.data(), 32, 12, DrawHeld(), 1, 1600, 4800, kWhole, 16, 0, 0, 320);
        int room = 0;
        for (int i = 12; i < 32; ++i)
            room += full.drawn[i] ? many[i].polygons[full.level[i]] : 0;
        check(room <= 320 + 1600 && drawnOf(full, many.data(), 32, kDrawPickup) > 0,
              "... and twenty large ones: as many as the room holds, at their coarsest");
    }

    void testHiddenCache()
    {
        std::uint8_t run = 0;
        std::uint16_t lookedAt = 0;
        int lines = 10;
        bool wall = true;
        auto clear = [&]() { return !wall; };
        check(!drawHidden(run, lookedAt, 8, lines, clear) && run == 1, "one look behind a wall: not yet hidden");
        check(!drawHidden(run, lookedAt, 9, lines, clear) && run == 2, "... nor two");
        check(drawHidden(run, lookedAt, 10, lines, clear) && run == kHiddenLooks, "... three in a row: hidden");
        wall = false;
        check(!drawHidden(run, lookedAt, 11, lines, clear) && run == 0, "... seen at the first clear look");
        // Seen: not looked at again for eight frames.
        lines = 10;
        wall = true;
        check(!drawHidden(run, lookedAt, 12, lines, clear) && lines == 10, "seen: no look for a while");
        check(!drawHidden(run, lookedAt, 19, lines, clear) && lines == 9 && run == 1, "... then looked at again");
        // No looks left this frame: it keeps what it was.
        lines = 0;
        check(!drawHidden(run, lookedAt, 20, lines, clear) && run == 1, "no looks left: as it was");
        // Hidden, and then no look for a long while (the frame's lines gone to
        // others): it is drawn again, a wall that hid it being maybe gone.
        run = kHiddenLooks;
        lookedAt = 100;
        lines = 0;
        check(drawHidden(run, lookedAt, 100 + kHiddenStale - 1, lines, clear), "hidden, and not looked at since: still hidden");
        check(!drawHidden(run, lookedAt, 100 + kHiddenStale, lines, clear),
              "... but not once it has gone unlooked-at too long");
    }

    /// Steady choices: the one given the game's own mesh keeps it while the
    /// nearest now is not a good deal nearer; and under strain, what there
    /// is to pick up that was shown stays while it fits, where one not shown
    /// is not brought in.
    void testSteady()
    {
        {
            DrawCandidate all[2] = {model(kDrawEnemy, 500, 4), model(kDrawEnemy, 500, 4)};
            all[0].far = 300;
            all[1].far = 320;
            all[1].wasNearest = true;
            check(planModels(all, 2, 8, DrawHeld(), 0, kShare, kShareVertices, kWhole).nearest == 1,
                  "the one that had the finest mesh keeps it, the other only a little nearer");
            all[0].far = 200;
            check(planModels(all, 2, 8, DrawHeld(), 0, kShare, kShareVertices, kWhole).nearest == 0,
                  "... and gives it up to one a good deal nearer");
        }
        {
            // The weapon in hand made coarser for two enemies (a strained
            // frame), and two pickups with room left: the one shown stays,
            // the new one does not come in yet.
            DrawCandidate all[4] = {model(kDrawEnemy, 200, 1), model(kDrawEnemy, 200, 1), model(kDrawPickup, 20, 1),
                                    model(kDrawPickup, 20, 1)};
            all[2].shown = true;
            DrawHeld held;
            held.active = true;
            held.levels = 2;
            held.polygons[0] = 300;
            held.polygons[1] = 100;
            held.vertices[0] = 450;
            held.vertices[1] = 150;
            const DrawPlan plan = planModels(all, 4, 8, held, 0, 650, 7000, kWhole, 12, 0, 0);
            check(plan.strained && plan.heldLevel == 1 && plan.drawn[0] && plan.drawn[1],
                  "a strained frame: the weapon coarser, the enemies drawn");
            check(plan.drawn[2] && !plan.drawn[3], "... a pickup shown stays while it fits, a new one waits");
        }
    }

    // The people in a crowd the view turns past: under pressure each goes a
    // level coarser first, close and nearest too (not while talking); none
    // goes while any can be made coarser; and one drawn keeps its place
    // against a person new in view -- never against an enemy.
    void testPeople()
    {
        {
            DrawCandidate all[2] = {model(kDrawEnemy, 300, 1), model(kDrawPerson, 300, 3)};
            all[1].close = true;
            all[1].far = 100;
            all[0].far = 900;
            for (int pressure = 0; pressure <= 3; ++pressure)
            {
                const DrawPlan plan = planModels(all, 2, 8, DrawHeld(), pressure, kShare, kShareVertices, kWhole);
                check(plan.drawn[1] && plan.level[1] == (pressure > 0 ? 1 : 0),
                      "a person close by, the nearest: a level coarser under pressure, no more");
            }
            all[1].speaking = true;
            check(planModels(all, 2, 8, DrawHeld(), 2, kShare, kShareVertices, kWhole).level[1] == 0,
                  "... but not while talking");
            all[1].speaking = false;
            all[1].levels = 1;
            check(planModels(all, 2, 8, DrawHeld(), 2, kShare, kShareVertices, kWhole).drawn[1],
                  "... and one with no coarser level is still drawn");
        }
        {
            // Two people close by, too big together at level 1, small
            // enough at level 2: both drawn, coarser, rather than one gone.
            DrawCandidate all[2] = {model(kDrawPerson, 360, 3), model(kDrawPerson, 360, 3)};
            all[0].close = all[1].close = true;
            all[0].far = 100;
            all[1].far = 150;
            const DrawPlan plan = planModels(all, 2, 8, DrawHeld(), 0, 330, 3000, kWhole, 12, 0, 0);
            check(plan.drawn[0] && plan.drawn[1] && plan.level[0] == 2 && plan.level[1] == 2 &&
                      plan.cut[kDrawPerson] == 0,
                  "two people short of room: both at their coarsest before either goes");
        }
        {
            DrawCandidate all[3] = {model(kDrawEnemy, 100, 1), model(kDrawPerson, 100, 1), model(kDrawPerson, 100, 1)};
            all[1].far = 100;
            all[2].far = 400;
            all[2].shown = true;
            const DrawPlan plan = planModels(all, 3, 2, DrawHeld(), 0, kShare, kShareVertices, kWhole);
            check(plan.drawn[2] && !plan.drawn[1], "a person new in view, nearer, does not take a drawn person's place");
            all[2].shown = false;
            const DrawPlan fresh = planModels(all, 3, 2, DrawHeld(), 0, kShare, kShareVertices, kWhole);
            check(fresh.drawn[1] && !fresh.drawn[2], "... with neither drawn before, the nearer has it");
        }
        {
            DrawCandidate all[3] = {model(kDrawEnemy, 100, 1), model(kDrawEnemy, 100, 1), model(kDrawPerson, 100, 1)};
            all[2].shown = true;
            const DrawPlan plan = planModels(all, 3, 2, DrawHeld(), 0, kShare, kShareVertices, kWhole);
            check(plan.drawn[0] && plan.drawn[1] && !plan.drawn[2],
                  "an enemy coming into view takes a drawn person's place at the limit");
        }
    }

    // A body drawn stays drawn as the view turns: it gives way to an enemy
    // or one of the people, not to a new thing to pick up, a new body or a
    // frame under pressure.
    void testBodies()
    {
        {
            DrawCandidate all[5] = {model(kDrawEnemy, 100, 1), model(kDrawEnemy, 100, 1), model(kDrawPickup, 20, 1),
                                    model(kDrawPickup, 20, 1), model(kDrawBody, 100, 1)};
            all[2].far = all[3].far = 50;
            all[4].far = 500;
            all[4].shown = true;
            const DrawPlan plan = planModels(all, 5, 4, DrawHeld(), 0, kShare, kShareVertices, kWhole);
            check(plan.drawn[4] && drawnOf(plan, all, 5, kDrawPickup) == 1,
                  "two new pickups come into view at the limit: the body keeps its place, one pickup waits");
            all[4].shown = false;
            const DrawPlan fresh = planModels(all, 5, 4, DrawHeld(), 0, kShare, kShareVertices, kWhole);
            check(!fresh.drawn[4] && drawnOf(fresh, all, 5, kDrawPickup) == 2, "... a body not yet drawn does not");
        }
        {
            DrawCandidate all[4] = {model(kDrawEnemy, 100, 1), model(kDrawEnemy, 100, 1), model(kDrawPerson, 100, 1),
                                    model(kDrawBody, 100, 1)};
            all[3].shown = true;
            const DrawPlan plan = planModels(all, 4, 3, DrawHeld(), 0, kShare, kShareVertices, kWhole);
            check(!plan.drawn[3] && plan.drawn[0] && plan.drawn[1] && plan.drawn[2] && plan.cut[kDrawBody] == 1,
                  "a body gives its place to the enemies and the people");
        }
        {
            DrawCandidate all[4] = {model(kDrawEnemy, 100, 1), model(kDrawEnemy, 100, 1), model(kDrawBody, 100, 1),
                                    model(kDrawBody, 100, 1)};
            all[2].far = 50;
            all[3].far = 400;
            all[3].shown = true;
            const DrawPlan plan = planModels(all, 4, 3, DrawHeld(), 0, kShare, kShareVertices, kWhole);
            check(plan.drawn[3] && !plan.drawn[2], "a new body nearer does not push out one drawn");
        }
        {
            // An enemy of 400 and a body of 300 in a share of 1200 that the
            // frame's pressure halves for what is not an enemy.
            DrawCandidate all[2] = {model(kDrawEnemy, 400, 1), model(kDrawBody, 300, 1)};
            all[1].shown = true;
            check(planModels(all, 2, 8, DrawHeld(), 2, kShare, kShareVertices, kWhole).drawn[1],
                  "a body drawn stays when the frame is under pressure, while it fits the share");
            all[1].shown = false;
            check(!planModels(all, 2, 8, DrawHeld(), 2, kShare, kShareVertices, kWhole).drawn[1],
                  "... a new one waits for room");
        }
    }

    void testWho()
    {
        // Eight props near, two headcrabs behind them, room for eight: the
        // headcrabs are drawn, and it is props that are not.
        {
            DrawCandidate all[10];
            all[0] = model(kDrawEnemy, 150);
            all[1] = model(kDrawEnemy, 150);
            for (int i = 2; i < 10; ++i)
                all[i] = model(kDrawProp, 60);
            const DrawPlan plan = planModels(all, 10, 8, DrawHeld(), 0, kShare, kShareVertices, kWhole);
            check(plan.drawn[0] && plan.drawn[1] && plan.cut[kDrawEnemy] == 0 && plan.cut[kDrawProp] == 2 &&
                      drawnOf(plan, all, 10, kDrawProp) == 6,
                  "with room for eight, two enemies and six of eight props");
        }
        // More enemies than the limit: all of them, up to the most there
        // can be; nothing else.
        {
            DrawCandidate all[14];
            for (int i = 0; i < 10; ++i)
                all[i] = model(kDrawEnemy, 60);
            for (int i = 10; i < 14; ++i)
                all[i] = model(kDrawPickup, 20);
            const DrawPlan plan = planModels(all, 14, 8, DrawHeld(), 0, kShare, kShareVertices, kWhole);
            check(drawnOf(plan, all, 14, kDrawEnemy) == 10 && plan.cut[kDrawEnemy] == 0 && plan.cut[kDrawPickup] == 4,
                  "ten enemies are ten drawn, whatever the limit says");
        }
        // The big revolver in hand (a DSi's: 1064 polygons) and three
        // soldiers: all three drawn. It used to be one.
        {
            DrawCandidate all[3] = {model(kDrawEnemy, 731, 4), model(kDrawEnemy, 731, 4, 1), model(kDrawEnemy, 731, 4, 2)};
            const DrawHeld held = weapon(1064, 340);
            const DrawPlan plan = planModels(all, 3, 12, held, 0, kShare, kShareVertices, kWhole);
            check(plan.drawn[0] && plan.drawn[1] && plan.drawn[2] && plan.cut[kDrawEnemy] == 0,
                  "three soldiers and the big revolver: three soldiers drawn");
            check(plan.heldLevel == 1 && plan.strained, "... the weapon in hand coarser for it, and the frame said to be full");
            check(plan.polygons <= kShare + kDrawGrowPolygons, "... within what the models may take at the very most");
        }
        // The player's favour: the weapon in hand or the people coarser
        // first, nobody close.
        {
            DrawCandidate all[2] = {model(kDrawEnemy, 600, 4), model(kDrawEnemy, 600, 4)};
            all[0].far = 300;
            all[1].far = 900;
            const DrawHeld held = weapon(900, 200);
            const DrawPlan usual = planModels(all, 2, 8, held, 0, kShare, kShareVertices, kWhole);
            const DrawPlan balanced = planModels(all, 2, 8, held, 0, kShare, kShareVertices, kWhole, 12,
                                                 kDrawGrowPolygons, kDrawGrowVertices, 0, kFavourBalanced);
            check(balanced.heldLevel == usual.heldLevel && balanced.level[0] == usual.level[0] &&
                      balanced.level[1] == usual.level[1] && balanced.polygons == usual.polygons,
                  "favour balanced: as it always was");
            check(usual.heldLevel == 1 && usual.level[1] > 1, "... the far one coarser, then the weapon in hand");
            const DrawPlan npcs = planModels(all, 2, 8, held, 0, kShare, kShareVertices, kWhole, 12,
                                             kDrawGrowPolygons, kDrawGrowVertices, 0, kFavourNpcs);
            check(npcs.heldLevel == 1 && npcs.level[1] < usual.level[1] && npcs.drawn[0] && npcs.drawn[1],
                  "favour the people: the weapon in hand coarser first, the far one less so");
            const DrawPlan hands = planModels(all, 2, 8, held, 0, kShare, kShareVertices, kWhole, 12,
                                              kDrawGrowPolygons, kDrawGrowVertices, 0, kFavourWeapon);
            check(hands.heldLevel == 0 && hands.level[1] >= usual.level[1] && hands.drawn[0] && hands.drawn[1],
                  "favour the weapon: it stays at its finest, the far one as coarse or coarser");
        }
        // ... and with the big revolver and three soldiers, one of them
        // close: the weapon kept whole costs the soldiers, never the other
        // way round.
        {
            DrawCandidate all[3] = {model(kDrawEnemy, 731, 4), model(kDrawEnemy, 731, 4, 1), model(kDrawEnemy, 731, 4, 2)};
            all[0].close = true;
            const DrawHeld held = weapon(1064, 340);
            const DrawPlan hands = planModels(all, 3, 12, held, 0, kShare, kShareVertices, kWhole, 12,
                                              kDrawGrowPolygons, kDrawGrowVertices, 0, kFavourWeapon);
            const DrawPlan usual = planModels(all, 3, 12, held, 0, kShare, kShareVertices, kWhole);
            check(hands.heldLevel == 0 && usual.heldLevel == 1, "favour the weapon: the revolver whole with someone close");
            int handsLevels = 0, usualLevels = 0;
            for (int i = 0; i < 3; ++i)
            {
                handsLevels += hands.drawn[i] ? hands.level[i] : 4;
                usualLevels += usual.drawn[i] ? usual.level[i] : 4;
            }
            check(handsLevels >= usualLevels, "... the soldiers paying for it");
        }
        // The same with the frame's passes full for a while: still three.
        for (int pressure = 0; pressure <= 3; ++pressure)
        {
            DrawCandidate all[5] = {model(kDrawEnemy, 349), model(kDrawEnemy, 349), model(kDrawPerson, 500),
                                    model(kDrawPickup, 40), model(kDrawProp, 300)};
            const DrawHeld held = weapon(345, 200);
            const DrawPlan plan = planModels(all, 5, 8, held, pressure, kShare, kShareVertices, kWhole);
            check(plan.drawn[0] && plan.drawn[1] && plan.drawn[2] && plan.cut[kDrawEnemy] == 0 && plan.cut[kDrawPerson] == 0,
                  "under pressure the enemies and the people are all still drawn");
            check(pressure == 0 || plan.level[1] > 0, "... the ones behind the nearest coarser for it");
        }
        // Room to spare: nobody is made coarser than their distance asks,
        // nothing is cut, nothing is said to be full.
        {
            DrawCandidate all[3] = {model(kDrawEnemy, 150), model(kDrawPickup, 30), model(kDrawProp, 80, 3, 1)};
            const DrawPlan plan = planModels(all, 3, 8, weapon(300, 200), 0, kShare, kShareVertices, kWhole);
            check(plan.drawn[0] && plan.drawn[1] && plan.drawn[2] && plan.level[0] == 0 && plan.level[2] == 1 &&
                      plan.heldLevel == 0 && !plan.strained && plan.grown == 0,
                  "with room to spare everything is as its distance asks");
            check(plan.polygons == 300 + 150 + 30 + 80 * 2 / 3, "... and the count is what was drawn");
        }
        // The game's own mesh (a DSi's finest) only for the nearest.
        {
            DrawCandidate all[2] = {model(kDrawEnemy, 700, 4), model(kDrawEnemy, 700, 4)};
            const DrawPlan plan = planModels(all, 2, 8, DrawHeld(), 0, 2000, 6000, kWhole);
            check(plan.level[0] == 0 && plan.level[1] == 1, "the game's own mesh is the nearest's alone");
        }
        // Enemies that take all there is: the props wait, and are counted.
        {
            DrawCandidate all[6];
            for (int i = 0; i < 4; ++i)
                all[i] = model(kDrawEnemy, 700, 3);
            all[4] = model(kDrawPickup, 30);
            all[5] = model(kDrawProp, 100);
            const DrawPlan plan = planModels(all, 6, 8, weapon(345, 200), 0, kShare, kShareVertices, kWhole);
            check(drawnOf(plan, all, 6, kDrawEnemy) == 4 && plan.cut[kDrawEnemy] == 0, "four big enemies: four drawn");
            check(plan.grown > 0 && plan.grown <= kDrawGrowPolygons && !plan.drawn[4] && !plan.drawn[5] &&
                      plan.cut[kDrawPickup] == 1 && plan.cut[kDrawProp] == 1,
                  "... out of the world's far end, with nothing spent on what matters less");
        }
        // More than can be had at all: it is a person who goes before an
        // enemy does, and the farthest of them.
        {
            DrawCandidate all[12];
            for (int i = 0; i < 9; ++i)
                all[i] = model(kDrawEnemy, 400, 2);
            for (int i = 9; i < 12; ++i)
                all[i] = model(kDrawPerson, 400, 2);
            const DrawPlan plan = planModels(all, 12, 12, DrawHeld(), 0, kShare, kShareVertices, kWhole);
            check(plan.cut[kDrawPerson] == 3 && plan.polygons <= kShare + kDrawGrowPolygons,
                  "when even that is not enough, the people go first");
            check(plan.drawn[0] && plan.drawn[1], "... and the nearest enemies never");
        }
        // A person who is NEARER than every enemy still goes first: the
        // enemies are dropped only once no person is left to drop.
        {
            DrawCandidate all[6];
            for (int i = 0; i < 4; ++i)
                all[i] = model(kDrawEnemy, 400, 2);
            for (int i = 4; i < 6; ++i)
                all[i] = model(kDrawPerson, 400, 2);
            const DrawPlan plan = planModels(all, 6, 12, DrawHeld(), 0, 1000, 6000, kWhole, 12, 100, 1000);
            check(plan.cut[kDrawPerson] == 2 && plan.cut[kDrawEnemy] < 4,
                  "both people go before any enemy does");
        }
        // A small pass (the hardware held back): the share and how far it
        // may grow are what the caller gives, and the enemies take them.
        {
            DrawCandidate all[4];
            for (int i = 0; i < 4; ++i)
                all[i] = model(kDrawEnemy, 150, 2);
            const DrawPlan plan = planModels(all, 4, 8, DrawHeld(), 0, 300, 3000, kWhole, 12, 400, 1000);
            check(plan.cut[kDrawEnemy] == 0 && plan.polygons <= 300 + 400,
                  "four enemies in a small pass: all drawn, within what may be grown");
        }
        // As many enemies as a DSi may draw (16), and a DS (12).
        {
            DrawCandidate all[18];
            for (int i = 0; i < 18; ++i)
                all[i] = model(kDrawEnemy, 20);
            const DrawPlan dsi = planModels(all, 18, 8, DrawHeld(), 0, 2000, 6000, kWhole, 16);
            const DrawPlan ds = planModels(all, 18, 8, DrawHeld(), 0, 2000, 6000, kWhole, 12);
            check(drawnOf(dsi, all, 18, kDrawEnemy) == 16 && drawnOf(ds, all, 18, kDrawEnemy) == 12,
                  "sixteen enemies drawn on a DSi, twelve on a DS");
        }
    }

    /// What of a box is on the screen, in eighths rounded up: the eye at the
    /// origin looking along x, y to the left, 45 degrees each way.
    void testShown()
    {
        const std::int32_t forward[3] = {4096, 0, 0}, right[3] = {0, -4096, 0}, up[3] = {0, 0, 4096};
        CullPlane planes[5];
        cullNormals(forward, right, up, 2896, 2896, 2896, 2896, planes);
        for (CullPlane &plane : planes)
            plane.dist = 0;
        auto shown = [&](int x0, int y0, int z0, int x1, int y1, int z1)
        {
            const std::int16_t lo[3] = {static_cast<std::int16_t>(x0), static_cast<std::int16_t>(y0),
                                        static_cast<std::int16_t>(z0)};
            const std::int16_t hi[3] = {static_cast<std::int16_t>(x1), static_cast<std::int16_t>(y1),
                                        static_cast<std::int16_t>(z1)};
            return boxShownEighths(planes, lo, hi);
        };
        check(shown(200, -32, -32, 264, 32, 32) == 8, "a box in the middle of the view is all on the screen");
        // (Its middle on the left edge, y = x: half of it.)
        check(shown(200, 200, -32, 264, 264, 32) == 4, "a box half over the left edge is half on the screen");
        check(shown(200, -264, -32, 264, -200, 32) == 4, "and over the right edge");
        check(shown(200, -32, 200, 264, 32, 264) == 4, "and over the top");
        check(shown(200, 400, -32, 264, 464, 32) == 1, "one off the screen counts an eighth, never nothing");
        // (Wider than the view each way, a third of it on the screen: never
        // counted for less than is there.)
        check(shown(100, -400, -32, 164, 400, 32) == 6, "a box wider than the view counts at least what is on the screen");
        // (Round the eye: a quarter across and a quarter up of it is in
        // front, inside both edges -- never an eighth.)
        check(shown(-64, -64, -64, 64, 64, 64) == 2, "a box the eye is in counts at least what is in front of it");
        check(shown(200, 200, 200, 264, 264, 264) == 2, "one over a corner, a quarter, counts a quarter");
        const std::int32_t eye[3] = {0, 0, 0};
        ActorState actor{};
        actor.pos[0] = fxFromInt(232);
        actor.pos[1] = fxFromInt(232);
        actor.pos[2] = fxFromInt(-36);
        const std::int16_t mins[3] = {-16, -16, 0}, maxs[3] = {16, 16, 72};
        check(actorShownEighths(actor, mins, maxs, 16, 0, planes, eye, forward) == 4, "someone standing on the left edge counts half");
        // (Turned a quarter: a box long along its own x lies along y.)
        {
            ActorState turned{};
            turned.pos[0] = fxFromInt(200);
            turned.pos[1] = fxFromInt(168);
            turned.pos[2] = fxFromInt(-36);
            turned.yaw = 16384;
            const std::int16_t longMins[3] = {0, -8, 0}, longMaxs[3] = {64, 8, 72};
            check(actorShownEighths(turned, longMins, longMaxs, 0, 0, planes, eye, forward) == shown(192, 168, -36, 208, 232, 36),
                  "someone turned has their box turned with them");
            check(shown(192, 168, -36, 208, 232, 36) < 8, "(that box is over the edge)");
            // (Sitting forward of its place, out of its box at rest: the
            // ball round its place, which any pose stays in, has more on the
            // screen.)
            ActorState seated{};
            seated.pos[0] = fxFromInt(232);
            seated.pos[1] = fxFromInt(264);
            seated.pos[2] = fxFromInt(-36);
            const int ball = actorShownEighths(seated, mins, maxs, 64, 0, planes, eye, forward);
            check(ball > actorShownEighths(seated, mins, maxs, 0, 0, planes, eye, forward),
                  "a body out of its box at rest is counted by the ball it stays in");
        }
        // (Beside the eye, reaching back past it: whole.)
        {
            ActorState beside{};
            beside.pos[0] = fxFromInt(8);
            beside.pos[1] = fxFromInt(40);
            beside.pos[2] = fxFromInt(-36);
            check(actorShownEighths(beside, mins, maxs, 16, 0, planes, eye, forward) == 8,
                  "someone beside the eye counts whole");
        }
        actor.kind = static_cast<std::uint8_t>(ActorKind::Barnacle);
        check(actorShownEighths(actor, mins, maxs, 16, 0, planes, eye, forward) == 8, "a barnacle counts whole");
    }
} // namespace

namespace
{
    /// The starting pistol, finest, with an opponent or three near: nobody
    /// is left out (a gun in someone's hand goes only then), and it fits.
    void testPistolAndPlayers()
    {
        for (int people = 1; people <= 3; ++people)
        {
            DrawCandidate all[3];
            for (int i = 0; i < people; ++i)
            {
                all[i] = model(kDrawPerson, 362 + 60, 3);
                all[i].close = true;
            }
            const DrawPlan plan = planModels(all, people, 8, weapon(908, 348), 0, 1190, 3400, kWhole, 16, 400, 800);
            check(plan.cut[kDrawPerson] == 0, "players and their guns are kept beside the pistol");
            check(plan.polygons <= 1190 + plan.grown, "and what is drawn is what was reckoned");
        }
    }

    /// A body part's choice (ModelView::bodyChoice), which leaves out the
    /// divides where it can: always the old sum's answer, body / base %
    /// count (0 for a body under 0). Every part to 64 and 64, every body to
    /// 5000; then random ones across the whole range.
    void testBodyChoice()
    {
        auto old = [](const ModelBodyPart &part, int body)
        { return part.count <= 1 ? 0 : (body < 0 ? 0 : body) / part.base % part.count; };
        long wrong = 0, tried = 0;
        auto one = [&](int base, int count, int body)
        {
            const ModelBodyPart part{static_cast<std::uint16_t>(base), static_cast<std::uint16_t>(count)};
            ++tried;
            if (ModelView::bodyChoice(part, body) != old(part, body) && ++wrong <= 5)
                std::printf("FAIL: base %d, count %d, body %d: %d, not %d\n", base, count, body,
                            ModelView::bodyChoice(part, body), old(part, body));
        };
        for (int base = 1; base <= 64; ++base)
            for (int count = 1; count <= 64; ++count)
                for (int body = -3; body <= 5000; ++body)
                    one(base, count, body);
        std::uint32_t seed = 0x2545F491u;
        auto next = [&]
        {
            seed ^= seed << 13;
            seed ^= seed >> 17;
            seed ^= seed << 5;
            return seed;
        };
        for (int k = 0; k < 2000000; ++k)
        {
            const int base = 1 + static_cast<int>(next() % 65535);
            const int count = 1 + static_cast<int>(next() % ((next() & 1) ? 65535 : 16));
            const int body = static_cast<int>(next() >> (next() % 32)) * ((next() & 15) == 0 ? -1 : 1);
            one(base, count, body);
        }
        check(wrong == 0, "a body part's choice is the old sum's, without its divides");
        std::printf("test_drawplan: %ld body choices against the old sum\n", tried);
    }
} // namespace

int main()
{
    testShown();
    testPickupsAlways();
    testPistolAndPlayers();
    testClasses();
    testPoints();
    testWho();
    testClose();
    testSpeaking();
    testModes();
    testHidden();
    testHiddenCache();
    testSteady();
    testBodies();
    testPeople();
    testBodyChoice();
    if (g_failures == 0)
        std::printf("test_drawplan: ok\n");
    return g_failures == 0 ? 0 : 1;
}
