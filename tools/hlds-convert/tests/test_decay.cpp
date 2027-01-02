// Decay's own map entities (shared/HlDecay.hpp, EntityCook.cpp's
// decayEntities): warps that let monsters in, triggers by chance and by bits,
// eye scanners, wall chargers that are models, the ends of missions, and
// where its two players start.
//
// Each on a synthetic room, as the converter cooks it and the console runs
// it; and with HLDS_VALVE_DIR, if Decay is installed beside that folder, on
// the game's own maps.

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <memory>
#include <set>
#include <string>

#include "HlAimMarks.hpp"
#include "TestBspBuilder.hpp"
#include "TestGame.hpp"
#include "HlDrawPlan.hpp"
#include "HlMissionGrade.hpp"
#include "HlNetGame.hpp"

using namespace hlds;
using namespace hldata;
using namespace hldstest;

namespace
{
    std::string entity(const std::string &keys) { return "{\n" + keys + "}\n"; }
    std::string keys(std::initializer_list<const char *> list)
    {
        std::string text;
        for (auto it = list.begin(); it != list.end(); it += 2)
            text += std::string("\"") + it[0] + "\" \"" + it[1] + "\"\n";
        return text;
    }
    std::string make(std::initializer_list<const char *> list) { return entity(keys(list)); }

    std::unique_ptr<Game> cook(BoxRoom &room, std::vector<std::string> models = {}, Globals *globals = nullptr)
    {
        auto g = std::make_unique<Game>();
        g->pretendModels = std::move(models);
        std::string error;
        g->ok = g->bsp.parse(buildBoxRoom(room), error);
        if (g->ok)
            finish(*g, globals);
        check(g->ok, "the room cooks");
        return g;
    }

    int named(const Game &g, const char *name, LogicKind kind, int nth = 0)
    {
        const std::uint32_t hash = nameHash(name);
        for (std::uint32_t i = 0; i < g.view.logicCount; ++i)
        {
            const LogicRecord &r = g.view.logic[i];
            if (r.kind == static_cast<std::uint8_t>(kind) && r.name != 0 && r.name < g.view.nameCount &&
                g.view.nameHashes[r.name] == hash && nth-- == 0)
                return static_cast<int>(i);
        }
        return -1;
    }

    /// How often a trigger_counter that waits for more than it gets was used.
    int counted(const Game &g, const char *name)
    {
        const int i = named(g, name, LogicKind::Counter);
        return i >= 0 ? g.states[static_cast<std::size_t>(i)].phase : -1;
    }
    std::string counter(const char *name)
    {
        return make({"classname", "trigger_counter", "targetname", name, "count", "1000"});
    }

    void ticks(Game &g, int n)
    {
        for (int i = 0; i < n; ++i)
            g.frame();
    }

    void standAt(Game &g, int x, int y)
    {
        g.player.origin[0] = fxFromInt(x);
        g.player.origin[1] = fxFromInt(y);
        g.player.origin[2] = kStandingFeet + fxFromInt(1);
        g.player.velocity[0] = g.player.velocity[1] = g.player.velocity[2] = 0;
    }

    void use(Game &g, int record) { logicUse(g.logic, g.player, record, -1, kUseToggle); }

    void testBits()
    {
        // Two switches of a bit each; counters that begin with both set.
        BoxRoom room;
        room.extraEntities =
            make({"classname", "trigger_bit", "targetname", "one", "target", "bits", "skin", "1"}) +
            make({"classname", "trigger_bit", "targetname", "two", "target", "bits", "skin", "2"}) +
            make({"classname", "trigger_bit_counter", "targetname", "bits", "skin", "3", "triggermask", "3", "target", "both"}) +
            make({"classname", "trigger_bit_counter", "targetname", "bits", "skin", "3", "triggermask", "2", "target", "second"}) +
            make({"classname", "trigger_bit_counter", "targetname", "bits", "skin", "3", "target", "none"}) +
            counter("both") + counter("second") + counter("none");
        auto g = cook(room);
        if (!g->ok)
            return;
        const int one = named(*g, "one", LogicKind::TriggerBit), two = named(*g, "two", LogicKind::TriggerBit);
        check(one >= 0 && two >= 0 && named(*g, "bits", LogicKind::BitCounter, 2) >= 0, "bits: each cooked to its kind");
        if (one < 0 || two < 0)
            return;
        use(*g, one); // 3 -> 2
        check(counted(*g, "second") == 1 && counted(*g, "both") == 0 && counted(*g, "none") == 0, "bits: the first off");
        use(*g, two); // 2 -> 0
        check(counted(*g, "none") == 1 && counted(*g, "second") == 1, "bits: both off");
        use(*g, one);
        check(counted(*g, "both") == 0, "bits: the first alone fires nothing");
        use(*g, two); // 3
        check(counted(*g, "both") == 1 && counted(*g, "none") == 1, "bits: both on again");
    }

    void testRandom()
    {
        BoxRoom room;
        room.extraEntities = make({"classname", "trigger_random", "targetname", "any", "target", "pick", "randomrange", "3"}) +
                             counter("pick0") + counter("pick1") + counter("pick2") + counter("pick3") + counter("pick");
        auto g = cook(room);
        const int any = g->ok ? named(*g, "any", LogicKind::TriggerRandom) : -1;
        check(any >= 0, "random: cooked to its kind");
        if (any < 0)
            return;
        for (int i = 0; i < 300; ++i)
            use(*g, any);
        const int a = counted(*g, "pick0"), b = counted(*g, "pick1"), c = counted(*g, "pick2");
        check(a + b + c == 300, "random: one of its names each time");
        check(a > 60 && b > 60 && c > 60, "random: ... any as likely as another");
        check(counted(*g, "pick3") == 0 && counted(*g, "pick") == 0, "random: ... and none past its range");
    }

    void testScanner()
    {
        BoxRoom room;
        room.extraEntities =
            make({"classname", "item_eyescanner", "origin", "100 0 60", "targetname", "eye", "unlockersname", "friend",
                  "unlocked_target", "open", "locked_target", "shut"}) +
            make({"classname", "trigger_relay", "targetname", "friend", "target", "eye", "triggerstate", "2"}) +
            make({"classname", "trigger_relay", "targetname", "stranger", "target", "eye", "triggerstate", "2"}) +
            counter("open") + counter("shut");
        auto g = cook(room);
        const int eye = g->ok ? named(*g, "eye", LogicKind::EyeScanner) : -1;
        check(eye >= 0, "scanner: cooked to its kind");
        if (eye < 0)
            return;
        // The player, facing it from within reach, and from behind.
        standAt(*g, 60, 0);
        const fx at[3] = {g->player.origin[0], g->player.origin[1], g->player.origin[2] + fxFromInt(28)};
        const fx to[3] = {kFxOne, 0, 0}, away[3] = {-kFxOne, 0, 0};
        check(logicFindUsable(g->logic, at, to) == eye, "scanner: the player can use it, a model on a wall");
        check(logicFindUsable(g->logic, at, away) < 0, "scanner: ... not with their back to it");
        use(*g, eye);
        ticks(*g, 30); // (a second)
        check(counted(*g, "shut") == 0, "scanner: it takes its time");
        ticks(*g, 90);
        check(counted(*g, "shut") == 1 && counted(*g, "open") == 0, "scanner: a stranger is refused");
        use(*g, named(*g, "stranger", LogicKind::TriggerRelay));
        ticks(*g, 120);
        check(counted(*g, "shut") == 2 && counted(*g, "open") == 0, "scanner: ... by whatever name");
        use(*g, named(*g, "friend", LogicKind::TriggerRelay));
        ticks(*g, 120);
        check(counted(*g, "shut") == 2 && counted(*g, "open") == 1, "scanner: the one it knows is let through");
        use(*g, named(*g, "friend", LogicKind::TriggerRelay));
        ticks(*g, 30);
        use(*g, eye);
        ticks(*g, 120);
        check(counted(*g, "shut") == 2 && counted(*g, "open") == 2, "scanner: ... whoever uses it meanwhile");
    }

    void testChargers()
    {
        BoxRoom room;
        room.extraEntities = make({"classname", "item_healthcharger", "origin", "110 0 60"}) +
                             make({"classname", "item_recharge", "origin", "-110 0 60"});
        auto g = cook(room);
        const int health = g->ok ? g->recordOfKind(LogicKind::HealthCharger) : -1;
        const int suit = g->ok ? g->recordOfKind(LogicKind::SuitCharger) : -1;
        check(health >= 0 && suit >= 0, "chargers: both cooked");
        if (health < 0 || suit < 0)
            return;
        standAt(*g, 70, 0);
        const fx at[3] = {g->player.origin[0], g->player.origin[1], g->player.origin[2] + fxFromInt(28)};
        const fx to[3] = {kFxOne, 0, 0};
        check(logicFindUsable(g->logic, at, to) == health, "chargers: found by the player who faces it");
        g->player.inv.have |= kHaveSuit;
        g->player.health = 50;
        g->player.inv.armor = 0;
        for (int i = 0; i < 90; ++i)
        {
            logicUse(g->logic, g->player, health, -1, kUseSet);
            logicUse(g->logic, g->player, suit, -1, kUseSet);
            g->frame();
        }
        check(g->player.health > 70 && g->player.inv.armor > 20, "chargers: they give while they are used");
        check(g->heard.count >= 0 && g->states[static_cast<std::size_t>(health)].bits > 20, "chargers: ... out of what they hold");
    }

    /// A wheel with something to do at its end: done when it is let go of
    /// there, once, and it stays; short of there it goes back, and does nothing.
    void testWheelEnd()
    {
        BoxRoom room;
        BrushBox wheel;
        wheel.mins[0] = 90, wheel.mins[1] = -20, wheel.mins[2] = 40;
        wheel.maxs[0] = 100, wheel.maxs[1] = 20, wheel.maxs[2] = 80;
        wheel.className = "momentary_rot_button";
        wheel.keys = keys({"targetname", "crank", "target", "hook", "endlocktarget", "wound",
                           "distance", "360", "speed", "90", "returnspeed", "20", "spawnflags", "80"});
        room.brushes.push_back(wheel);
        room.extraEntities = counter("wound");
        auto g = cook(room);
        const int crank = g->ok ? named(*g, "crank", LogicKind::MomentaryButton) : -1;
        check(crank >= 0, "wheel: cooked");
        if (crank < 0)
            return;
        standAt(*g, 60, 0);
        const LogicState &state = g->states[static_cast<std::size_t>(crank)];
        const auto held = [&](int frames)
        {
            for (int i = 0; i < frames; ++i)
            {
                g->logic.useHeld.value = true;
                logicUse(g->logic, g->player, crank, -1, kUseSet);
                g->logic.useHeld.value = false;
                g->frame();
            }
        };
        held(60);
        ticks(*g, 30);
        check(state.phase > 0 && state.phase < 32768 && counted(*g, "wound") == 0, "wheel: let go of half way, it goes back");
        ticks(*g, 600);
        check(state.phase == 0 && counted(*g, "wound") == 0, "wheel: ... all the way");
        held(150);
        check(state.phase == 65536 && counted(*g, "wound") == 0, "wheel: held at its end");
        ticks(*g, 60);
        check(state.phase == 65536 && counted(*g, "wound") == 1, "wheel: let go of there, it does what it is for, and stays");
    }

    /// A door that stays where it is sent, told to open and to shut: told
    /// again what it is already, it does nothing.
    void testDoorTold()
    {
        BoxRoom room;
        BrushBox door;
        door.mins[0] = 90, door.mins[1] = -20, door.mins[2] = 0;
        door.maxs[0] = 100, door.maxs[1] = 20, door.maxs[2] = 60;
        door.className = "func_door";
        door.keys = keys({"targetname", "lock", "angle", "-1", "speed", "200", "wait", "-1", "spawnflags", "32"});
        room.brushes.push_back(door);
        room.extraEntities = make({"classname", "trigger_relay", "targetname", "open", "target", "lock", "triggerstate", "1"}) +
                             make({"classname", "trigger_relay", "targetname", "shut", "target", "lock"}) +
                             make({"classname", "trigger_relay", "targetname", "turn", "target", "lock", "triggerstate", "2"});
        auto g = cook(room);
        const int lock = g->ok ? named(*g, "lock", LogicKind::Door) : -1;
        check(lock >= 0, "door: cooked");
        if (lock < 0)
            return;
        standAt(*g, 0, 0);
        const LogicState &state = g->states[static_cast<std::size_t>(lock)];
        const auto told = [&](const char *what)
        {
            use(*g, named(*g, what, LogicKind::TriggerRelay));
            ticks(*g, 30);
            return state.move;
        };
        check(told("shut") == MoveState::AtBottom, "door: shut, told to shut");
        check(told("open") == MoveState::AtTop, "door: told to open");
        check(told("open") == MoveState::AtTop, "door: open, told to open");
        check(told("shut") == MoveState::AtBottom, "door: told to shut");
        check(told("turn") == MoveState::AtTop && told("turn") == MoveState::AtBottom, "door: told only to change, it does");
    }

    /// A manager that takes away what it names, each at its time, and uses
    /// none of it; nor is it one of the inputs of what it takes away.
    void testTakesAway()
    {
        BoxRoom room;
        BrushBox wall;
        wall.className = "func_wall";
        wall.mins[0] = 60, wall.mins[1] = -20, wall.mins[2] = 0;
        wall.maxs[0] = 70, wall.maxs[1] = 20, wall.maxs[2] = 60;
        wall.keys = keys({"targetname", "wall"});
        room.brushes.push_back(wall);
        room.extraEntities = make({"classname", "multi_manager", "targetname", "begone", "spawnflags", "2", "wall", "0", "tell", "1", "both", "1"}) +
                             make({"classname", "trigger_relay", "targetname", "tell", "target", "told", "triggerstate", "2"}) +
                             make({"classname", "trigger_relay", "targetname", "one", "target", "both", "triggerstate", "2"}) +
                             make({"classname", "multisource", "targetname", "both", "target", "on"}) + counter("told") + counter("on");
        auto g = cook(room);
        const int begone = g->ok ? named(*g, "begone", LogicKind::MultiManager) : -1, tell = g->ok ? named(*g, "tell", LogicKind::TriggerRelay) : -1;
        const int stands = g->ok ? named(*g, "wall", LogicKind::WallToggle) : -1, wallRecord = stands >= 0 ? stands : named(*g, "wall", LogicKind::Static);
        const int one = g->ok ? named(*g, "one", LogicKind::TriggerRelay) : -1;
        check(begone >= 0 && tell >= 0 && wallRecord >= 0 && one >= 0, "takes away: cooked");
        if (begone < 0 || tell < 0 || wallRecord < 0 || one < 0)
            return;
        standAt(*g, 0, 0);
        use(*g, one);
        ticks(*g, 3);
        check(counted(*g, "on") == 1, "takes away: ... it is no input of what it takes away");
        use(*g, begone);
        ticks(*g, 3);
        check(!g->brushStates[g->view.logic[wallRecord].brush].active, "takes away: the wall, at once");
        use(*g, tell);
        ticks(*g, 3);
        check(counted(*g, "told") == 1, "takes away: the other not yet");
        ticks(*g, 60);
        use(*g, tell);
        ticks(*g, 3);
        check(counted(*g, "told") == 1, "takes away: ... and a second later, without using it");
    }

    /// A turret that is to set something off when it is destroyed: then, once,
    /// and not as it comes out.
    void testTurretEnds()
    {
        BoxRoom room;
        room.extraEntities = make({"classname", "monster_miniturret", "targetname", "gun", "origin", "80 0 1", "orientation", "0", "spawnflags", "32",
                                   "TriggerTarget", "ended", "TriggerCondition", "4"}) +
                             counter("ended");
        auto g = cook(room, {"miniturret"});
        int gun = -1;
        for (int i = 0; g->ok && i < static_cast<int>(g->view.actorCount); ++i)
            if (g->view.actors[i].kind == static_cast<std::uint8_t>(ActorKind::Miniturret))
                gun = i;
        check(gun >= 0, "turret: cooked");
        if (gun < 0)
            return;
        standAt(*g, -80, 0);
        bool out = false;
        for (int f = 0; f < 200; ++f)
        {
            g->player.health = 100;
            g->frame();
            out = out || g->actorStates[static_cast<std::size_t>(gun)].ai != kTurretOff;
        }
        check(out && counted(*g, "ended") == 0, "turret: out, it sets nothing off");
        turretHurt(g->logic, gun, 1000, false, 0);
        ticks(*g, 30);
        check(counted(*g, "ended") == 1, "turret: ... destroyed, it does");
    }

    /// A lift whose way starts straight up: its car faces as the game's does,
    /// turned about from no direction at all.
    void testLiftFaces()
    {
        BoxRoom room;
        BrushBox car;
        car.className = "func_tracktrain";
        car.mins[0] = -20, car.mins[1] = -32, car.mins[2] = 0;
        car.maxs[0] = 60, car.maxs[1] = 32, car.maxs[2] = 8;
        car.keys = keys({"targetname", "lift", "origin", "0 0 0", "target", "low", "speed", "50", "height", "0", "wheels", "30", "spawnflags", "2"});
        room.brushes.push_back(car);
        room.extraEntities = make({"classname", "path_track", "targetname", "low", "target", "high", "origin", "0 0 8"}) +
                             make({"classname", "path_track", "targetname", "high", "origin", "0 0 60"});
        auto g = cook(room);
        const int lift = g->ok ? g->recordOfKind(LogicKind::TrackTrain) : -1;
        check(lift >= 0, "lift: cooked");
        if (lift < 0)
            return;
        ticks(*g, 3);
        check(g->brushStates[g->view.logic[lift].brush].angles[1] == 32768, "lift: turned about, as the game's is");
    }

    /// A long cart pushed along the floor: a trigger meets the first 64 units
    /// of it and no more. (What comes down on it: dy_accident1, played.)
    void testLongCart()
    {
        BoxRoom room;
        room.mins[0] = -300, room.maxs[0] = 300;
        BrushBox cart;
        cart.className = "func_pushable";
        cart.mins[0] = -200, cart.mins[1] = -20, cart.mins[2] = 0;
        cart.maxs[0] = -95, cart.maxs[1] = 20, cart.maxs[2] = 40;
        cart.keys = keys({"friction", "0"});
        room.brushes.push_back(cart);
        BrushBox at;
        at.className = "trigger_multiple";
        at.mins[0] = 0, at.mins[1] = -40, at.mins[2] = 0;
        at.maxs[0] = 40, at.maxs[1] = 40, at.maxs[2] = 60;
        at.keys = keys({"target", "met", "wait", "1", "spawnflags", "6"});
        room.brushes.push_back(at);
        room.extraEntities = counter("met");
        auto g = cook(room);
        const int box = g->ok ? g->recordOfKind(LogicKind::Pushable) : -1;
        check(box >= 0, "cart: cooked");
        if (box < 0)
            return;
        standAt(*g, 200, 80);
        const MoverHull &hull = g->movers[g->view.logic[box].brush];
        ticks(*g, 10);
        for (int f = 0; f < 200 && counted(*g, "met") == 0; ++f)
        {
            g->states[static_cast<std::size_t>(box)].travel[0] = fxFromInt(60);
            g->frame();
        }
        check(counted(*g, "met") == 1 && hull.mins[0] > fxFromInt(-68) && hull.mins[0] < fxFromInt(-55), "cart: a trigger meets 64 units of it");
    }

    void testWarp()
    {
        // A warp by name, whose place is another entity's; and one that
        // lets in a single slave and is done.
        BoxRoom room;
        BrushBox landing; // (what one that is let in falls into)
        landing.className = "trigger_multiple";
        landing.mins[0] = 40, landing.mins[1] = 40, landing.mins[2] = 0;
        landing.maxs[0] = 80, landing.maxs[1] = 80, landing.maxs[2] = 60;
        landing.keys = keys({"target", "landed", "wait", "1", "spawnflags", "3"});
        room.brushes.push_back(landing);
        room.extraEntities =
            make({"classname", "env_warpball", "targetname", "warp", "origin", "-60 -60 40", "monstertype", "monster_alien_slave",
                  "monstercount", "-1", "maxlivechildren", "1", "spawnflags", "4", "warp_target", "place", "target", "came"}) +
            make({"classname", "env_warpball", "targetname", "single", "origin", "-60 60 40", "monstertype", "monster_alien_slave",
                  "monstercount", "-1", "maxlivechildren", "1", "spawnflags", "1", "target", "came1"}) +
            make({"classname", "path_corner", "targetname", "place", "origin", "60 60 40", "angles", "0 90 0"}) +
            make({"classname", "effect_warpball", "targetname", "ball", "origin", "60 -60 40", "target", "after"}) +
            counter("came") + counter("came1") + counter("after") + counter("landed");
        auto g = cook(room, {"islave"});
        const int warp = g->ok ? named(*g, "warp", LogicKind::Maker) : -1;
        const int single = g->ok ? named(*g, "single", LogicKind::Maker) : -1;
        const int ball = g->ok ? named(*g, "ball", LogicKind::WarpBall) : -1;
        check(warp >= 0 && single >= 0 && ball >= 0, "warps: makers, and a ball alone");
        if (warp < 0 || single < 0 || ball < 0)
            return;
        standAt(*g, 0, 0);
        const LogicRecord &maker = g->view.logic[warp];
        const std::uint32_t first = maker.extra[0];
        check(maker.extra[1] == 1 && first < g->view.actorCount, "warps: room for the one it may have alive");
        if (first >= g->view.actorCount)
            return;
        check(fxToInt(g->view.actors[first].origin[0]) == 60 && fxToInt(g->view.actors[first].origin[1]) == 60,
              "warps: it comes out where the warp's target is");
        check(!g->actorStates[first].active, "warps: nobody there until it is used");
        use(*g, warp);
        ticks(*g, 3);
        check(g->actorStates[first].active, "warps: used, a slave is there");
        check(counted(*g, "came") == 1, "warps: ... and what the warp fires is fired, at once");
        check(g->actorStates[first].ai != kAiDead && g->actorStates[first].health > 0, "warps: ... unhurt by its ball");
        check(counted(*g, "landed") == 1, "warps: ... in a trigger, it sets it off");
        ticks(*g, 200);
        check(g->actorStates[first].active && counted(*g, "came") == 1, "warps: one each use");
        check(counted(*g, "landed") == 1, "warps: ... and standing there it does not again");

        use(*g, single);
        ticks(*g, 3);
        check(counted(*g, "came1") == 1 && g->states[static_cast<std::size_t>(single)].dead,
              "warps: one told to be done after one is done");

        use(*g, ball);
        ticks(*g, 30);
        check(counted(*g, "after") == 0, "ball: what it fires waits");
        ticks(*g, 40);
        check(counted(*g, "after") == 1, "ball: ... two seconds");
        use(*g, ball);
        ticks(*g, 80);
        check(counted(*g, "after") == 2, "ball: again, each time it is used");
    }

    void testMissionEnd()
    {
        BoxRoom room;
        BrushBox end;
        end.className = "trigger_enddecay";
        end.mins[0] = 60, end.mins[1] = -100, end.mins[2] = 0;
        end.maxs[0] = 120, end.maxs[1] = 100, end.maxs[2] = 100;
        end.keys = keys({"success", "1", "duration", "3", "message", "WELL DONE", "woundsa", "50", "woundsb", "100",
                         "woundsc", "150", "killsa", "9", "killsb", "6", "killsc", "3", "accuracya", "60", "accuracyb", "45",
                         "accuracyc", "30"});
        room.brushes.push_back(end);
        room.extraEntities = make({"classname", "trigger_enddecay", "targetname", "decay_player1_dead", "spawnflags", "1",
                                   "message", "SHE IS DEAD", "duration", "8", "success", "1"});
        Globals globals;
        auto g = cook(room, {}, &globals);
        const int won = g->ok ? g->recordOfKind(LogicKind::MissionEnd) : -1;
        const int lost = g->ok ? named(*g, "decay_player1_dead", LogicKind::MissionEnd) : -1;
        check(won >= 0 && lost >= 0 && won != lost, "end: both cooked");
        if (won < 0 || lost < 0 || won == lost)
            return;
        check((g->view.logic[won].extra[2] & kMissionWon) != 0 && (g->view.logic[lost].extra[2] & kMissionWon) == 0,
              "end: one of them dead is no success, whatever the map says");
        const LogicRecord &record = g->view.logic[won];
        check(record.auxCount == 3, "end: its three marks");
        if (record.auxCount == 3)
        {
            const LogicAux *marks = g->view.logicAux + record.firstAux;
            check(marks[0].delayMs == (50u | 100u << 10 | 150u << 20) && marks[1].delayMs == (9u | 6u << 10 | 3u << 20) &&
                      marks[2].delayMs == (60u | 45u << 10 | 30u << 20),
                  "end: ... as the map has them");
        }
        standAt(*g, 0, 0);
        ticks(*g, 10);
        check(g->logic.missionEndMs < 0, "end: not until it is walked into");
        standAt(*g, 90, 0);
        ticks(*g, 2);
        check(g->logic.missionEndMs > 0 && g->logic.missionWon && !g->logic.missionStays, "end: walked into, it is won");
        check(logicFrozen(g->logic) && g->logic.fading && g->logic.shownCount == 1, "end: held, dark, and told so");
        const int left = g->logic.missionEndMs;
        use(*g, lost);
        check(g->logic.missionWon && g->logic.missionEndMs == left, "end: the first end is the one that counts");
        ticks(*g, 230);
        check(g->logic.missionEndMs == 0, "end: seven seconds on, the console goes on");

        check(std::string(decay::missionAfter("dy_accident1")) == "dy_accident2" &&
                  std::string(decay::missionAfter("dy_fubar")) == "dy_outro",
              "end: each mission leads to the next");
        check(decay::missionAfter("dy_outro") == nullptr && decay::missionAfter("dy_alien") == nullptr &&
                  decay::missionAfter("dy_accident") == nullptr,
              "end: ... the last, the bonus, and no mission lead nowhere");
    }

    void testStartsAndNames()
    {
        std::vector<Entity> entities;
        std::string error;
        const std::string text =
            make({"classname", "worldspawn"}) + make({"classname", "info_player_start", "origin", "1 1 1"}) +
            make({"classname", "info_player_deathmatch", "origin", "2 2 2"}) +
            make({"classname", "info_player_coop", "index", "2", "origin", "3 3 3"}) +
            make({"classname", "info_player_coop", "index", "1", "origin", "4 4 4"}) +
            make({"classname", "trigger_clientspawn", "target", "x", "player_index", "1", "spawnflags", "257"}) +
            make({"classname", "trigger_auto_obsolete", "target", "x"}) + make({"classname", "trigger_new_hurt", "dmg", "5"}) +
            make({"classname", "env_model", "model", "models/truck.mdl", "sequence", "4", "sequencename", "null"});
        check(parseEntities(text, entities, error), "names: the list reads");
        standInEntities(entities);
        std::vector<std::string> starts;
        std::set<std::string> classes;
        for (const Entity &one : entities)
        {
            classes.insert(std::string(one.className()));
            if (one.className() == "info_player_start")
                starts.push_back(std::string(one.value("origin")));
            if (one.className() == "item_generic")
                check(one.value("_pose") == "@4" && one.value("sequencename").empty(), "names: scenery holds its sequence");
            if (one.className() == "trigger_auto")
                check(one.value("spawnflags") == "1", "names: a player's coming is the map's beginning");
        }
        check(starts.size() == 2 && starts[0] == "4 4 4" && starts[1] == "3 3 3", "names: two starts, the first player's first");
        check(classes.count("info_player_deathmatch") == 0 && classes.count("trigger_auto_obsolete") == 0 &&
                  classes.count("trigger_hurt") == 1 && classes.count("trigger_new_hurt") == 0,
              "names: what the game has no code for is gone, the rest has its name");

        // Another game's map keeps all of it.
        activeGame = kGameHalfLife;
        std::vector<Entity> other;
        parseEntities(text, other, error);
        const std::size_t before = other.size();
        standInEntities(other);
        check(other.size() == before, "names: only in Decay's maps");
        activeGame = kGameDecay;
    }

    /// dy_accident2: its two doctors, monster_generics with still heads, are
    /// drawn as the people they are, whoever they have seen.
    void testDoctors(const std::string &decay)
    {
        Game g;
        std::string error;
        if (!g.bsp.load(decay + "/maps/dy_accident2.bsp", error))
        {
            check(false, "accident2 loads");
            return;
        }
        Globals globals;
        finish(g, &globals, decay.c_str());
        check(g.ok, "accident2 cooks");
        auto doctors = [&]
        {
            int count = 0;
            for (int i = 0; g.ok && i < g.actors.count; ++i)
            {
                const ActorState &actor = g.actors.states[i];
                count += actor.active && drawnDoctor(actor) && drawClass(actor) == kDrawPerson;
            }
            return count;
        };
        check(doctors() == 2, "accident2: Keller and Rosenberg are people");
        standAt(g, -700, 1420);
        ticks(g, 120);
        check(doctors() == 2, "accident2: ... with a player before them too");
    }

    /// The clip an actor is in is the one called so.
    bool inClip(const Game &g, const ActorState &actor, const char *clip)
    {
        return units::clipOf(g.actors, actor) == nameHash(clip);
    }

    /// The wall units that are models: a room with one of each, and a still
    /// model in the air.
    void testUnits(const std::string &decay)
    {
        BoxRoom room;
        room.extraEntities = make({"classname", "item_healthcharger", "origin", "110 0 40", "angles", "0 180 0"}) +
                             make({"classname", "item_recharge", "origin", "-110 0 40", "angles", "0 0 0"}) +
                             make({"classname", "item_eyescanner", "origin", "0 110 40", "angles", "0 270 0", "targetname", "eye",
                                   "unlocked_target", "open"}) +
                             make({"classname", "env_model", "model", "models/w_battery.mdl", "origin", "60 -100 90"}) +
                             make({"classname", "item_generic", "model", "models/w_battery.mdl", "origin", "0 -100 90", "rendermode", "2",
                                   "renderamt", "128"}) +
                             counter("open");
        Game g;
        std::string error;
        Globals globals;
        if (g.bsp.parse(buildBoxRoom(room), error))
            finish(g, &globals, decay.c_str());
        check(g.ok, "units: the room cooks");
        if (!g.ok)
            return;
        const int health = g.recordOfKind(LogicKind::HealthCharger), suit = g.recordOfKind(LogicKind::SuitCharger);
        const int eye = named(g, "eye", LogicKind::EyeScanner);
        ActorState *const arm = units::part(g.logic, g.view.logic[health].extra[1]);
        ActorState *const tank = units::part(g.logic, g.view.logic[health].extra[2]);
        ActorState *const hev = units::part(g.logic, g.view.logic[suit].extra[1]);
        ActorState *const lid = units::part(g.logic, g.view.logic[eye].extra[3]);
        const std::uint32_t arc = g.view.logic[suit].extra[2];
        check(arm != nullptr && tank != nullptr && hev != nullptr && lid != nullptr, "units: their records know their models");
        check(arc != 0 && g.view.logic[arc - 1].kind == static_cast<std::uint8_t>(LogicKind::Beam), "units: ... and the arc");
        if (arm == nullptr || tank == nullptr || hev == nullptr || lid == nullptr || arc == 0)
            return;
        const auto at = [](const ActorState &actor, int z) { return actor.pos[2] == fxFromInt(z); };
        check(at(*arm, 40) && at(*tank, 40) && at(*hev, 40) && at(*lid, 40), "units: they hang where the map has them");
        // What USE is marked round is what is seen: 48 up from a charger's
        // place, 28 to 72 over an eye scanner's.
        const auto marked = [&g](int record, int low, int high)
        {
            UseMark mark;
            mark.record = static_cast<std::int16_t>(record);
            fx mins[3], maxs[3];
            return useMarkBox(g.logic, mark, mins, maxs) && mins[2] == fxFromInt(low) && maxs[2] == fxFromInt(high);
        };
        check(marked(health, 40, 88) && marked(suit, 40, 88), "units: a charger's brackets are round all of it");
        check(marked(eye, 68, 112), "units: ... and an eye scanner's round its plate");
        {
            // (The PC's maps of v0.8.1 and before had it by the floor.)
            std::vector<LogicRecord> old(g.logic.records, g.logic.records + g.logic.recordCount);
            old[eye].mins[2] = 40 - 15;
            old[eye].maxs[2] = 40 + 22;
            const LogicRecord *const now = g.logic.records;
            g.logic.records = old.data();
            check(marked(eye, 68, 112), "units: ... in a map converted before, too");
            g.logic.records = now;
        }
        int hung = 0, seen = 0;
        for (int i = 0; i < g.actors.count; ++i)
        {
            const ActorRecord &record = g.actors.records[i];
            hung += at(g.actors.states[i], 90);
            seen += record.kind == static_cast<std::uint8_t>(ActorKind::Pose) && ((record.item >> kActorLookShift) & kActorLookMask) != 0;
        }
        check(hung == 2, "units: ... and so does a still model of the map's");
        const bool disc = activeEdition == kEditionPs2; // (whose suit charger has no pane)
        check(seen == (disc ? 2 : 3), "units: the tank, the pane and what the map has so are seen through");

        // Nobody near: at rest.
        standAt(g, 0, -60);
        g.player.inv.have |= kHaveSuit;
        g.player.health = 100;
        ticks(g, 60);
        check(inClip(g, *arm, "inactive") && inClip(g, *hev, "rest") && inClip(g, *lid, "idle_closed"), "units: at rest with nobody by");
        check(g.logic.states[arc - 1].running, "units: the arc is there");
        // Someone comes: it unfolds, and turns to them.
        standAt(g, 60, 20);
        ticks(g, 3);
        check(inClip(g, *arm, "deploy"), "charger: it wakes for whoever comes");
        ticks(g, 60);
        check(inClip(g, *arm, "prep_shot"), "charger: ... and waits");
        const int turned = static_cast<std::int16_t>(arm->aimYaw) * 360 / 65536; // (180 less 21.8 degrees, from 180)
        check(turned >= -24 && turned <= -20, "charger: ... turned to them");
        check(inClip(g, *hev, "rest"), "charger: the other one sleeps on");
        // Used: it gives, the tank sinks and slops about.
        g.player.health = 10;
        const auto held = [&](int record, int frames)
        {
            for (int i = 0; i < frames; ++i)
            {
                logicUse(g.logic, g.player, record, -1, kUseSet);
                g.frame();
            }
        };
        check(tank->reach == 0, "charger: a full tank");
        held(health, 5);
        check(inClip(g, *arm, "give_shot"), "charger: the needle goes out");
        held(health, 60);
        check(inClip(g, *arm, "shot_idle") && inClip(g, *tank, "slosh"), "charger: ... and stays as it gives");
        const int bits = static_cast<int>(g.logic.states[health].bits), holds = chargerCapacity(g.logic, g.view.logic[health]);
        check(bits > 10 && std::abs(tank->reach + fxFromInt(10) * bits / holds) <= 1, "charger: the tank sinks by as much");
        ticks(g, 12);
        check(inClip(g, *arm, "retract_shot") && inClip(g, *tank, "to_rest"), "charger: let go of, it draws back");
        ticks(g, 60);
        check(inClip(g, *arm, "prep_shot") && inClip(g, *tank, "still"), "charger: ... and waits again");
        // Its state is its clip: put down and taken up in the middle of a
        // move, it goes on from there.
        held(health, 4);
        const ActorState keptArm = *arm, keptTank = *tank;
        const LogicState keptState = g.logic.states[health];
        ticks(g, 90);
        *arm = keptArm, *tank = keptTank, g.logic.states[health] = keptState;
        ticks(g, 90);
        check(inClip(g, *arm, "prep_shot") && inClip(g, *tank, "still"), "charger: ... after a load too");
        // Emptied: folded away, its picture dark, and nobody wakes it.
        for (int i = 0; i < 40 && static_cast<int>(g.logic.states[health].bits) < holds; ++i)
        {
            g.player.health = 10;
            held(health, 30);
        }
        ticks(g, 120);
        check(arm->skin == 1 && inClip(g, *arm, "inactive"), "charger: empty, it is folded away and dark");
        check(tank->reach == -fxFromInt(10), "charger: ... its tank at the bottom");
        standAt(g, 0, -60);
        ticks(g, 30);
        standAt(g, 60, 20);
        ticks(g, 30);
        check(inClip(g, *arm, "inactive"), "charger: ... and wakes for nobody");
        // The suit's: its rings turn as it gives.
        standAt(g, -60, 0);
        ticks(g, 90);
        check(inClip(g, *hev, "prep_charge"), "suit charger: it wakes too");
        const auto still = hev->wantPitch;
        ticks(g, 10);
        check(hev->wantPitch == still, "suit charger: its rings are still");
        g.player.inv.armor = 0;
        held(suit, 60);
        check(inClip(g, *hev, "charge_idle") && hev->wantPitch != still, "suit charger: ... and turn as it gives");
        standAt(g, 0, -60);
        ticks(g, 120);
        check(inClip(g, *hev, "rest"), "suit charger: left, it folds away");
        for (int i = 0; i < 40 && g.logic.states[suit].bits < 200 && hev->skin == 0; ++i)
        {
            g.player.inv.armor = 0;
            held(suit, 30);
        }
        ticks(g, 3);
        check(hev->skin == 1 && !g.logic.states[arc - 1].running, "suit charger: empty, dark, its arc gone");

        // The scanner: open while it looks, its three pictures in turn.
        // (The disc's works its own way: test_ps2rules.)
        if (disc)
            return;
        use(g, eye);
        ticks(g, 2);
        check(inClip(g, *lid, "activate"), "scanner: used, it opens");
        int pictures = 0, last = 0, changes = 0;
        for (int i = 0; i < 150 && counted(g, "open") == 0; ++i)
        {
            g.frame();
            pictures |= 1 << lid->skin;
            changes += lid->skin != last;
            last = lid->skin;
        }
        check(counted(g, "open") == 1 && pictures == 15 && changes == 11, "scanner: its three pictures, three times round");
        check(lid->skin == 0, "scanner: ... and dark again");
        ticks(g, 5);
        check(inClip(g, *lid, "deactivate"), "scanner: done, it shuts");
        ticks(g, 60);
        check(inClip(g, *lid, "idle_closed"), "scanner: ... and stays so");
    }

    /// dy_dampen: its helicopters, and Keller.
    void testDampen(const std::string &decay)
    {
        Game g;
        std::string error;
        if (!g.bsp.load(decay + "/maps/dy_dampen.bsp", error))
        {
            check(false, "dampen loads");
            return;
        }
        Globals globals;
        finish(g, &globals, decay.c_str());
        check(g.ok, "dampen cooks");
        const int train = g.ok ? named(g, "apache1", LogicKind::ModelTrain) : -1;
        check(train >= 0 && named(g, "apache5", LogicKind::ModelTrain) >= 0, "dampen: its helicopters are cooked");
        int copter = -1, keller = -1;
        for (int i = 0; g.ok && i < g.actors.count; ++i)
        {
            const ActorState &actor = g.actors.states[i];
            if (train >= 0 && actor.name == g.view.logic[train].name)
                copter = i;
            if (actor.kind == static_cast<std::uint8_t>(ActorKind::Scientist) && (actor.item & kPersonKeller))
                keller = i;
        }
        check(copter >= 0 && keller >= 0, "dampen: a helicopter and Keller are there");
        if (train < 0 || copter < 0 || keller < 0)
            return;
        const LogicRecord &path = g.view.logic[train];
        const ActorState &flown = g.actors.states[copter];
        const auto on = [&] { return fxToInt(flown.pos[0]); };
        ticks(g, 30);
        check(on() == fxToInt(path.move[0]), "dampen: the helicopter waits to be told");
        use(g, train);
        const int frames = path.waitMs / 33;
        ticks(g, frames / 2);
        const int middle = (fxToInt(path.move[0]) + path.mins[0]) / 2;
        check(on() > middle - 60 && on() < middle + 60, "dampen: ... half way over in half its time");
        check((flown.light & kActorLightUnseen) == 0, "dampen: ... and seen");
        ticks(g, frames / 2 + 8);
        check((flown.light & kActorLightUnseen) != 0, "dampen: ... gone from sight as it comes to the end");
        ticks(g, frames);
        check((flown.light & kActorLightUnseen) == 0, "dampen: ... and seen again as it sets out anew");
        ticks(g, frames * 6);
        check(!flown.active, "dampen: ... taken away after its third time over");

        // Keller, who has a guard's health and speaks in his own voice; and
        // the mission is lost as soon as he is hurt.
        const ActorState &him = g.actors.states[keller];
        AiMonster *mind = aiFind(g.actors, static_cast<std::int16_t>(keller));
        check(him.health == 35, "Keller: a guard's health");
        check(mind != nullptr && g.ai.talkVoices > kVoiceKeller, "Keller: the map has his voice");
        check(g.logic.missionEndMs < 0, "Keller: all is well");

        // The three cranks. Each, as it turns, has a bar push a box through
        // four triggers, out of sight; and fires its end when let go of all
        // the way round. The last one's is the mission's.
        for (const char *const name : {"cr1", "cr2", "cr5"})
        {
            const std::string crank = std::string(name) + "_crank", bar = std::string(name) + "_trickshot";
            const int wheel = named(g, crank.c_str(), LogicKind::MomentaryButton), pushes = named(g, bar.c_str(), LogicKind::MomentaryDoor);
            check(wheel >= 0 && pushes >= 0 && g.view.logic[wheel].netName != 0, (crank + ": cooked").c_str());
            if (wheel < 0 || pushes < 0)
                continue;
            fx lo[3], hi[3];
            hldata::detail::usableBox(g.logic, g.view.logic[pushes], lo, hi);
            std::vector<int> passed;
            for (std::uint32_t r = 0; r < g.view.logicCount; ++r)
                if (g.view.logic[r].kind == static_cast<std::uint8_t>(LogicKind::TriggerOnce) && g.view.logic[r].mins[2] > 3000 &&
                    g.view.logic[r].mins[1] == fxToInt(lo[1]))
                    passed.push_back(static_cast<int>(r));
            const auto done = [&]
            {
                int n = 0;
                for (const int r : passed)
                    n += g.states[static_cast<std::size_t>(r)].dead;
                return n;
            };
            check(passed.size() == 4 && done() == 0, (crank + ": its four triggers").c_str());
            const LogicState &turned = g.states[static_cast<std::size_t>(wheel)];
            int frames = 0;
            for (; frames < 1500 && turned.phase < 65536; ++frames)
            {
                g.logic.useHeld.value = true;
                logicUse(g.logic, g.player, wheel, -1, kUseSet);
                g.logic.useHeld.value = false;
                g.frame();
            }
            ticks(g, 90);
            std::printf("  %s: round in %d s, %d of %zu triggers passed\n", crank.c_str(), frames / 30, done(), passed.size());
            check(turned.phase == 65536, (crank + ": all the way round, and stays").c_str());
            check(done() == 4, (crank + ": ... its box pushed through them all").c_str());
        }
        check(g.logic.missionEndMs < 0, "dampen: the last crank turned, its end is still to be watched");
        int seconds = 0;
        for (; seconds < 180 && g.logic.missionEndMs < 0; ++seconds)
        {
            g.player.health = 100;
            ticks(g, 30);
        }
        std::printf("  dy_dampen: over %d s after its last crank\n", seconds);
        check(g.logic.missionEndMs >= 0 && g.logic.missionWon, "dampen: ... and it is won");
    }

    /// The beams a laser is given: as many as its own way can have, whatever
    /// other mirrors the map has; and a mirror's own target.
    /// The weapons a mission gives of itself are held in memory on it, the
    /// others loaded if they are ever taken up.
    void testWeaponsOnMap()
    {
        auto given = [](const std::string &rest)
        {
            std::vector<Entity> entities;
            std::string error;
            check(parseEntities(make({"classname", "worldspawn"}) + rest, entities, error), "weapons: the list reads");
            return weaponsOnMap(entities);
        };
        using Models = std::set<std::string>;
        check(given("").empty(), "weapons: a bare map gives none");
        check(given(make({"classname", "weapon_python"}) + make({"classname", "weapon_satchel"})) ==
                  Models{"v_357", "v_satchel", "v_satchel_radio"},
              "weapons: what lies there, a satchel with its radio");
        check(given(make({"classname", "ammo_357"}) + make({"classname", "item_battery"})).empty(),
              "weapons: rounds alone bring none");
        check(given(make({"classname", "func_breakable", "spawnobject", "8"}) +
                    make({"classname", "func_breakable", "spawnobject", "9"})) == Models{"v_shotgun"},
              "weapons: what a crate holds, its rounds not");
        check(given(make({"classname", "game_player_equip", "weapon_9mmhandgun", "1", "weapon_crowbar", "1"})) ==
                  Models{"v_9mmhandgun", "v_crowbar"},
              "weapons: what the players begin with");
        check(given(make({"classname", "monster_barney"})) == Models{"v_9mmhandgun"}, "weapons: a guard's pistol");
        check(given(make({"classname", "monster_human_grunt", "weapons", "8"})) == Models{"v_shotgun"} &&
                  given(make({"classname", "monster_human_grunt", "weapons", "5"})) == Models{"v_9mmar"} &&
                  given(make({"classname", "monstermaker", "monstertype", "monster_human_grunt"})) == Models{"v_9mmar"},
              "weapons: a soldier's, one a maker makes too");
        check(given(make({"classname", "monstermaker", "monstertype", "monster_headcrab"})).empty(),
              "weapons: an animal leaves none");
        check(given(make({"classname", "weapon_displacer"})) == Models{"v_displacer"}, "weapons: the displacer");
        std::vector<Entity> slaves;
        std::string error;
        check(parseEntities(make({"classname", "worldspawn", "slavecoop", "1"}) + make({"classname", "weapon_python"}),
                            slaves, error) &&
                  weaponsOnMap(slaves).empty(),
              "weapons: none for alien slaves");
    }

    void testLaserBeams()
    {
        auto beams = [](const std::string &rest, std::vector<Entity> *all = nullptr)
        {
            std::vector<Entity> entities;
            std::string error;
            check(parseEntities(make({"classname", "worldspawn"}) + rest, entities, error), "beams: the list reads");
            standInEntities(entities);
            int count = 0;
            for (const Entity &one : entities)
                count += one.className() == "env_beam" ? 1 : 0;
            if (all != nullptr)
                *all = std::move(entities);
            return count;
        };
        const std::string laser = make({"classname", "env_mirroredlaser", "origin", "0 0 0", "angles", "0 0 0"});
        const std::string first = make({"classname", "env_lasermirror", "origin", "500 0 0", "angles", "0 90 0"});
        const std::string second = make({"classname", "env_lasermirror", "origin", "500 500 0", "angles", "0 180 0"});
        const std::string away = make({"classname", "env_lasermirror", "origin", "0 -500 0", "angles", "0 0 0"});
        check(beams(laser) == 1, "beams: one without a mirror");
        check(beams(laser + away + away) == 1, "beams: none for mirrors it can't come to");
        check(beams(laser + first + away) == 2, "beams: one more for a mirror");
        check(beams(laser + first + second + away) == 3, "beams: from mirror to mirror");
        // Behind the first, which may be off.
        const std::string behind = make({"classname", "env_lasermirror", "origin", "900 0 0", "angles", "0 90 0"});
        const std::string last = make({"classname", "env_lasermirror", "origin", "900 500 0", "angles", "0 90 0"});
        const std::string end = make({"classname", "env_lasermirror", "origin", "900 1000 0", "spawnflags", "1"});
        check(beams(laser + first + behind + last) == 3, "beams: the way past a mirror that is off");
        check(beams(laser + behind + last + end) == 3, "beams: no more from a last mirror");
        check(beams(make({"classname", "env_mirroredlaser", "origin", "0 0 0", "searchdistance", "300"}) + first) == 1,
              "beams: none for a mirror out of reach");
        // Two that face each other: round and round, to the most there may be.
        const std::string back = make({"classname", "env_lasermirror", "origin", "500 0 0", "angles", "0 180 0"}) +
                                 make({"classname", "env_lasermirror", "origin", "100 0 0", "angles", "0 0 0"});
        check(beams(laser + back) == decay::detail::kLaserSteps, "beams: a way that comes round again ends");
        check(beams(make({"classname", "env_mirroredlaser", "origin", "0 0 0", "maxstep", "3"}) + back) == 3,
              "beams: no more than the laser's own most");

        std::vector<Entity> all;
        beams(make({"classname", "env_lasermirror", "targetname", "a", "target", "kept"}) +
                  make({"classname", "env_lasermirror", "targetname", "b", "target", "old", "activated_target", "new"}),
              &all);
        for (const Entity &one : all)
        {
            if (one.value("targetname") == "a")
                check(one.value("target") == "kept", "beams: a mirror keeps its target");
            if (one.value("targetname") == "b")
                check(one.value("target") == "new", "beams: ... unless it has one for the laser");
        }
    }

    /// The laser of dy_lasers: where its beams go from mirror to mirror, in
    /// each colour, and the puzzle they solve.
    void testLasers(const std::string &decay)
    {
        Game g;
        std::string error;
        Globals globals;
        if (g.bsp.load(decay + "/maps/dy_lasers.bsp", error))
            finish(g, &globals, decay.c_str());
        if (activeEdition == kEditionPs2)
        {
            // (The disc's are beams of the map's own, each shown by itself.
            // test_missions solves them.)
            check(g.ok && named(g, "resynclasers", LogicKind::MirroredLaser) < 0, "lasers: the disc's map cooks, with no such laser");
            return;
        }
        const int laser = g.ok ? named(g, "resynclasers", LogicKind::MirroredLaser) : -1;
        check(laser >= 0, "lasers: the laser is there");
        if (laser < 0)
            return;
        ticks(g, 90);
        auto way = [&]
        {
            std::string text;
            const LogicRecord &r = g.view.logic[laser];
            for (int n = 0; n < r.auxCount; ++n)
            {
                const int i = g.logic.aux[r.firstAux + n].target;
                if (g.view.logic[i].kind != static_cast<std::uint8_t>(LogicKind::Beam) || !g.states[i].running)
                    continue;
                fx from[3], to[3];
                beamEnds(g.logic, i, from, to);
                if (text.empty())
                    text = std::to_string(fxToInt(from[0])) + "," + std::to_string(fxToInt(from[1]));
                text += " " + std::to_string(fxToInt(to[0])) + "," + std::to_string(fxToInt(to[1]));
            }
            return text;
        };
        auto is = [&](const char *wanted, const char *what)
        {
            const std::string now = way();
            if (now != wanted)
                std::printf("    the laser goes %s\n", now.c_str());
            check(now == wanted, what);
        };
        // (By name, as the buttons do once the power is on.)
        auto press = [&](const char *name)
        {
            const std::uint32_t hash = nameHash(name);
            std::uint16_t id = 0;
            for (std::uint32_t n = 1; n < g.view.nameCount; ++n)
                id = g.view.nameHashes[n] == hash ? static_cast<std::uint16_t>(n) : id;
            check(id != 0, (std::string("lasers: ") + name + " is there").c_str());
            logicFire(g.logic, g.player, id, -1, kUseToggle, 0);
            ticks(g, 60);
        };
        auto colour = [&]
        {
            for (std::uint32_t i = 0; i < g.view.logicCount; ++i)
            {
                if (g.view.logic[i].kind == static_cast<std::uint8_t>(LogicKind::Beam) && (g.view.logic[i].maxs[1] & kBeamMarked))
                    return static_cast<int>(effectColour(g.logic, g.view.logic[i]));
            }
            return -1;
        };
        auto lit = [&](const char *name) // (a colour's own light, which its target sets off)
        {
            const int i = named(g, name, LogicKind::Beam);
            return i >= 0 && g.states[i].running;
        };
        auto global = [&](const char *name) { return globals.get(nameHash(name)); };
        const int white = 25 | 25 << 5 | 25 << 10;
        is("1376,-244 802,-238 798,14 611,16 610,342 610,1012", "lasers: from mirror to mirror, white");
        check(colour() == white, "lasers: white to begin with");
        press("yellowlaser");
        check(colour() == (31 | 31 << 10), "lasers: without yellow, purple");
        is("1376,-244 802,-238 798,14 611,16 610,342 610,1012", "lasers: ... the same way");
        check(!lit("purple_active"), "lasers: ... which is not where it is wanted");
        press("mirror01_mm");
        is("1376,-244 48,-240", "lasers: without its first mirror, straight on");
        check(lit("purple_active") && !lit("green_active") && !lit("orange_active"), "lasers: purple is where it is wanted");
        press("mirror01_mm");
        is("1376,-244 802,-238 798,14 611,16 610,342 610,1012", "lasers: the mirror back, round again");
        press("yellowlaser");
        press("redlaser");
        check(colour() == 31 << 5, "lasers: without red, green");
        press("mirror03_mm");
        is("1376,-244 802,-238 798,14 -24,16", "lasers: without its third, to the green one");
        check(lit("green_active") && !lit("orange_active"), "lasers: green is where it is wanted");
        press("mirror03_mm");
        press("redlaser");
        press("bluelaser");
        press("mirror02_mm");
        is("1376,-244 802,-238 798,292", "lasers: without its second, to the orange one");
        check(lit("orange_active"), "lasers: orange is where it is wanted");
        check(global("laser_puzzle_complete") != kGlobalOn, "lasers: not solved by three");
        press("mirror02_mm");
        press("bluelaser");
        check(colour() == white, "lasers: white again");
        ticks(g, 120);
        check(global("laser_puzzle_complete") == kGlobalOn, "lasers: solved by the fourth");

        // The machine that zaps a slave, on and off.
        const int collar = named(g, "collar_zap", LogicKind::SlaveCollar);
        check(collar >= 0, "lasers: the collar's machine is there");
        if (collar < 0)
            return;
        const int first = g.logic.aux[g.view.logic[collar].firstAux].target;
        std::printf("  the collar: %s\n", g.states[collar].running ? "on" : "off");
        const bool on = g.states[collar].running;
        check(g.states[first].running == on, "lasers: its beams are there while it is on");
        fx from[3], to[3];
        if (!on)
            use(g, collar);
        ticks(g, 2);
        beamEnds(g.logic, first, from, to);
        std::printf("  from %d,%d,%d to %d,%d,%d\n", fxToInt(from[0]), fxToInt(from[1]), fxToInt(from[2]), fxToInt(to[0]),
                    fxToInt(to[1]), fxToInt(to[2]));
        check(g.states[first].running && fxToInt(from[2]) == -48 && fxToInt(to[2]) == -70 && to[0] < from[0], "lasers: to the wall it faces");
        use(g, collar);
        ticks(g, 2);
        check(!g.states[first].running, "lasers: none when it is off");
    }

    void testFubar(const std::string &decay)
    {
        Game g;
        std::string error;
        Globals globals;
        if (g.bsp.load(decay + "/maps/dy_fubar.bsp", error))
            finish(g, &globals, decay.c_str());
        check(g.ok, "fubar: cooks");
        if (!g.ok)
            return;
        auto actorOfKind = [&](ActorKind kind)
        {
            for (int i = 0; i < g.actors.count; ++i)
            {
                if (g.actors.states[i].active && g.actors.states[i].kind == static_cast<std::uint8_t>(kind))
                    return i;
            }
            return -1;
        };
        const int emitter = actorOfKind(ActorKind::FocusEmitter), flyer = actorOfKind(ActorKind::Apache);
        check(emitter >= 0 && flyer >= 0, "fubar: the emitter and the flyer are there");
        if (emitter < 0 || flyer < 0)
            return;
        ActorState &lens = g.actors.states[emitter], &craft = g.actors.states[flyer];
        check(alienFlyer(craft) && actorClass(craft) == kClassAlienMonster, "fubar: the flyer is one");
        auto fire = [&](const char *name)
        {
            const std::uint32_t hash = nameHash(name);
            std::uint16_t id = 0;
            for (std::uint32_t n = 1; n < g.view.nameCount; ++n)
                id = g.view.nameHashes[n] == hash ? static_cast<std::uint16_t>(n) : id;
            check(id != 0, (std::string("fubar: ") + name + " is there").c_str());
            logicFire(g.logic, g.player, id, -1, kUseToggle, 0);
        };
        const int light = named(g, "__emitter_beam", LogicKind::Beam);
        check(light >= 0, "fubar: the emitter's beam is there");
        if (light < 0)
            return;
        Cheats cheats;
        cheats.god = true;
        g.player.cheats = &cheats;
        ticks(g, 30);
        const fx post[3] = {craft.pos[0], craft.pos[1], craft.pos[2]};
        fire("openemitter");
        ticks(g, 30 * 8);
        check(!g.states[light].running, "fubar: the emitter takes its time");
        ticks(g, 30 * 5);
        check(g.states[light].running, "fubar: open, its beam is on");
        fx from[3], to[3];
        auto ends = [&](int beam, const char *what)
        {
            beamEnds(g.logic, beam, from, to);
            std::printf("  %s: %d,%d,%d to %d,%d,%d\n", what, fxToInt(from[0]), fxToInt(from[1]), fxToInt(from[2]), fxToInt(to[0]),
                        fxToInt(to[1]), fxToInt(to[2]));
        };
        ends(light, "its beam");
        for (const char *name : {"emittertarget1", "emittertarget2", "emittertarget3", "emittertarget_special"})
        {
            fire(name);
            ticks(g, 4);
            std::printf("  %s: %d round, %d down; ", name, (lens.aimYaw & 0xFFFF) * 360 / 65536,
                        static_cast<int>(static_cast<std::int16_t>(lens.aimPitch)) * 360 / 65536);
            ends(light, "its beam");
        }
        check(craft.pos[0] == post[0] && craft.pos[1] == post[1] && craft.pos[2] == post[2], "fubar: the flyer waits");
        int beam = -1;
        for (std::uint32_t i = 0; i < g.view.logicCount && beam < 0; ++i)
        {
            const LogicRecord &r = g.view.logic[i];
            if (r.kind == static_cast<std::uint8_t>(LogicKind::Beam) && (r.maxs[1] & kBeamCarried) && static_cast<int>(i) != light)
                beam = static_cast<int>(i);
        }
        check(beam >= 0, "fubar: the flyer's beams are there");
        if (beam < 0)
            return;
        fire("aflyer");
        int lit = 0, struck = 0, was = lens.health, corner = -2;
        const AiMonster *m = aiFind(g.actors, flyer);
        for (int n = 0; n < 30 * 600 && lens.health > 0; ++n)
        {
            ticks(g, 1);
            if (g.states[beam].running && lit++ == 0)
                ends(beam, "the flyer's beam");
            if (!g.states[beam].running && lit > 0)
                std::printf("  lit for %d ms\n", lit * 33), lit = 0;
            if (m->other != corner)
            {
                corner = m->other;
                if (std::getenv("HLDS_FLYER"))
                    std::printf("  %6d ms: %d,%d,%d on to corner %d, %d a second\n", n * 33, fxToInt(craft.pos[0]),
                                fxToInt(craft.pos[1]), fxToInt(craft.pos[2]), corner, fxToInt(fxLength(craft.velocity)));
            }
            if (lens.health != was)
            {
                ++struck;
                std::printf("  struck at %d ms: %d left\n", n * 33, lens.health);
                was = lens.health;
            }
        }
        check(struck == 4 && lens.health <= 0, "fubar: four strikes, and the emitter is broken");
        ticks(g, 30);
        check(!g.states[light].running || g.states[light].dead, "fubar: its beam is out");
        const ModelView *model = actorModel(g.actors, lens);
        check(model != nullptr && lens.clip == model->findClip(nameHash("death")), "fubar: it comes down");

        // And the flyer: a blast hurts it twice, a pistol not at all.
        const int whole = craft.health;
        monsterHurt(g.logic, flyer, 12, true, kHitBody);
        check(whole == 1500 && craft.health == whole, "fubar: a pistol does nothing to it");
        monsterHurt(g.logic, flyer, 100, false, kHitBody, kDmgBlast);
        check(craft.health == whole - 200, "fubar: a blast counts twice");
        const int won = named(g, "previctory_mm", LogicKind::MultiManager);
        for (int n = 0; n < 20 && craft.ai < kAiDying; ++n)
            monsterHurt(g.logic, flyer, 100, false, kHitBody, kDmgBlast);
        check(craft.ai == kAiDying, "fubar: enough of them, and it dies");
        ticks(g, 30 * 2);
        monsterHurt(g.logic, flyer, 100, false, kHitBody, kDmgBlast);
        check(craft.active, "fubar: ... coming down, whatever else hits it");
        check(won >= 0 && g.states[won].running, "fubar: ... which is the victory");
        ticks(g, 30);
        check(!craft.active, "fubar: and gone");
    }

    /// The game's own maps, whose every warp has its monster's place.
    void testWithTheGame(const std::string &decay)
    {
        for (const char *name : {"dy_accident1", "dy_accident2", "dy_hazard", "dy_uplink", "dy_dampen", "dy_dorms", "dy_signal", "dy_focus", "dy_lasers", "dy_fubar", "dy_outro"})
        {
            Game g;
            std::string error;
            if (!g.bsp.load(decay + "/maps/" + name + ".bsp", error))
            {
                check(false, (std::string(name) + " loads").c_str());
                continue;
            }
            Globals globals;
            finish(g, &globals, decay.c_str());
            check(g.ok, (std::string(name) + " cooks").c_str());
            if (!g.ok)
                continue;
            // (Its picture in the lobby: not of the black room some begin in.)
            bool spawn = false;
            const EntityRecord *shown = netIntermissionPoint(g.view, 0, spawn);
            // (The disc's begin in the map, all of them.)
            const bool waits = activeEdition != kEditionPs2 && (std::strcmp(name, "dy_lasers") == 0 || std::strcmp(name, "dy_fubar") == 0 ||
                                                                std::strcmp(name, "dy_outro") == 0);
            check(shown != nullptr && spawn == !waits, (std::string(name) + " is shown from inside the map").c_str());
            int warps = 0, empty = 0;
            for (std::uint32_t i = 0; i < g.view.logicCount; ++i)
            {
                const LogicRecord &r = g.view.logic[i];
                if (r.kind != static_cast<std::uint8_t>(LogicKind::Maker))
                    continue;
                ++warps;
                empty += r.extra[1] == 0 ? 1 : 0;
            }
            std::printf("  %s: %u records, %u actors, %d makers (%d with nobody)\n", name,
                        static_cast<unsigned>(g.view.logicCount), static_cast<unsigned>(g.view.actorCount), warps, empty);
            check(empty == 0, (std::string(name) + ": every maker has whom to make").c_str());
            // (What the map's monsters are to set off, someone does.)
            const std::string &text = g.bsp.entities;
            const std::string word = "\"TriggerTarget\" \"";
            for (std::size_t at = text.find(word); at != std::string::npos; at = text.find(word, at + 1))
            {
                const std::size_t from = at + word.size();
                const std::string target = text.substr(from, text.find('"', from) - from);
                bool set = false;
                for (std::uint32_t i = 0; i < g.view.actorCount && !set; ++i)
                {
                    const std::uint32_t fires = g.view.actors[i].target;
                    set = fires != 0 && fires < g.view.nameCount && g.view.nameHashes[fires] == nameHash(target.c_str());
                }
                check(set, (std::string(name) + ": a monster sets off " + target).c_str());
            }
            // (A console sent the game is given the track with the map.)
            int track = 0, others = 0;
            for (std::uint32_t i = 0; i < g.view.logicCount; ++i)
            {
                const LogicRecord &r = g.view.logic[i];
                if (r.kind != static_cast<std::uint8_t>(LogicKind::Music) || r.extra[0] < 2)
                    continue;
                others += track != 0 && track != static_cast<int>(r.extra[0]) ? 1 : 0;
                track = static_cast<int>(r.extra[0]);
            }
            check(others == 0 && track == decay::missionTrack(name), (std::string(name) + ": the track it plays is the one known").c_str());
            // (The last map ends the game instead: test_coop's testOutro.)
            check(g.recordOfKind(LogicKind::MissionEnd) >= 0 || std::strcmp(name, "dy_outro") == 0,
                  (std::string(name) + ": its mission ends").c_str());
            for (int i = 0; i < 300; ++i)
                g.frame();
            check(g.player.health > 0 && g.logic.missionEndMs < 0, (std::string(name) + ": ten seconds in, all is well").c_str());
        }
    }

    /// The dormitories' displacer: its wait, its ball, what each costs.
    void testDorms(const std::string &decay)
    {
        Game g;
        std::string error;
        Globals globals;
        if (g.bsp.load(decay + "/maps/dy_dorms.bsp", error))
            finish(g, &globals, decay.c_str());
        check(g.ok, "dorms: cooks");
        if (!g.ok)
            return;
        Arsenal carried;
        Cheats cheats;
        cheats.god = true;
        g.player.arsenal = &carried;
        g.player.cheats = &cheats;
        ticks(g, 30);
        int one = -1, room = -1;
        for (int i = 0; i < g.actors.count; ++i)
        {
            const ActorState &actor = g.actors.states[i];
            if (!actor.active)
                continue;
            if (actor.kind == static_cast<std::uint8_t>(ActorKind::Item) && (actor.item & 0xFF) == static_cast<std::uint32_t>(ItemKind::Displacer) && one < 0)
                one = i;
            const fx beside[3] = {actor.pos[0] + fxFromInt(120), actor.pos[1], actor.pos[2] + kStandingFeet + fxFromInt(2)};
            const fx middle[3] = {actor.pos[0], actor.pos[1], beside[2]};
            if (room < 0 && fights(actor.kind) && isFlesh(actor.kind) && !isTurret(actor.kind) && actor.ai < kAiDying && positionFree(g.move, false, beside) &&
                traceShot(*g.logic.world, beside, middle).fraction >= kFractionOne)
                room = i;
        }
        if (activeEdition == kEditionPs2)
        {
            check(one < 0, "dorms: the disc has no displacer in it");
            return;
        }
        check(one >= 0 && room >= 0, "dorms: a displacer, and someone to turn it on");
        if (one < 0 || room < 0)
            return;
        const fx *lies = g.actors.states[one].pos;
        g.player.origin[0] = lies[0];
        g.player.origin[1] = lies[1];
        g.player.origin[2] = lies[2] + kStandingFeet + fxFromInt(1);
        ticks(g, 2);
        check(hasWeapon(g.player, kWeaponDisplacer) && carried.uranium >= 60, "dorms: it comes with sixty");
        carried.uranium = 40;
        g.player.inv.current = kWeaponDisplacer;
        ActorState &target = g.actors.states[room];
        const fx stand[3] = {target.pos[0], target.pos[1], target.pos[2]};
        target.health = 2000;
        std::printf("  dorms: it is turned on a %d, at %d %d %d\n", target.kind, fxToInt(stand[0]), fxToInt(stand[1]), fxToInt(stand[2]));
        WeaponState state;
        int shotAt = -1, landedAt = -1, second = -1;
        auto frame = [&](bool attack)
        {
            for (int k = 0; k < 3; ++k)
                target.pos[k] = stand[k];
            g.player.origin[0] = stand[0] + fxFromInt(120);
            g.player.origin[1] = stand[1];
            g.player.origin[2] = stand[2] + kStandingFeet + fxFromInt(2);
            const fx eye[3] = {g.player.origin[0], g.player.origin[1], stand[2] + fxFromInt(16)};
            const fx forward[3] = {-kFxOne, 0, 0}, right[3] = {0, kFxOne, 0}, up[3] = {0, 0, kFxOne};
            const std::uint32_t did = weaponsTick(g.logic, g.player, state, eye, forward, right, up, attack, false, 33, false); // (at its middle)
            ticks(g, 1);
            return did;
        };
        for (int f = 0; f < 40; ++f)
            frame(false); // (drawn)
        for (int f = 0; f < 120; ++f)
        {
            if (frame(true) & kWeaponFired)
                (shotAt < 0 ? shotAt : second) = f;
            if (landedAt < 0 && target.health < 2000)
                landedAt = f;
        }
        std::printf("  dorms: the ball away after %d ms, again %d ms on; %d lost at %d ms; %d uranium left\n", shotAt * 33, (second - shotAt) * 33,
                    2000 - target.health, landedAt * 33, carried.uranium);
        check(shotAt >= 32 && shotAt <= 36, "dorms: it winds up over a second");
        check(second > shotAt && carried.uranium == 0, "dorms: twenty a ball");
        check(landedAt > shotAt + 5, "dorms: and its ball hurts, a moment after it lands");
        const int left = carried.uranium;
        for (int f = 0; f < 60; ++f)
            check(!(frame(true) & kWeaponFired), "dorms: nothing left, nothing fired");
        check(carried.uranium == left, "dorms: ... nor spent");
    }

} // namespace

int main()
{
    activeGame = kGameDecay;
    // (HLDS_DECAY_PART: one part of what is played on the game's maps.)
    const char *part = std::getenv("HLDS_DECAY_PART");
    auto wanted = [&](const char *name) { return part == nullptr || *part == '\0' || std::strcmp(part, name) == 0; };
    testBits();
    testRandom();
    testScanner();
    testChargers();
    testWheelEnd();
    testDoorTold();
    testTakesAway();
    testTurretEnds();
    testLiftFaces();
    testLongCart();
    testWarp();
    testMissionEnd();
    testStartsAndNames();
    testWeaponsOnMap();
    testLaserBeams();
    const char *valve = std::getenv("HLDS_VALVE_DIR");
    if (valve != nullptr && *valve != '\0')
    {
        const std::filesystem::path decay = gameBeside(valve, "decay");
        if (std::filesystem::exists(decay / "maps" / "dy_accident2.bsp"))
        {
            if (wanted("maps"))
                testWithTheGame(decay.string());
            if (wanted("units"))
                testUnits(decay.string());
            if (wanted("doctors"))
                testDoctors(decay.string());
            if (wanted("dampen"))
                testDampen(decay.string());
            if (wanted("lasers"))
                testLasers(decay.string());
            if (wanted("fubar"))
                testFubar(decay.string());
            if (wanted("dorms"))
                testDorms(decay.string());
        }
        else
            std::printf("  Decay is not installed beside %s: its maps not played\n", valve);
    }
    if (g_failures == 0)
        std::printf("test_decay: ok\n");
    return g_failures == 0 ? 0 : 1;
}
