// Level version 39's entities: trigger_counter, trigger_changetarget,
// player_weaponstrip, player_loadsaved, trigger_endsection,
// trigger_monsterjump, trigger_camera, speaker, func_guntarget, button_target,
// env_blood, cycler_sprite; the three items; and the plants of Xen
// (HlXen.hpp).
//
// Each on a synthetic room, as the converter cooks it and the DS runs it (the
// speaker's lines from a game's folder made up here);
// and with HLDS_VALVE_DIR, on the game's own maps: c4a1's lights hide from
// the player and switch their light off, c4a2's trees strike, t0a0b's
// targets ride, c2a3e's camera looks.

#include <cmath>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <set>
#include <memory>
#include <string>

#include "HlSaveState.hpp"
#include "TestBspBuilder.hpp"
#include "TestGame.hpp"
#include "hlds/SpriteCook.hpp"
#include "hlds/TextureCook.hpp"
#include "hlds/UiCook.hpp"
#include "hlds/PakFile.hpp"

using namespace hlds;
using namespace hldata;
using namespace hldstest;

namespace
{
    std::string entity(const std::string &keys) { return "{\n" + keys + "}\n"; }

    BrushBox volume(const char *cls, float x0, float y0, float z0, float x1, float y1, float z1, std::string keys)
    {
        BrushBox box;
        box.className = cls;
        box.mins[0] = x0, box.mins[1] = y0, box.mins[2] = z0;
        box.maxs[0] = x1, box.maxs[1] = y1, box.maxs[2] = z1;
        box.keys = std::move(keys);
        return box;
    }

    std::unique_ptr<Game> cook(BoxRoom &room, const char *valve = nullptr)
    {
        auto g = std::make_unique<Game>();
        std::string error;
        g->ok = g->bsp.parse(buildBoxRoom(room), error);
        if (g->ok)
            finish(*g, nullptr, valve);
        return g;
    }

    std::unique_ptr<Game> map(const char *valve, const char *name)
    {
        auto g = std::make_unique<Game>();
        std::string error;
        if (!g->bsp.load(std::string(valve) + "/maps/" + name + ".bsp", error))
        {
            check(false, (std::string(valve) + "/maps/" + name + ".bsp loads").c_str());
            return g;
        }
        finish(*g, nullptr, valve);
        return g;
    }

    /// The record named `name`, of kind `kind`; -1 if none.
    int named(const Game &g, const char *name, LogicKind kind)
    {
        const std::uint32_t hash = nameHash(name);
        for (std::uint32_t i = 0; i < g.view.logicCount; ++i)
        {
            const LogicRecord &r = g.view.logic[i];
            if (r.kind == static_cast<std::uint8_t>(kind) && r.name != 0 && r.name < g.view.nameCount &&
                g.view.nameHashes[r.name] == hash)
                return static_cast<int>(i);
        }
        return -1;
    }

    void use(Game &g, int record, int how = kUseToggle) { logicUse(g.logic, g.player, record, -1, how); }

    void ticks(Game &g, int n)
    {
        for (int i = 0; i < n; ++i)
            g.frame();
    }

    void standAt(Game &g, int x, int y, int z = 0)
    {
        g.player.origin[0] = fxFromInt(x);
        g.player.origin[1] = fxFromInt(y);
        g.player.origin[2] = fxFromInt(z) + kStandingFeet + fxFromInt(1);
        g.player.velocity[0] = g.player.velocity[1] = g.player.velocity[2] = 0;
    }

    void testCounterAndChange()
    {
        // A counter of three that strips the player; a relay whose target
        // a trigger_changetarget turns from one counter to another.
        BoxRoom room;
        room.extraEntities =
            entity("\"classname\" \"trigger_counter\"\n\"targetname\" \"three\"\n\"count\" \"3\"\n"
                   "\"target\" \"strip\"\n") +
            entity("\"classname\" \"player_weaponstrip\"\n\"targetname\" \"strip\"\n") +
            entity("\"classname\" \"trigger_relay\"\n\"targetname\" \"relay\"\n\"target\" \"first\"\n") +
            entity("\"classname\" \"trigger_counter\"\n\"targetname\" \"first\"\n\"count\" \"1\"\n") +
            entity("\"classname\" \"trigger_counter\"\n\"targetname\" \"second\"\n\"count\" \"1\"\n") +
            entity("\"classname\" \"trigger_changetarget\"\n\"targetname\" \"change\"\n\"target\" \"relay\"\n"
                   "\"m_iszNewTarget\" \"second\"\n");
        auto game = cook(room);
        check(game->ok, "the room of counters cooks");
        if (!game->ok)
            return;
        Game &g = *game;
        const int three = named(g, "three", LogicKind::Counter);
        const int relay = named(g, "relay", LogicKind::TriggerRelay);
        const int first = named(g, "first", LogicKind::Counter), second = named(g, "second", LogicKind::Counter);
        const int change = named(g, "change", LogicKind::ChangeTarget);
        check(three >= 0 && g.view.logic[three].extra[0] == 3 && relay >= 0 && first >= 0 && second >= 0 &&
                  change >= 0 && named(g, "strip", LogicKind::WeaponStrip) >= 0,
              "a counter of 3, a strip, a relay and a change of its target are cooked");
        if (three < 0 || relay < 0 || first < 0 || second < 0 || change < 0)
            return;

        g.player.inv.have = static_cast<std::uint8_t>(1u | (1u << kWeaponGlock) | (1u << kWeaponShotgun));
        g.player.inv.current = kWeaponShotgun;
        g.player.inv.ammo9mm = 50;
        g.player.inv.armor = 40;
        use(g, three);
        use(g, three);
        check(!g.logic.states[three].dead && g.player.inv.ammo9mm == 50, "two uses of a counter of three: nothing");
        use(g, three);
        check(g.logic.states[three].dead, "... the third fires it, and it is spent");
        check(g.player.inv.have == 1u && g.player.inv.current == kWeaponNone && g.player.inv.ammo9mm == 0 &&
                  g.player.inv.armor == 40,
              "the strip takes every weapon and its ammunition, not the suit or its armour");

        use(g, change);
        use(g, relay);
        check(g.logic.states[second].dead && !g.logic.states[first].dead,
              "a relay whose target was changed fires the new one, not the old");
    }

    void testLostAndEnd()
    {
        BoxRoom room;
        room.brushes.push_back(volume("trigger_endsection", -120, -120, 0, -60, 120, 96, "\"section\" \"_oem_end_training\"\n"));
        room.brushes.push_back(volume("trigger_endsection", 60, -120, 0, 120, 120, 96,
                                      "\"targetname\" \"byname\"\n\"spawnflags\" \"1\"\n"));
        room.extraEntities = entity("\"classname\" \"player_loadsaved\"\n\"targetname\" \"lost\"\n"
                                    "\"duration\" \"1.5\"\n\"holdtime\" \"20\"\n\"renderamt\" \"255\"\n"
                                    "\"loadtime\" \"3\"\n");
        auto game = cook(room);
        check(game->ok, "the room of endings cooks");
        if (!game->ok)
            return;
        Game &g = *game;
        const int lost = named(g, "lost", LogicKind::LoadSaved);
        check(lost >= 0 && g.view.logic[lost].extra[0] == 1500 && g.view.logic[lost].extra[1] == 3000,
              "a player_loadsaved: its fade and when it loads");
        if (lost < 0)
            return;
        standAt(g, 0, 0);
        use(g, lost);
        check(g.logic.fading && g.logic.reloadMs == 3000, "... used, the screen fades and the load is three seconds off");
        ticks(g, 30);
        check(g.logic.reloadMs > 0, "... not before");
        ticks(g, 70);
        check(g.logic.reloadMs == 0, "... and then it is the caller's to load the last save");

        ticks(g, 2);
        check(!g.logic.endSection, "away from the end: nothing");
        standAt(g, 90, 0);
        ticks(g, 2);
        check(!g.logic.endSection, "... nor walking into one that only its name sets off");
        standAt(g, -90, 0);
        ticks(g, 2);
        check(g.logic.endSection, "walking into the end of the training: the game goes back to its title");
    }

    void testCamera()
    {
        // A camera that looks at a wall that its end then switches off.
        BoxRoom room;
        room.mins[0] = -512, room.maxs[0] = 512;
        room.brushes.push_back(volume("func_wall_toggle", 300, -16, 0, 332, 16, 64, "\"targetname\" \"look\"\n"));
        room.extraEntities = entity("\"classname\" \"trigger_camera\"\n\"targetname\" \"cam\"\n\"target\" \"look\"\n"
                                    "\"origin\" \"-300 0 100\"\n\"wait\" \"2\"\n\"spawnflags\" \"4\"\n");
        auto game = cook(room);
        check(game->ok, "the room of the camera cooks");
        if (!game->ok)
            return;
        Game &g = *game;
        const int cam = named(g, "cam", LogicKind::Camera);
        const int wall = named(g, "look", LogicKind::WallToggle);
        check(cam >= 0 && wall >= 0 && g.view.logic[cam].extra[0] == 4 && g.view.logic[cam].waitMs == 2000,
              "a trigger_camera: its place, what it looks at, for two seconds, the player held");
        if (cam < 0 || wall < 0)
            return;
        standAt(g, 0, 0);
        use(g, cam);
        check(g.logic.camera == cam && g.logic.states[cam].base[0] == fxFromInt(-300) &&
                  g.logic.states[cam].base[2] == fxFromInt(100),
              "... used, the view is from it");
        fx at[3];
        check(placeOfName(g.logic, g.view.logic[cam].target, at) && at[0] > fxFromInt(300),
              "... looking at the wall it names");
        ticks(g, 30);
        check(g.logic.camera == cam, "... for its time");
        const bool wasOn = g.brushStates[g.view.logic[wall].brush].active;
        ticks(g, 40);
        check(g.logic.camera < 0 && g.brushStates[g.view.logic[wall].brush].active != wasOn,
              "... and then the view is the player's again, and what it looked at is fired");
    }

    /// A camera that moves (They Hunger's thintro, they30, they54, they55):
    /// from the corner "moveto" names -- counted reached at once -- along
    /// the next ones at its speed, firing a corner's message as it gets
    /// there. thintro's is 300 units at 25 a second, its second corner's
    /// message the radio man's speech: about 12 s, as the game has it.
    void testMovingCamera()
    {
        BoxRoom room;
        room.mins[0] = -512, room.maxs[0] = 512;
        room.maxs[2] = 192;
        room.brushes.push_back(volume("func_wall_toggle", 300, -16, 0, 332, 16, 64, "\"targetname\" \"look\"\n"));
        room.brushes.push_back(volume("func_wall_toggle", 300, 200, 0, 332, 232, 64, "\"targetname\" \"flag\"\n"));
        room.extraEntities =
            entity("\"classname\" \"trigger_camera\"\n\"targetname\" \"cam\"\n\"target\" \"look\"\n"
                   "\"origin\" \"-300 0 100\"\n\"wait\" \"20\"\n\"spawnflags\" \"4\"\n\"moveto\" \"c1\"\n"
                   "\"speed\" \"25\"\n\"acceleration\" \"50\"\n\"deceleration\" \"500\"\n") +
            entity("\"classname\" \"path_corner\"\n\"targetname\" \"c1\"\n\"target\" \"c1a\"\n"
                   "\"origin\" \"-300 0 100\"\n\"speed\" \"25\"\n") +
            entity("\"classname\" \"path_corner\"\n\"targetname\" \"c1a\"\n\"target\" \"c2\"\n"
                   "\"origin\" \"-300 0 100\"\n\"speed\" \"25\"\n") +
            entity("\"classname\" \"path_corner\"\n\"targetname\" \"c2\"\n\"target\" \"c3\"\n"
                   "\"origin\" \"0 0 100\"\n\"speed\" \"25\"\n\"message\" \"flag\"\n") +
            entity("\"classname\" \"path_corner\"\n\"targetname\" \"c3\"\n\"target\" \"c1\"\n"
                   "\"origin\" \"0 0 100\"\n\"speed\" \"25\"\n\"wait\" \"60\"\n");
        auto game = cook(room);
        check(game->ok, "the room of the moving camera cooks");
        if (!game->ok)
            return;
        Game &g = *game;
        const int cam = named(g, "cam", LogicKind::Camera);
        const int flag = named(g, "flag", LogicKind::WallToggle);
        check(cam >= 0 && flag >= 0 && (g.view.logic[cam].extra[2] >> 16) != 0 &&
                  g.view.logic[cam].speed == fxFromInt(25) && g.view.logic[cam].extra[3] == (50u | 500u << 16),
              "a trigger_camera that moves: its first corner, its speed, its rates");
        if (cam < 0 || flag < 0)
            return;
        standAt(g, 0, -200);
        use(g, cam);
        const bool wasOn = g.brushStates[g.view.logic[flag].brush].active;
        ticks(g, 182); // (6 s)
        const int halfway = fxToInt(g.logic.states[cam].base[0]);
        std::printf("test_round39: a moving camera at 6 s is at x %d (from -300 towards 0)\n", halfway);
        check(g.logic.camera == cam && halfway > -170 && halfway < -130 &&
                  g.brushStates[g.view.logic[flag].brush].active == wasOn,
              "... used, it goes at its speed, half way in six seconds");
        int arrived = -1;
        for (int t = 182; t < 420 && arrived < 0; ++t)
        {
            g.frame();
            if (g.brushStates[g.view.logic[flag].brush].active != wasOn)
                arrived = t + 1;
        }
        std::printf("test_round39: a moving camera's far corner fires after %d frames of 33 ms\n", arrived);
        check(arrived * 33 >= 11800 && arrived * 33 <= 12400,
              "... the far corner's message fired as it gets there, 300 units at 25 a second");
        const int x = fxToInt(g.logic.states[cam].base[0]);
        ticks(g, 60);
        check(g.logic.camera == cam && x > -30 && fxToInt(g.logic.states[cam].base[0]) <= 2,
              "... where it stops, held by the last corner's wait");
    }

    /// The camera's yaw now, in degrees (-180..180).
    int cameraYawDegrees(const Game &g, int cam)
    {
        const auto turns = static_cast<std::int16_t>(static_cast<std::uint32_t>(g.logic.states[cam].travel[0]) >> 16);
        return turns * 360 / 65536;
    }

    /// A func_train on path_tracks, as on path_corners: the game finds its
    /// corners by name, whatever they are. of1a4b's carriage door closes
    /// along three, and the last one's message sends the player on to of1a5;
    /// c2a2e's floating lift waits at each end of its track (a node's first
    /// flag, read by a train as a corner's) to be used again.
    void testTrainOnTrack()
    {
        BoxRoom room;
        room.mins[0] = -512, room.maxs[0] = 512;
        room.mins[1] = -512, room.maxs[1] = 512;
        room.brushes.push_back(volume("func_train", 284, -216, 16, 316, -184, 48,
                                      "\"targetname\" \"door\"\n\"target\" \"close1\"\n\"speed\" \"100\"\n"
                                      "\"spawnflags\" \"8\"\n"));
        room.brushes.push_back(volume("func_train", -316, -216, 16, -284, -184, 48,
                                      "\"targetname\" \"lift\"\n\"target\" \"low\"\n\"speed\" \"100\"\n"
                                      "\"spawnflags\" \"8\"\n"));
        room.extraEntities =
            entity("\"classname\" \"path_track\"\n\"targetname\" \"close1\"\n\"target\" \"close2\"\n"
                   "\"origin\" \"300 -200 32\"\n") +
            entity("\"classname\" \"path_track\"\n\"targetname\" \"close2\"\n\"target\" \"close3\"\n"
                   "\"origin\" \"300 0 32\"\n") +
            entity("\"classname\" \"path_track\"\n\"targetname\" \"close3\"\n\"message\" \"traingo\"\n"
                   "\"origin\" \"300 100 32\"\n") +
            entity("\"classname\" \"trigger_changelevel\"\n\"targetname\" \"traingo\"\n\"map\" \"next\"\n"
                   "\"spawnflags\" \"2\"\n") +
            entity("\"classname\" \"path_track\"\n\"targetname\" \"low\"\n\"target\" \"high\"\n"
                   "\"spawnflags\" \"1\"\n\"origin\" \"-300 -200 32\"\n") +
            entity("\"classname\" \"path_track\"\n\"targetname\" \"high\"\n\"target\" \"low\"\n"
                   "\"spawnflags\" \"1\"\n\"origin\" \"-300 200 32\"\n");
        auto game = cook(room);
        check(game->ok, "the room of the trains on tracks cooks");
        if (!game->ok)
            return;
        Game &g = *game;
        const int door = named(g, "door", LogicKind::Train);
        const int lift = named(g, "lift", LogicKind::Train);
        const int change = named(g, "traingo", LogicKind::ChangeLevel);
        check(door >= 0 && lift >= 0 && change >= 0 && g.view.logic[door].firstAux != kNoCorner &&
                  g.view.logic[lift].firstAux != kNoCorner,
              "a func_train starting on a path_track has its first corner");
        if (door < 0 || lift < 0 || change < 0)
            return;
        standAt(g, 0, 0);
        ticks(g, 30);
        check(g.logic.pendingChange < 0, "... and waits, named, to be used");
        use(g, door);
        ticks(g, 30 * 5);
        check(g.logic.pendingChange == change, "used, it rides to its last node, whose message changes the level");

        const auto at = [&](int train) { return static_cast<std::uint16_t>(g.logic.states[train].bits); };
        const std::uint16_t low = g.view.logic[lift].firstAux;
        use(g, lift);
        ticks(g, 30 * 6);
        check(!g.logic.states[lift].running && at(lift) != low,
              "a train waits at a track node of the first flag to be used again");
        use(g, lift);
        ticks(g, 30 * 6);
        check(!g.logic.states[lift].running && at(lift) == low, "... and, used, goes back to the other end and waits");
    }

    void testCameraOnUnseenTrain()
    {
        // ba_canal1's opening: the camera looks at a train that is neither
        // seen nor in the way, and turns after it as it rides.
        BoxRoom room;
        room.mins[0] = -512, room.maxs[0] = 512;
        room.mins[1] = -512, room.maxs[1] = 512;
        room.brushes.push_back(volume("func_train", 284, -216, 16, 316, -184, 48,
                                      "\"targetname\" \"ride\"\n\"target\" \"p1\"\n\"speed\" \"100\"\n"
                                      "\"spawnflags\" \"8\"\n\"rendermode\" \"1\"\n\"renderamt\" \"0\"\n"));
        room.extraEntities =
            entity("\"classname\" \"path_corner\"\n\"targetname\" \"p1\"\n\"target\" \"p2\"\n"
                   "\"origin\" \"300 -200 32\"\n") +
            entity("\"classname\" \"path_corner\"\n\"targetname\" \"p2\"\n\"origin\" \"300 200 32\"\n") +
            entity("\"classname\" \"trigger_camera\"\n\"targetname\" \"cam\"\n\"target\" \"ride\"\n"
                   "\"origin\" \"-300 0 32\"\n\"angle\" \"90\"\n\"wait\" \"20\"\n\"spawnflags\" \"4\"\n");
        auto game = cook(room);
        check(game->ok, "the room of the camera and the unseen train cooks");
        if (!game->ok)
            return;
        Game &g = *game;
        const int cam = named(g, "cam", LogicKind::Camera);
        const int train = named(g, "ride", LogicKind::Train);
        check(cam >= 0 && train >= 0 && g.view.logic[train].brush != kNoBrush,
              "an unseen train a camera looks at is kept as a brush");
        if (cam < 0 || train < 0 || g.view.logic[train].brush == kNoBrush)
            return;
        standAt(g, 0, 0);
        use(g, cam);
        check(g.logic.camera == cam && cameraYawDegrees(g, cam) == 90, "... the camera starts as the map turned it");
        // (At the first corner, 18 degrees to the right of straight on.)
        for (int i = 0; i < 60 * 4; ++i)
            ticks(g, 1);
        const int atFirst = cameraYawDegrees(g, cam);
        check(atFirst < 0 && atFirst > -30, "... and turns to the train where it waits");
        use(g, train);
        for (int i = 0; i < 60 * 8; ++i)
            ticks(g, 1);
        fx at[3];
        check(placeOfName(g.logic, g.view.logic[cam].target, at) && at[1] > fxFromInt(150),
              "... which rides to its next corner when used");
        const int atSecond = cameraYawDegrees(g, cam);
        check(atSecond > 0 && atSecond < 30, "... and the camera turns after it");
    }

    void testCameraOnMonster(const char *valve)
    {
        // c5a1's ending: the camera just before the G-Man's face, at its
        // height, looks where the game has him -- his origin, his feet --
        // and so comes to look steeply down on him.
        BoxRoom room;
        room.extraEntities =
            entity("\"classname\" \"monster_gman\"\n\"targetname\" \"man\"\n\"origin\" \"0 100 0\"\n"
                   "\"angle\" \"270\"\n") +
            entity("\"classname\" \"trigger_camera\"\n\"targetname\" \"cam\"\n\"target\" \"man\"\n"
                   "\"origin\" \"0 73 80\"\n\"wait\" \"60\"\n\"spawnflags\" \"4\"\n");
        // (The G-Man is there only with his model: the game's.)
        auto game = cook(room, valve);
        check(game->ok, "the room of the camera and the G-Man cooks");
        if (!game->ok)
            return;
        Game &g = *game;
        const int cam = named(g, "cam", LogicKind::Camera);
        int man = -1;
        for (int i = 0; i < g.actors.count; ++i)
        {
            if (g.actors.states[i].active && g.actors.states[i].kind == static_cast<std::uint8_t>(ActorKind::Gman))
                man = i;
        }
        check(cam >= 0 && man >= 0, "a camera and the G-Man it looks at");
        if (cam < 0 || man < 0)
            return;
        standAt(g, 0, -200);
        use(g, cam);
        for (int i = 0; i < 30 * 20; ++i)
            ticks(g, 1);
        const ActorState &him = g.actors.states[man];
        const double down = std::atan2((g.logic.states[cam].base[2] - him.pos[2]) / 4096.0,
                                       (him.pos[1] - g.logic.states[cam].base[1]) / 4096.0) * 180 / M_PI;
        const double pitch = static_cast<std::int16_t>(g.logic.states[cam].travel[1] >> 16) * 360.0 / 65536;
        std::printf("test_round39: the camera over the G-Man looks %.1f degrees down (his feet: %.1f)\n", -pitch, down);
        check(down > 65 && std::fabs(-pitch - down) < 1.5, "... and comes to look down at his feet, as the game's");
    }

    void testGunAndButtonTargets()
    {
        BoxRoom room;
        room.mins[0] = -512, room.maxs[0] = 512;
        room.brushes.push_back(volume("func_guntarget", -16, -16, 32, 16, 16, 64,
                                      "\"targetname\" \"gun\"\n\"target\" \"c1\"\n\"health\" \"10\"\n"
                                      "\"speed\" \"100\"\n\"message\" \"done\"\n"));
        room.brushes.push_back(volume("button_target", 200, -16, 0, 216, 16, 32, "\"target\" \"pressed\"\n"));
        room.extraEntities =
            entity("\"classname\" \"path_corner\"\n\"targetname\" \"c1\"\n\"origin\" \"0 0 48\"\n\"target\" \"c2\"\n") +
            entity("\"classname\" \"path_corner\"\n\"targetname\" \"c2\"\n\"origin\" \"300 0 48\"\n") +
            entity("\"classname\" \"trigger_counter\"\n\"targetname\" \"done\"\n\"count\" \"1\"\n") +
            entity("\"classname\" \"trigger_counter\"\n\"targetname\" \"pressed\"\n\"count\" \"1\"\n");
        auto game = cook(room);
        check(game->ok, "the room of targets cooks");
        if (!game->ok)
            return;
        Game &g = *game;
        const int gun = named(g, "gun", LogicKind::GunTarget);
        const int done = named(g, "done", LogicKind::Counter), pressed = named(g, "pressed", LogicKind::Counter);
        const int button = g.recordOfKind(LogicKind::ButtonTarget);
        check(gun >= 0 && done >= 0 && button >= 0 && pressed >= 0 && g.view.logic[gun].extra[0] == 10,
              "a func_guntarget of 10 on a path, and a button_target");
        if (gun < 0 || done < 0 || button < 0 || pressed < 0)
            return;
        standAt(g, -400, 100); // (out of its way: a train that meets the player waits)
        const fx start = g.brushStates[g.view.logic[gun].brush].pos[0];
        logicStrike(g.logic, g.player, gun, 50);
        check(!g.logic.states[done].dead, "a target that is not riding takes no hits");
        use(g, gun);
        ticks(g, 30);
        check(g.brushStates[g.view.logic[gun].brush].pos[0] > start, "... used, it rides its path");
        logicStrike(g.logic, g.player, gun, 6);
        check(g.logic.states[gun].running && !g.logic.states[done].dead, "... hit for 6 of its 10, it rides on");
        logicStrike(g.logic, g.player, gun, 6);
        check(!g.logic.states[gun].running && g.logic.states[done].dead, "... and for 12, it stops and fires its message");

        // On a path of path_tracks, out and back (t0a0b's): it rides there
        // too, and comes back.
        {
            BoxRoom track;
            track.mins[0] = -512, track.maxs[0] = 512;
            track.brushes.push_back(volume("func_guntarget", -16, -16, 32, 16, 16, 64,
                                           "\"targetname\" \"gun\"\n\"target\" \"t1\"\n\"health\" \"5\"\n"
                                           "\"speed\" \"100\"\n"));
            track.extraEntities =
                entity("\"classname\" \"path_track\"\n\"targetname\" \"t1\"\n\"origin\" \"0 0 48\"\n\"target\" \"t2\"\n") +
                entity("\"classname\" \"path_track\"\n\"targetname\" \"t2\"\n\"origin\" \"200 0 48\"\n\"target\" \"t1\"\n");
            auto ridden = cook(track);
            const int target = ridden->ok ? named(*ridden, "gun", LogicKind::GunTarget) : -1;
            check(target >= 0 && ridden->view.logic[target].firstAux != kNoCorner,
                  "a func_guntarget on a path_track has somewhere to start");
            if (target >= 0)
            {
                Game &r = *ridden;
                standAt(r, -400, 100);
                use(r, target);
                fx furthest = 0;
                for (int t = 0; t < 30 * 4; ++t)
                {
                    ticks(r, 1);
                    const fx at = r.brushStates[r.view.logic[target].brush].pos[0];
                    furthest = at > furthest ? at : furthest;
                }
                const fx back = r.brushStates[r.view.logic[target].brush].pos[0];
                std::printf("test_round39: a target on two tracks 200 apart went %d out, and is %d out after 4 s\n",
                            fxToInt(furthest), fxToInt(back));
                check(furthest > fxFromInt(150) && back < furthest - fxFromInt(50),
                      "... rides to the far one and back again");
            }
        }

        const BrushState &face = g.brushStates[g.view.logic[button].brush];
        logicStrike(g.logic, g.player, button, 1);
        ticks(g, 1);
        check(face.frame == 1 && g.logic.states[pressed].dead, "a button_target hit shows its other face and fires");
        // Used by what names it -- a relay -- it turns, as the game's does
        // whatever its flags (ba_security2's lift is called so); without
        // flag 1 the player's own USE does not find it.
        standAt(g, 150, 0);
        const fx eye[3] = {g.player.origin[0], g.player.origin[1], g.player.origin[2] + g.player.viewHeight};
        const fx ahead[3] = {kFxOne, 0, 0};
        check(logicFindUsable(g.logic, eye, ahead) != button, "... the player cannot press it (no flag 1)");
        use(g, button);
        check((g.logic.states[button].bits & 1u) == 0u, "... but a use from the map turns it back");
    }

    /// A button with "health": a shot presses it, as a touch would (the
    /// game's CBaseButton::TakeDamage) -- ofboot4's range targets fall by
    /// such buttons. One without is not; one whose master is off is not.
    void testShotButtons()
    {
        BoxRoom room;
        room.mins[0] = -512, room.maxs[0] = 512;
        room.brushes.push_back(volume("func_button", 100, -16, 0, 116, 16, 32,
                                      "\"targetname\" \"shot\"\n\"health\" \"1\"\n\"target\" \"hit1\"\n"
                                      "\"wait\" \"-1\"\n\"spawnflags\" \"1\"\n"));
        room.brushes.push_back(volume("func_button", 200, -16, 0, 216, 16, 32,
                                      "\"targetname\" \"plain\"\n\"target\" \"hit2\"\n\"spawnflags\" \"1\"\n"));
        room.brushes.push_back(volume("func_button", 300, -16, 0, 316, 16, 32,
                                      "\"targetname\" \"locked\"\n\"health\" \"1\"\n\"target\" \"hit3\"\n"
                                      "\"master\" \"ms\"\n\"spawnflags\" \"1\"\n"));
        room.brushes.push_back(volume("func_rot_button", 400, -16, 0, 416, 16, 32,
                                      "\"targetname\" \"wheel\"\n\"health\" \"2\"\n\"target\" \"hit4\"\n"
                                      "\"origin\" \"408 0 16\"\n\"speed\" \"360\"\n"));
        room.extraEntities = entity("\"classname\" \"trigger_counter\"\n\"targetname\" \"hit1\"\n\"count\" \"1\"\n") +
                             entity("\"classname\" \"trigger_counter\"\n\"targetname\" \"hit2\"\n\"count\" \"1\"\n") +
                             entity("\"classname\" \"trigger_counter\"\n\"targetname\" \"hit3\"\n\"count\" \"1\"\n") +
                             entity("\"classname\" \"trigger_counter\"\n\"targetname\" \"hit4\"\n\"count\" \"1\"\n") +
                             entity("\"classname\" \"multisource\"\n\"targetname\" \"ms\"\n") +
                             entity("\"classname\" \"trigger_relay\"\n\"targetname\" \"never\"\n\"target\" \"ms\"\n");
        auto game = cook(room);
        check(game->ok, "the room of shot buttons cooks");
        if (!game->ok)
            return;
        Game &g = *game;
        const int shot = named(g, "shot", LogicKind::Button), plain = named(g, "plain", LogicKind::Button);
        const int locked = named(g, "locked", LogicKind::Button), wheel = named(g, "wheel", LogicKind::Button);
        const int hit[4] = {named(g, "hit1", LogicKind::Counter), named(g, "hit2", LogicKind::Counter),
                            named(g, "hit3", LogicKind::Counter), named(g, "hit4", LogicKind::Counter)};
        check(shot >= 0 && plain >= 0 && locked >= 0 && wheel >= 0 && hit[0] >= 0 && hit[1] >= 0 && hit[2] >= 0 &&
                  hit[3] >= 0,
              "three func_buttons and a func_rot_button");
        if (shot < 0 || plain < 0 || locked < 0 || wheel < 0 || hit[0] < 0 || hit[1] < 0 || hit[2] < 0 || hit[3] < 0)
            return;
        check((g.view.logic[shot].flags & kLogicShotPresses) && !(g.view.logic[plain].flags & kLogicShotPresses) &&
                  (g.view.logic[wheel].flags & kLogicShotPresses),
              "... those with health are pressed by a shot");
        standAt(g, -400, 100);
        // As a round does: what its brush is, and the blow to that.
        auto strike = [&](int index)
        {
            const int taker = hldata::detail::blowTaker(g.logic, g.view.logic[index].brush);
            if (taker >= 0)
                logicStrike(g.logic, g.player, taker, 8, kDmgBullet, true);
            return taker;
        };
        check(strike(shot) == shot, "a round meets the button with health");
        ticks(g, 30);
        check(g.logic.states[hit[0]].dead, "... and it is pressed, and fires");
        check(strike(plain) < 0, "a round goes by a button without");
        ticks(g, 30);
        check(!g.logic.states[hit[1]].dead, "... which is not pressed");
        strike(locked);
        ticks(g, 30);
        check(!g.logic.states[hit[2]].dead, "a shot button whose master is off is not pressed");
        strike(wheel);
        for (int n = 0; n < 30 * 3 && !g.logic.states[hit[3]].dead; ++n)
            ticks(g, 1);
        check(g.logic.states[hit[3]].dead, "a func_rot_button with health turns when shot, and fires");
    }

    void testBloodAndSprite()
    {
        BoxRoom room;
        room.extraEntities = entity("\"classname\" \"env_blood\"\n\"targetname\" \"blood\"\n\"color\" \"1\"\n"
                                    "\"amount\" \"200\"\n\"spawnflags\" \"9\"\n\"origin\" \"0 0 64\"\n");
        auto game = cook(room);
        check(game->ok, "the room of blood cooks");
        if (!game->ok)
            return;
        Game &g = *game;
        const int blood = named(g, "blood", LogicKind::Blood);
        check(blood >= 0 && g.view.logic[blood].extra[0] == 1, "an env_blood, yellow");
        if (blood < 0)
            return;
        use(g, blood);
        int bursts = 0;
        for (const Effect &effect : g.actors.effects)
            bursts += effect.kind == kEffectBlood && effect.size == 1;
        check(bursts > 0, "... used, a burst of yellow blood");
    }

    /// A speaker: `pa`'s announcements, now and then, until switched off.
    void speaks(Game &g)
    {
        const int pa = named(g, "pa", LogicKind::Speaker);
        check(pa >= 0 && g.view.logic[pa].auxCount > 1, "a speaker has the announcements of its group");
        if (pa >= 0)
        {
            ticks(g, 16 * 30);
            const std::size_t first = g.said.size();
            check(first >= 1, "... one is said within the first 15 seconds");
            use(g, pa);
            ticks(g, 140 * 30);
            check(g.said.size() == first, "... and none once it is switched off");
        }
    }

    /// The same, from lists made up here: which lines it has, that they are
    /// what it says, and the ways of naming them. (The real group's size is
    /// the game's, so here it is said exactly.)
    void testSpeaker()
    {
        FakeGame fake("round39",
                      "// a comment\n"
                      "C1A0_0 vox/one two\n"
                      "C1A0_1 vox/three\n"
                      "C1A0_2 vox/four five six\n"
                      "C1A1_ALONE vox/seven\n"
                      "OWN_0 vox/eight\n"
                      "OWN_5 vox/nine\n",
                      "");
        BoxRoom room;
        room.extraEntities = entity("\"classname\" \"speaker\"\n\"targetname\" \"pa\"\n\"preset\" \"1\"\n"
                                    "\"health\" \"5\"\n\"origin\" \"0 0 64\"\n");
        auto game = cook(room, fake.dir.c_str());
        check(game->ok, "the room of the speaker cooks");
        if (!game->ok)
            return;
        speaks(*game);
        Game &g = *game;
        const int pa = named(g, "pa", LogicKind::Speaker);
        if (pa < 0)
            return;
        const LogicRecord &r = g.view.logic[pa];
        check(r.auxCount == 3, "... all three of its group");
        check(r.extra[0] == 64, "... half as loud as its health of 5 says");
        bool its = !g.said.empty();
        for (const std::uint16_t line : g.said)
        {
            bool found = false;
            for (int n = 0; n < r.auxCount; ++n)
                found = found || g.view.logicAux[r.firstAux + n].target == line;
            its = its && found;
        }
        check(its, "... and what it says is of them");
        check(g.view.sentences[g.view.logicAux[r.firstAux].target].wordCount == 2 &&
                  g.view.sentences[g.view.logicAux[r.firstAux + 2].target].wordCount == 3,
              "... each of its own words");

        // One line, after a '!'; a map's own group, past a gap in its numbers;
        // a group nobody has; none said until it is switched on.
        BoxRoom more;
        more.extraEntities = entity("\"classname\" \"speaker\"\n\"targetname\" \"alone\"\n\"message\" \"!C1A1_ALONE\"\n"
                                    "\"spawnflags\" \"1\"\n\"origin\" \"0 0 64\"\n") +
                             entity("\"classname\" \"speaker\"\n\"targetname\" \"own\"\n\"message\" \"OWN_\"\n"
                                    "\"spawnflags\" \"1\"\n\"origin\" \"0 0 64\"\n") +
                             entity("\"classname\" \"speaker\"\n\"targetname\" \"nobody\"\n\"message\" \"NOBODY_\"\n"
                                    "\"origin\" \"0 0 64\"\n");
        auto second = cook(more, fake.dir.c_str());
        check(second->ok, "the room of the other speakers cooks");
        if (!second->ok)
            return;
        Game &h = *second;
        const int alone = named(h, "alone", LogicKind::Speaker), own = named(h, "own", LogicKind::Speaker);
        check(alone >= 0 && h.view.logic[alone].auxCount == 1, "a speaker of one line, after a '!'");
        check(own >= 0 && h.view.logic[own].auxCount == 1, "... of its own group, as far as the numbers run on");
        check(named(h, "nobody", LogicKind::Speaker) < 0, "... and one with no lines is not kept");
        if (alone < 0)
            return;
        ticks(h, 20 * 30);
        check(h.said.empty(), "one that starts off says nothing");
        use(h, alone);
        ticks(h, 10);
        check(h.said.size() == 1 && h.said[0] == h.view.logicAux[h.view.logic[alone].firstAux].target,
              "... and switched on, says its line straight away");
    }

    void testWithTheGame(const char *valve)
    {        // t0a0b's range: its seven targets ride their tracks once used.
        {
            auto game = map(valve, "t0a0b");
            int targets = 0, riding = 0;
            if (game->ok)
            {
                Game &g = *game;
                std::vector<int> found;
                for (std::uint32_t i = 0; i < g.view.logicCount; ++i)
                {
                    if (g.view.logic[i].kind == static_cast<std::uint8_t>(LogicKind::GunTarget))
                    {
                        found.push_back(static_cast<int>(i));
                        targets += g.view.logic[i].firstAux != kNoCorner ? 1 : 0;
                    }
                }
                std::vector<std::array<fx, 3>> start;
                for (const int t : found)
                {
                    const fx *at = g.brushStates[g.view.logic[t].brush].pos;
                    start.push_back({at[0], at[1], at[2]});
                    use(g, t);
                }
                ticks(g, 30);
                for (std::size_t k = 0; k < found.size(); ++k)
                {
                    const BrushState &b = g.brushStates[g.view.logic[found[k]].brush];
                    riding += b.pos[0] != start[k][0] || b.pos[1] != start[k][1] || b.pos[2] != start[k][2] ? 1 : 0;
                }
                std::printf("test_round39: t0a0b: %zu targets, %d with a track, %d riding\n", found.size(), targets, riding);
            }
            check(targets == 7 && riding == 7, "t0a0b's seven targets have their tracks, and ride them once used");
        }

        // Speakers: the game's announcements, now and then, until switched off.
        {
            BoxRoom room;
            room.extraEntities = entity("\"classname\" \"speaker\"\n\"targetname\" \"pa\"\n\"preset\" \"1\"\n"
                                        "\"health\" \"10\"\n\"origin\" \"0 0 64\"\n");
            auto game = cook(room, valve);
            if (game->ok)
                speaks(*game);
        }
        // A zombie walks into a trigger_monsterjump: up it goes.
        {
            BoxRoom room;
            room.mins[0] = -512, room.maxs[0] = 512;
            room.brushes.push_back(volume("trigger_monsterjump", -64, -64, 0, 64, 64, 96, "\"angle\" \"0\"\n"));
            room.extraEntities = entity("\"classname\" \"monster_zombie\"\n\"origin\" \"0 0 1\"\n\"angle\" \"0\"\n");
            auto game = cook(room, valve);
            if (game->ok && game->actors.count > 0)
            {
                Game &g = *game;
                standAt(g, 400, 0);
                ticks(g, 6);
                check(g.actors.states[0].velocity[2] > 0 || g.actors.states[0].pos[2] > fxFromInt(4),
                      "a zombie in a trigger_monsterjump is thrown up");
            }
        }
        // The long jump module: for someone in the suit, and once.
        {
            BoxRoom room;
            room.extraEntities = entity("\"classname\" \"item_longjump\"\n\"origin\" \"0 0 8\"\n");
            auto game = cook(room, valve);
            if (game->ok && game->actors.count >= 1)
            {
                Game &g = *game;
                Arsenal more;
                g.player.arsenal = &more;
                int module = -1;
                for (int i = 0; i < g.actors.count; ++i)
                {
                    if (g.actors.states[i].item == static_cast<std::uint8_t>(ItemKind::LongJump))
                        module = i;
                }
                check(module >= 0, "the long jump module lies in the room");
                if (module >= 0)
                {
                    g.player.inv.have = 0;
                    check(!itemPickUp(g.logic, g.player, module) && g.actors.states[module].active,
                          "... no use without the suit");
                    g.player.inv.have = 1;
                    check(itemPickUp(g.logic, g.player, module) && (more.have & kArsenalLongJump) && !g.actors.states[module].active,
                          "... taken in the suit");
                    check((more.have & kArsenalKept & kArsenalLongJump) != 0, "... and a save keeps it");
                }
            }
        }
        // The air tank and the antidote.
        {
            BoxRoom room;
            room.extraEntities = entity("\"classname\" \"item_airtank\"\n\"origin\" \"0 0 8\"\n") +
                                 entity("\"classname\" \"item_antidote\"\n\"origin\" \"64 0 8\"\n");
            auto game = cook(room, valve);
            if (game->ok && game->actors.count >= 2)
            {
                Game &g = *game;
                Arsenal more;
                g.player.arsenal = &more;
                int tank = -1, antidote = -1;
                for (int i = 0; i < g.actors.count; ++i)
                {
                    if (g.actors.states[i].item == static_cast<std::uint8_t>(ItemKind::Airtank))
                        tank = i;
                    if (g.actors.states[i].item == static_cast<std::uint8_t>(ItemKind::Antidote))
                        antidote = i;
                }
                check(tank >= 0 && antidote >= 0, "an air tank and an antidote lie in the room");
                if (tank >= 0 && antidote >= 0)
                {
                    g.player.underMs = 9000;
                    g.heard.count = 0;
                    check(itemPickUp(g.logic, g.player, tank) && g.player.underMs == 0 && g.actors.states[tank].active,
                          "the air tank gives all the air there is, and stays");
                    bool own = false;
                    for (int i = 0; i < g.heard.count; ++i)
                        own = own || (g.heard.events[i].sound == static_cast<std::uint16_t>(CommonSound::AirTank) &&
                                      g.heard.events[i].volume == 127 && !(g.heard.events[i].flags & kSoundHere) &&
                                      g.heard.events[i].pos[0] == g.actors.states[tank].pos[0]);
                    check(own && g.view.soundThere(static_cast<int>(CommonSound::AirTank)),
                          "... with its own sound, from where it is (doors/aliendoor3)");
                    g.player.underMs = 5000;
                    check(!itemPickUp(g.logic, g.player, tank), "... not again at once");
                    standAt(g, -100, 0); // (off it: walked over, it is taken again)
                    ticks(g, 31 * 30);
                    check(itemPickUp(g.logic, g.player, tank), "... but half a minute on");
                    check(itemPickUp(g.logic, g.player, antidote) && more.antidotes == 1 &&
                              !g.actors.states[antidote].active,
                          "an antidote is one more, taken");
                }
                g.player.arsenal = nullptr;
            }
        }
        // c4a1: walk into a light, and it hides, and its light goes out; go
        // away, and five seconds on it comes up and lights it again.
        if (auto game = map(valve, "c4a1"); game->ok)
        {
            Game &g = *game;
            int light = -1;
            for (int i = 0; i < g.actors.count && light < 0; ++i)
            {
                const ActorState &a = g.actors.states[i];
                if (a.active && a.kind == static_cast<std::uint8_t>(ActorKind::Xen) &&
                    a.item == static_cast<std::uint8_t>(XenPlant::Light) && a.fires != 0)
                    light = i;
            }
            check(light >= 0, "c4a1 has its lights, each switching a light");
            if (light >= 0)
            {
                const ActorState &plant = g.actors.states[light];
                int lit = -1;
                for (std::uint32_t r = 0; r < g.view.logicCount && lit < 0; ++r)
                {
                    if (g.view.logic[r].name == plant.fires && g.view.logic[r].kind == static_cast<std::uint8_t>(LogicKind::Light))
                        lit = static_cast<int>(r);
                }
                g.player.origin[0] = plant.pos[0] + fxFromInt(40);
                g.player.origin[1] = plant.pos[1];
                g.player.origin[2] = plant.pos[2] + fxFromInt(36);
                for (int i = 0; i < 90 && plant.attack != 2; ++i)
                {
                    logicTick(g.logic, g.player, 33);
                    monstersTick(g.logic, g.player, 33);
                    g.drain();
                }
                check(plant.attack == 2 && plant.reach == 0, "... walked into, it draws in and its glow goes");
                // (A light's bits: 1 dark.)
                check(lit < 0 || (g.logic.states[lit].bits & 1u) == 1u, "... and the light it casts is switched off");
                g.player.origin[0] = plant.pos[0] + fxFromInt(800);
                for (int i = 0; i < 9 * 30 && plant.attack != 0; ++i)
                {
                    logicTick(g.logic, g.player, 33);
                    monstersTick(g.logic, g.player, 33);
                    g.drain();
                }
                check(plant.attack == 0 && plant.reach == 255, "... left alone, it comes up again and shines");
                check(lit < 0 || (g.logic.states[lit].bits & 1u) == 0, "... and its light is on again");
            }
        }
        // c4a2: stand in front of a tree, and it strikes.
        if (auto game = map(valve, "c4a2"); game->ok)
        {
            Game &g = *game;
            int tree = -1;
            for (int i = 0; i < g.actors.count && tree < 0; ++i)
            {
                const ActorState &a = g.actors.states[i];
                if (a.active && a.kind == static_cast<std::uint8_t>(ActorKind::Xen) &&
                    a.item == static_cast<std::uint8_t>(XenPlant::Tree))
                    tree = i;
            }
            check(tree >= 0, "c4a2 has its trees");
            if (tree >= 0)
            {
                const ActorState &plant = g.actors.states[tree];
                fx sine, cosine;
                fxSinCos(plant.yaw, sine, cosine);
                g.player.health = 100;
                for (int i = 0; i < 120 && g.player.health == 100; ++i)
                {
                    g.player.origin[0] = plant.pos[0] + fxMul(cosine, fxFromInt(64));
                    g.player.origin[1] = plant.pos[1] + fxMul(sine, fxFromInt(64));
                    g.player.origin[2] = plant.pos[2] + fxFromInt(36);
                    logicTick(g.logic, g.player, 33);
                    monstersTick(g.logic, g.player, 33);
                    g.drain();
                }
                check(g.player.health == 100 - kXenTreeDamage, "... in front of one, it strikes: 25");
            }
        }
        // What the game's maps hold of the rest.
        struct Expect
        {
            const char *map;
            LogicKind kind;
            int least;
        };
        static const Expect kExpect[] = {
            {"t0a0b", LogicKind::GunTarget, 7}, {"c2a3e", LogicKind::Camera, 1}, {"t0a0d", LogicKind::EndSection, 1},
            {"c2a4e", LogicKind::LoadSaved, 1}, {"c2a3d", LogicKind::WeaponStrip, 1}, {"c2a1", LogicKind::MonsterJump, 2},
            {"c1a3", LogicKind::Speaker, 1},    {"c4a2b", LogicKind::Blood, 1}};
        for (const Expect &want : kExpect)
        {
            auto game = map(valve, want.map);
            int count = 0;
            for (std::uint32_t i = 0; game->ok && i < game->view.logicCount; ++i)
                count += game->view.logic[i].kind == static_cast<std::uint8_t>(want.kind);
            check(count >= want.least, (std::string(want.map) + " has its kinds of round 39").c_str());
        }
        if (auto game = map(valve, "c2a2d"); game->ok)
        {
            int cyclers = 0;
            for (std::uint32_t i = 0; i < game->view.logicCount; ++i)
                cyclers += game->view.logic[i].kind == static_cast<std::uint8_t>(LogicKind::Sprite) &&
                           (game->view.logic[i].extra[3] & 4) != 0;
            check(cyclers >= 2, "c2a2d's cycler_sprites are its steam, always there");
        }
    }
} // namespace

namespace
{
    /// Opposing Force's sprite train (env_spritetrain): a sprite from corner
    /// to corner as a func_train goes, waiting at each its wait; named, it
    /// waits to be used. (Its sprite is the game's own: valve's glow01.)
    void testSpriteTrain(const char *valve)
    {
        BoxRoom room;
        room.mins[0] = -512, room.maxs[0] = 512;
        room.mins[1] = -512, room.maxs[1] = 512;
        room.extraEntities =
            entity("\"classname\" \"path_corner\"\n\"targetname\" \"a\"\n\"target\" \"b\"\n\"origin\" \"0 0 64\"\n") +
            entity("\"classname\" \"path_corner\"\n\"targetname\" \"b\"\n\"target\" \"c\"\n\"wait\" \"1\"\n"
                   "\"origin\" \"200 0 64\"\n") +
            entity("\"classname\" \"path_corner\"\n\"targetname\" \"c\"\n\"origin\" \"200 200 64\"\n") +
            entity("\"classname\" \"env_spritetrain\"\n\"targetname\" \"st\"\n\"target\" \"a\"\n"
                   "\"model\" \"sprites/glow01.spr\"\n\"speed\" \"100\"\n\"origin\" \"-100 0 64\"\n");
        auto game = cook(room, valve);
        check(game->ok, "the room of the sprite train cooks");
        if (!game->ok)
            return;
        Game &g = *game;
        const int train = named(g, "st", LogicKind::SpriteTrain);
        check(train >= 0 && g.view.logic[train].firstAux != kNoCorner, "an env_spritetrain is a sprite train, with its first corner");
        if (train < 0)
            return;
        auto at = [&](double x, double y)
        {
            fx where[3];
            spriteTrainAt(g.logic.states[train], where);
            return std::fabs(where[0] / 4096.0 - x) < 4 && std::fabs(where[1] / 4096.0 - y) < 4;
        };
        auto run = [&](int ms)
        {
            for (int t = 0; t < ms; t += 33)
            {
                logicTick(g.logic, g.player, 33);
                monstersTick(g.logic, g.player, 33); // (the effects' tick: a frame's)
            }
        };
        run(500);
        check(effectSeen(g.view.logic[train], g.logic.states[train]) && at(0, 0),
              "it is put on its first corner, and seen there");
        check(at(0, 0) && !g.logic.states[train].running, "... and, named, waits there to be used");
        use(g, train);
        run(1000);
        check(at(100, 0), "used, it goes at its speed: halfway along in a second");
        run(1200);
        check(at(200, 0), "... at the next corner, it waits its wait");
        run(1000);
        check(at(200, 20), "... then on to the one after");
        run(2500);
        check(at(200, 200) && !g.logic.states[train].running, "... and stops where the route ends");
    }

    /// Opposing Force's props and dead (gearbox beside the game): a prop
    /// loops the sequence its map names if its model has one by that name,
    /// and holds still if not; the dead lie in their poses, a grunt with
    /// his head and no gun.
    void testOpForProps(const char *valve)
    {
        const std::string gearbox = std::string(valve) + "/../gearbox";
        if (!std::ifstream(gearbox + "/liblist.gam"))
        {
            std::printf("test_round39: no gearbox beside the game, its props were not cooked\n");
            return;
        }
        BoxRoom room;
        room.extraEntities =
            entity("\"classname\" \"item_generic\"\n\"targetname\" \"stretcher\"\n\"model\" \"models/stretcher.mdl\"\n"
                   "\"sequencename\" \"null\"\n\"origin\" \"-60 0 0\"\n") +
            entity("\"classname\" \"item_generic\"\n\"targetname\" \"egg\"\n\"model\" \"models/egg.mdl\"\n"
                   "\"sequencename\" \"null\"\n\"origin\" \"0 60 0\"\n") +
            entity("\"classname\" \"item_generic\"\n\"targetname\" \"box\"\n\"model\" \"models/tool_box.mdl\"\n"
                   "\"sequencename\" \"idle\"\n\"origin\" \"0 -60 0\"\n") +
            entity("\"classname\" \"monster_human_grunt_ally_dead\"\n\"targetname\" \"grunt\"\n\"pose\" \"1\"\n"
                   "\"head\" \"3\"\n\"weapons\" \"0\"\n\"origin\" \"60 0 0\"\n") +
            entity("\"classname\" \"monster_otis\"\n\"targetname\" \"otis\"\n\"head\" \"1\"\n\"bodystate\" \"1\"\n"
                   "\"origin\" \"-60 -60 0\"\n") +
            entity("\"classname\" \"monster_otis\"\n\"targetname\" \"otis2\"\n\"bodystate\" \"-1\"\n"
                   "\"origin\" \"-60 60 0\"\n") +
            entity("\"classname\" \"monster_human_grunt_ally\"\n\"targetname\" \"sawman\"\n\"head\" \"-1\"\n"
                   "\"weapons\" \"18\"\n\"origin\" \"60 60 0\"\n") +
            entity("\"classname\" \"monster_human_grunt_ally\"\n\"targetname\" \"shotman\"\n\"head\" \"6\"\n"
                   "\"weapons\" \"12\"\n\"origin\" \"60 -60 0\"\n") +
            entity("\"classname\" \"monster_cleansuit_scientist\"\n\"targetname\" \"clean\"\n\"body\" \"1\"\n"
                   "\"origin\" \"0 0 0\"\n") +
            entity("\"classname\" \"monster_zombie_soldier\"\n\"targetname\" \"zsoldier\"\n\"origin\" \"100 0 0\"\n") +
            entity("\"classname\" \"monster_zombie_barney\"\n\"targetname\" \"zbarney\"\n\"origin\" \"-100 0 0\"\n") +
            entity("\"classname\" \"monster_op4loader\"\n\"targetname\" \"loader\"\n\"angle\" \"90\"\n"
                   "\"origin\" \"0 100 0\"\n") +
            entity("\"classname\" \"monster_generic\"\n\"targetname\" \"recruit\"\n\"model\" \"models/loader.mdl\"\n"
                   "\"spawnflags\" \"256\"\n\"origin\" \"0 -100 0\"\n") +
            entity("\"classname\" \"monster_zombie_soldier_dead\"\n\"targetname\" \"zdead\"\n\"pose\" \"1\"\n"
                   "\"origin\" \"-100 100 0\"\n") +
            entity("\"classname\" \"monster_gonome_dead\"\n\"targetname\" \"gdead\"\n\"pose\" \"2\"\n"
                   "\"origin\" \"-100 -100 0\"\n") +
            entity("\"classname\" \"monster_human_grunt_ally_dead\"\n\"targetname\" \"sawdead\"\n\"pose\" \"0\"\n"
                   "\"head\" \"4\"\n\"weapons\" \"16\"\n\"origin\" \"100 100 0\"\n") +
            entity("\"classname\" \"monster_drillsergeant\"\n\"targetname\" \"drill\"\n\"body\" \"3\"\n"
                   "\"origin\" \"100 -100 0\"\n");
        auto game = cook(room, gearbox.c_str());
        check(game->ok, "the room of Opposing Force's props cooks");
        if (!game->ok)
            return;
        Game &g = *game;
        auto actor = [&](const char *name) -> const ActorState *
        {
            const std::uint32_t hash = nameHash(name);
            for (int i = 0; i < g.actors.count; ++i)
            {
                const std::uint16_t id = g.actors.states[i].name;
                if (g.actors.states[i].active && id != 0 && id < g.view.nameCount && g.view.nameHashes[id] == hash)
                    return &g.actors.states[i];
            }
            return nullptr;
        };
        const ActorState *stretcher = actor("stretcher"), *egg = actor("egg"), *box = actor("box"), *grunt = actor("grunt");
        check(stretcher != nullptr && egg != nullptr && box != nullptr && grunt != nullptr, "... each of them there");
        if (stretcher == nullptr || egg == nullptr || box == nullptr || grunt == nullptr)
            return;
        check(stretcher->kind == static_cast<std::uint8_t>(ActorKind::Cycler) && !stretcher->frozen,
              "a stretcher plays its sequence called null, which its model has");
        check(egg->kind == static_cast<std::uint8_t>(ActorKind::Cycler) && egg->frozen,
              "... an egg's null its model has not got: it holds still");
        check(box->kind == static_cast<std::uint8_t>(ActorKind::Cycler) && !box->frozen, "... a tool box plays its idle");
        check(grunt->kind == static_cast<std::uint8_t>(ActorKind::Pose) && grunt->body == 3 + 3 * 32,
              "a dead grunt of the player's side lies with his head and no gun");
        {
            // Opposing Force's dead, each in the pose its map names.
            const ActorState *zDead = actor("zdead"), *gDead = actor("gdead");
            auto posed = [&](const ActorState *who, const char *clip)
            {
                const ModelView *model = who != nullptr ? actorModel(g.actors, *who) : nullptr;
                return model != nullptr && who->kind == static_cast<std::uint8_t>(ActorKind::Pose) &&
                       who->clip == model->findClip(nameHash(clip));
            };
            check(posed(zDead, "dead_on_back"), "a dead zombie soldier's second pose is on his back");
            check(posed(gDead, "dead_on_side"), "a dead gonome lies in the pose its map says");
        }
        {
            // (hgrunt_opfor.mdl's guns: MP5, shotgun, SAW, then none; a
            // SAW's torso the second.)
            const ActorState *sawDead = actor("sawdead");
            check(sawDead != nullptr && sawDead->kind == static_cast<std::uint8_t>(ActorKind::Pose) &&
                      sawDead->body == 4 + 1 * 8 + 2 * 32,
                  "... one whose weapons are a SAW lies with it, in its torso");
        }
        {
            const ActorState *drill = actor("drill");
            check(drill != nullptr && drill->kind == static_cast<std::uint8_t>(ActorKind::DrillSergeant) &&
                      drill->body == 0,
                  "the drill sergeant holds nothing, whatever his map's body");
        }
        const ActorState *otis = actor("otis");
        check(otis != nullptr && otis->kind == static_cast<std::uint8_t>(ActorKind::Otis) && otis->body == 1 * 3 + 1,
              "Otis is himself: his second head, his gun drawn");
        const AiKind *kind = aiKindOf(static_cast<std::uint8_t>(ActorKind::Otis));
        check(kind != nullptr && kind->kind == static_cast<std::uint8_t>(ActorKind::Otis) &&
                  talk::isTalker(static_cast<std::uint8_t>(ActorKind::Otis)) &&
                  talk::voiceOf(static_cast<std::uint8_t>(ActorKind::Otis)) == kVoiceOtis,
              "... thinking as a guard does, with a voice of his own");
        const ActorState *otis2 = actor("otis2");
        check(otis2 != nullptr && otis2->body == 0,
              "... his first head where the map names none, his gun holstered where it says -1");
        if (kind != nullptr && otis != nullptr && kind->traceAttack != nullptr)
        {
            // (Barney's helmet: twenty off a bullet to it, which is then the
            // head's; less than that rings off.)
            AiMonster m{};
            const int at = static_cast<int>(otis - g.actors.states);
            AiCtx c = aiCtx(g.logic, g.player, at, m, *kind);
            AiDamage head{};
            head.group = 10;
            head.amount = 30;
            head.type = kDmgBullet;
            AiDamage chest = head, graze = head;
            chest.group = 2;
            graze.amount = 15;
            kind->traceAttack(c, head);
            kind->traceAttack(c, chest);
            kind->traceAttack(c, graze);
            check(head.group == kHitHead && head.amount == 10 && chest.amount == 15 && graze.amount == 0 &&
                      graze.graze,
                  "... his helmet takes twenty off a bullet to the head, and all of less; his vest half to the chest");
        }
        // A scientist in his clean suit: one of the scientists, in his own
        // model, his head the map's.
        const ActorState *clean = actor("clean");
        check(clean != nullptr && clean->kind == static_cast<std::uint8_t>(ActorKind::Scientist) && clean->body % 4 == 1 &&
                  clean->model < g.view.modelRefCount &&
                  std::string(g.view.modelRefs[clean->model].name) == "cleansuit_scientist",
              "a scientist in his clean suit is a scientist, in his own model, his head the map's");
        // The zombies of a soldier and a guard: zombies, in their own models;
        // the soldier a fifth tougher, as he first thinks.
        const ActorState *zsoldier = actor("zsoldier"), *zbarney = actor("zbarney");
        check(zsoldier != nullptr && zbarney != nullptr &&
                  zsoldier->kind == static_cast<std::uint8_t>(ActorKind::Zombie) &&
                  zbarney->kind == static_cast<std::uint8_t>(ActorKind::Zombie) && (zsoldier->item & kZombieSoldier) &&
                  !(zbarney->item & kZombieSoldier) &&
                  std::string(g.view.modelRefs[zsoldier->model].name) == "zombie_soldier" &&
                  std::string(g.view.modelRefs[zbarney->model].name) == "zombie_barney",
              "a soldier's and a guard's zombies are zombies, in their own models");
        // The soldiers of the player's side: a SAW and grenades, his head by
        // his gun (a bandana); a shotgun and a launcher, the commander's head.
        const ActorState *sawman = actor("sawman"), *shotman = actor("shotman");
        check(sawman != nullptr && shotman != nullptr && sawman->kind == static_cast<std::uint8_t>(ActorKind::GruntAlly),
              "two soldiers of the player's side are there, as such");
        if (sawman == nullptr || shotman == nullptr)
            return;
        check(sawman->body / 32 == 2 && (sawman->body / 8) % 4 == 1 && (sawman->body % 8 == 3 || sawman->body % 8 == 4) &&
                  (sawman->item & kGruntGrenades) && !(sawman->item & kGruntLauncher) && !(sawman->item & kPersonPreDisaster),
              "... a SAW, its torso, a bandana, and grenades -- and his item says nothing of following");
        check(shotman->body == 6 + 3 * 8 + 1 * 32 && (shotman->item & kGruntLauncher),
              "... a shotgun, its torso, the head the map names, and a launcher");
        {
            // (On a map cooked before format 144, the guns were counted none
            // first: the same soldier reads the same.)
            const int sawIndex = static_cast<int>(sawman - g.actors.states);
            AiMonster m{}; // (his gun is his body's: what he thinks is not asked)
            ActorState &me = g.actors.states[sawIndex];
            const std::uint8_t body = me.body;
            bool now = false, before = false, beforeNone = false;
            if (aiKindOf(me.kind) != nullptr)
            {
                AiCtx c = aiCtx(g.logic, g.player, sawIndex, m, *aiKindOf(me.kind));
                now = opfor::ally::saw(c) && opfor::ally::armed(c);
                g.actors.oldAllyGuns.value = true;
                me.body = static_cast<std::uint8_t>(body % 32 + 3 * 32);
                before = opfor::ally::saw(c) && opfor::ally::gunInBody(c, opfor::ally::kGunNone) == 0;
                me.body = static_cast<std::uint8_t>(body % 32);
                beforeNone = !opfor::ally::armed(c);
                g.actors.oldAllyGuns.value = false;
                me.body = body;
            }
            check(now && before && beforeNone, "... and on a map cooked before, whose guns had none first, the same");
        }
        int drops = 0, saws = 0;
        for (int i = 0; i < g.actors.count; ++i)
        {
            const ActorState &item = g.actors.states[i];
            if (item.kind == static_cast<std::uint8_t>(ActorKind::Item) && (item.flags & kActorDormant) &&
                item.pos[0] == shotman->pos[0] && item.pos[1] == shotman->pos[1])
                ++drops;
            if (item.kind == static_cast<std::uint8_t>(ActorKind::Item) && (item.flags & kActorDormant) &&
                item.pos[0] == sawman->pos[0] && item.pos[1] == sawman->pos[1])
                saws += (item.item & 0xFF) == static_cast<std::uint32_t>(ItemKind::M249) ? 1 : 100;
        }
        check(drops == 2, "... the shotgun's man has his gun and the launcher's grenades waiting where he stands");
        check(saws == 1, "... the SAW's, his M249 alone");
        const AiKind *allyKind = aiKindOf(static_cast<std::uint8_t>(ActorKind::GruntAlly));
        check(allyKind != nullptr && allyKind->followers == 6 && allyKind->kind == static_cast<std::uint8_t>(ActorKind::GruntAlly) &&
                  talk::voiceOf(static_cast<std::uint8_t>(ActorKind::GruntAlly)) == kVoiceAlly,
              "... thinking as one of them: six may follow, in their own voice");
        AiDamage helmet{};
        helmet.group = kHitHelmet;
        helmet.amount = 25;
        helmet.type = kDmgBullet;
        AiDamage blast = helmet;
        blast.group = kHitStomach;
        blast.type = kDmgBlast;
        blast.amount = 40;
        if (allyKind != nullptr)
        {
            // (traceAttack reads nothing of him but for a ricochet's sound.)
            AiMonster mind{};
            ActorState self = *shotman;
            AiCtx c{g.logic, g.player, g.actors, g.ai, 0, self, mind, *allyKind};
            allyKind->traceAttack(c, helmet);
            allyKind->traceAttack(c, blast);
        }
        check(helmet.group == kHitHead && helmet.amount == 5 && blast.amount == 20,
              "... his helmet takes twenty of a bullet, whatever his head; his vest half of a blast to the belly");
        // The loader: a generic in its own model, solid, that nothing hurts.
        const ActorState *loaderState = actor("loader");
        check(loaderState != nullptr && loaderState->kind == static_cast<std::uint8_t>(ActorKind::Generic) &&
                  (loaderState->item & kGenericUnhurt) && (loaderState->flags & kActorSolid) &&
                  std::string(g.view.modelRefs[loaderState->model].name) == "loader",
              "the loader is a generic in its own model, solid, that nothing hurts");
        // A monster_generic of the map's with spawnflag 256 (ofboot1's
        // recruit, c0a0d's): not that mark.
        const ActorState *recruit = actor("recruit");
        check(recruit != nullptr && recruit->kind == static_cast<std::uint8_t>(ActorKind::Generic) &&
                  !(recruit->item & kGenericUnhurt),
              "... a monster_generic with spawnflag 256 is not");
        // (Last: they think, and stir.)
        if (zsoldier != nullptr && zbarney != nullptr)
        {
            g.player.origin[2] = fxFromInt(5000); // (out of their way)
            for (int i = 0; i < 3; ++i)
                monstersTick(g.logic, g.player, 33);
            check(zsoldier->health * 5 == zbarney->health * 6, "... the soldier's with a fifth more health than the guard's");
        }
        if (loaderState != nullptr)
        {
            const int loaderIndex = static_cast<int>(loaderState - g.actors.states);
            const int before = loaderState->health;
            monsterHurt(g.logic, loaderIndex, 500, false);
            check(loaderState->health == before && loaderState->ai < kAiDying, "... a blow that would kill anything leaves it be");
        }
        if (recruit != nullptr)
        {
            const int before = recruit->health;
            monsterHurt(g.logic, static_cast<int>(recruit - g.actors.states), 5, false);
            check(recruit->health < before, "... the other generic is hurt");
        }
    }

    /// Their medic: his head and his hand from the map; a soldier hurt to 20
    /// calls him, and he walks over and heals him from what he carries; the
    /// player, while USE is held on him -- a tap is no heal.
    void testOpForMedic(const char *valve)
    {
        const std::string gearbox = std::string(valve) + "/../gearbox";
        if (!std::ifstream(gearbox + "/liblist.gam"))
        {
            std::printf("test_round39: no gearbox beside the game, its medic was not cooked\n");
            return;
        }
        BoxRoom room;
        room.extraEntities =
            entity("\"classname\" \"monster_human_medic_ally\"\n\"targetname\" \"doc\"\n\"head\" \"-1\"\n"
                   "\"weapons\" \"5\"\n\"origin\" \"-80 0 0\"\n") +
            entity("\"classname\" \"monster_human_medic_ally\"\n\"targetname\" \"doc2\"\n\"origin\" \"-80 80 0\"\n") +
            entity("\"classname\" \"monster_human_grunt_ally\"\n\"targetname\" \"hurt\"\n\"weapons\" \"1\"\n"
                   "\"origin\" \"80 0 0\"\n");
        auto game = cook(room, gearbox.c_str());
        check(game->ok, "the room of the medic cooks");
        if (!game->ok)
            return;
        Game &g = *game;
        auto find = [&](const char *name) -> int
        {
            const std::uint32_t hash = nameHash(name);
            for (int i = 0; i < g.actors.count; ++i)
            {
                const std::uint16_t id = g.actors.states[i].name;
                if (g.actors.states[i].active && id != 0 && id < g.view.nameCount && g.view.nameHashes[id] == hash)
                    return i;
            }
            return -1;
        };
        const int doc = find("doc"), doc2 = find("doc2"), hurt = find("hurt");
        check(doc >= 0 && doc2 >= 0 && hurt >= 0 && g.actors.states[doc].kind == static_cast<std::uint8_t>(ActorKind::MedicAlly),
              "a medic is there, as such");
        if (doc < 0 || doc2 < 0 || hurt < 0)
            return;
        check(g.actors.states[doc].body / 2 == 0 && g.actors.states[doc2].body == 2,
              "... his Desert Eagle in his hand (needle and pistol, the pistol); none named, a Glock and the first head");
        int glock = 0;
        for (int i = 0; i < g.actors.count; ++i)
        {
            const ActorState &item = g.actors.states[i];
            glock += item.kind == static_cast<std::uint8_t>(ActorKind::Item) && (item.flags & kActorDormant) &&
                     item.pos[0] == g.actors.states[doc2].pos[0] && item.pos[1] == g.actors.states[doc2].pos[1];
        }
        check(glock == 1, "... the Glock's man has it waiting where he stands; the Desert Eagle's none");
        // Out of the way: the player at the far corner, and still.
        g.player.origin[0] = fxFromInt(100);
        g.player.origin[1] = fxFromInt(100);
        g.player.origin[2] = fxFromInt(36);
        for (int i = 0; i < 15; ++i)
        {
            logicTick(g.logic, g.player, 33);
            monstersTick(g.logic, g.player, 33);
            g.drain();
        }
        const AiMonster *medicMind = aiFind(g.actors, doc);
        const AiMonster *hurtMind = aiFind(g.actors, hurt);
        check(medicMind != nullptr && hurtMind != nullptr && medicMind->vec1[0] > 0, "... and he has something to heal with");
        if (medicMind == nullptr || hurtMind == nullptr)
            return;
        const fx before = medicMind->vec1[0];
        g.actors.states[hurt].health = 15;
        for (int i = 0; i < 30 * 30 && g.actors.states[hurt].health < hurtMind->maxHealth; ++i)
        {
            logicTick(g.logic, g.player, 33);
            monstersTick(g.logic, g.player, 33);
            g.drain();
        }
        const AiMonster *healer = aiFind(g.actors, doc)->vec1[0] < before ? aiFind(g.actors, doc) : aiFind(g.actors, doc2);
        check(g.actors.states[hurt].health > 15 && healer->vec1[0] < before,
              "a soldier hurt to 15 calls a medic, who comes and heals him from what he carries");
        // The player: hurt, close, looking at him; a tap first, then USE held.
        const ActorState &medic = g.actors.states[doc2];
        g.player.health = 50;
        g.player.origin[0] = medic.pos[0] + fxFromInt(40);
        g.player.origin[1] = medic.pos[1];
        g.player.origin[2] = medic.pos[2] + fxFromInt(36);
        const fx eye[3] = {g.player.origin[0], g.player.origin[1], g.player.origin[2] + fxFromInt(28)};
        const fx toward[3] = {-kFxOne, 0, 0};
        personUse(g.logic, g.player, eye, toward);
        for (int i = 0; i < 30; ++i)
        {
            logicTick(g.logic, g.player, 33);
            monstersTick(g.logic, g.player, 33);
            g.drain();
        }
        check(g.player.health == 50, "... a tap on a medic heals nobody");
        personUse(g.logic, g.player, eye, toward);
        for (int i = 0; i < 60; ++i)
        {
            personHeld(g.logic, g.player, eye, toward);
            logicTick(g.logic, g.player, 33);
            monstersTick(g.logic, g.player, 33);
            g.drain();
        }
        check(g.player.health > 50 && g.player.health <= 60,
              "... held, he heals the player, about five a second");
    }

    /// The pipe wrench: lying about, it is one; in hand, a rested swing is
    /// the wrench's whole twenty; the big swing, wound a second and a half,
    /// is (1.5 x 20 + 25) halved.
    void testOpForWrench(const char *valve)
    {
        const std::string gearbox = std::string(valve) + "/../gearbox";
        if (!std::ifstream(gearbox + "/liblist.gam"))
        {
            std::printf("test_round39: no gearbox beside the game, its wrench was not cooked\n");
            return;
        }
        BoxRoom room;
        room.extraEntities =
            entity("\"classname\" \"monster_zombie\"\n\"targetname\" \"zed\"\n\"angles\" \"0 180 0\"\n"
                   "\"origin\" \"60 0 0\"\n") +
            entity("\"classname\" \"weapon_pipewrench\"\n\"origin\" \"-60 60 16\"\n");
        auto game = cook(room, gearbox.c_str());
        check(game->ok, "the room of the wrench cooks");
        if (!game->ok)
            return;
        Game &g = *game;
        int zed = -1;
        bool lying = false;
        for (int i = 0; i < g.actors.count; ++i)
        {
            const ActorState &a = g.actors.states[i];
            zed = a.kind == static_cast<std::uint8_t>(ActorKind::Zombie) ? i : zed;
            lying = lying || (a.kind == static_cast<std::uint8_t>(ActorKind::Item) &&
                              (a.item & 0xFF) == static_cast<std::uint32_t>(ItemKind::PipeWrench));
        }
        check(zed >= 0 && lying, "a zombie, and a wrench lying about as one");
        if (zed < 0)
            return;
        // (Its health as it first thinks; then it thinks no more.)
        g.player.origin[0] = fxFromInt(-100);
        g.player.origin[2] = fxFromInt(36);
        for (int i = 0; i < 3; ++i)
            monstersTick(g.logic, g.player, 33);
        Arsenal ars{};
        g.player.arsenal = &ars;
        giveWeapon(g.player, kWeaponPipeWrench);
        g.player.inv.current = kWeaponPipeWrench;
        g.player.origin[0] = fxFromInt(20);
        // (At his chest: a blow to the head is three of one.)
        const fx eye[3] = {g.player.origin[0], 0, g.player.origin[2] + fxFromInt(4)};
        const fx forward[3] = {kFxOne, 0, 0}, right[3] = {0, -kFxOne, 0}, up[3] = {0, 0, kFxOne};
        const int whole = g.actors.states[zed].health;
        WeaponState weapon;
        weaponsTick(g.logic, g.player, weapon, eye, forward, right, up, true, false, 33);
        const int afterSwing = g.actors.states[zed].health;
        check(whole - afterSwing == skillOpfor(skillLevelOf(g.logic)).plrPipewrench &&
                  weapon.anim != nullptr && std::string(weapon.anim).find("hit") != std::string::npos,
              "a rested swing of the wrench lands, for its whole twenty");
        // The big swing: wound from the moment the hand is ready, held a
        // second and a half, let go.
        bool wound = false;
        int held = 0;
        std::string last;
        for (int i = 0; i < 150 && last != "attackbighit" && last != "attackbigmiss"; ++i)
        {
            const bool hold = held < 45;
            weapon.anim = nullptr;
            weaponsTick(g.logic, g.player, weapon, eye, forward, right, up, false, false, 33, hold);
            if (weapon.anim != nullptr)
                last = weapon.anim;
            wound = wound || last == "attackbigwind";
            if (wound)
                ++held;
        }
        check(wound && last == "attackbighit", "... the big swing winds up, and lands");
        check(afterSwing - g.actors.states[zed].health == (45 * 33 * 20 / 1000 + 25) / 2,
              "... for (seconds wound x 20 + 25), halved");
    }

    /// The knife: lying about, it is one; in hand, every blow its whole
    /// ten, rested or not.
    void testOpForKnife(const char *valve)
    {
        const std::string gearbox = std::string(valve) + "/../gearbox";
        if (!std::ifstream(gearbox + "/liblist.gam"))
        {
            std::printf("test_round39: no gearbox beside the game, its knife was not cooked\n");
            return;
        }
        BoxRoom room;
        room.extraEntities =
            entity("\"classname\" \"monster_zombie\"\n\"angles\" \"0 180 0\"\n\"origin\" \"60 0 0\"\n") +
            entity("\"classname\" \"weapon_knife\"\n\"origin\" \"-60 60 16\"\n");
        auto game = cook(room, gearbox.c_str());
        check(game->ok, "the room of the knife cooks");
        if (!game->ok)
            return;
        Game &g = *game;
        int zed = -1;
        bool lying = false;
        for (int i = 0; i < g.actors.count; ++i)
        {
            const ActorState &a = g.actors.states[i];
            zed = a.kind == static_cast<std::uint8_t>(ActorKind::Zombie) ? i : zed;
            lying = lying || (a.kind == static_cast<std::uint8_t>(ActorKind::Item) &&
                              (a.item & 0xFF) == static_cast<std::uint32_t>(ItemKind::Knife));
        }
        check(zed >= 0 && lying, "a zombie, and a knife lying about as one");
        if (zed < 0)
            return;
        g.player.origin[0] = fxFromInt(-100);
        g.player.origin[2] = fxFromInt(36);
        for (int i = 0; i < 3; ++i)
            monstersTick(g.logic, g.player, 33);
        Arsenal ars{};
        g.player.arsenal = &ars;
        giveWeapon(g.player, kWeaponKnife);
        g.player.inv.current = kWeaponKnife;
        g.player.origin[0] = fxFromInt(20);
        const fx eye[3] = {g.player.origin[0], 0, g.player.origin[2] + fxFromInt(4)};
        const fx forward[3] = {kFxOne, 0, 0}, right[3] = {0, -kFxOne, 0}, up[3] = {0, 0, kFxOne};
        const int whole = g.actors.states[zed].health;
        WeaponState weapon;
        int blows = 0;
        for (int i = 0; i < 12; ++i)
            blows += (weaponsTick(g.logic, g.player, weapon, eye, forward, right, up, true, false, 33) & kWeaponHit) != 0;
        const int ten = skillOpfor(skillLevelOf(g.logic)).plrKnife;
        check(blows == 2 && whole - g.actors.states[zed].health == 2 * ten,
              "two blows in four tenths of a second, a quarter of one apart, each the knife's whole ten");
    }

    /// The Desert Eagle: lying about, it is one, and it comes loaded; a shot
    /// is its .357's; the other trigger puts its laser on and off; empty, it
    /// takes the .357's rounds. Otis has one to drop.
    /// The game's rope, as its own maths has it, in doubles: a jolt on the
    /// point above its end, and where its end is, across, each step of
    /// play. Samples top first (the top fixed, the end five times as
    /// heavy), springs of 2500 between them with a tenth of their closing
    /// speed against them, a fall of 50, and a slowing of the whole speed
    /// going up or a 25th of it going down. Each step is 0.025 of its own
    /// time, its four slopes taken over 0.0125, 0.0125, 0.0125 and 0.025,
    /// and 0.007 of a second of play. Or (`every` above 0) the push on
    /// point `at` again each `every` seconds of play until `until`, and
    /// where point `watch` is: as a player on it pushes, a frame at a time.
    std::vector<double> gameRopeSwing(const std::vector<double> &lengths, double force, double seconds,
                                      std::size_t at = 0, double every = 0, double until = 0, std::size_t watch = 0)
    {
        struct Point
        {
            double p[3], v[3];
        };
        const std::size_t count = lengths.size() + 1;
        at = at == 0 ? count - 2 : at;
        watch = watch == 0 ? count - 1 : watch;
        std::vector<Point> now(count);
        std::vector<double> light(count, 1.0); // (one over the mass)
        light[0] = 0;
        light[count - 1] = 0.2;
        double z = 0;
        for (std::size_t n = 0; n < count; ++n)
        {
            now[n] = Point{{0, 0, z}, {0, 0, 0}};
            z -= n < lengths.size() ? lengths[n] : 0;
        }
        auto forces = [&](const std::vector<Point> &s, std::vector<std::array<double, 3>> &f, double push)
        {
            for (std::size_t n = 0; n < count; ++n)
            {
                f[n] = {0, 0, light[n] != 0 ? -50 / light[n] : 0};
                const double against = s[n].v[2] <= 0 ? 0.04 : 1.0;
                for (int k = 0; k < 3; ++k)
                    f[n][k] -= s[n].v[k] * against;
            }
            f[at][0] += push;
            for (std::size_t n = 0; n + 1 < count; ++n)
            {
                double d[3], dv[3], length = 0, closing = 0;
                for (int k = 0; k < 3; ++k)
                {
                    d[k] = s[n].p[k] - s[n + 1].p[k];
                    dv[k] = s[n].v[k] - s[n + 1].v[k];
                    length += d[k] * d[k];
                }
                length = std::sqrt(length);
                for (int k = 0; k < 3; ++k)
                    closing += dv[k] * d[k];
                const double pull = -((closing * 0.1) / length + (length - lengths[n]) * 2500);
                for (int k = 0; k < 3; ++k)
                {
                    f[n][k] += pull * d[k] / length;
                    f[n + 1][k] -= pull * d[k] / length;
                }
            }
        };
        std::vector<double> across;
        std::vector<std::array<double, 3>> f(count);
        const double spans[4] = {0.0125, 0.0125, 0.0125, 0.025};
        const double weights[4] = {1, 2, 2, 1};
        for (int step = 0; step < static_cast<int>(seconds / 0.007); ++step)
        {
            std::vector<Point> trial = now, sumP(count, Point{{0, 0, 0}, {0, 0, 0}});
            const double t = step * 0.007;
            const bool pushed = step == 0 || (every > 0 && t < until &&
                                              std::floor(t / every) != std::floor((t - 0.007) / every));
            for (int stage = 0; stage < 4; ++stage)
            {
                forces(stage == 0 ? now : trial, f, stage == 0 && pushed ? force : 0);
                const std::vector<Point> from = stage == 0 ? now : trial;
                for (std::size_t n = 0; n < count; ++n)
                {
                    for (int k = 0; k < 3; ++k)
                    {
                        const double dv = light[n] * f[n][k] * spans[stage], dp = from[n].v[k] * spans[stage];
                        sumP[n].v[k] += dv * weights[stage] / 6;
                        sumP[n].p[k] += dp * weights[stage] / 6;
                        trial[n].v[k] = now[n].v[k] + dv;
                        trial[n].p[k] = now[n].p[k] + dp;
                    }
                }
            }
            for (std::size_t n = 0; n < count; ++n)
            {
                for (int k = 0; k < 3; ++k)
                {
                    now[n].p[k] += sumP[n].p[k];
                    now[n].v[k] += sumP[n].v[k];
                }
            }
            across.push_back(now[watch].p[0]);
        }
        return across;
    }

    /// Opposing Force's live wire: cooked with its models and how long
    /// their segments are; hung, swinging as the game's does when jolted,
    /// sparking at its end, shocking the player there, and off when used.
    void testOpForWire(const char *valve)
    {
        auto fxToDouble = [](fx v) { return static_cast<double>(v) / kFxOne; };
        const std::string gearbox = std::string(valve) + "/../gearbox";
        if (!std::ifstream(gearbox + "/liblist.gam"))
        {
            std::printf("test_round39: no gearbox beside the game, its wire was not cooked\n");
            return;
        }
        BoxRoom room;
        room.extraEntities =
            entity("\"classname\" \"env_electrified_wire\"\n\"targetname\" \"live\"\n\"segments\" \"8\"\n"
                   "\"bodymodel\" \"models/wire_blue8.mdl\"\n\"endingmodel\" \"models/wire_copper8.mdl\"\n"
                   "\"sparkfrequency\" \"3\"\n\"bodysparkfrequency\" \"0\"\n\"lightningfrequency\" \"0\"\n"
                   "\"xforce\" \"25000\"\n\"yforce\" \"25000\"\n\"zforce\" \"25000\"\n\"origin\" \"-80 80 120\"\n") +
            entity("\"classname\" \"env_electrified_wire\"\n\"segments\" \"8\"\n"
                   "\"bodymodel\" \"models/wire_red16.mdl\"\n\"endingmodel\" \"models/wire_copper16.mdl\"\n"
                   "\"sparkfrequency\" \"0\"\n\"origin\" \"80 -80 126\"\n");
        auto game = cook(room, gearbox.c_str());
        check(game->ok, "the room of the live wire cooks");
        if (!game->ok)
            return;
        Game &g = *game;
        int live = -1, still = -1;
        for (int i = 0; i < g.logic.recordCount; ++i)
        {
            const LogicRecord &r = g.logic.records[i];
            if (r.kind != static_cast<std::uint8_t>(LogicKind::Wire))
                continue;
            (((r.extra[1] >> kWireTipShift) & 0xFF) != 0 ? live : still) = i;
        }
        check(live >= 0 && still >= 0, "both wires are cooked");
        if (live < 0 || still < 0)
            return;
        const LogicRecord &wire = g.logic.records[live];
        auto modelName = [&](std::uint32_t ref)
        { return ref > 0 && ref <= g.view.modelRefCount ? std::string(g.view.modelRefs[ref - 1].name) : std::string(); };
        check((wire.extra[1] & kWireSegments) == 8 && ((wire.extra[1] >> kWireTipShift) & 0xFF) == 3 &&
                  modelName(wire.extra[0] & 0xFFFF) == "wire_blue8" && modelName(wire.extra[0] >> 16) == "wire_copper8" &&
                  wire.extra[3] == (250u | 250u << 10 | 250u << 20),
              "... its segments, how often its end sparks, its models and its jolt");
        // (A segment of the "8" models is 7.6 units: their bones'.)
        const int body = static_cast<int>(wire.extra[2] & 0xFFFF), ending = static_cast<int>(wire.extra[2] >> 16);
        const int red = static_cast<int>(g.logic.records[still].extra[2] & 0xFFFF);
        check(body >= 120 && body <= 124 && ending >= 120 && ending <= 124 && red >= 244 && red <= 250,
              "... and how long their segments are, by the models");

        // Hung: the still one straight down, its end as far below its top
        // as the game's springs let it down -- its segments, and what each
        // holds of the points below it over their 2500 -- after a second and
        // a half.
        g.player.origin[0] = 0;
        g.player.origin[1] = 0;
        g.player.origin[2] = fxFromInt(36);
        g.player.health = 100;
        for (int t = 0; t < 45; ++t)
            monstersTick(g.logic, g.player, 33);
        const fx *still8 = expansionHooks.wirePoints != nullptr ? expansionHooks.wirePoints(g.logic, still) : nullptr;
        check(still8 != nullptr, "the opfor family keeps the wire's points");
        if (still8 == nullptr)
            return;
        double hangs = 7 * red / 16.0 + (g.logic.records[still].extra[2] >> 16) / 16.0;
        for (int n = 0; n < 8; ++n)
            hangs += (50.0 * (7 - n) + 250) / 2500;
        const double drop = fxToDouble(g.logic.records[still].move[2] - still8[8 * 3 + 2]);
        check(std::fabs(drop - hangs) < 0.5 && std::abs(still8[8 * 3] - g.logic.records[still].move[0]) < fxFromInt(1),
              "... the still one hangs straight, as far down as the game's");
        check(g.player.health == 100, "... the player, away from them, is not shocked");

        // Its end sparks and is jolted: within five seconds it has swung out.
        const fx *p = expansionHooks.wirePoints(g.logic, live);
        double most = 0;
        for (int t = 0; t < 150; ++t)
        {
            monstersTick(g.logic, g.player, 33);
            const double out = std::hypot(fxToDouble(p[8 * 3] - wire.move[0]), fxToDouble(p[8 * 3 + 1] - wire.move[1]));
            most = std::max(most, out);
        }
        check(most > 2.0 && most < 60.0, "the live one's end swings as it sparks");

        // The player at its end is shocked: fifteen a half second.
        for (int k = 0; k < 3; ++k)
            g.player.origin[k] = p[7 * 3 + k];
        g.player.origin[2] -= fxFromInt(20);
        monstersTick(g.logic, g.player, 33);
        const int once = g.player.health;
        for (int t = 0; t < 10; ++t)
            monstersTick(g.logic, g.player, 33);
        const int still15 = g.player.health;
        for (int t = 0; t < 6; ++t)
        {
            for (int k = 0; k < 2; ++k)
                g.player.origin[k] = p[7 * 3 + k];
            monstersTick(g.logic, g.player, 33);
        }
        check(once < 100 && still15 == once && g.player.health < once,
              "the player at its end is shocked, again only after a half second");

        // Used, it is off: no more shock.
        g.player.health = 100;
        logicUse(g.logic, g.player, live, kUseToggle, 0);
        for (int t = 0; t < 30; ++t)
        {
            for (int k = 0; k < 2; ++k)
                g.player.origin[k] = p[7 * 3 + k];
            monstersTick(g.logic, g.player, 33);
        }
        check(g.player.health == 100, "... used, it is off");

        // The swing a jolt gives, against the game's own maths: an 8-unit
        // wire of eight, pushed across with 25000 at its point above its end.
        {
            const std::vector<double> lengths(8, 7.6);
            const std::vector<double> game8 = gameRopeSwing(lengths, 25000, 3.0);
            double gameMost = 0, gameAt = 0;
            for (std::size_t s = 0; s < game8.size(); ++s)
            {
                if (std::fabs(game8[s]) > gameMost)
                {
                    gameMost = std::fabs(game8[s]);
                    gameAt = (s + 1) * 0.007;
                }
            }
            LogicRecord r{};
            r.kind = static_cast<std::uint8_t>(LogicKind::Wire);
            r.extra[1] = 8;
            r.extra[2] = 122u | 122u << 16;
            LogicState s{};
            LogicWorld w;
            w.records = &r;
            w.states = &s;
            w.recordCount = 1;
            opfor::wire::hang(w, 0);
            fx(*q)[3] = opfor::wire::points + s.bits;
            fx(*was)[3] = opfor::wire::before + s.bits;
            was[7][0] -= 250 * opfor::wire::kJolt;
            double ourMost = 0, ourAt = 0;
            for (int step = 0; step < 150; ++step)
            {
                opfor::wire::step(w, r, q, was);
                const double out = std::fabs(fxToDouble(q[8][0]));
                if (out > ourMost)
                {
                    ourMost = out;
                    ourAt = (step + 1) * 0.02;
                }
            }
            std::printf("test_round39: a jolt of 25000 swings the game's end %.1f units out at %.2f s, ours %.1f at %.2f s\n",
                        gameMost, gameAt, ourMost, ourAt);
            check(ourMost > gameMost * 0.7 && ourMost < gameMost * 1.3 && ourAt > gameAt * 0.65 && ourAt < gameAt * 1.35,
                  "a jolt swings the wire's end about as far, and as soon, as the game's");
        }
    }

    /// Opposing Force's rope, the player on it: taken hold of at its fifth
    /// segment at the highest, pushed by the speed they came at it, heard;
    /// slid down and climbed up, never above its fifth; slid off its end,
    /// and not taken hold of again for two seconds; pushed as the game's is
    /// by a player on it, creaking as it swings; jumped off the way it
    /// goes, up and forward. And cooked: its models, its creaks, and no
    /// hold on one its map says nobody may take.
    void testOpForRope(const char *valve)
    {
        auto fxToDouble = [](fx v) { return static_cast<double>(v) / kFxOne; };
        // (Eighteen segments of 16 units, from 400 up: as ofboot3's.)
        LogicRecord r{};
        r.kind = static_cast<std::uint8_t>(LogicKind::Wire);
        r.move[2] = fxFromInt(400);
        r.extra[1] = 18;
        r.extra[2] = 256u | 256u << 16;
        r.extra[3] = kWireCreaks;
        LogicState s{};
        LogicWorld w;
        SoundQueue heard;
        w.records = &r;
        w.states = &s;
        w.recordCount = 1;
        w.heard = &heard;
        PlayerState player;
        player.health = 100;
        player.origin[0] = fxFromInt(2000);
        const MoveWorld nowhere{};
        int creaks = 0, grabs = 0;
        auto frame = [&](int forward, const fx *look, bool jump)
        {
            MoveCommand cmd;
            cmd.forward = forward;
            cmd.jump = jump;
            for (int k = 0; k < 3; ++k)
                cmd.viewForward[k] = look[k];
            // (The move first, then the rope: as the game's frame has them.)
            if (player.rope.value.hanging)
                playerMove(player, cmd, nowhere, kPlayerTick);
            heard.count = 0;
            opfor::wire::tick(w, player, 0, 33);
            for (int i = 0; i < heard.count; ++i)
            {
                const auto sound = static_cast<CommonSound>(heard.events[i].sound);
                creaks += sound >= CommonSound::RopeCreak1 && sound <= CommonSound::RopeCreak3;
                grabs += sound == CommonSound::RopeGrab;
            }
        };
        const fx ahead[3] = {kFxOne, 0, 0};
        const fx down[3] = {fxFromDouble(0.5), 0, fxFromDouble(-0.866)};
        const fx up[3] = {fxFromDouble(0.5), 0, fxFromDouble(0.866)};
        for (int t = 0; t < 30; ++t)
            frame(0, ahead, false);
        fx(*p)[3] = opfor::wire::points + s.bits;
        fx(*was)[3] = opfor::wire::before + s.bits;
        check(s.hurt == 1 && s.base[0] == 0 && !player.rope.value.hanging, "the rope hangs, nobody on it");

        // Touched by its third point, coming at it: its fifth segment held.
        for (int k = 0; k < 3; ++k)
            player.origin[k] = p[2][k];
        player.velocity[0] = fxFromInt(100);
        frame(0, ahead, false);
        check(s.base[0] == 5 && player.rope.value.rope == 1 && player.rope.value.hanging && grabs == 1 &&
                  player.velocity[0] == 0 && std::abs(player.origin[2] - p[4][2]) < fxFromInt(1) &&
                  p[4][0] - was[4][0] > fxFromInt(1),
              "touched at its top, it is held at its fifth segment, heard, and pushed by the player's speed");

        // Slid down a second (the first frame only readies them): 128
        // units a second.
        for (int t = 0; t < 60; ++t)
            frame(0, ahead, false);
        const fx before = player.origin[2];
        for (int t = 0; t < 31; ++t)
            frame(1, down, false);
        const double slid = fxToDouble(before - player.origin[2]);
        check(slid > 120 && slid < 130 && s.base[0] == 12, "forward, looking down, slides down 128 units a second");
        // Climbed for two seconds: no higher than its fifth segment.
        for (int t = 0; t < 60; ++t)
            frame(1, up, false);
        check(s.base[0] == 4 || s.base[0] == 5, "forward, looking up, climbs: no higher than its fifth segment");
        // Back, looking up, slides down: off its end.
        int off = -1;
        for (int t = 0; t < 120 && off < 0; ++t)
        {
            frame(-1, up, false);
            off = s.base[0] == 0 ? t : -1;
        }
        check(off > 45 && off < 60 && player.rope.value.rope == 0 && !player.rope.value.hanging,
              "back, looking up, slides down, and off its end");
        // Not taken hold of for two seconds after. (Touched four points
        // below the tenth, it is the tenth they hold: the highest touched.)
        int again = -1;
        for (int t = 0; t < 120 && again < 0; ++t)
        {
            for (int k = 0; k < 3; ++k)
            {
                player.origin[k] = p[13][k];
                player.velocity[k] = 0;
            }
            frame(0, ahead, false);
            again = s.base[0] != 0 ? t : -1;
        }
        check(again >= 58 && again <= 62 && s.base[0] == 10, "... and taken hold of again only two seconds after");

        // Pushed ahead for a second, as the game's (its 20000 a frame of 30
        // a second, for 18 segments of 26): how far it swings out.
        for (int t = 0; t < 90; ++t)
            frame(0, ahead, false);
        creaks = 0;
        double ours = 0;
        for (int t = 0; t < 90; ++t)
        {
            frame(t < 30 ? 1 : 0, ahead, false);
            ours = std::max(ours, fxToDouble(p[9][0]));
        }
        const std::vector<double> game =
            gameRopeSwing(std::vector<double>(18, 16.0), 20000 * 18 / 26.0, 3.0, 9, 1 / 30.0, 1.0, 9);
        double gameMost = 0;
        for (double x : game)
            gameMost = std::max(gameMost, x);
        std::printf("test_round39: a player pushing a rope for a second swings the game's %.1f units out, ours %.1f\n",
                    gameMost, ours);
        check(ours > gameMost * 0.7 && ours < gameMost * 1.3, "a push swings the rope about as far as the game's");
        check(creaks >= 1 && creaks <= 3, "it creaks as it swings, one creak at a time");

        // Saved as it swings, the player on it, and laid back over a console
        // started afresh (no wire's points, nobody's keys): it swings on, and
        // they with it, as it would have.
        {
            const auto hooked = expansionHooks.wireArrays;
            expansionHooks.wireArrays = &opfor::wire::arraysHook;
            const std::vector<std::uint8_t> saved = takeMapState(w, player, 9);
            const std::vector<std::uint8_t> older = takeMapState(w, player, 9, hldata::detail::kStateBeforeCarried);
            auto swing = [&]
            {
                std::vector<fx> track;
                for (int t = 0; t < 45; ++t)
                {
                    frame(t < 15 ? 1 : 0, ahead, false);
                    track.insert(track.end(), {p[17][0], p[17][2], player.origin[0], player.origin[2], s.base[0]});
                }
                return track;
            };
            const std::vector<fx> straight = swing();
            auto afresh = [&](const std::vector<std::uint8_t> &from)
            {
                std::memset(opfor::wire::points, 0, sizeof(opfor::wire::points));
                std::memset(opfor::wire::before, 0, sizeof(opfor::wire::before));
                s = LogicState{};
                player = PlayerState{};
                return layMapState(from.data(), from.size(), w, player, 9);
            };
            const bool laidOlder = afresh(older);
            check(laidOlder && player.rope.value.hanging && swing() == straight,
                  "a save of version 12 keeps a rope's swing too, and is laid back with it");
            const bool laid = afresh(saved);
            const std::vector<fx> again = swing();
            check(laid && player.rope.value.hanging && again == straight,
                  "saved as it swings, the player on it, and loaded afresh: it swings on, and they with it");
            expansionHooks.wireArrays = hooked;
        }

        // Jumped off as it swings: its way, up and forward.
        for (int t = 0; t < 8; ++t)
            frame(1, ahead, false);
        const fx going[3] = {p[9][0] - was[9][0], p[9][1] - was[9][1], p[9][2] - was[9][2]};
        player.jumpHeld = false;
        frame(0, ahead, true);
        const double length = std::sqrt(fxToDouble(going[0]) * fxToDouble(going[0]) +
                                         fxToDouble(going[1]) * fxToDouble(going[1]) +
                                         fxToDouble(going[2]) * fxToDouble(going[2]));
        double off3[3], dot = 0;
        for (int k = 0; k < 3; ++k)
        {
            off3[k] = fxToDouble(player.velocity[k]) - (k == 0 ? 150 : (k == 2 ? 165 : 0));
            dot += off3[k] * fxToDouble(going[k]) / length;
        }
        check(s.base[0] == 0 && !player.rope.value.hanging && length > 0 && dot > 198 && dot < 202 &&
                  std::hypot(off3[0], off3[1], off3[2]) < 202,
              "jumped off: 200 the way it goes, 165 up and 150 forward");

        // Taken from it (a teleport, another map): let go of.
        for (int t = 0; t < 70; ++t)
        {
            player.origin[0] = fxFromInt(2000);
            frame(0, ahead, false);
        }
        for (int k = 0; k < 3; ++k)
        {
            player.origin[k] = p[13][k];
            player.velocity[k] = 0;
        }
        frame(0, ahead, false);
        const bool retaken = s.base[0] == 10;
        player.origin[0] += fxFromInt(200);
        frame(0, ahead, false);
        check(retaken && s.base[0] == 0 && player.rope.value.rope == 0 && !player.rope.value.hanging &&
                  player.origin[0] - p[9][0] > fxFromInt(150),
              "taken from where it holds them, they are let go of");

        // One nobody may take hold of.
        LogicRecord fixed = r;
        fixed.extra[3] |= kWireNoHold;
        LogicState fixedState{};
        w.records = &fixed;
        w.states = &fixedState;
        player.origin[0] = fxFromInt(2000);
        frame(0, ahead, false);
        p = opfor::wire::points + fixedState.bits;
        for (int t = 0; t < 10; ++t)
        {
            for (int k = 0; k < 3; ++k)
                player.origin[k] = p[9][k];
            frame(0, ahead, false);
        }
        check(fixedState.base[0] == 0 && !player.rope.value.hanging, "one its map says nobody may hold is not held");

        const std::string gearbox = std::string(valve != nullptr ? valve : "") + "/../gearbox";
        if (valve == nullptr || !std::ifstream(gearbox + "/liblist.gam"))
        {
            std::printf("test_round39: no gearbox beside the game, its rope was not cooked\n");
            return;
        }
        BoxRoom room;
        room.extraEntities =
            entity("\"classname\" \"env_rope\"\n\"segments\" \"18\"\n\"origin\" \"-80 80 120\"\n") +
            entity("\"classname\" \"env_rope\"\n\"segments\" \"6\"\n\"disable\" \"1\"\n"
                   "\"bodymodel\" \"models/rope32.mdl\"\n\"endingmodel\" \"models/rope32.mdl\"\n"
                   "\"origin\" \"80 -80 120\"\n") +
            entity("\"classname\" \"env_electrified_wire\"\n\"segments\" \"8\"\n\"sparkfrequency\" \"3\"\n"
                   "\"xforce\" \"1000\"\n\"origin\" \"0 0 120\"\n");
        auto cooked = cook(room, gearbox.c_str());
        check(cooked->ok, "the room of the ropes cooks");
        if (!cooked->ok)
            return;
        Game &g = *cooked;
        int ropes = 0, held = 0, creaking = 0, sparkless = 0;
        for (int i = 0; i < g.logic.recordCount; ++i)
        {
            const LogicRecord &rope = g.logic.records[i];
            if (rope.kind != static_cast<std::uint8_t>(LogicKind::Wire))
                continue;
            ++ropes;
            held += (rope.extra[3] & kWireNoHold) == 0;
            creaking += (rope.extra[3] & kWireCreaks) != 0;
            sparkless += (rope.extra[1] & ~kWireSegments) == 0 && (rope.extra[3] & 0x3FFFFFFFu) == 0;
            check(rope.extra[0] != 0 && (rope.extra[2] & 0xFFFF) > 0, "a rope is cooked with its models, as long as they are");
        }
        check(ropes == 3 && held == 2 && creaking == 2 && sparkless == 2,
              "the ropes creak and never spark; the one its map says nobody may hold is not held, the wire is");
        check(std::string(g.view.sound(static_cast<std::uint32_t>(CommonSound::RopeGrab)).name).find("grab_rope") !=
                  std::string::npos,
              "... and the map keeps the sound of a rope taken hold of");
    }

    /// Opposing Force's blower cannon: cooked with what it fires and how it
    /// aims; used, its shock roach's bolts fly -- at the height the game's
    /// sends them, its offset's turned over -- and kill the guard it is set
    /// at, each heard landing; used again, it stops. One that fires once a
    /// use, at an info_target, fires once.
    void testOpForCannon(const char *valve)
    {
        const std::string gearbox = std::string(valve) + "/../gearbox";
        if (!std::ifstream(gearbox + "/liblist.gam"))
        {
            std::printf("test_round39: no gearbox beside the game, its blower cannon was not cooked\n");
            return;
        }
        // (The cannon 100 up, the guard 200 away on the floor: aimed 164
        // above his feet, the game's bolt goes as far below that line as it
        // goes above, and meets him about his middle.)
        BoxRoom room;
        room.extraEntities =
            entity("\"classname\" \"env_blowercannon\"\n\"targetname\" \"guns\"\n\"target\" \"barn\"\n"
                   "\"weaptype\" \"3\"\n\"firetype\" \"1\"\n\"zoffset\" \"164\"\n\"delay\" \"0.3\"\n"
                   "\"origin\" \"-100 -40 100\"\n") +
            entity("\"classname\" \"monster_barney\"\n\"targetname\" \"barn\"\n\"angle\" \"180\"\n"
                   "\"origin\" \"100 -40 0\"\n") +
            entity("\"classname\" \"env_blowercannon\"\n\"targetname\" \"once\"\n\"target\" \"spot\"\n"
                   "\"weaptype\" \"3\"\n\"firetype\" \"2\"\n\"delay\" \"0.1\"\n\"origin\" \"-100 80 100\"\n") +
            entity("\"classname\" \"info_target\"\n\"targetname\" \"spot\"\n\"origin\" \"100 80 100\"\n") +
            // (Two that fire nothing here, of6a5's delay 0 and none at all.)
            entity("\"classname\" \"env_blowercannon\"\n\"targetname\" \"zero\"\n\"target\" \"spot\"\n"
                   "\"weaptype\" \"1\"\n\"delay\" \"0\"\n\"origin\" \"-100 120 100\"\n") +
            entity("\"classname\" \"env_blowercannon\"\n\"targetname\" \"unset\"\n\"target\" \"spot\"\n"
                   "\"weaptype\" \"2\"\n\"origin\" \"-100 160 100\"\n");
        auto game = cook(room, gearbox.c_str());
        check(game->ok, "the room of the blower cannons cooks");
        if (!game->ok)
            return;
        Game &g = *game;
        int guns = -1, once = -1, barney = -1, zero = -1, unset = -1;
        for (int i = 0; i < g.logic.recordCount; ++i)
        {
            const LogicRecord &r = g.logic.records[i];
            if (r.kind != static_cast<std::uint8_t>(LogicKind::BlowerCannon))
                continue;
            if ((r.extra[0] & 0xFF) == kCannonSporeRocket)
                zero = i;
            else if ((r.extra[0] & 0xFF) == kCannonSporeGrenade)
                unset = i;
            else
                ((r.extra[0] & kCannonOnce) ? once : guns) = i;
        }
        check(zero >= 0 && unset >= 0 && g.logic.records[zero].extra[3] == 1000 &&
                  g.logic.records[unset].extra[3] == 1000,
              "a cannon's delay of nothing, or none, is a second, as the game's");
        for (int i = 0; i < g.actors.count; ++i)
            barney = g.actors.states[i].kind == static_cast<std::uint8_t>(ActorKind::Guard) ? i : barney;
        check(guns >= 0 && once >= 0 && barney >= 0, "both cannons and the guard are cooked");
        if (guns < 0 || once < 0 || barney < 0)
            return;
        const LogicRecord &gun = g.logic.records[guns], &single = g.logic.records[once];
        check((gun.extra[0] & 0xFF) == kCannonShockBeam && static_cast<std::int32_t>(gun.extra[1]) == 164 &&
                  gun.extra[3] == 300 && gun.delayMs == 0 && !(gun.extra[2] & 2) && (single.extra[2] & 2) &&
                  single.mins[0] == 100 && single.mins[2] == 100,
              "... what they fire, how high, how often, and the place one aims at");
        check(g.view.commonSounds != nullptr && g.view.commonSounds[static_cast<int>(CommonSound::ShockImpact)].rate != 0,
              "... their map keeps their bolts' landing");
        auto bolts = [&]()
        {
            int n = 0;
            for (const Projectile &shot : g.actors.shots)
                n += shot.active && shot.kind == kShotShockBeam ? 1 : 0;
            return n;
        };
        // Nothing till used.
        g.player.origin[0] = fxFromInt(-100);
        g.player.origin[1] = fxFromInt(-100);
        g.player.origin[2] = fxFromInt(36);
        for (int t = 0; t < 20; ++t)
            monstersTick(g.logic, g.player, 33);
        check(bolts() == 0, "a cannon not used fires nothing");
        logicUse(g.logic, g.player, guns, kUseToggle, 0);
        int most = 0;
        for (int t = 0; t < 90 && g.actors.states[barney].ai < kAiDying; ++t)
        {
            monstersTick(g.logic, g.player, 33);
            most = std::max(most, bolts());
            g.drain();
        }
        check(most > 0 && g.actors.states[barney].ai >= kAiDying, "used, its bolts kill the guard it is set at");
        check(g.times(CommonSound::ShockImpact) > 0 && g.player.health == 100,
              "... each heard landing, and the player beside it untouched");
        logicUse(g.logic, g.player, guns, kUseToggle, 0);
        for (int t = 0; t < 10; ++t)
            monstersTick(g.logic, g.player, 33);
        for (int t = 0; t < 30; ++t)
        {
            monstersTick(g.logic, g.player, 33);
            check(bolts() == 0, "used again, it stops");
            if (bolts() != 0)
                break;
        }
        // The one that fires once: a single bolt, at the place.
        logicUse(g.logic, g.player, once, kUseToggle, 0);
        int fired = 0, before = 0;
        for (int t = 0; t < 60; ++t)
        {
            monstersTick(g.logic, g.player, 33);
            const int now = bolts();
            fired += now > before ? now - before : 0;
            before = now;
        }
        check(fired == 1, "one that fires once a use fires once");
    }

    /// Opposing Force's soldiers of the player's side, three in a squad: a
    /// blow that takes all of one's health at once tells the others with
    /// no enemy -- a monster's, it is theirs, last seen where it stands; the
    /// player's, he is hated. A lesser blow tells nobody.
    void testOpForSquadAlert(const char *valve)
    {
        const std::string gearbox = std::string(valve) + "/../gearbox";
        if (!std::ifstream(gearbox + "/liblist.gam"))
        {
            std::printf("test_round39: no gearbox beside the game, its squad was not cooked\n");
            return;
        }
        BoxRoom room;
        room.mins[0] = -600;
        room.maxs[0] = 600;
        room.maxs[1] = 400;
        BrushBox pillar;
        pillar.mins[0] = -280;
        pillar.mins[1] = 150;
        pillar.maxs[0] = -120;
        pillar.maxs[1] = 210;
        pillar.maxs[2] = 128;
        room.brushes.push_back(pillar);
        room.extraEntities =
            entity("\"classname\" \"monster_zombie\"\n\"angles\" \"0 0 0\"\n\"origin\" \"300 0 0\"\n") +
            entity("\"classname\" \"monster_human_grunt_ally\"\n\"angles\" \"0 180 0\"\n\"origin\" \"-200 -80 0\"\n") +
            entity("\"classname\" \"monster_human_grunt_ally\"\n\"angles\" \"0 180 0\"\n\"origin\" \"-200 0 0\"\n") +
            entity("\"classname\" \"monster_human_grunt_ally\"\n\"angles\" \"0 180 0\"\n\"origin\" \"-200 80 0\"\n");
        auto game = cook(room, gearbox.c_str());
        check(game->ok, "the room of the squad cooks");
        if (!game->ok)
            return;
        Game &g = *game;
        int zed = -1, allies[3] = {-1, -1, -1}, n = 0;
        for (int i = 0; i < g.actors.count; ++i)
        {
            const ActorState &a = g.actors.states[i];
            zed = a.kind == static_cast<std::uint8_t>(ActorKind::Zombie) ? i : zed;
            if (a.kind == static_cast<std::uint8_t>(ActorKind::GruntAlly) && n < 3)
                allies[n++] = i;
        }
        check(zed >= 0 && n == 3, "a zombie and three soldiers of the player's side");
        if (zed < 0 || n < 3)
            return;
        g.player.origin[0] = fxFromInt(-500);
        g.player.origin[2] = fxFromInt(36);
        AiMonster *m[3] = {aiOf(g.actors, allies[0]), aiOf(g.actors, allies[1]), aiOf(g.actors, allies[2])};
        if (m[0] == nullptr || m[1] == nullptr || m[2] == nullptr)
            return;
        for (int i = 0; i < 60 && !(m[0]->started && m[1]->started && m[2]->started); ++i)
        {
            logicTick(g.logic, g.player, 33);
            monstersTick(g.logic, g.player, 33);
            g.drain();
        }
        check(m[0]->squadLeader != kAiNone && m[0]->squadLeader == m[1]->squadLeader && m[1]->squadLeader == m[2]->squadLeader,
              "... the three of one squad");
        if (m[0]->squadLeader == kAiNone)
            return;
        // (The leader the one left at the end: his death breaks the squad.)
        for (int i = 0; i < 2; ++i)
        {
            if (allies[i] == m[0]->squadLeader)
            {
                std::swap(allies[i], allies[2]);
                std::swap(m[i], m[2]);
            }
        }
        const auto calm = [&]
        {
            for (AiMonster *one : m)
            {
                one->enemy = kAiNone;
                one->conditions &= ~kCondNewEnemy;
                one->memory &= ~kMemoryProvoked;
            }
        };
        const ActorState &zombie = g.actors.states[zed];
        const fx from[3] = {zombie.pos[0], zombie.pos[1], zombie.pos[2] + fxFromInt(36)};
        calm();
        monsterHurt(g.logic, allies[0], 5, false, kHitBody, kDmgSlash, static_cast<std::int16_t>(zed), from);
        check(m[1]->enemy == kAiNone && m[2]->enemy == kAiNone && !(m[1]->conditions & kCondNewEnemy),
              "a scratch from the zombie tells nobody");
        calm();
        monsterHurt(g.logic, allies[0], 200, false, kHitBody, kDmgSlash, static_cast<std::int16_t>(zed), from);
        check(g.actors.states[allies[0]].health <= 0, "... the zombie's blow of all his health kills him");
        check(m[1]->enemy == zed && m[2]->enemy == zed && (m[1]->conditions & kCondNewEnemy) &&
                  (m[2]->conditions & kCondNewEnemy) && m[1]->enemyLkp[0] == zombie.pos[0] &&
                  m[2]->enemyLkp[1] == zombie.pos[1] && !(m[1]->memory & kMemoryProvoked),
              "... and the two left have the zombie for their enemy, last seen where it stands");
        // (The last of them out of sight behind a pillar: the friends who
        // see it would turn anyway, as the guards do.)
        calm();
        ActorState &last = g.actors.states[allies[2]];
        last.pos[1] = fxFromInt(300);
        actorPlaceBox(g.actors, allies[2]);
        const fx player[3] = {g.player.origin[0], g.player.origin[1], g.player.origin[2]};
        monsterHurt(g.logic, allies[1], 200, true, kHitBody, kDmgBullet, kAiPlayer, player);
        check((m[2]->memory & kMemoryProvoked) && m[2]->enemy == kAiNone,
              "the player's blow of all one's health: the last of them, out of sight, hates him");
    }

    /// As many shock troopers as of5a3's, more than eight: each has a roach
    /// asleep for him, and each lets his go as he dies.
    void testOpForRoachPool(const char *valve)
    {
        const std::string gearbox = std::string(valve) + "/../gearbox";
        if (!std::ifstream(gearbox + "/liblist.gam"))
        {
            std::printf("test_round39: no gearbox beside the game, its roaches were not cooked\n");
            return;
        }
        constexpr int kTroopers = 12;
        BoxRoom room;
        room.mins[0] = room.mins[1] = -1200;
        room.maxs[0] = room.maxs[1] = 1200;
        for (int n = 0; n < kTroopers; ++n)
            room.extraEntities += entity("\"classname\" \"monster_shocktrooper\"\n\"angle\" \"180\"\n\"origin\" \"" +
                                         std::to_string(-1000 + (n % 4) * 300) + " " +
                                         std::to_string(-600 + (n / 4) * 400) + " 0\"\n");
        auto game = cook(room, gearbox.c_str());
        check(game->ok, "the room of twelve shock troopers cooks");
        if (!game->ok)
            return;
        Game &g = *game;
        int asleep = 0;
        for (int i = 0; i < g.actors.count; ++i)
            asleep += g.actors.states[i].kind == static_cast<std::uint8_t>(ActorKind::ShockRoach) &&
                      !g.actors.states[i].active;
        check(asleep == kTroopers, "a roach asleep for each of them");
        g.player.origin[0] = fxFromInt(1100);
        g.player.origin[1] = fxFromInt(1100);
        int dead = 0;
        for (int i = 0; i < g.actors.count; ++i)
        {
            if (g.actors.states[i].kind != static_cast<std::uint8_t>(ActorKind::ShockTrooper))
                continue;
            monsterHurt(g.logic, i, 500, true);
            ++dead;
            for (int t = 0; t < 60; ++t)
            {
                logicTick(g.logic, g.player, 33);
                monstersTick(g.logic, g.player, 33);
                g.drain();
            }
        }
        int out = 0;
        for (int i = 0; i < g.actors.count; ++i)
            out += g.actors.states[i].kind == static_cast<std::uint8_t>(ActorKind::ShockRoach) &&
                   g.actors.states[i].active;
        std::printf("test_round39: %d shock troopers dead, %d roaches let go\n", dead, out);
        check(dead == kTroopers && out == kTroopers, "... and each lets his go as he dies, the last as the first");
    }

    /// Race X's soldier: cooked as one, with the roach on his arm; he
    /// fights the player with his bolts, spending his charges and getting
    /// them back; his eyes blink; he hates as Opposing Force has it. And
    /// a spore thrown bursts in four seconds, hurting what is near.
    void testOpForTrooper(const char *valve)
    {
        const std::string gearbox = std::string(valve) + "/../gearbox";
        if (!std::ifstream(gearbox + "/liblist.gam"))
        {
            std::printf("test_round39: no gearbox beside the game, its shock trooper was not cooked\n");
            return;
        }
        BoxRoom room;
        room.extraEntities =
            entity("\"classname\" \"monster_shocktrooper\"\n\"angle\" \"180\"\n\"origin\" \"100 0 0\"\n") +
            entity("\"classname\" \"monster_zombie\"\n\"angle\" \"0\"\n\"origin\" \"-100 90 0\"\n");
        auto game = cook(room, gearbox.c_str());
        check(game->ok, "the room of the shock trooper cooks");
        if (!game->ok)
            return;
        Game &g = *game;
        int st = -1, zed = -1;
        for (int i = 0; i < g.actors.count; ++i)
        {
            st = g.actors.states[i].kind == static_cast<std::uint8_t>(ActorKind::ShockTrooper) ? i : st;
            zed = g.actors.states[i].kind == static_cast<std::uint8_t>(ActorKind::Zombie) ? i : zed;
        }
        check(st >= 0 && zed >= 0, "a shock trooper is there, as such");
        if (st < 0 || zed < 0)
            return;
        const ActorState &trooper = g.actors.states[st];
        check(std::string(g.view.modelRefs[trooper.model].name) == "strooper" && trooper.body == 0 &&
                  (trooper.item & (kGruntMp5 | kGruntGrenades)) == (kGruntMp5 | kGruntGrenades),
              "... in his own model, the roach on his arm, a grunt's gun and grenades");
        check(kindClass(trooper.kind) == kClassRaceXShock &&
                  classRelationship(kClassRaceXShock, kClassPlayer) == kRelHate &&
                  classRelationship(kClassRaceXShock, kClassHumanMilitaryAlly) == kRelHate &&
                  classRelationship(kClassHumanMilitaryAlly, kClassRaceXShock) == kRelHate &&
                  classRelationship(kClassRaceXShock, kClassAlienMonster) == kRelNone &&
                  classRelationship(kClassAlienPrey, kClassRaceXPredator) == kRelFear && bloodOf(trooper.kind) == kBloodYellow,
              "... Race X, as Opposing Force's table has it; he bleeds an alien's blood");
        auto kept = [&](CommonSound sound)
        { return g.view.commonSounds != nullptr && g.view.commonSounds[static_cast<int>(sound)].rate != 0; };
        check(kept(CommonSound::ShockFire) && kept(CommonSound::TrooperPain5) && kept(CommonSound::SporeImpact) &&
                  kept(CommonSound::ShockImpact) && kept(CommonSound::RoachBite) && kept(CommonSound::ShockRecharge),
              "... his map keeps his sounds, his roach's, and the shock rifle's it may give");
        // The player in front of him: he fights.
        g.player.origin[0] = fxFromInt(-100);
        g.player.origin[1] = 0;
        g.player.origin[2] = fxFromInt(36);
        g.player.health = 100;
        g.player.inv.armor = 0;
        int bolts = 0, least = 99, skins = 0;
        for (int t = 0; t < 300 && g.player.health > 40; ++t)
        {
            logicTick(g.logic, g.player, 33);
            monstersTick(g.logic, g.player, 33);
            g.drain();
            for (const Projectile &shot : g.actors.shots)
                bolts += shot.active && shot.kind == kShotShockBeam ? 1 : 0;
            least = std::min(least, static_cast<int>(trooper.ammo));
            skins |= 1 << (trooper.skin & 3);
        }
        check(bolts > 0 && g.player.health < 100 && g.times(CommonSound::ShockFire) > 0,
              "he shoots the player with his roach's bolts, heard");
        check(least < skillOpfor(kSkillMedium).shocktrooperMaxcharge, "... spending his charges");
        const int spent = trooper.ammo;
        g.player.origin[0] = fxFromInt(-2000); // (out of his sight)
        for (int t = 0; t < 120; ++t)
        {
            logicTick(g.logic, g.player, 33);
            monstersTick(g.logic, g.player, 33);
            skins |= 1 << (trooper.skin & 3);
        }
        check(trooper.ammo > spent || trooper.ammo == skillOpfor(kSkillMedium).shocktrooperMaxcharge,
              "... which come back, one a second");
        check(skins == 15, "his eyes blink, through his three other skins");

        // Shot dead, his roach gets away where he falls -- one of the map's
        // asleep -- and his arm is bare; nothing hurts it at first, and it
        // dies of itself after ten seconds.
        int sleeping = 0;
        for (int i = 0; i < g.actors.count; ++i)
            sleeping += g.actors.states[i].kind == static_cast<std::uint8_t>(ActorKind::ShockRoach) &&
                        !g.actors.states[i].active;
        check(sleeping == 1, "the map keeps a roach asleep for him");
        monsterHurt(g.logic, st, 500, true);
        int roach = -1;
        for (int t = 0; t < 90 && roach < 0; ++t)
        {
            logicTick(g.logic, g.player, 33);
            monstersTick(g.logic, g.player, 33);
            for (int i = 0; i < g.actors.count; ++i)
                roach = g.actors.states[i].kind == static_cast<std::uint8_t>(ActorKind::ShockRoach) &&
                                g.actors.states[i].active
                            ? i
                            : roach;
        }
        check(roach >= 0 && trooper.body == opfor::trooper::kRoachGone, "dead, he lets his roach go, his arm bare");
        if (roach >= 0)
        {
            const ActorState &it = g.actors.states[roach];
            const fx d[2] = {it.pos[0] - trooper.pos[0], it.pos[1] - trooper.pos[1]};
            check(std::abs(d[0]) < fxFromInt(64) && std::abs(d[1]) < fxFromInt(64), "... where he fell");
            for (int t = 0; t < 10; ++t)
            {
                logicTick(g.logic, g.player, 33);
                monstersTick(g.logic, g.player, 33);
            }
            const int whole = it.health;
            monsterHurt(g.logic, roach, 5, true);
            check(it.health == whole && it.health > 0, "... and nothing hurts it at first");
            bool died = false;
            for (int t = 0; t < 400 && !died; ++t)
            {
                g.player.origin[0] = fxFromInt(-2000);
                logicTick(g.logic, g.player, 33);
                monstersTick(g.logic, g.player, 33);
                died = it.ai >= kAiDying || !it.active;
            }
            check(died, "... and it dies of itself");
        }

        // A spore thrown at the zombie's feet: bursts in four seconds, and
        // hurts him.
        for (Projectile &shot : g.actors.shots)
            shot.active = false;
        const int before = g.actors.states[zed].health;
        const fx from[3] = {fxFromInt(-100), fxFromInt(60), fxFromInt(40)};
        const fx still[3] = {0, 0, 0};
        Projectile *spore = opfor::spore::toss(g.actors, from, still);
        check(spore != nullptr, "a spore can be thrown");
        int burst = 0;
        for (int t = 1; t <= 150 && spore != nullptr && spore->active; ++t)
        {
            monstersTick(g.logic, g.player, 33);
            g.drain();
            burst = spore->active ? 0 : t * 33;
        }
        check(burst >= 3900 && burst <= 4100 && g.actors.states[zed].health < before && g.times(CommonSound::SporeImpact) > 0,
              "... bursts in four seconds, heard, and hurts what is near");
    }

    /// The shock rifle: a roach jumping at a player with none becomes theirs;
    /// it fires bolts, five a second at most, a charge each; its charge
    /// comes back, heard, a second after the last; under water it all goes
    /// at once.
    void testOpForShockRifle(const char *valve)
    {
        const std::string gearbox = std::string(valve) + "/../gearbox";
        if (!std::ifstream(gearbox + "/liblist.gam"))
        {
            std::printf("test_round39: no gearbox beside the game, its shock rifle was not cooked\n");
            return;
        }
        BoxRoom room;
        room.extraEntities =
            entity("\"classname\" \"monster_shockroach\"\n\"angle\" \"180\"\n\"origin\" \"60 0 0\"\n") +
            entity("\"classname\" \"monster_zombie\"\n\"angle\" \"180\"\n\"origin\" \"100 80 0\"\n");
        auto game = cook(room, gearbox.c_str());
        check(game->ok, "the room of the shock rifle cooks");
        if (!game->ok)
            return;
        Game &g = *game;
        int roach = -1, zed = -1;
        for (int i = 0; i < g.actors.count; ++i)
        {
            roach = g.actors.states[i].kind == static_cast<std::uint8_t>(ActorKind::ShockRoach) ? i : roach;
            zed = g.actors.states[i].kind == static_cast<std::uint8_t>(ActorKind::Zombie) ? i : zed;
        }
        check(roach >= 0 && zed >= 0, "a shock roach is there, as such");
        if (roach < 0 || zed < 0)
            return;
        Arsenal ars{};
        g.player.arsenal = &ars;
        g.player.origin[0] = fxFromInt(-60);
        g.player.origin[1] = 0;
        g.player.origin[2] = fxFromInt(36);
        g.player.health = 100;
        for (int t = 0; t < 150 && g.actors.states[roach].active; ++t)
        {
            logicTick(g.logic, g.player, 33);
            monstersTick(g.logic, g.player, 33);
        }
        check(!g.actors.states[roach].active && hasWeapon(g.player, kWeaponShock) &&
                  ars.of[kOfShocks] == kArsenalOfMost[kOfShocks] && g.player.health == 100,
              "a roach that jumps at a player with no shock rifle is theirs, charged, and bites not");
        // Fired at the zombie: a bolt, a charge spent; no more than five a
        // second.
        g.player.inv.current = kWeaponShock;
        g.player.origin[0] = fxFromInt(-100);
        g.player.origin[1] = fxFromInt(80);
        const fx eye[3] = {g.player.origin[0], g.player.origin[1], g.player.origin[2] + fxFromInt(28)};
        const fx forward[3] = {kFxOne, 0, 0}, right[3] = {0, -kFxOne, 0}, up[3] = {0, 0, kFxOne};
        const int whole = g.actors.states[zed].health;
        WeaponState weapon;
        int fired = 0;
        for (int t = 0; t < 30; ++t) // (a second)
        {
            fired += (weaponsTick(g.logic, g.player, weapon, eye, forward, right, up, true, false, 33) & kWeaponFired) != 0;
            monstersTick(g.logic, g.player, 33);
            g.drain();
        }
        check(fired == 5 && ars.of[kOfShocks] == kArsenalOfMost[kOfShocks] - 5 && g.actors.states[zed].health < whole &&
                  g.times(CommonSound::ShockFire) > 0 && g.player.health == 100,
              "... five bolts a second, a charge each, into what it is aimed at -- not its own player");
        // Let go: a second, then a charge each half second, heard.
        for (int t = 0; t < 60; ++t) // (two seconds)
        {
            weaponsTick(g.logic, g.player, weapon, eye, forward, right, up, false, false, 33);
            g.drain();
        }
        // (The last shot at 0.8 s: charges at 1.8, 2.3 and 2.8.)
        check(ars.of[kOfShocks] == kArsenalOfMost[kOfShocks] - 2 && g.times(CommonSound::ShockRecharge) == 3,
              "... its charge comes back, heard, from a second after the last shot");
        // Under water: all at once. (Whom it reaches is the blast's: what
        // is wet as it is -- this room has no water to be in.)
        g.player.waterLevel = 3;
        weaponsTick(g.logic, g.player, weapon, eye, forward, right, up, true, false, 33);
        g.drain();
        check(ars.of[kOfShocks] == 0 && g.times(CommonSound::ShockDischarge) == 1,
              "... and under water lets it all go at once, heard");
    }

    /// In a match, the shock rifle as the game's multiplayer: a bolt does
    /// 15, not 10; ten shots a second, not five; its charge back each
    /// quarter second, from a second after the last shot.
    void testOpForShockMatch(const char *valve)
    {
        const std::string gearbox = std::string(valve) + "/../gearbox";
        if (!std::ifstream(gearbox + "/liblist.gam"))
        {
            std::printf("test_round39: no gearbox beside the game, its shock rifle in a match was not tried\n");
            return;
        }
        BoxRoom room;
        room.extraEntities = entity("\"classname\" \"monster_zombie\"\n\"angle\" \"180\"\n\"origin\" \"100 0 0\"\n");
        auto game = cook(room, gearbox.c_str());
        check(game->ok, "the room of the shock rifle in a match cooks");
        if (!game->ok)
            return;
        Game &g = *game;
        int zed = -1;
        for (int i = 0; i < g.actors.count; ++i)
            zed = g.actors.states[i].kind == static_cast<std::uint8_t>(ActorKind::Zombie) ? i : zed;
        check(zed >= 0, "a zombie to shoot at");
        if (zed < 0)
            return;
        ActorState &z = g.actors.states[zed];
        g.player.origin[0] = fxFromInt(-300);
        g.player.origin[1] = 0;
        g.player.origin[2] = fxFromInt(36);
        g.player.health = 100;
        auto bolt = [&]()
        {
            z.health = 1000;
            const fx from[3] = {fxFromInt(-60), 0, fxFromInt(36)};
            const fx way[3] = {kFxOne, 0, 0};
            if (Projectile *shot = opfor::shock::fire(g.actors, from, way))
                shot->sprite = opfor::shock::kThePlayers;
            for (int t = 0; t < 6; ++t)
            {
                logicTick(g.logic, g.player, 33);
                monstersTick(g.logic, g.player, 33);
                g.drain();
            }
            return 1000 - z.health;
        };
        const int alone = bolt();
        g.actors.shared = true;
        const int match = bolt();
        char text[160];
        std::snprintf(text, sizeof(text), "a bolt does 10 alone, 15 in a match (%d, %d)", alone, match);
        check(alone == 10 && match == 15, text);
        // The rifle in a match: ten in a second, then a charge each quarter.
        Arsenal ars{};
        ars.haveOf |= static_cast<std::uint16_t>(1u << (kWeaponShock - kWeaponFirstOpFor));
        ars.of[kOfShocks] = kArsenalOfMost[kOfShocks];
        g.player.arsenal = &ars;
        g.player.inv.current = kWeaponShock;
        g.player.origin[0] = fxFromInt(-100);
        g.player.origin[1] = fxFromInt(200);
        const fx eye[3] = {g.player.origin[0], g.player.origin[1], g.player.origin[2] + fxFromInt(28)};
        const fx forward[3] = {kFxOne, 0, 0}, right[3] = {0, -kFxOne, 0}, up[3] = {0, 0, kFxOne};
        WeaponState weapon;
        int fired = 0;
        for (int t = 0; t < 30; ++t) // (a second, at 33 ms: the shots on whole ticks, 4 ticks apart)
        {
            fired += (weaponsTick(g.logic, g.player, weapon, eye, forward, right, up, true, false, 33) & kWeaponFired) != 0;
            g.drain();
        }
        std::snprintf(text, sizeof(text), "... in a match it fires every tenth of a second (%d in a second)", fired);
        check(fired >= 8 && ars.of[kOfShocks] == kArsenalOfMost[kOfShocks] - fired, text);
        const int left = ars.of[kOfShocks];
        for (int t = 0; t < 45; ++t) // (1.5 s)
        {
            weaponsTick(g.logic, g.player, weapon, eye, forward, right, up, false, false, 33);
            g.drain();
        }
        std::snprintf(text, sizeof(text), "... and its charge comes back each quarter second, a second after (%d -> %d)", left,
                      static_cast<int>(ars.of[kOfShocks]));
        check(ars.of[kOfShocks] == left + 3, text);
    }

    /// A shock bolt's glow shell (ActorState::shellMs): whoever it strikes
    /// and leaves alive glows half a second more for each bolt, as the real
    /// game adds them up; it goes as it runs out, and at once at death.
    void testOpForShockShell(const char *valve)
    {
        const std::string gearbox = std::string(valve) + "/../gearbox";
        if (!std::ifstream(gearbox + "/liblist.gam"))
        {
            std::printf("test_round39: no gearbox beside the game, its glow shell was not tried\n");
            return;
        }
        BoxRoom room;
        room.extraEntities = entity("\"classname\" \"monster_zombie\"\n\"angle\" \"180\"\n\"origin\" \"100 0 0\"\n");
        auto game = cook(room, gearbox.c_str());
        check(game->ok, "the room of the glow shell cooks");
        if (!game->ok)
            return;
        Game &g = *game;
        int zed = -1;
        for (int i = 0; i < g.actors.count; ++i)
            zed = g.actors.states[i].kind == static_cast<std::uint8_t>(ActorKind::Zombie) ? i : zed;
        check(zed >= 0, "a zombie to shoot at");
        if (zed < 0)
            return;
        ActorState &z = g.actors.states[zed];
        z.health = 1000; // (to live through every bolt)
        g.player.origin[0] = fxFromInt(-300);
        g.player.origin[1] = 0;
        g.player.origin[2] = fxFromInt(36);
        g.player.health = 100;
        // The player's bolt, from in front of the zombie, at it.
        auto bolt = [&]()
        {
            const fx from[3] = {fxFromInt(-60), 0, fxFromInt(36)};
            const fx way[3] = {kFxOne, 0, 0};
            if (Projectile *shot = opfor::shock::fire(g.actors, from, way))
                shot->sprite = opfor::shock::kThePlayers;
        };
        auto run = [&](int ticks)
        {
            for (int t = 0; t < ticks; ++t)
            {
                logicTick(g.logic, g.player, 33);
                monstersTick(g.logic, g.player, 33);
                g.drain();
            }
        };
        check(z.shellMs.value == 0, "no shell before a bolt");
        bolt();
        run(6); // (0.2 s: a bolt goes 2000 units a second)
        const int one = z.shellMs.value;
        char text[160];
        std::snprintf(text, sizeof(text), "a bolt into a living monster leaves it a shell of half a second (%d ms left)", one);
        check(z.health < 1000 && one > 300 && one <= opfor::shock::kShellPerHitMs, text);
        run(15);
        check(z.shellMs.value == 0, "... gone half a second on");
        // Four, 0.2 s apart (the shock rifle's pace): two seconds from the
        // first, 0.7 s of them gone by the end.
        for (int b = 0; b < 4; ++b)
        {
            bolt();
            run(6);
        }
        const int four = z.shellMs.value;
        std::snprintf(text, sizeof(text), "four bolts add up, half a second each, from the first (%d ms left)", four);
        check(four > 1150 && four < 1450, text);
        monsterHurt(g.logic, zed, 5000, true);
        run(1);
        check(z.ai >= kAiDying && z.shellMs.value == 0, "... and dying, it has none at once");
    }

    /// Opposing Force's engineer: cooked with his Desert Eagle in his hands
    /// (and kept where he stands, to drop) or his torch; with the gun he
    /// shoots, with the torch alone not; his torch's flame lit burns blue
    /// and sparks; anything into his gas tank blows him up.
    void testOpForTorch(const char *valve)
    {
        const std::string gearbox = std::string(valve) + "/../gearbox";
        if (!std::ifstream(gearbox + "/liblist.gam"))
        {
            std::printf("test_round39: no gearbox beside the game, its engineer was not cooked\n");
            return;
        }
        BoxRoom room;
        room.extraEntities =
            entity("\"classname\" \"monster_human_torch_ally\"\n\"angle\" \"0\"\n\"origin\" \"-80 -60 0\"\n") +
            entity("\"classname\" \"monster_human_torch_ally\"\n\"weapons\" \"2\"\n\"angle\" \"0\"\n"
                   "\"origin\" \"-80 60 0\"\n") +
            entity("\"classname\" \"monster_zombie\"\n\"angle\" \"180\"\n\"origin\" \"80 0 0\"\n");
        auto game = cook(room, gearbox.c_str());
        check(game->ok, "the room of the engineers cooks");
        if (!game->ok)
            return;
        Game &g = *game;
        // (Not named: one named waits to be triggered.)
        int gun = -1, torchMan = -1, zed = -1, eagles = 0;
        for (int i = 0; i < g.actors.count; ++i)
        {
            const ActorState &a = g.actors.states[i];
            zed = a.kind == static_cast<std::uint8_t>(ActorKind::Zombie) ? i : zed;
            if (a.kind == static_cast<std::uint8_t>(ActorKind::TorchAlly))
                ((a.item & kTorchEagle) ? gun : torchMan) = i;
            eagles += a.kind == static_cast<std::uint8_t>(ActorKind::Item) && (a.flags & kActorDormant) &&
                      (a.item & 0xFF) == static_cast<std::uint32_t>(ItemKind::Eagle);
        }
        check(gun >= 0 && torchMan >= 0 && zed >= 0 &&
                  g.actors.states[gun].kind == static_cast<std::uint8_t>(ActorKind::TorchAlly) &&
                  g.actors.states[gun].body == opfor::torch::kBodyEagle && (g.actors.states[gun].item & kTorchEagle) &&
                  g.actors.states[torchMan].body == opfor::torch::kBodyTorch &&
                  !(g.actors.states[torchMan].item & kTorchEagle) && eagles == 1,
              "engineers, as such: the Desert Eagle in one's hands, kept where he stands; the other's torch");
        check(g.view.commonSounds != nullptr && g.view.commonSounds[static_cast<int>(CommonSound::EagleShot)].rate != 0 &&
                  g.view.commonSounds[static_cast<int>(CommonSound::AllyPain1)].rate != 0,
              "... their map keeps their Desert Eagle's and their pain");
        if (gun < 0 || torchMan < 0 || zed < 0)
            return;
        // A zombie in front of both: the one with the gun shoots it.
        g.player.origin[0] = fxFromInt(-110);
        g.player.origin[1] = 0;
        g.player.origin[2] = fxFromInt(36);
        monstersTick(g.logic, g.player, 33); // (health given at the first think)
        const int whole = g.actors.states[zed].health;
        for (int t = 0; t < 150 && g.actors.states[zed].ai < kAiDying; ++t)
        {
            logicTick(g.logic, g.player, 33);
            monstersTick(g.logic, g.player, 33);
            g.drain();
        }
        check(g.actors.states[zed].health < whole && g.times(CommonSound::EagleShot) > 0,
              "... the one with the Desert Eagle shoots the zombie with it");
        check(aiFind(g.actors, torchMan) != nullptr && g.actors.states[torchMan].ammo == 0,
              "... the one with his torch alone has nothing to shoot");
        // His flame lit: blue, and sparking on the wall in front of it.
        AiMonster *mind = aiFind(g.actors, torchMan);
        if (mind != nullptr)
        {
            AiCtx c = aiCtx(g.logic, g.player, torchMan, *mind, *aiKindOf(g.actors.states[torchMan].kind));
            opfor::torch::animEvent(c, opfor::torch::kGasOn);
            opfor::torch::prescheduleThink(c);
            bool flame = false;
            for (const Effect &e : g.actors.effects)
                flame = flame || (e.kind == kEffectBeam && e.leftMs > 0 && e.colour == opfor::torch::kFlameColour);
            check(opfor::torch::gas(c) && flame, "... his torch's flame lit, it burns blue");
            opfor::torch::animEvent(c, opfor::torch::kGasOff);
            check(!opfor::torch::gas(c), "... and is put out");
        }
        // Anything into the gas tank on his back -- a shock roach's bolt as
        // well as a bullet: in pieces, his blast (100, as far as 250) felt
        // by the other, 140 off, and by the player.
        const int before = g.player.health, other = g.actors.states[gun].health;
        monsterHurt(g.logic, torchMan, 5, true, opfor::torch::kHitTank, kDmgShock, kAiPlayer);
        check(g.actors.states[torchMan].ai >= kAiDying && g.actors.states[torchMan].health <= 0,
              "anything into his gas tank blows him up");
        check(g.actors.states[gun].health < other && g.player.health < before,
              "... his blast hurts the other engineer and the player");
        monsterHurt(g.logic, gun, 5, true, opfor::torch::kHitTank, kDmgBullet, kAiPlayer);
        check(g.actors.states[gun].ai >= kAiDying && g.actors.states[gun].health <= 0,
              "... and a bullet into the other's blows him up");
    }

    /// Opposing Force's Black Ops: cooked with the map's heads and guns
    /// (an MP5 kept where he stands, to drop); the soldiers of the other
    /// side; they fight the player as grunts do, the sniper rifle with its
    /// own shot -- and say nothing. A dead one lies with the game's head
    /// and gun.
    void testOpForMaleAssassin(const char *valve)
    {
        const std::string gearbox = std::string(valve) + "/../gearbox";
        if (!std::ifstream(gearbox + "/liblist.gam"))
        {
            std::printf("test_round39: no gearbox beside the game, its Black Ops were not cooked\n");
            return;
        }
        BoxRoom room;
        room.extraEntities =
            entity("\"classname\" \"monster_male_assassin\"\n\"head\" \"1\"\n\"angle\" \"180\"\n"
                   "\"origin\" \"100 -60 0\"\n") +
            entity("\"classname\" \"monster_male_assassin\"\n\"weapons\" \"8\"\n\"head\" \"2\"\n\"angle\" \"180\"\n"
                   "\"origin\" \"100 60 0\"\n") +
            entity("\"classname\" \"monster_massassin_dead\"\n\"body\" \"3\"\n\"pose\" \"1\"\n"
                   "\"origin\" \"0 100 0\"\n");
        auto game = cook(room, gearbox.c_str());
        check(game->ok, "the room of the Black Ops cooks");
        if (!game->ok)
            return;
        Game &g = *game;
        int mp5 = -1, rifle = -1, dead = -1, kept = 0;
        for (int i = 0; i < g.actors.count; ++i)
        {
            const ActorState &a = g.actors.states[i];
            if (a.kind == static_cast<std::uint8_t>(ActorKind::MaleAssassin))
                ((a.item & kMassnSniper) ? rifle : mp5) = i;
            dead = a.kind == static_cast<std::uint8_t>(ActorKind::Pose) ? i : dead;
            kept += a.kind == static_cast<std::uint8_t>(ActorKind::Item) && (a.flags & kActorDormant) &&
                    (a.item & 0xFF) == static_cast<std::uint32_t>(ItemKind::Mp5);
        }
        check(mp5 >= 0 && rifle >= 0 && dead >= 0 && g.actors.states[mp5].body == 1 + 0 * 3 &&
                  g.actors.states[rifle].body == 2 + 1 * 3 && (g.actors.states[mp5].item & kGruntGrenades) &&
                  !(g.actors.states[rifle].item & kGruntMp5) && kept == 1 && g.actors.states[dead].body == 2 + 2 * 3,
              "Black Ops, as such: their heads and guns, an MP5 kept to drop; a dead one in goggles, unarmed");
        if (mp5 < 0 || rifle < 0)
            return;
        check(kindClass(g.actors.states[mp5].kind) == kClassHumanMilitary && bloodOf(g.actors.states[mp5].kind) == kBloodRed &&
                  g.view.commonSounds != nullptr && g.view.commonSounds[static_cast<int>(CommonSound::SniperFire)].rate != 0,
              "... soldiers of the other side, who bleed red; their map keeps the sniper rifle's shot");
        // The player in front of them: they fight, and say nothing.
        g.player.origin[0] = fxFromInt(-100);
        g.player.origin[1] = 0;
        g.player.origin[2] = fxFromInt(36);
        g.player.health = 100;
        for (int t = 0; t < 300 && g.player.health > 30; ++t)
        {
            logicTick(g.logic, g.player, 33);
            monstersTick(g.logic, g.player, 33);
            g.drain();
        }
        check(g.player.health < 100 && g.times(CommonSound::SniperFire) > 0 &&
                  (g.times(CommonSound::GruntFire1) + g.times(CommonSound::GruntFire2)) > 0,
              "they shoot the player, the MP5 and the sniper rifle each heard");
        check(g.sentencesHeard == 0, "... and say nothing");
    }

    /// A Black Ops whose map gives him a "standgroundrange" holds his place
    /// in a fight till his enemy comes that near: he shoots, reloads where
    /// he stands and waits facing it, and never runs for cover, as one
    /// without does. One whose enemy is within it from the first leaves it.
    void testOpForStandGround(const char *valve)
    {
        const std::string gearbox = std::string(valve) + "/../gearbox";
        if (!std::ifstream(gearbox + "/liblist.gam"))
        {
            std::printf("test_round39: no gearbox beside the game, its Black Ops' places were not cooked\n");
            return;
        }
        struct Run
        {
            bool cooked = false, recorded = false, holding = false;
            std::set<std::string> schedules;
        };
        const auto run = [&](const char *range)
        {
            Run out;
            BoxRoom room;
            room.mins[0] = -600;
            room.maxs[0] = 600;
            room.mins[1] = room.mins[0];
            room.maxs[1] = room.maxs[0];
            room.extraEntities = entity(std::string("\"classname\" \"monster_male_assassin\"\n\"weapons\" \"1\"\n"
                                                    "\"angle\" \"180\"\n\"origin\" \"300 0 0\"\n") +
                                        (range != nullptr ? "\"standgroundrange\" \"" + std::string(range) + "\"\n" : ""));
            auto game = cook(room, gearbox.c_str());
            if (!game->ok)
                return out;
            out.cooked = true;
            Game &g = *game;
            int me = -1;
            for (int i = 0; i < g.actors.count; ++i)
                me = g.actors.states[i].kind == static_cast<std::uint8_t>(ActorKind::MaleAssassin) ? i : me;
            if (me < 0)
                return out;
            for (std::uint32_t i = 0; i < g.view.logicCount; ++i)
            {
                const LogicRecord &r = g.view.logic[i];
                out.recorded = out.recorded || (range != nullptr && r.kind == static_cast<std::uint8_t>(LogicKind::StandGround) &&
                                                r.extra[0] == static_cast<std::uint32_t>(me) &&
                                                static_cast<fx>(r.extra[1]) == fxFromDouble(std::atof(range)) && r.name == 0);
            }
            g.player.origin[0] = fxFromInt(-300);
            g.player.origin[2] = fxFromInt(36);
            for (int t = 0; t < 600; ++t)
            {
                g.player.health = 100;
                logicTick(g.logic, g.player, 33);
                monstersTick(g.logic, g.player, 33);
                g.drain();
                const AiMonster *m = aiOf(g.actors, me);
                if (m != nullptr && m->schedule != nullptr && m->schedule->name != nullptr)
                    out.schedules.insert(m->schedule->name);
            }
            const AiMonster *m = aiOf(g.actors, me);
            out.holding = m != nullptr && m->value1 != 0;
            return out;
        };
        const auto ran = [](const Run &r, const char *name) { return r.schedules.count(name) != 0; };
        const auto ranForCover = [&](const Run &r)
        {
            return ran(r, "GruntHideReload") || ran(r, "TakeCover") || ran(r, "GrenadeCover") ||
                   ran(r, "TossGrenadeCover") || ran(r, "EstablishLineOfFire");
        };
        const Run holds = run("1"), free = run(nullptr), near = run("2000");
        check(holds.cooked && free.cooked && near.cooked, "the rooms of the Black Ops who hold their places cook");
        check(holds.recorded && !free.recorded, "... the one whose map says so has his range kept for him");
        check(holds.holding && ran(holds, "MassnReload") && !ranForCover(holds) &&
                  (ran(holds, "Range Attack1A") || ran(holds, "Range Attack1B")),
              "... he holds his place: shoots, reloads where he stands, and never runs for cover");
        check(!free.holding && ranForCover(free) && !ran(free, "MassnReload"),
              "... one without runs for cover to reload, as a grunt does");
        check(near.recorded && !near.holding && ranForCover(near),
              "... and one whose enemy is within his range from the first leaves his place");
        if (!holds.holding || ranForCover(holds) || !ranForCover(free))
        {
            for (const Run *r : {&holds, &free, &near})
            {
                std::string names;
                for (const std::string &n : r->schedules)
                    names += " " + n;
                std::printf("test_round39: Black Ops' schedules:%s\n", names.c_str());
            }
        }
    }

    /// The boot camp's recruit, whose model has no clip to die by: shot dead,
    /// he stands in his idle going round, as the game's does, till a think
    /// finds it at its very end -- not at the end of its first round -- and
    /// then he is dead, held where it stopped.
    void testOpForRecruitDeath(const char *valve)
    {
        const std::string gearbox = std::string(valve) + "/../gearbox";
        if (!std::ifstream(gearbox + "/liblist.gam"))
        {
            std::printf("test_round39: no gearbox beside the game, its recruit was not cooked\n");
            return;
        }
        BoxRoom room;
        room.extraEntities = entity("\"classname\" \"monster_recruit\"\n\"angle\" \"180\"\n\"origin\" \"60 0 0\"\n");
        auto game = cook(room, gearbox.c_str());
        check(game->ok, "the room of the recruit cooks");
        if (!game->ok)
            return;
        Game &g = *game;
        int me = -1;
        for (int i = 0; i < g.actors.count; ++i)
            me = g.actors.states[i].kind == static_cast<std::uint8_t>(ActorKind::Recruit) ? i : me;
        check(me >= 0, "a recruit is there, as such");
        if (me < 0)
            return;
        g.player.origin[0] = fxFromInt(-80);
        g.player.origin[2] = fxFromInt(36);
        const auto tick = [&]
        {
            logicTick(g.logic, g.player, 33);
            monstersTick(g.logic, g.player, 33);
            g.drain();
        };
        for (int t = 0; t < 30; ++t)
            tick();
        const ActorState &r = g.actors.states[me];
        const std::int16_t idle = r.clip;
        monsterHurt(g.logic, me, 500, true);
        const AiMonster *m = aiOf(g.actors, me);
        int ms = 0, rounds = 0;
        std::uint32_t before = r.frame;
        for (; ms < 600000 && m != nullptr && m->deadflag != 2; ms += 33)
        {
            tick();
            rounds += r.frame < before ? 1 : 0;
            before = r.frame;
        }
        std::printf("test_round39: the recruit lay dead after %d ms, his idle gone round %d times\n", ms, rounds);
        check(m != nullptr && m->deadflag == 2 && r.clip == idle && rounds >= 2 && ms > 2500,
              "shot dead, the recruit stands in his idle going round, and dies at its end some rounds on");
        const std::uint32_t held = r.frame;
        for (int t = 0; t < 30; ++t)
            tick();
        check(r.frame == held && r.ai == kAiDead, "... then he is held where it stopped");
    }

    void testOpForPitDrone(const char *valve)
    {
        const std::string gearbox = std::string(valve) + "/../gearbox";
        if (!std::ifstream(gearbox + "/liblist.gam"))
        {
            std::printf("test_round39: no gearbox beside the game, its pit drones were not cooked\n");
            return;
        }
        BoxRoom room;
        room.mins[0] = -512;
        room.maxs[0] = 512;
        room.mins[1] = -256;
        room.maxs[1] = 256;
        room.maxs[2] = 192;
        room.extraEntities =
            entity("\"classname\" \"monster_pitdrone\"\n\"initammo\" \"6\"\n\"angle\" \"180\"\n"
                   "\"origin\" \"250 -60 0\"\n") +
            entity("\"classname\" \"monster_pitdrone\"\n\"noshoot\" \"1\"\n\"angle\" \"180\"\n"
                   "\"origin\" \"250 60 0\"\n");
        auto game = cook(room, gearbox.c_str());
        check(game->ok, "the room of the pit drones cooks");
        if (!game->ok)
            return;
        Game &g = *game;
        int full = -1, bare = -1;
        for (int i = 0; i < g.actors.count; ++i)
        {
            const ActorState &a = g.actors.states[i];
            if (a.kind == static_cast<std::uint8_t>(ActorKind::PitDrone))
                (a.pos[1] < 0 ? full : bare) = i;
        }
        check(full >= 0 && bare >= 0, "two pit drones are there, as such");
        if (full < 0 || bare < 0)
            return;
        const ActorState &armed = g.actors.states[full];
        const ActorState &empty = g.actors.states[bare];
        check(std::string(g.view.modelRefs[armed.model].name) == "pit_drone" &&
                  armed.body == opfor::pitdrone::kSpikesAll && empty.body == opfor::pitdrone::kSpikesNone,
              "... in their model: all six spikes on the one the map gives six, none on the other");
        // (Their health is theirs once they have first thought.)
        g.player.origin[0] = fxFromInt(-2000);
        for (int t = 0; t < 2; ++t)
            monstersTick(g.logic, g.player, 33);
        check(kindClass(armed.kind) == kClassAlienPredator && bloodOf(armed.kind) == kBloodYellow &&
                  armed.health == skillOpfor(kSkillMedium).pitdroneHealth,
              "... predators of Race X, who bleed an alien's blood, with the game's health");
        auto kept = [&](CommonSound sound)
        { return g.view.commonSounds != nullptr && g.view.commonSounds[static_cast<int>(sound)].rate != 0; };
        check(kept(CommonSound::DroneAlert1) && kept(CommonSound::DronePain4) && kept(CommonSound::XbowHit) &&
                  kept(CommonSound::XbowHitBody),
              "... their map keeps their alerts and pains, and their spikes landing");
        bool alienGibs = false;
        for (std::uint32_t m = 0; m < g.view.modelRefCount; ++m)
            alienGibs = alienGibs || std::string(g.view.modelRefs[m].name) == "agibs";
        check(alienGibs, "... and an alien's pieces, for them to come apart into");
        // The player in front of them, out of reach of a bite: the one with
        // spikes spits them; the other grows its own first.
        g.player.origin[0] = fxFromInt(-150);
        g.player.origin[1] = 0;
        g.player.origin[2] = fxFromInt(36);
        g.player.health = 100;
        g.player.inv.armor = 0;
        int spikes = 0, least = 100, spent = 0;
        bool grew = false;
        for (int t = 0; t < 450; ++t)
        {
            logicTick(g.logic, g.player, 33);
            monstersTick(g.logic, g.player, 33);
            g.drain();
            for (const Projectile &shot : g.actors.shots)
                spikes += shot.active && shot.kind == kShotPitSpike && !(shot.sprite & kSpikeStuck) ? 1 : 0;
            spent = std::max(spent, armed.body == opfor::pitdrone::kSpikesNone ? 6 : armed.body - 1);
            grew = grew || empty.body == opfor::pitdrone::kSpikesAll;
            least = std::min(least, g.player.health);
            if (g.player.health < 50)
                g.player.health = 100;
        }
        check(spikes > 0 && spent > 0 && least < 100 && g.times(CommonSound::XbowHitBody) > 0,
              "the one with spikes spits them at the player, one fewer on its head each time, heard landing");
        check(grew, "the one without grows its six");
        // A spike into the wall stays there, 6 back along its way -- four at
        // the most.
        for (Projectile &shot : g.actors.shots)
            shot.active = false;
        g.player.origin[0] = fxFromInt(-2000);
        for (int n = 0; n < 6; ++n)
        {
            const fx from[3] = {fxFromInt(-300 + 40 * n), 0, fxFromInt(64)};
            const fx velocity[3] = {0, fxFromInt(900), 0};
            opfor::pitdrone::spike(g.actors, from, velocity, static_cast<std::int16_t>(bare));
            for (int t = 0; t < 20; ++t)
                monstersTick(g.logic, g.player, 33);
        }
        int stuck = 0;
        bool back = true;
        for (const Projectile &shot : g.actors.shots)
        {
            if (!shot.active || shot.kind != kShotPitSpike)
                continue;
            stuck += (shot.sprite & kSpikeStuck) ? 1 : 0;
            back = back && std::abs(shot.pos[1] - fxFromInt(256 - 6)) < fxFromInt(2);
        }
        check(stuck == opfor::pitdrone::kSpikesStuckMost && back,
              "spikes in the wall stay there, a little way in -- four at the most");
    }

    void testOpForGonome(const char *valve)
    {
        const std::string gearbox = std::string(valve) + "/../gearbox";
        if (!std::ifstream(gearbox + "/liblist.gam"))
        {
            std::printf("test_round39: no gearbox beside the game, its gonome was not cooked\n");
            return;
        }
        BoxRoom room;
        room.mins[0] = -768;
        room.maxs[0] = 768;
        room.mins[1] = -256;
        room.maxs[1] = 256;
        room.maxs[2] = 192;
        room.extraEntities =
            entity("\"classname\" \"monster_gonome\"\n\"angle\" \"180\"\n\"origin\" \"400 0 0\"\n");
        auto game = cook(room, gearbox.c_str());
        check(game->ok, "the room of the gonome cooks");
        if (!game->ok)
            return;
        Game &g = *game;
        int at = -1;
        for (int i = 0; i < g.actors.count; ++i)
            at = g.actors.states[i].kind == static_cast<std::uint8_t>(ActorKind::Gonome) ? i : at;
        check(at >= 0, "a gonome is there, as such");
        if (at < 0)
            return;
        const ActorState &me = g.actors.states[at];
        g.player.origin[0] = fxFromInt(-3000);
        for (int t = 0; t < 2; ++t)
            monstersTick(g.logic, g.player, 33);
        check(std::string(g.view.modelRefs[me.model].name) == "gonome" && kindClass(me.kind) == kClassAlienMonster &&
                  bloodOf(me.kind) == kBloodYellow && me.health == skillOpfor(kSkillMedium).gonomeHealth,
              "... in its model, a monster of the aliens', bleeding an alien's blood, with the game's health");
        auto kept = [&](CommonSound sound)
        { return g.view.commonSounds != nullptr && g.view.commonSounds[static_cast<int>(sound)].rate != 0; };
        bool alienGibs = false;
        for (std::uint32_t m = 0; m < g.view.modelRefCount; ++m)
            alienGibs = alienGibs || std::string(g.view.modelRefs[m].name) == "agibs";
        check(kept(CommonSound::GonomeIdle1) && kept(CommonSound::GonomePain4) && kept(CommonSound::ZombieAlert) &&
                  kept(CommonSound::ClawStrike) && kept(CommonSound::SpitHit) && alienGibs,
              "... its map keeps its sounds, its guts landing, and an alien's pieces");
        // The player well in front of it: it throws its guts at them.
        g.player.origin[0] = fxFromInt(-150);
        g.player.origin[1] = 0;
        g.player.origin[2] = fxFromInt(36);
        g.player.health = 100;
        g.player.inv.armor = 0;
        int guts = 0;
        for (int t = 0; t < 300 && g.times(CommonSound::SpitHit) == 0; ++t)
        {
            logicTick(g.logic, g.player, 33);
            monstersTick(g.logic, g.player, 33);
            g.drain();
            for (const Projectile &shot : g.actors.shots)
                guts += shot.active && shot.kind == kShotGuts ? 1 : 0;
        }
        check(guts > 0 && g.times(CommonSound::SpitHit) > 0,
              "from far off it throws its guts at the player, heard landing");
        // Guts that meet the player hurt them as much as the game's.
        {
            for (Projectile &shot : g.actors.shots)
                shot.active = false;
            g.player.health = 100;
            const fx from[3] = {fxFromInt(100), 0, fxFromInt(40)};
            const fx velocity[3] = {-fxFromInt(900), 0, 0};
            if (Projectile *shot = projectileAdd(g.actors, kShotGuts, from, velocity, opfor::gonome::kGutsFlyMs))
                shot->sprite = static_cast<std::uint16_t>(at);
            for (int t = 0; t < 20 && g.player.health == 100; ++t)
                monstersTick(g.logic, g.player, 33);
            check(g.player.health == 100 - skillOpfor(kSkillMedium).gonomeDmgGuts,
                  "... and they do the game's harm to whoever they meet");
        }
        // Close to it: it claws or bites; its bite holds them where they
        // stand.
        // (Under 48 from its feet to their middle: the game's bite, not its
        // claws.)
        g.player.origin[0] = me.pos[0] - fxFromInt(30);
        g.player.origin[1] = me.pos[1];
        g.player.onGround = true; // (what it bites stands)
        g.player.health = 100;
        bool held = false;
        int least = 100;
        for (int t = 0; t < 300 && !held; ++t)
        {
            g.ai.playerHeld = false;
            logicTick(g.logic, g.player, 33);
            monstersTick(g.logic, g.player, 33);
            g.drain();
            held = held || g.ai.playerHeld;
            least = std::min(least, g.player.health);
            if (g.player.health < 50)
                g.player.health = 100;
        }
        check(held && least < 100, "close by it bites the player, and holds them while it does");
        // Gone from its bite: it lets them go.
        g.player.origin[0] = fxFromInt(-3000);
        g.player.health = 100;
        bool released = false;
        for (int t = 0; t < 200 && !released; ++t)
        {
            g.ai.playerHeld = false;
            logicTick(g.logic, g.player, 33);
            monstersTick(g.logic, g.player, 33);
            g.drain();
            released = !g.ai.playerHeld;
        }
        check(released, "... and lets them go when it stops");
    }

    /// Opposing Force's makers of its monsters (of3a6's pit drones and
    /// shock trooper, of5a1's Black Ops): each a maker, its place kept, and
    /// used, it makes one.
    void testOpForMakers(const char *valve)
    {
        const std::string gearbox = std::string(valve) + "/../gearbox";
        if (!std::ifstream(gearbox + "/liblist.gam"))
        {
            std::printf("test_round39: no gearbox beside the game, its makers were not cooked\n");
            return;
        }
        static const char *const kTypes[] = {"monster_pitdrone", "monster_shocktrooper", "monster_male_assassin"};
        static const ActorKind kKinds[] = {ActorKind::PitDrone, ActorKind::ShockTrooper, ActorKind::MaleAssassin};
        BoxRoom room;
        room.mins[0] = -512;
        room.maxs[0] = 512;
        room.mins[1] = -512;
        room.maxs[1] = 512;
        room.maxs[2] = 192;
        for (int n = 0; n < 3; ++n)
            room.extraEntities += entity(std::string("\"classname\" \"monstermaker\"\n\"monstertype\" \"") + kTypes[n] +
                                         "\"\n\"monstercount\" \"1\"\n\"m_imaxlivechildren\" \"1\"\n\"targetname\" \"make" +
                                         std::to_string(n) + "\"\n\"origin\" \"" + std::to_string(-200 + 200 * n) +
                                         " 300 0\"\n");
        auto game = cook(room, gearbox.c_str());
        check(game->ok, "the room of Opposing Force's makers cooks");
        if (!game->ok)
            return;
        Game &g = *game;
        g.player.origin[0] = fxFromInt(-400);
        g.player.origin[1] = fxFromInt(-400);
        int makers = 0, made = 0;
        for (int r = 0; r < g.logic.recordCount; ++r)
        {
            if (g.view.logic[r].kind != static_cast<std::uint8_t>(LogicKind::Maker))
                continue;
            ++makers;
            const int first = static_cast<int>(g.view.logic[r].extra[0]);
            const std::uint8_t kind = g.actors.states[first].kind;
            const bool known = std::find(std::begin(kKinds), std::end(kKinds), static_cast<ActorKind>(kind)) !=
                               std::end(kKinds);
            const bool empty = !g.actors.states[first].active;
            logicUse(g.logic, g.player, r, -1, kUseToggle);
            for (int t = 0; t < 90; ++t)
            {
                logicTick(g.logic, g.player, 33);
                monstersTick(g.logic, g.player, 33);
            }
            made += known && empty && g.actors.states[first].active ? 1 : 0;
        }
        check(makers == 3 && made == 3, "each is a maker of its kind, and used, makes one");
    }

    /// The skins people are cooked in: only those they start in (each skin
    /// of theirs a copy of what it paints otherwise) -- a zombie cop's
    /// either zombie face, a civilian's own, Luther's darker one where any
    /// head may be his, the first always, and what a visitor comes in; in
    /// every game; every skin of a monster that blinks.
    void testHungerSkinsCooked()
    {
        const char *text =
            "{\n\"classname\" \"monster_barney\"\n\"spawnflags\" \"64\"\n}\n"
            "{\n\"classname\" \"einar_civ\"\n\"skin\" \"3\"\n}\n"
            "{\n\"classname\" \"monster_scientist\"\n\"body\" \"-1\"\n}\n"
            "{\n\"classname\" \"monster_zombie\"\n}\n";
        std::vector<Entity> entities, neighbour;
        std::string error;
        const GameId was = activeGame;
        activeGame = kGameHunger;
        const bool parsed =
            parseEntities(text, entities, error) &&
            parseEntities("{\n\"classname\" \"info_landmark\"\n\"targetname\" \"door\"\n\"origin\" \"0 0 0\"\n}\n"
                          "{\n\"classname\" \"monster_barney\"\n\"skin\" \"3\"\n\"origin\" \"64 0 0\"\n}\n",
                          neighbour, error);
        std::vector<ModelNeed> needs = parsed ? collectModelNeeds(entities) : std::vector<ModelNeed>();
        auto skins = [&](const char *name, GameId game = kGameHunger)
        {
            for (const ModelNeed &need : needs)
                if (need.name == name)
                    return skinsCooked(need, game);
            return 0u;
        };
        check(parsed && skins("barney") == 0x7 && skins("civ") == 0x9 && skins("scientist") == 0x3,
              "They Hunger's people are cooked in the skins they start in, and the first");
        check(skins("zombie") == ~0u && skins("civ", kGameHalfLife) == 0x9,
              "... a monster in every skin; anyone in the other games as here");
        // (A guard who only comes from next door: in the first skin, or
        // the young zombie's.)
        needs.erase(std::remove_if(needs.begin(), needs.end(), [](const ModelNeed &n) { return n.name == "barney"; }),
                    needs.end());
        addVisitorNeeds(entities, neighbour, "door", needs, nullptr, nullptr, nullptr);
        check(skins("barney") == 0x3, "... a visitor in the skin he comes in");
        activeGame = was;
    }

    /// They Hunger's civilian (einar_civ: they21's to they31's, they48's
    /// makers'): a scientist in civ.mdl, as are the one who sits and the
    /// dead one; any head of his five, and no darker skin on his third,
    /// who is not Luther.
    void testHungerCivilians()
    {
        BoxRoom room;
        room.mins[0] = -512;
        room.maxs[0] = 512;
        room.mins[1] = -512;
        room.maxs[1] = 512;
        room.maxs[2] = 192;
        room.extraEntities =
            entity("\"classname\" \"einar_civ\"\n\"body\" \"-1\"\n\"origin\" \"-300 0 0\"\n") +
            entity("\"classname\" \"einar_civ\"\n\"body\" \"2\"\n\"origin\" \"-150 0 0\"\n") +
            entity("\"classname\" \"einar_civ_sit\"\n\"origin\" \"0 0 0\"\n") +
            entity("\"classname\" \"einar_civ_dead\"\n\"pose\" \"1\"\n\"origin\" \"150 0 0\"\n") +
            entity("\"classname\" \"monstermaker\"\n\"monstertype\" \"einar_civ\"\n\"monstercount\" \"1\"\n"
                   "\"m_imaxlivechildren\" \"1\"\n\"spawnflags\" \"512\"\n\"targetname\" \"civs\"\n"
                   "\"origin\" \"300 300 0\"\n");
        const GameId was = activeGame;
        activeGame = kGameHunger;
        auto game = std::make_unique<Game>();
        std::string error;
        game->pretendModels = {"civ"};
        game->ok = game->bsp.parse(buildBoxRoom(room), error);
        if (game->ok)
            finish(*game, nullptr);
        activeGame = was;
        check(game->ok, "the room of They Hunger's civilians cooks");
        if (!game->ok)
            return;
        Game &g = *game;
        standAt(g, 0, -400);
        int scientists = 0, sitters = 0, poses = 0, inCiv = 0;
        for (int i = 0; i < g.actors.recordCount; ++i)
        {
            const ActorRecord &r = g.actors.records[i];
            scientists += r.kind == static_cast<std::uint8_t>(ActorKind::Scientist);
            sitters += r.kind == static_cast<std::uint8_t>(ActorKind::Sitter);
            poses += r.kind == static_cast<std::uint8_t>(ActorKind::Pose);
            inCiv += r.model == 0; // (the one model there is: civ)
        }
        check(scientists == 3 && sitters == 1 && poses == 1 && inCiv == 5,
              "each is a scientist, one who sits or a dead one, in civ.mdl (the maker's too)");
        const ActorRecord &any = g.actors.records[0], &third = g.actors.records[1];
        check(any.body < 5 && third.body == 2 && ((third.item >> kActorSkinShift) & 0xFF) == 0,
              "... his head one of five; his third head with no darker skin");
        const int maker = named(g, "civs", LogicKind::Maker);
        check(maker >= 0, "a maker of civilians is a maker");
        if (maker < 0)
            return;
        const ActorState &made = g.actors.states[g.view.logic[maker].extra[0]];
        check(!made.active, "... nobody there until it is used");
        use(g, maker);
        ticks(g, 30);
        check(made.active && made.kind == static_cast<std::uint8_t>(ActorKind::Scientist),
              "... used, it makes a civilian");
    }

    /// They Hunger's makers of people (they21's zombie cops, they47's
    /// scientists): each a maker, and what it makes has its maker's flags
    /// -- a zombie cop (64) in a zombie's skin, on the monsters' side; a
    /// scientist (with the maker's 512, its own) one of the living.
    void testHungerMakers(const char *valve)
    {
        BoxRoom room;
        room.mins[0] = -512;
        room.maxs[0] = 512;
        room.mins[1] = -512;
        room.maxs[1] = 512;
        room.maxs[2] = 192;
        room.extraEntities =
            entity("\"classname\" \"monstermaker\"\n\"monstertype\" \"monster_barney\"\n\"monstercount\" \"1\"\n"
                   "\"m_imaxlivechildren\" \"5\"\n\"spawnflags\" \"576\"\n\"targetname\" \"cop\"\n"
                   "\"netname\" \"discoverer\"\n\"origin\" \"-200 300 0\"\n") +
            entity("\"classname\" \"monstermaker\"\n\"monstertype\" \"monster_scientist\"\n\"monstercount\" \"1\"\n"
                   "\"m_imaxlivechildren\" \"3\"\n\"spawnflags\" \"512\"\n\"targetname\" \"sci\"\n"
                   "\"origin\" \"200 300 0\"\n");
        // (The game's own folder keeps its models in archives: the valve
        // folder's people stand in for them.)
        const GameId was = activeGame;
        activeGame = kGameHunger;
        auto game = cook(room, valve);
        activeGame = was;
        check(game->ok, "the room of They Hunger's makers of people cooks");
        if (!game->ok)
            return;
        Game &g = *game;
        standAt(g, 0, -400);
        const int cop = named(g, "cop", LogicKind::Maker), sci = named(g, "sci", LogicKind::Maker);
        check(cop >= 0 && sci >= 0, "a maker of guards and one of scientists are makers");
        if (cop < 0 || sci < 0)
            return;
        const ActorState &guard = g.actors.states[g.view.logic[cop].extra[0]];
        const ActorState &scientist = g.actors.states[g.view.logic[sci].extra[0]];
        check(!guard.active && !scientist.active, "... nobody there until they are used");
        use(g, cop);
        use(g, sci);
        ticks(g, 60);
        const int skin = guard.skin;
        check(guard.active && guard.kind == static_cast<std::uint8_t>(ActorKind::Guard) && zombieCop(guard) &&
                  (skin == 1 || skin == 2) && actorClass(guard) == kClassAlienMonster,
              "used, one makes a zombie cop, a zombie's face on him, on the monsters' side");
        check(scientist.active && scientist.kind == static_cast<std::uint8_t>(ActorKind::Scientist) &&
                  !(scientist.item & kPersonPreDisaster) && actorClass(scientist) == kClassHumanPassive,
              "... the other a scientist, one of the living");
    }

    /// They Hunger's blood: its headcrabs, zombies, bullsquids, houndeyes
    /// and alien grunts bleed red, its alien slave not at all (but a round
    /// or a blow still meets flesh); people as ever. Half-Life's, yellow.
    void testHungerBlood()
    {
        const auto k = [](ActorKind kind) { return static_cast<std::uint8_t>(kind); };
        const GameId was = activeGame;
        activeGame = kGameHunger;
        const bool hunger = bloodOf(k(ActorKind::Headcrab)) == kBloodRed && bloodOf(k(ActorKind::BabyCrab)) == kBloodRed &&
                            bloodOf(k(ActorKind::Zombie)) == kBloodRed && bloodOf(k(ActorKind::Bullsquid)) == kBloodRed &&
                            bloodOf(k(ActorKind::Houndeye)) == kBloodRed &&
                            bloodOf(k(ActorKind::AlienGrunt)) == kBloodRed && bloodOf(k(ActorKind::Slave)) == kBloodNone &&
                            isFlesh(k(ActorKind::Slave)) && bloodOf(k(ActorKind::Controller)) == kBloodYellow &&
                            bloodOf(k(ActorKind::Scientist)) == kBloodRed;
        activeGame = kGameHalfLife;
        const bool halfLife = bloodOf(k(ActorKind::Zombie)) == kBloodYellow &&
                              bloodOf(k(ActorKind::Slave)) == kBloodYellow && isFlesh(k(ActorKind::Slave));
        activeGame = was;
        check(hunger, "in They Hunger, its beasts bleed red and its alien slave not at all");
        check(halfLife, "... in Half-Life, yellow");
    }

    /// They Hunger's monsters take the map's "health" over the game's
    /// (a barney's, a zombie's, a scientist's); one without keeps the
    /// game's; Half-Life's never take it.
    void testHungerHealth(const char *valve)
    {
        const auto cookRoom = [valve](GameId game)
        {
            BoxRoom room;
            room.mins[0] = room.mins[1] = -512;
            room.maxs[0] = room.maxs[1] = 512;
            room.maxs[2] = 192;
            room.extraEntities =
                entity("\"classname\" \"monster_barney\"\n\"health\" \"75\"\n\"origin\" \"-300 300 0\"\n") +
                entity("\"classname\" \"monster_zombie\"\n\"health\" \"130\"\n\"origin\" \"-100 300 0\"\n") +
                entity("\"classname\" \"monster_scientist\"\n\"health\" \"2\"\n\"origin\" \"100 300 0\"\n") +
                entity("\"classname\" \"monster_barney\"\n\"origin\" \"300 300 0\"\n");
            const GameId was = activeGame;
            activeGame = game;
            auto g = cook(room, valve);
            activeGame = was;
            return g;
        };
        const auto healthOf = [&](GameId game)
        {
            std::array<int, 4> out{-1, -1, -1, -1};
            auto g = cookRoom(game);
            if (!g->ok)
                return out;
            const GameId was = activeGame;
            activeGame = game;
            g->player.origin[1] = fxFromInt(-400);
            for (int t = 0; t < 1000; t += 33)
            {
                logicTick(g->logic, g->player, 33);
                monstersTick(g->logic, g->player, 33);
                g->drain();
            }
            // (Each by where it stands: x -300, -100, 100, 300.)
            for (int i = 0; i < g->actors.recordCount; ++i)
            {
                const int x = fxToInt(g->actors.records[i].origin[0]), at = (x + 300) / 200;
                if (isPerson(g->actors.records[i].kind) || g->actors.records[i].kind == static_cast<std::uint8_t>(ActorKind::Zombie))
                    if (x % 100 == 0 && at >= 0 && at < 4)
                        out[at] = g->actors.states[i].health;
            }
            activeGame = was;
            return out;
        };
        const std::array<int, 4> th = healthOf(kGameHunger), hl = healthOf(kGameHalfLife);
        std::printf("test_round39: health, They Hunger %d %d %d %d, Half-Life %d %d %d %d\n", th[0], th[1], th[2], th[3],
                    hl[0], hl[1], hl[2], hl[3]);
        check(th[0] == 75 && th[1] == 130 && th[2] == 2 && th[3] == hl[3] && th[3] > 0,
              "They Hunger's barney, zombie and scientist have the map's health; one without, the game's");
        check(hl[0] == hl[3] && hl[1] != 130 && hl[2] != 2, "... Half-Life's have the game's whatever the map says");
    }

    /// They Hunger's scientists: Luther darker only in the first skin (the
    /// map's others kept, a priest's or a patient's), dead or alive; and
    /// one who follows a hurt player never heals him, as Half-Life's does.
    void testHungerScientists(const char *valve)
    {
        const auto cookRoom = [valve](GameId game, const std::string &more)
        {
            BoxRoom room;
            room.mins[0] = room.mins[1] = -512;
            room.maxs[0] = room.maxs[1] = 512;
            room.maxs[2] = 192;
            room.extraEntities = more;
            const GameId was = activeGame;
            activeGame = game;
            auto g = cook(room, valve);
            activeGame = was;
            return g;
        };
        const auto sci = [](const char *cls, int body, int skin, int x)
        {
            return entity(std::string("\"classname\" \"") + cls + "\"\n\"body\" \"" + std::to_string(body) +
                          "\"\n\"skin\" \"" + std::to_string(skin) + "\"\n\"origin\" \"" + std::to_string(x) +
                          " 300 0\"\n");
        };
        const std::string luthers = sci("monster_scientist", 2, 0, -300) + sci("monster_scientist", 2, 2, -150) +
                                    sci("monster_scientist", 2, 4, 0) + sci("monster_scientist_dead", 2, 0, 150) +
                                    sci("monster_scientist_dead", 2, 2, 300);
        auto hunger = cookRoom(kGameHunger, luthers), halfLife = cookRoom(kGameHalfLife, luthers);
        check(hunger->ok && halfLife->ok && hunger->actors.recordCount == 5 && halfLife->actors.recordCount == 5,
              "rooms of Luthers cook");
        if (!hunger->ok || !halfLife->ok || hunger->actors.recordCount != 5 || halfLife->actors.recordCount != 5)
            return;
        const auto skins = [](const Game &g)
        {
            std::array<int, 5> out{};
            for (int i = 0; i < 5; ++i)
                out[i] = static_cast<int>((g.actors.records[i].item >> kActorSkinShift) & 0xFFu);
            return out;
        };
        const std::array<int, 5> th = skins(*hunger), hl = skins(*halfLife);
        std::printf("test_round39: Luther's skins, They Hunger %d %d %d %d %d, Half-Life %d %d %d %d %d\n", th[0], th[1],
                    th[2], th[3], th[4], hl[0], hl[1], hl[2], hl[3], hl[4]);
        check(th == (std::array<int, 5>{1, 2, 4, 1, 2}),
              "in They Hunger, Luther is darker over the first skin only, dead or alive");
        check(hl[0] == 1 && hl[1] == 3, "... in Half-Life, as before");

        // A scientist following the player, who is hurt: healed in
        // Half-Life, never in They Hunger.
        const auto healed = [&](GameId game)
        {
            auto g = cookRoom(game, sci("monster_scientist", 0, 0, 0));
            if (!g->ok || g->actors.recordCount < 1)
                return -1;
            const GameId was = activeGame;
            activeGame = game;
            ActorState &him = g->actors.states[0];
            const fx eye[3] = {him.pos[0] + fxFromInt(48), him.pos[1], him.pos[2] + fxFromInt(60)};
            const fx forward[3] = {-kFxOne, 0, 0};
            g->player.origin[0] = eye[0];
            g->player.origin[1] = eye[1];
            g->player.origin[2] = him.pos[2] + kStandingFeet;
            for (int t = 0; t < 2000; t += 33)
            {
                logicTick(g->logic, g->player, 33);
                monstersTick(g->logic, g->player, 33);
                g->drain();
            }
            const bool follows = personUse(g->logic, g->player, eye, forward);
            g->player.health = 20;
            for (int t = 0; t < 8000; t += 33)
            {
                logicTick(g->logic, g->player, 33);
                monstersTick(g->logic, g->player, 33);
                g->drain();
            }
            activeGame = was;
            return follows ? g->player.health - 20 : -1;
        };
        const int healedHl = healed(kGameHalfLife), healedTh = healed(kGameHunger);
        std::printf("test_round39: a follower heals the player %d in Half-Life, %d in They Hunger\n", healedHl, healedTh);
        check(healedHl > 0, "Half-Life's scientist heals the hurt player he follows");
        check(healedTh == 0, "... They Hunger's never does");
    }

    /// They Hunger's suit with no HEV in it (flag 32): cooked so, it says
    /// nothing as it is put on; worn, batteries, the long jump and the
    /// suit's words are not for it. One without the flag is a suit as ever.
    void testHungerRedSuit(const char *valve)
    {
        const auto cookSuit = [valve](GameId game, int flags)
        {
            BoxRoom room;
            room.extraEntities = entity("\"classname\" \"item_suit\"\n\"spawnflags\" \"" + std::to_string(flags) +
                                        "\"\n\"origin\" \"64 0 0\"\n");
            const GameId was = activeGame;
            activeGame = game;
            auto g = cook(room, valve);
            activeGame = was;
            return g;
        };
        const auto suitOf = [](const Game &g)
        {
            for (int i = 0; i < g.actors.recordCount; ++i)
            {
                if (g.actors.states[i].item == static_cast<std::uint8_t>(ItemKind::Suit))
                    return i;
            }
            return -1;
        };
        auto red = cookSuit(kGameHunger, 33), plain = cookSuit(kGameHunger, 0), halfLife = cookSuit(kGameHalfLife, 32);
        const int redAt = suitOf(*red), plainAt = suitOf(*plain), halfLifeAt = suitOf(*halfLife);
        check(red->ok && plain->ok && halfLife->ok && redAt >= 0 && plainAt >= 0 && halfLifeAt >= 0,
              "rooms with a suit in them cook");
        if (redAt < 0 || plainAt < 0 || halfLifeAt < 0)
            return;
        const std::uint32_t word = red->actors.records[redAt].item;
        check((word & kItemSuitNoHev) != 0 && itemSuitLine(word) < 0 && itemWordOk(word, 0, 0),
              "They Hunger's suit with flag 32 is cooked with no HEV in it, and no logon");
        check((plain->actors.records[plainAt].item & kItemSuitNoHev) == 0 &&
                  (halfLife->actors.records[halfLifeAt].item & kItemSuitNoHev) == 0,
              "... one without the flag, or Half-Life's with it, as ever");

        const GameId was = activeGame;
        activeGame = kGameHunger;
        Arsenal redArs{}, plainArs{};
        Game &r = *red, &p = *plain;
        r.player.arsenal = &redArs;
        p.player.arsenal = &plainArs;
        std::uint32_t got = 0;
        const bool tookRed = itemPickUp(r.logic, r.player, redAt);
        const bool tookPlain = itemPickUp(p.logic, p.player, plainAt);
        check(tookRed && tookPlain && (r.player.inv.have & kHaveSuit) && (p.player.inv.have & kHaveSuit),
              "both suits are put on");
        check(suitNoHev(r.player) && !suitNoHev(p.player), "... the one with no HEV in it says so");
        const auto take = [&](Game &g, ItemKind item)
        { return hldata::detail::itemTake(g.player, static_cast<std::uint8_t>(item), got); };
        check(!take(r, ItemKind::Battery) && r.player.inv.armor == 0 && !take(r, ItemKind::LongJump) &&
                  !(redArs.have & kArsenalLongJump),
              "in it, a battery and the long jump are left lying");
        check(r.player.suit.waitMs == 0 && p.player.suit.waitMs > 0,
              "... it says nothing as it goes on; the other its logon");
        check(take(p, ItemKind::Battery) && p.player.inv.armor > 0 && take(p, ItemKind::LongJump),
              "... in the other, taken");
        suitUpdate(r.player, kSuitDmg0, 0);
        suitUpdate(p.player, kSuitDmg0, 0);
        const auto queued = [](const Game &g, int line)
        {
            for (const std::int8_t slot : g.player.suit.queue)
                if (slot == line)
                    return true;
            return false;
        };
        check(!queued(r, kSuitDmg0) && r.player.suit.queue[0] < 0 && queued(p, kSuitDmg0),
              "... and it says nothing of a hurt, as the other does");
        check((kArsenalKept & kArsenalNoHev) != 0, "... and it is kept through a save and a change of level");
        // (they15 takes the weapons just before They Hunger 2: its suit is
        // not taken by one who wears one, and the display was orange.)
        BoxRoom room;
        room.extraEntities = entity("\"classname\" \"player_weaponstrip\"\n\"targetname\" \"strip\"\n");
        auto stripped = cook(room);
        const int strip = stripped->ok ? named(*stripped, "strip", LogicKind::WeaponStrip) : -1;
        check(strip >= 0, "a room with a weapon strip cooks");
        for (const bool noHev : {true, false})
        {
            if (strip < 0)
                break;
            Arsenal worn{};
            stripped->player.arsenal = &worn;
            stripped->player.inv.have = static_cast<std::uint8_t>(kHaveSuit | (1u << kWeaponGlock));
            suitTaken(stripped->player, noHev);
            worn.have |= 1u;
            use(*stripped, strip);
            check(stripped->player.inv.have == kHaveSuit && (worn.have & kArsenalWeapons) == 0 &&
                      suitNoHev(stripped->player) == noHev,
                  noHev ? "... stripped of the weapons, the suit with no HEV is still that one"
                        : "... and the other still the other");
        }
        activeGame = was;
    }

    /// A body, a gun: what the game tosses comes down on the faces of a brush
    /// whose bounds it begins in (they5's, on a ledge of one brush with the
    /// wall above it), not through it to the floor.
    void testFallInBounds()
    {
        BoxRoom room;
        // (A wedge: 96 high at its low x, nothing at its high x, so that its
        // bounds are half air.)
        BrushBox wedge = volume("func_wall", -64, -64, 0, 64, 64, 96, "");
        wedge.cuts.push_back({0.6f, 0.0f, 0.8f, 38.4f});
        room.brushes.push_back(wedge);
        auto game = cook(room);
        check(game->ok, "the room with a wedge cooks");
        if (!game->ok)
            return;
        // At x = 0 its face is at 48.
        fx on[3] = {0, 0, fxFromInt(60)};
        check(pointToFloor(game->move, on, fxFromInt(256)) && on[2] >= fxFromInt(48) && on[2] < fxFromInt(48) + kFxOne / 8,
              "what falls from inside a brush's bounds lands on its face");
        fx beside[3] = {fxFromInt(100), 0, fxFromInt(60)};
        check(pointToFloor(game->move, beside, fxFromInt(256)) && beside[2] >= 0 && beside[2] < kFxOne / 8,
              "... and beside it, on the floor");
        fx high[3] = {fxFromInt(100), 0, fxFromInt(60)};
        check(!pointToFloor(game->move, high, fxFromInt(20)) && high[2] == fxFromInt(60),
              "... and too high up, it stays where it is");
    }

    /// An env_laser stops where it lands, not beside a brush it passes; an
    /// env_beam is drawn from end to end, hurts what is in its way all the
    /// same, and sparks once, as it is switched on (of1a1's lasers).
    void testBeamsWhole(const char *valve)
    {
        BoxRoom room;
        room.mins[0] = room.mins[1] = -256;
        room.maxs[0] = room.maxs[1] = 256;
        room.brushes.push_back(volume("func_wall", -20, 8, 0, 20, 40, 96, ""));
        room.brushes.push_back(volume("func_breakable", -20, -120, 0, 20, -80, 96, "\"targetname\" \"box\"\n\"health\" \"20\"\n"));
        const std::string look = "\"texture\" \"sprites/laserbeam.spr\"\n\"renderamt\" \"150\"\n\"damage\" \"100\"\n";
        room.extraEntities =
            entity("\"classname\" \"info_target\"\n\"targetname\" \"past\"\n\"origin\" \"300 0 50\"\n") +
            entity("\"classname\" \"info_target\"\n\"targetname\" \"a\"\n\"origin\" \"-200 -100 50\"\n") +
            entity("\"classname\" \"info_target\"\n\"targetname\" \"b\"\n\"origin\" \"200 -100 50\"\n") +
            entity("\"classname\" \"env_laser\"\n\"targetname\" \"laser\"\n\"spawnflags\" \"1\"\n\"LaserTarget\" \"past\"\n"
                   "\"width\" \"20\"\n\"origin\" \"-200 0 50\"\n" + look) +
            entity("\"classname\" \"env_beam\"\n\"targetname\" \"beam\"\n\"spawnflags\" \"98\"\n\"LightningStart\" \"a\"\n"
                   "\"LightningEnd\" \"b\"\n\"life\" \"0\"\n\"BoltWidth\" \"20\"\n\"renderfx\" \"3\"\n" + look);
        auto game = cook(room, valve);
        check(game->ok, "the room of beams cooks");
        if (!game->ok)
            return;
        Game &g = *game;
        const int laser = named(g, "laser", LogicKind::Beam), beam = named(g, "beam", LogicKind::Beam);
        const int box = named(g, "box", LogicKind::Breakable);
        check(laser >= 0 && beam >= 0 && box >= 0, "a laser, a beam and a box are cooked");
        if (laser < 0 || beam < 0 || box < 0)
            return;
        g.actors.effectLimit = kMaxEffects; // (a DSi's: sparks fly there only)
        standAt(g, 0, 200);
        ticks(g, 10);
        fx from[3], to[3];
        beamEnds(g.logic, laser, from, to);
        check(to[0] > fxFromInt(250) && to[0] < fxFromInt(260) && std::abs(to[1]) < kFxOne,
              "a laser that passes close by a brush goes on to the wall");
        const auto sparks = [&g]
        {
            int n = 0;
            for (const Effect &effect : g.actors.effects)
                n += effect.kind == kEffectSparks && effect.leftMs > 0;
            return n;
        };
        check(!g.states[box].dead && sparks() == 0, "the beam is off: the box is whole, and nothing sparks");
        use(g, beam);
        const int thrown = sparks();
        beamEnds(g.logic, beam, from, to);
        check(to[0] == fxFromInt(200) && from[0] == fxFromInt(-200), "a beam goes from end to end");
        g.frame();
        beamEnds(g.logic, beam, from, to);
        check(to[0] == fxFromInt(200), "... through the box in its way, too");
        ticks(g, 30);
        check(g.states[box].dead, "... which it burns");
        ticks(g, 90);
        check(thrown == 1 && sparks() == 0, "... and it sparks as it comes on, and no more");
        // Its light: 150 and 64 more and less, as the map says (fx 3), once
        // round in 3.14 seconds; the laser's says nothing, and keeps the same.
        const LogicRecord &swells = g.view.logic[beam];
        check(beamFx(swells) == 3 && beamFx(g.view.logic[laser]) == 0, "a beam's render fx is kept");
        int least = 31, most = 0, turns = 0;
        for (std::uint32_t clock = 0; clock < 6000; ++clock)
        {
            const int now = beamAlpha(swells, 3, beam, clock);
            least = std::min(least, now);
            most = std::max(most, now);
            turns += now >= 18 && beamAlpha(swells, 3, beam, clock + 1) < 18;
            check(beamAlpha(g.view.logic[laser], 0, laser, clock) == 18, "a laser with none keeps its light");
        }
        check(least == 10 && most == 26, "... it goes from faint to bright and back");
        check(turns >= 31 && turns <= 32, "... in the game's time");
        // (A clock that has run for weeks goes on without a jump.)
        for (std::uint32_t clock = 0xFFFFFF00u; clock != 0x100; ++clock)
            check(std::abs(beamAlpha(swells, 3, beam, clock) - beamAlpha(swells, 3, beam, clock + 1)) <= 1,
                  "... with no jump");
        int shown = 0;
        for (std::uint32_t clock = 0; clock < 6000; ++clock)
            shown += beamAlpha(swells, 13, beam, clock) != 0;
        check(shown > 2400 && shown < 3600, "one that flickers is gone half the time");
    }

    /// They Hunger's weapons: what lies about is cooked as its own (and
    /// Half-Life's hornetgun and egon as its chaingun and flamethrower);
    /// taken, each is in its own place among the bits and its slot, with
    /// what it comes with; the shovel and the spanner swing as the crowbar
    /// does, by their own measures.
    void testHungerWeapons(const char *valve)
    {
        const GameId was = activeGame;
        activeGame = kGameHunger;
        BoxRoom room;
        room.extraEntities =
            entity("\"classname\" \"monster_zombie\"\n\"angles\" \"0 180 0\"\n\"origin\" \"60 0 0\"\n") +
            entity("\"classname\" \"weapon_th_shovel\"\n\"origin\" \"-60 60 16\"\n") +
            entity("\"classname\" \"weapon_hornetgun\"\n\"origin\" \"-60 -60 16\"\n") +
            entity("\"classname\" \"weapon_egon\"\n\"origin\" \"-80 -60 16\"\n") +
            entity("\"classname\" \"ammo_einar1\"\n\"origin\" \"-80 60 16\"\n");
        auto game = std::make_unique<Game>();
        std::string error;
        game->pretendModels = {"w_shovel", "w_tfac", "w_egon", "w_antidote"};
        game->ok = game->bsp.parse(buildBoxRoom(room), error);
        if (game->ok)
            finish(*game, nullptr, valve);
        check(game->ok, "the room of They Hunger's weapons cooks");
        if (!game->ok)
        {
            activeGame = was;
            return;
        }
        Game &g = *game;
        int zed = -1;
        std::uint32_t lying = 0;
        for (int i = 0; i < g.actors.count; ++i)
        {
            const ActorState &a = g.actors.states[i];
            zed = a.kind == static_cast<std::uint8_t>(ActorKind::Zombie) ? i : zed;
            if (a.kind == static_cast<std::uint8_t>(ActorKind::Item))
                lying |= 1u << ((a.item & 0xFF) - static_cast<std::uint32_t>(ItemKind::Shovel));
        }
        const auto bit = [](ItemKind k) { return 1u << (static_cast<int>(k) - static_cast<int>(ItemKind::Shovel)); };
        check(zed >= 0 && lying == (bit(ItemKind::Shovel) | bit(ItemKind::Chaingun) | bit(ItemKind::Flamethrower) |
                                    bit(ItemKind::RifleRounds)),
              "a zombie; the shovel, the chaingun (the hornetgun's), the flamethrower (the egon's) and the rifles' "
              "rounds lying about as They Hunger's");
        if (zed < 0)
        {
            activeGame = was;
            return;
        }

        Arsenal ars{};
        g.player.arsenal = &ars;
        std::uint32_t got = 0;
        const auto take = [&](ItemKind item)
        { return hldata::detail::itemTake(g.player, static_cast<std::uint8_t>(item), got); };
        check(take(ItemKind::Shovel) && take(ItemKind::Spanner) && !take(ItemKind::Shovel) &&
                  hasWeapon(g.player, kWeaponShovel) && hasWeapon(g.player, kWeaponSpanner) &&
                  ars.haveOf == 3u && weaponBits(g.player) == (1u << kWeaponShovel | 1u << kWeaponSpanner) &&
                  weaponCategory(kWeaponShovel) == 1 && weaponCategory(kWeaponSpanner) == 1,
              "the shovel and the spanner are taken once, in the first slot, in Opposing Force's bits");
        check(take(ItemKind::Ap9) && ars.of[kThAp9Clip] == 40 && ars.of[kThAp9] == 40 && take(ItemKind::Ap9) &&
                  ars.of[kThAp9] == 120 && take(ItemKind::Ap9Clip) && ars.of[kThAp9] == 160 &&
                  weaponCategory(kWeaponAp9) == 2,
              "the AP9 comes with 40 in it and 40 more; another is 80, a clip 40");
        check(take(ItemKind::Hkg36) && take(ItemKind::Einar1) && ars.of[kThHkg36Clip] == 5 &&
                  ars.of[kThEinar1Clip] == 5 && ars.of[kThRifle] == 0 && take(ItemKind::Einar1) &&
                  take(ItemKind::RifleRounds) && ars.of[kThRifle] == 10 && weaponCategory(kWeaponEinar1) == 3,
              "each rifle comes with five in it; another, or a box, is five for both");
        check(take(ItemKind::Chaingun) && hasWeapon(g.player, kWeaponHornetgun) && ars.of[kThChaingunClip] == 100 &&
                  take(ItemKind::Chaingun) && g.player.inv.ammo9mm == 100 && weaponCategory(kWeaponHornetgun) == 4,
              "the chaingun is the hornetgun's place, a hundred in it; another a hundred of 9 mm");
        check(take(ItemKind::Medkit) && ars.of[kThMedkit] == 8 && take(ItemKind::Medkit) && ars.of[kThMedkit] == 12 &&
                  !take(ItemKind::Medkit) && weaponCategory(kWeaponMedkit) == 5,
              "the medkit has eight charges, twelve at most");
        check(take(ItemKind::Flamethrower) && hasWeapon(g.player, kWeaponEgon) && ars.uranium == 25 &&
                  take(ItemKind::Gas) && ars.uranium == 50,
              "the flamethrower is the egon's place, with 25 of its gas; a can is 25 more");
        g.player.inv.current = kWeaponHornetgun;
        check(gunClip(g.player) == &ars.of[kThChaingunClip] && gunSpare(g.player) == &g.player.inv.ammo9mm &&
                  weaponStock(g.player) == nullptr && weaponAmmoShown(kWeaponHornetgun) == AmmoShown::Clip,
              "... it is a gun with a belt, fed the 9 mm");
        activeGame = kGameHalfLife;
        check(!hasWeapon(g.player, kWeaponShovel) && weaponAmmoShown(kWeaponHornetgun) == AmmoShown::Count,
              "in another game, those bits are not They Hunger's");
        activeGame = kGameHunger;

        // The blows: a whole one rested, then one on its heels.
        g.player.origin[0] = fxFromInt(-100);
        g.player.origin[2] = fxFromInt(36);
        for (int i = 0; i < 3; ++i)
            monstersTick(g.logic, g.player, 33);
        g.player.origin[0] = fxFromInt(20);
        const fx eye[3] = {g.player.origin[0], 0, g.player.origin[2] + fxFromInt(4)};
        const fx forward[3] = {kFxOne, 0, 0}, right[3] = {0, -kFxOne, 0}, up[3] = {0, 0, kFxOne};
        const auto swing = [&](std::uint8_t which, int ms, const char **anim)
        {
            g.player.inv.current = which;
            WeaponState weapon;
            weapon.minded = which;
            const int before = g.actors.states[zed].health;
            int blows = 0;
            for (int t = 0; t < ms; t += 33)
            {
                const std::uint32_t did = weaponsTick(g.logic, g.player, weapon, eye, forward, right, up, true, false, 33);
                blows += (did & kWeaponHit) != 0;
                if (weapon.anim != nullptr && *anim == nullptr)
                    *anim = weapon.anim;
            }
            return std::pair<int, int>(blows, before - g.actors.states[zed].health);
        };
        const char *first = nullptr;
        const auto shovel = swing(kWeaponShovel, 330, &first);
        check(shovel.first == 2 && shovel.second == 12 + 6 && first != nullptr &&
                  (std::string(first) == "attack1" || std::string(first).find("hit") != std::string::npos),
              "the shovel: twelve rested, six a quarter of a second on, a swing that lands");
        first = nullptr;
        const auto spanner = swing(kWeaponSpanner, 330, &first);
        check(spanner.first == 2 && spanner.second == 8 + 4 && first != nullptr && std::string(first) == "attack1",
              "the spanner: eight rested, four a fifth of a second on");

        // The guns: rounds a tick at a time, the triggers as given.
        g.actors.states[zed].health = 1000;
        const auto shots = [&](std::uint8_t which, WeaponState &weapon, int ms, bool attack, bool second,
                               bool reload = false)
        {
            g.player.inv.current = which;
            weapon.minded = which;
            int fired = 0;
            for (int t = 0; t < ms; t += 33)
            {
                const std::uint32_t did = weaponsTick(g.logic, g.player, weapon, eye, forward, right, up, attack, false,
                                                      33, second, 0, reload && t == 0);
                fired += (did & kWeaponFired) != 0;
            }
            return fired;
        };
        {
            WeaponState weapon;
            const int before = g.actors.states[zed].health;
            const int held = shots(kWeaponAp9, weapon, 330, true, false);
            check(held == 3 && ars.of[kThAp9Clip] == 37 && before - g.actors.states[zed].health == 3 * 5,
                  "the AP9: an eighth of a second apart while it is held, the MP5's five each");
            shots(kWeaponAp9, weapon, 700, false, false);
            const int pressed = shots(kWeaponAp9, weapon, 33, false, true);
            const int rest = shots(kWeaponAp9, weapon, 200, false, false);
            check(pressed == 1 && rest == 2 && ars.of[kThAp9Clip] == 34 && shots(kWeaponAp9, weapon, 330, true, false) == 0,
                  "... the other trigger: three, the last two after it is let go, then six tenths of a second");
            ars.of[kThAp9Clip] = 0;
            ars.of[kThAp9] = 50;
            weapon.cooldownMs = 0;
            shots(kWeaponAp9, weapon, 1000, false, false);
            const bool late = ars.of[kThAp9Clip] == 0;
            shots(kWeaponAp9, weapon, 900, false, false);
            check(late && ars.of[kThAp9Clip] == 40 && ars.of[kThAp9] == 10 && shots(kWeaponAp9, weapon, 900, true, false) == 0 &&
                      shots(kWeaponAp9, weapon, 300, true, false) > 0,
                  "... empty, it reloads by itself: filled at 1.8 seconds, firing at 2.9");
        }
        {
            WeaponState weapon;
            check(take(ItemKind::Taurus) && ars.of[kThTaurusClip] == 10 && ars.of[kThTaurus] == 10,
                  "the Taurus comes with ten in it and ten more");
            ars.of[kThTaurusClip] = 2;
            ars.of[kThTaurus] = 10;
            const int before = g.actors.states[zed].health;
            const int held = shots(kWeaponTaurus, weapon, 330, true, false);
            // (Not aimed: a round may find the head, three times as hard.)
            const int hurt = before - g.actors.states[zed].health;
            check(held == 2 && ars.of[kThTaurusClip] == 0 && hurt >= 2 * 8 && hurt % 8 == 0 &&
                      weapon.anim != nullptr && std::string(weapon.anim) == "shoot_empty",
                  "the Taurus: a quarter of a second apart, the pistol's eight each, its last with the slide back");
            weapon.cooldownMs = 0;
            check(shots(kWeaponTaurus, weapon, 2050, false, false, true) == 0 && ars.of[kThTaurusClip] == 10 &&
                      ars.of[kThTaurus] == 0,
                  "... reloaded in two seconds");
        }
        {
            WeaponState weapon;
            ars.of[kThHkg36Clip] = 5;
            ars.of[kThRifle] = 10;
            ars.zoomed = 0;
            const int before = g.actors.states[zed].health;
            const int hip = shots(kWeaponHkg36, weapon, 330, true, false);
            const int hurt = before - g.actors.states[zed].health;
            check(hip == 3 && ars.of[kThHkg36Clip] == 2 && hurt >= 3 * 40 && hurt % 40 == 0 && ars.zoomed == 0,
                  "the G36 from the hip: nine a second, not aimed, the .357's forty each");
            shots(kWeaponHkg36, weapon, 200, false, false);
            shots(kWeaponHkg36, weapon, 33, false, true);
            const bool raisedSight = ars.zoomed != 0;
            const int sighted = shots(kWeaponHkg36, weapon, 800, true, false);
            check(raisedSight && sighted == 2 && ars.of[kThHkg36Clip] == 0 && ars.zoomed != 0,
                  "... the other trigger puts its sight up: then three quarters of a second apart");
            shots(kWeaponHkg36, weapon, 800, false, false);
            const bool down = ars.zoomed == 0 && weapon.loading == 2 && ars.of[kThHkg36Clip] == 0;
            shots(kWeaponHkg36, weapon, 3400, false, false);
            check(down && ars.of[kThHkg36Clip] == 5 && ars.of[kThRifle] == 5,
                  "... empty, it reloads by itself, its sight down: the rounds in at 3.3 seconds");
            ars.zoomed = 1;
            weapon.minded = kWeaponAp9;
            g.player.inv.current = kWeaponHkg36;
            weaponsTick(g.logic, g.player, weapon, eye, forward, right, up, false, false, 33);
            check(ars.zoomed == 0, "... and its sight is down when it is taken in hand");
        }
        {
            WeaponState weapon;
            ars.of[kThEinar1Clip] = 1;
            ars.of[kThRifle] = 5;
            shots(kWeaponEinar1, weapon, 33, false, true);
            const int sighted = shots(kWeaponEinar1, weapon, 33, true, false);
            check(ars.zoomed != 0 && sighted == 1 && weapon.anim != nullptr && std::string(weapon.anim) == "fire",
                  "the other rifle, its sight up, fires as it is aimed");
            shots(kWeaponEinar1, weapon, 800, false, false);
            const bool lowered = ars.zoomed == 0 && weapon.anim != nullptr && std::string(weapon.anim) == "autoholster";
            const int early = shots(kWeaponEinar1, weapon, 600, true, false);
            const bool waits = ars.of[kThEinar1Clip] == 5 && ars.of[kThRifle] == 0 && weapon.loading == 3;
            shots(kWeaponEinar1, weapon, 1100, false, false);
            const bool raised = weapon.loading == 0 && weapon.anim != nullptr && std::string(weapon.anim) == "autodraw";
            const int after = shots(kWeaponEinar1, weapon, 500, true, false);
            check(lowered && early == 0 && waits && raised && after >= 1 && std::string(weapon.anim) == "autofire",
                  "... empty, lowered and filled in half a second, worked once the triggers are let go, raised, "
                  "and from the hip again two seconds on");
        }
        {
            WeaponState weapon;
            ars.of[kThChaingunClip] = 7;
            g.player.inv.ammo9mm = 200;
            const int before = g.actors.states[zed].health;
            const int first = shots(kWeaponHornetgun, weapon, 660, true, false);
            const int hurt = before - g.actors.states[zed].health;
            check(first == 2 && ars.of[kThChaingunClip] == 3 && hurt >= 8 * 5 && hurt % 5 == 0,
                  "the chaingun: spun up for 0.4 s, then two rounds a tenth of a second, four of the MP5's bullets");
            const int rest = shots(kWeaponHornetgun, weapon, 400, true, false);
            check(rest == 2 && ars.of[kThChaingunClip] == 0 && weapon.loading == 0 && weapon.anim != nullptr &&
                      std::string(weapon.anim) == "spindown",
                  "... its last round two bullets; empty, it spins down");
            shots(kWeaponHornetgun, weapon, 3300, false, false);
            check(ars.of[kThChaingunClip] == 100 && g.player.inv.ammo9mm == 100 && weapon.loading == 0 &&
                      weapon.anim != nullptr && std::string(weapon.anim) == "draw",
                  "... then reloads by itself from the 9 mm: lowered, filled, worked and raised");
            shots(kWeaponHornetgun, weapon, 300, false, false);
            const int again = shots(kWeaponHornetgun, weapon, 500, true, false);
            shots(kWeaponHornetgun, weapon, 200, false, false);
            check(again == 1 && weapon.loading == 0 && std::string(weapon.anim) == "spindown",
                  "... let go, it spins down a moment on");
        }
        {
            WeaponState weapon;
            ars.of[kThMedkit] = 2;
            g.player.health = 100;
            shots(kWeaponMedkit, weapon, 330, true, false);
            const bool full = ars.of[kThMedkit] == 2 && weapon.loading == 0;
            g.player.health = 50;
            shots(kWeaponMedkit, weapon, 33, true, false);
            shots(kWeaponMedkit, weapon, 1300, false, false);
            check(full && g.player.health == 75 && ars.of[kThMedkit] == 1,
                  "the medkit: nothing at full health; else 25 and a charge 1.2 s on, the trigger let go");
            weapon.cooldownMs = 0;
            ars.of[kThMedkit] = 2;
            g.player.health = 40;
            shots(kWeaponMedkit, weapon, 2300, true, false);
            const int once = g.player.health;
            shots(kWeaponMedkit, weapon, 1400, true, false);
            check(once == 65 && g.player.health == 90 && ars.of[kThMedkit] == 0,
                  "... held, a heal each 2.4 s");
            weapon.cooldownMs = 0;
            g.player.health = 50;
            shots(kWeaponMedkit, weapon, 1300, true, false);
            check(g.player.health == 50 && weapon.loading == 0, "... with no charge left, none");
            ars.of[kThMedkit] = 1;
            weapon.cooldownMs = 0;
            shots(kWeaponMedkit, weapon, 33, true, false);
            weapon.minded = kWeaponAp9;
            g.player.inv.current = kWeaponMedkit;
            weaponsTick(g.logic, g.player, weapon, eye, forward, right, up, false, false, 33);
            shots(kWeaponMedkit, weapon, 1300, false, false);
            check(g.player.health == 50 && ars.of[kThMedkit] == 1, "... put away mid-heal, nothing used");
            g.player.health = 100;
        }
        {
            WeaponState weapon;
            ars.uranium = 3;
            const int before = g.actors.states[zed].health;
            const int fired = shots(kWeaponEgon, weapon, 400, true, false);
            int flames = 0;
            for (const Projectile &shot : g.actors.shots)
                flames += shot.active && shot.kind == kShotFlame;
            for (int i = 0; i < 10; ++i)
                monstersTick(g.logic, g.player, 33);
            int left = 0;
            for (const Projectile &shot : g.actors.shots)
                left += shot.active && shot.kind == kShotFlame;
            check(fired == 2 && flames == 2 && left == 0 && ars.uranium == 1 &&
                      before - g.actors.states[zed].health == 2 * 18,
                  "the flamethrower: a flame and a gas each fifth of a second, each burning what it meets for 18");
            g.player.waterLevel = 3;
            weapon.cooldownMs = 0;
            const int wet = shots(kWeaponEgon, weapon, 300, true, false);
            g.player.waterLevel = 0;
            ars.uranium = 0;
            weapon.cooldownMs = 0;
            const int dry = shots(kWeaponEgon, weapon, 300, true, false);
            check(wet == 0 && dry == 0, "... none under water, nor with no gas");
        }
        // What was heard since `count` was last cleared: how many of `sound`,
        // and whether each was at `pitch` (or `pitchFrom`..`pitchTo`) and
        // `volumeFrom`..`volumeTo`.
        const auto heardOf = [&](CommonSound sound, int pitchFrom, int pitchTo, int volumeFrom, int volumeTo, bool &as)
        {
            int n = 0;
            as = true;
            for (int i = 0; i < g.heard.count; ++i)
            {
                const SoundEvent &e = g.heard.events[i];
                if (e.sound != static_cast<std::uint16_t>(sound) || (e.flags & kSoundSentence))
                    continue;
                ++n;
                as = as && e.pitch >= pitchFrom && e.pitch <= pitchTo && e.volume >= volumeFrom && e.volume <= volumeTo;
            }
            return n;
        };
        {
            // The pistol: one the map set down with its silencer on is taken
            // with it on; a plain one without, whatever the last one had.
            g.player.inv.ammo9mm = 50;
            g.player.inv.have = static_cast<std::uint8_t>(g.player.inv.have & ~(1u << kWeaponGlock));
            check(take(ItemKind::SilencedGlock) && hunger::silenced(g.player) && g.player.inv.clipGlock == 17 &&
                      take(ItemKind::SilencedGlock) && g.player.inv.ammo9mm == 67 && hunger::silenced(g.player),
                  "the pistol set down with its silencer on is taken with it on; another is its rounds");
            g.player.inv.have = static_cast<std::uint8_t>(g.player.inv.have & ~(1u << kWeaponGlock));
            check(take(ItemKind::Glock) && !hunger::silenced(g.player), "... a plain one has none");
            ars.haveOf = static_cast<std::uint16_t>(ars.haveOf | kArsenalThSilencer);

            WeaponState weapon;
            g.heard.count = 0;
            const int careful = shots(kWeaponGlock, weapon, 340, true, false);
            bool quietly = false, loud = false;
            const int hushed = heardOf(CommonSound::AssassinShot1, 100, 100, 58, 64, quietly) +
                               heardOf(CommonSound::AssassinShot2, 100, 100, 58, 64, loud);
            check(careful == 2 && g.player.inv.clipGlock == 15 && hushed == 2 && quietly && loud &&
                      heardOf(CommonSound::Pistol, 0, 255, 0, 127, loud) == 0,
                  "with its silencer on, its careful shot three tenths apart, an assassin's, a little under half "
                  "as loud");
            shots(kWeaponGlock, weapon, 400, false, false);
            shots(kWeaponGlock, weapon, 33, false, true);
            const bool clip = weapon.anim != nullptr && std::string(weapon.anim) == "add_silencer";
            const int busy = shots(kWeaponGlock, weapon, 2700, true, false);
            const bool still = hunger::silenced(g.player);
            shots(kWeaponGlock, weapon, 100, true, false);
            const bool held = hunger::silenced(g.player);
            shots(kWeaponGlock, weapon, 33, false, false);
            check(clip && busy == 0 && still && held && !hunger::silenced(g.player) && weapon.anim != nullptr &&
                      std::string(weapon.anim) == "draw",
                  "the other trigger takes it off: its clip, and out again without it at 2.75 seconds, once "
                  "both triggers are let go");
            const int early = shots(kWeaponGlock, weapon, 800, true, false);
            g.heard.count = 0;
            const int quick = shots(kWeaponGlock, weapon, 330, true, false);
            check(early == 0 && quick == 2 && heardOf(CommonSound::Pistol, 98, 101, 127, 127, loud) == 2 && loud,
                  "... firing at 3.7: without it, the trigger fires its quick shot, a fifth of a second apart, "
                  "at full");
            shots(kWeaponGlock, weapon, 300, false, false);
            shots(kWeaponGlock, weapon, 33, false, true);
            const bool away = weapon.anim != nullptr && std::string(weapon.anim) == "holster";
            shots(kWeaponGlock, weapon, 990, false, false);
            const bool on = hunger::silenced(g.player) && weapon.loading == 0;
            check(away && on && shots(kWeaponGlock, weapon, 800, true, false) == 0 &&
                      shots(kWeaponGlock, weapon, 200, true, false) == 1,
                  "... and puts it on: away, out again with it at 0.95 seconds, firing at 1.9");
        }
        {
            // The crowbar: its swish at the air only, at its own pitch.
            g.player.inv.have = static_cast<std::uint8_t>(g.player.inv.have | 1u << kWeaponCrowbar);
            const fx back[3] = {-kFxOne, 0, 0}, backRight[3] = {0, kFxOne, 0};
            WeaponState weapon;
            weapon.minded = kWeaponCrowbar;
            g.player.inv.current = kWeaponCrowbar;
            g.heard.count = 0;
            for (int t = 0; t < 600; t += 33)
                weaponsTick(g.logic, g.player, weapon, eye, back, backRight, up, t == 0, false, 33);
            bool pitched = false;
            const int air = heardOf(CommonSound::CrowbarMiss, 94, 109, 127, 127, pitched);
            g.heard.count = 0;
            const std::uint32_t did = weaponsTick(g.logic, g.player, weapon, eye, forward, right, up, true, false, 33);
            bool any = false;
            const int thud = heardOf(CommonSound::CrowbarFlesh, 0, 255, 0, 127, any) +
                             heardOf(CommonSound::CrowbarFlesh2, 0, 255, 0, 127, any) +
                             heardOf(CommonSound::CrowbarFlesh3, 0, 255, 0, 127, any);
            check(air == 1 && pitched && (did & kWeaponHit) && thud == 1 &&
                      heardOf(CommonSound::CrowbarMiss, 0, 255, 0, 127, any) == 0,
                  "They Hunger's crowbar swishes at the air only, at 94 to 109; a blow that lands, its thud alone");
            // Its skeletons (the alien slave's place) ring as bones: under a
            // blow, and a monster's round -- the player's sounds as any.
            ActorState &bones = g.actors.states[zed];
            const std::uint8_t kind = bones.kind;
            bones.kind = static_cast<std::uint8_t>(ActorKind::Slave);
            for (int t = 0; t < 1100; t += 33)
                weaponsTick(g.logic, g.player, weapon, eye, forward, right, up, false, false, 33);
            g.heard.count = 0;
            weaponsTick(g.logic, g.player, weapon, eye, forward, right, up, true, false, 33);
            const int ring = heardOf(CommonSound::KellyHit1, 0, 255, 0, 127, any) +
                             heardOf(CommonSound::KellyHit2, 0, 255, 0, 127, any) +
                             heardOf(CommonSound::KellyHit3, 0, 255, 0, 127, any);
            const int thuds = heardOf(CommonSound::CrowbarFlesh, 0, 255, 0, 127, any) +
                              heardOf(CommonSound::CrowbarFlesh2, 0, 255, 0, 127, any) +
                              heardOf(CommonSound::CrowbarFlesh3, 0, 255, 0, 127, any);
            int other = -1;
            for (int i = 0; i < g.actors.count && other < 0; ++i)
                other = g.actors.states[i].kind == static_cast<std::uint8_t>(ActorKind::Item) ? i : -1;
            g.heard.count = 0;
            fireLine(g.logic, g.player, eye, forward, 4096, 5, true, false, nullptr, other);
            const int theirs = heardOf(CommonSound::KellyBullet1, 0, 255, 0, 127, any) +
                               heardOf(CommonSound::KellyBullet2, 0, 255, 0, 127, any);
            g.heard.count = 0;
            fireLine(g.logic, g.player, eye, forward, 4096, 5, true, false);
            const int mine = heardOf(CommonSound::BulletFlesh, 0, 255, 0, 127, any);
            const int notBones = heardOf(CommonSound::KellyBullet1, 0, 255, 0, 127, any) +
                                 heardOf(CommonSound::KellyBullet2, 0, 255, 0, 127, any);
            bones.kind = kind;
            check(ring == 1 && thuds == 0 && other >= 0 && theirs == 1 && mine == 1 && notBones == 0,
                  "a skeleton rings as bones under a blow, and as its own under a monster's round; the "
                  "player's round sounds as in anything");
        }
        {
            // TNT: thrown as the game's grenade is, and marked as the TNT
            // (kSpriteTnt) -- also once it has all but stopped.
            g.player.inv.grenades = 2;
            g.player.inv.have = static_cast<std::uint8_t>(g.player.inv.have | 1u << kWeaponGrenade);
            const fx back[3] = {-kFxOne, 0, 0}, backRight[3] = {0, kFxOne, 0};
            WeaponState weapon;
            weapon.minded = kWeaponGrenade;
            g.player.inv.current = kWeaponGrenade;
            std::uint32_t did = weaponsTick(g.logic, g.player, weapon, eye, back, backRight, up, true, false, 33);
            for (int t = 33; t < 1000 && !(did & kWeaponFired); t += 33)
                did = weaponsTick(g.logic, g.player, weapon, eye, back, backRight, up, false, false, 33);
            int tnt = -1;
            for (int i = 0; i < kMaxProjectiles; ++i)
                tnt = g.actors.shots[i].active && g.actors.shots[i].kind == kShotGrenade ? i : tnt;
            const bool thrown = (did & kWeaponFired) && tnt >= 0 && g.actors.shots[tnt].sprite == kSpriteTnt;
            bool rolled = false;
            for (int t = 0; t < 2500 && tnt >= 0 && g.actors.shots[tnt].active && !rolled; t += 33)
            {
                monstersTick(g.logic, g.player, 33);
                rolled = g.actors.shots[tnt].sprite == 0x7FFE;
            }
            check(thrown && rolled, "the TNT is thrown as a grenade, marked as the TNT in the air and at rest");
        }
        activeGame = was;
    }

    /// They Hunger's zombies: a voice of their own by the map's "message"
    /// (the folder of its sounds; a maker's passed on to what it makes), in
    /// the map's model when it names one; and the fast one (1024) walks half
    /// again as far as another in the same time.
    /// They Hunger's chicken and hand: headcrabs in their own models (their
    /// makers' too), on the monsters' side, not the prey; the hand with
    /// twice a headcrab's health and bite, silent but for its leap and
    /// bite; the chicken with a voice, and the hand's leap and bite.
    void testHungerCrabs(const char *valve)
    {
        const GameId was = activeGame;
        activeGame = kGameHunger;
        {
            BoxRoom room;
            room.mins[0] = room.mins[1] = -512;
            room.maxs[0] = room.maxs[1] = 512;
            room.maxs[2] = 192;
            room.extraEntities =
                entity("\"classname\" \"monster_th_chicken\"\n\"origin\" \"-200 300 0\"\n") +
                entity("\"classname\" \"einar_hand\"\n\"origin\" \"0 300 0\"\n") +
                entity("\"classname\" \"monster_headcrab\"\n\"origin\" \"200 300 0\"\n") +
                entity("\"classname\" \"monstermaker\"\n\"monstertype\" \"monster_th_chicken\"\n"
                       "\"monstercount\" \"1\"\n\"m_imaxlivechildren\" \"1\"\n\"targetname\" \"hens\"\n"
                       "\"origin\" \"-200 -300 0\"\n") +
                entity("\"classname\" \"monstermaker\"\n\"monstertype\" \"einar_hand\"\n\"monstercount\" \"1\"\n"
                       "\"m_imaxlivechildren\" \"1\"\n\"targetname\" \"hands\"\n\"origin\" \"200 -300 0\"\n");
            auto game = std::make_unique<Game>();
            std::string error;
            game->pretendModels = {"chicken", "thehand"};
            game->ok = game->bsp.parse(buildBoxRoom(room), error);
            if (game->ok)
                finish(*game, nullptr, valve);
            check(game->ok, "the room of They Hunger's chicken and hand cooks");
            if (!game->ok)
            {
                activeGame = was;
                return;
            }
            Game &g = *game;
            int crabs = 0, right = 0;
            for (int i = 0; i < g.actors.recordCount; ++i)
            {
                const ActorRecord &r = g.actors.records[i];
                if (r.kind != static_cast<std::uint8_t>(ActorKind::Headcrab) || r.model >= g.view.modelRefCount)
                    continue;
                ++crabs;
                const std::string model = g.view.modelRefs[r.model].name;
                right += hungerCrab(r) == (model == "chicken"   ? kHeadcrabChicken
                                           : model == "thehand" ? kHeadcrabHand
                                                                : 0u);
            }
            check(crabs == 5 && right == 5, "each is a headcrab in its own model, the makers' too, and knows which");
            const int hens = named(g, "hens", LogicKind::Maker), hands = named(g, "hands", LogicKind::Maker);
            check(hens >= 0 && hands >= 0, "... a maker of chickens and one of hands are makers");
            if (hens >= 0 && hands >= 0)
            {
                standAt(g, 0, 0);
                use(g, hens);
                use(g, hands);
                ticks(g, 30);
                const ActorState &hen = g.actors.states[g.view.logic[hens].extra[0]];
                const ActorState &hand = g.actors.states[g.view.logic[hands].extra[0]];
                check(hen.active && hungerCrab(hen) == kHeadcrabChicken && actorClass(hen) == kClassAlienMonster &&
                          hand.active && hungerCrab(hand) == kHeadcrabHand && actorClass(hand) == kClassAlienMonster,
                      "... used, they make a chicken and a hand, on the monsters' side");
            }
            for (int i = 0; i < g.actors.count; ++i)
            {
                const ActorState &a = g.actors.states[i];
                if (a.kind == static_cast<std::uint8_t>(ActorKind::Headcrab) && hungerCrab(a) == 0)
                    check(actorClass(a) == kClassAlienPrey, "... the game's headcrab is still the prey");
            }
        }
        // Their ways, on a headcrab in the game's own model (pretend models
        // have no clips to leap in), marked as each.
        const auto run = [&](std::uint32_t crab, int &hurt, int &health, int &first)
        {
            BoxRoom room;
            room.extraEntities = entity("\"classname\" \"monster_headcrab\"\n\"angles\" \"0 270 0\"\n"
                                        "\"targetname\" \"crab\"\n\"origin\" \"0 120 0\"\n");
            auto game = cook(room, valve);
            hurt = health = first = -1;
            if (!game->ok)
                return game;
            Game &g = *game;
            int at = -1;
            for (int i = 0; i < g.actors.count; ++i)
                at = g.actors.states[i].kind == static_cast<std::uint8_t>(ActorKind::Headcrab) ? i : at;
            if (at < 0)
                return game;
            g.actors.states[at].item |= crab;
            standAt(g, 0, -60);
            g.player.health = 100;
            g.player.inv.armor = 0;
            for (int t = 0; t < 8000 && g.player.health > 0; t += 33)
            {
                const int before = g.player.health;
                g.player.origin[0] = 0;
                g.player.origin[1] = fxFromInt(-60);
                g.frame();
                if (health < 0 && g.actors.states[at].health > 0)
                    health = g.actors.states[at].health;
                if (first < 0 && g.player.health < before)
                    first = before - g.player.health;
            }
            hurt = 100 - g.player.health;
            // ... and its pain and death.
            monsterHurt(g.logic, at, 1, true);
            ticks(g, 3);
            monsterHurt(g.logic, at, 500, true);
            ticks(g, 30);
            return game;
        };
        int hurt = 0, health = 0, first = 0, bite = 0;
        {
            auto plain = run(0, hurt, health, first);
            bite = plain->ok ? skillOf(plain->logic).headcrabDmgBite : 0;
            const int crabHealth = health, crabBite = first;
            auto hand = run(kHeadcrabHand, hurt, health, first);
            std::printf("test_round39: headcrab health %d bite %d, hand health %d bite %d (game's bite %d)\n",
                        crabHealth, crabBite, health, first, bite);
            check(plain->ok && hand->ok && crabHealth > 0 && health == 2 * crabHealth && crabBite == bite &&
                      first == 2 * bite,
                  "the hand has twice a headcrab's health, and bites twice as hard");
            const Game &g = *hand;
            check(g.times(CommonSound::HandAttack) > 0 && g.times(CommonSound::HandBite) > 0 &&
                      g.times(CommonSound::HeadcrabAttack) == 0 && g.times(CommonSound::HeadcrabBite) == 0 &&
                      g.times(CommonSound::HeadcrabAlert) == 0 && g.times(CommonSound::HeadcrabPain) == 0 &&
                      g.times(CommonSound::HeadcrabDie) == 0 && g.times(CommonSound::ChickenAlert1) == 0,
                  "... it is heard to leap and bite, and nothing more");
        }
        {
            auto hen = run(kHeadcrabChicken, hurt, health, first);
            const Game &g = *hen;
            const auto either = [&](CommonSound one)
            { return g.times(one) + g.times(static_cast<CommonSound>(static_cast<int>(one) + 1)); };
            std::printf("test_round39: chicken alert %d attack %d pain %d die %d, leap %d bite %d\n",
                        either(CommonSound::ChickenAlert1), either(CommonSound::ChickenAttack1),
                        either(CommonSound::ChickenPain1), either(CommonSound::ChickenDie1),
                        g.times(CommonSound::HandAttack), g.times(CommonSound::HandBite));
            check(hen->ok && first == bite && either(CommonSound::ChickenAlert1) > 0 &&
                      either(CommonSound::ChickenPain1) > 0 && either(CommonSound::ChickenDie1) == 1 &&
                      g.times(CommonSound::HandAttack) > 0 && g.times(CommonSound::HandBite) > 0 &&
                      g.times(CommonSound::HeadcrabAttack) == 0 && g.times(CommonSound::HeadcrabAlert) == 0 &&
                      g.times(CommonSound::HeadcrabDie) == 0,
                  "the chicken bites as a headcrab, in its own voice, and leaps and bites as the hand");
        }
        activeGame = was;
    }

    void testHungerBulls(const char *valve)
    {
        const GameId was = activeGame;
        activeGame = kGameHunger;
        {
            BoxRoom room;
            room.mins[0] = room.mins[1] = -1024;
            room.maxs[0] = room.maxs[1] = 1024;
            room.maxs[2] = 384;
            room.extraEntities =
                entity("\"classname\" \"monster_th_zombiebull\"\n\"origin\" \"-400 300 0\"\n") +
                entity("\"classname\" \"monster_th_megasquid\"\n\"origin\" \"300 500 0\"\n") +
                entity("\"classname\" \"monster_bullchicken\"\n\"origin\" \"-400 -300 0\"\n") +
                entity("\"classname\" \"monstermaker\"\n\"monstertype\" \"monster_th_zombiebull\"\n"
                       "\"monstercount\" \"1\"\n\"m_imaxlivechildren\" \"1\"\n\"targetname\" \"bulls\"\n"
                       "\"origin\" \"400 -400 0\"\n");
            auto game = std::make_unique<Game>();
            std::string error;
            game->pretendModels = {"zombiebull", "megasquid"};
            game->ok = game->bsp.parse(buildBoxRoom(room), error);
            if (game->ok)
                finish(*game, nullptr, valve);
            check(game->ok, "the room of They Hunger's zombie bull and megasquid cooks");
            if (!game->ok)
            {
                activeGame = was;
                return;
            }
            Game &g = *game;
            int bulls = 0, megas = 0, squids = 0;
            for (int i = 0; i < g.actors.recordCount; ++i)
            {
                const ActorRecord &r = g.actors.records[i];
                const std::string model = r.model < g.view.modelRefCount ? g.view.modelRefs[r.model].name : "";
                if (r.kind == static_cast<std::uint8_t>(ActorKind::ZombieBull))
                    bulls += model == "zombiebull";
                else if (r.kind == static_cast<std::uint8_t>(ActorKind::Bullsquid))
                {
                    megas += megaSquid(r) && model == "megasquid" && (r.light & kActorLightFadeCorpse) != 0;
                    squids += !megaSquid(r) && model == "bullsquid" && (r.light & kActorLightFadeCorpse) == 0;
                }
            }
            check(bulls == 2 && megas == 1 && squids == 1,
                  "the zombie bull is a kind of its own, the maker's too; the megasquid a bullsquid in its own "
                  "model, whose body fades");
            const int maker = named(g, "bulls", LogicKind::Maker);
            standAt(g, 0, 0);
            if (maker >= 0)
                use(g, maker);
            ticks(g, 30);
            int bull = -1, mega = -1, squid = -1, made = 0;
            for (int i = 0; i < g.actors.count; ++i)
            {
                const ActorState &a = g.actors.states[i];
                if (!a.active)
                    continue;
                if (a.kind == static_cast<std::uint8_t>(ActorKind::ZombieBull))
                {
                    made += bull >= 0;
                    bull = bull < 0 ? i : bull;
                }
                else if (megaSquid(a))
                    mega = i;
                else if (a.kind == static_cast<std::uint8_t>(ActorKind::Bullsquid))
                    squid = i;
            }
            check(made == 1, "... its maker makes one");
            check(bull >= 0 && mega >= 0 && squid >= 0 && actorClass(g.actors.states[bull]) == kClassAlienMonster &&
                      actorClass(g.actors.states[mega]) == kClassAlienMonster &&
                      actorClass(g.actors.states[squid]) == kClassAlienPredator &&
                      bloodOf(static_cast<std::uint8_t>(ActorKind::ZombieBull)) == kBloodRed &&
                      actorThinks(static_cast<std::uint8_t>(ActorKind::ZombieBull)) &&
                      monsterHull(static_cast<std::uint8_t>(ActorKind::ZombieBull)) == kWalkLarge,
                  "both are on the monsters' side, the bullsquid still the predator; the bull bleeds red, thinks, "
                  "and walks as the large hull");
            if (bull >= 0 && mega >= 0 && squid >= 0)
            {
                const auto wide = [&](int i, int k) { return fxToInt(g.actors.boxes[i].maxs[k] - g.actors.boxes[i].mins[k]); };
                fx lo[3], hi[3];
                targetBox(g.actors.states[mega], lo, hi);
                std::printf("test_round39: boxes bull %d x %d, megasquid %d x %d (shot at %d x %d), hull shift %d\n",
                            wide(bull, 0), wide(bull, 2), wide(mega, 0), wide(mega, 2), fxToInt(hi[0] - lo[0]),
                            fxToInt(hi[2] - lo[2]), fxToInt(actorHullShift(g.actors.states[mega])));
                check(wide(bull, 0) == 64 && wide(bull, 2) == 64 && wide(mega, 0) == 320 && wide(mega, 1) == 320 &&
                          wide(mega, 2) == 256 && fxToInt(hi[0] - lo[0]) == 320 && fxToInt(hi[2] - lo[2]) == 256 &&
                          actorHullShift(g.actors.states[mega]) == -fxFromInt(128) &&
                          actorHullShift(g.actors.states[squid]) == 0,
                      "the megasquid is touched and shot as the game's box, 320 across and 256 high; the world "
                      "meets it as the large hull at that box's corner");
            }
        }
        // Their ways, on a bullsquid in the game's own model (pretend models
        // have no clips), made each: the player `away` in front of it, held
        // `up` over the floor.
        const auto run = [&](bool bull, bool mega, int away, int up, int &hurt, int &health, int &first)
        {
            BoxRoom room;
            room.mins[0] = room.mins[1] = -1024;
            room.maxs[0] = room.maxs[1] = 1024;
            room.maxs[2] = 384;
            room.extraEntities = entity("\"classname\" \"monster_bullchicken\"\n\"angles\" \"0 270 0\"\n"
                                        "\"origin\" \"0 600 0\"\n");
            auto game = cook(room, valve);
            hurt = health = first = -1;
            if (!game->ok)
                return game;
            Game &g = *game;
            int at = -1;
            for (int i = 0; i < g.actors.count; ++i)
                at = g.actors.states[i].kind == static_cast<std::uint8_t>(ActorKind::Bullsquid) ? i : at;
            if (at < 0)
                return game;
            if (bull)
                g.actors.states[at].kind = static_cast<std::uint8_t>(ActorKind::ZombieBull);
            if (mega)
                g.actors.states[at].item |= kSquidMega;
            standAt(g, 0, 600 - away);
            g.player.health = 100;
            g.player.inv.armor = 0;
            for (int t = 0; t < 10000 && g.player.health > 0; t += 33)
            {
                const int before = g.player.health;
                g.player.origin[0] = 0;
                g.player.origin[1] = fxFromInt(600 - away);
                if (up != 0)
                    g.player.origin[2] = fxFromInt(36 + up);
                g.player.velocity[0] = g.player.velocity[1] = g.player.velocity[2] = 0;
                g.frame();
                if (health < 0 && g.actors.states[at].health > 0)
                    health = g.actors.states[at].health;
                if (first < 0 && g.player.health < before)
                    first = before - g.player.health;
            }
            hurt = 100 - g.player.health;
            monsterHurt(g.logic, at, 1, true);
            ticks(g, 3);
            monsterHurt(g.logic, at, 5000, true);
            ticks(g, 30);
            return game;
        };
        int hurt = 0, health = 0, first = 0;
        {
            auto plain = run(false, false, 60, 0, hurt, health, first);
            const int squidHealth = health, squidFirst = first;
            const int bite = plain->ok ? skillOf(plain->logic).bullsquidDmgBite : 0;
            auto bull = run(true, false, 100, 0, hurt, health, first);
            const Game &g = *bull;
            std::printf("test_round39: bullsquid health %d bite %d; zombie bull health %d first %d at 100 (bite %d); "
                        "whip %d gore %d alert %d pain %d die %d\n",
                        squidHealth, squidFirst, health, first, bite,
                        g.times(CommonSound::BullWhip1) + g.times(CommonSound::BullWhip2) + g.times(CommonSound::BullWhip3),
                        g.times(CommonSound::BullGore1) + g.times(CommonSound::BullGore2) + g.times(CommonSound::BullGore3),
                        g.times(CommonSound::BullAlert1) + g.times(CommonSound::BullAlert2) +
                            g.times(CommonSound::BullAlert3) + g.times(CommonSound::BullAlert4),
                        g.times(CommonSound::BullPain1) + g.times(CommonSound::BullPain2) + g.times(CommonSound::BullPain3),
                        g.times(CommonSound::BullDie1) + g.times(CommonSound::BullDie2) + g.times(CommonSound::BullDie3));
            const auto any = [&](CommonSound one, int n)
            {
                int k = 0;
                for (int i = 0; i < n; ++i)
                    k += g.times(static_cast<CommonSound>(static_cast<int>(one) + i));
                return k;
            };
            check(plain->ok && bull->ok && squidHealth > 0 && health == 5 * squidHealth && first == bite &&
                      any(CommonSound::BullWhip1, 3) > 0 && any(CommonSound::BullPain1, 3) > 0 &&
                      any(CommonSound::BullDie1, 3) == 1 && g.times(CommonSound::SquidAlert) == 0 &&
                      g.times(CommonSound::SquidSpit) == 0 && g.times(CommonSound::SquidBite) == 0 &&
                      g.times(CommonSound::SquidPain) == 0 && g.times(CommonSound::SquidDie) == 0,
                  "the zombie bull has five bullsquids' health, bites from 100 away in its own voice, and never "
                  "spits");
        }
        {
            auto plain = run(false, false, 300, 0, hurt, health, first);
            const int squidHealth = health, squidFirst = first;
            const int spat = plain->ok ? plain->times(CommonSound::SquidSpit) : 0;
            const int spit = plain->ok ? skillOf(plain->logic).bullsquidDmgSpit : 0;
            // (Its bite goes out at half its height, 128, as the game's
            // CheckTraceHullAttack: over the head of whoever stands on its
            // floor -- a swimmer, or one up on a ledge, it reaches.)
            auto level = run(false, true, 300, 0, hurt, health, first);
            const int megaHealth = health, levelHurt = hurt;
            const int levelSpat = level->ok ? level->times(CommonSound::SquidSpit) : 0;
            auto high = run(false, true, 300, 74, hurt, health, first);
            const int highFirst = first;
            const int bite = high->ok ? skillOf(high->logic).bullsquidDmgBite : 0;
            auto far = run(false, true, 900, 0, hurt, health, first);
            const int farSpat = far->ok ? far->times(CommonSound::SquidSpit) : 0, farFirst = first;
            std::printf("test_round39: at 300 the bullsquid spits %d, first %d (spit %d); the megasquid (health %d, "
                        "the squid's %d) spits %d and hurts %d on its floor, first %d 74 up (bite %d); at 900 it "
                        "spits %d, first %d\n",
                        spat, squidFirst, spit, megaHealth, squidHealth, levelSpat, levelHurt, highFirst, bite,
                        farSpat, farFirst);
            check(plain->ok && level->ok && high->ok && far->ok && squidHealth > 0 && megaHealth == 10 * squidHealth &&
                      spat > 0 && squidFirst == spit && levelSpat == 0 && levelHurt == 0 && highFirst == bite &&
                      farSpat > 0 && farFirst == 2 * spit,
                  "the megasquid has ten bullsquids' health; at 300 it bites over the head of one on its floor and "
                  "reaches one 74 up; it spits at what is 900 away, twice as hard as the bullsquid");
        }
        activeGame = was;
    }

    /// They Hunger's baby kelly: an alien slave in its own model and voice;
    /// its slaves, the baby kelly with them, are its skeletons, a class of
    /// their own; its flag 256 keeps a slave from zapping.
    void testHungerKelly(const char *valve)
    {
        const GameId was = activeGame;
        activeGame = kGameHunger;
        {
            BoxRoom room;
            room.mins[0] = room.mins[1] = -1024;
            room.maxs[0] = room.maxs[1] = 1024;
            room.maxs[2] = 256;
            room.extraEntities =
                entity("\"classname\" \"monster_th_babykelly\"\n\"spawnflags\" \"512\"\n\"origin\" \"-400 300 0\"\n") +
                entity("\"classname\" \"monster_alien_slave\"\n\"origin\" \"300 500 0\"\n") +
                entity("\"classname\" \"monster_alien_slave\"\n\"spawnflags\" \"256\"\n\"origin\" \"300 -500 0\"\n") +
                entity("\"classname\" \"monstermaker\"\n\"monstertype\" \"monster_th_babykelly\"\n"
                       "\"monstercount\" \"1\"\n\"m_imaxlivechildren\" \"1\"\n\"targetname\" \"kellys\"\n"
                       "\"origin\" \"400 -400 0\"\n");
            auto game = std::make_unique<Game>();
            std::string error;
            game->pretendModels = {"babykelly"};
            game->ok = game->bsp.parse(buildBoxRoom(room), error);
            if (game->ok)
                finish(*game, nullptr, valve);
            check(game->ok, "the room of They Hunger's baby kelly cooks");
            if (!game->ok)
            {
                activeGame = was;
                return;
            }
            Game &g = *game;
            int kellys = 0, slaves = 0, still = 0;
            for (int i = 0; i < g.actors.recordCount; ++i)
            {
                const ActorRecord &r = g.actors.records[i];
                const std::string model = r.model < g.view.modelRefCount ? g.view.modelRefs[r.model].name : "";
                if (r.kind != static_cast<std::uint8_t>(ActorKind::Slave))
                    continue;
                kellys += babyKelly(r) && model == "babykelly";
                slaves += !babyKelly(r) && model == "islave";
                still += !babyKelly(r) && (r.item & kPersonPreDisaster) != 0;
            }
            check(kellys == 2 && slaves == 2 && still == 1,
                  "the baby kelly is an alien slave in its own model, the maker's too; flag 256 is kept on a slave");
            check(classRelationship(kClassSkeleton, kClassPlayer) == kRelDislike &&
                      classRelationship(kClassSkeleton, kClassHumanMilitary) == kRelDislike &&
                      classRelationship(kClassSkeleton, kClassAlienMilitary) == kRelNone &&
                      classRelationship(kClassHumanPassive, kClassSkeleton) == kRelHate &&
                      classRelationship(kClassHumanMilitary, kClassSkeleton) == kRelDislike &&
                      classRelationship(kClassAlienBioweapon, kClassSkeleton) == kRelDislike &&
                      classRelationship(kClassAlienMonster, kClassSkeleton) == kRelNone &&
                      classRelationship(kClassInsect, kClassSkeleton) == kRelFear &&
                      classRelationship(kClassAlienMilitary, kClassPlayer) == kRelHate,
                  "a skeleton dislikes the player and the soldiers, the people hate it, the hornets do not take it "
                  "for one of theirs, the barnacle's side leaves it be; the rest of the table is Half-Life's");
            standAt(g, 0, 0);
            const int maker = named(g, "kellys", LogicKind::Maker);
            if (maker >= 0)
                use(g, maker);
            ticks(g, 30);
            int skeletons = 0, alive = 0;
            for (int i = 0; i < g.actors.count; ++i)
            {
                const ActorState &a = g.actors.states[i];
                if (!a.active || a.kind != static_cast<std::uint8_t>(ActorKind::Slave))
                    continue;
                ++alive;
                skeletons += actorClass(a) == kClassSkeleton;
            }
            check(alive == 4 && skeletons == 4, "every slave is a skeleton, the baby kellys too");
        }
        activeGame = kGameHalfLife;
        check(kindClass(static_cast<std::uint8_t>(ActorKind::Slave)) == kClassAlienMilitary &&
                  classRelationship(kClassHumanPassive, kClassAlienMilitary) == kRelFear,
              "Half-Life's alien slave is still one of the aliens' soldiers");
        activeGame = kGameHunger;
        // Their ways, on a slave in the game's own model, the player `away`
        // in front of it: as a baby kelly, or with flag 256.
        const auto run = [&](bool kelly, bool still, GameId game, int away, int &hurt, int &zaps)
        {
            activeGame = game;
            BoxRoom room;
            room.mins[0] = room.mins[1] = -1024;
            room.maxs[0] = room.maxs[1] = 1024;
            room.maxs[2] = 256;
            room.extraEntities = entity("\"classname\" \"monster_alien_slave\"\n\"angles\" \"0 270 0\"\n"
                                        "\"origin\" \"0 600 0\"\n");
            auto cooked = cook(room, valve);
            hurt = zaps = -1;
            if (!cooked->ok)
                return cooked;
            Game &g = *cooked;
            int at = -1;
            for (int i = 0; i < g.actors.count; ++i)
                at = g.actors.states[i].kind == static_cast<std::uint8_t>(ActorKind::Slave) ? i : at;
            if (at < 0)
                return cooked;
            if (kelly)
                g.actors.states[at].item |= kSlaveKelly;
            if (still)
                g.actors.states[at].item |= kPersonPreDisaster;
            standAt(g, 0, 600 - away);
            g.player.health = 100;
            g.player.inv.armor = 0;
            for (int t = 0; t < 8000 && g.player.health > 0; t += 33)
            {
                g.player.origin[0] = 0;
                g.player.origin[1] = fxFromInt(600 - away);
                g.player.velocity[0] = g.player.velocity[1] = g.player.velocity[2] = 0;
                g.frame();
            }
            hurt = 100 - g.player.health;
            zaps = g.times(CommonSound::SlaveZap);
            monsterHurt(g.logic, at, 1, true);
            ticks(g, 3);
            monsterHurt(g.logic, at, 5000, true);
            ticks(g, 30);
            return cooked;
        };
        int hurt = 0, zaps = 0;
        auto slave = run(false, false, kGameHunger, 200, hurt, zaps);
        const int slaveZaps = zaps;
        auto still = run(false, true, kGameHunger, 200, hurt, zaps);
        const int stillZaps = zaps, stillHurt = hurt;
        auto halfLife = run(false, true, kGameHalfLife, 200, hurt, zaps);
        const int halfLifeZaps = zaps;
        auto kelly = run(true, false, kGameHunger, 200, hurt, zaps);
        const Game &k = *kelly;
        std::printf("test_round39: at 200 a slave zaps %d; with flag 256 %d (hurts %d), in Half-Life %d; the baby "
                    "kelly zaps %d, alert %d pain %d die %d, the slave's voice %d\n",
                    slaveZaps, stillZaps, stillHurt, halfLifeZaps, zaps, k.times(CommonSound::BabyKellyAlert),
                    k.times(CommonSound::BabyKellyPain), k.times(CommonSound::BabyKellyDie),
                    k.times(CommonSound::SlaveAlert) + k.times(CommonSound::SlavePain) +
                        k.times(CommonSound::SlaveDie));
        check(slave->ok && still->ok && halfLife->ok && kelly->ok && slaveZaps > 0 && stillZaps == 0 &&
                  halfLifeZaps > 0 && zaps > 0 && k.times(CommonSound::BabyKellyDie) == 1 &&
                  k.times(CommonSound::SlaveAlert) + k.times(CommonSound::SlavePain) + k.times(CommonSound::SlaveDie) == 0,
              "a slave with They Hunger's flag 256 never zaps (in Half-Life it does); the baby kelly zaps as a "
              "slave, in its own voice");
        activeGame = was;
    }

    void testHungerHounds(const char *valve)
    {
        const GameId was = activeGame;
        activeGame = kGameHunger;
        {
            // Flag 256, placed or from a maker (its MakeMonster passes it on).
            BoxRoom room;
            room.mins[0] = room.mins[1] = -1024;
            room.maxs[0] = room.maxs[1] = 1024;
            room.maxs[2] = 256;
            room.extraEntities =
                entity("\"classname\" \"monster_houndeye\"\n\"spawnflags\" \"768\"\n\"origin\" \"-400 300 0\"\n") +
                entity("\"classname\" \"monster_houndeye\"\n\"origin\" \"300 500 0\"\n") +
                entity("\"classname\" \"monstermaker\"\n\"monstertype\" \"monster_houndeye\"\n\"spawnflags\" \"800\"\n"
                       "\"monstercount\" \"1\"\n\"m_imaxlivechildren\" \"1\"\n\"origin\" \"400 -400 0\"\n");
            auto cooked = cook(room, valve);
            int biting = 0, blasting = 0;
            for (int i = 0; cooked->ok && i < cooked->actors.recordCount; ++i)
            {
                const ActorRecord &r = cooked->actors.records[i];
                if (r.kind != static_cast<std::uint8_t>(ActorKind::Houndeye))
                    continue;
                biting += (r.item & kPersonPreDisaster) != 0;
                blasting += (r.item & kPersonPreDisaster) == 0;
            }
            check(cooked->ok && biting == 2 && blasting == 1,
                  "They Hunger's houndeyes with flag 256 bite, placed or from a maker; the others blast");
        }
        // A houndeye in Half-Life's model, the player 300 in front of it and
        // held there: with flag 256 or not, in They Hunger or Half-Life.
        const auto run = [&](bool bites, GameId game, int &hurt, int &first, int &blasts, int &bitten)
        {
            activeGame = game;
            BoxRoom room;
            room.mins[0] = room.mins[1] = -1024;
            room.maxs[0] = room.maxs[1] = 1024;
            room.maxs[2] = 256;
            room.extraEntities = entity("\"classname\" \"monster_houndeye\"\n\"angles\" \"0 270 0\"\n"
                                        "\"origin\" \"0 600 0\"\n");
            auto cooked = cook(room, valve);
            hurt = first = blasts = bitten = -1;
            if (!cooked->ok)
                return cooked;
            Game &g = *cooked;
            int at = -1;
            for (int i = 0; i < g.actors.count; ++i)
                at = g.actors.states[i].kind == static_cast<std::uint8_t>(ActorKind::Houndeye) ? i : at;
            if (at < 0)
                return cooked;
            if (bites)
                g.actors.states[at].item |= kPersonPreDisaster;
            standAt(g, 0, 300);
            g.player.health = 100;
            g.player.inv.armor = 0;
            first = 0;
            for (int t = 0; t < 8000 && g.player.health > 0; t += 33)
            {
                g.player.origin[0] = 0;
                g.player.origin[1] = fxFromInt(300);
                g.player.velocity[0] = g.player.velocity[1] = g.player.velocity[2] = 0;
                const int before = g.player.health;
                g.frame();
                if (first == 0 && g.player.health < before)
                    first = before - g.player.health;
            }
            hurt = 100 - g.player.health;
            blasts = g.times(CommonSound::HoundBlast);
            bitten = g.times(CommonSound::HoundBite1) + g.times(CommonSound::HoundBite2) +
                     g.times(CommonSound::HoundBite3);
            return cooked;
        };
        int hurt = 0, first = 0, blasts = 0, bitten = 0;
        auto biter = run(true, kGameHunger, hurt, first, blasts, bitten);
        const int biteHurt = hurt, biteFirst = first, biteBlasts = blasts, bites = bitten;
        const int blast = biter->ok ? skillOf(biter->logic).houndeyeDmgBlast : 0;
        auto plain = run(false, kGameHunger, hurt, first, blasts, bitten);
        const int plainBlasts = blasts, plainBites = bitten, plainFirst = first;
        auto halfLife = run(true, kGameHalfLife, hurt, first, blasts, bitten);
        std::printf("test_round39: a houndeye that bites: hurts %d in all, first %d (blast %d), %d bites, %d blasts; "
                    "one that blasts: first %d, %d blasts, %d bites; flag 256 in Half-Life: %d blasts, %d bites\n",
                    biteHurt, biteFirst, blast, bites, biteBlasts, plainFirst, plainBlasts, plainBites, blasts, bitten);
        check(biter->ok && plain->ok && halfLife->ok && bites > 0 && biteBlasts == 0 && biteFirst == blast * 2 / 5 &&
                  plainBlasts > 0 && plainBites == 0 && blasts > 0 && bitten == 0,
              "a houndeye with They Hunger's flag 256 comes in and bites for four tenths of a blast, and never "
              "blasts; without it, or in Half-Life, it blasts and never bites");
        activeGame = was;
    }

    /// They Hunger's Cyber Franklin, an alien grunt in a man's model; and
    /// its alien grunts, which never talk, have no nemesis, and fire no
    /// hornet with the map's flag 256.
    void testHungerFranklin(const char *valve)
    {
        const GameId was = activeGame;
        activeGame = kGameHunger;
        {
            BoxRoom room;
            room.mins[0] = room.mins[1] = -1024;
            room.maxs[0] = room.maxs[1] = 1024;
            room.maxs[2] = 256;
            room.extraEntities =
                entity("\"classname\" \"monster_th_cyberfranklin\"\n\"origin\" \"-400 300 0\"\n") +
                entity("\"classname\" \"monster_alien_grunt\"\n\"spawnflags\" \"768\"\n\"origin\" \"300 500 0\"\n") +
                entity("\"classname\" \"monstermaker\"\n\"monstertype\" \"monster_alien_grunt\"\n"
                       "\"spawnflags\" \"800\"\n\"monstercount\" \"1\"\n\"m_imaxlivechildren\" \"1\"\n"
                       "\"origin\" \"400 -400 0\"\n");
            auto game = std::make_unique<Game>();
            std::string error;
            game->pretendModels = {"franklin2"};
            game->ok = game->bsp.parse(buildBoxRoom(room), error);
            if (game->ok)
                finish(*game, nullptr, valve);
            check(game->ok, "the room of They Hunger's Cyber Franklin cooks");
            if (!game->ok)
            {
                activeGame = was;
                return;
            }
            Game &g = *game;
            int franklins = 0, quiet = 0, children = 0;
            for (int i = 0; i < g.actors.recordCount; ++i)
            {
                const ActorRecord &r = g.actors.records[i];
                const std::string model = r.model < g.view.modelRefCount ? g.view.modelRefs[r.model].name : "";
                if (r.kind != static_cast<std::uint8_t>(ActorKind::AlienGrunt))
                    continue;
                franklins += cyberFranklin(r) && model == "franklin2" && (r.item & kPersonPreDisaster) == 0;
                quiet += !cyberFranklin(r) && model == "agrunt" && (r.item & kPersonPreDisaster) != 0;
            }
            standAt(g, 0, 0);
            const int maker = g.recordOfKind(LogicKind::Maker);
            if (maker >= 0)
                use(g, maker);
            ticks(g, 30);
            int franklin = -1;
            for (int i = 0; i < g.actors.count; ++i)
            {
                const ActorState &a = g.actors.states[i];
                if (!a.active || a.kind != static_cast<std::uint8_t>(ActorKind::AlienGrunt))
                    continue;
                franklin = cyberFranklin(a) ? i : franklin;
                children += !cyberFranklin(a) && (a.item & kPersonPreDisaster) != 0;
            }
            std::printf("test_round39: Cyber Franklin's room: %d of him, %d with flag 256 cooked, %d standing\n",
                        franklins, quiet, children);
            check(franklins == 1 && quiet >= 1 && children == 2,
                  "Cyber Franklin is an alien grunt in his own model; flag 256 is an alien grunt's, placed or "
                  "from a maker");
            if (franklin >= 0)
            {
                const ActorState &me = g.actors.states[franklin];
                fx lo[3], hi[3];
                targetBox(me, lo, hi);
                const SolidBox &box = g.actors.boxes[franklin];
                const AiKind *kind = aiKindOfActor(me);
                std::printf("test_round39: Cyber Franklin's box %d x %d (shot at %d x %d), health %d, eye %d\n",
                            fxToInt(box.maxs[0] - box.mins[0]), fxToInt(box.maxs[2] - box.mins[2]),
                            fxToInt(hi[0] - lo[0]), fxToInt(hi[2] - lo[2]), me.health, fxToInt(kind->eye));
                check(fxToInt(box.maxs[0] - box.mins[0]) == 32 && fxToInt(box.maxs[2] - box.mins[2]) == 72 &&
                          fxToInt(hi[0] - lo[0]) == 32 && fxToInt(hi[2] - lo[2]) == 72 &&
                          me.health == skillOf(g.logic).agruntHealth * 6 && kind->eye == fxFromInt(73) &&
                          kind->fov == fxDot(-1.0) && actorClass(me) == kClassAlienMilitary &&
                          bloodOf(me.kind) == kBloodRed,
                      "Cyber Franklin has a man's box, six alien grunts' health, his model's eye, eyes all round, "
                      "the alien soldiers' side and red blood");
            }
        }
        // Their ways, on an alien grunt in the game's model, made each: the
        // player 60 in front of it.
        struct Seen
        {
            bool ok = false, hull = false, zaps = false, hates = false;
            int kicked = 0, pushed = 0, pains = 0, franklinPains = 0, idle = 0, attack = 0;
        };
        const auto run = [&](GameId game, bool franklin, bool noZap)
        {
            Seen seen;
            activeGame = game;
            BoxRoom room;
            room.mins[0] = room.mins[1] = -1024;
            room.maxs[0] = room.maxs[1] = 1024;
            room.maxs[2] = 256;
            room.extraEntities = entity("\"classname\" \"monster_alien_grunt\"\n\"angles\" \"0 270 0\"\n"
                                        "\"origin\" \"0 600 0\"\n") +
                                 entity("\"classname\" \"monster_human_grunt\"\n\"origin\" \"-600 -600 0\"\n");
            auto cooked = cook(room, valve);
            if (!cooked->ok)
                return seen;
            Game &g = *cooked;
            int at = -1, grunt = -1;
            for (int i = 0; i < g.actors.count; ++i)
            {
                at = g.actors.states[i].kind == static_cast<std::uint8_t>(ActorKind::AlienGrunt) ? i : at;
                grunt = g.actors.states[i].kind == static_cast<std::uint8_t>(ActorKind::Grunt) ? i : grunt;
            }
            if (at < 0 || grunt < 0)
                return seen;
            ActorState &me = g.actors.states[at];
            me.item |= (franklin ? kGruntFranklin : 0u) | (noZap ? kPersonPreDisaster : 0u);
            standAt(g, 0, 540);
            g.player.health = 100;
            g.player.inv.armor = 0;
            ticks(g, 2);
            AiMonster *m = aiOf(g.actors, at);
            if (m == nullptr)
                return seen;
            AiCtx c = aiCtx(g.logic, g.player, at, *m, *aiKindOfActor(me));
            seen.ok = true;
            seen.hull = aiHull(c) == (franklin ? kWalkStanding : kWalkLarge);
            seen.hates = agrunt::relationship(c, static_cast<std::int16_t>(grunt), kRelDislike) == kRelNemesis;
            // (Its enemy the player, seen, well ahead: may it fire?)
            m->enemy = kAiPlayer;
            m->conditions |= kCondSeeEnemy;
            m->time1 = 0;
            seen.zaps = agrunt::checkRange1(c, kFxOne, fxFromInt(500));
            // (Its fists, or his kick, whichever its clips have: 60 ahead.)
            standAt(g, 0, 540);
            const int before = g.player.health;
            agrunt::animEvent(c, franklin ? agrunt::kFranklinKick : agrunt::kRightPunch);
            seen.kicked = before - g.player.health;
            seen.pushed = fxToInt(-g.player.velocity[1]); // (it faces down y)
            // (Hurt three times in two seconds; a word to itself due.)
            g.drain();
            for (int k = 0; k < 3; ++k)
            {
                agrunt::sound(c, kAiSoundPain);
                c.ai.now += 1100;
            }
            m->time2 = m->time3 = 0;
            agrunt::prescheduleThink(c);
            g.drain();
            seen.pains = g.times(CommonSound::AgruntPain1) + g.times(CommonSound::AgruntPain2);
            seen.franklinPains = g.times(CommonSound::FranklinPain1) + g.times(CommonSound::FranklinPain2);
            seen.idle = g.times(CommonSound::AgruntIdle1) + g.times(CommonSound::AgruntIdle2);
            activeGame = was;
            return seen;
        };
        const Seen hl = run(kGameHalfLife, false, true);
        const Seen plain = run(kGameHunger, false, false);
        const Seen nozap = run(kGameHunger, false, true);
        const Seen frank = run(kGameHunger, true, false);
        std::printf("test_round39: alien grunts -- Half-Life: zaps %d, hates soldiers %d, %d pains, %d idle; They "
                    "Hunger: zaps %d (flag 256: %d), hates %d, %d pains, %d idle; Cyber Franklin: kick %d pushed %d, "
                    "%d pains, zaps %d, hull %d\n",
                    hl.zaps, hl.hates, hl.pains, hl.idle, plain.zaps, nozap.zaps, plain.hates, plain.pains,
                    plain.idle, frank.kicked, frank.pushed, frank.franklinPains, frank.zaps, frank.hull);
        check(hl.ok && plain.ok && nozap.ok && frank.ok, "the alien grunts' rooms cook");
        check(hl.zaps && hl.hates && hl.idle == 1 && hl.pains == 3 && plain.zaps && !nozap.zaps && !plain.hates &&
                  plain.idle == 0 && plain.pains == 3 && plain.hull && hl.hull,
              "They Hunger's alien grunts never talk, have the soldiers for no nemesis, and fire no hornet with "
              "flag 256; Half-Life's flag 256 is not that");
        check(frank.hull && frank.zaps && frank.kicked > 0 && frank.pushed > 50 && frank.franklinPains == 2 &&
                  frank.pains == 0,
              "Cyber Franklin walks as a man, fires hornets, kicks the player on ahead, and cries out no more than "
              "every two seconds, in his own voice");
        activeGame = was;
    }

    /// They Hunger's apaches and its boss (monster_th_boss): the map's model
    /// and health, the boss twice an apache's with none; its gun every
    /// second time on its mark (the boss's every third); its body a tenth,
    /// its weak places a quarter, its blades nothing; no rocket; and the
    /// map's TriggerCondition 4 set off when it is down. Half-Life's apache
    /// keeps its own.
    void testHungerApaches(const char *valve)
    {
        const GameId was = activeGame;
        struct Seen
        {
            bool ok = false, boss = false, bossModel = false, apacheModel = false;
            int bossHealth = 0, apacheHealth = 0, rockets = -1, skillHealth = 0;
            int body = 0, weak = 0, blades = 0, blast = 0;
            std::string apacheShots, bossShots;
            bool fired = false;
        };
        const auto run = [&](GameId game)
        {
            Seen seen;
            activeGame = game;
            BoxRoom room;
            room.mins[0] = room.mins[1] = -2048;
            room.maxs[0] = room.maxs[1] = 2048;
            room.maxs[2] = 1024;
            room.brushes.push_back(volume("func_wall_toggle", 1900, 1900, 0, 1932, 1932, 64, "\"targetname\" \"down\"\n"));
            room.extraEntities =
                entity("\"classname\" \"monster_th_boss\"\n\"origin\" \"-1000 0 600\"\n") +
                entity("\"classname\" \"monster_apache\"\n\"model\" \"models/apache2.mdl\"\n\"health\" \"40\"\n"
                       "\"TriggerCondition\" \"4\"\n\"TriggerTarget\" \"down\"\n\"origin\" \"1000 0 600\"\n");
            auto cooked = std::make_unique<Game>();
            std::string error;
            cooked->pretendModels = {"boss", "apache2", "apache"};
            cooked->ok = cooked->bsp.parse(buildBoxRoom(room), error);
            if (cooked->ok)
                finish(*cooked, nullptr, valve);
            if (!cooked->ok)
                return seen;
            Game &g = *cooked;
            const int wall = named(g, "down", LogicKind::WallToggle);
            int boss = -1, apache = -1;
            for (int i = 0; i < g.actors.count; ++i)
            {
                const ActorState &a = g.actors.states[i];
                if (a.kind != static_cast<std::uint8_t>(ActorKind::Apache))
                    continue;
                const std::string model = a.model < g.view.modelRefCount ? g.view.modelRefs[a.model].name : "";
                (a.pos[0] < 0 ? boss : apache) = i;
                if (a.pos[0] < 0)
                    seen.bossModel = model == "boss";
                else
                    seen.apacheModel = model == (game == kGameHunger ? "apache2" : "apache");
            }
            if (wall < 0 || apache < 0 || (game == kGameHunger) != (boss >= 0))
                return seen;
            standAt(g, 0, -1800);
            g.player.health = 100;
            ticks(g, 20); // (and each has started to hunt)
            seen.ok = true;
            ActorState &me = g.actors.states[apache];
            seen.apacheHealth = me.health;
            seen.skillHealth = skillOf(g.logic).apacheHealth;
            if (boss >= 0)
            {
                seen.boss = hungerBoss(g.actors.states[boss]) && !hungerBoss(me);
                seen.bossHealth = g.actors.states[boss].health;
            }
            AiMonster *m = aiOf(g.actors, apache);
            if (m == nullptr)
                return seen;
            seen.rockets = m->count1;
            AiCtx c = aiCtx(g.logic, g.player, apache, *m, *aiKindOf(me.kind));
            // What a blow comes to: ten rounds of 8 on its body; four on its
            // cockpit; one on a blade; a blast of 30.
            const auto blows = [&](int amount, int group, std::uint32_t type, int n)
            {
                int taken = 0;
                for (int k = 0; k < n; ++k)
                {
                    AiDamage d;
                    d.amount = amount;
                    d.group = static_cast<std::uint8_t>(group);
                    d.type = type;
                    taken += apache::traceAttack(c, d) ? d.amount : 0;
                }
                return taken;
            };
            m->squadSlots = 0; // (from nothing owed, no shot counted)
            seen.body = blows(8, 3, kDmgBullet, 10);
            seen.weak = blows(8, 1, kDmgBullet, 4);
            seen.blades = blows(8, 6, kDmgBullet, 1);
            seen.blast = blows(30, kHitGeneric, kDmgBlast, 1);
#if HLDS_WITH(HUNGER)
            // Its gun, on its mark (or off it, '-') as the game's FireGun
            // counts: its boss differs once it has been off it.
            static const bool kOnMark[] = {true, false, true, true, true, false, false, true, true, false, true};
            const auto shots = [&](AiCtx &at)
            {
                std::string out;
                for (const bool on : kOnMark)
                    out += apache::hungerShot(at, on) ? 'x' : (on ? '.' : '-');
                return out;
            };
            if (game == kGameHunger)
            {
                m->squadSlots = 0;
                seen.apacheShots = shots(c);
                if (boss >= 0)
                {
                    AiMonster *bm = aiOf(g.actors, boss);
                    if (bm != nullptr)
                    {
                        AiCtx bc = aiCtx(g.logic, g.player, boss, *bm, *aiKindOf(g.actors.states[boss].kind));
                        bm->squadSlots = 0;
                        seen.bossShots = shots(bc);
                    }
                }
            }
#endif
            // Down: what it sets off when it has come to the ground.
            const bool wasOn = g.brushStates[g.view.logic[wall].brush].active;
            monsterHurt(g.logic, apache, 1000, false, kHitGeneric, kDmgBlast, kAiPlayer, nullptr);
            ticks(g, 600);
            seen.fired = !me.active && g.brushStates[g.view.logic[wall].brush].active != wasOn;
            activeGame = was;
            return seen;
        };
        const Seen hl = run(kGameHalfLife);
        const Seen th = run(kGameHunger);
        std::printf("test_round39: apaches -- Half-Life: health %d, rockets %d, body %d, weak %d, blades %d, blast "
                    "%d, fired %d; They Hunger: boss %d (health %d), health %d, rockets %d, body %d, weak %d, "
                    "blades %d, blast %d, gun %s, boss's %s, fired %d\n",
                    hl.apacheHealth, hl.rockets, hl.body, hl.weak, hl.blades, hl.blast, hl.fired, th.boss,
                    th.bossHealth, th.apacheHealth, th.rockets, th.body, th.weak, th.blades, th.blast,
                    th.apacheShots.c_str(), th.bossShots.c_str(), th.fired);
        check(hl.ok && th.ok && hl.apacheModel && th.apacheModel && th.bossModel, "the apaches' rooms cook, each in "
              "its model");
        check(hl.apacheHealth == hl.skillHealth && hl.rockets == 10 && hl.body == 0 && hl.weak == 32 &&
                  hl.blades == 0 && hl.blast == 60 && !hl.fired,
              "Half-Life's apache: its own health and rockets; only its weak places and blasts count; it sets off "
              "nothing");
        check(th.boss && th.bossHealth == th.skillHealth * 2 && th.apacheHealth == 40 && th.rockets == 0 &&
                  th.body == 8 && th.weak == 8 && th.blades == 0 && th.blast == 60 && th.apacheShots == "x-x.x--x.-x" &&
                  th.bossShots == "x-.x.--x.-x" && th.fired,
              "They Hunger's: the map's health (the boss twice an apache's), no rockets, a tenth on the body and a "
              "quarter on its weak places, its gun as the game counts its shots (the boss's by threes), and its TriggerTarget "
              "when it is down");
        activeGame = was;
    }

    /// They Hunger's triggers write their "message" on the screen when the
    /// player sets them off (its episodes' titles, its credits); and ten
    /// seconds after the credits' last card, THEND5, the game is over.
    /// Half-Life's keep theirs as they were.
    void testHungerEnd(const char *valve)
    {
        const GameId was = activeGame;
        const std::string hunger = valve != nullptr ? std::string(valve) + "/../Hunger" : std::string();
        struct Seen
        {
            bool ok = false, ended9 = false, ended11 = false;
            int shown = 0;
            std::string text;
        };
        const auto run = [&](GameId game)
        {
            Seen seen;
            activeGame = game;
            BoxRoom room;
            room.mins[0] = -512, room.maxs[0] = 512;
            room.brushes.push_back(volume("trigger_once", -64, -64, 0, 64, 64, 64, "\"message\" \"THEND5\"\n"));
            auto g = std::make_unique<Game>();
            std::string error;
            g->ok = g->bsp.parse(buildBoxRoom(room), error);
            if (g->ok)
                finish(*g, nullptr,
                       game == kGameHunger && !hunger.empty() && std::filesystem::exists(hunger) ? hunger.c_str()
                                                                                                  : nullptr);
            if (!g->ok)
                return seen;
            seen.ok = true;
            standAt(*g, -300, 0);
            ticks(*g, 3);
            standAt(*g, 0, 0);
            ticks(*g, 2);
            seen.shown = g->logic.shownCount;
            if (seen.shown > 0 && g->logic.shown[0] < g->view.messageCount)
                seen.text = g->view.strings + g->view.messages[g->logic.shown[0]].text;
            ticks(*g, 9000 / 33);
            seen.ended9 = g->logic.endSection;
            ticks(*g, 2000 / 33);
            seen.ended11 = g->logic.endSection;
            activeGame = was;
            return seen;
        };
        const Seen hl = run(kGameHalfLife);
        const Seen th = run(kGameHunger);
        const std::size_t cut = th.text.find('\n');
        std::printf("test_round39: a trigger's message -- Half-Life: %d shown, over %d; They Hunger: %d shown (\"%s\"), "
                    "over at 9 s %d, at 11 s %d\n",
                    hl.shown, hl.ended11, th.shown, th.text.substr(0, cut).c_str(), th.ended9, th.ended11);
        check(hl.ok && th.ok && hl.shown == 0 && !hl.ended11 && th.shown == 1 && !th.text.empty() && !th.ended9 &&
                  th.ended11,
              "They Hunger's trigger writes its message, and its last card ends the game ten seconds on; "
              "Half-Life's writes nothing");
        activeGame = was;
    }

    void testHungerZombies(const char *valve)
    {
        check(hungerZombieVoice("") == 0 && hungerZombieVoice("zombie") == 0 && hungerZombieVoice("ZombieCop") == 1 &&
                  hungerZombieVoice("zfemale") == 2 && hungerZombieVoice("zombienew") == 3 &&
                  hungerZombieVoice("znurse") == 4 && hungerZombieVoice("zombie2") == 0,
              "a zombie's message names one of its four other voices, any case; else it has its own");
        const GameId was = activeGame;
        activeGame = kGameHunger;
        {
            BoxRoom room;
            room.extraEntities = entity("\"classname\" \"monster_zombie\"\n\"model\" \"models/Zombie3.mdl\"\n"
                                        "\"origin\" \"0 100 0\"\n");
            auto game = std::make_unique<Game>();
            std::string error;
            game->pretendModels = {"zombie3"};
            game->ok = game->bsp.parse(buildBoxRoom(room), error);
            if (game->ok)
                finish(*game, nullptr);
            check(game->ok && game->actors.recordCount == 1 &&
                      game->actors.records[0].model < game->view.modelRefCount &&
                      std::string(game->view.modelRefs[game->actors.records[0].model].name) == "zombie3",
                  "a zombie that names its model is in it");
        }
        BoxRoom room;
        room.mins[0] = -1024;
        room.maxs[0] = 1024;
        room.mins[1] = -512;
        room.maxs[1] = 512;
        room.maxs[2] = 192;
        room.extraEntities =
            entity("\"classname\" \"monster_zombie\"\n\"message\" \"zombiecop\"\n\"spawnflags\" \"1024\"\n"
                   "\"targetname\" \"fast\"\n\"origin\" \"-700 -200 0\"\n") +
            entity("\"classname\" \"monster_zombie\"\n\"message\" \"zfemale\"\n\"targetname\" \"slow\"\n"
                   "\"origin\" \"-700 200 0\"\n") +
            entity("\"classname\" \"monstermaker\"\n\"monstertype\" \"monster_zombie\"\n\"monstercount\" \"1\"\n"
                   "\"m_imaxlivechildren\" \"1\"\n\"message\" \"znurse\"\n\"spawnflags\" \"1024\"\n"
                   "\"targetname\" \"nurses\"\n\"origin\" \"-700 450 0\"\n");
        auto game = cook(room, valve);
        check(game->ok, "the room of They Hunger's zombies cooks");
        if (!game->ok)
        {
            activeGame = was;
            return;
        }
        Game &g = *game;
        const auto heard = [&](CommonSound sound)
        { return g.view.commonSounds != nullptr && g.view.commonSounds[static_cast<int>(sound)].rate != 0; };
        check(heard(CommonSound::ZombieCopAlert) && heard(CommonSound::ZombieCopPain) &&
                  heard(CommonSound::ZombieWomanAttack) && heard(CommonSound::ZombieNurseAlert) &&
                  !heard(CommonSound::ZombieNewAlert) && !heard(CommonSound::ZombieAlert) &&
                  heard(CommonSound::ClawStrike),
              "... the map keeps the voices its zombies have, and their claws, and no other");
        const ActorState *fast = nullptr, *slow = nullptr;
        for (int i = 0; i < g.actors.count; ++i)
        {
            const ActorState &a = g.actors.states[i];
            if (a.kind != static_cast<std::uint8_t>(ActorKind::Zombie) || !a.active)
                continue;
            if (a.nameHash == nameHash("fast"))
                fast = &a;
            else if (a.nameHash == nameHash("slow"))
                slow = &a;
        }
        check(fast != nullptr && slow != nullptr && zombieVoice(*fast) == 1 && zombieFast(*fast) &&
                  zombieVoice(*slow) == 2 && !zombieFast(*slow),
              "... each zombie has its voice; one is fast");
        const int maker = named(g, "nurses", LogicKind::Maker);
        check(maker >= 0, "a maker of zombies is a maker");
        if (fast == nullptr || slow == nullptr || maker < 0)
        {
            activeGame = was;
            return;
        }
        const ActorState &made = g.actors.states[g.view.logic[maker].extra[0]];
        const auto run = [&](int ms)
        {
            for (int t = 0; t < ms; t += 33)
            {
                logicTick(g.logic, g.player, 33);
                monstersTick(g.logic, g.player, 33);
                g.drain();
            }
        };
        use(g, maker);
        standAt(g, 0, 0);
        g.player.health = 100;
        run(3000);
        check(made.active && made.kind == static_cast<std::uint8_t>(ActorKind::Zombie) && zombieVoice(made) == 4 &&
                  zombieFast(made),
              "... used, it makes a nurse's zombie, fast as its maker says");
        // (How far each goes while it walks, and for how long: the one
        // starts before the other.)
        const auto walking = [&](const ActorState *who)
        {
            const int slot = g.ai.slotOf != nullptr ? g.ai.slotOf[who - g.actors.states] : -1;
            return slot >= 0 && g.ai.monsters[slot].activity == kActWalk;
        };
        std::int64_t went[2] = {0, 0};
        int ms[2] = {0, 0};
        for (int t = 0; t < 9000; t += 33)
        {
            const ActorState *who[2] = {fast, slow};
            fx from[2][2];
            bool was[2];
            for (int k = 0; k < 2; ++k)
            {
                from[k][0] = who[k]->pos[0];
                from[k][1] = who[k]->pos[1];
                was[k] = walking(who[k]);
            }
            run(33);
            for (int k = 0; k < 2; ++k)
            {
                if (!was[k] || !walking(who[k]))
                    continue;
                const fx d[3] = {who[k]->pos[0] - from[k][0], who[k]->pos[1] - from[k][1], 0};
                went[k] += fxLength(d);
                ms[k] += 33;
            }
        }
        // (Units a second.)
        const std::int64_t fastPace = ms[0] > 0 ? went[0] * 1000 / ms[0] : 0;
        const std::int64_t slowPace = ms[1] > 0 ? went[1] * 1000 / ms[1] : 0;
        std::printf("test_round39: the fast zombie walks %d units a second (%d ms), the other %d (%d ms)\n",
                    fxToInt(static_cast<fx>(fastPace)), ms[0], fxToInt(static_cast<fx>(slowPace)), ms[1]);
        check(ms[0] >= 1000 && ms[1] >= 1000 && slowPace > 0 && fastPace * 10 > slowPace * 14 &&
                  fastPace * 10 < slowPace * 16,
              "... the fast one walks at the player half again as fast as the other");
        activeGame = was;
    }

    /// A maker of a weapon (of3a2's, of the displacer, by a hole in the
    /// ceiling): nothing there until it is used, then the weapon lies on the
    /// floor under it, to be taken. One with no count of its own makes no
    /// other once it is taken: the game counts it alive for good.
    void testOpForDisplacerMaker(const char *valve)
    {
        const std::string gearbox = std::string(valve) + "/../gearbox";
        if (!std::ifstream(gearbox + "/liblist.gam"))
        {
            std::printf("test_round39: no gearbox beside the game, its maker of the displacer was not cooked\n");
            return;
        }
        BoxRoom room;
        room.maxs[2] = 512;
        room.extraEntities += entity("\"classname\" \"monstermaker\"\n\"monstertype\" \"weapon_displacer\"\n"
                                     "\"monstercount\" \"-1\"\n\"m_imaxlivechildren\" \"1\"\n\"delay\" \"0\"\n"
                                     "\"targetname\" \"drop_weapon\"\n\"origin\" \"100 0 400\"\n");
        auto game = cook(room, gearbox.c_str());
        check(game->ok, "the room of the displacer's maker cooks");
        if (!game->ok)
            return;
        Game &g = *game;
        Arsenal ars{};
        g.player.arsenal = &ars;
        g.player.origin[0] = fxFromInt(-100);
        int maker = -1;
        for (int r = 0; r < g.logic.recordCount; ++r)
            if (g.view.logic[r].kind == static_cast<std::uint8_t>(LogicKind::Maker))
                maker = r;
        check(maker >= 0, "the displacer's maker is a maker");
        if (maker < 0)
            return;
        const int place = static_cast<int>(g.view.logic[maker].extra[0]);
        const auto lying = [&] {
            int n = 0;
            for (int i = 0; i < g.actors.count; ++i)
                n += g.actors.states[i].active && g.actors.states[i].kind == static_cast<std::uint8_t>(ActorKind::Item) &&
                     g.actors.states[i].item == static_cast<std::uint8_t>(ItemKind::Displacer);
            return n;
        };
        for (int t = 0; t < 30; ++t)
        {
            logicTick(g.logic, g.player, 33);
            monstersTick(g.logic, g.player, 33);
        }
        check(lying() == 0 && g.view.logic[maker].extra[1] == 1, "the displacer is not there until it is made");
        logicUse(g.logic, g.player, maker, -1, kUseToggle);
        for (int t = 0; t < 60; ++t)
        {
            logicTick(g.logic, g.player, 33);
            monstersTick(g.logic, g.player, 33);
        }
        const ActorState &made = g.actors.states[place];
        check(lying() == 1 && made.active && made.pos[0] == fxFromInt(100) && made.pos[2] < fxFromInt(8),
              "used, it drops the displacer to the floor under it");
        check(itemPickUp(g.logic, g.player, place) && !g.actors.states[place].active &&
                  hasWeapon(g.player, kWeaponDisplacer) && ars.uranium == 40,
              "... and the player takes it");
        for (int t = 0; t < 120; ++t)
        {
            logicTick(g.logic, g.player, 33);
            monstersTick(g.logic, g.player, 33);
        }
        check(lying() == 0, "... and it makes no other");
        // of3a2's own, used by its name: the displacer under the hole.
        auto real = map(gearbox.c_str(), "of3a2");
        if (!real->ok)
            return;
        Game &r = *real;
        const int drop = named(r, "drop_weapon", LogicKind::Maker);
        const int at = drop >= 0 ? static_cast<int>(r.view.logic[drop].extra[0]) : -1;
        const bool hidden = at >= 0 && !r.actors.states[at].active &&
                            r.actors.records[at].kind == static_cast<std::uint8_t>(ActorKind::Item) &&
                            (r.actors.records[at].item & 0xFF) == static_cast<std::uint32_t>(ItemKind::Displacer);
        check(hidden, "of3a2: its displacer is kept by the maker drop_weapon, not there yet");
        if (!hidden)
            return;
        r.player.origin[2] = fxFromInt(-4000);
        use(r, drop);
        for (int t = 0; t < 60; ++t)
        {
            logicTick(r.logic, r.player, 33);
            monstersTick(r.logic, r.player, 33);
        }
        const ActorState &there = r.actors.states[at];
        std::printf("test_round39: of3a2's displacer made at z %d, the maker at %d\n", fxToInt(there.pos[2]),
                    fxToInt(r.actors.records[at].origin[2]));
        check(there.active && there.pos[2] < r.actors.records[at].origin[2],
              "of3a2: used, the displacer drops under it");
    }

    /// A place that hurts the monsters alone (the game's trigger_hurt flag
    /// 8: of3a2's at the foot of the shaft the scientist falls down, c2a4c's):
    /// the zombie in it is hurt, the player in it is not, and what it sets
    /// off the zombie sets off.
    void testHurtForMonsters(const char *valve)
    {
        BoxRoom room;
        room.mins[0] = -256, room.maxs[0] = 256;
        room.brushes.push_back(volume("trigger_hurt", -256, -64, 0, 256, 64, 80,
                                      "\"dmg\" \"20\"\n\"spawnflags\" \"8\"\n\"target\" \"lamp\"\n"));
        room.brushes.push_back(volume("func_wall_toggle", 200, 100, 0, 210, 110, 20, "\"targetname\" \"lamp\"\n"));
        room.extraEntities = entity("\"classname\" \"monster_zombie\"\n\"angle\" \"180\"\n\"origin\" \"150 0 0\"\n");
        auto game = cook(room, valve);
        check(game->ok, "the room of the monsters' hurt cooks");
        if (!game->ok)
            return;
        Game &g = *game;
        int hurt = -1, zed = -1;
        for (int r = 0; r < g.logic.recordCount; ++r)
            if (g.view.logic[r].kind == static_cast<std::uint8_t>(LogicKind::TriggerHurt))
                hurt = r;
        for (int i = 0; i < g.actors.count; ++i)
            zed = g.actors.states[i].kind == static_cast<std::uint8_t>(ActorKind::Zombie) ? i : zed;
        const int wall = named(g, "lamp", LogicKind::WallToggle);
        check(hurt >= 0 && zed >= 0 && wall >= 0 && (g.view.logic[hurt].flags & kLogicNoPlayer),
              "a trigger_hurt for the monsters alone is cooked, as theirs");
        if (hurt < 0 || zed < 0 || wall < 0)
            return;
        standAt(g, -150, 0);
        g.player.health = 100;
        const bool lampWas = g.brushStates[g.view.logic[wall].brush].active;
        ticks(g, 31);
        check(g.player.health == 100, "... the player in it is not hurt");
        check(g.actors.states[zed].health == 50 - 20, "... the zombie in it is, ten every half second");
        check(g.brushStates[g.view.logic[wall].brush].active != lampWas, "... and sets off what it sets off");
    }

    /// A trigger_hurt that is not a box hurts the monster in its brush, not
    /// one only in the box round it -- of1a2's fence's, a thin L whose box
    /// takes in where Otis waits, as the game's touch test has it.
    void testHurtShapedForMonsters(const char *valve)
    {
        BoxRoom room;
        room.mins[0] = -256, room.maxs[0] = 256;
        // (Half of the room's floor, cut along its diagonal: x + y <= 0.)
        BrushBox hurt = volume("trigger_hurt", -256, -128, 0, 256, 128, 80, "\"dmg\" \"20\"\n");
        hurt.cuts.push_back({0.70710678f, 0.70710678f, 0, 0});
        room.brushes.push_back(hurt);
        room.extraEntities = entity("\"classname\" \"monster_zombie\"\n\"targetname\" \"in\"\n\"angle\" \"180\"\n"
                                    "\"origin\" \"-150 -60 0\"\n") +
                             entity("\"classname\" \"monster_zombie\"\n\"targetname\" \"out\"\n\"angle\" \"180\"\n"
                                    "\"origin\" \"150 60 0\"\n");
        auto game = cook(room, valve);
        check(game->ok, "the room of the cut hurt cooks");
        if (!game->ok)
            return;
        Game &g = *game;
        int in = -1, out = -1, shaped = 0;
        for (int i = 0; i < g.actors.count; ++i)
        {
            const ActorState &a = g.actors.states[i];
            if (a.kind == static_cast<std::uint8_t>(ActorKind::Zombie))
                (fxToInt(a.pos[0]) < 0 ? in : out) = i;
        }
        for (int r = 0; r < g.logic.recordCount; ++r)
            shaped += g.view.logic[r].kind == static_cast<std::uint8_t>(LogicKind::TriggerHurt) && g.view.logic[r].pad != 0;
        check(in >= 0 && out >= 0 && shaped == 1, "... not a box, with a zombie in its brush and one only in its box");
        if (in < 0 || out < 0)
            return;
        standAt(g, 230, 110); // (beyond the one outside: what comes for them stays on their side)
        ticks(g, 31);
        check(g.actors.states[in].health == 50 - 20 && g.actors.states[out].health == 50,
              "... the one in its brush is hurt, the one only in its box is not");
    }

    /// The displacer's ball, from a blower cannon of its type: it flies,
    /// throws its arcs, and takes away the guard it meets -- killed, then
    /// gone -- before it goes off; one that meets the player takes them to
    /// where the map starts them.
    void testOpForDisplacerBall(const char *valve)
    {
        const std::string gearbox = std::string(valve) + "/../gearbox";
        if (!std::ifstream(gearbox + "/liblist.gam"))
        {
            std::printf("test_round39: no gearbox beside the game, the displacer's ball was not cooked\n");
            return;
        }
        // (The cannon at the guard aims "zoffset" over his feet, the
        // height of its way turned over as the game's is: level.)
        BoxRoom room;
        room.mins[0] = -512;
        room.maxs[0] = 512;
        room.mins[1] = -256;
        room.maxs[1] = 256;
        room.maxs[2] = 192;
        room.extraEntities =
            entity("\"classname\" \"env_blowercannon\"\n\"targetname\" \"guns\"\n\"target\" \"barn\"\n"
                   "\"weaptype\" \"4\"\n\"firetype\" \"2\"\n\"zoffset\" \"40\"\n\"delay\" \"0.1\"\n"
                   "\"origin\" \"-300 -100 40\"\n") +
            entity("\"classname\" \"monster_barney\"\n\"targetname\" \"barn\"\n\"angle\" \"180\"\n"
                   "\"origin\" \"-100 -100 0\"\n") +
            entity("\"classname\" \"env_blowercannon\"\n\"targetname\" \"atme\"\n\"target\" \"spot\"\n"
                   "\"weaptype\" \"4\"\n\"firetype\" \"2\"\n\"delay\" \"0.1\"\n\"origin\" \"-300 150 40\"\n") +
            entity("\"classname\" \"info_target\"\n\"targetname\" \"spot\"\n\"origin\" \"300 150 40\"\n");
        auto game = cook(room, gearbox.c_str());
        check(game->ok, "the room of the displacer's cannons cooks");
        if (!game->ok)
            return;
        Game &g = *game;
        int guns = -1, atMe = -1, barney = -1;
        for (int i = 0; i < g.logic.recordCount; ++i)
        {
            const LogicRecord &r = g.logic.records[i];
            if (r.kind == static_cast<std::uint8_t>(LogicKind::BlowerCannon))
                ((r.extra[2] & 2) ? atMe : guns) = i;
        }
        for (int i = 0; i < g.actors.count; ++i)
            barney = g.actors.states[i].kind == static_cast<std::uint8_t>(ActorKind::Guard) ? i : barney;
        check(guns >= 0 && atMe >= 0 && barney >= 0 && (g.logic.records[guns].extra[0] & 0xFF) == kCannonDisplacer,
              "both displacer cannons and the guard are cooked");
        if (guns < 0 || atMe < 0 || barney < 0)
            return;
        check(g.view.commonSounds != nullptr &&
                  g.view.commonSounds[static_cast<int>(CommonSound::DisplacerTeleport)].rate != 0,
              "... their map keeps the ball's sounds");
        auto balls = [&]()
        {
            int n = 0;
            for (const Projectile &shot : g.actors.shots)
                n += shot.active && shot.kind == kShotDisplacer ? 1 : 0;
            return n;
        };
        auto effects = [&](std::uint8_t kind)
        {
            int n = 0;
            for (const Effect &effect : g.actors.effects)
                n += effect.kind == kind ? 1 : 0;
            return n;
        };
        g.player.origin[0] = fxFromInt(300);
        g.player.origin[1] = fxFromInt(-200);
        g.player.origin[2] = fxFromInt(36);
        logicUse(g.logic, g.player, guns, kUseToggle, 0);
        int flying = 0, arcs = 0, rings = 0, deadAt = -1, goneAt = -1, offAt = -1;
        for (int t = 0; t < 90; ++t)
        {
            monstersTick(g.logic, g.player, 33);
            flying = std::max(flying, balls());
            arcs = std::max(arcs, effects(kEffectBolt));
            rings = std::max(rings, effects(kEffectRing));
            const ActorState &guard = g.actors.states[barney];
            deadAt = deadAt < 0 && guard.ai >= kAiDying ? t : deadAt;
            goneAt = goneAt < 0 && !guard.active ? t : goneAt;
            g.drain();
            if (offAt < 0 && g.times(CommonSound::DisplacerTeleport) > 0)
                offAt = t;
        }
        check(flying == 1 && arcs > 0, "used, the cannon lets go a ball, arcs thrown about it");
        check(deadAt >= 0 && rings > 0 && g.times(CommonSound::DisplacerImpact) > 0,
              "... which meets the guard it is set at, rings, and kills him");
        check(goneAt > deadAt + 10 && goneAt <= deadAt + 17 && offAt > goneAt && offAt <= goneAt + 8 && balls() == 0,
              "... half a second on he is gone, and a little after it goes off");
        bool gibs = false;
        for (const Projectile &shot : g.actors.shots)
            gibs = gibs || (shot.active && shot.kind == kShotGib);
        check(!gibs, "... leaving nothing of him");
        // One that meets the player: away to the map's start.
        g.player.origin[0] = fxFromInt(100);
        g.player.origin[1] = fxFromInt(150);
        g.player.origin[2] = fxFromInt(36);
        g.player.health = 100;
        logicUse(g.logic, g.player, atMe, kUseToggle, 0);
        bool away = false;
        for (int t = 0; t < 60 && !away; ++t)
        {
            monstersTick(g.logic, g.player, 33);
            g.drain();
            away = g.player.origin[0] == 0 && g.player.origin[1] == 0;
        }
        check(away && g.logic.faceSet && g.logic.faceYaw == 0x4000 && g.times(CommonSound::DisplacerSelf) > 0,
              "the player it meets is taken to where the map starts them, facing as that does");
    }

    /// The displacer: lying about, taken with 40 uranium; wound up, its
    /// ball goes after most of a second, 20 of it spent, and takes away
    /// the zombie it meets; short of uranium, refused once a pull; on the
    /// other trigger, with nowhere to go, refused too, nothing spent.
    void testOpForDisplacer(const char *valve)
    {
        const std::string gearbox = std::string(valve) + "/../gearbox";
        if (!std::ifstream(gearbox + "/liblist.gam"))
        {
            std::printf("test_round39: no gearbox beside the game, its displacer was not cooked\n");
            return;
        }
        BoxRoom room;
        room.mins[0] = -512;
        room.maxs[0] = 512;
        room.maxs[2] = 192;
        room.extraEntities =
            entity("\"classname\" \"monster_zombie\"\n\"angles\" \"0 180 0\"\n\"origin\" \"100 0 0\"\n") +
            entity("\"classname\" \"weapon_displacer\"\n\"origin\" \"-60 60 16\"\n");
        auto game = cook(room, gearbox.c_str());
        check(game->ok, "the room of the displacer cooks");
        if (!game->ok)
            return;
        Game &g = *game;
        int zed = -1, lying = -1;
        for (int i = 0; i < g.actors.count; ++i)
        {
            const ActorState &a = g.actors.states[i];
            zed = a.kind == static_cast<std::uint8_t>(ActorKind::Zombie) ? i : zed;
            lying = a.kind == static_cast<std::uint8_t>(ActorKind::Item) &&
                            (a.item & 0xFF) == static_cast<std::uint32_t>(ItemKind::Displacer)
                        ? i
                        : lying;
        }
        check(zed >= 0 && lying >= 0, "a displacer lying about");
        check(g.view.commonSounds != nullptr &&
                  g.view.commonSounds[static_cast<int>(CommonSound::DisplacerSpin)].rate != 0 &&
                  g.view.commonSounds[static_cast<int>(CommonSound::DisplacerTeleport)].rate != 0,
              "... its map keeps its sounds, and its ball's");
        if (zed < 0)
            return;
        g.player.origin[0] = fxFromInt(-300);
        g.player.origin[2] = fxFromInt(36);
        g.player.health = 100;
        for (int i = 0; i < 3; ++i)
            monstersTick(g.logic, g.player, 33);
        Arsenal ars{};
        g.player.arsenal = &ars;
        std::uint32_t got = 0;
        check(hldata::detail::itemTake(g.player, static_cast<std::uint8_t>(ItemKind::Displacer), got) &&
                  hasWeapon(g.player, kWeaponDisplacer) && ars.uranium == 40 &&
                  g.player.inv.current == kWeaponDisplacer,
              "... taken, it is in hand, with 40 uranium");
        const fx eye[3] = {g.player.origin[0], 0, g.player.origin[2] + fxFromInt(28)};
        const fx forward[3] = {kFxOne, 0, 0}, right[3] = {0, -kFxOne, 0}, up[3] = {0, 0, kFxOne};
        WeaponState weapon;
        auto ball = [&]()
        {
            for (const Projectile &shot : g.actors.shots)
                if (shot.active && shot.kind == kShotDisplacer)
                    return true;
            return false;
        };
        // The trigger: wound up, the ball a second on.
        int firedAt = -1;
        for (int t = 0; t < 40 && firedAt < 0; ++t)
        {
            const std::uint32_t did =
                weaponsTick(g.logic, g.player, weapon, eye, forward, right, up, t == 0, false, 33);
            firedAt = (did & kWeaponFired) ? t : -1;
            g.drain();
        }
        check(g.times(CommonSound::DisplacerSpin) == 1 && firedAt >= 30 && firedAt <= 32 && ball() &&
                  ars.uranium == 20 && g.times(CommonSound::DisplacerFire) == 1,
              "... the trigger winds it up, and a second on its ball goes, 20 uranium spent");
        for (int t = 0; t < 90 && g.actors.states[zed].active; ++t)
        {
            weaponsTick(g.logic, g.player, weapon, eye, forward, right, up, false, false, 33);
            monstersTick(g.logic, g.player, 33);
            g.drain();
        }
        check(!g.actors.states[zed].active && g.player.health == 100, "... its ball takes the zombie away");
        // The other trigger, with nowhere to go: refused, nothing spent.
        // (2.5 s after the first, at the least.)
        for (int t = 0; t < 80; ++t)
            weaponsTick(g.logic, g.player, weapon, eye, forward, right, up, false, false, 33);
        ars.uranium = 60;
        for (int t = 0; t < 150; ++t)
        {
            weaponsTick(g.logic, g.player, weapon, eye, forward, right, up, false, false, 33, t < 2);
            g.drain();
        }
        check(g.times(CommonSound::DisplacerSpin2) == 1 && g.times(CommonSound::DisplacerDeny) == 1 &&
                  ars.uranium == 60 && g.player.origin[0] == fxFromInt(-300),
              "... wound up to take the player away, with nowhere to go it refuses, nothing spent");
        // Short of uranium: refused, once a pull.
        ars.uranium = 19;
        for (int t = 0; t < 60; ++t)
        {
            weaponsTick(g.logic, g.player, weapon, eye, forward, right, up, t < 40, false, 33);
            g.drain();
        }
        weaponsTick(g.logic, g.player, weapon, eye, forward, right, up, true, false, 33);
        g.drain();
        check(g.times(CommonSound::DisplacerDeny) == 3 && g.times(CommonSound::DisplacerSpin) == 1 && ars.uranium == 19 &&
                  weaponDry(g.player, kWeaponDisplacer),
              "... short of uranium it refuses, once a pull of the trigger");
    }

    /// The spore launcher: five in it, five more for another; its rocket
    /// straight into a zombie, its grenade thrown and falling; empty, it
    /// loads itself one at a time, heard each; a shot stops a load.
    void testOpForSporeLauncher(const char *valve)
    {
        const std::string gearbox = std::string(valve) + "/../gearbox";
        if (!std::ifstream(gearbox + "/liblist.gam"))
        {
            std::printf("test_round39: no gearbox beside the game, its spore launcher was not cooked\n");
            return;
        }
        BoxRoom room;
        room.mins[0] = -512;
        room.maxs[0] = 512;
        room.maxs[2] = 192;
        room.extraEntities =
            entity("\"classname\" \"monster_zombie\"\n\"angles\" \"0 180 0\"\n\"origin\" \"100 0 0\"\n") +
            entity("\"classname\" \"weapon_sporelauncher\"\n\"origin\" \"-60 60 16\"\n");
        auto game = cook(room, gearbox.c_str());
        check(game->ok, "the room of the spore launcher cooks");
        if (!game->ok)
            return;
        Game &g = *game;
        int zed = -1, lying = -1;
        for (int i = 0; i < g.actors.count; ++i)
        {
            const ActorState &a = g.actors.states[i];
            zed = a.kind == static_cast<std::uint8_t>(ActorKind::Zombie) ? i : zed;
            lying = a.kind == static_cast<std::uint8_t>(ActorKind::Item) &&
                            (a.item & 0xFF) == static_cast<std::uint32_t>(ItemKind::SporeLauncher)
                        ? i
                        : lying;
        }
        check(zed >= 0 && lying >= 0, "a spore launcher lying about");
        check(g.view.commonSounds != nullptr &&
                  g.view.commonSounds[static_cast<int>(CommonSound::SporeFire)].rate != 0 &&
                  g.view.commonSounds[static_cast<int>(CommonSound::SporePet)].rate != 0 &&
                  g.view.commonSounds[static_cast<int>(CommonSound::SporeImpact)].rate != 0,
              "... its map keeps its sounds, and its spores'");
        if (zed < 0)
            return;
        g.player.origin[0] = fxFromInt(-300);
        g.player.origin[2] = fxFromInt(36);
        g.player.health = 100;
        for (int i = 0; i < 3; ++i)
            monstersTick(g.logic, g.player, 33);
        Arsenal ars{};
        g.player.arsenal = &ars;
        std::uint32_t got = 0;
        const auto launcher = static_cast<std::uint8_t>(ItemKind::SporeLauncher);
        check(hldata::detail::itemTake(g.player, launcher, got) && hasWeapon(g.player, kWeaponSpores) &&
                  ars.of[kOfSporeClip] == 5 && ars.of[kOfSpores] == 0 && g.player.inv.current == kWeaponSpores,
              "... taken, it is in hand with five in it");
        check(hldata::detail::itemTake(g.player, launcher, got) && ars.of[kOfSporeClip] == 5 && ars.of[kOfSpores] == 5,
              "... another is five more to carry");
        const fx eye[3] = {g.player.origin[0], 0, g.player.origin[2] + fxFromInt(28)};
        const fx forward[3] = {kFxOne, 0, 0}, right[3] = {0, -kFxOne, 0}, up[3] = {0, 0, kFxOne};
        WeaponState weapon;
        auto shotOf = [&](std::uint8_t kind) -> const Projectile *
        {
            for (const Projectile &shot : g.actors.shots)
                if (shot.active && shot.kind == kind)
                    return &shot;
            return nullptr;
        };
        // Its rocket: straight on at 2,400, into the zombie.
        const std::uint32_t did = weaponsTick(g.logic, g.player, weapon, eye, forward, right, up, true, false, 33);
        g.drain();
        const Projectile *rocket = shotOf(kShotSporeRocket);
        check((did & kWeaponFired) && rocket != nullptr && rocket->velocity[0] == fxFromInt(2400) &&
                  rocket->velocity[2] == 0 && ars.of[kOfSporeClip] == 4 && g.times(CommonSound::SporeFire) == 1,
              "... the trigger lets a rocket go straight on at 2,400, one spore spent");
        for (int t = 0; t < 30 && shotOf(kShotSporeRocket) != nullptr; ++t)
        {
            weaponsTick(g.logic, g.player, weapon, eye, forward, right, up, false, false, 33);
            monstersTick(g.logic, g.player, 33);
            g.drain();
        }
        check(shotOf(kShotSporeRocket) == nullptr && g.actors.states[zed].health <= 0 &&
                  g.times(CommonSound::SporeImpact) == 1 && g.player.health == 100,
              "... it bursts on the zombie, which it kills");
        // Its grenade: thrown at 800, and falling.
        for (int t = 0; t < 20; ++t)
            weaponsTick(g.logic, g.player, weapon, eye, forward, right, up, false, false, 33);
        weaponsTick(g.logic, g.player, weapon, eye, forward, right, up, false, false, 33, true);
        g.drain();
        const Projectile *thrown = shotOf(kShotSporeThrown);
        check(thrown != nullptr && thrown->velocity[0] == fxFromInt(800) && ars.of[kOfSporeClip] == 3 &&
                  g.times(CommonSound::SporeAltFire) == 1,
              "... the other trigger throws one at 800");
        monstersTick(g.logic, g.player, 33);
        thrown = shotOf(kShotSporeThrown);
        check(thrown != nullptr && thrown->velocity[2] < 0, "... and it falls");
        // Empty: it loads itself, a spore a second after reaching for one.
        for (int t = 0; t < 120; ++t)
        {
            weaponsTick(g.logic, g.player, weapon, eye, forward, right, up, false, false, 33);
            monstersTick(g.logic, g.player, 33);
        }
        g.drain();
        ars.of[kOfSporeClip] = 0;
        ars.of[kOfSpores] = 3;
        weapon.idleMs = 0;
        int firstAt = -1;
        for (int t = 0; t < 200; ++t)
        {
            weaponsTick(g.logic, g.player, weapon, eye, forward, right, up, false, false, 33);
            firstAt = firstAt < 0 && ars.of[kOfSporeClip] == 1 ? t : firstAt;
            g.drain();
        }
        check(ars.of[kOfSporeClip] == 3 && ars.of[kOfSpores] == 0 && g.times(CommonSound::SporeReload) == 3 &&
                  firstAt * 33 >= 1600 && firstAt * 33 <= 1760,
              "... empty, it loads itself one at a time, the first in 1.66 s on");
        // A shot stops a load: one going in when it is fired is not.
        ars.of[kOfSpores] = 2;
        for (int t = 0; t < 60; ++t)
        {
            weaponsTick(g.logic, g.player, weapon, eye, forward, right, up, t == 40, false, 33, false, 0, t == 0);
            g.drain();
        }
        check(ars.of[kOfSporeClip] == 2 && ars.of[kOfSpores] == 2 && g.times(CommonSound::SporeReload) == 4,
              "... reloading, a shot stops it");
        for (int t = 0; t < 90; ++t)
        {
            weaponsTick(g.logic, g.player, weapon, eye, forward, right, up, false, false, 33);
            g.drain();
        }
        check(ars.of[kOfSporeClip] == 2 && ars.of[kOfSpores] == 2 && g.times(CommonSound::SporeReload) == 4 &&
                  !weaponDry(g.player, kWeaponSpores),
              "... and it does not go on by itself while there is one in it");
    }

    /// A spore plant (ammo_spore): a spore to the player who touches it,
    /// once, then bare ten seconds and grown again; shot, it throws one off
    /// the way it grows -- which strikes the player as a soldier's does.
    /// of4a3's grow out of their floors, walls and ceilings.
    void testOpForSporePlant(const char *valve)
    {
        const std::string gearbox = std::string(valve) + "/../gearbox";
        if (!std::ifstream(gearbox + "/liblist.gam"))
        {
            std::printf("test_round39: no gearbox beside the game, its spore plants were not cooked\n");
            return;
        }
        BoxRoom room;
        room.mins[0] = -512;
        room.maxs[0] = 512;
        room.mins[1] = -256;
        room.maxs[1] = 256;
        room.maxs[2] = 192;
        room.extraEntities = entity("\"classname\" \"ammo_spore\"\n\"angle\" \"-2\"\n\"origin\" \"0 100 0\"\n") +
                             entity("\"classname\" \"ammo_spore\"\n\"angle\" \"90\"\n\"origin\" \"-200 -100 40\"\n");
        auto game = cook(room, gearbox.c_str());
        check(game->ok, "the room of the spore plants cooks");
        if (!game->ok)
            return;
        Game &g = *game;
        int floor = -1, wall = -1;
        for (int i = 0; i < g.actors.count; ++i)
        {
            if (g.actors.states[i].kind != static_cast<std::uint8_t>(ActorKind::SporePlant))
                continue;
            (g.actors.states[i].pos[0] == 0 ? floor : wall) = i;
        }
        check(floor >= 0 && wall >= 0, "two spore plants");
        if (floor < 0 || wall < 0)
            return;
        check(g.actors.states[floor].pos[2] == fxFromInt(16) && g.actors.states[floor].aimPitch == 0 &&
                  g.actors.states[wall].aimPitch == -64 * 256 && g.actors.states[wall].yaw == 0x4000 &&
                  g.actors.boxes[floor].active && g.actors.boxes[floor].mins[2] == 0 &&
                  g.actors.boxes[floor].maxs[2] == fxFromInt(32),
              "... one on the floor, up; one on a wall, out of it; each 32 across, solid");
        check(g.view.commonSounds != nullptr &&
                  g.view.commonSounds[static_cast<int>(CommonSound::SporeAmmo)].rate != 0 &&
                  g.view.commonSounds[static_cast<int>(CommonSound::SporeImpact)].rate != 0,
              "... its map keeps its sound, and its spore's");
        g.player.origin[0] = fxFromInt(300);
        g.player.origin[2] = fxFromInt(36);
        g.player.health = 100;
        Arsenal ars{};
        g.player.arsenal = &ars;
        auto tick = [&](int n)
        {
            for (int t = 0; t < n; ++t)
            {
                logicTick(g.logic, g.player, 33);
                monstersTick(g.logic, g.player, 33);
                g.drain();
            }
        };
        tick(3);
        // Against it: one spore, heard; the pod gone.
        g.player.origin[0] = 0;
        g.player.origin[1] = fxFromInt(100 - 32);
        tick(1);
        check(ars.of[kOfSpores] == 1 && g.times(CommonSound::SporeAmmo) == 1 && g.actors.states[floor].body == 0,
              "... touched, the floor's gives a spore, heard, and is bare");
        tick(300);
        check(ars.of[kOfSpores] == 1 && g.actors.states[floor].body == 0, "... bare ten seconds, it gives no more");
        tick(30);
        check(ars.of[kOfSpores] == 2 && g.times(CommonSound::SporeAmmo) == 2,
              "... and grown again, a second (as the game's, once it begins to grow)");
        // Full up: nothing taken.
        g.player.origin[0] = fxFromInt(300);
        tick(500);
        ars.of[kOfSpores] = 20;
        g.player.origin[0] = 0;
        tick(2);
        check(ars.of[kOfSpores] == 20 && g.actors.states[floor].body == 1, "... with twenty, the player takes none");
        // Shot: its spore thrown up, at 800 give or take 20 degrees.
        g.player.origin[0] = fxFromInt(300);
        g.player.origin[1] = 0;
        monsterHurt(g.logic, floor, 5, true);
        const Projectile *thrown = nullptr;
        for (const Projectile &shot : g.actors.shots)
            thrown = shot.active && shot.kind == kShotSporePlant ? &shot : thrown;
        check(thrown != nullptr && thrown->velocity[2] >= fxFromInt(751) && g.actors.states[floor].body == 0,
              "... shot, it throws its spore up, and is bare");
        int shots = 0;
        monsterHurt(g.logic, floor, 5, true);
        for (const Projectile &shot : g.actors.shots)
            shots += shot.active && shot.kind == kShotSporePlant ? 1 : 0;
        check(shots == 1, "... shot bare, nothing");
        tick(120);
        // The wall's, out of the wall at the player before it.
        g.player.origin[0] = fxFromInt(-200);
        g.player.origin[1] = fxFromInt(-40);
        g.player.origin[2] = fxFromInt(56);
        monsterHurt(g.logic, wall, 5, true);
        thrown = nullptr;
        for (const Projectile &shot : g.actors.shots)
            thrown = shot.active && shot.kind == kShotSporePlant ? &shot : thrown;
        check(thrown != nullptr && thrown->velocity[1] >= fxFromInt(751), "... the wall's throws its spore out of it");
        tick(10);
        check(g.player.health < 100 && g.times(CommonSound::SporeImpact) >= 2,
              "... where it strikes the player, and bursts");
        // of4a3's own: each against what it grows from.
        auto real = map(gearbox.c_str(), "of4a3");
        if (!real->ok)
            return;
        Game &r = *real;
        int plants = 0, rooted = 0;
        for (int i = 0; i < r.actors.count; ++i)
        {
            const ActorState &plant = r.actors.states[i];
            if (plant.kind != static_cast<std::uint8_t>(ActorKind::SporePlant))
                continue;
            ++plants;
            fx sp, cp, sy, cy;
            fxSinCos(static_cast<std::uint16_t>(plant.aimPitch), sp, cp);
            fxSinCos(plant.yaw, sy, cy);
            const fx up[3] = {-fxMulShort(sp, cy), -fxMulShort(sp, sy), cp};
            // (Within 48: under a ceiling, the game's 16 up takes its middle
            // that much further from it.)
            const fx to[3] = {plant.pos[0] - up[0] * 48, plant.pos[1] - up[1] * 48, plant.pos[2] - up[2] * 48};
            const Trace t = tracePoint(*r.logic.world, plant.pos, to);
            rooted += t.fraction < kFractionOne ? 1 : 0;
        }
        std::printf("test_round39: of4a3's spore plants: %d, %d against what they grow from\n", plants, rooted);
        check(plants == 14 && rooted == plants, "of4a3: its fourteen spore plants each grow out of the world");
    }

    /// A box of the M249's rounds (ammo_556): 50 of them, heard as ammunition,
    /// carried before the gun is had; 200 at the most.
    void testOpForVoltigore(const char *valve)
    {
        const std::string gearbox = std::string(valve) + "/../gearbox";
        if (!std::ifstream(gearbox + "/liblist.gam"))
        {
            std::printf("test_round39: no gearbox beside the game, its voltigore was not cooked\n");
            return;
        }
        BoxRoom room;
        room.mins[0] = -768;
        room.maxs[0] = 768;
        room.mins[1] = -256;
        room.maxs[1] = 256;
        room.maxs[2] = 256;
        room.extraEntities =
            entity("\"classname\" \"monster_alien_voltigore\"\n\"angle\" \"180\"\n\"origin\" \"400 0 0\"\n");
        auto game = cook(room, gearbox.c_str());
        check(game->ok, "the room of the voltigore cooks");
        if (!game->ok)
            return;
        Game &g = *game;
        int at = -1;
        for (int i = 0; i < g.actors.count; ++i)
            at = g.actors.states[i].kind == static_cast<std::uint8_t>(ActorKind::Voltigore) ? i : at;
        check(at >= 0, "a voltigore is there, as such");
        if (at < 0)
            return;
        ActorState &me = g.actors.states[at];
        const SkillOpfor &skill = skillOpfor(kSkillMedium);
        g.player.origin[0] = fxFromInt(-3000);
        for (int t = 0; t < 2; ++t)
            monstersTick(g.logic, g.player, 33);
        check(std::string(g.view.modelRefs[me.model].name) == "voltigore" &&
                  kindClass(me.kind) == kClassAlienMilitary && bloodOf(me.kind) == kBloodYellow &&
                  me.health == skill.voltigoreHealth && monsterHull(me.kind) == kWalkLarge,
              "... in its model, of the aliens' military, bleeding an alien's blood, with the game's health, "
              "walking as something large");
        auto kept = [&](CommonSound sound)
        { return g.view.commonSounds != nullptr && g.view.commonSounds[static_cast<int>(sound)].rate != 0; };
        check(kept(CommonSound::VoltigoreAlert1) && kept(CommonSound::VoltigorePain4) &&
                  kept(CommonSound::VoltigoreCharge) && kept(CommonSound::ClawStrike) && kept(CommonSound::ClawMiss) &&
                  g.actors.voltigoreGibs.value >= 0 &&
                  std::string(g.view.modelRefs[g.actors.voltigoreGibs.value].name) == "vgibs",
              "... its map keeps its sounds, an alien grunt's fists, and its own pieces");
        // Shocks do it nothing.
        monsterHurt(g.logic, at, 100, false, kHitBody, kDmgShock, kAiPlayer, nullptr);
        check(me.health == skill.voltigoreHealth, "a shock does it no harm");
        // The player well in front of it: it gathers a bolt, holds it, and
        // lets it go at them. (Its first look on seeing them comes as it
        // wakes to them, and is lost, as the game's is: its next, twenty
        // seconds on and more, brought forward.)
        g.player.origin[0] = fxFromInt(-100);
        g.player.origin[1] = 0;
        g.player.origin[2] = fxFromInt(36);
        g.player.health = 1000;
        g.player.inv.armor = 0;
        AiMonster *mind = nullptr;
        for (AiMonster &m : g.aiMonsters)
            mind = m.actor == at ? &m : mind;
        bool held = false, flew = false;
        for (int t = 0; t < 300 && g.player.health == 1000 && mind != nullptr; ++t)
        {
            if (t >= 30 && !held)
                mind->time1 = 0;
            logicTick(g.logic, g.player, 33);
            monstersTick(g.logic, g.player, 33);
            g.drain();
            for (const Projectile &shot : g.actors.shots)
            {
                if (!shot.active || shot.kind != kShotVoltigoreBolt)
                    continue;
                held = held || (shot.sprite & opfor::voltigore::kBoltHeld) != 0;
                flew = flew || ((shot.sprite & (opfor::voltigore::kBoltHeld | opfor::voltigore::kBoltLanded)) == 0 &&
                                shot.velocity[0] < 0);
            }
        }
        check(held && flew && g.times(CommonSound::VoltigoreCharge) > 0,
              "from far off it gathers a bolt, heard charging, holds it, and lets it go at the player");
        // A bolt that meets the player: the game's jolt, and that again
        // about where it met them.
        {
            for (Projectile &shot : g.actors.shots)
                shot.active = false;
            g.player.health = 1000;
            const fx from[3] = {fxFromInt(100), 0, fxFromInt(40)};
            const fx velocity[3] = {-fxFromInt(1000), 0, 0};
            if (Projectile *shot = projectileAdd(g.actors, kShotVoltigoreBolt, from, velocity,
                                                 opfor::voltigore::kBoltFlyMs))
                shot->sprite = static_cast<std::uint16_t>(at);
            for (int t = 0; t < 20 && g.player.health == 1000; ++t)
            {
                for (Projectile &shot : g.actors.shots)
                {
                    if (shot.active && shot.kind == kShotVoltigoreBolt)
                        opfor::voltigore::boltTick(g.logic, g.player, shot, 33);
                }
            }
            const int lost = 1000 - g.player.health;
            check(lost > skill.voltigoreDmgBeam && lost <= 2 * skill.voltigoreDmgBeam,
                  "... a bolt that meets the player does the game's harm, and more of it about them");
            bool landed = false;
            for (const Projectile &shot : g.actors.shots)
                landed = landed || (shot.active && shot.kind == kShotVoltigoreBolt &&
                                    (shot.sprite & opfor::voltigore::kBoltLanded));
            check(landed, "... and it is seen where it met them a moment");
        }
        // Close to it: its fists.
        for (Projectile &shot : g.actors.shots)
            shot.active = false;
        g.player.origin[0] = me.pos[0] - fxFromInt(100);
        g.player.origin[1] = me.pos[1];
        g.player.health = 1000;
        int fists = 0;
        for (int t = 0; t < 300 && fists == 0; ++t)
        {
            const int before = g.player.health;
            logicTick(g.logic, g.player, 33);
            monstersTick(g.logic, g.player, 33);
            g.drain();
            fists += before - g.player.health == skill.voltigoreDmgPunch ? 1 : 0;
            g.player.origin[0] = me.pos[0] - fxFromInt(100); // (not thrown away)
            g.player.origin[1] = me.pos[1];
            g.player.velocity[0] = g.player.velocity[1] = 0;
        }
        check(fists > 0 && g.times(CommonSound::ClawStrike) > 0, "close by it punches the player, as hard as the game's");
        // Killed: it discharges as it falls -- the player beside it hurt --
        // and bursts into its own pieces.
        g.player.origin[0] = me.pos[0] - fxFromInt(120);
        g.player.health = 1000;
        monsterHurt(g.logic, at, me.health, false, kHitBody, kDmgBullet, kAiPlayer, nullptr);
        bool dying = me.active && me.ai >= kAiDying;
        int burst = 0;
        for (int t = 0; t < 200 && me.active; ++t)
        {
            g.player.origin[0] = me.pos[0] - fxFromInt(120);
            logicTick(g.logic, g.player, 33);
            monstersTick(g.logic, g.player, 33);
            g.drain();
        }
        for (const Gib &gib : g.actors.gibs)
            burst += gib.active && static_cast<int>(gib.model) == g.actors.voltigoreGibs.value ? 1 : 0;
        check(dying && g.player.health < 1000, "killed, it falls discharging, and hurts the player by it");
        check(!me.active && burst == 12, "... and when it is down it bursts into its twelve pieces");
    }

    void testOpForBabyVoltigore(const char *valve)
    {
        const std::string gearbox = std::string(valve) + "/../gearbox";
        if (!std::ifstream(gearbox + "/liblist.gam"))
        {
            std::printf("test_round39: no gearbox beside the game, its baby voltigore was not cooked\n");
            return;
        }
        BoxRoom room;
        room.mins[0] = -768;
        room.maxs[0] = 768;
        room.mins[1] = -256;
        room.maxs[1] = 256;
        room.maxs[2] = 256;
        room.extraEntities =
            entity("\"classname\" \"monster_alien_babyvoltigore\"\n\"angle\" \"180\"\n\"origin\" \"400 0 0\"\n");
        auto game = cook(room, gearbox.c_str());
        check(game->ok, "the room of the baby voltigore cooks");
        if (!game->ok)
            return;
        Game &g = *game;
        int at = -1;
        for (int i = 0; i < g.actors.count; ++i)
            at = g.actors.states[i].kind == static_cast<std::uint8_t>(ActorKind::BabyVoltigore) ? i : at;
        check(at >= 0, "a baby voltigore is there, as such");
        if (at < 0)
            return;
        ActorState &me = g.actors.states[at];
        const SkillOpfor &skill = skillOpfor(kSkillMedium);
        g.player.origin[0] = fxFromInt(-3000);
        for (int t = 0; t < 2; ++t)
            monstersTick(g.logic, g.player, 33);
        check(std::string(g.view.modelRefs[me.model].name) == "baby_voltigore" &&
                  kindClass(me.kind) == kClassAlienMilitary && bloodOf(me.kind) == kBloodYellow &&
                  me.health == skill.babyvoltigoreHealth && monsterHull(me.kind) == kWalkCrouched &&
                  opfor::grapple::sizeOf(me.kind) == opfor::grapple::kSmall,
              "... in its model, of the aliens' military, bleeding an alien's blood, with the game's health, "
              "walking as something small, and small to the grapple");
        auto kept = [&](CommonSound sound)
        { return g.view.commonSounds != nullptr && g.view.commonSounds[static_cast<int>(sound)].rate != 0; };
        check(kept(CommonSound::VoltigoreAlert1) && kept(CommonSound::VoltigorePain4) &&
                  kept(CommonSound::VoltigoreAttack1) && kept(CommonSound::VoltigoreRun2) &&
                  kept(CommonSound::ClawStrike) && kept(CommonSound::ClawMiss) && !kept(CommonSound::VoltigoreCharge) &&
                  g.actors.alienGibs >= 0 && g.actors.voltigoreGibs.value < 0,
              "... its map keeps its sounds and an alien's pieces, not its parent's charge nor pieces");
        // Shocks do it nothing.
        monsterHurt(g.logic, at, 100, false, kHitBody, kDmgShock, kAiPlayer, nullptr);
        check(me.health == skill.babyvoltigoreHealth, "a shock does it no harm");
        // The player well in front of it: it runs at them, no bolt ever,
        // and strikes, calling (its voice high) as it does.
        g.player.origin[0] = fxFromInt(-100);
        g.player.origin[1] = 0;
        g.player.origin[2] = fxFromInt(36);
        g.player.health = 1000;
        g.player.inv.armor = 0;
        const fx startX = me.pos[0];
        bool bolt = false, highCall = false;
        int fists = 0;
        auto voice = [&](CommonSound first, CommonSound last)
        {
            for (int i = 0; i < g.heard.count; ++i)
            {
                const SoundEvent &event = g.heard.events[i];
                if (!(event.flags & kSoundSentence) && event.sound >= static_cast<std::uint16_t>(first) &&
                    event.sound <= static_cast<std::uint16_t>(last) && event.pitch == opfor::babyvoltigore::kPitch)
                    return true;
            }
            return false;
        };
        for (int t = 0; t < 600 && fists == 0; ++t)
        {
            const int before = g.player.health;
            logicTick(g.logic, g.player, 33);
            monstersTick(g.logic, g.player, 33);
            highCall = highCall || voice(CommonSound::VoltigoreAttack1, CommonSound::VoltigoreAttack2);
            g.drain();
            fists += before - g.player.health == skill.babyvoltigoreDmgPunch ? 1 : 0;
            for (const Projectile &shot : g.actors.shots)
                bolt = bolt || (shot.active && shot.kind == kShotVoltigoreBolt);
            g.player.velocity[0] = g.player.velocity[1] = 0;
        }
        check(!bolt && me.pos[0] < startX - fxFromInt(200), "it runs at the player, and never gathers a bolt");
        check(fists > 0 && g.times(CommonSound::ClawStrike) > 0, "close by it strikes, as hard as the game's");
        check(highCall, "... calling as it does, high");
        // Killed: it falls as any alien, no discharge about it.
        g.player.origin[0] = me.pos[0] - fxFromInt(60);
        g.player.origin[1] = me.pos[1];
        g.player.health = 1000;
        monsterHurt(g.logic, at, me.health, false, kHitBody, kDmgBullet, kAiPlayer, nullptr);
        const bool dying = me.active && me.ai >= kAiDying;
        for (int t = 0; t < 200; ++t)
        {
            logicTick(g.logic, g.player, 33);
            monstersTick(g.logic, g.player, 33);
            g.drain();
        }
        check(dying && g.player.health == 1000, "killed, it falls, and nothing about it is hurt");
    }

    void testOpFor556(const char *valve)
    {
        const std::string gearbox = std::string(valve) + "/../gearbox";
        if (!std::ifstream(gearbox + "/liblist.gam"))
        {
            std::printf("test_round39: no gearbox beside the game, its 5.56 rounds were not cooked\n");
            return;
        }
        BoxRoom room;
        room.mins[0] = -256;
        room.maxs[0] = 256;
        room.maxs[2] = 192;
        room.extraEntities = entity("\"classname\" \"ammo_556\"\n\"origin\" \"0 0 16\"\n") +
                             entity("\"classname\" \"ammo_762\"\n\"origin\" \"0 100 16\"\n") +
                             entity("\"classname\" \"ammo_eagleclip\"\n\"origin\" \"0 -100 16\"\n");
        auto game = cook(room, gearbox.c_str());
        check(game->ok, "the room of the 5.56 rounds cooks");
        if (!game->ok)
            return;
        Game &g = *game;
        int box = -1;
        for (int i = 0; i < g.actors.count; ++i)
            box = g.actors.states[i].kind == static_cast<std::uint8_t>(ActorKind::Item) &&
                          g.actors.states[i].item == static_cast<std::uint8_t>(ItemKind::Ammo556)
                      ? i
                      : box;
        check(box >= 0 && std::string(g.view.modelRefs[g.actors.states[box].model].name) == "w_saw_clip",
              "a box of 5.56 rounds lying about, as w_saw_clip");
        if (box < 0)
            return;
        g.player.origin[0] = fxFromInt(200);
        g.player.origin[2] = fxFromInt(36);
        g.player.health = 100;
        Arsenal ars{};
        g.player.arsenal = &ars;
        for (int t = 0; t < 3; ++t)
            monstersTick(g.logic, g.player, 33);
        g.drain();
        g.player.origin[0] = 0;
        for (int t = 0; t < 3; ++t)
            monstersTick(g.logic, g.player, 33);
        g.drain();
        check(ars.of[kOf556] == 50 && !g.actors.states[box].active && g.times(CommonSound::AmmoPickup) == 1 &&
                  g.times(CommonSound::GunPickup) == 0,
              "... walked over, 50 rounds, heard as ammunition");
        std::uint32_t got = 0;
        const auto rounds = static_cast<std::uint8_t>(ItemKind::Ammo556);
        ars.of[kOf556] = 170;
        check(hldata::detail::itemTake(g.player, rounds, got) && ars.of[kOf556] == 200,
              "... another tops them up to 200");
        check(!hldata::detail::itemTake(g.player, rounds, got) && ars.of[kOf556] == 200, "... with 200, none taken");
        // (The sniper rifle's rounds and the Desert Eagle's clip are heard
        // as ammunition too: the game's 9mmclip1, not a gun's.)
        for (const int y : {100, -100})
        {
            g.player.origin[1] = fxFromInt(y);
            for (int t = 0; t < 3; ++t)
                monstersTick(g.logic, g.player, 33);
            g.drain();
        }
        check(ars.of[kOf762] == 5 && g.player.inv.ammo357 == 7 && g.times(CommonSound::AmmoPickup) == 3 &&
                  g.times(CommonSound::GunPickup) == 0,
              "7.62 rounds and an Eagle clip walked over: heard as ammunition");
    }

    /// The barnacle grapple: taken up, it is in hand. Held, its tongue goes
    /// a third of a second on, and flies to the wall: a wall made to be
    /// held pulls the player to it, weightless, until it is let go; any
    /// other wall lets it go. A zombie it holds pulls the player to it and
    /// is bitten; a headcrab is pulled in.
    void testOpForGrapple(const char *valve)
    {
        const std::string gearbox = std::string(valve) + "/../gearbox";
        if (!std::ifstream(gearbox + "/liblist.gam"))
        {
            std::printf("test_round39: no gearbox beside the game, its barnacle grapple was not cooked\n");
            return;
        }
        const fx forward[3] = {kFxOne, 0, 0}, right[3] = {0, -kFxOne, 0}, up[3] = {0, 0, kFxOne};
        const fx side[3] = {0, kFxOne, 0}, sideRight[3] = {kFxOne, 0, 0};
        auto tongueOut = [](const Game &g)
        {
            for (const Effect &effect : g.actors.effects)
                if (effect.kind == kEffectTongue && effect.leftMs > 0)
                    return true;
            return false;
        };
        // A room of walls made to be held.
        {
            BoxRoom room;
            room.mins[0] = -512;
            room.maxs[0] = 512;
            room.maxs[2] = 256;
            room.textureName = "xeno_grapple";
            room.extraEntities = entity("\"classname\" \"weapon_grapple\"\n\"origin\" \"-60 60 16\"\n");
            auto game = cook(room, gearbox.c_str());
            check(game->ok, "the room of the barnacle grapple cooks");
            if (!game->ok)
                return;
            Game &g = *game;
            int lying = -1;
            for (int i = 0; i < g.actors.count; ++i)
                lying = g.actors.states[i].kind == static_cast<std::uint8_t>(ActorKind::Item) &&
                                (g.actors.states[i].item & 0xFF) == static_cast<std::uint32_t>(ItemKind::Grapple)
                            ? i
                            : lying;
            check(lying >= 0 && std::string(g.view.modelRefs[g.actors.states[lying].model].name) == "w_bgrap",
                  "a barnacle grapple lying about, as w_bgrap");
            check(g.view.commonSounds != nullptr &&
                      g.view.commonSounds[static_cast<int>(CommonSound::GrappleFire)].rate != 0 &&
                      g.view.commonSounds[static_cast<int>(CommonSound::BarnacleChew3)].rate != 0 &&
                      g.view.spriteCount > static_cast<std::uint32_t>(CommonSprite::Tongue),
                  "... its map keeps its sounds, and the tongue's picture");
            g.player.origin[0] = fxFromInt(-300);
            g.player.origin[2] = fxFromInt(100);
            g.player.health = 100;
            Arsenal ars{};
            g.player.arsenal = &ars;
            std::uint32_t got = 0;
            check(hldata::detail::itemTake(g.player, static_cast<std::uint8_t>(ItemKind::Grapple), got) &&
                      hasWeapon(g.player, kWeaponGrapple) && g.player.inv.current == kWeaponGrapple,
                  "... taken, it is in hand");
            WeaponState weapon;
            auto step = [&](bool attack, bool second = false)
            {
                const fx eye[3] = {g.player.origin[0], g.player.origin[1], g.player.origin[2] + fxFromInt(28)};
                const std::uint32_t did =
                    weaponsTick(g.logic, g.player, weapon, eye, forward, right, up, attack, false, 33, second);
                g.frame();
                return did;
            };
            std::uint32_t did = step(true);
            check(g.times(CommonSound::GrappleFire) == 1 && g.times(CommonSound::GrapplePull) == 0,
                  "... held, it coughs its tongue up");
            int shotAt = -1;
            for (int t = 1; t < 20 && shotAt < 0; ++t)
            {
                did = step(true);
                shotAt = (did & kWeaponFired) ? t : -1;
            }
            check(shotAt * 33 >= 330 && shotAt * 33 <= 400 && g.times(CommonSound::GrapplePull) == 1 && tongueOut(g),
                  "... and a third of a second on, out it goes");
            int stuckAt = -1;
            for (int t = 0; t < 40 && stuckAt < 0; ++t)
            {
                step(true);
                stuckAt = g.times(CommonSound::GrappleImpact) == 1 ? t : -1;
            }
            // (About 800 units at up to 1,600 a second.)
            check(stuckAt >= 12 && stuckAt <= 20 && tongueOut(g), "... it flies to the wall, and holds on to it");
            const fx before = g.player.origin[0];
            const fx startZ = g.player.origin[2];
            for (int t = 0; t < 30; ++t)
                step(true);
            check(g.player.origin[0] - before > fxFromInt(300) && g.player.origin[2] >= startZ - fxFromInt(4) &&
                      g.player.velocity[0] <= fxFromInt(450) && g.player.velocity[0] > fxFromInt(400),
                  "... pulling the player to it at 450, weightless");
            for (int t = 0; t < 60; ++t)
                step(true);
            check(g.player.origin[0] > fxFromInt(470), "... up to the wall, where they hang");
            const fx hung = g.player.origin[2];
            step(false);
            for (int t = 0; t < 5; ++t)
                step(false);
            check(g.times(CommonSound::GrappleRelease) == 1 && !tongueOut(g) && g.player.origin[2] < hung &&
                      weapon.cooldownMs > 0,
                  "... let go, it is heard, the tongue is in, and they fall");
        }
        // A plain wall it cannot hold; a zombie it can, and bites; a
        // headcrab, which it pulls in.
        {
            BoxRoom room;
            room.mins[0] = -512;
            room.maxs[0] = 512;
            room.maxs[2] = 192;
            room.extraEntities =
                entity("\"classname\" \"monster_zombie\"\n\"angles\" \"0 180 0\"\n\"origin\" \"200 0 0\"\n") +
                entity("\"classname\" \"monster_headcrab\"\n\"angles\" \"0 0 0\"\n\"origin\" \"-300 -100 0\"\n");
            auto game = cook(room, gearbox.c_str());
            check(game->ok, "the room of the zombie and the grapple cooks");
            if (!game->ok)
                return;
            Game &g = *game;
            int zed = -1, crab = -1;
            for (int i = 0; i < g.actors.count; ++i)
            {
                zed = g.actors.states[i].kind == static_cast<std::uint8_t>(ActorKind::Zombie) ? i : zed;
                crab = g.actors.states[i].kind == static_cast<std::uint8_t>(ActorKind::Headcrab) ? i : crab;
            }
            check(zed >= 0 && crab >= 0, "... a zombie and a headcrab in it");
            if (zed < 0 || crab < 0)
                return;
            g.player.origin[0] = fxFromInt(-300);
            g.player.origin[2] = fxFromInt(36);
            g.player.health = 100;
            Cheats unseen;
            unseen.notarget = true;
            g.player.cheats = &unseen;
            Arsenal ars{};
            g.player.arsenal = &ars;
            std::uint32_t got = 0;
            hldata::detail::itemTake(g.player, static_cast<std::uint8_t>(ItemKind::Grapple), got);
            WeaponState weapon;
            auto step = [&](const fx *ahead, const fx *toRight, bool attack)
            {
                const fx eye[3] = {g.player.origin[0], g.player.origin[1], g.player.origin[2] + fxFromInt(28)};
                weaponsTick(g.logic, g.player, weapon, eye, ahead, toRight, up, attack, false, 33);
                g.frame();
            };
            // The wall to the north: let go.
            for (int t = 0; t < 40 && g.times(CommonSound::GrappleRelease) == 0; ++t)
                step(side, sideRight, true);
            check(g.times(CommonSound::GrappleRelease) == 1 && g.times(CommonSound::GrappleImpact) == 0 &&
                      weapon.loading == 0 && !tongueOut(g),
                  "a wall not made to be held: it is let go");
            for (int t = 0; t < 40; ++t)
                step(side, sideRight, false);
            // The zombie: the player pulled to it, and it bitten.
            const int health = g.actors.states[zed].health;
            int stuck = -1;
            for (int t = 0; t < 120; ++t)
            {
                step(forward, right, true);
                stuck = stuck < 0 && g.times(CommonSound::GrappleImpact) == 1 ? t : stuck;
            }
            const int chews = g.times(CommonSound::BarnacleChew) + g.times(CommonSound::BarnacleChew2) +
                              g.times(CommonSound::BarnacleChew3);
            check(stuck >= 0 && weapon.swingMiss == 2 && g.player.origin[0] > fxFromInt(100) && chews >= 2 &&
                      (g.actors.states[zed].health < health || !g.actors.states[zed].active),
                  "a zombie: the player is pulled to it, and it is bitten");
            for (int t = 0; t < 40; ++t)
                step(forward, right, false);
            // The headcrab, behind: pulled in.
            g.player.origin[0] = fxFromInt(100);
            g.player.origin[1] = fxFromInt(-100);
            g.player.origin[2] = fxFromInt(36);
            g.player.velocity[0] = g.player.velocity[1] = g.player.velocity[2] = 0;
            const fx crabWas = g.actors.states[crab].pos[0];
            // (Down at it, from the eyes: it is a hand high.)
            fx crabAt[3];
            hldata::opfor::grapple::centreOf(g.actors.states[crab], crabAt);
            const double dx = (crabAt[0] - g.player.origin[0]) / 4096.0, dy = (crabAt[1] - g.player.origin[1]) / 4096.0,
                         dz = (crabAt[2] - g.player.origin[2]) / 4096.0 - 28 + 8;
            const double length = std::sqrt(dx * dx + dy * dy + dz * dz);
            const fx behind[3] = {static_cast<fx>(dx / length * 4096), static_cast<fx>(dy / length * 4096),
                                  static_cast<fx>(dz / length * 4096)};
            const fx behindRight[3] = {0, kFxOne, 0};
            for (int t = 0; t < 40 && weapon.swingMiss != 1; ++t)
                step(behind, behindRight, true);
            check(weapon.swingMiss == 1, "a headcrab is held, as a small thing");
            for (int t = 0; t < 10; ++t)
                step(behind, behindRight, true);
            check(!g.actors.states[crab].active || g.actors.states[crab].pos[0] - crabWas > fxFromInt(40),
                  "... and pulled in");
        }
        // (Boot Camp's recruits and drill sergeant are on none of its lists.)
        check(opfor::grapple::sizeOf(static_cast<std::uint8_t>(ActorKind::Recruit)) == opfor::grapple::kNone &&
                  opfor::grapple::sizeOf(static_cast<std::uint8_t>(ActorKind::DrillSergeant)) == opfor::grapple::kNone &&
                  opfor::grapple::sizeOf(static_cast<std::uint8_t>(ActorKind::GruntAlly)) == opfor::grapple::kMedium,
              "the grapple holds no recruit and no drill sergeant, as the game's");
    }

    /// The displacer's other fire: from Earth to the map's Xen target,
    /// where the world pulls at 0.6, a ball left behind that goes off; a
    /// trigger_xen_return takes them back to the Earth target nearest where
    /// they left, the world pulling as before.
    void testOpForXen(const char *valve)
    {
        const std::string gearbox = std::string(valve) + "/../gearbox";
        if (!std::ifstream(gearbox + "/liblist.gam"))
        {
            std::printf("test_round39: no gearbox beside the game, its Xen targets were not cooked\n");
            return;
        }
        BoxRoom room;
        room.mins[0] = -512;
        room.maxs[0] = 512;
        room.mins[1] = -256;
        room.maxs[1] = 256;
        room.maxs[2] = 192;
        room.extraEntities =
            entity("\"classname\" \"info_displacer_xen_target\"\n\"angle\" \"90\"\n\"origin\" \"300 150 0\"\n") +
            entity("\"classname\" \"info_displacer_earth_target\"\n\"angle\" \"180\"\n\"origin\" \"-300 150 0\"\n") +
            entity("\"classname\" \"info_displacer_earth_target\"\n\"angle\" \"0\"\n\"origin\" \"-300 -150 0\"\n");
        BrushBox back;
        back.className = "trigger_xen_return";
        back.mins[0] = 400, back.mins[1] = -50, back.mins[2] = 0;
        back.maxs[0] = 500, back.maxs[1] = 50, back.maxs[2] = 100;
        room.brushes.push_back(back);
        auto game = cook(room, gearbox.c_str());
        check(game->ok, "the room of the Xen targets cooks");
        if (!game->ok)
            return;
        Game &g = *game;
        int xen = 0, earth = 0;
        for (std::uint32_t e = 0; e < g.view.entityCount; ++e)
        {
            xen += g.view.entities[e].classId == static_cast<std::uint16_t>(EntityClass::DisplacerXenTarget);
            earth += g.view.entities[e].classId == static_cast<std::uint16_t>(EntityClass::DisplacerEarthTarget);
        }
        const int way = g.recordOfKind(LogicKind::XenReturn);
        check(xen == 1 && earth == 2 && way >= 0, "its Xen target, its two Earth targets and its way back are cooked");
        if (way < 0 || g.logic.globals == nullptr)
            return;
        Arsenal ars{};
        g.player.arsenal = &ars;
        giveWeapon(g.player, kWeaponDisplacer);
        g.player.inv.current = kWeaponDisplacer;
        ars.uranium = 100;
        g.player.health = 100;
        g.player.origin[0] = fxFromInt(-250);
        g.player.origin[1] = fxFromInt(-120);
        g.player.origin[2] = fxFromInt(36);
        const fx eye[3] = {g.player.origin[0], g.player.origin[1], g.player.origin[2] + fxFromInt(28)};
        const fx forward[3] = {kFxOne, 0, 0}, right[3] = {0, -kFxOne, 0}, up[3] = {0, 0, kFxOne};
        WeaponState weapon;
        bool left = false;
        for (int t = 0; t < 40 && !left; ++t)
        {
            weaponsTick(g.logic, g.player, weapon, eye, forward, right, up, false, false, 33, t == 0);
            g.drain();
            left = g.player.origin[0] != fxFromInt(-250);
        }
        bool ball = false;
        for (const Projectile &shot : g.actors.shots)
            ball = ball || (shot.active && shot.kind == kShotDisplacer && shot.pos[0] == fxFromInt(-250));
        check(left && g.player.origin[0] == fxFromInt(300) && g.player.origin[1] == fxFromInt(150) &&
                  g.player.origin[2] == fxFromInt(37) && g.logic.faceSet && g.logic.faceYaw == 0x4000,
              "the other trigger takes the player to the Xen target, facing as it does");
        check(ars.uranium == 40 && g.player.gravityPercent.value == 60 && opfor::displacer::inXen(g.logic) &&
                  ball && g.times(CommonSound::DisplacerSelf) == 1,
              "... for 60 uranium, the world pulling at 0.6, a ball left where they were");
        // Into the way back: to the Earth target nearest where they left.
        g.logic.faceSet = false;
        g.player.origin[0] = fxFromInt(450);
        g.player.origin[1] = 0;
        g.player.origin[2] = fxFromInt(36);
        monstersTick(g.logic, g.player, 33);
        g.drain();
        check(g.player.origin[0] == fxFromInt(-300) && g.player.origin[1] == fxFromInt(-150) &&
                  g.player.origin[2] == fxFromInt(37) && g.logic.faceSet && g.logic.faceYaw == 0,
              "a trigger_xen_return takes them to the Earth target nearest where they left");
        check(g.player.gravityPercent.value == 0 && !opfor::displacer::inXen(g.logic) &&
                  g.times(CommonSound::DisplacerSelf) == 2,
              "... on Earth again, the world pulling as it does");
    }

    void testOpForEagle(const char *valve)
    {
        const std::string gearbox = std::string(valve) + "/../gearbox";
        if (!std::ifstream(gearbox + "/liblist.gam"))
        {
            std::printf("test_round39: no gearbox beside the game, its Desert Eagle was not cooked\n");
            return;
        }
        BoxRoom room;
        room.extraEntities =
            entity("\"classname\" \"monster_zombie\"\n\"angles\" \"0 180 0\"\n\"origin\" \"60 0 0\"\n") +
            entity("\"classname\" \"weapon_eagle\"\n\"origin\" \"-60 60 16\"\n") +
            entity("\"classname\" \"monster_otis\"\n\"bodystate\" \"1\"\n\"origin\" \"-60 -60 0\"\n");
        auto game = cook(room, gearbox.c_str());
        check(game->ok, "the room of the Desert Eagle cooks");
        if (!game->ok)
            return;
        Game &g = *game;
        int zed = -1, otis = -1, lying = -1, waiting = 0;
        for (int i = 0; i < g.actors.count; ++i)
        {
            const ActorState &a = g.actors.states[i];
            zed = a.kind == static_cast<std::uint8_t>(ActorKind::Zombie) ? i : zed;
            otis = a.kind == static_cast<std::uint8_t>(ActorKind::Otis) ? i : otis;
            const bool eagle = a.kind == static_cast<std::uint8_t>(ActorKind::Item) &&
                               (a.item & 0xFF) == static_cast<std::uint32_t>(ItemKind::Eagle);
            lying = eagle && !(a.flags & kActorDormant) ? i : lying;
        }
        for (int i = 0; otis >= 0 && i < g.actors.count; ++i)
        {
            const ActorState &a = g.actors.states[i];
            waiting += a.kind == static_cast<std::uint8_t>(ActorKind::Item) && (a.flags & kActorDormant) &&
                       (a.item & 0xFF) == static_cast<std::uint32_t>(ItemKind::Eagle) &&
                       a.pos[0] == g.actors.states[otis].pos[0] && a.pos[1] == g.actors.states[otis].pos[1];
        }
        check(zed >= 0 && lying >= 0 && waiting == 1, "a Desert Eagle lying about, and Otis's waiting where he stands");
        if (zed < 0)
            return;
        g.player.origin[0] = fxFromInt(-100);
        g.player.origin[2] = fxFromInt(36);
        for (int i = 0; i < 3; ++i)
            monstersTick(g.logic, g.player, 33);
        Arsenal ars{};
        g.player.arsenal = &ars;
        std::uint32_t got = 0;
        check(hldata::detail::itemTake(g.player, static_cast<std::uint8_t>(ItemKind::Eagle), got) &&
                  hasWeapon(g.player, kWeaponEagle) && ars.of[kOfEagleClip] == 7 && g.player.inv.current == kWeaponEagle,
              "... taken, it is in hand, its seven in it");
        g.player.origin[0] = fxFromInt(20);
        g.player.inv.ammo357 = 6;
        const fx eye[3] = {g.player.origin[0], 0, g.player.origin[2] + fxFromInt(4)};
        const fx forward[3] = {kFxOne, 0, 0}, right[3] = {0, -kFxOne, 0}, up[3] = {0, 0, kFxOne};
        const int whole = g.actors.states[zed].health;
        WeaponState weapon;
        const std::uint32_t did = weaponsTick(g.logic, g.player, weapon, eye, forward, right, up, true, false, 33);
        check((did & kWeaponFired) && ars.of[kOfEagleClip] == 6 &&
                  whole - g.actors.states[zed].health == skillOpfor(skillLevelOf(g.logic)).plrEagle,
              "... a shot: one fewer in it, the Desert Eagle's damage");
        // Its laser: on, its dot out; off again. (Each a moment after the
        // last use of the trigger: the shot's 0.22 s, the laser's half
        // second.)
        for (int i = 0; i < 20; ++i)
            weaponsTick(g.logic, g.player, weapon, eye, forward, right, up, false, false, 33, i == 10);
        const bool on = (ars.haveOf & kArsenalOfEagleLaser) != 0 && g.logic.laser.value.on;
        for (int i = 0; i < 20; ++i)
            weaponsTick(g.logic, g.player, weapon, eye, forward, right, up, false, false, 33, i == 10);
        check(on && !(ars.haveOf & kArsenalOfEagleLaser) && !g.logic.laser.value.on,
              "... the other trigger puts its laser on, its dot showing, and off");
        // Empty: it reloads from the .357's rounds by itself.
        ars.of[kOfEagleClip] = 0;
        for (int i = 0; i < 60; ++i)
            weaponsTick(g.logic, g.player, weapon, eye, forward, right, up, false, false, 33);
        check(ars.of[kOfEagleClip] == 6 && g.player.inv.ammo357 == 0, "... empty, it takes what .357 rounds there are");
    }

    /// The M249 in a match, as the game's multiplayer: each round pushes the
    /// player up or down as well, and along x or y only while they are not
    /// already going back fast; its cones wider (6 degrees standing still,
    /// not 4).
    void testOpForM249Match(const char *valve)
    {
        const std::string gearbox = std::string(valve) + "/../gearbox";
        if (!std::ifstream(gearbox + "/liblist.gam"))
        {
            std::printf("test_round39: no gearbox beside the game, its M249 in a match was not tried\n");
            return;
        }
        BoxRoom room;
        room.mins[0] = -256;
        room.maxs[0] = 640;
        room.extraEntities = entity("\"classname\" \"monster_zombie\"\n\"angles\" \"0 180 0\"\n\"origin\" \"420 0 0\"\n");
        auto game = cook(room, gearbox.c_str());
        check(game->ok, "the room of the M249 in a match cooks");
        if (!game->ok)
            return;
        Game &g = *game;
        int zed = -1;
        for (int i = 0; i < g.actors.count; ++i)
            zed = g.actors.states[i].kind == static_cast<std::uint8_t>(ActorKind::Zombie) ? i : zed;
        check(zed >= 0, "a zombie to shoot at");
        if (zed < 0)
            return;
        g.player.origin[0] = fxFromInt(20);
        g.player.origin[1] = 0;
        g.player.origin[2] = fxFromInt(36);
        g.player.health = 100;
        for (int i = 0; i < 3; ++i)
            monstersTick(g.logic, g.player, 33);
        Arsenal ars{};
        g.player.arsenal = &ars;
        std::uint32_t got = 0;
        hldata::detail::itemTake(g.player, static_cast<std::uint8_t>(ItemKind::M249), got);
        check(hasWeapon(g.player, kWeaponM249) && g.player.inv.current == kWeaponM249, "an M249 in hand");
        const fx eye[3] = {g.player.origin[0], 0, g.player.origin[2] + fxFromInt(28)};
        const fx right[3] = {0, -kFxOne, 0};
        // One round with the velocity given, looking along `forward`.
        auto round = [&](const fx *forward, const fx *up, fx vx, fx vz, bool match) -> std::uint32_t
        {
            g.actors.shared = match;
            g.actors.states[zed].health = 100000;
            ars.of[kOfM249Clip] = 50;
            g.player.velocity[0] = vx;
            g.player.velocity[1] = 0;
            g.player.velocity[2] = vz;
            WeaponState weapon;
            weapon.seed = 7;
            const std::uint32_t did = weaponsTick(g.logic, g.player, weapon, eye, forward, right, up, true, false, 16);
            g.drain();
            return did;
        };
        // Looking 45 degrees up: alone, the fall kept; in a match, pushed
        // down by 35 sin 45 (about 24.7).
        const fx tilt = 2896; // (sin 45, Q12)
        const fx upward[3] = {tilt, 0, tilt}, upOfIt[3] = {-tilt, 0, tilt};
        round(upward, upOfIt, 0, 0, false);
        const fx aloneZ = g.player.velocity[2], aloneX = g.player.velocity[0];
        round(upward, upOfIt, 0, 0, true);
        const fx matchZ = g.player.velocity[2], matchX = g.player.velocity[0];
        char text[200];
        std::snprintf(text, sizeof(text), "a round pushes down only in a match (z %d alone, %d in a match; x %d, %d)",
                      static_cast<int>(aloneZ), static_cast<int>(matchZ), static_cast<int>(aloneX), static_cast<int>(matchX));
        check(aloneZ == 0 && matchZ == -tilt * 35 && aloneX == -tilt * 35 && matchX == -tilt * 35, text);
        // Going back at 200: alone, pushed all the same; in a match not,
        // past the 124.7 the push up sets.
        round(upward, upOfIt, -fxFromInt(200), 0, false);
        const fx aloneFast = g.player.velocity[0];
        round(upward, upOfIt, -fxFromInt(200), 0, true);
        const fx matchFast = g.player.velocity[0];
        // Level, the most speed sets it: 420; at 400 still pushed.
        const fx level[3] = {kFxOne, 0, 0}, levelUp[3] = {0, 0, kFxOne};
        round(level, levelUp, -fxFromInt(400), 0, true);
        const fx matchLevel = g.player.velocity[0];
        round(level, levelUp, -fxFromInt(430), 0, true);
        const fx matchPast = g.player.velocity[0];
        std::snprintf(text, sizeof(text),
                      "... and along the floor only while they go back slower than the push up or the most speed, and 100 "
                      "(%d %d %d %d)",
                      static_cast<int>(aloneFast), static_cast<int>(matchFast), static_cast<int>(matchLevel),
                      static_cast<int>(matchPast));
        check(aloneFast == -fxFromInt(200) - tilt * 35 && matchFast == -fxFromInt(200) &&
                  matchLevel == -fxFromInt(435) && matchPast == -fxFromInt(430),
              text);
        // The cone, standing still, at a zombie 400 off: the same draws
        // spread over 6 degrees, not 4, put fewer rounds on it.
        int aloneHits = 0, matchHits = 0;
        for (int match = 0; match < 2; ++match)
        {
            g.actors.shared = match != 0;
            WeaponState weapon;
            weapon.seed = 7;
            ars.of[kOfM249Clip] = 50;
            for (int i = 0; i < 300; ++i)
            {
                g.actors.states[zed].health = 100000;
                g.player.velocity[0] = g.player.velocity[1] = g.player.velocity[2] = 0;
                ars.of[kOfM249Clip] = 50;
                const std::uint32_t did = weaponsTick(g.logic, g.player, weapon, eye, level, right, levelUp, true, false, 70);
                if (did & kWeaponFired)
                    (match ? matchHits : aloneHits) += (did & kWeaponHit) != 0;
            }
            g.drain();
        }
        std::snprintf(text, sizeof(text), "... and its cone wider in a match (%d of 300 on the zombie alone, %d in a match)",
                      aloneHits, matchHits);
        check(aloneHits > 200 && matchHits < aloneHits - 30, text);
    }

    /// Opposing Force's M249 (weapon_m249): taken, 50 rounds in its belt;
    /// fired, a round each 67 ms or so, each pushing the player back, its
    /// belt shown running out; empty, it reloads by itself, the rounds in a
    /// second on and the gun closed once the trigger is let go. The model's
    /// two reloads and three shots each under their own name; a SAW
    /// soldier of the player's side leaves his.
    void testOpForM249(const char *valve)
    {
        const std::string gearbox = std::string(valve) + "/../gearbox";
        if (!std::ifstream(gearbox + "/liblist.gam"))
        {
            std::printf("test_round39: no gearbox beside the game, its M249 was not cooked\n");
            return;
        }
        BoxRoom room;
        room.mins[0] = -256;
        room.maxs[0] = 512;
        room.extraEntities =
            entity("\"classname\" \"monster_zombie\"\n\"angles\" \"0 180 0\"\n\"origin\" \"150 0 0\"\n") +
            entity("\"classname\" \"weapon_m249\"\n\"origin\" \"-60 60 16\"\n") +
            entity("\"classname\" \"monster_human_grunt_ally\"\n\"weapons\" \"16\"\n\"origin\" \"-60 -60 0\"\n");
        auto game = cook(room, gearbox.c_str());
        check(game->ok, "the room of the M249 cooks");
        if (!game->ok)
            return;
        Game &g = *game;
        int zed = -1, ally = -1, lying = -1, waiting = 0;
        for (int i = 0; i < g.actors.count; ++i)
        {
            const ActorState &a = g.actors.states[i];
            zed = a.kind == static_cast<std::uint8_t>(ActorKind::Zombie) ? i : zed;
            ally = a.kind == static_cast<std::uint8_t>(ActorKind::GruntAlly) ? i : ally;
            const bool saw = a.kind == static_cast<std::uint8_t>(ActorKind::Item) &&
                             (a.item & 0xFF) == static_cast<std::uint32_t>(ItemKind::M249);
            lying = saw && !(a.flags & kActorDormant) ? i : lying;
        }
        for (int i = 0; ally >= 0 && i < g.actors.count; ++i)
        {
            const ActorState &a = g.actors.states[i];
            waiting += a.kind == static_cast<std::uint8_t>(ActorKind::Item) && (a.flags & kActorDormant) &&
                       (a.item & 0xFF) == static_cast<std::uint32_t>(ItemKind::M249) &&
                       a.pos[0] == g.actors.states[ally].pos[0] && a.pos[1] == g.actors.states[ally].pos[1];
        }
        check(zed >= 0 && lying >= 0 && std::string(g.view.modelRefs[g.actors.states[lying].model].name) == "w_saw" &&
                  waiting == 1,
              "an M249 lying about, as w_saw, and the SAW soldier's waiting where he stands");
        // The held model's clips, each its own, and the case and the link
        // wherever it is held.
        {
            MdlFile mdl;
            CookedModel cooked;
            ModelCookReport report;
            std::string error;
            const bool made = mdl.load(gearbox + "/models/v_saw.mdl", error) &&
                              cookModel(mdl, {"slowidle", "@2:reload_start", "@3:reload_end", "@6:shoot1", "@7:shoot2", "@8:shoot3"},
                                        cooked, report, error);
            int named = 0;
            for (const char *name : {"slowidle", "reload_start", "reload_end", "shoot1", "shoot2", "shoot3"})
            {
                for (const ModelClip &clip : cooked.clips)
                    named += clip.name == nameHash(name);
            }
            std::vector<ModelNeed> needs(1);
            needs[0].name = "v_saw";
            addCasingNeeds(false, needs);
            int pieces = 0;
            for (const ModelNeed &need : needs)
                pieces += need.name == "saw_shell" || need.name == "saw_link" ? 1 : (need.name == "shell" ? 100 : 0);
            check(made && cooked.clips.size() == 6 && named == 6 && report.missingClips.empty() && pieces == 2,
                  "... its model's two reloads and three shots each its own; its case and link where it is held");
        }
        if (zed < 0 || lying < 0)
            return;
        g.player.origin[0] = fxFromInt(-100);
        g.player.origin[2] = fxFromInt(36);
        for (int i = 0; i < 3; ++i)
            monstersTick(g.logic, g.player, 33);
        Arsenal ars{};
        g.player.arsenal = &ars;
        std::uint32_t got = 0;
        check(hldata::detail::itemTake(g.player, static_cast<std::uint8_t>(ItemKind::M249), got) &&
                  hasWeapon(g.player, kWeaponM249) && ars.of[kOfM249Clip] == 50 && g.player.inv.current == kWeaponM249,
              "... taken, it is in hand, fifty in its belt");
        check(hldata::detail::itemTake(g.player, static_cast<std::uint8_t>(ItemKind::M249), got) &&
                  ars.of[kOfM249Clip] == 50 && ars.of[kOf556] == 50,
              "... another: fifty more carried");
        g.player.origin[0] = fxFromInt(20);
        g.player.origin[1] = 0;
        const fx eye[3] = {g.player.origin[0], 0, g.player.origin[2] + fxFromInt(4)};
        const fx forward[3] = {kFxOne, 0, 0}, right[3] = {0, -kFxOne, 0}, up[3] = {0, 0, kFxOne};
        const int whole = g.actors.states[zed].health;
        WeaponState weapon;
        for (int k = 0; k < 3; ++k)
            g.player.velocity[k] = 0;
        g.drain();
        std::uint32_t did = weaponsTick(g.logic, g.player, weapon, eye, forward, right, up, true, false, 16);
        g.drain();
        check((did & kWeaponFired) && (did & kWeaponShell) && ars.of[kOfM249Clip] == 49 &&
                  whole - g.actors.states[zed].health == skillOpfor(skillLevelOf(g.logic)).plr556Bullet &&
                  g.player.velocity[0] == -fxFromInt(35) && g.player.velocity[1] == 0 && g.player.velocity[2] == 0 &&
                  g.times(CommonSound::SawFire1) == 1,
              "... a round: one fewer, the 5.56's damage, its sound, the player pushed back along the floor");
        // A second's fire, in frames of 16 ms: about fifteen rounds.
        int shots = 1;
        for (int i = 1; i < 62; ++i)
        {
            g.player.velocity[0] = g.player.velocity[1] = 0;
            shots += (weaponsTick(g.logic, g.player, weapon, eye, forward, right, up, true, false, 16) & kWeaponFired) != 0;
        }
        check(shots >= 14 && shots <= 16 && ars.of[kOfM249Clip] == 50 - shots,
              "... held down for a second, about fifteen rounds");
        // Its belt, its last eight shown: none at none, and the gun shows
        // one fewer than are left.
        check(opfor::m249::belt(0) == 8 && opfor::m249::belt(1) == 8 && opfor::m249::belt(7) == 2 &&
                  opfor::m249::belt(8) == 0 && opfor::m249::belt(50) == 0,
              "... its belt as the game shows it");
        // Empty, the trigger let go: it reloads by itself -- the rounds in
        // a second on, the gun closed after 1.33 s.
        ars.of[kOfM249Clip] = 0;
        ars.of[kOf556] = 70;
        for (int i = 0; i < 20; ++i)
            weaponsTick(g.logic, g.player, weapon, eye, forward, right, up, false, false, 16);
        const bool started = weapon.loading == 2 && ars.of[kOfM249Clip] == 0 && weapon.pumpShells == 8;
        int in = -1, closed = -1;
        for (int i = 0; i < 200 && closed < 0; ++i)
        {
            weaponsTick(g.logic, g.player, weapon, eye, forward, right, up, false, false, 16);
            in = in < 0 && ars.of[kOfM249Clip] == 50 ? i : in;
            closed = weapon.loading == 0 ? i : closed;
        }
        check(started && in >= 0 && closed > in && ars.of[kOf556] == 20 && weapon.pumpShells == 0,
              "... empty, it reloads by itself: fifty in, twenty left, the belt full");
    }

    /// Opposing Force's sniper rifle (weapon_sniperrifle) and its rounds
    /// (ammo_762): taken, five in it; a round each two seconds, true, the
    /// 7.62's damage; its sight up and down on the other trigger; a reload
    /// takes the sight down -- from five 2.3 s, from empty the bolt worked
    /// after, the next shot 4.1 s on. A Black Ops with one leaves it.
    void testOpForSniper(const char *valve)
    {
        const std::string gearbox = std::string(valve) + "/../gearbox";
        if (!std::ifstream(gearbox + "/liblist.gam"))
        {
            std::printf("test_round39: no gearbox beside the game, its sniper rifle was not cooked\n");
            return;
        }
        BoxRoom room;
        room.mins[0] = -256;
        room.maxs[0] = 1024;
        room.extraEntities =
            entity("\"classname\" \"monster_zombie\"\n\"angles\" \"0 180 0\"\n\"origin\" \"700 0 0\"\n") +
            entity("\"classname\" \"weapon_sniperrifle\"\n\"origin\" \"-60 60 16\"\n") +
            entity("\"classname\" \"ammo_762\"\n\"origin\" \"-120 60 16\"\n") +
            entity("\"classname\" \"monster_male_assassin\"\n\"weapons\" \"8\"\n\"origin\" \"-60 -60 0\"\n");
        auto game = cook(room, gearbox.c_str());
        check(game->ok, "the room of the sniper rifle cooks");
        if (!game->ok)
            return;
        Game &g = *game;
        int zed = -1, massn = -1, lying = -1, box = -1, waiting = 0;
        for (int i = 0; i < g.actors.count; ++i)
        {
            const ActorState &a = g.actors.states[i];
            zed = a.kind == static_cast<std::uint8_t>(ActorKind::Zombie) ? i : zed;
            massn = a.kind == static_cast<std::uint8_t>(ActorKind::MaleAssassin) ? i : massn;
            const bool item = a.kind == static_cast<std::uint8_t>(ActorKind::Item) && !(a.flags & kActorDormant);
            lying = item && (a.item & 0xFF) == static_cast<std::uint32_t>(ItemKind::Sniper) ? i : lying;
            box = item && (a.item & 0xFF) == static_cast<std::uint32_t>(ItemKind::Ammo762) ? i : box;
        }
        for (int i = 0; massn >= 0 && i < g.actors.count; ++i)
        {
            const ActorState &a = g.actors.states[i];
            waiting += a.kind == static_cast<std::uint8_t>(ActorKind::Item) && (a.flags & kActorDormant) &&
                       a.pos[0] == g.actors.states[massn].pos[0] && a.pos[1] == g.actors.states[massn].pos[1]
                           ? ((a.item & 0xFF) == static_cast<std::uint32_t>(ItemKind::Sniper) ? 1 : 100)
                           : 0;
        }
        check(zed >= 0 && lying >= 0 && box >= 0 &&
                  std::string(g.view.modelRefs[g.actors.states[lying].model].name) == "w_m40a1" &&
                  std::string(g.view.modelRefs[g.actors.states[box].model].name) == "w_m40a1clip" && waiting == 1,
              "a sniper rifle and its rounds lying about, as w_m40a1 and w_m40a1clip; the Black Ops' rifle waiting where he stands");
        {
            MdlFile mdl;
            CookedModel cooked;
            ModelCookReport report;
            std::string error;
            const bool made = mdl.load(gearbox + "/models/v_m40a1.mdl", error) &&
                              cookModel(mdl, {"slowidle", "slowidle2", "fire", "firelastround", "reload1", "reload2",
                                              "reload3", "draw", "holster"},
                                        cooked, report, error);
            check(made && cooked.clips.size() == 9 && report.missingClips.empty(), "... its model's nine clips");
        }
        if (zed < 0 || lying < 0)
            return;
        g.player.origin[0] = fxFromInt(-100);
        g.player.origin[2] = fxFromInt(36);
        for (int i = 0; i < 3; ++i)
            monstersTick(g.logic, g.player, 33);
        Arsenal ars{};
        g.player.arsenal = &ars;
        std::uint32_t got = 0;
        check(hldata::detail::itemTake(g.player, static_cast<std::uint8_t>(ItemKind::Sniper), got) &&
                  hasWeapon(g.player, kWeaponSniper) && ars.of[kOfSniperClip] == 5 && g.player.inv.current == kWeaponSniper,
              "... taken, it is in hand, five in it");
        check(hldata::detail::itemTake(g.player, static_cast<std::uint8_t>(ItemKind::Sniper), got) &&
                  hldata::detail::itemTake(g.player, static_cast<std::uint8_t>(ItemKind::Ammo762), got) &&
                  hldata::detail::itemTake(g.player, static_cast<std::uint8_t>(ItemKind::Ammo762), got) &&
                  !hldata::detail::itemTake(g.player, static_cast<std::uint8_t>(ItemKind::Ammo762), got) &&
                  ars.of[kOf762] == 15,
              "... another, and its rounds: five more each, fifteen carried at most");
        g.player.origin[0] = fxFromInt(20);
        g.player.origin[1] = 0;
        const fx eye[3] = {g.player.origin[0], 0, g.player.origin[2] + fxFromInt(4)};
        const fx forward[3] = {kFxOne, 0, 0}, right[3] = {0, -kFxOne, 0}, up[3] = {0, 0, kFxOne};
        const int whole = g.actors.states[zed].health;
        WeaponState weapon;
        g.drain();
        std::uint32_t did = weaponsTick(g.logic, g.player, weapon, eye, forward, right, up, true, false, 16);
        g.drain();
        const int damage = skillOpfor(skillLevelOf(g.logic)).plr762Bullet;
        check((did & kWeaponFired) && !(did & kWeaponShell) && ars.of[kOfSniperClip] == 4 &&
                  whole <= damage && g.actors.states[zed].ai >= kAiDying && g.times(CommonSound::SniperFire) == 1 &&
                  weapon.anim != nullptr && std::string(weapon.anim) == "fire",
              "... a round, 680 units off: one fewer, the 7.62's damage (a zombie dead of it), its sound, no case");
        // Held down for three seconds: one more, two seconds after.
        int shots = 1, at = -1;
        for (int i = 1; i < 188; ++i)
        {
            if (weaponsTick(g.logic, g.player, weapon, eye, forward, right, up, true, false, 16) & kWeaponFired)
            {
                ++shots;
                at = i * 16;
            }
        }
        check(shots == 2 && at >= 1984 && at <= 2016, "... held down, the next two seconds on");
        // The sight: up, heard; down again half a second on.
        g.drain();
        weaponsTick(g.logic, g.player, weapon, eye, forward, right, up, false, false, 16, true);
        const bool upped = ars.zoomed != 0;
        for (int i = 0; i < 40; ++i)
            weaponsTick(g.logic, g.player, weapon, eye, forward, right, up, false, false, 16, i == 35);
        g.drain();
        check(upped && ars.zoomed == 0 && g.times(CommonSound::SniperZoom) == 2, "... its sight up, and down, heard each way");
        // A reload with rounds in it: the sight down, the rounds in 2.3 s on.
        for (int i = 0; i < 300; ++i)
            weaponsTick(g.logic, g.player, weapon, eye, forward, right, up, false, false, 16);
        weaponsTick(g.logic, g.player, weapon, eye, forward, right, up, false, false, 16, true);
        const int spare = ars.of[kOf762];
        const bool wasUp = ars.zoomed != 0;
        did = weaponsTick(g.logic, g.player, weapon, eye, forward, right, up, false, false, 16, false, 0, true);
        const bool down = wasUp && ars.zoomed == 0 && weapon.anim != nullptr && std::string(weapon.anim) == "reload3";
        int in = -1;
        for (int i = 0; i < 200 && in < 0; ++i)
        {
            weaponsTick(g.logic, g.player, weapon, eye, forward, right, up, false, false, 16);
            in = ars.of[kOfSniperClip] == 5 ? (i + 1) * 16 : -1;
        }
        check((did & kWeaponReload) && down && in >= 2300 && in <= 2340 && ars.of[kOf762] == spare - 2 &&
                  weapon.loading == 0,
              "... a reload: its sight down, the rounds in 2.3 s on");
        // Empty: it reloads by itself; the next shot 4.1 s on, and the bolt
        // worked only once the trigger is let go.
        for (int i = 0; i < 10; ++i)
            weaponsTick(g.logic, g.player, weapon, eye, forward, right, up, false, false, 16);
        ars.of[kOfSniperClip] = 0;
        did = weaponsTick(g.logic, g.player, weapon, eye, forward, right, up, false, false, 16);
        const bool first = (did & kWeaponReload) && weapon.anim != nullptr && std::string(weapon.anim) == "reload1";
        int next = -1;
        for (int i = 1; i < 300; ++i)
        {
            if ((weaponsTick(g.logic, g.player, weapon, eye, forward, right, up, true, false, 16) & kWeaponFired) &&
                next < 0)
                next = i * 16;
        }
        const bool held = weapon.loading == 3;
        weaponsTick(g.logic, g.player, weapon, eye, forward, right, up, false, false, 16);
        check(first && next >= 4096 && next <= 4128 && held && weapon.loading == 0 && weapon.anim != nullptr &&
                  std::string(weapon.anim) == "reload2" && ars.of[kOfSniperClip] == 4,
              "... empty, it reloads by itself: the next shot 4.1 s on, the bolt worked when the trigger is let go");
    }

    /// Opposing Force's tentacles (of4a3's): spawnflag 64 its other model;
    /// how far round each may turn ("sweeparc", halved) and what its taps
    /// sound of ("sound": dirt kept for them where no floor is dirt).
    void testOpForTentacles(const char *valve)
    {
        const std::string gearbox = std::string(valve) + "/../gearbox";
        if (!std::ifstream(gearbox + "/liblist.gam"))
        {
            std::printf("test_round39: no gearbox beside the game, its tentacles were not cooked\n");
            return;
        }
        BoxRoom room;
        room.mins[0] = -512;
        room.maxs[0] = 512;
        room.extraEntities =
            entity("\"classname\" \"monster_tentacle\"\n\"spawnflags\" \"64\"\n\"sound\" \"1\"\n"
                   "\"sweeparc\" \"360\"\n\"origin\" \"-200 0 0\"\n") +
            entity("\"classname\" \"monster_tentacle\"\n\"sound\" \"-1\"\n\"sweeparc\" \"100\"\n"
                   "\"origin\" \"200 0 0\"\n");
        auto game = cook(room, gearbox.c_str());
        check(game->ok, "the room of the tentacles cooks");
        if (!game->ok)
            return;
        Game &g = *game;
        int third = -1, second = -1;
        for (int i = 0; i < g.actors.count; ++i)
        {
            if (g.actors.states[i].kind != static_cast<std::uint8_t>(ActorKind::Tentacle))
                continue;
            (g.actors.records[i].origin[0] < 0 ? third : second) = i;
        }
        check(third >= 0 && second >= 0 &&
                  std::string(g.view.modelRefs[g.actors.states[third].model].name) == "tentacle3" &&
                  std::string(g.view.modelRefs[g.actors.states[second].model].name) == "tentacle2",
              "a tentacle with spawnflag 64 is tentacle3, the other tentacle2");
        if (third < 0 || second < 0)
            return;
        const std::uint32_t a = g.actors.records[third].item, b = g.actors.records[second].item;
        check(((a >> kTentacleArcShift) & 0xFF) == 180 && ((a >> kTentacleTapShift) & 3) == kTentacleTapDirt &&
                  ((b >> kTentacleArcShift) & 0xFF) == 50 && ((b >> kTentacleTapShift) & 3) == kTentacleTapNone,
              "... each turns as far as its sweep and taps as its sound says");
        check(g.view.commonSounds != nullptr && g.view.commonSounds[static_cast<int>(CommonSound::Dirt1)].rate != 0,
              "... and the dirt it taps on is heard, with no dirt floor about");
    }

    /// A weaponbox with Opposing Force's rounds in it (of6a5's: 100 for the
    /// M249 among Half-Life's), all of it taken, each up to what is carried.
    void testOpForWeaponbox(const char *valve)
    {
        const std::string gearbox = std::string(valve) + "/../gearbox";
        if (!std::ifstream(gearbox + "/liblist.gam"))
        {
            std::printf("test_round39: no gearbox beside the game, its weaponbox was not cooked\n");
            return;
        }
        BoxRoom room;
        room.extraEntities = entity("\"classname\" \"weaponbox\"\n\"556\" \"100\"\n\"rockets\" \"5\"\n"
                                    "\"Penguins\" \"2\"\n\"762\" \"4\"\n\"origin\" \"60 0 16\"\n");
        auto game = cook(room, gearbox.c_str());
        check(game->ok, "the room of the weaponbox cooks");
        if (!game->ok)
            return;
        Game &g = *game;
        int box = -1;
        for (int i = 0; i < g.actors.count; ++i)
            box = g.actors.states[i].kind == static_cast<std::uint8_t>(ActorKind::Item) &&
                          (g.actors.states[i].item & 0xFF) == static_cast<std::uint32_t>(ItemKind::Weaponbox)
                      ? i
                      : box;
        const char *contents = box >= 0 ? hldata::detail::weaponboxContents(g.logic, box) : nullptr;
        check(contents != nullptr && std::string(contents) == "556=100 rockets=5 penguins=2 762=4",
              "a weaponbox keeps Opposing Force's rounds with Half-Life's");
        Arsenal ars{};
        g.player.arsenal = &ars;
        ars.of[kOf556] = 150;
        std::uint32_t got = 0;
        check(contents != nullptr && hldata::detail::weaponboxTake(g.player, contents, got) && ars.of[kOf556] == 200 &&
                  ars.rockets == 5 && ars.of[kOf762] == 4 && ars.of[kOfPenguins] == 2 &&
                  hasWeapon(g.player, kWeaponPenguin),
              "... taken: the M249's rounds up to 200, the penguins as their weapon");
        // Walked over: heard as a gun is (CWeaponBox::Touch's gunpickup2).
        if (box < 0)
            return;
        Arsenal walked{};
        g.player.arsenal = &walked;
        g.player.health = 100;
        g.player.origin[0] = fxFromInt(200);
        g.player.origin[2] = fxFromInt(36);
        for (int t = 0; t < 3; ++t)
            monstersTick(g.logic, g.player, 33);
        g.drain();
        g.player.origin[0] = fxFromInt(60);
        for (int t = 0; t < 3; ++t)
            monstersTick(g.logic, g.player, 33);
        g.drain();
        check(!g.actors.states[box].active && walked.rockets == 5 && g.times(CommonSound::GunPickup) == 1 &&
                  g.times(CommonSound::AmmoPickup) == 0,
              "... walked over, taken and heard as a gun, not as ammunition");
    }

    /// Opposing Force's displacer (weapon_displacer), timed as the game's:
    /// its ball a second after the trigger, the next 2.5 s after it; put
    /// away wound up, the 20 spent all the same; its other trigger where
    /// there is nowhere to go, refused for nothing, and fired again 1.5 s
    /// after it.
    void testOpForDisplacerTimes(const char *valve)
    {
        const std::string gearbox = std::string(valve) + "/../gearbox";
        if (!std::ifstream(gearbox + "/liblist.gam"))
        {
            std::printf("test_round39: no gearbox beside the game, its displacer was not timed\n");
            return;
        }
        BoxRoom room;
        room.mins[0] = -256;
        room.maxs[0] = 512;
        auto game = cook(room, gearbox.c_str());
        check(game->ok, "the room of the displacer's times cooks");
        if (!game->ok)
            return;
        Game &g = *game;
        Arsenal ars{};
        g.player.arsenal = &ars;
        std::uint32_t got = 0;
        check(hldata::detail::itemTake(g.player, static_cast<std::uint8_t>(ItemKind::Displacer), got) &&
                  hasWeapon(g.player, kWeaponDisplacer),
              "the displacer taken");
        ars.uranium = 100;
        g.player.inv.current = kWeaponDisplacer;
        g.player.origin[0] = 0;
        g.player.origin[1] = fxFromInt(-100);
        g.player.origin[2] = fxFromInt(36);
        const fx eye[3] = {g.player.origin[0], g.player.origin[1], g.player.origin[2] + fxFromInt(28)};
        const fx forward[3] = {kFxOne, 0, 0}, right[3] = {0, -kFxOne, 0}, up[3] = {0, 0, kFxOne};
        WeaponState weapon;
        g.drain();
        // Held down: when each ball goes, from the trigger.
        int first = -1, second = -1;
        for (int i = 0; i < 300 && second < 0; ++i)
        {
            if (weaponsTick(g.logic, g.player, weapon, eye, forward, right, up, true, false, 16) & kWeaponFired)
                (first < 0 ? first : second) = i * 16;
        }
        g.drain();
        check(first >= 992 && first <= 1024 && second >= 3488 && second <= 3536 && ars.uranium == 60 &&
                  g.times(CommonSound::DisplacerFire) == 2,
              "... held down, a ball a second on and the next 2.5 s after the first trigger, 20 each");
        // Put away wound up: the 20 gone, no ball.
        for (int i = 0; i < 200; ++i)
            weaponsTick(g.logic, g.player, weapon, eye, forward, right, up, false, false, 16);
        weaponsTick(g.logic, g.player, weapon, eye, forward, right, up, true, false, 16);
        const bool wound = weapon.loading == 2;
        for (int i = 0; i < 20; ++i)
            weaponsTick(g.logic, g.player, weapon, eye, forward, right, up, false, false, 16);
        hldata::detail::itemTake(g.player, static_cast<std::uint8_t>(ItemKind::Crowbar), got);
        weaponsTick(g.logic, g.player, weapon, eye, forward, right, up, false, false, 16, false, kWeaponCrowbar);
        weaponsTick(g.logic, g.player, weapon, eye, forward, right, up, false, false, 16);
        g.drain();
        check(wound && g.player.inv.current == kWeaponCrowbar && ars.uranium == 40 &&
                  g.times(CommonSound::DisplacerFire) == 2,
              "... put away wound up for a ball: its 20 spent all the same, no ball");
        // The other trigger, nowhere to go (no Xen here): refused for
        // nothing, and the trigger again 1.5 s after it.
        ars.uranium = 60;
        g.player.inv.current = kWeaponDisplacer;
        for (int i = 0; i < 200; ++i)
            weaponsTick(g.logic, g.player, weapon, eye, forward, right, up, false, false, 16);
        weaponsTick(g.logic, g.player, weapon, eye, forward, right, up, false, false, 16, true);
        int ball = -1;
        for (int i = 1; i < 300 && ball < 0; ++i)
        {
            if (weaponsTick(g.logic, g.player, weapon, eye, forward, right, up, true, false, 16) & kWeaponFired)
                ball = i * 16;
        }
        g.drain();
        check(ball >= 2480 && ball <= 2544 && ars.uranium == 40 && g.times(CommonSound::DisplacerDeny) == 1 &&
                  g.times(CommonSound::DisplacerFire) == 3,
              "... the other trigger with nowhere to go refused, none spent; a ball after it 1.5 s + 1 s on");
    }

    /// Opposing Force's penguin (weapon_penguin): a nest of three, nine
    /// carried at most; one let go ahead each 0.3 s, heard, hunting and
    /// biting as a snark; at 15 s it goes off as a hand grenade. The last
    /// one let go, it is out of the hand.
    void testOpForPenguin(const char *valve)
    {
        const std::string gearbox = std::string(valve) + "/../gearbox";
        if (!std::ifstream(gearbox + "/liblist.gam"))
        {
            std::printf("test_round39: no gearbox beside the game, its penguin was not cooked\n");
            return;
        }
        BoxRoom room;
        room.mins[0] = -256;
        room.maxs[0] = 512;
        room.extraEntities =
            entity("\"classname\" \"monster_zombie\"\n\"angles\" \"0 180 0\"\n\"origin\" \"200 0 0\"\n") +
            entity("\"classname\" \"weapon_penguin\"\n\"origin\" \"-60 60 16\"\n");
        auto game = cook(room, gearbox.c_str());
        check(game->ok, "the room of the penguin cooks");
        if (!game->ok)
            return;
        Game &g = *game;
        int zed = -1, lying = -1;
        for (int i = 0; i < g.actors.count; ++i)
        {
            const ActorState &a = g.actors.states[i];
            zed = a.kind == static_cast<std::uint8_t>(ActorKind::Zombie) ? i : zed;
            lying = a.kind == static_cast<std::uint8_t>(ActorKind::Item) &&
                            (a.item & 0xFF) == static_cast<std::uint32_t>(ItemKind::Penguin)
                        ? i
                        : lying;
        }
        check(zed >= 0 && lying >= 0 && std::string(g.view.modelRefs[g.actors.states[lying].model].name) == "w_penguinnest",
              "a penguins' nest lying about, as w_penguinnest");
        {
            // (The hand's and the one let go: Converter's, with the clips
            // its weapon code asks for.)
            MdlFile hand, one;
            CookedModel cookedHand, cookedOne;
            ModelCookReport report;
            std::string error;
            const bool made = hand.load(gearbox + "/models/v_penguin.mdl", error) &&
                              cookModel(hand, {"idle1", "fidgetfit", "fidgetnip", "up", "throw"}, cookedHand, report, error) &&
                              report.missingClips.empty() && one.load(gearbox + "/models/w_penguin.mdl", error) &&
                              cookModel(one, {"run"}, cookedOne, report, error) && report.missingClips.empty();
            check(made && cookedHand.clips.size() == 5 && cookedOne.clips.size() == 1,
                  "... the hand's model's five clips, and the one let go's run");
        }
        if (zed < 0)
            return;
        Arsenal ars{};
        g.player.arsenal = &ars;
        std::uint32_t got = 0;
        check(hldata::detail::itemTake(g.player, static_cast<std::uint8_t>(ItemKind::Penguin), got) &&
                  hasWeapon(g.player, kWeaponPenguin) && ars.of[kOfPenguins] == 3,
              "... taken: the penguin, three of them");
        check(hldata::detail::itemTake(g.player, static_cast<std::uint8_t>(ItemKind::Penguin), got) &&
                  hldata::detail::itemTake(g.player, static_cast<std::uint8_t>(ItemKind::Penguin), got) &&
                  !hldata::detail::itemTake(g.player, static_cast<std::uint8_t>(ItemKind::Penguin), got) &&
                  ars.of[kOfPenguins] == 9,
              "... three more a nest, nine at most");
        g.player.inv.current = kWeaponPenguin;
        g.player.origin[0] = 0;
        g.player.origin[1] = fxFromInt(-100);
        g.player.origin[2] = fxFromInt(36);
        const fx eye[3] = {g.player.origin[0], g.player.origin[1], g.player.origin[2] + fxFromInt(28)};
        const fx forward[3] = {kFxOne, 0, 0}, right[3] = {0, -kFxOne, 0}, up[3] = {0, 0, kFxOne};
        WeaponState weapon;
        g.drain();
        std::uint32_t did = weaponsTick(g.logic, g.player, weapon, eye, forward, right, up, true, false, 16);
        g.drain();
        int out = -1;
        for (int n = 0; n < kMaxProjectiles; ++n)
            out = g.actors.shots[n].active && g.actors.shots[n].kind == kShotPenguin ? n : out;
        check((did & kWeaponFired) && out >= 0 && ars.of[kOfPenguins] == 8 &&
                  g.times(CommonSound::SnarkHunt2) + g.times(CommonSound::SnarkHunt3) == 1 && weapon.anim != nullptr &&
                  std::string(weapon.anim) == "throw" && g.actors.shots[out].pos[0] > fxFromInt(40),
              "... one let go ahead: one fewer, heard");
        int next = -1;
        for (int i = 1; i < 160 && next < 0; ++i)
        {
            if (weaponsTick(g.logic, g.player, weapon, eye, forward, right, up, true, false, 16) & kWeaponFired)
                next = i * 16;
        }
        check(next >= 1888 && next <= 1920 && ars.of[kOfPenguins] == 7, "... held down, the next 1.9 s on");
        {
            // Let go after a throw: another taken out 0.8 s on, while the
            // next throw still waits.
            int upAt = -1;
            bool fired = false;
            for (int i = 1; i < 80 && upAt < 0; ++i)
            {
                fired = fired || (weaponsTick(g.logic, g.player, weapon, eye, forward, right, up, false, false, 16) &
                                  kWeaponFired) != 0;
                if (weapon.anim != nullptr && std::string(weapon.anim) == "up")
                    upAt = i * 16;
            }
            const bool waits =
                (weaponsTick(g.logic, g.player, weapon, eye, forward, right, up, true, false, 16) & kWeaponFired) == 0;
            check(upAt >= 784 && upAt <= 816 && !fired && waits && ars.of[kOfPenguins] == 7,
                  "... let go, another taken out 0.8 s on, the next throw still to wait");
        }
        // The first, on its own: it goes for the zombie, and in 15 s it goes
        // off as a hand grenade.
        for (int n = 0; n < kMaxProjectiles; ++n)
        {
            if (n != out && g.actors.shots[n].kind == kShotPenguin)
                g.actors.shots[n].active = false;
        }
        g.player.origin[0] = fxFromInt(-200);
        const int whole = g.actors.states[zed].health;
        bool bitten = false;
        int gone = -1;
        g.drain();
        for (int i = 0; i < 1000 && gone < 0; ++i)
        {
            monstersTick(g.logic, g.player, 16);
            bitten = bitten || g.actors.states[zed].health < whole || g.actors.states[zed].ai >= kAiDying;
            if (!g.actors.shots[out].active || g.actors.shots[out].kind != kShotPenguin)
                gone = i * 16;
        }
        g.drain();
        check(bitten, "... it goes for the zombie, and bites");
        check(gone >= 14800 && gone <= 15100 && g.times(CommonSound::Explode) >= 1,
              "... and 15 s on goes off as a hand grenade");
        // The last one let go: nothing in hand.
        ars.of[kOfPenguins] = 1;
        weapon = WeaponState();
        weaponsTick(g.logic, g.player, weapon, eye, forward, right, up, true, false, 16);
        int awayAt = -1;
        for (int i = 1; i < 80 && awayAt < 0; ++i)
        {
            if (weaponsTick(g.logic, g.player, weapon, eye, forward, right, up, false, false, 16) & kWeaponDrawn)
                awayAt = i * 16;
        }
        check(ars.of[kOfPenguins] == 0 && awayAt >= 784 && awayAt <= 832 && !hasWeapon(g.player, kWeaponPenguin) &&
                  g.player.inv.current != kWeaponPenguin,
              "... the last one let go, the hand puts it away 0.8 s on");
        // ... or, the trigger held past those 0.8 s, as soon as it is let go.
        hldata::detail::itemTake(g.player, static_cast<std::uint8_t>(ItemKind::Penguin), got);
        g.player.inv.current = kWeaponPenguin;
        ars.of[kOfPenguins] = 1;
        weapon = WeaponState();
        for (int i = 0; i < 70; ++i)
            weaponsTick(g.logic, g.player, weapon, eye, forward, right, up, true, false, 16);
        const bool held = hasWeapon(g.player, kWeaponPenguin) && ars.of[kOfPenguins] == 0;
        check(held && (weaponsTick(g.logic, g.player, weapon, eye, forward, right, up, false, false, 16) & kWeaponDrawn) != 0 &&
                  !hasWeapon(g.player, kWeaponPenguin),
              "... held past that, put away as the trigger is let go");
    }

    /// The sniper rifle's sight up (ofch2.spr, the "zoom" crosshair of its
    /// script): its quarter at the size it is shown, no line of it lost --
    /// every pixel of a line is under a texel that is one -- in its own
    /// colour, packed as a two-bit texture the console reads.
    void testOpForScope(const char *valve)
    {
        const std::string gearbox = std::string(valve) + "/../gearbox";
        SprFile spr;
        std::string error;
        if (!spr.load(gearbox + "/sprites/ofch2.spr", error) || spr.frames.empty())
        {
            std::printf("test_round39: no gearbox beside the game, its sniper rifle's sight was not made\n");
            return;
        }
        const RgbaImage sheet = spriteFrameImage(spr, 0, false);
        std::vector<std::uint8_t> texels, palette;
        const bool made = scopeQuarter(sheet, 0, 0, 256, texels, palette);
        auto set = [&](int x, int y)
        { return ((texels[static_cast<std::size_t>(y * kScopeSize + x) / 4] >> ((x % 4) * 2)) & 3) == 1; };
        int lines = 0, lost = 0, stray = 0;
        for (int y = 0; made && y < 128; ++y)
        {
            for (int x = 0; x < 128; ++x)
            {
                if (sheet.at(x, y)[3] < 128)
                    continue;
                ++lines;
                lost += !set(x * kScopeQuarter / 128, y * kScopeQuarter / 128);
            }
        }
        for (int y = 0; made && y < kScopeSize; ++y)
            for (int x = 0; x < kScopeSize; ++x)
                stray += (x >= kScopeQuarter || y >= kScopeQuarter) && set(x, y);
        CookedTexture scope;
        scope.width = scope.height = kScopeSize;
        scope.texels = texels;
        scope.palette = palette;
        const std::vector<std::uint8_t> packed = packTexture(scope, kTexturePal4, 1);
        TextureHeader header;
        std::memcpy(&header, packed.data(), sizeof(header));
        check(made && lines > 500 && lost == 0 && stray == 0 && palette.size() == 8 && palette[2] == 0 &&
                  palette[3] == 0 && textureHeaderValid(header, static_cast<std::uint32_t>(packed.size())) &&
                  header.flags == kTexturePal4 && header.texelBytes == 128 * 128 / 4,
              "the sniper rifle's sight: its quarter at its shown size, every line kept, black, a two-bit texture");
    }

    /// They Hunger's rifles' sight: its "zoom" crosshair is not square
    /// (sprites/nmxhair1.spr, 176 by 144): its quarter at its shown size, in
    /// a texture as wide as it needs.
    void testHungerScope(const char *valve)
    {
        const std::string hunger = std::string(valve) + "/../Hunger";
        if (!std::filesystem::exists(hunger))
        {
            std::printf("test_round39: no Hunger beside the game, its rifles' sight was not made\n");
            return;
        }
        // (From its paks, the highest first.)
        SprFile spr;
        std::string error;
        bool found = false;
        for (const std::filesystem::path &at : gamePaks(hunger))
        {
            PakFile pak;
            if (found || !pak.open(at, error))
                continue;
            for (const PakEntry &entry : pak.entries())
            {
                std::vector<std::uint8_t> bytes;
                std::string name = entry.name;
                for (char &c : name)
                    c = c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
                if (!found && name == "sprites/nmxhair1.spr" && pak.read(entry, bytes, error))
                    found = spr.parse(bytes, error);
            }
        }
        if (!found || spr.frames.empty())
        {
            std::printf("test_round39: They Hunger's sprites/nmxhair1.spr not found (its paks not unpacked)\n");
            return;
        }
        const RgbaImage sheet = spriteFrameImage(spr, 0, false);
        std::vector<std::uint8_t> texels, palette;
        const bool made = sheet.width == 176 && sheet.height == 144 &&
                          scopeQuarter(sheet, 0, 0, 176, 144, kThScopeAcross, kThScopeDown, kThScopeWidth,
                                       kThScopeHeight, texels, palette);
        auto set = [&](int x, int y)
        { return ((texels[static_cast<std::size_t>(y * kThScopeWidth + x) / 4] >> ((x % 4) * 2)) & 3) == 1; };
        int lines = 0, lost = 0, stray = 0;
        for (int y = 0; made && y < 72; ++y)
        {
            for (int x = 0; x < 88; ++x)
            {
                if (sheet.at(x, y)[3] < 128)
                    continue;
                ++lines;
                lost += !set(x * kThScopeAcross / 88, y * kThScopeDown / 72);
            }
        }
        for (int y = 0; made && y < kThScopeHeight; ++y)
            for (int x = 0; x < kThScopeWidth; ++x)
                stray += (x >= kThScopeAcross || y >= kThScopeDown) && set(x, y);
        check(made && lines > 100 && lost == 0 && stray == 0 && texels.size() == 128 * 64 / 4,
              "They Hunger's rifles' sight: its quarter at its shown size, every line kept, in 128 by 64");
    }

    /// The boot camp's drill sergeant (ofboot0): there as himself, in his
    /// skin, and taken through the map's opening -- each of his scripted
    /// lines said, which sends him on to his next mark: he gets as far as
    /// the bunks at the end, where the recruits are named.
    /// A body falls to the floor under it, as the game's does, and lies on
    /// it -- on a brush's top as well as the world's: ba_canal2's sitting
    /// scientist, 24 units over a func_wall floor at -112, sank 18 into it.
    void testBodyOnBrushFloor(const char *valve)
    {
        const std::string bshift = std::string(valve) + "/../bshift";
        if (!std::ifstream(bshift + "/maps/ba_canal2.bsp"))
        {
            std::printf("test_round39: no Blue Shift beside the game, ba_canal2's scientist was not tried\n");
            return;
        }
        auto game = map(bshift.c_str(), "ba_canal2");
        check(game->ok, "ba_canal2 cooks");
        int found = -1;
        for (int i = 0; game->ok && i < game->actors.count; ++i)
        {
            const ActorState &a = game->actors.states[i];
            if (a.kind == static_cast<std::uint8_t>(ActorKind::Pose) && fxToInt(a.pos[0]) == 368 &&
                fxToInt(a.pos[1]) == 2224)
                found = i;
        }
        check(found >= 0 && std::abs(game->actors.states[found].pos[2] - fxFromInt(-112)) <= kFxOne / 16,
              "ba_canal2's sitting scientist sits on the func_wall floor under him");
    }

    /// of1a4b's evacuation: its carriage door (traindr, a func_train on
    /// path_tracks) shuts as the player boards, and its last node's message
    /// (traingo) sends the player on to of1a5 four seconds later.
    void testOpForEvacuationTrain(const char *valve)
    {
        const std::string gearbox = std::string(valve) + "/../gearbox";
        if (!std::ifstream(gearbox + "/maps/of1a4b.bsp"))
        {
            std::printf("test_round39: no of1a4b beside the game, its evacuation train was not tried\n");
            return;
        }
        auto game = map(gearbox.c_str(), "of1a4b");
        check(game->ok, "of1a4b cooks");
        if (!game->ok)
            return;
        Game &g = *game;
        const int door = named(g, "traindr", LogicKind::Train);
        const int change = named(g, "of1a4bto5", LogicKind::ChangeLevel);
        check(door >= 0 && change >= 0 && g.view.logic[door].firstAux != kNoCorner,
              "of1a4b's carriage door is a train with its first node, and its way out a level change");
        if (door < 0 || change < 0)
            return;
        for (int t = 0; t < 30 * 2; ++t)
            logicTick(g.logic, g.player, 33);
        check(g.logic.pendingChange < 0, "... which waits for the player to board");
        use(g, door);
        int frame = 0;
        for (; frame < 30 * 30 && g.logic.pendingChange < 0; ++frame)
            logicTick(g.logic, g.player, 33);
        std::printf("test_round39: of1a4b's evacuation train leaves for of1a5 %d s after its door is shut\n",
                    frame / 30);
        check(g.logic.pendingChange == change, "... then its door shuts and the map changes to of1a5");
    }

    void testOpForDrillSergeant(const char *valve)
    {
        const std::string gearbox = std::string(valve) + "/../gearbox";
        if (!std::ifstream(gearbox + "/maps/ofboot0.bsp"))
        {
            std::printf("test_round39: no ofboot0 beside the game, its drill sergeant was not tried\n");
            return;
        }
        auto game = map(gearbox.c_str(), "ofboot0");
        check(game->ok, "ofboot0 cooks");
        if (!game->ok)
            return;
        Game &g = *game;
        const std::uint32_t hash = nameHash("the_drill_sergeant");
        int at = -1;
        for (int i = 0; i < g.actors.count; ++i)
        {
            const std::uint16_t id = g.actors.states[i].name;
            if (id != 0 && id < g.view.nameCount && g.view.nameHashes[id] == hash)
                at = i;
        }
        check(at >= 0, "ofboot0's drill sergeant is there");
        if (at < 0)
            return;
        const ActorState &me = g.actors.states[at];
        const AiKind *kind = aiKindOf(me.kind);
        check(me.kind == static_cast<std::uint8_t>(ActorKind::DrillSergeant) && kind != nullptr &&
                  std::string(g.view.modelRefs[me.model].name) == "drill" && me.skin == 1 &&
                  (me.item & kPersonPreDisaster) != 0,
              "... as himself, in the map's skin, one who will not follow");
        // His marks: the end of the room (speech_1), back (speech_2), and
        // at the bunks after his sixth line (speech_7).
        const fx marks[3][2] = {{fxFromInt(-448), fxFromInt(-664)},
                                {fxFromInt(-448), fxFromInt(-1152)},
                                {fxFromInt(-369), fxFromInt(-704)}};
        int reached = 0, frame = 0;
        for (; frame < 30 * 150 && reached < 3; ++frame)
        {
            logicTick(g.logic, g.player, 33);
            monstersTick(g.logic, g.player, 33);
            if (std::abs(me.pos[0] - marks[reached][0]) < fxFromInt(16) &&
                std::abs(me.pos[1] - marks[reached][1]) < fxFromInt(16))
                ++reached;
        }
        std::printf("test_round39: ofboot0's drill sergeant reached %d of his 3 marks in %d s\n", reached, frame / 30);
        check(reached == 3, "... and is taken from mark to mark by his scripted lines");
    }

    /// ofboot0's recruits: seven, each himself in the map's skin; told to
    /// at once, they all say "Yes sir" together; and one killed, with no
    /// clip to die by, is dead all the same.
    void testOpForRecruits(const char *valve)
    {
        const std::string gearbox = std::string(valve) + "/../gearbox";
        if (!std::ifstream(gearbox + "/maps/ofboot0.bsp"))
        {
            std::printf("test_round39: no ofboot0 beside the game, its recruits were not tried\n");
            return;
        }
        auto game = map(gearbox.c_str(), "ofboot0");
        check(game->ok, "ofboot0 cooks with its recruits");
        if (!game->ok)
            return;
        Game &g = *game;
        int recruits[7];
        bool all = true;
        for (int n = 0; n < 7; ++n)
        {
            const std::uint32_t hash = nameHash(("recruit_" + std::to_string(n + 1)).c_str());
            recruits[n] = -1;
            for (int i = 0; i < g.actors.count; ++i)
            {
                const std::uint16_t id = g.actors.states[i].name;
                if (id != 0 && id < g.view.nameCount && g.view.nameHashes[id] == hash)
                    recruits[n] = i;
            }
            all = all && recruits[n] >= 0;
        }
        check(all, "ofboot0's seven recruits are there");
        if (!all)
            return;
        auto skin = [&](int n) { return g.actors.states[recruits[n]].skin; };
        bool selves = true;
        for (int n = 0; n < 7; ++n)
            selves = selves && g.actors.states[recruits[n]].kind == static_cast<std::uint8_t>(ActorKind::Recruit) &&
                     aiKindOf(g.actors.states[recruits[n]].kind) != nullptr &&
                     std::string(g.view.modelRefs[g.actors.states[recruits[n]].model].name) == "recruit";
        check(selves && skin(0) == 0 && skin(1) == 1 && skin(4) == 2 && skin(6) == 1,
              "... each as himself, in the map's skin");
        // (recruits_response_1_mm, sixteen seconds in: each says his line.)
        bool spoke[7] = {};
        for (int frame = 0; frame < 30 * 25; ++frame)
        {
            logicTick(g.logic, g.player, 33);
            monstersTick(g.logic, g.player, 33);
            for (std::size_t i = 0; i < g.heard.count; ++i)
                for (int n = 0; n < 7; ++n)
                    spoke[n] = spoke[n] || ((g.heard.events[i].flags & kSoundSentence) &&
                                            g.heard.events[i].tag == (kSoundTagActor | recruits[n]));
            g.drain();
        }
        int spoken = 0;
        for (bool s : spoke)
            spoken += s ? 1 : 0;
        std::printf("test_round39: %d of ofboot0's recruits answered\n", spoken);
        check(spoken == 7, "... and all of them answer the drill sergeant");
        // (They are held in their idle scenes, which may not be broken off:
        // shot, they die when the scene is over, as the game's do. One of
        // his own in a room, then.)
        BoxRoom room;
        room.extraEntities = entity("\"classname\" \"monster_recruit\"\n\"origin\" \"0 0 0\"\n");
        auto alone = cook(room, gearbox.c_str());
        check(alone->ok, "a room with a recruit cooks");
        if (!alone->ok)
            return;
        Game &r = *alone;
        int at = -1;
        for (int i = 0; i < r.actors.count; ++i)
            at = r.actors.states[i].kind == static_cast<std::uint8_t>(ActorKind::Recruit) ? i : at;
        check(at >= 0, "... and he is there");
        if (at < 0)
            return;
        r.player.origin[0] = fxFromInt(-3000);
        for (int frame = 0; frame < 30; ++frame)
            monstersTick(r.logic, r.player, 33);
        // (Enough to kill him, not to tear him apart.)
        monsterHurt(r.logic, at, 40, false, kHitBody, kDmgBullet, kAiPlayer, nullptr);
        // (He dies when his idle, going round, is caught at its end: a while,
        // by chance, as in the game -- testOpForRecruitDeath.)
        for (int frame = 0; frame < 30 * 300 && r.actors.states[at].ai != kAiDead; ++frame)
        {
            logicTick(r.logic, r.player, 33);
            monstersTick(r.logic, r.player, 33);
            r.drain();
        }
        const ActorState &dead = r.actors.states[at];
        check(dead.active && dead.ai == kAiDead, "one killed is dead, with no clip of it");
    }

    /// A soldier of the player's side who comes down a rope when told
    /// (monster_grunt_ally_repel), and the engineer's and the black ops
    /// assassin's ropes (monster_torch_ally_repel, monster_assassin_repel,
    /// of6a3's): kept, not there until then; told, he comes down -- with
    /// Opposing Force's family alone to give him his rope, the soldiers'
    /// not there.
    /// The gun kept for actor `k` to drop when he dies (a dormant item where
    /// he first stood, as HlGrunt.hpp finds it), or -1.
    int keptGun(const Game &g, int k)
    {
        const ActorRecord &mine = g.actors.records[k];
        for (int i = 0; i < g.actors.count; ++i)
        {
            const ActorRecord &record = g.actors.records[i];
            if (record.kind == static_cast<std::uint8_t>(ActorKind::Item) && (record.flags & kActorDormant) &&
                record.origin[0] == mine.origin[0] && record.origin[1] == mine.origin[1] &&
                record.origin[2] == mine.origin[2] && record.item != static_cast<std::uint32_t>(ItemKind::ArGrenades))
                return static_cast<int>(record.item & 0xFF);
        }
        return -1;
    }

    void testOpForRepel(const char *valve)
    {
        // (A rope whose soldier is left out -- an assassin cooked from
        // Half-Life's folder, which has no model of him -- sends nobody down
        // it: not the scientist who is the first actor.)
        {
            BoxRoom room;
            room.maxs[2] = 256;
            room.extraEntities = entity("\"classname\" \"monster_scientist\"\n\"origin\" \"100 0 0\"\n") +
                                 entity("\"classname\" \"monster_assassin_repel\"\n\"targetname\" \"rope\"\n"
                                        "\"origin\" \"0 0 200\"\n\"angle\" \"90\"\n");
            auto game = cook(room, valve);
            check(game->ok, "the room of a rope with no soldier cooks");
            if (!game->ok)
                return;
            Game &g = *game;
            int rope = -1;
            for (std::uint32_t i = 0; i < g.view.logicCount; ++i)
            {
                if (g.view.logic[i].kind == static_cast<std::uint8_t>(LogicKind::Repel))
                    rope = static_cast<int>(i);
            }
            check(rope >= 0 && g.view.logic[rope].extra[0] == kRepelNobody && g.actors.count >= 1 &&
                      g.actors.records[0].kind == static_cast<std::uint8_t>(ActorKind::Scientist),
                  "a rope whose soldier is left out has nobody");
            if (rope < 0 || g.actors.count < 1)
                return;
            const fx x = g.actors.states[0].pos[0], z = g.actors.states[0].pos[2];
            logicUse(g.logic, g.player, rope, -1, kUseToggle);
            for (int t = 0; t < 30; ++t)
            {
                logicTick(g.logic, g.player, 33);
                monstersTick(g.logic, g.player, 33);
                g.drain();
            }
            check(g.actors.states[0].pos[0] == x && g.actors.states[0].pos[2] == z &&
                      (g.actors.ai == nullptr || !(g.actors.ai->held[0] & kHeldRope)),
                  "... and told, it sends nobody down: the first actor stays where he is");
        }
        // (Half-Life's soldier on a rope, monster_grunt_repel: his MP5 kept
        // for him to drop, as the plain soldier's is.)
        {
            BoxRoom room;
            room.maxs[2] = 256;
            room.extraEntities = entity("\"classname\" \"monster_grunt_repel\"\n\"targetname\" \"rope\"\n"
                                        "\"origin\" \"0 0 200\"\n\"angle\" \"90\"\n");
            auto game = cook(room, valve);
            check(game->ok, "the room of Half-Life's soldier's rope cooks");
            if (!game->ok)
                return;
            Game &g = *game;
            int k = -1;
            for (std::uint32_t i = 0; i < g.view.logicCount; ++i)
            {
                if (g.view.logic[i].kind == static_cast<std::uint8_t>(LogicKind::Repel))
                    k = static_cast<int>(g.view.logic[i].extra[0]);
            }
            check(k >= 0 && k < g.actors.count &&
                      g.actors.records[k].kind == static_cast<std::uint8_t>(ActorKind::Grunt) &&
                      keptGun(g, k) == static_cast<int>(ItemKind::Mp5),
                  "Half-Life's soldier on a rope has his MP5 kept to drop");
        }
        const std::string gearbox = std::string(valve) + "/../gearbox";
        if (!std::ifstream(gearbox + "/liblist.gam"))
        {
            std::printf("test_round39: no gearbox beside the game, its rope was not cooked\n");
            return;
        }
        struct Rope
        {
            const char *cls;
            ActorKind kind;
            ItemKind gun; ///< what he drops when he dies ("weapons" 1)
        };
        static constexpr Rope kRopes[] = {{"monster_grunt_ally_repel", ActorKind::GruntAlly, ItemKind::Mp5},
                                          {"monster_medic_ally_repel", ActorKind::MedicAlly, ItemKind::Eagle},
                                          {"monster_torch_ally_repel", ActorKind::TorchAlly, ItemKind::Eagle},
                                          {"monster_assassin_repel", ActorKind::MaleAssassin, ItemKind::Mp5}};
        for (const Rope &which : kRopes)
        {
            BoxRoom room;
            room.maxs[2] = 256;
            room.extraEntities = entity(std::string("\"classname\" \"") + which.cls +
                                        "\"\n\"targetname\" \"rope\"\n"
                                        "\"weapons\" \"1\"\n\"origin\" \"0 0 200\"\n\"angle\" \"90\"\n");
            auto game = cook(room, gearbox.c_str());
            check(game->ok, "the room of the soldier's rope cooks");
            if (!game->ok)
                return;
            Game &g = *game;
            int rope = -1;
            for (std::uint32_t i = 0; i < g.view.logicCount; ++i)
            {
                if (g.view.logic[i].kind == static_cast<std::uint8_t>(LogicKind::Repel))
                    rope = static_cast<int>(i);
            }
            check(rope >= 0, "his rope is a record");
            if (rope < 0)
                return;
            const int k = static_cast<int>(g.view.logic[rope].extra[0]);
            check(k < g.actors.count && !g.actors.states[k].active &&
                      g.actors.records[k].kind == static_cast<std::uint8_t>(which.kind),
                  "... and his place is kept for him, empty: one of his kind");
            if (k >= g.actors.count)
                return;
            check(keptGun(g, k) == static_cast<int>(which.gun), "... and the gun he drops when he dies, kept too");
            military::familyRegister(false);
            opfor::familyRegister(false);
            opfor::familyRegister(true);
            const bool own = familyHooks.repelTick != nullptr;
            g.player.origin[0] = fxFromInt(100);
            g.player.origin[1] = fxFromInt(100);
            g.player.origin[2] = fxFromInt(1036);
            logicUse(g.logic, g.player, rope, -1, kUseToggle);
            bool roping = false;
            fx highest = 0;
            for (int t = 0; t < 30 * 4; ++t)
            {
                logicTick(g.logic, g.player, 33);
                monstersTick(g.logic, g.player, 33);
                g.drain();
                roping = roping || (g.actors.ai != nullptr && (g.actors.ai->held[k] & kHeldRope));
                highest = std::max(highest, g.actors.states[k].pos[2]);
            }
            const ActorState &man = g.actors.states[k];
            check(own && man.active && roping && highest > fxFromInt(100) && man.pos[2] < fxFromInt(8),
                  "told, he comes down his rope to the floor -- the soldiers' family not there");
            military::familyRegister(true);
        }
    }
} // namespace

namespace
{
    // Opposing Force's pit worm (HlOpforBoss.hpp): in a pit under a ledge
    // the player stands on, it rises to them, swipes or blasts its beam at
    // them, is hurt only in the eye, is held down by the steam, dies only
    // when told, and sinks away; its gib shooter throws a piece of it.
    void testOpForTankAllies(const char *valve)
    {
        const std::string gearbox = std::string(valve) + "/../gearbox";
        if (!std::ifstream(gearbox + "/liblist.gam"))
        {
            std::printf("test_round39: no gearbox beside the game, its func_tank_of was not cooked\n");
            return;
        }
        // of5a1's sniper's gun, as Opposing Force has it (func_tank_of,
        // "enemytype" 2): the nearest of the player and his allies.
        BoxRoom room;
        room.mins[0] = room.mins[1] = -1024;
        room.maxs[0] = room.maxs[1] = 1024;
        room.maxs[2] = 512;
        BrushBox gun;
        gun.mins[0] = -8, gun.mins[1] = -8, gun.mins[2] = 56;
        gun.maxs[0] = 8, gun.maxs[1] = 8, gun.maxs[2] = 72;
        gun.className = "func_tank_of";
        gun.keys = "\"targetname\" \"sniper_gun\"\n\"origin\" \"0 0 64\"\n\"spawnflags\" \"1\"\n"
                   "\"enemytype\" \"2\"\n\"bullet\" \"3\"\n\"bullet_damage\" \"40\"\n\"firerate\" \"1\"\n"
                   "\"firespread\" \"0\"\n\"persistence\" \"1\"\n\"barrel\" \"32\"\n\"yawrate\" \"900\"\n"
                   "\"pitchrate\" \"900\"\n\"yawrange\" \"180\"\n\"pitchrange\" \"45\"\n"
                   "\"yawtolerance\" \"5\"\n\"pitchtolerance\" \"5\"\n";
        room.brushes.push_back(gun);
        room.extraEntities = entity("\"classname\" \"monster_human_grunt_ally\"\n\"angle\" \"180\"\n"
                                    "\"origin\" \"300 0 0\"\n");
        auto game = cook(room, gearbox.c_str());
        check(game->ok, "a room with a func_tank_of cooks");
        if (!game->ok)
            return;
        Game &g = *game;
        const int tank = g.recordOfKind(LogicKind::Tank);
        check(tank >= 0 && (g.view.logic[tank].maxs[0] & kTankAllies) != 0,
              "... its gun is a func_tank's, that goes for the player's allies");
        int ally = -1;
        for (int i = 0; i < g.actors.count; ++i)
            ally = g.actors.states[i].kind == static_cast<std::uint8_t>(ActorKind::GruntAlly) ? i : ally;
        check(ally >= 0, "... and a grunt ally stands before it");
        if (tank < 0 || ally < 0)
            return;
        Arsenal ars{};
        g.player.arsenal = &ars;
        // The ally nearer than the player: it is the one shot -- and does
        // not take it for the player's doing. (The player turned away: an
        // ally killed while he looks on turns on him, as the game's do.)
        const int allyHealth = g.actors.states[ally].health;
        int playerHurt = 0;
        for (int t = 0; t < 30 * 4; ++t)
        {
            g.player.health = 100;
            standAt(g, -800, 0);
            g.player.facingXY[0] = -kFxOne;
            g.player.facingXY[1] = 0;
            g.frame();
            playerHurt += 100 - g.player.health;
        }
        const AiMonster *m = aiOf(g.actors, ally);
        check(g.actors.states[ally].health < allyHealth || !g.actors.states[ally].active ||
                  g.actors.states[ally].ai >= kAiDying,
              "... the gun shoots the ally, the nearer");
        check(playerHurt == 0, "... and not the player, further off");
        check(m == nullptr || (m->enemy != kAiPlayer && (m->memory & kMemoryProvoked) == 0),
              "... who does not turn on the player for it");
        // With the ally gone, the player.
        g.actors.states[ally].active = false;
        int hurt = 0;
        for (int t = 0; t < 30 * 4; ++t)
        {
            g.player.health = 100;
            standAt(g, -800, 0);
            g.frame();
            hurt += 100 - g.player.health;
        }
        check(hurt >= 40, "... then the player, with nobody nearer");
    }

    void testOpForPitWorm(const char *valve)
    {
        const std::string gearbox = std::string(valve) + "/../gearbox";
        if (!std::ifstream(gearbox + "/liblist.gam"))
        {
            std::printf("test_round39: no gearbox beside the game, its pit worm was not cooked\n");
            return;
        }
        BoxRoom room;
        room.mins[0] = room.mins[1] = -1024;
        room.maxs[0] = room.maxs[1] = 1024;
        room.maxs[2] = 1600;
        BrushBox ledge;
        ledge.mins[0] = 200, ledge.mins[1] = -300, ledge.mins[2] = 500;
        ledge.maxs[0] = 900, ledge.maxs[1] = 300, ledge.maxs[2] = 520;
        room.brushes.push_back(ledge);
        auto target = [](const char *name, int z)
        {
            return entity(std::string("\"classname\" \"info_target\"\n\"targetname\" \"") + name +
                          "\"\n\"origin\" \"0 0 " + std::to_string(z) + "\"\n");
        };
        room.extraEntities =
            entity("\"classname\" \"monster_pitworm_up\"\n\"targetname\" \"worm\"\n\"angle\" \"0\"\n\"origin\" \"0 0 0\"\n") +
            target("pw_tleveldead", 100) + target("pw_tlevel1", 500) + target("pw_tlevel2", 700) +
            target("pw_tlevel3", 900) +
            entity("\"classname\" \"info_pitworm_steam_lock\"\n\"targetname\" \"steam\"\n\"origin\" \"0 0 800\"\n") +
            entity("\"classname\" \"trigger_relay\"\n\"targetname\" \"kill\"\n\"target\" \"worm\"\n"
                   "\"triggerstate\" \"2\"\n\"origin\" \"0 0 800\"\n") +
            entity("\"classname\" \"pitworm_gibshooter\"\n\"targetname\" \"gibs\"\n\"angles\" \"-45 0 0\"\n"
                   "\"m_iGibs\" \"3\"\n\"m_flVelocity\" \"200\"\n\"origin\" \"0 0 800\"\n");
        auto game = cook(room, gearbox.c_str());
        check(game->ok, "the pit of the pit worm cooks");
        if (!game->ok)
            return;
        Game &g = *game;
        int worm = -1;
        for (int i = 0; i < g.actors.count; ++i)
            worm = g.actors.states[i].kind == static_cast<std::uint8_t>(ActorKind::PitWorm) ? i : worm;
        check(worm >= 0 && std::string(g.view.modelRefs[g.actors.states[worm].model].name) == "pit_worm_up",
              "a pit worm in it, as pit_worm_up");
        if (worm < 0)
            return;
        check(g.view.commonSounds != nullptr &&
                  g.view.commonSounds[static_cast<int>(CommonSound::PitWormAlert)].rate != 0 &&
                  g.view.commonSounds[static_cast<int>(CommonSound::BeamStart8)].rate != 0 &&
                  g.view.commonSounds[static_cast<int>(CommonSound::TentacleStrike)].rate != 0,
              "... its map keeps its sounds");
        const int lock = g.recordOfKind(LogicKind::PitWormLock);
        const int kill = named(g, "kill", LogicKind::TriggerRelay);
        const int shooter = g.recordOfKind(LogicKind::Shooter);
        check(lock >= 0 && kill >= 0 && shooter >= 0 && g.view.logic[shooter].extra[0] == 1,
              "... its steam is a lock, and its shooter throws one piece");
        const ActorState &w = g.actors.states[worm];
        Arsenal ars{};
        g.player.arsenal = &ars;
        g.player.health = 100;
        // (Kept alive, where it is put, a frame on.)
        auto hold = [&](int x, int z, bool hurts = false)
        {
            if (!hurts)
                g.player.health = 100;
            standAt(g, x, 0, z);
            g.frame();
        };
        // Seen on the ledge (once its long idle is through), it cries out,
        // screams and rises to them.
        for (int t = 0; t < 30 * 15; ++t)
            hold(300, 520);
        const AiMonster *m = aiOf(g.actors, worm);
        check(m != nullptr && m->squadMember[0] >= 0 && m->squadMember[3] >= 0 && m->enemy == kAiPlayer,
              "... it finds its levels, and sees the player");
        check(g.times(CommonSound::PitWormAlert) >= 1 && w.pos[2] == fxFromInt(500 - 300),
              "... cries out, and rises to the level of their ledge");
        // Near, it swipes; its swipe lands with a shake.
        const int swipes = g.times(CommonSound::PitWormSwipe1) + g.times(CommonSound::PitWormSwipe2) +
                           g.times(CommonSound::PitWormSwipe3);
        const int lands = g.times(CommonSound::TentacleStrike) + g.times(CommonSound::TentacleStrike2);
        check(swipes >= 1 && lands >= 1, "... near, it swipes at the ledge, and it lands");
        // Far along the ledge, its eye's beam.
        for (int t = 0; t < 30 * 8 && g.times(CommonSound::BeamStart3) + g.times(CommonSound::BeamStart8) == 0; ++t)
            hold(800, 520);
        check(g.times(CommonSound::PitWormEyeblast) >= 1 &&
                  g.times(CommonSound::BeamStart3) + g.times(CommonSound::BeamStart8) == 1,
              "... far, it blasts its beam from its eye");
        bool burnt = false;
        for (int t = 0; t < 30; ++t)
        {
            const int before = g.player.health;
            hold(800, 520, true);
            burnt = burnt || g.player.health < before;
        }
        check(burnt, "... which burns them");
        // Shot in the body, nothing; in the eye, it is hurt, and flinches
        // whole again once what it had is gone.
        g.player.health = 100;
        const int whole = w.health;
        fx eyeAt[3];
        check(actorAttachment(g.actors, w, 0, eyeAt), "... its eye is where its model says");
        const fx from[3] = {fxFromInt(300), 0, fxFromInt(600)};
        auto aimAt = [&](const fx *to, fx *dir)
        {
            fx d[3] = {to[0] - from[0], to[1] - from[1], to[2] - from[2]};
            const double len = std::sqrt(static_cast<double>(d[0]) * d[0] + static_cast<double>(d[1]) * d[1] +
                                         static_cast<double>(d[2]) * d[2]);
            for (int k = 0; k < 3; ++k)
                dir[k] = static_cast<fx>(std::lround(d[k] * static_cast<double>(kFxOne) / len));
        };
        fx dir[3];
        const fx body[3] = {w.pos[0], w.pos[1], w.pos[2] + fxFromInt(60)};
        aimAt(body, dir);
        fireLine(g.logic, g.player, from, dir, 2048, 10, true);
        check(w.health == whole, "... shot in the body, it is not hurt");
        actorAttachment(g.actors, w, 0, eyeAt);
        aimAt(eyeAt, dir);
        fireLine(g.logic, g.player, from, dir, 2048, 10, true);
        check(w.health == whole - 10, "... in the eye, it is");
        actorAttachment(g.actors, w, 0, eyeAt);
        aimAt(eyeAt, dir);
        fireLine(g.logic, g.player, from, dir, 2048, 500, true);
        check(w.health == m->maxHealth && w.active, "... and all it had gone, it has it back");
        bool flinched = false;
        const ModelView *model = actorModel(g.actors, w);
        for (int t = 0; t < 6 && model != nullptr; ++t)
        {
            hold(300, 520);
            flinched = flinched || w.clip == model->findClip(nameHash("flinch1")) ||
                       w.clip == model->findClip(nameHash("flinch2"));
        }
        check(flinched, "... with a flinch");
        // High above it, it rises to its top; the steam brings it down a
        // level, and keeps it there.
        for (int t = 0; t < 30 * 12; ++t)
            hold(300, 1000);
        check(w.pos[2] == fxFromInt(900 - 350), "... it rises to its top level for them up high");
        use(g, lock);
        for (int t = 0; t < 30 * 6; ++t)
            hold(300, 1000);
        check(w.pos[2] == fxFromInt(700 - 300), "... the steam on it, it sinks to the next, and stays");
        // Told, it dies: its cry, then it sinks to the bottom and is gone.
        use(g, kill);
        for (int t = 0; t < 30 * 2; ++t)
            hold(300, 520);
        check(g.times(CommonSound::PitWormDeath) == 1 && w.active && w.pos[2] == fxFromInt(700 - 300),
              "... told to die, it cries, and waits");
        for (int t = 0; t < 30 * 16 && w.active; ++t)
            hold(300, 520);
        check(!w.active, "... then sinks away, and is gone");
        // Its gib shooter: one piece of it.
        int pieces = 0;
        use(g, shooter);
        hold(300, 520);
        for (const Gib &gib : g.actors.gibs)
            pieces += gib.active ? 1 : 0;
        check(pieces == 1, "its gib shooter throws one piece of it");
    }

    /// Opposing Force's gene worm: unseen until called up, it rises, claws
    /// at the platform through its hit triggers and spits; each eye is put
    /// out by its own laser, and with both out its middle opens, which
    /// shots tear; torn the fourth time it dies, and sends the player on.
    void testOpForGeneWorm(const char *valve)
    {
        const std::string gearbox = std::string(valve) + "/../gearbox";
        if (!std::ifstream(gearbox + "/liblist.gam"))
        {
            std::printf("test_round39: no gearbox beside the game, its gene worm was not cooked\n");
            return;
        }
        namespace gw = opforboss::geneworm;
        BoxRoom room;
        room.mins[0] = room.mins[1] = -1500;
        room.maxs[0] = room.maxs[1] = 1500;
        room.maxs[2] = 1600;
        BrushBox claw;
        claw.className = "trigger_geneworm_hit";
        claw.mins[0] = -200, claw.mins[1] = -1100, claw.mins[2] = 0;
        claw.maxs[0] = 200, claw.maxs[1] = -700, claw.maxs[2] = 200;
        claw.keys = "\"targetname\" \"GeneWormCenterSlash\"\n\"spawnflags\" \"2\"\n";
        room.brushes.push_back(claw);
        BrushBox tele;
        tele.className = "trigger_teleport";
        tele.mins[0] = 1300, tele.mins[1] = 1300, tele.mins[2] = 1400;
        tele.maxs[0] = 1400, tele.maxs[1] = 1400, tele.maxs[2] = 1500;
        tele.keys = "\"targetname\" \"GeneWormTeleport\"\n\"target\" \"tele_exit\"\n";
        room.brushes.push_back(tele);
        // (The map's two laser guns, each through its own laser.)
        for (int side = 0; side < 2; ++side)
        {
            BrushBox gun;
            gun.className = "func_tanklaser";
            gun.mins[0] = side ? 290 : -310, gun.mins[1] = -1010, gun.mins[2] = 290;
            gun.maxs[0] = side ? 310 : -290, gun.maxs[1] = -990, gun.maxs[2] = 310;
            gun.keys = std::string("\"targetname\" \"gun") + (side ? "2" : "1") + "\"\n\"laserentity\" \"" +
                       (side ? "right" : "left") + "_eye_laser\"\n\"origin\" \"" + (side ? "300" : "-300") +
                       " -1000 300\"\n\"yawrate\" \"30\"\n\"pitchrate\" \"30\"\n\"firerate\" \"5\"\n";
            room.brushes.push_back(gun);
        }
        room.extraEntities =
            entity("\"classname\" \"monster_geneworm\"\n\"targetname\" \"anthony\"\n\"angle\" \"270\"\n"
                   "\"origin\" \"0 0 400\"\n") +
            entity("\"classname\" \"trigger_relay\"\n\"targetname\" \"call\"\n\"target\" \"anthony\"\n"
                   "\"triggerstate\" \"2\"\n\"origin\" \"0 0 800\"\n") +
            entity("\"classname\" \"trigger_relay\"\n\"targetname\" \"GeneWormDead\"\n\"target\" \"nothing\"\n"
                   "\"spawnflags\" \"1\"\n\"origin\" \"0 0 800\"\n") +
            entity("\"classname\" \"info_teleport_destination\"\n\"targetname\" \"tele_exit\"\n"
                   "\"origin\" \"1000 1000 36\"\n\"angle\" \"90\"\n") +
            entity("\"classname\" \"env_laser\"\n\"targetname\" \"left_eye_laser\"\n\"damage\" \"100\"\n"
                   "\"origin\" \"-300 -1000 300\"\n") +
            entity("\"classname\" \"env_laser\"\n\"targetname\" \"right_eye_laser\"\n\"damage\" \"100\"\n"
                   "\"origin\" \"300 -1000 300\"\n");
        auto game = cook(room, gearbox.c_str());
        check(game->ok, "the gene worm's pool cooks");
        if (!game->ok)
            return;
        Game &g = *game;
        int worm = -1;
        for (int i = 0; i < g.actors.count; ++i)
            worm = g.actors.states[i].kind == static_cast<std::uint8_t>(ActorKind::GeneWorm) ? i : worm;
        check(worm >= 0 && std::string(g.view.modelRefs[g.actors.states[worm].model].name) == "geneworm",
              "a gene worm in it, as geneworm");
        if (worm < 0)
            return;
        const int hit = named(g, "GeneWormCenterSlash", LogicKind::TriggerHurt);
        const int call = named(g, "call", LogicKind::TriggerRelay);
        const int dead = named(g, "GeneWormDead", LogicKind::TriggerRelay);
        check(hit >= 0 && (g.view.logic[hit].extra[2] & kGeneWormHit) != 0 &&
                  ((g.view.logic[hit].extra[2] >> 8) & 0xFF) == static_cast<std::uint32_t>(skillOpfor(kSkillMedium).genewormDmgHit) &&
                  call >= 0 && dead >= 0,
              "... its claw's hit trigger, of the game's blow by skill");
        check(g.view.commonSounds != nullptr &&
                  g.view.commonSounds[static_cast<int>(CommonSound::GeneWormIdle1)].rate != 0 &&
                  g.view.commonSounds[static_cast<int>(CommonSound::ClawStrike3)].rate != 0,
              "... its map keeps its cries and its claws' sounds");
        // After it, the places of the shock troopers it lets through,
        // asleep.
        int places = 0;
        for (int n = 1; n <= gw::kTroopers && worm + n < g.actors.count; ++n)
        {
            const ActorState &place = g.actors.states[worm + n];
            places += place.kind == static_cast<std::uint8_t>(ActorKind::ShockTrooper) && !place.active &&
                              (g.view.actors[worm + n].flags & kActorDormant)
                          ? 1
                          : 0;
        }
        check(places == gw::kTroopers, "... after it, its troopers' places, asleep");
        const ActorState &w = g.actors.states[worm];
        const AiMonster *m = nullptr;
        Arsenal ars{};
        g.player.arsenal = &ars;
        // (Whether a portal was seen, and a trooper let through.)
        bool portal = false, through = false;
        auto hold = [&](bool hurts = false, int y = -900)
        {
            if (!hurts)
                g.player.health = 100;
            standAt(g, 0, y);
            g.frame();
            m = aiOf(g.actors, worm);
            for (const Projectile &shot : g.actors.shots)
                portal = portal || (shot.active && shot.kind == kShotGeneWormPortal);
            for (int n = 1; n <= gw::kTroopers; ++n)
                through = through || g.actors.states[worm + n].active;
        };
        auto has = [&](int bit) { return m != nullptr && (m->count1 & bit) != 0; };
        auto clipIs = [&](const char *name)
        {
            const ModelView *model = actorModel(g.actors, w);
            return model != nullptr && w.clip == model->findClip(nameHash(name));
        };
        // Not called up, it is not there: unseen, and shots go by it.
        for (int t = 0; t < 30 * 2; ++t)
            hold();
        check((w.light & kActorLightUnseen) && clipIs("entry") && !has(gw::kActivated), "... unseen, until called up");
        const fx front[3] = {0, fxFromInt(-700), fxFromInt(400)};
        const fx ahead[3] = {0, kFxOne, 0};
        int met = kMetNothing;
        fireLine(g.logic, g.player, front, ahead, 1500, 10, true, false, &met);
        check(met != kMetFlesh && met != kMetThing, "... and shots go by it");
        // Called, it rises, fading in, and sees the player.
        use(g, call);
        for (int t = 0; t < 30 * 18 && !has(gw::kEntered); ++t)
            hold();
        check(!(w.light & kActorLightUnseen) && w.cloak.value == 0 && has(gw::kEntered) && m->enemy == kAiPlayer,
              "... called up, it rises, fades in and sees the player");
        // It spits, and claws at the platform through its hit trigger,
        // which it switches off again after.
        bool spat = false, hurt = false, ownPlaces = true, spitting = false;
        int mostClouds = 0, clouds = 0, spits = 0;
        std::int32_t left[kMaxProjectiles] = {};
        for (int t = 0; t < 30 * 20; ++t)
        {
            const int before = g.player.health;
            hold(true);
            hurt = hurt || g.player.health < before;
            if (g.player.health < 50)
                g.player.health = 100;
            // (Each cloud as it is let go: a place newly taken, or taken
            // afresh -- more time left than the frame before.)
            int flying = 0;
            for (int n = 0; n < kMaxProjectiles; ++n)
            {
                const Projectile &shot = g.actors.shots[n];
                const bool cloud = shot.active && shot.kind == kShotGeneWormSpit;
                if (cloud)
                {
                    ++flying;
                    clouds += left[n] == 0 || shot.leftMs > left[n] ? 1 : 0;
                    ownPlaces = ownPlaces && n >= kShotsKept;
                }
                left[n] = cloud ? shot.leftMs : 0;
            }
            spits += has(gw::kSpitting) && !spitting ? 1 : 0;
            spitting = has(gw::kSpitting);
            spat = spat || flying > 0;
            mostClouds = std::max(mostClouds, flying);
        }
        const int claws = g.times(CommonSound::ClawStrike) + g.times(CommonSound::ClawStrike2) +
                          g.times(CommonSound::ClawStrike3);
        // (... and from as far as of6a5's platforms, more are in the air
        // at once than the six there was room for.)
        int mostFar = 0;
        for (int t = 0; t < 30 * 12; ++t)
        {
            hold(false, -1450);
            int flying = 0;
            for (int n = 0; n < kMaxProjectiles; ++n)
            {
                const Projectile &shot = g.actors.shots[n];
                if (shot.active && shot.kind == kShotGeneWormSpit)
                {
                    ++flying;
                    ownPlaces = ownPlaces && n >= kShotsKept;
                }
            }
            mostFar = std::max(mostFar, flying);
        }
        std::printf("test_round39: the gene worm spat %d times, %d clouds, at most %d in the air at once (%d from "
                    "1,450 units)\n",
                    spits, clouds, mostClouds, mostFar);
        check(spat && hurt, "... it spits at the player, and its spit hurts");
        check(spits >= 1 && clouds >= spits * 19 && mostFar >= 8 && ownPlaces,
              "... a cloud a tenth of a second for two, as the game's, each let go, all in the air at once -- in "
              "their own places");
        check(claws >= 1 && g.logic.states[hit].running, "... its claw lands through its hit trigger, which goes off after");
        // The eyes: each by its own laser alone, once it has risen.
        auto nameOf = [&](const char *text)
        {
            for (std::uint32_t n = 1; n < g.view.nameCount; ++n)
            {
                if (g.view.nameHashes[n] == nameHash(text))
                    return static_cast<std::uint16_t>(n);
            }
            return std::uint16_t{0};
        };
        const std::uint16_t leftLaser = nameOf("left_eye_laser"), rightLaser = nameOf("right_eye_laser");
        check(leftLaser != 0 && rightLaser != 0, "... the map's lasers have their names");
        // (A shot at one of its attachments from in front, as a laser.)
        auto shoot = [&](int attachment, std::uint16_t laser, int damage, bool bullet)
        {
            fx at[3];
            if (!actorAttachment(g.actors, w, attachment, at))
                return false;
            // (An eye's attachment is at its outer edge: its hit box a
            // little within.)
            if (attachment >= 2)
                at[0] = w.pos[0] + (at[0] - w.pos[0]) * 13 / 16;
            const fx from[3] = {at[0], at[1] - fxFromInt(300), at[2]};
            g.logic.laserFiring.value = laser;
            fireLine(g.logic, g.player, from, ahead, 1000, damage, bullet);
            g.logic.laserFiring.value = 0;
            return true;
        };
        // (Its eyes: attachments 3 left, 2 right; its middle 1.)
        auto settle = [&]()
        {
            // (Until it is done with what an eye's hurt sets going.)
            for (int t = 0; t < 30 * 8 && (has(gw::kGetMad) || clipIs("eyepain1") || clipIs("eyepain2") || clipIs("mad"));
                 ++t)
                hold();
        };
        auto blindBoth = [&]()
        {
            check(shoot(3, rightLaser, 100, false) && !has(gw::kLeftEyeHit) && !has(gw::kRightEyeHit),
                  "... its left eye is not put out by the right laser");
            shoot(3, leftLaser, 100, false);
            check(has(gw::kLeftEyeHit) && w.skin == 1 && has(gw::kGetMad), "... but by the left: it goes mad");
            hold();
            settle();
            shoot(2, rightLaser, 100, false);
            check(has(gw::kRightEyeHit) && w.skin == 3 && m->time3 > g.ai.now, "... the right by the right: its middle opens");
            for (int t = 0; t < 30 && w.mood != gw::kGlowOn; ++t)
                hold();
            check(clipIs("bigpain1") && w.mood == gw::kGlowOn, "... in pain, it glows");
        };
        blindBoth();
        const int whole = w.health;
        shoot(1, 0, 10, true);
        check(w.health == whole - 10, "... shot in its middle, it is hurt");
        for (int time = 1; time <= gw::kMostHits; ++time)
        {
            if (time > 1)
            {
                // (Its middle's pain, then a soldier thrown out, then it
                // sees again.)
                for (int t = 0; t < 30 * 20 && (has(gw::kLeftEyeHit) || has(gw::kRightEyeHit)); ++t)
                    hold();
                check(!has(gw::kLeftEyeHit) && !has(gw::kRightEyeHit) && w.skin == 0,
                      "... torn, in time it sees again");
                settle();
                blindBoth();
            }
            shoot(1, 0, 1000, true);
            check(has(gw::kOrificeHit) && w.health == m->maxHealth, "... torn, it has its health whole again");
        }
        check(portal && through, "... between, its middle throws out a portal, and a shock trooper comes through");
        // Its spit hurts whoever it meets, not only the player: a trooper
        // come through.
        {
            int trooper = -1;
            for (int n = 1; n <= gw::kTroopers; ++n)
            {
                const ActorState &him = g.actors.states[worm + n];
                trooper = him.active && him.ai < kAiDying && him.health > 0 ? worm + n : trooper;
            }
            bool hurtHim = false;
            if (trooper >= 0)
            {
                const ActorState &him = g.actors.states[trooper];
                const int before = him.health;
                fx mins[3], maxs[3];
                targetBox(him, mins, maxs);
                const fx at[3] = {mins[0] - fxFromInt(20), (mins[1] + maxs[1]) / 2, (mins[2] + maxs[2]) / 2};
                const fx toward[3] = {fxFromInt(1000), 0, 0};
                const Projectile *cloud = projectileAdd(g.actors, kShotGeneWormSpit, at, toward, gw::kCloudMs);
                for (int t = 0; t < 3; ++t)
                    hold();
                hurtHim = cloud != nullptr && him.health < before;
            }
            check(trooper >= 0 && hurtHim, "... and its spit hurts a monster it meets, as the player");
        }
        for (int t = 0; t < 30 && m->deadflag == 0; ++t)
            hold();
        check(m->deadflag != 0 && clipIs("death") && g.logic.states[dead].dead, "... the fourth time, it dies, and tells the map");
        bool fading = true;
        for (int n = 1; n <= gw::kTroopers; ++n)
        {
            const ActorState &trooper = g.actors.states[worm + n];
            fading = fading && (!trooper.active || corpseFadeLeft(trooper) >= 0);
        }
        bool portalLeft = false;
        for (const Projectile &shot : g.actors.shots)
            portalLeft = portalLeft || (shot.active && shot.kind == kShotGeneWormPortal);
        check(fading && !portalLeft, "... its troopers fade away, and its portals are gone");
        for (int t = 0; t < 30 * 16 && g.player.origin[0] != fxFromInt(1000); ++t)
        {
            g.player.health = 100;
            g.frame();
        }
        check(g.player.origin[0] == fxFromInt(1000) && g.player.origin[1] == fxFromInt(1000),
              "... and fifteen seconds on, it sends the player on through the map's teleport");
        for (int t = 0; t < 30 * 10 && w.active; ++t)
        {
            g.player.health = 100;
            g.frame();
        }
        check(!w.active, "... and when its death is played, it is gone");
    }

    /// Opposing Force's nuclear bomb (of6a4's): its case, its timer and its
    /// button; on, its timer counts and ticks; USEd, it goes off with its
    /// button's sound and fires its target -- and, of a wait of -1, is
    /// used no more.
    void testOpForNuclearBomb(const char *valve)
    {
        const std::string gearbox = std::string(valve) + "/../gearbox";
        if (!std::ifstream(gearbox + "/liblist.gam"))
        {
            std::printf("test_round39: no gearbox beside the game, its nuclear bomb was not cooked\n");
            return;
        }
        BoxRoom room;
        room.extraEntities =
            entity("\"classname\" \"item_nuclearbomb\"\n\"targetname\" \"nuke\"\n\"initialstate\" \"1\"\n"
                   "\"wait\" \"-1\"\n\"target\" \"blast\"\n\"origin\" \"0 0 1\"\n") +
            entity("\"classname\" \"trigger_relay\"\n\"targetname\" \"blast\"\n\"target\" \"nothing\"\n"
                   "\"spawnflags\" \"1\"\n\"origin\" \"0 0 200\"\n");
        auto game = cook(room, gearbox.c_str());
        check(game->ok, "the nuclear bomb's room cooks");
        if (!game->ok)
            return;
        Game &g = *game;
        int bomb = -1;
        for (int i = 0; i < g.actors.count; ++i)
            bomb = g.actors.states[i].kind == static_cast<std::uint8_t>(ActorKind::NuclearBomb) ? i : bomb;
        auto modelOf = [&](int i) { return std::string(g.view.modelRefs[g.actors.states[i].model].name); };
        check(bomb >= 0 && bomb + 2 < g.actors.count && modelOf(bomb) == "nuke_case" && modelOf(bomb + 1) == "nuke_timer" &&
                  modelOf(bomb + 2) == "nuke_button",
              "a nuclear bomb: its case, then its timer and its button");
        if (bomb < 0 || bomb + 2 >= g.actors.count)
            return;
        const ActorState &timer = g.actors.states[bomb + 1], &button = g.actors.states[bomb + 2];
        const int blast = named(g, "blast", LogicKind::TriggerRelay);
        check(g.view.commonSounds != nullptr && g.view.commonSounds[static_cast<int>(CommonSound::NukeTicking)].rate != 0 &&
                  g.view.commonSounds[static_cast<int>(CommonSound::NukeOn)].rate != 0,
              "... its map keeps its ticking and its button's sounds");
        // On: its timer counts through its three, and it ticks.
        bool seen[4] = {false, false, false, false};
        for (int t = 0; t < 60; ++t)
        {
            standAt(g, -64, 0);
            g.frame();
            seen[timer.skin & 3] = true;
        }
        check(seen[0] && seen[1] && seen[2] && !seen[3] && button.skin == 1 && g.times(CommonSound::NukeTicking) > 0,
              "... on, its timer counts and ticks, its button lit");
        // USE, facing it: off, its button's sound, its target fired.
        const fx eye[3] = {fxFromInt(-48), 0, fxFromInt(40)};
        const fx forward[3] = {kFxOne, 0, 0};
        const int offBefore = g.times(CommonSound::NukeOff);
        check(personUse(g.logic, g.player, eye, forward), "... USE, facing it, is its");
        g.frame();
        check(timer.skin == 3 && button.skin == 0 && g.times(CommonSound::NukeOff) == offBefore + 1 &&
                  blast >= 0 && g.logic.states[blast].dead,
              "... used, it goes off with its button's sound, and fires its target");
        for (int t = 0; t < 30; ++t)
            g.frame();
        check(timer.skin == 3, "... off, its timer stops");
        // Of a wait of -1, used again, or by name, it does nothing.
        const int onBefore = g.times(CommonSound::NukeOn);
        personUse(g.logic, g.player, eye, forward);
        g.frame();
        logicFire(g.logic, g.player, g.actors.states[bomb].name, -1, kUseToggle, 0);
        g.frame();
        check(button.skin == 0 && g.times(CommonSound::NukeOn) == onBefore, "... and once used, it is used no more");
    }

    /// Opposing Force's Black Ops apache (of6a3's): the apache, in its own
    /// model -- its path, and waiting to be switched on, as the map says.
    void testOpForBlackOpsApache(const char *valve)
    {
        const std::string gearbox = std::string(valve) + "/../gearbox";
        if (!std::ifstream(gearbox + "/liblist.gam"))
        {
            std::printf("test_round39: no gearbox beside the game, its Black Ops apache was not cooked\n");
            return;
        }
        BoxRoom room;
        room.maxs[2] = 1024;
        room.extraEntities =
            entity("\"classname\" \"monster_blkop_apache\"\n\"targetname\" \"apache\"\n\"target\" \"ap1\"\n"
                   "\"spawnflags\" \"6\"\n\"angle\" \"90\"\n\"origin\" \"0 0 600\"\n") +
            entity("\"classname\" \"path_corner\"\n\"targetname\" \"ap1\"\n\"origin\" \"200 0 600\"\n");
        auto game = cook(room, gearbox.c_str());
        check(game->ok, "the Black Ops apache's room cooks");
        if (!game->ok)
            return;
        Game &g = *game;
        int apache = -1;
        for (int i = 0; i < g.actors.count; ++i)
            apache = g.actors.states[i].kind == static_cast<std::uint8_t>(ActorKind::Apache) ? i : apache;
        check(apache >= 0 && std::string(g.view.modelRefs[g.actors.states[apache].model].name) == "blkop_apache",
              "a Black Ops apache is an apache, in its own model");
        if (apache < 0)
            return;
        check((g.view.actors[apache].flags & kActorCeiling) && g.view.actors[apache].item != 0,
              "... waiting to be switched on, its path where the map says");
        check(g.view.commonSounds != nullptr && g.view.commonSounds[static_cast<int>(CommonSound::ApacheRotor)].rate != 0,
              "... and its map keeps the apache's rotor");
    }

    /// Opposing Force's Capture the Flag triggers of a map's own
    /// (op4cp_park's points): one held by a player of its team for its wait
    /// fires its target -- not one of the other team; and one that gives its
    /// team points, used, gives them, once a wait.
    void testOpForCtfGeneric(const char *valve)
    {
        const std::string gearbox = std::string(valve) + "/../gearbox";
        if (!std::ifstream(gearbox + "/liblist.gam"))
        {
            std::printf("test_round39: no gearbox beside the game, its capture points were not cooked\n");
            return;
        }
        BoxRoom room;
        BrushBox point;
        point.className = "trigger_ctfgeneric";
        point.mins[0] = 100, point.mins[1] = -64, point.mins[2] = 0;
        point.maxs[0] = 228, point.maxs[1] = 64, point.maxs[2] = 128;
        point.keys = "\"team_no\" \"1\"\n\"triggerstate\" \"1\"\n\"trigger_delay\" \"3\"\n\"target\" \"bm_control\"\n";
        room.brushes.push_back(point);
        BrushBox score;
        score.className = "trigger_ctfgeneric";
        score.mins[0] = -400, score.mins[1] = -400, score.mins[2] = 0;
        score.maxs[0] = -300, score.maxs[1] = -300, score.maxs[2] = 64;
        score.keys = "\"targetname\" \"bmscore\"\n\"team_no\" \"1\"\n\"team_score\" \"1\"\n\"trigger_delay\" \"1\"\n";
        room.brushes.push_back(score);
        room.extraEntities = entity("\"classname\" \"trigger_relay\"\n\"targetname\" \"bm_control\"\n\"target\" \"nothing\"\n"
                                    "\"spawnflags\" \"1\"\n\"origin\" \"0 0 200\"\n");
        auto game = cook(room, gearbox.c_str());
        check(game->ok, "the capture point's room cooks");
        if (!game->ok)
            return;
        Game &g = *game;
        const int relay = named(g, "bm_control", LogicKind::TriggerRelay);
        const int scorer = named(g, "bmscore", LogicKind::CtfGeneric);
        int held = -1;
        for (std::uint32_t i = 0; i < g.view.logicCount; ++i)
            held = g.view.logic[i].kind == static_cast<std::uint8_t>(LogicKind::CtfGeneric) && g.view.logic[i].name == 0
                       ? static_cast<int>(i)
                       : held;
        check(relay >= 0 && scorer >= 0 && held >= 0 && g.view.logic[held].extra[0] == kCtfBlackMesa &&
                  g.view.logic[held].extra[2] == kUseOn && g.view.logic[held].waitMs == 3000 &&
                  g.view.logic[scorer].extra[1] == 1,
              "a capture point and its scorer cook as the map's triggers, of their team");
        if (relay < 0 || scorer < 0 || held < 0)
            return;
        // In it, of the other team: nothing.
        for (int t = 0; t < 30; ++t)
        {
            standAt(g, 160, 0);
            g.logic.ctf.value.touchTeam = kCtfOpposingForce;
            g.frame();
        }
        check(!g.logic.states[relay].dead, "... a player of the other team holds it for nothing");
        for (int t = 0; t < 30 && !g.logic.states[relay].dead; ++t)
        {
            standAt(g, 160, 0);
            g.logic.ctf.value.touchTeam = kCtfBlackMesa;
            g.frame();
        }
        check(g.logic.states[relay].dead, "... one of its own team, and it fires");
        // The scorer, used: its team's point; used again at once, nothing.
        g.logic.ctf.value.points = 0;
        use(g, scorer);
        use(g, scorer);
        check(g.logic.ctf.value.points == 1, "... its scorer used gives its team its point, once a wait");
        ticks(g, 40);
        use(g, scorer);
        check(g.logic.ctf.value.points == 2, "... and again when its wait is over");
    }

    /// Opposing Force's mortar: aiming by itself, it turns to the player
    /// and lobs a shell that comes down on them; stopped, used again it
    /// fires the way its gun points. of6a2's: its wheels, held, turn its
    /// gun a step at a time, the other way when let go of and held again.
    void testOpForMortar(const char *valve)
    {
        const std::string gearbox = std::string(valve) + "/../gearbox";
        if (!std::ifstream(gearbox + "/liblist.gam"))
        {
            std::printf("test_round39: no gearbox beside the game, its mortar was not cooked\n");
            return;
        }
        BoxRoom room;
        room.mins[0] = -1024;
        room.maxs[0] = 1024;
        room.mins[1] = -512;
        room.maxs[1] = 512;
        room.maxs[2] = 1024;
        // (Facing +x, it fires the other way: at the player to the west.)
        room.extraEntities =
            entity("\"classname\" \"op4mortar\"\n\"targetname\" \"gun\"\n\"angle\" \"0\"\n\"spawnflags\" \"33\"\n"
                   "\"mortar_velocity\" \"1400\"\n\"mindist\" \"256\"\n\"maxdist\" \"4096\"\n\"h_min\" \"-90\"\n"
                   "\"h_max\" \"90\"\n\"firedelay\" \"2\"\n\"enemytype\" \"2\"\n\"origin\" \"600 0 0\"\n");
        auto game = cook(room, gearbox.c_str());
        check(game->ok, "the mortar's room cooks");
        if (!game->ok)
            return;
        Game &g = *game;
        const int m = g.recordOfKind(LogicKind::Mortar);
        int gun = -1;
        for (int i = 0; i < g.actors.count; ++i)
            gun = g.actors.states[i].kind == static_cast<std::uint8_t>(ActorKind::Mortar) ? i : gun;
        check(m >= 0 && gun >= 0, "the mortar is cooked: its record and its model");
        if (m < 0 || gun < 0)
            return;
        const LogicRecord &r = g.view.logic[m];
        check(r.extra[0] == 33 && r.extra[1] == 1400 && r.extra[2] == (256u | (4096u << 16)) &&
                  static_cast<std::int16_t>(r.extra[3] & 0xFFFF) == -16384 &&
                  static_cast<std::int16_t>(r.extra[3] >> 16) == 16384 && r.waitMs == 2000,
              "... with its flags, speed, reach, turn and time between shots");
        check(g.logic.sounds[m].move != kNoSound && g.logic.sounds[m].stop != kNoSound &&
                  g.logic.sounds[m].locked != kNoSound,
              "... and its sounds: fired, a shell coming down, its gun turned");
        check(!(g.view.actors[gun].flags & kActorSolid), "... in nobody's way");
        bool shellModel = false;
        for (std::uint32_t i = 0; i < g.view.modelRefCount; ++i)
            shellModel = shellModel || std::strcmp(g.view.modelRefs[i].name, "mortarshell") == 0;
        check(shellModel, "... and its shell's model is kept");
        auto shells = [&]()
        {
            const Projectile *found = nullptr;
            for (const Projectile &shot : g.actors.shots)
                found = shot.active && shot.kind == kShotMortar ? &shot : found;
            return found;
        };
        auto heard = [&](std::uint16_t sound) { return sound < g.timesHeard.size() ? g.timesHeard[sound] : 0; };
        g.player.origin[0] = fxFromInt(-200);
        g.player.origin[1] = fxFromInt(0);
        g.player.origin[2] = fxFromInt(36);
        g.player.health = 100;
        int firedAt = -1;
        bool west = false;
        for (int t = 0; t < 30 * 8 && g.player.health == 100; ++t)
        {
            g.frame();
            const Projectile *shell = shells();
            if (shell != nullptr && firedAt < 0)
            {
                firedAt = t;
                west = shell->velocity[0] < 0 && shell->velocity[2] > 0;
            }
        }
        const ActorState &a = g.actors.states[gun];
        std::printf("test_round39: the mortar fired at frame %d, its gun %d up, %d round; the player at %d\n", firedAt,
                    a.aimPitch * 360 / 65536, a.aimYaw * 360 / 65536, g.player.health);
        check(firedAt > 0 && west && heard(g.logic.sounds[m].move) >= 1,
              "aiming by itself, it fires a shell up and the way of the player, heard");
        check(heard(g.logic.sounds[m].stop) >= 1 && g.player.health < 100 && g.times(CommonSound::Explode) >= 1,
              "... which whistles as it comes down, and goes off on them");
        // Stopped, it fires when used: the way its gun points, at its own speed.
        g.player.health = 100;
        use(g, m, kUseOff);
        for (int t = 0; t < 30 * 3; ++t)
            g.frame();
        check(shells() == nullptr, "stopped, it fires no more by itself");
        const int thumps = heard(g.logic.sounds[m].move);
        use(g, m);
        const Projectile *shell = shells();
        check(shell != nullptr && (shell->sprite & opfor::mortar::kShellPlayers),
              "... used, it fires a player's shell");
        g.drain();
        check(heard(g.logic.sounds[m].move) == thumps + 1, "... heard as it fires");
        if (shell != nullptr)
        {
            const fx speed = fxLength(shell->velocity);
            check(speed > fxFromInt(1390) && speed < fxFromInt(1410), "... at its own speed");
        }

        // of6a2's: two wheels, held.
        auto real = map(gearbox.c_str(), "of6a2");
        if (!real->ok)
            return;
        Game &o = *real;
        const int mortar = o.recordOfKind(LogicKind::Mortar);
        const int up = o.recordOfKind(LogicKind::MortarWheel, 0), round = o.recordOfKind(LogicKind::MortarWheel, 1);
        int model = -1;
        for (int i = 0; i < o.actors.count; ++i)
            model = o.actors.states[i].kind == static_cast<std::uint8_t>(ActorKind::Mortar) ? i : model;
        check(mortar >= 0 && up >= 0 && round >= 0 && model >= 0 && o.view.logic[up].target == o.view.logic[mortar].name &&
                  o.view.logic[round].target == o.view.logic[mortar].name,
              "of6a2: its mortar and the two wheels that turn it are cooked");
        if (mortar < 0 || up < 0 || round < 0 || model < 0)
            return;
        const int pitchWheel = o.view.logic[up].extra[0] == 0 ? up : round;
        const int turnWheel = pitchWheel == up ? round : up;
        check(o.view.logic[pitchWheel].extra[0] == 0 && o.view.logic[turnWheel].extra[0] == 1,
              "... one up and down, one round");
        // (Far from the player, so that it does not aim by itself.)
        o.player.origin[0] = o.view.logic[mortar].move[0] + fxFromInt(8000);
        use(o, mortar, kUseOff);
        for (int t = 0; t < 30; ++t)
            o.frame();
        auto hold = [&](int wheel, int frames)
        {
            for (int t = 0; t < frames; ++t)
            {
                use(o, wheel, kUseSet);
                o.frame();
            }
        };
        ActorState &gunOf = o.actors.states[model];
        hold(pitchWheel, 30);
        const std::int32_t raised = gunOf.aimPitch;
        check(raised > 40 * 65536 / 360 && raised <= 90 * 65536 / 360 &&
                  o.timesHeard[o.logic.sounds[mortar].locked] >= 2,
              "of6a2: its first wheel, held a second, tips the gun up, heard");
        for (int t = 0; t < 30; ++t)
            o.frame();
        hold(pitchWheel, 15);
        check(gunOf.aimPitch < raised, "... let go of and held again, it tips it back down");
        hold(turnWheel, 30);
        check(gunOf.aimYaw != 0 && gunOf.aimPitch < raised, "... its other turns it round");
    }
} // namespace

int main()
{
    testCounterAndChange();
    testLostAndEnd();
    testCamera();
    testMovingCamera();
    testTrainOnTrack();
    testCameraOnUnseenTrain();
    testGunAndButtonTargets();
    testShotButtons();
    testBloodAndSprite();
    testSpeaker();
    testHungerCivilians();
    testHungerBlood();
    testHungerSkinsCooked();
    const char *valve = std::getenv("HLDS_VALVE_DIR");
    testOpForRope(valve);
    if (valve != nullptr && *valve != '\0')
    {
        testCameraOnMonster(valve);
        testHurtForMonsters(valve);
        testHurtShapedForMonsters(valve);
        testWithTheGame(valve);
        testSpriteTrain(valve);
        testOpForProps(valve);
        testOpForMedic(valve);
        testOpForWrench(valve);
        testOpForKnife(valve);
        testOpForEagle(valve);
        testOpForRepel(valve);
        testOpForWire(valve);
        testOpForCannon(valve);
        testOpForTrooper(valve);
        testOpForRoachPool(valve);
        testOpForSquadAlert(valve);
        testOpForStandGround(valve);
        testOpForRecruitDeath(valve);
        testOpForShockRifle(valve);
        testOpForShockMatch(valve);
        testOpForShockShell(valve);
        testOpForTorch(valve);
        testOpForMaleAssassin(valve);
        testOpForPitDrone(valve);
        testOpForGonome(valve);
        testOpForMakers(valve);
        testHungerMakers(valve);
        testHungerZombies(valve);
        testHungerCrabs(valve);
        testHungerBulls(valve);
        testHungerKelly(valve);
        testHungerHounds(valve);
        testHungerFranklin(valve);
        testHungerApaches(valve);
        testHungerEnd(valve);
        testHungerRedSuit(valve);
        testHungerWeapons(valve);
        testFallInBounds();
        testBeamsWhole(valve);
        testHungerScientists(valve);
        testHungerHealth(valve);
        testOpForDisplacerMaker(valve);
        testOpForDisplacerBall(valve);
        testOpForDisplacer(valve);
        testOpForXen(valve);
        testOpForSporeLauncher(valve);
        testOpForSporePlant(valve);
        testOpFor556(valve);
        testOpForVoltigore(valve);
        testOpForBabyVoltigore(valve);
        testOpForGrapple(valve);
        testOpForPitWorm(valve);
        testOpForGeneWorm(valve);
        testOpForNuclearBomb(valve);
        testOpForBlackOpsApache(valve);
        testOpForCtfGeneric(valve);
        testOpForTankAllies(valve);
        testOpForM249(valve);
        testOpForM249Match(valve);
        testOpForSniper(valve);
        testOpForScope(valve);
        testHungerScope(valve);
        testOpForPenguin(valve);
        testOpForDisplacerTimes(valve);
        testOpForWeaponbox(valve);
        testOpForTentacles(valve);
        testOpForDrillSergeant(valve);
        testOpForRecruits(valve);
        testOpForEvacuationTrain(valve);
        testBodyOnBrushFloor(valve);
        testOpForMortar(valve);
    }
    else
        std::printf("test_round39: HLDS_VALVE_DIR not set, the game's maps were not read\n");
    if (g_failures == 0)
        std::printf("test_round39: ok\n");
    return g_failures == 0 ? 0 : 1;
}
