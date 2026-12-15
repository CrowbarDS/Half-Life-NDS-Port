// Power Up's machinery, on its own maps: c2a1's gate, opened by the power
// switched on in c2a1a, a map the player reaches through c2a1b and comes
// back from; c1a4j's pipe, the way down into Power Up; and c2a1a's lift,
// which brings soldiers down to the player.

#include <cstdio>
#include <cstdlib>
#include <memory>
#include <string>
#include <vector>

#include "HlSaveState.hpp"
#include "TestGame.hpp"

using namespace hlds;
using namespace hldata;
using namespace hldstest;

namespace
{
    std::unique_ptr<Game> load(const char *dir, const char *map, Globals *globals = nullptr)
    {
        auto game = std::make_unique<Game>();
        std::string error;
        if (!game->bsp.load(std::string(dir) + "/maps/" + map + ".bsp", error))
        {
            check(false, (std::string(dir) + "/maps/" + map + ".bsp loads").c_str());
            return nullptr;
        }
        finish(*game, globals, dir);
        return game->ok ? std::move(game) : nullptr;
    }

    int nameOf(const Game &g, const char *name)
    {
        const std::uint32_t hash = nameHash(name);
        for (std::uint32_t i = 1; i < g.view.nameCount; ++i)
        {
            if (g.view.nameHashes[i] == hash)
                return static_cast<int>(i);
        }
        return 0;
    }

    /// Every record of `kind` called `name` (or, with `byTarget`, aimed at
    /// it).
    std::vector<int> recordsNamed(const Game &g, const char *name, LogicKind kind, bool byTarget = false)
    {
        std::vector<int> out;
        const int id = nameOf(g, name);
        for (std::uint32_t i = 0; i < g.view.logicCount && id != 0; ++i)
        {
            const LogicRecord &r = g.view.logic[i];
            if (r.kind == static_cast<std::uint8_t>(kind) && (byTarget ? r.target : r.name) == id)
                out.push_back(static_cast<int>(i));
        }
        return out;
    }

    int recordNamed(const Game &g, const char *name, LogicKind kind, bool byTarget = false)
    {
        const std::vector<int> all = recordsNamed(g, name, kind, byTarget);
        return all.empty() ? -1 : all[0];
    }

    void run(Game &g, int ms)
    {
        for (int t = 0; t < ms; t += 33)
            g.frame();
    }

    /// c2a1's trigger_autos held back by c2a1_train_power: into the
    /// gargantua's scares, the dying guard's last words, and "restock".
    template <class F> void eachGatedAuto(Game &g, F f)
    {
        for (std::uint32_t i = 0; i < g.view.logicCount; ++i)
        {
            if (g.view.logic[i].kind == static_cast<std::uint8_t>(LogicKind::TriggerAuto) &&
                g.view.logic[i].globalState != 0)
                f(static_cast<int>(i));
        }
    }

    /// Whether c2a1's gate (the two func_doors "restock", which slide
    /// apart) has opened, and its monstermaker gone to work.
    bool gateOpen(Game &g, const char *what)
    {
        const std::vector<int> doors = recordsNamed(g, "restock", LogicKind::Door);
        const int maker = recordNamed(g, "restock", LogicKind::Maker);
        check(doors.size() == 2 && maker >= 0, "c2a1 has its gate's two doors and its monstermaker");
        if (doors.size() != 2 || maker < 0)
            return false;
        int open = 0;
        for (const int d : doors)
            open += g.logic.states[d].move != MoveState::AtBottom || g.logic.states[d].phase != 0;
        const LogicState &m = g.logic.states[maker];
        const bool made = m.dead || m.running || m.phase != 0;
        std::printf("test_powerup: %s: %d of the gate's doors open, its monstermaker %s\n", what, open,
                    made ? "set going" : "IDLE");
        return open == 2 && made;
    }

    // c2a1a: the jam (func_breakable *14, aimed at p_mm1: a multisource and
    // a multi_manager of that one name) broken unlocks the generator's
    // button (*102, master p_mm1), which through p_mm2 switches on the
    // global c2a1_train_power (env_global "global1"). Back in c2a1, three
    // trigger_autos held back by it fire, one of them the gate's (issue
    // #18). The player comes to c2a1 first, with the global off.
    void testGate(const char *dir)
    {
        // 1. c2a1, first visit, nothing on; kept as the map is left, and as
        //    v0.4.2 would have kept it (the gated autos gone, unfired).
        std::vector<std::uint8_t> kept, keptOld;
        SaveMapState slot, slotOld;
        {
            Globals globals;
            const std::unique_ptr<Game> game = load(dir, "c2a1", &globals);
            check(game != nullptr, "c2a1 cooks");
            if (game == nullptr)
                return;
            Game &g = *game;
            run(g, 1000);
            int gated = 0, gone = 0;
            eachGatedAuto(g, [&](int i) {
                ++gated;
                gone += g.logic.states[i].dead;
            });
            std::printf("test_powerup: c2a1, no power: %d gated trigger_autos, %d gone\n", gated, gone);
            check(gated == 3 && gone == 0, "no power: c2a1's three gated trigger_autos wait, unfired");
            check(!gateOpen(g, "c2a1, no power"), "no power: c2a1's gate stays shut");
            kept = takeMapState(g.logic, g.player, g.view.header->crc32);
            mapRemember(slot, g.logic, g.actors);
            eachGatedAuto(g, [&](int i) { g.logic.states[i].dead = true; });
            keptOld = takeMapState(g.logic, g.player, g.view.header->crc32);
            mapRemember(slotOld, g.logic, g.actors);
        }
        // 2. c2a1a: the jam broken, left and come back to, the button
        //    pressed.
        Globals globals;
        {
            std::vector<std::uint8_t> broken;
            {
                const std::unique_ptr<Game> game = load(dir, "c2a1a", &globals);
                check(game != nullptr, "c2a1a cooks");
                if (game == nullptr)
                    return;
                Game &g = *game;
                run(g, 1000);
                const int button = recordNamed(g, "p_mm2", LogicKind::Button, true);
                const int jam = recordNamed(g, "p_mm1", LogicKind::Breakable, true);
                check(button >= 0 && jam >= 0, "c2a1a has the generator's button and its jam");
                if (button < 0 || jam < 0)
                    return;
                check(!logicMasterAllows(g.logic, button), "jammed: the generator's button is locked");
                logicStrike(g.logic, g.player, jam, 100000);
                run(g, 500);
                check(logicMasterAllows(g.logic, button), "the jam broken, the generator's button is unlocked");
                broken = takeMapState(g.logic, g.player, g.view.header->crc32);
            }
            const std::unique_ptr<Game> game = load(dir, "c2a1a", &globals);
            if (game == nullptr)
                return;
            Game &g = *game;
            check(layMapState(broken.data(), broken.size(), g.logic, g.player, g.view.header->crc32),
                  "c2a1a's state lays back");
            run(g, 1000);
            const int button = recordNamed(g, "p_mm2", LogicKind::Button, true);
            check(logicMasterAllows(g.logic, button), "left and come back to, the generator's button stays unlocked");
            logicUse(g.logic, g.player, button, -1, kUseSet);
            run(g, 3000);
            const int power = globals.get(nameHash("c2a1_train_power"));
            std::printf("test_powerup: c2a1a, the generator's button pressed: c2a1_train_power %d\n", power);
            check(power == kGlobalOn, "the generator's button switches the power on");
        }
        // 3. c2a1 again, power on: from the state kept, from a v0.4.2 save,
        //    and begun afresh over what was used up (both ways).
        for (int way = 0; way < 4; ++way)
        {
            static const char *const kWays[4] = {"come back", "come back, an old save", "begun afresh",
                                                 "begun afresh, an old save"};
            const std::unique_ptr<Game> game = load(dir, "c2a1", &globals);
            if (game == nullptr)
                return;
            Game &g = *game;
            if (way < 2)
            {
                const std::vector<std::uint8_t> &bytes = way == 0 ? kept : keptOld;
                check(layMapState(bytes.data(), bytes.size(), g.logic, g.player, g.view.header->crc32),
                      "c2a1's state lays back");
            }
            else
            {
                mapRestore(way == 2 ? slot : slotOld, g.logic, g.actors);
            }
            run(g, 6000);
            check(gateOpen(g, kWays[way]), "power on, c2a1's gate opens as the map is come back to");
            int gone = 0;
            eachGatedAuto(g, [&](int i) { gone += g.logic.states[i].dead; });
            check(gone == 3, "... and all three of its gated trigger_autos have fired");
        }
    }

    /// A tick with the player held where they are (far off, out of the way).
    void tickStill(Game &g)
    {
        const fx at[3] = {g.player.origin[0], g.player.origin[1], g.player.origin[2]};
        logicTick(g.logic, g.player, 33);
        g.logic.viewTurn = 0;
        monstersTick(g.logic, g.player, 33);
        g.drain();
        for (int k = 0; k < 3; ++k)
            g.player.origin[k] = at[k];
    }

    // c2a1a, the generator's power on: a trigger_once fires liftgrunts_mm,
    // which sends lift1 (a func_door, down 368 at 100 a second) down, and
    // half a second on has two monstermakers make a soldier each over it.
    // In the game they drop onto it and ride it down to the player; they
    // hung in the air over it as it went (issue #17).
    void testLiftGrunts(const char *dir)
    {
        const std::unique_ptr<Game> game = load(dir, "c2a1a");
        check(game != nullptr, "c2a1a cooks");
        if (game == nullptr)
            return;
        Game &g = *game;
        const int lift = recordNamed(g, "lift1", LogicKind::Door);
        const int manager = recordNamed(g, "liftgrunts_mm", LogicKind::MultiManager);
        const std::vector<int> makers = recordsNamed(g, "lift_grunt_maker", LogicKind::Maker);
        check(lift >= 0 && manager >= 0 && makers.size() == 2, "c2a1a has lift1, liftgrunts_mm and its two makers");
        if (lift < 0 || manager < 0 || makers.size() != 2)
            return;
        g.player.origin[2] += fxFromInt(30000);
        for (int t = 0; t < 1000; t += 33)
            tickStill(g);
        const int brush = g.view.logic[lift].brush;
        int slots[2];
        for (int n = 0; n < 2; ++n)
            slots[n] = makerPlace(g.view.logic[makers[static_cast<std::size_t>(n)]], 0);
        logicUse(g.logic, g.player, manager, -1, kUseToggle);
        bool landed[2] = {false, false};
        int worst = 0, made = 0;
        const int liftTop0 = fxToInt(g.movers[brush].maxs[2]);
        for (int t = 0; t < 7000; t += 33)
        {
            tickStill(g);
            const MoverHull &hull = g.movers[brush];
            const bool moving = g.logic.states[lift].move == MoveState::GoingUp ||
                                g.logic.states[lift].move == MoveState::GoingDown;
            for (int n = 0; n < 2; ++n)
            {
                const ActorState &grunt = g.actors.states[slots[n]];
                if (!grunt.active)
                    continue;
                const int gap = fxToInt(grunt.pos[2] - hull.maxs[2]);
                if (!landed[n] && grunt.groundMover == brush)
                    landed[n] = true;
                else if (landed[n] && moving)
                    worst = gap > worst ? gap : (-gap > worst ? -gap : worst);
            }
        }
        int onIt = 0;
        const MoverHull &hull = g.movers[brush];
        for (int n = 0; n < 2; ++n)
        {
            const ActorState &grunt = g.actors.states[slots[n]];
            made += grunt.active;
            const int gap = fxToInt(grunt.pos[2] - hull.maxs[2]);
            onIt += grunt.active && gap >= -1 && gap <= 1 && grunt.pos[0] >= hull.mins[0] &&
                    grunt.pos[0] <= hull.maxs[0] && grunt.pos[1] >= hull.mins[1] && grunt.pos[1] <= hull.maxs[1];
            std::printf("test_powerup: c2a1a: soldier %d at %d %d %d, the lift's top at %d (from %d)\n", n,
                        fxToInt(grunt.pos[0]), fxToInt(grunt.pos[1]), fxToInt(grunt.pos[2]), fxToInt(hull.maxs[2]),
                        liftTop0);
        }
        std::printf("test_powerup: c2a1a: %d soldiers made, %d on the lift at its foot, at most %d off it as it went\n",
                    made, onIt, worst);
        check(made == 2 && g.logic.states[lift].move == MoveState::AtTop, "lift1 goes down, and two soldiers are made");
        check(onIt == 2, "... who land on it and ride it down");
        check(landed[0] && landed[1] && worst <= 2, "... standing on it all the way, once they are on it");
    }

    // c1a4j, the way down into Power Up: the player walks along a pipe, and
    // its trigger_once (into rotpipemm) sets the pipe ("rotpipe", a
    // func_door_rotating about its length, dmg 5000) turning down by 75
    // degrees. In the game it takes the player in it down, through the
    // ceiling tiles, onto the table ("table") below -- walking on, they
    // run off its far side (tools/ref/diag/pipe_hold.txt, as the game
    // plays it). It turned round them and crushed them, or let them fall
    // wide of the table (issue #16).
    void testPipe(const char *dir)
    {
        const std::unique_ptr<Game> game = load(dir, "c1a4j");
        check(game != nullptr, "c1a4j cooks");
        if (game == nullptr)
            return;
        Game &g = *game;
        const int trigger = recordNamed(g, "rotpipemm", LogicKind::TriggerOnce, true);
        const int pipe = recordNamed(g, "rotpipe", LogicKind::DoorRotating);
        const int table = recordNamed(g, "table", LogicKind::Door);
        check(trigger >= 0 && pipe >= 0 && table >= 0, "c1a4j has the pipe, its trigger and the table");
        if (trigger < 0 || pipe < 0 || table < 0)
            return;
        const LogicRecord &zone = g.view.logic[trigger];
        const int lo[3] = {zone.mins[0], zone.mins[1], zone.mins[2]};
        const int hi[3] = {zone.maxs[0], zone.maxs[1], zone.maxs[2]};
        // In the pipe, short of its trigger, on its floor (where pipe_hold
        // starts); then walking on along it, into the trigger and on.
        g.player.origin[0] = fxFromInt((lo[0] + hi[0]) / 2);
        g.player.origin[1] = fxFromInt(-1565);
        g.player.origin[2] = fxFromInt((lo[2] + hi[2]) / 2);
        for (int t = 0; t < 1000; t += 33)
            g.frame();
        g.player.health = 100;
        const bool walking = g.player.onGround;
        // (Along the pipe, -y: the way from its hinge to its end that goes
        // down.)
        MoveCommand ahead;
        ahead.forward = 1;
        ahead.forwardXY[0] = 0;
        ahead.forwardXY[1] = -kFxOne;
        ahead.rightXY[0] = -kFxOne;
        ahead.rightXY[1] = 0;
        int least = 100, onPipe = 0, onTable = 0;
        for (int t = 0; t < 6000; t += 33)
        {
            itemsTouch(g.logic, g.player);
            logicTick(g.logic, g.player, 33);
            g.logic.viewTurn = 0;
            monstersTick(g.logic, g.player, 33);
            playerMove(g.player, ahead, g.move, kPlayerTick);
            g.drain();
            least = g.player.health < least ? g.player.health : least;
            onPipe += g.player.onGround && g.player.groundMover == g.view.logic[pipe].brush;
            onTable += g.player.onGround && g.player.groundMover == g.view.logic[table].brush;
        }
        check(walking, "the player stands on the pipe's floor before its trigger");
        const int at[3] = {fxToInt(g.player.origin[0]), fxToInt(g.player.origin[1]), fxToInt(g.player.origin[2])};
        std::printf("test_powerup: c1a4j's pipe: the player %d frames on it, %d on the table, health down to %d, "
                    "ends at %d %d %d (the game's: 1053 -2064 36), the pipe %s\n",
                    onPipe, onTable, least, at[0], at[1], at[2],
                    g.logic.states[pipe].move == MoveState::AtTop ? "down" : "NOT DOWN");
        check(g.logic.states[pipe].move == MoveState::AtTop, "c1a4j's pipe turns all the way down");
        check(least == 100, "... and does not crush the player in it");
        check(onTable > 0 && at[2] < 40, "... who goes down with it onto the table, and on to the floor");
    }
    /// Power Up's gargantua (issue #21): let out of its gate, it chases the
    /// player up its corridor -- which climbs from 0 to 32 between y 900 and
    /// 1025 -- along the hall and down the ramp into the room where
    /// electro_hurt kills it. A large walker moved as the person's box, its
    /// own box asked for room just over that box's feet, was refused on any
    /// slope: it stood halfway up the corridor's rise for good, where the
    /// game's comes up it (tools/ref/diag/garg_c2a1.txt). Put at one end of
    /// each slope with the player in view at the other, it gets there.
    void testGargUpTheRise(const char *dir)
    {
        struct Case
        {
            const char *what;
            int from[2], yaw, player[2];
            int reach; ///< y it gets past (from below or above), or x it gets west of
            bool alongY, upward;
        };
        // (The player out of reach of its flames at the end: it stops to
        // burn them from about 300 away.)
        static const Case kCases[] = {
            {"up the corridor's rise", {0, 850}, 16384, {0, 1700}, 1100, true, true},
            {"down the corridor's rise", {0, 1300}, 49152, {0, 900}, 1000, true, false},
            {"down the hall's ramp", {-200, 2128}, 32768, {-1100, 2128}, -600, false, false},
        };
        for (const Case &k : kCases)
        {
            const std::unique_ptr<Game> game = load(dir, "c2a1");
            check(game != nullptr, "c2a1 cooks");
            if (game == nullptr)
                return;
            Game &g = *game;
            int garg = -1;
            for (int i = 0; i < g.actors.count; ++i)
                if (g.actors.states[i].kind == static_cast<std::uint8_t>(ActorKind::Gargantua))
                    garg = i;
            check(garg >= 0, "c2a1 has its gargantua");
            if (garg < 0)
                return;
            auto floor = [&](int x, int y, fx *at)
            {
                const fx from[3] = {fxFromInt(x), fxFromInt(y), fxFromInt(200)};
                const fx down[3] = {from[0], from[1], fxFromInt(-200)};
                const Trace t = traceAll(g.move, false, from, down);
                for (int i = 0; i < 3; ++i)
                    at[i] = t.endPos[i];
            };
            ActorState &me = g.actors.states[garg];
            floor(k.from[0], k.from[1], me.pos);
            me.pos[2] -= kStandingFeet;
            me.yaw = static_cast<std::uint16_t>(k.yaw);
            fx spot[3];
            floor(k.player[0], k.player[1], spot);
            const fx goal = fxFromInt(k.reach);
            bool there = false;
            int ms = 0;
            for (; ms < 30000 && !there; ms += 33)
            {
                g.frame();
                for (int i = 0; i < 3; ++i)
                {
                    g.player.origin[i] = spot[i];
                    g.player.velocity[i] = 0;
                }
                g.player.health = 100;
                const fx at = k.alongY ? me.pos[1] : me.pos[0];
                there = (k.upward ? at > goal : at < goal);
            }
            std::printf("test_powerup: c2a1's gargantua %s: %s, at %d %d %d after %d ms\n", k.what,
                        there ? "gets there" : "STUCK", fxToInt(me.pos[0]), fxToInt(me.pos[1]), fxToInt(me.pos[2]), ms);
            check(there, (std::string("c2a1's gargantua goes ") + k.what + " after the player").c_str());
        }
    }
} // namespace

int main()
{
    const char *dir = std::getenv("HLDS_VALVE_DIR");
    if (dir == nullptr || dir[0] == '\0')
    {
        std::printf("test_powerup: HLDS_VALVE_DIR not set, the game's maps were not read\n");
        return 77;
    }
    testGate(dir);
    testPipe(dir);
    testLiftGrunts(dir);
    testGargUpTheRise(dir);
    if (g_failures == 0)
        std::printf("test_powerup: ok\n");
    return g_failures == 0 ? 0 : 1;
}
