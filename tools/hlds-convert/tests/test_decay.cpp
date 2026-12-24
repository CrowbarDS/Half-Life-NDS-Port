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

#include "TestBspBuilder.hpp"
#include "TestGame.hpp"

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

    void testWarp()
    {
        // A warp by name, whose place is another entity's; and one that
        // lets in a single slave and is done.
        BoxRoom room;
        room.extraEntities =
            make({"classname", "env_warpball", "targetname", "warp", "origin", "-60 -60 40", "monstertype", "monster_alien_slave",
                  "monstercount", "-1", "maxlivechildren", "1", "spawnflags", "4", "warp_target", "place", "target", "came"}) +
            make({"classname", "env_warpball", "targetname", "single", "origin", "-60 60 40", "monstertype", "monster_alien_slave",
                  "monstercount", "-1", "maxlivechildren", "1", "spawnflags", "1", "target", "came1"}) +
            make({"classname", "path_corner", "targetname", "place", "origin", "60 60 40", "angles", "0 90 0"}) +
            make({"classname", "effect_warpball", "targetname", "ball", "origin", "60 -60 40", "target", "after"}) +
            counter("came") + counter("came1") + counter("after");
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
        ticks(*g, 200);
        check(g->actorStates[first].active && counted(*g, "came") == 1, "warps: one each use");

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
                                   "message", "SHE IS DEAD", "duration", "8"});
        Globals globals;
        auto g = cook(room, {}, &globals);
        const int won = g->ok ? g->recordOfKind(LogicKind::MissionEnd) : -1;
        const int lost = g->ok ? named(*g, "decay_player1_dead", LogicKind::MissionEnd) : -1;
        check(won >= 0 && lost >= 0 && won != lost, "end: both cooked");
        if (won < 0 || lost < 0 || won == lost)
            return;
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
    }

    /// The game's own maps, whose every warp has its monster's place.
    void testWithTheGame(const std::string &decay)
    {
        for (const char *name : {"dy_accident2", "dy_hazard", "dy_lasers"})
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
            check(g.recordOfKind(LogicKind::MissionEnd) >= 0, (std::string(name) + ": its mission ends").c_str());
            for (int i = 0; i < 300; ++i)
                g.frame();
            check(g.player.health > 0 && g.logic.missionEndMs < 0, (std::string(name) + ": ten seconds in, all is well").c_str());
        }
    }
} // namespace

int main()
{
    activeGame = kGameDecay;
    testBits();
    testRandom();
    testScanner();
    testChargers();
    testWarp();
    testMissionEnd();
    testStartsAndNames();
    const char *valve = std::getenv("HLDS_VALVE_DIR");
    if (valve != nullptr && *valve != '\0')
    {
        const std::filesystem::path decay = std::filesystem::path(valve).parent_path() / "decay";
        if (std::filesystem::exists(decay / "maps" / "dy_accident2.bsp"))
        {
            testWithTheGame(decay.string());
            testDampen(decay.string());
        }
        else
            std::printf("  Decay is not installed beside %s: its maps not played\n", valve);
    }
    if (g_failures == 0)
        std::printf("test_decay: ok\n");
    return g_failures == 0 ? 0 : 1;
}
