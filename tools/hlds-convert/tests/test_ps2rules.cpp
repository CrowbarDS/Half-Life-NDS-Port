// What the PlayStation 2 version's Half-Life maps have of their own
// (shared/HlPs2.hpp, HlUnits.hpp; EntityCook.cpp's ps2Entities), each on a
// made-up room: an eye scanner, which that version works its own way; the
// hologram that counts the shots it takes; a trigger by chance; a warp ball.

#include <cstdio>
#include <memory>
#include <string>
#include <vector>

#include "TestBspBuilder.hpp"
#include "TestGame.hpp"

using namespace hlds;
using namespace hldata;
using namespace hldstest;

namespace
{
    std::string make(std::initializer_list<const char *> list)
    {
        std::string text = "{\n";
        for (auto it = list.begin(); it != list.end(); it += 2)
            text += std::string("\"") + it[0] + "\" \"" + it[1] + "\"\n";
        return text + "}\n";
    }
    std::string counter(const char *name) { return make({"classname", "trigger_counter", "targetname", name, "count", "1000"}); }

    std::unique_ptr<Game> cook(const std::string &entities, std::vector<std::string> models = {})
    {
        BoxRoom room;
        room.extraEntities = entities;
        auto g = std::make_unique<Game>();
        g->pretendModels = std::move(models);
        std::string error;
        g->ok = g->bsp.parse(buildBoxRoom(room), error);
        if (g->ok)
            finish(*g, nullptr);
        check(g->ok, "the room cooks");
        return g;
    }

    int named(const Game &g, const char *name, LogicKind kind)
    {
        const std::uint32_t hash = nameHash(name);
        for (std::uint32_t i = 0; i < g.view.logicCount; ++i)
        {
            const LogicRecord &r = g.view.logic[i];
            if (r.kind == static_cast<std::uint8_t>(kind) && r.name != 0 && r.name < g.view.nameCount && g.view.nameHashes[r.name] == hash)
                return static_cast<int>(i);
        }
        return -1;
    }
    int counted(const Game &g, const char *name)
    {
        const int i = named(g, name, LogicKind::Counter);
        return i >= 0 ? g.states[static_cast<std::size_t>(i)].phase : -1;
    }
    void ticks(Game &g, int n)
    {
        for (int i = 0; i < n; ++i)
            g.frame();
    }
    void use(Game &g, int record) { logicUse(g.logic, g.player, record, -1, kUseToggle); }

    void testScanner()
    {
        // (1: shut to the player, and open to whoever the map sends to it.)
        auto g = cook(make({"classname", "item_eyescanner", "origin", "100 0 60", "targetname", "eye", "spawnflags", "1", "reset_delay", "2.5",
                            "unlocked_target", "open", "locked_target", "shut"}) +
                      make({"classname", "trigger_relay", "targetname", "guard", "target", "eye", "triggerstate", "2"}) + counter("open") +
                      counter("shut") +
                      make({"classname", "item_eyescanner", "origin", "-100 0 60", "targetname", "free", "unlocked_target", "way"}) + counter("way"));
        const int eye = named(*g, "eye", LogicKind::EyeScanner), free = named(*g, "free", LogicKind::EyeScanner);
        check(eye >= 0 && free >= 0, "scanner: cooked to its kind");
        if (eye < 0 || free < 0)
            return;
        use(*g, free);
        check(counted(*g, "way") == 1, "scanner: fires as it is used, the map's own to wait");
        use(*g, eye);
        check(counted(*g, "shut") == 1 && counted(*g, "open") == 0, "scanner: a locked one refuses the player");
        use(*g, eye);
        check(counted(*g, "shut") == 1, "scanner: ... once, while it looks");
        ticks(*g, 120);
        use(*g, eye);
        check(counted(*g, "shut") == 2, "scanner: ... and again when it has shut");
        ticks(*g, 120);
        use(*g, named(*g, "guard", LogicKind::TriggerRelay));
        check(counted(*g, "open") == 1 && counted(*g, "shut") == 2, "scanner: whoever the map sends is let through");
    }

    void testHits()
    {
        auto g = cook(make({"classname", "monster_generic", "origin", "0 64 0", "targetname", "holo", "model", "models/holo.mdl", "health", "10000",
                            "trigger_hits", "3", "target_trigger", "done", "no_target_trigger", "missed"}) +
                          make({"classname", "trigger_resetgeneric", "targetname", "again", "target", "holo"}) + counter("done") + counter("missed"),
                      {"holo"});
        const int again = named(*g, "again", LogicKind::HitCounter);
        check(again >= 0, "hits: cooked to its kind, by the name of what has it start over");
        if (again < 0)
            return;
        const int who = static_cast<int>(g->logic.records[again].extra[2]) - 1;
        check(who >= 0 && who < g->actors.count, "hits: ... with its figure");
        if (who < 0 || who >= g->actors.count)
            return;
        ticks(*g, 5);
        const auto shoot = [&]
        {
            monsterHurt(g->logic, who, 50, true, kHitBody);
            ticks(*g, 1);
        };
        shoot(), shoot();
        check(counted(*g, "done") == 0, "hits: too few");
        shoot();
        check(counted(*g, "done") == 1, "hits: the last that is asked for");
        for (int i = 0; i < 400; ++i)
            shoot();
        check(counted(*g, "done") == 1 && g->actorStates[static_cast<std::size_t>(who)].active &&
                  g->actorStates[static_cast<std::size_t>(who)].ai < kAiDying,
              "hits: ... once, and it does not die of them");
        use(*g, again);
        shoot(), shoot(), shoot();
        check(counted(*g, "done") == 2, "hits: started over, they count again");
    }

    /// A multisource of flag 2: whatever it targets, each time it is used,
    /// if its state is on; any other keeps its inputs.
    void testSource()
    {
        auto g = cook(make({"classname", "env_global", "targetname", "ready", "globalstate", "there", "triggermode", "1"}) +
                      make({"classname", "trigger_relay", "targetname", "ask", "target", "test"}) +
                      make({"classname", "multisource", "targetname", "test", "globalstate", "there", "spawnflags", "2", "target", "yes"}) +
                      make({"classname", "trigger_relay", "targetname", "flip", "target", "keeps"}) +
                      make({"classname", "multisource", "targetname", "keeps", "target", "on"}) + counter("yes") + counter("on"));
        const int ask = named(*g, "ask", LogicKind::TriggerRelay), flip = named(*g, "flip", LogicKind::TriggerRelay);
        Globals states;
        g->logic.globals = &states;
        const auto fire = [&](int what)
        {
            use(*g, what);
            ticks(*g, 2);
        };
        fire(ask);
        check(counted(*g, "yes") == 0, "source: not while its state is off");
        fire(named(*g, "ready", LogicKind::EnvGlobal));
        fire(ask), fire(ask), fire(ask);
        check(counted(*g, "yes") == 3, "source: every time once it is on");
        fire(flip), fire(flip), fire(flip);
        check(counted(*g, "on") == 2, "source: without the flag, on and off by turns");
    }

    void testOthers()
    {
        auto g = cook(make({"classname", "trigger_random", "targetname", "any", "target", "pick", "randomrange", "2"}) + counter("pick0") +
                      counter("pick1") +
                      make({"classname", "env_warpball", "origin", "-60 -60 40", "targetname", "ball", "target", "came", "monstertype",
                            "monster_alien_slave", "spawnflags", "1"}) +
                      counter("came"),
                      {"islave"});
        const int any = named(*g, "any", LogicKind::TriggerRandom), ball = named(*g, "ball", LogicKind::Maker);
        check(any >= 0 && ball >= 0, "others: cooked to their kinds");
        if (any < 0 || ball < 0)
            return;
        for (int i = 0; i < 40; ++i)
            use(*g, any);
        check(counted(*g, "pick0") + counted(*g, "pick1") == 40, "random: one of its names each time");
        use(*g, ball);
        ticks(*g, 3);
        check(counted(*g, "came") == 1, "warp ball: what comes out of it fires its target");
    }

    // Decay's last mission: what the disc's map leaves to its program, and
    // what a map that says it itself keeps.
    void testFinale(const char *own)
    {
        const auto corner = [&](const char *name, const char *at, const char *next, const char *message, const char *speed)
        {
            return make({"classname", "path_corner", "targetname", name, "origin", at, "target", next, message[0] ? "message" : "_", message,
                         speed[0] ? "speed" : "_", speed, own[0] ? "spawnflags" : "_", own});
        };
        auto g = cook(make({"classname", "monster_alienflyer", "origin", "0 0 100", "targetname", "craft", "target", "way1"}) +
                          make({"classname", "env_warpball", "origin", "-60 -60 40", "targetname", "ball", "monstertype", "monster_alien_slave"}) +
                          corner("way1", "10 0 100", "way2", "sound", "400") + corner("way2", "20 0 100", "way3", "ball", "400") +
                          corner("way3", "30 0 100", "way4", "sound", "") + corner("way4", "40 0 100", "way1", "", "") +
                          make({"classname", "item_focusemitter", "origin", "60 0 40", "targetname", "lens"}) +
                          make({"classname", "info_target", "origin", "-20 0 48", "targetname", "lastarget_white"}) + counter("sound"),
                      {"flyer", "focus_emitter", "islave"});
        int seen = 0;
        for (int c = 0; c < g->logic.cornerCount; ++c)
        {
            const PathCorner &at = g->logic.corners[c];
            const int which = fxToInt(at.pos[0]) / 10;
            const int does = at.flags & (kCornerLaser | kCornerAttack);
            const int wanted = own[0] ? 0 : which == 2 ? kCornerLaser : which == 3 ? kCornerLaser | kCornerAttack : 0;
            check(does == wanted, own[0] ? "finale: a map's own flags are kept" : "finale: the flyer lights its beams and strikes where it should");
            ++seen;
        }
        check(seen == 4, "finale: its way is cooked");
        const int beam = named(*g, "__emitter_beam", LogicKind::Beam);
        check(beam >= 0, "finale: the emitter's beam is there");
        if (beam < 0)
            return;
        fx from[3], to[3];
        beamEnds(g->logic, beam, from, to);
        check(from[0] == fxFromInt(-20) && from[2] == fxFromInt(48), "finale: it comes from the map's target");
    }

    // A helicopter and a sprite on their paths, which the disc lays with
    // path_corners.
    void testTrains()
    {
        auto g = cook(make({"classname", "monster_modeltrain", "origin", "0 0 100", "targetname", "copter", "target", "air1", "model",
                            "models/apache2.mdl", "speed", "300"}) +
                          make({"classname", "path_corner", "targetname", "air1", "origin", "0 40 100", "target", "air2", "message", "in"}) +
                          make({"classname", "path_corner", "targetname", "air2", "origin", "0 -40 100", "target", "air1", "message", "out",
                                "spawnflags", "2"}) +
                          counter("in") + counter("out") +
                          make({"classname", "monster_modeltrain", "origin", "50 0 60", "targetname", "glow", "target", "way1", "model",
                                "sprites/tele1.spr", "speed", "100"}) +
                          make({"classname", "path_corner", "targetname", "way1", "origin", "50 0 60", "target", "way2"}) +
                          make({"classname", "path_corner", "targetname", "way2", "origin", "50 40 60"}),
                      {"apache2"});
        const int copter = named(*g, "copter", LogicKind::ModelTrain);
        check(copter >= 0 && named(*g, "glow", LogicKind::SpriteTrain) >= 0, "trains: both are cooked to their kinds");
        if (copter < 0)
            return;
        ticks(*g, 3);
        use(*g, copter);
        ticks(*g, 30);
        check(counted(*g, "out") >= 1, "trains: used, it flies to the end of its path");
    }
} // namespace

int main()
{
    activeGame = kGameHalfLife;
    activeEdition = kEditionPs2;
    testScanner();
    testHits();
    testSource();
    testOthers();
    activeGame = kGameDecay;
    testFinale("");
    testFinale("2");
    testTrains();
    activeGame = kGameHalfLife;
    // (The PC's maps have none of it, and no name of theirs is taken for it.)
    activeEdition = kEditionPc;
    const auto g = cook(make({"classname", "monster_generic", "origin", "0 64 0", "targetname", "holo", "model", "models/holo.mdl", "target_trigger", "done"}) +
                            counter("done"),
                        {"holo"});
    bool any = false;
    for (std::uint32_t i = 0; i < g->view.logicCount; ++i)
        any |= g->view.logic[i].kind == static_cast<std::uint8_t>(LogicKind::HitCounter);
    check(!any, "the PC's edition has no such record");
    if (g_failures == 0)
        std::printf("test_ps2rules: ok\n");
    return g_failures == 0 ? 0 : 1;
}
