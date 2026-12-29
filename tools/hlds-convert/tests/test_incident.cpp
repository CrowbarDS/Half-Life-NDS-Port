// The early game's own machinery, on its own maps: a train that is turned
// (the tram's door), the turning lift, lights that are switched and that
// flicker (the level's LightPatch records), and the microwave's chain of
// buttons with everything it sets off.

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>
#include <set>
#include <string>

#include "HlLightStyle.hpp"
#include "TestGame.hpp"

using namespace hlds;
using namespace hldata;
using namespace hldstest;

namespace
{
    std::unique_ptr<Game> load(const char *dir, const char *map)
    {
        auto game = std::make_unique<Game>();
        std::string error;
        if (!game->bsp.load(std::string(dir) + "/maps/" + map + ".bsp", error))
        {
            check(false, (std::string(dir) + "/maps/" + map + ".bsp loads").c_str());
            return nullptr;
        }
        finish(*game, nullptr, dir);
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

    void testStyles()
    {
        check(lightStyleValue(0, 5, 0) == kStyleWhole && lightStyleValue(40, 5, 0) == kStyleWhole &&
                  lightStyleValue(40, 5, std::uint64_t(1) << 40) == 0 && lightStyleValue(41, 5, std::uint64_t(1) << 40) == kStyleWhole,
              "plain light is whole; a switched light is all or nothing, each by its own switch");
        // (Style 4 is "mamamama...": on and off by turns. Style 2 swells
        // from dark to twice as bright and back.)
        check(lightStyleValue(4, 0, 0) == kStyleWhole && lightStyleValue(4, 1, 0) == 0 && lightStyleValue(4, 12, 0) == kStyleWhole &&
                  lightStyleValue(2, 0, 0) == 0 && lightStyleValue(2, 25, 0) > 500 && lightStyleValue(2, 51, 0) == 0,
              "the game's patterns play a letter each tenth of a second, round and round");
        std::uint16_t values[kLightStyles] = {};
        const bool first = lightStyleValues(0, 0, values);
        const bool same = lightStyleValues(0, 0, values);
        const bool flicker = lightStyleValues(1, 0, values);
        check(first && !same && flicker, "a change of any style is told, and no change is not");
        const LightPatch switched[] = {{0, 0, kPatchBase, 0}, {0, 1, 32, 0}, {1, 0, kPatchBase, 0}, {1, 1, 63, 0}};
        const std::uint64_t used = lightStylesUsed(switched, 4);
        std::uint16_t some[kLightStyles] = {};
        const bool begun = lightStyleValues(0, 0, some, nullptr, used);
        const bool others = lightStyleValues(1, 0, some, nullptr, used);
        const bool thrown = lightStyleValues(1, std::uint64_t(1) << 63, some, nullptr, used);
        check(used == ((std::uint64_t(1) << 32) | (std::uint64_t(1) << 63)) && begun && !others && thrown && some[1] == 0,
              "only the styles a map's lights are of are looked at: another's flicker is no change");
        // A vertex: dim by itself, with a switched light adding to it.
        const LightPatch patches[] = {{2, 4 | 4 << 5 | 4 << 10, kPatchBase, 0},
                                      {2, 20 | 10 << 5 | 0 << 10, 40, 0},
                                      {5, 31 | 31 << 5 | 31 << 10, kPatchBase, 0},
                                      {5, 8 | 8 << 5 | 8 << 10, 4, 0}};
        std::uint32_t stream[8] = {};
        lightStyleValues(0, 0, values);
        lightPatchApply(patches, 4, values, stream);
        const bool lit = stream[2] == (24u | 14u << 5 | 4u << 10) && stream[5] == (31u | 31u << 5 | 31u << 10);
        lightStyleValues(1, std::uint64_t(1) << 40, values);
        lightPatchApply(patches, 4, values, stream);
        check(lit && stream[2] == (4u | 4u << 5 | 4u << 10) && stream[5] == (31u | 31u << 5 | 31u << 10) && stream[0] == 0,
              "a vertex is what it is without the changing light, plus what each adds at its strength; never past white");
    }

    void testTramDoor(const char *dir)
    {
        const std::unique_ptr<Game> game = load(dir, "c0a0e");
        check(game != nullptr, "the tram's last map cooks");
        if (game == nullptr)
            return;
        const int name = nameOf(*game, "traindoor");
        int door = -1;
        for (std::uint32_t i = 0; i < game->view.logicCount; ++i)
        {
            if (game->view.logic[i].name == name && game->view.logic[i].kind == static_cast<std::uint8_t>(LogicKind::Train))
                door = static_cast<int>(i);
        }
        check(door >= 0, "the tram's door is a train of its own");
        if (door < 0)
            return;
        const LogicRecord &record = game->view.logic[door];
        const BrushState &brush = game->brushStates[record.brush];
        check(record.extra[1] == 16384 && brush.angles[1] == 16384 && brush.angles[0] == 0 && brush.angles[2] == 0 &&
                  game->movers[record.brush].turned,
              "... and is a quarter turn round from how it was built, as the map says: drawn so, and solid so");
    }

    /// A door on hinges starts turned as its map turns it (the game's
    /// CRotDoor opens FROM its angles): c1a0's keypad, which flips out of
    /// the console the scientist uses, and c1a0e's cover over the reactor's
    /// motor button.
    void testHinged(const char *dir)
    {
        // An entity's angles as the engine reads them: the last of "angle"
        // and "angles" written.
        Entity both;
        both.pairs = {{"classname", "func_door_rotating"}, {"angles", "0 0 0"}, {"angle", "315"}};
        Entity back;
        back.pairs = {{"angle", "90"}, {"angles", "10 20 30"}};
        double a[3], b[3];
        entityAngles(both, a);
        entityAngles(back, b);
        check(a[0] == 0 && a[1] == 315 && a[2] == 0 && b[0] == 10 && b[1] == 20 && b[2] == 30,
              "of \"angle\" and \"angles\", the one written last is what an entity is turned by");
        struct Case
        {
            const char *map, *name;
            int yaw, axis, swing;
        };
        for (const Case &c : {Case{"c1a0", "introroomgizmokeys", 315, kPitch, 185},
                              Case{"c1a0e", "motor_button_cover", 45, kRoll, 160}})
        {
            const std::unique_ptr<Game> game = load(dir, c.map);
            if (game == nullptr)
            {
                check(false, "the map with a hinged brush cooks");
                continue;
            }
            const int name = nameOf(*game, c.name);
            int at = -1;
            for (int i = 0; i < game->logic.recordCount; ++i)
            {
                if (game->logic.records[i].name == name &&
                    game->logic.records[i].kind == static_cast<std::uint8_t>(LogicKind::DoorRotating))
                    at = i;
            }
            if (at < 0)
            {
                check(false, "the hinged brush is there");
                continue;
            }
            const LogicRecord &record = game->logic.records[at];
            const BrushState &brush = game->logic.brushStates[record.brush];
            const auto turn = [](int degrees) { return static_cast<std::uint16_t>((degrees * 65536 / 360) & 0xFFFF); };
            const bool rests = brush.angles[0] == 0 && brush.angles[1] == turn(c.yaw) && brush.angles[2] == 0;
            logicUse(game->logic, game->player, at, -1, kUseToggle);
            for (int t = 0; t < 120; ++t)
                logicTick(game->logic, game->player, 33);
            // (Both are "reverse direction": the swing is back, and the yaw
            // they rest at is kept while they swing.)
            const BrushState &open = game->logic.brushStates[record.brush];
            const int swung = static_cast<std::int16_t>(open.angles[c.axis]);
            const auto off = static_cast<std::int16_t>(open.angles[c.axis] - turn(-c.swing));
            const bool opens = open.angles[kYaw] == turn(c.yaw) && std::abs(off) < 400;
            std::printf("test_incident: %s's %s rests at yaw %d, swings %d on its hinge\n", c.map, c.name,
                        brush.angles[1] * 360 / 65536, swung * 360 / 65536);
            check(rests && opens, "a door on hinges rests turned as its map turns it, and swings from there");
        }
    }

    void testLift(const char *dir)
    {
        const std::unique_ptr<Game> game = load(dir, "c1a0b");
        check(game != nullptr, "the lift's map cooks");
        if (game == nullptr)
            return;
        Game &g = *game;
        const int lift = g.recordOfKind(LogicKind::PlatRot);
        check(lift >= 0, "the round lift is in the level");
        if (lift < 0)
            return;
        const LogicRecord &record = g.view.logic[lift];
        BrushState &brush = g.brushStates[record.brush];
        const fx z0 = brush.pos[2];
        const std::uint16_t yaw0 = brush.angles[1];
        std::printf("test_incident: the lift travels %d units and turns %d degrees; it starts turned %d\n",
                    fxToInt(record.move[2]), static_cast<int>(static_cast<std::int32_t>(record.extra[0])) * 360 / 65536,
                    yaw0 * 360 / 65536);
        check(record.move[2] == fxFromInt(216) && static_cast<std::int32_t>(record.extra[0]) == 16384 && yaw0 == 16384,
              "it is built turned a quarter, with 216 units to go");
        // Someone on it goes with it, and is turned as far.
        const MoverHull &mover = g.movers[record.brush];
        for (int a = 0; a < 2; ++a)
            g.player.origin[a] = (mover.mins[a] + mover.maxs[a]) / 2 + fxFromInt(a == 0 ? 20 : 0);
        g.player.origin[2] = mover.maxs[2] + fxFromInt(37);
        g.player.onGround = true;
        g.player.groundMover = static_cast<std::int16_t>(record.brush);
        const fx rider0[3] = {g.player.origin[0] - brush.pos[0], g.player.origin[1] - brush.pos[1], g.player.origin[2] - brush.pos[2]};
        logicUse(g.logic, g.player, lift, -1, kUseToggle);
        int turned = 0, ticks = 0;
        for (; ticks < 400 && g.states[lift].move != MoveState::AtTop; ++ticks)
        {
            g.player.onGround = true;
            g.player.groundMover = static_cast<std::int16_t>(record.brush);
            logicTick(g.logic, g.player, 33);
            turned += static_cast<std::int16_t>(g.logic.viewTurn);
            g.logic.viewTurn = 0;
        }
        const fx rider1[3] = {g.player.origin[0] - brush.pos[0], g.player.origin[1] - brush.pos[1], g.player.origin[2] - brush.pos[2]};
        std::printf("test_incident: after %d ticks it is %d units from where it began, turned %d; the rider's view turned %d\n",
                    ticks, fxToInt(brush.pos[2] - z0), brush.angles[1] * 360 / 65536, turned * 360 / 65536);
        check(g.states[lift].move == MoveState::AtTop && brush.pos[2] - z0 == fxFromInt(216) && brush.angles[1] == 0,
              "used, it travels its 216 units and turns its quarter");
        // (Where they stood on it, turned a quarter the same way; and no
        // nearer or farther from its floor.)
        const fx dz = rider1[2] - rider0[2];
        check(turned < -16000 && turned > -16800 && dz > -fxFromInt(2) && dz < fxFromInt(2) &&
                  std::abs(fxToInt(rider1[0])) + std::abs(fxToInt(rider1[1])) > 15,
              "... and whoever stands on it goes with it, turned as far");
        logicUse(g.logic, g.player, lift, -1, kUseToggle);
        for (int n = 0; n < 400 && g.states[lift].move != MoveState::AtBottom; ++n)
            logicTick(g.logic, g.player, 33);
        check(brush.pos[2] == z0 && brush.angles[1] == yaw0, "used again, it goes back");
    }

    void testLights(const char *dir)
    {
        const std::unique_ptr<Game> game = load(dir, "c1a0b");
        if (game == nullptr)
            return;
        Game &g = *game;
        const LevelView &v = g.view;
        int lights = 0, first = -1;
        std::set<int> styles;
        for (std::uint32_t i = 0; i < v.logicCount; ++i)
        {
            if (v.logic[i].kind != static_cast<std::uint8_t>(LogicKind::Light))
                continue;
            ++lights;
            styles.insert(static_cast<int>(v.logic[i].extra[0]));
            first = first < 0 ? static_cast<int>(i) : first;
        }
        std::set<int> patched;
        std::uint32_t bases = 0;
        bool ordered = true;
        for (std::uint32_t i = 0; i < v.lightPatchCount; ++i)
        {
            const LightPatch &p = v.lightPatches[i];
            if (p.style == kPatchBase)
            {
                ++bases;
                // (Each base is followed by at least one thing added.)
                ordered = ordered && i + 1 < v.lightPatchCount && v.lightPatches[i + 1].style != kPatchBase &&
                          v.lightPatches[i + 1].word == p.word;
            }
            else
            {
                patched.insert(p.style);
            }
        }
        std::printf("test_incident: c1a0b has %d switched lights of %zu styles; %u vertices in changing light (%u records)\n",
                    lights, styles.size(), bases, v.lightPatchCount);
        bool covered = true;
        for (int style : styles)
            covered = covered && patched.count(style) != 0;
        check(lights >= 5 && bases > 50 && ordered && covered,
              "the lights a switch works are in the level, and the vertices each reaches are known");
        if (first < 0)
            return;
        // Switch one: its vertices change, and change back.
        const int style = static_cast<int>(v.logic[first].extra[0]);
        std::vector<std::uint32_t> stream(v.gxStream, v.gxStream + v.gxWordCount);
        std::uint16_t values[kLightStyles] = {};
        logicTick(g.logic, g.player, 33);
        lightStyleValues(0, g.logic.stylesOff, values);
        lightPatchApply(v.lightPatches, v.lightPatchCount, values, stream.data());
        // (As cooked: what the stream has is what the same sum gives.)
        int differ = 0;
        for (std::uint32_t i = 0; i < v.gxWordCount; ++i)
            differ += stream[i] != v.gxStream[i];
        check(differ == 0, "what is cooked into the vertices is what the console's own sum gives as the map starts");
        // (By its name, as a switch does: every light of that name with it.)
        auto switchIt = [&]()
        {
            for (std::uint32_t i = 0; i < v.logicCount; ++i)
            {
                if (v.logic[i].kind == static_cast<std::uint8_t>(LogicKind::Light) && v.logic[i].name == v.logic[first].name)
                    logicUse(g.logic, g.player, static_cast<int>(i), -1, kUseToggle);
            }
        };
        const bool wasOff = (g.logic.stylesOff >> style) & 1;
        switchIt();
        logicTick(g.logic, g.player, 33);
        const bool nowOff = (g.logic.stylesOff >> style) & 1;
        lightStyleValues(0, g.logic.stylesOff, values);
        lightPatchApply(v.lightPatches, v.lightPatchCount, values, stream.data());
        int changed = 0, darker = 0;
        for (std::uint32_t i = 0; i < v.gxWordCount; ++i)
        {
            if (stream[i] == v.gxStream[i])
                continue;
            ++changed;
            darker += (stream[i] & 31) <= (v.gxStream[i] & 31);
        }
        std::printf("test_incident: switching style %d (%s) changes %d vertices\n", style, nowOff ? "off" : "on", changed);
        check(wasOff != nowOff && changed > 5 && (nowOff ? darker == changed : darker < changed),
              "a light switched changes the vertices it reaches: darker off, brighter on");
        switchIt();
        logicTick(g.logic, g.player, 33);
        lightStyleValues(0, g.logic.stylesOff, values);
        lightPatchApply(v.lightPatches, v.lightPatchCount, values, stream.data());
        differ = 0;
        for (std::uint32_t i = 0; i < v.gxWordCount; ++i)
            differ += stream[i] != v.gxStream[i];
        check(differ == 0, "... and switched back, they are as they were");
        // A surface at a time, as each is drawn: the same.
        LightSurfaces late;
        const std::uint32_t bytes =
            late.make(v.lightPatches, v.lightPatchCount, v.surfaces, static_cast<int>(v.surfaceCount), nullptr);
        std::vector<std::uint32_t> block(bytes / 4 + 1, 0x5A5A5A5Au);
        const bool made = bytes != 0 && late.make(v.lightPatches, v.lightPatchCount, v.surfaces,
                                                  static_cast<int>(v.surfaceCount), block.data()) == bytes;
        check(made && block.back() == 0x5A5A5A5Au, "the changing lights are listed by surface, in the room they ask for");
        std::vector<std::uint32_t> drawn(stream);
        std::uint32_t seed = 5, wrong = 0, looked = 0;
        const auto random = [&seed]() { return (seed = seed * 1664525u + 1013904223u) >> 8; };
        for (int turn = 0; made && turn < 50; ++turn)
        {
            std::uint64_t moved = 0;
            for (int k = 0; k < kLightStyles; ++k)
            {
                if (turn != 0 && random() % 4 != 0)
                    continue;
                values[k] = static_cast<std::uint16_t>(random() % 500);
                moved |= std::uint64_t(1) << k;
            }
            lightPatchApply(v.lightPatches, v.lightPatchCount, values, stream.data());
            late.change(moved);
            for (std::uint32_t w = 0; w < (v.surfaceCount + 31) / 32; ++w)
            {
                const std::uint32_t seen = random() & random() & 0xFFFFFF;
                late.settleWord(static_cast<int>(w), seen, v.lightPatches, values, drawn.data());
                for (std::uint32_t k = 0; k < 32 && w * 32 + k < v.surfaceCount; ++k)
                {
                    const Surface &surface = v.surfaces[w * 32 + k];
                    if (((seen >> k) & 1) == 0)
                        continue;
                    ++looked;
                    wrong += std::memcmp(&stream[surface.gxOfs], &drawn[surface.gxOfs], surface.gxWords * 4u) != 0;
                }
            }
        }
        check(looked > 1000 && wrong == 0, "... and each surface drawn has the light it would have, all worked out at once");
    }

    /// The lists a frame goes through (recordsOf) leave out nothing that
    /// matters: a map played with them and with every record looked at is
    /// the same map, whatever is used, struck, walked into or stood on.
    void testWalks(const char *dir)
    {
        const std::unique_ptr<Game> game = load(dir, "c1a0b");
        if (game == nullptr)
            return;
        Game with, without;
        Globals globals[2];
        Game *both[2] = {&with, &without};
        for (int k = 0; k < 2; ++k)
        {
            both[k]->bytes = game->bytes;
            both[k]->view.open(both[k]->bytes.data(), static_cast<std::uint32_t>(both[k]->bytes.size()));
            setUp(*both[k], &globals[k]);
        }
        const LogicWorld::NameIndex &lists = with.logic.byName.value;
        const int count = with.logic.recordCount;
        check(lists.walks != nullptr && lists.walkFrom[kWalks] > 0 && lists.walkFrom[kWalks] < count * 3,
              "a map's records are listed by what a frame goes through them for");
        without.logic.byName.value.walks = nullptr;
        std::uint32_t seed = 7;
        const auto random = [&seed]() { return (seed = seed * 1664525u + 1013904223u) >> 8; };
        bool same = true;
        for (int tick = 0; tick < 1000 && same; ++tick)
        {
            const int ms = 16 + static_cast<int>(random() % 50);
            const int at = static_cast<int>(random() % static_cast<std::uint32_t>(count));
            const std::uint32_t what = random() % 60;
            for (Game *g : both)
            {
                g->player.health = 100;
                const LogicRecord &record = g->logic.records[at];
                if (what < 4)
                {
                    const bool brush = record.brush < g->logic.brushCount;
                    const std::int16_t *lo = brush ? g->logic.brushes[record.brush].mins : record.mins;
                    const std::int16_t *hi = brush ? g->logic.brushes[record.brush].maxs : record.maxs;
                    for (int a = 0; a < 3; ++a)
                        g->player.origin[a] = fxFromInt((lo[a] + hi[a]) / 2);
                    g->player.onGround = brush;
                    g->player.groundMover = brush ? static_cast<std::int16_t>(record.brush) : std::int16_t(-1);
                }
                else if (what < 10)
                {
                    logicUse(g->logic, g->player, at, -1, kUseToggle);
                }
                else if (what < 13)
                {
                    logicStrike(g->logic, g->player, at, 50, 0);
                }
                itemsTouch(g->logic, g->player);
                logicTick(g->logic, g->player, ms);
                monstersTick(g->logic, g->player, ms);
                PlayerState ghost = g->player;
                logicGhostTouch(g->logic, ghost);
                g->logic.pendingChange = -1;
                g->logic.brokeCount = 0;
                if (g->logic.heard != nullptr)
                    g->logic.heard->count = 0;
            }
            for (int i = 0; i < count && same; ++i)
            {
                LogicState a = with.states[static_cast<std::size_t>(i)], b = without.states[static_cast<std::size_t>(i)];
                // (A glow of one frame: which one it is at is not kept.)
                if (with.logic.records[i].kind == static_cast<std::uint8_t>(LogicKind::Sprite) &&
                    !recordWalked(kWalkEffects, with.logic.records[i], with.logic.sprites, with.logic.spriteCount))
                    a.phase = b.phase = 0;
                same = std::memcmp(&a, &b, sizeof(a)) == 0;
            }
            same = same &&
                   std::memcmp(with.brushStates.data(), without.brushStates.data(),
                               with.brushStates.size() * sizeof(BrushState)) == 0 &&
                   std::memcmp(with.actorStates.data(), without.actorStates.data(),
                               with.actorStates.size() * sizeof(ActorState)) == 0 &&
                   std::memcmp(with.player.origin, without.player.origin, sizeof(with.player.origin)) == 0 &&
                   with.player.health == without.player.health && with.logic.stylesOff == without.logic.stylesOff;
        }
        check(same, "... and the map played by the lists is the one played by looking at every record");
    }

    /// t0a0's jump lamps (jump1l..jump3l, styles 36..38): small boards whose
    /// switched light falls inside them, not on their corners. Each is lit
    /// by its light as its brightest sample is (not left near dark), and
    /// the trigger that should switch it on does.
    void testHazardLamps(const char *dir)
    {
        const std::unique_ptr<Game> game = load(dir, "t0a0");
        if (game == nullptr)
            return;
        Game &g = *game;
        const LevelView &v = g.view;
        int most[3] = {0, 0, 0};
        for (std::uint32_t i = 0; i < v.lightPatchCount; ++i)
        {
            const int style = v.lightPatches[i].style;
            if (style < 36 || style > 38)
                continue;
            const int c = v.lightPatches[i].colour;
            most[style - 36] = std::max({most[style - 36], c & 31, (c >> 5) & 31, (c >> 10) & 31});
        }
        std::printf("test_incident: t0a0's jump lamps add at most +%d +%d +%d\n", most[0], most[1], most[2]);
        check(most[0] >= 14 && most[1] >= 14 && most[2] >= 14, "t0a0's jump lamps light up when switched on");
        g.frame();
        const bool offBefore = (g.logic.stylesOff >> 36) & 1;
        logicFire(g.logic, g.player, static_cast<std::uint16_t>(nameOf(g, "jump1l")), -1, kUseToggle, 0);
        g.frame();
        check(offBefore && !((g.logic.stylesOff >> 36) & 1), "... and the first is off until its trigger fires it");
    }

    /// t0a0a's valve: the wheel turns the bridge (a wheel too, flagged to be
    /// turned only with it); the bridge itself is not used by hand, even by
    /// someone standing on it.
    void testWheelBridge(const char *dir)
    {
        const std::unique_ptr<Game> game = load(dir, "t0a0a");
        if (game == nullptr)
            return;
        Game &g = *game;
        int wheel = -1, bridge = -1;
        for (int i = 0; i < g.logic.recordCount; ++i)
        {
            const LogicRecord &r = g.logic.records[i];
            if (r.kind != static_cast<std::uint8_t>(LogicKind::MomentaryButton) || r.target == 0)
                continue;
            if (r.flags & kLogicTriggerOnly)
                bridge = i;
            else
                wheel = i;
        }
        check(wheel >= 0 && bridge >= 0 && g.logic.records[wheel].target == g.logic.records[bridge].target,
              "t0a0a has the valve's wheel, and the bridge it turns");
        if (wheel < 0 || bridge < 0)
            return;
        // From the middle of the bridge, looking anywhere: not the bridge.
        const MoverHull &hull = g.movers[g.logic.records[bridge].brush];
        const fx eye[3] = {(hull.mins[0] + hull.maxs[0]) / 2, (hull.mins[1] + hull.maxs[1]) / 2, hull.mins[2] + fxFromInt(100)};
        bool usedBridge = false;
        const fx ways[4][3] = {{kFxOne, 0, 0}, {-kFxOne, 0, 0}, {0, kFxOne, 0}, {0, 0, -kFxOne}};
        for (const auto &way : ways)
            usedBridge = usedBridge || logicFindUsable(g.logic, eye, way) == bridge;
        check(!usedBridge, "... which is not used by hand, even standing on it");
        // The wheel, used: it goes round, and the bridge with it.
        const BrushState &turned = g.brushStates[g.logic.records[bridge].brush];
        const std::uint16_t before[3] = {turned.angles[0], turned.angles[1], turned.angles[2]};
        logicUse(g.logic, g.player, wheel, -1, kUseSet);
        for (int n = 0; n < 30 * 20 && g.states[wheel].running; ++n)
            g.frame();
        std::printf("test_incident: t0a0a's wheel at %d, the bridge at %d, turned %d %d %d -> %d %d %d\n",
                    static_cast<int>(g.states[wheel].phase), static_cast<int>(g.states[bridge].phase), before[0],
                    before[1], before[2], turned.angles[0], turned.angles[1], turned.angles[2]);
        check(!g.states[wheel].running && g.states[wheel].phase == 65536 && g.states[bridge].phase == 65536 &&
                  turned.angles[1] != before[1],
              "... and the wheel, turned to its end, has turned the bridge as far round");
    }

    /// t0a0b's range: a shot (an MP5's grenade's line too) meets a target
    /// at its face, not a crouched person's size out from it, and one that
    /// passes beside it does not meet it.
    void testTargetFace(const char *dir)
    {
        const std::unique_ptr<Game> game = load(dir, "t0a0b");
        if (game == nullptr)
            return;
        Game &g = *game;
        int tested = 0, onFace = 0, missed = 0;
        for (int i = 0; i < g.logic.recordCount; ++i)
        {
            const LogicRecord &r = g.logic.records[i];
            if (r.kind != static_cast<std::uint8_t>(LogicKind::GunTarget) || r.brush == kNoBrush)
                continue;
            const MoverHull &hull = g.movers[r.brush];
            if (!hull.solid || hull.turned)
                continue;
            // Its panel as it is: its model's box, where the brush is.
            const Model &model = g.view.models[g.view.brushes[r.brush].model];
            fx mins[3], maxs[3];
            for (int k = 0; k < 3; ++k)
            {
                mins[k] = fxFromInt(model.mins[k]) + hull.origin[k];
                maxs[k] = fxFromInt(model.maxs[k]) + hull.origin[k];
            }
            // Across its thin way, from 12 out to its middle.
            const int thin = (maxs[1] - mins[1]) < (maxs[0] - mins[0]) ? 1 : 0;
            const int wide = 1 - thin;
            fx mid[3], from[3];
            for (int k = 0; k < 3; ++k)
                mid[k] = from[k] = (mins[k] + maxs[k]) / 2;
            from[thin] = mins[thin] - fxFromInt(12);
            const Shot hit = traceShot(g.move, from, mid);
            const fx stop = from[thin] + static_cast<fx>((static_cast<std::int64_t>(mid[thin] - from[thin]) * hit.fraction) >>
                                                         kFractionShift);
            ++tested;
            onFace += hit.mover == static_cast<int>(r.brush) && stop >= mins[thin] - fxFromInt(1) &&
                      stop <= mins[thin] + fxFromInt(1);
            // The same, 10 beside its edge.
            fx besideFrom[3], besideTo[3];
            for (int k = 0; k < 3; ++k)
            {
                besideFrom[k] = from[k];
                besideTo[k] = mid[k];
            }
            besideFrom[wide] = besideTo[wide] = maxs[wide] + fxFromInt(10);
            missed += traceShot(g.move, besideFrom, besideTo).mover != static_cast<int>(r.brush);
        }
        std::printf("test_incident: t0a0b's targets: %d, met at the face %d, missed beside %d\n", tested, onFace, missed);
        check(tested >= 7 && onFace == tested && missed == tested,
              "a shot meets a range target at its face, and misses one it passes beside");
    }

    /// t0a0b's two panes say BREAKABLE and UNBREAKABLE, a sign a letter: on
    /// a DS too, which keeps sixteen of a map's marks near the player, all
    /// twenty are up, each on its pane.
    void testPaneWords(const char *dir)
    {
        const std::unique_ptr<Game> game = load(dir, "t0a0b");
        if (game == nullptr)
            return;
        Game &g = *game;
        consoleLimits(g.actors, g.logic, false);
        for (Decal &d : g.actors.decals)
            d = Decal{};
        g.player.origin[0] = fxFromInt(-2010);
        g.player.origin[1] = fxFromInt(700);
        g.player.origin[2] = fxFromInt(-100);
        hldata::detail::marksNear(g.logic, g.player);
        std::map<int, int> letters;
        int stains = 0;
        for (const Decal &d : g.actors.decals)
        {
            stains += d.active && d.picture != kDecalSign;
            if (d.active && d.picture == kDecalSign && d.brush >= 0)
                ++letters[d.brush];
        }
        std::printf("test_incident: t0a0b's panes: %zu with letters, %d stains beside them\n", letters.size(), stains);
        check(letters.size() == 2 && letters.begin()->second + letters.rbegin()->second == 20 &&
                  (letters.begin()->second == 9 || letters.begin()->second == 11),
              "a DS has all the letters of BREAKABLE and UNBREAKABLE on their panes");
        check(stains <= g.logic.marksLimit, "... and no more stains than before");
    }

    /// t0a0's numbers, arrows and the rest of its signs (infodecals of
    /// decals.wad's own pictures): each a mark of one of the map's sprites.
    void testSigns(const char *dir)
    {
        const std::unique_ptr<Game> game = load(dir, "t0a0");
        if (game == nullptr)
            return;
        Game &g = *game;
        int signs = 0, inRange = 0, walled = 0;
        std::set<std::uint32_t> pictures;
        for (std::uint32_t i = 0; i < g.view.logicCount; ++i)
        {
            const LogicRecord &r = g.view.logic[i];
            if (r.kind != static_cast<std::uint8_t>(LogicKind::Mark) || r.extra[0] != kDecalSign)
                continue;
            ++signs;
            inRange += r.extra[2] < g.view.spriteCount;
            walled += (r.extra[3] & 1u) != 0;
            if (!(r.extra[3] & 1u))
                std::printf("test_incident: a sign at %d %d %d is on no face found\n", fxToInt(r.move[0]),
                            fxToInt(r.move[1]), fxToInt(r.move[2]));
            pictures.insert(r.extra[2]);
        }
        std::printf("test_incident: t0a0 has %d signs, of %zu pictures, %d on a known wall\n", signs, pictures.size(),
                    walled);
        // (Its large 1 to 4, its numbers 1 to 3, an arrow and a turn.)
        check(signs >= 30 && inRange == signs && pictures.size() == 9, "t0a0's numbers and signs are the map's own sprites");
        // (All but one: the {MED#S2 at 1489 484 -26 hangs in the air, with
        // nothing within twenty units -- the game shows nothing there.)
        check(walled == signs - 1, "... each on a face of the world the converter found");
        // Near the first large number: it is put on its wall.
        g.player.origin[0] = fxFromInt(492);
        g.player.origin[1] = fxFromInt(880);
        g.player.origin[2] = fxFromInt(-43);
        for (int n = 0; n < 5; ++n)
            g.frame();
        int placed = 0, onTheirWall = 0, lying = 0;
        for (int i = 0; i < kMaxDecals; ++i)
        {
            const Decal &d = g.actors.decals[i];
            if (!d.active || d.picture != kDecalSign)
                continue;
            ++placed;
            std::printf("test_incident: a sign at %d %d %d facing %d %d %d, %d across, turned %d/64%s\n",
                        fxToInt(d.at[0]), fxToInt(d.at[1]), fxToInt(d.at[2]), d.normal[0], d.normal[1], d.normal[2],
                        d.half * 2, d.turn & kSignTurnMask, (d.turn & kSignMirror) ? ", flipped" : "");
            // On the very wall the converter found for it.
            for (std::uint32_t r = 0; r < g.view.logicCount; ++r)
            {
                const LogicRecord &mark = g.view.logic[r];
                if (mark.kind != static_cast<std::uint8_t>(LogicKind::Mark) || mark.extra[0] != kDecalSign ||
                    !(mark.extra[3] & 1u))
                    continue;
                const fx gap[3] = {mark.move[0] - d.at[0], mark.move[1] - d.at[1], mark.move[2] - d.at[2]};
                if (fxLength(gap) > fxFromInt(8))
                    continue;
                const std::int64_t facing = static_cast<std::int64_t>(mark.mins[0]) * d.normal[0] +
                                            static_cast<std::int64_t>(mark.mins[1]) * d.normal[1] +
                                            static_cast<std::int64_t>(mark.mins[2]) * d.normal[2];
                onTheirWall += facing > static_cast<std::int64_t>(16384) * kFxOne * 99 / 100;
                lying += (d.turn & (kSignTurnMask | kSignMirror)) == ((mark.extra[3] >> 1) & (kSignTurnMask | kSignMirror));
                break;
            }
        }
        check(placed > 0, "... and those near the player are on their walls");
        check(onTheirWall == placed && lying == placed, "... the walls the converter found, lying as their textures do");
        // One still on its wall is not looked for again at the next look
        // (marksNear, every half second): moved a little along its wall, it
        // is left there, and no other is put where it was found.
        int moved = -1;
        for (int i = 0; i < kMaxDecals && moved < 0; ++i)
            moved = g.actors.decals[i].active && g.actors.decals[i].picture == kDecalSign ? i : -1;
        if (moved >= 0)
        {
            Decal &d = g.actors.decals[moved];
            int along = 0;
            for (int k = 1; k < 3; ++k)
                along = std::abs(d.normal[k]) < std::abs(d.normal[along]) ? k : along;
            d.at[along] += fxFromInt(4);
            const fx nudged = d.at[along];
            auto signsUp = [&]() {
                int n = 0;
                for (const Decal &one : g.actors.decals)
                    n += one.active && one.picture == kDecalSign;
                return n;
            };
            const int had = signsUp();
            hldata::detail::marksNear(g.logic, g.player);
            check(signsUp() == had && d.active && d.at[along] == nudged,
                  "... and one still on its wall is not looked for again");
        }
    }

    /// c1a0d's suit, taken: it says its whole logon (!HEV_AAx), at once and
    /// at the suit's volume, with no pickup sound; and nothing more until
    /// that is said.
    void testSuitLogon(Game &g)
    {
        int suit = -1;
        for (int i = 0; i < g.actors.count && suit < 0; ++i)
        {
            if (g.actors.states[i].kind == static_cast<std::uint8_t>(ActorKind::Item) &&
                g.actors.states[i].item == static_cast<std::uint8_t>(ItemKind::Suit))
                suit = i;
        }
        check(suit >= 0, "c1a0d has the suit");
        if (suit < 0)
            return;
        const std::uint32_t word = g.actors.records[suit].item;
        const int line = itemSuitLine(word);
        int words = -1;
        if (line >= 0 && line < static_cast<int>(g.view.sentenceCount))
            words = g.view.sentences[line].wordCount;
        std::printf("test_incident: c1a0d's suit says line %d (%d words)\n", line, words);
        check(line >= kSuitLines && !(word & kItemSuitShort) && words == 19,
              "... cooked with its whole logon: !HEV_AAx's ten words, and a pause at each comma");
        g.drain();
        g.player.inv.have &= ~kHaveSuit;
        const bool taken = itemPickUp(g.logic, g.player, suit);
        int said = 0, others = 0;
        for (int i = 0; i < g.heard.count; ++i)
        {
            const SoundEvent &e = g.heard.events[i];
            if ((e.flags & kSoundSentence) && e.sound == line && e.volume == 32)
                ++said;
            else if (e.sound == static_cast<std::uint16_t>(CommonSound::GunPickup))
                ++others;
        }
        check(taken && (g.player.inv.have & kHaveSuit) && said == 1 && others == 0,
              "taken, it says its logon at the suit's volume, and nothing is picked up to be heard");
        check(g.player.suit.waitMs >= 30000, "... and the suit says nothing else until that is said");
        g.drain();
    }

    /// c1a0d: those sitting are on their seats (func_walls, at -252), not on
    /// the floor under them (-288) with their legs through it; and the suit
    /// is down on the floor of its case (-280), too low a place for the
    /// player's box -- the game drops both in a small box, onto brushes too.
    void testPlacedOnWhatIsUnder(const char *dir)
    {
        const std::unique_ptr<Game> game = load(dir, "c1a0d");
        if (game == nullptr)
            return;
        Game &g = *game;
        int sitters = 0, seated = 0;
        bool suit = false;
        for (int i = 0; i < g.actors.count; ++i)
        {
            const ActorState &a = g.actors.states[i];
            const int z = fxToInt(a.pos[2]);
            if (a.kind == static_cast<std::uint8_t>(ActorKind::Sitter))
            {
                ++sitters;
                seated += z >= -254 && z <= -250;
                std::printf("test_incident: c1a0d's sitter %d at z %d\n", i, z);
            }
            if (a.kind == static_cast<std::uint8_t>(ActorKind::Item) && fxToInt(a.pos[0]) == -3648 &&
                fxToInt(a.pos[1]) == 960)
            {
                std::printf("test_incident: c1a0d's suit at z %d\n", z);
                suit = z >= -282 && z <= -278;
            }
        }
        check(sitters == 2 && seated == 2, "c1a0d's two who sit are on their seats");
        check(suit, "... and the suit is on the floor of its case");
        testSuitLogon(g);
        // The scientist at the cart walks to it across a floor of grates
        // (func_walls over a pit): he stays on them, not in the pit under
        // them with his head at the player's feet.
        const std::uint32_t hash = nameHash("cartguy");
        int cart = -1;
        for (int i = 0; i < g.actors.count; ++i)
        {
            if (g.actors.states[i].name != 0 && g.view.nameHashes[g.actors.states[i].name] == hash)
                cart = i;
        }
        check(cart >= 0, "c1a0d has the scientist at the cart");
        if (cart < 0)
            return;
        // (His trigger: walked into by the player.)
        logicFire(g.logic, g.player, static_cast<std::uint16_t>(nameOf(g, "cartstudy")), -1, kUseOn, 0);
        int lowest = 0;
        for (int n = 0; n < 30 * 40; ++n)
        {
            g.frame();
            const int zNow = fxToInt(g.actors.states[cart].pos[2]);
            lowest = std::min(lowest, zNow);
        }
        const ActorState &a = g.actors.states[cart];
        std::printf("test_incident: c1a0d's cart scientist at %d %d %d, lowest %d\n", fxToInt(a.pos[0]), fxToInt(a.pos[1]),
                    fxToInt(a.pos[2]), lowest);
        check(lowest >= -290, "... and the scientist at the cart walks on its grates, not under them");
    }

    /// The microwave of c1a0d: five presses, and it goes.
    void testMicrowave(const char *dir)
    {
        const std::unique_ptr<Game> game = load(dir, "c1a0d");
        check(game != nullptr, "the microwave's map cooks");
        if (game == nullptr)
            return;
        Game &g = *game;
        const LevelView &v = g.view;
        for (int n = 0; n < 30; ++n)
            g.frame();
        // Its buttons: each fires the multisource that is the next one's
        // master (beep1ms .. beep5ms); the first has none.
        int marks = 0;
        for (std::uint32_t i = 0; i < v.logicCount; ++i)
            marks += v.logic[i].kind == static_cast<std::uint8_t>(LogicKind::Mark);
        check(marks >= 9, "the marks it leaves are in the level, waiting");
        auto live = [&]()
        {
            int count = 0;
            for (const Decal &decal : g.actors.decals)
                count += decal.active;
            return count;
        };
        const int before = live();
        int presses = 0;
        bool broke = false;
        const int sentences = g.sentencesHeard;
        // Pressed as the player presses: USE from in front of it, which finds
        // whatever it finds. The five are one box, each locked until the one
        // before it fires -- the first of them in the map's order is the one
        // to take, and once pressed it has gone into the wall.
        const fx at[3] = {fxFromInt(-2158), fxFromInt(1210), fxFromInt(-238)};
        const fx eye[3] = {fxFromInt(-2190), fxFromInt(1178), fxFromInt(-230)};
        fx forward[3] = {at[0] - eye[0], at[1] - eye[1], at[2] - eye[2]};
        const fx length = fxLength(forward);
        for (fx &k : forward)
            k = static_cast<fx>((static_cast<std::int64_t>(k) << kFxShift) / length);
        for (int step = 1; step <= 5; ++step)
        {
            char name[16];
            std::snprintf(name, sizeof(name), "beep%dms", step);
            const int target = nameOf(g, name);
            const int button = logicFindUsable(g.logic, eye, forward);
            if (button < 0 || v.logic[button].kind != static_cast<std::uint8_t>(LogicKind::Button) ||
                v.logic[button].target != target || target == 0)
            {
                std::printf("test_incident: press %d does not find the button that fires %s\n", step, name);
                continue;
            }
            ++presses;
            logicUse(g.logic, g.player, button, -1, kUseSet);
            for (int n = 0; n < 60; ++n)
            {
                logicTick(g.logic, g.player, 33);
                broke = broke || g.logic.brokeCount > 0;
                g.logic.brokeCount = 0;
                g.drain();
            }
        }
        std::printf("test_incident: the microwave: %d of 5 buttons pressed, %d marks left, %s, %d sentences\n", presses,
                    live() - before, broke ? "the stew burst" : "nothing burst", g.sentencesHeard - sentences);
        check(presses == 5, "its five buttons are pressed in turn, from where the player stands");
        check(g.sentencesHeard > sentences, "... and the scientist by it says what he says");
        check(live() - before >= 3, "after the fifth press its marks are on the wall");
        check(broke, "... and what was in it has burst");
    }
    // c1a1's lift that falls: three scientists stand in its cab on a floor
    // that cannot be seen and breaks when the call button is pressed; they
    // fall the length of the shaft, and what is at the bottom of it kills
    // them. (They used to be left standing in the air beside the ladder.)
    void testFallingLift(const char *dir)
    {
        const std::unique_ptr<Game> game = load(dir, "c1a1");
        check(game != nullptr, "c1a1 cooks");
        if (game == nullptr)
            return;
        Game &g = *game;
        int riders[3] = {-1, -1, -1}, found = 0;
        for (int i = 0; i < g.actors.count && found < 3; ++i)
        {
            const ActorState &actor = g.actors.states[i];
            if (actor.active && actor.kind == static_cast<std::uint8_t>(ActorKind::Scientist) &&
                std::abs(fxToInt(actor.pos[0]) - 728) < 80 && std::abs(fxToInt(actor.pos[1]) - 2112) < 80 &&
                fxToInt(actor.pos[2]) > 400)
                riders[found++] = i;
        }
        check(found == 3, "three scientists are in the cab at the top of the shaft");
        const int manager = nameOf(g, "dethvmm");
        check(manager != 0, "the button's chain is in the level");
        if (found != 3 || manager == 0)
            return;
        // (The player well out of it, on the top floor.)
        g.player.origin[0] = fxFromInt(1120);
        g.player.origin[1] = fxFromInt(2112);
        g.player.origin[2] = fxFromInt(836);
        for (int n = 0; n < 30; ++n)
            g.frame();
        bool stood = true;
        int floorZ[3];
        for (int r = 0; r < 3; ++r)
        {
            const ActorState &actor = g.actors.states[riders[r]];
            floorZ[r] = fxToInt(actor.pos[2]);
            stood = stood && actor.groundMover >= 0 && !actor.airborne && floorZ[r] >= 570 && floorZ[r] <= 576;
        }
        std::printf("test_incident: the lift's three stand at %d, %d, %d\n", floorZ[0], floorZ[1], floorZ[2]);
        check(stood, "before the button they stand on the cab's floor, which is a brush");
        logicFire(g.logic, g.player, static_cast<std::uint16_t>(manager), -1, kUseToggle, 0);
        int fell = -1, gone = -1;
        for (int n = 0; n < 30 * 6 && gone < 0; ++n)
        {
            g.frame();
            bool allLow = true, allDead = true;
            for (int r = 0; r < 3; ++r)
            {
                const ActorState &actor = g.actors.states[riders[r]];
                allLow = allLow && (!actor.active || fxToInt(actor.pos[2]) < 0);
                allDead = allDead && (!actor.active || actor.ai >= kAiDying);
            }
            if (allLow && fell < 0)
                fell = n;
            if (allDead)
                gone = n;
        }
        std::printf("test_incident: they are past the bottom floor %.1f s after the button, and dead at %.1f s\n",
                    fell / 30.0, gone / 30.0);
        check(fell > 0 && fell < 75, "the floor gone, they fall down the shaft");
        check(gone > 0 && gone < 105, "... and do not live through what is at the bottom");
    }
    // c1a1b's valve: a wheel that turns when it is used (a func_rot_button)
    // and then lets the water in -- a train of water that slides up the
    // tunnels, a gate that rises, a current switched on. (The wheel used to
    // do nothing; the water, had it moved, was not water; the current was
    // not in the level at all.)
    void testValve(const char *dir)
    {
        const std::unique_ptr<Game> game = load(dir, "c1a1b");
        check(game != nullptr, "c1a1b cooks");
        if (game == nullptr)
            return;
        Game &g = *game;
        const LevelView &v = g.view;
        int wheel = -1, water = -1, gate = -1, pushes = 0, push = -1;
        for (std::uint32_t i = 0; i < v.logicCount; ++i)
        {
            const LogicRecord &record = v.logic[i];
            const auto kind = static_cast<LogicKind>(record.kind);
            if (kind == LogicKind::Button && record.target == nameOf(g, "water_doormm"))
                wheel = static_cast<int>(i);
            if (kind == LogicKind::Train && record.name == nameOf(g, "water_door_move3"))
                water = static_cast<int>(i);
            if (kind == LogicKind::Door && record.name == nameOf(g, "water_door"))
                gate = static_cast<int>(i);
            if (kind == LogicKind::TriggerPush && record.name == nameOf(g, "water_door_current"))
            {
                ++pushes;
                push = static_cast<int>(i);
            }
        }
        check(wheel >= 0 && (v.logic[wheel].flags & kLogicTurns), "the valve's wheel is in the level, as a button that turns");
        check(water >= 0 && v.logic[water].brush != kNoBrush && v.brushes[v.logic[water].brush].kind == static_cast<std::uint8_t>(static_cast<std::int8_t>(kContentsWater)),
              "the train the wheel sets moving is water");
        check(gate >= 0 && pushes == 6, "the gate and the six parts of the current are there");
        if (wheel < 0 || water < 0 || gate < 0 || push < 0)
            return;
        // Stood at the wheel: dry, and the current not yet running.
        auto stand = [&]()
        {
            g.player.origin[0] = fxFromInt(2380);
            g.player.origin[1] = fxFromInt(-1161);
            g.player.origin[2] = fxFromInt(-382);
            for (fx &c : g.player.velocity)
                c = 0;
        };
        stand();
        for (int n = 0; n < 10; ++n)
            g.frame();
        const BrushState &block = g.brushStates[v.logic[water].brush];
        const BrushState &disc = g.brushStates[v.logic[wheel].brush];
        const fx waterZ = block.pos[2];
        check(g.player.waterLevel <= 1 && g.states[push].running, "before: no more than ankle deep, and no current");
        // USE finds the wheel from there.
        const fx eye[3] = {g.player.origin[0], g.player.origin[1], g.player.origin[2] + g.player.viewHeight};
        const fx ahead[3] = {kFxOne, 0, 0};
        check(logicFindUsable(g.logic, eye, ahead) == wheel, "USE, stood before it, is the wheel");
        logicUse(g.logic, g.player, wheel, -1, kUseToggle);
        // It turns a quarter in under two seconds, and only then lets go.
        int turned = -1;
        for (int n = 0; n < 90 && turned < 0; ++n)
        {
            stand();
            g.frame();
            if (g.states[wheel].move == MoveState::AtTop)
                turned = n;
        }
        std::uint16_t most = 0;
        for (int a = 0; a < 3; ++a)
            most = std::max(most, disc.angles[a]);
        std::printf("test_incident: the wheel is round %.1f s after it is used, turned %d degrees\n", turned / 30.0,
                    static_cast<int>(most) * 360 / 65536);
        check(turned >= 48 && turned <= 60 && most > 16000 && most < 16800, "the wheel turns its quarter in 1.8 seconds");
        // Then the water comes: up the tunnel, over the player's head.
        int deep = -1;
        for (int n = 0; n < 300 && deep < 0; ++n)
        {
            stand();
            g.frame();
            if (g.player.waterLevel == 3)
                deep = n;
        }
        for (int n = 0; n < 240; ++n)
        {
            stand();
            g.frame();
        }
        std::printf("test_incident: the water is over the player's head %.1f s later; it has risen %d units, come %d along\n",
                    deep / 30.0, fxToInt(block.pos[2] - waterZ), fxToInt(block.pos[0]) - 2676);
        check(deep > 0, "the water rises over whoever stands at the wheel");
        check(fxToInt(block.pos[2] - waterZ) == 165 && fxToInt(block.pos[0]) == 1776, "... all the way to the end of its path");
        check(g.states[gate].move != MoveState::AtBottom, "the gate has risen");
        check(!g.states[push].running, "the current is running");
        // ... and carries whoever is in it.
        const LogicRecord &current = v.logic[push];
        for (int a = 0; a < 3; ++a)
            g.player.origin[a] = fxFromInt((current.mins[a] + current.maxs[a]) / 2);
        const fx before[3] = {g.player.origin[0], g.player.origin[1], g.player.origin[2]};
        // (The current is what they are carried by in their own move, as
        // the game's base velocity: the logic says it, the move does it.)
        for (int n = 0; n < 15; ++n)
        {
            logicTick(g.logic, g.player, 33);
            playerMove(g.player, MoveCommand(), g.move, kPlayerTick);
        }
        const fx moved[3] = {g.player.origin[0] - before[0], g.player.origin[1] - before[1], 0};
        const std::int64_t along = static_cast<std::int64_t>(moved[0]) * current.move[0] +
                                   static_cast<std::int64_t>(moved[1]) * current.move[1];
        std::printf("test_incident: half a second in the current moves them %d units\n", fxToInt(fxLength(moved)));
        check(fxLength(moved) > fxFromInt(10) && along > 0, "whoever is in the current is carried the way it runs");
    }
} // namespace

namespace
{
    int actorNamed(const Game &g, const char *name)
    {
        const std::uint32_t hash = nameHash(name);
        for (int i = 0; i < g.actors.count; ++i)
        {
            if (g.actors.states[i].active && g.actors.states[i].nameHash == hash)
                return i;
        }
        return -1;
    }

    /// c1a2b's scenes end as the game's do: the zombie that bursts through
    /// the window lands on the floor below it; the one that breaks the wall
    /// comes for the player; the scientist hanging in the shaft falls, and is
    /// a body at the end of it.
    void testScenes(const char *dir)
    {
        auto g = load(dir, "c1a2b");
        check(g != nullptr, "c1a2b loads");
        if (g == nullptr)
            return;
        const int jumper = actorNamed(*g, "jumperz"), breakout = actorNamed(*g, "breakout"),
                  cliff = actorNamed(*g, "cliff");
        check(jumper >= 0 && breakout >= 0 && cliff >= 0, "its zombies and the dangling scientist are there");
        if (jumper < 0 || breakout < 0 || cliff < 0)
            return;
        // The player in the room the window and the wall give onto.
        g->player.origin[0] = fxFromInt(590);
        g->player.origin[1] = fxFromInt(-1634);
        g->player.origin[2] = fxFromInt(420);
        for (int f = 0; f < 30; ++f)
            g->frame();
        logicEnqueue(g->logic, static_cast<std::uint16_t>(nameOf(*g, "zombie")), 0, kUseToggle, -1, 0);
        logicEnqueue(g->logic, static_cast<std::uint16_t>(nameOf(*g, "dangler")), 0, kUseToggle, -1, 0);
        bool rose = false;
        for (int f = 0; f < 12 * 30; ++f)
        {
            g->frame();
            g->player.health = 100; // (not the point here)
            // (The player firing now and then: the game's monsters come out
            // of a scene idle, and go for what they see or hear.)
            if (f % 30 == 0)
                aiWeaponVolume(g->logic, kNormalGunVolume);
            rose = rose || g->actors.states[breakout].ai != kAiIdle;
            if (std::getenv("HLDS_AI_TRACE") != nullptr && f % 15 == 0)
            {
                const ActorState &b = g->actors.states[breakout];
                const AiMonster *m = aiFind(g->actors, breakout);
                std::printf("  breakout f=%d ai=%d script=%d phase=%d st=%d sched=%s enemy=%d pos=%d %d %d yaw=%u leaf=%d pleaf=%d\n", f, b.ai, b.script,
                            b.scriptPhase, m ? m->state : -1, m && m->schedule ? m->schedule->name : "-", m ? m->enemy : -9,
                            fxToInt(b.pos[0]), fxToInt(b.pos[1]), fxToInt(b.pos[2]), b.yaw, m ? m->leaf : -1, g->ai.playerLeaf);
            }
        }
        const ActorState &j = g->actors.states[jumper];
        check(!j.airborne && fxToInt(j.pos[2]) > 370 && fxToInt(j.pos[2]) < 400,
              "the zombie through the window is on the floor below it, not in the air");
        check(rose, "the zombie through the wall comes out for the player");
        const ActorState &c = g->actors.states[cliff];
        check(c.ai == kAiDead && c.frozen, "the scientist in the shaft falls, and is a body where he fell");
    }

    /// c1a3's silo: the scientist who beats on the glass runs off through a
    /// tripmine's beam, and it blows him apart.
    void testTripmine(const char *dir)
    {
        auto g = load(dir, "c1a3");
        check(g != nullptr, "c1a3 loads");
        if (g == nullptr)
            return;
        const int glassman = actorNamed(*g, "glassman");
        check(glassman >= 0, "the scientist behind the glass is there");
        if (glassman < 0)
            return;
        // (The player well away, where nothing reaches them.)
        g->player.origin[0] = fxFromInt(422);
        g->player.origin[1] = fxFromInt(1400);
        g->player.origin[2] = fxFromInt(40);
        for (int f = 0; f < 30; ++f)
            g->frame();
        logicEnqueue(g->logic, static_cast<std::uint16_t>(nameOf(*g, "beatglass")), 0, kUseToggle, -1, 0);
        bool gone = false;
        for (int f = 0; f < 40 * 30 && !gone; ++f)
        {
            g->frame();
            g->player.health = 100;
            const ActorState &a = g->actors.states[glassman];
            gone = !a.active || a.ai >= kAiDying;
        }
        check(gone, "running off, he sets off the tripmine and it kills him");
    }
} // namespace

namespace
{
    /// c1a0d: the suit is behind the glass of its case (a func_door, "step",
    /// that rises when its button is pressed). The glass stops the player
    /// further out than it is drawn (a clip brush in front of it): a brush
    /// passed over by its drawn box alone let the player, stepping up onto
    /// the case's floor against it, into it and through it, and the suit
    /// taken without the button. Walked at with the glass shut, the player
    /// is stopped by it and the suit stays; once the glass is up, it is
    /// theirs.
    void testSuitBehindGlass(const char *dir)
    {
        const std::unique_ptr<Game> game = load(dir, "c1a0d");
        if (game == nullptr)
            return;
        Game &g = *game;
        int suit = -1, glass = -1;
        for (int i = 0; i < g.actors.count && suit < 0; ++i)
            if (g.actors.states[i].kind == static_cast<std::uint8_t>(ActorKind::Item) &&
                g.actors.states[i].item == static_cast<std::uint8_t>(ItemKind::Suit))
                suit = i;
        for (int r = 0; r < g.logic.recordCount; ++r)
        {
            const int brush = g.view.logic[r].brush;
            if (brush >= 0 && brush < static_cast<int>(g.movers.size()) && fxToInt(g.movers[brush].mins[0]) == -3645 &&
                fxToInt(g.movers[brush].mins[1]) == 924)
                glass = r;
        }
        check(suit >= 0 && glass >= 0, "c1a0d: the suit, and the glass of its case");
        if (suit < 0 || glass < 0)
            return;
        const MoverHull &pane = g.movers[g.view.logic[glass].brush];
        std::printf("test_incident: c1a0d's suit case: what stops the player at its glass reaches %d units past the "
                    "box it is drawn in\n",
                    static_cast<int>(pane.pad.value));
        check(pane.pad.value >= 9, "... and the glass's collision is known to reach past its drawn box");

        // Walked at, from the room, on the suit's line.
        auto walkAt = [&](int ticks) -> int
        {
            MoveCommand walk;
            walk.forward = 1;
            walk.forwardXY[0] = -kFxOne;
            walk.forwardXY[1] = 0;
            walk.rightXY[0] = 0;
            walk.rightXY[1] = kFxOne;
            int closest = 1 << 30;
            for (int n = 0; n < ticks; ++n)
            {
                logicTick(g.logic, g.player, 33);
                g.logic.viewTurn = 0;
                monstersTick(g.logic, g.player, 33);
                playerMove(g.player, walk, g.move, kPlayerTick);
                g.drain();
                closest = std::min(closest, fxToInt(g.player.origin[0]));
            }
            return closest;
        };
        g.player.inv.have &= ~kHaveSuit;
        g.player.origin[0] = fxFromInt(-3560);
        g.player.origin[1] = g.actors.states[suit].pos[1];
        g.player.origin[2] = fxFromInt(-260);
        for (fx &c : g.player.velocity)
            c = 0;
        const int shut = walkAt(90);
        std::printf("test_incident: walked at the shut glass for three seconds: stopped at x %d (its face, the "
                    "player's half off: %d), the suit %s\n",
                    shut, fxToInt(pane.maxs[0]) + 16, (g.player.inv.have & kHaveSuit) ? "TAKEN" : "still there");
        check(shut >= fxToInt(pane.maxs[0]) + 16 && g.logic.states[glass].move == MoveState::AtBottom,
              "c1a0d: the shut glass of the suit's case stops the player, stepping up to it or not");
        check(!(g.player.inv.have & kHaveSuit) && g.actors.states[suit].active,
              "... and the suit cannot be taken through it");

        // Its button pressed: the glass rises, and the suit is theirs.
        logicFire(g.logic, g.player, static_cast<std::uint16_t>(nameOf(g, "step")), -1, kUseToggle, 0);
        for (int n = 0; n < 150; ++n)
            g.frame();
        walkAt(90);
        std::printf("test_incident: the button pressed, the glass %s; walked at again: the suit %s\n",
                    g.logic.states[glass].move == MoveState::AtTop ? "up" : "NOT UP",
                    (g.player.inv.have & kHaveSuit) ? "taken" : "STILL THERE");
        check(g.logic.states[glass].move == MoveState::AtTop && (g.player.inv.have & kHaveSuit),
              "... and once its button has raised the glass, the suit is taken");
    }

    /// What lies about is taken from as far off as the game's boxes allow:
    /// a weapon 24 either way of where it lies, an item 17, with the unit
    /// the engine puts round the player. hldemo2's grenades, in a low cubby
    /// the player cannot step into, are taken by a crouch in front of it
    /// (37 units off) -- and not from a step further back.
    void testPickUpReach(const char *dir)
    {
        auto grenadeAt = [](Game &g, int x) -> int
        {
            int best = -1;
            for (int i = 0; i < g.actors.count; ++i)
            {
                const ActorState &a = g.actors.states[i];
                if (a.active && a.kind == static_cast<std::uint8_t>(ActorKind::Item) &&
                    a.item == static_cast<std::uint8_t>(ItemKind::Grenades) &&
                    (best < 0 || std::abs(fxToInt(a.pos[0]) - x) < std::abs(fxToInt(g.actors.states[best].pos[0]) - x)))
                    best = i;
            }
            return best;
        };
        auto tryFrom = [&](int y, bool &found, double &lies) -> bool
        {
            const std::unique_ptr<Game> game = load(dir, "hldemo2");
            found = false;
            if (game == nullptr)
                return false;
            Game &g = *game;
            const int grenade = grenadeAt(g, 2388);
            found = grenade >= 0;
            if (!found)
                return false;
            const ActorState &a = g.actors.states[grenade];
            lies = a.pos[2] / 4096.0;
            g.player.ducked = true;
            g.player.origin[0] = a.pos[0];
            g.player.origin[1] = fxFromInt(y);
            g.player.origin[2] = fxFromInt(160) + kCrouchedFeet;
            const bool room = positionFree(g.move, true, g.player.origin);
            itemsTouch(g.logic, g.player);
            return room && !g.actors.states[grenade].active;
        };
        bool found = false;
        double lies = 0;
        const bool near = tryFrom(704, found, lies);
        check(found, "hldemo2: its grenades in their cubby");
        if (!found)
            return;
        const bool far = tryFrom(712, found, lies);
        std::printf("test_incident: hldemo2's grenade lies at z %.2f (the shelf, 168); crouched 37 units off: %s; "
                    "45 off: %s\n",
                    lies, near ? "taken" : "NOT TAKEN", far ? "TAKEN" : "left");
        check(std::fabs(lies - 168) < 1, "... lying on their shelf, where the game drops them (a point)");
        check(near && !far, "... taken by a crouch in front of it, as in the game; not from a step back");
    }

    /// Blue Shift's first pistol (ba_security2): an unseen weapon on the
    /// counter of the range, given by the guard. From the nearest place a
    /// player stands, it is taken.
    void testBlueShiftPistol(const std::string &bshift)
    {
        const GameId was = activeGame;
        activeGame = kGameBlueShift;
        if (const std::unique_ptr<Game> game = load(bshift.c_str(), "ba_security2"))
        {
            Game &g = *game;
            int pistol = -1;
            for (int i = 0; i < g.actors.count && pistol < 0; ++i)
                pistol = g.actors.states[i].active && g.actors.states[i].kind == static_cast<std::uint8_t>(ActorKind::Item) &&
                                 g.actors.states[i].item == static_cast<std::uint8_t>(ItemKind::Glock)
                             ? i
                             : -1;
            check(pistol >= 0, "ba_security2: the pistol the guard gives");
            if (pistol >= 0)
            {
                const ActorState &gun = g.actors.states[pistol];
                const int lay = fxToInt(gun.pos[2]);


                // (The guard puts it on the counter: the tray under it, an
                // unseen train, lifts it from 412 to 440 -- to where the
                // player takes it.)
                logicFire(g.logic, g.player, static_cast<std::uint16_t>(nameOf(g, "drop_gun")), -1, kUseToggle, 0);
                for (int n = 0; n < 30; ++n)
                    g.frame();
                std::printf("test_incident: ba_security2's pistol lies at z %d on its tray, lifted to %d\n", lay,
                            fxToInt(gun.pos[2]));
                check(lay == 416 && fxToInt(gun.pos[2]) >= 440, "... on its tray, as the game drops it, and lifted with it");
                // The nearest spot round it where a player stands (on what
                // is under them), of sixteen ways out.
                fx best[3] = {0, 0, 0};
                int bestReach = 1 << 30;
                for (int way = 0; way < 16; ++way)
                {
                    fx sine, cosine;
                    fxSinCos(static_cast<std::uint16_t>(way * 4096), sine, cosine);
                    for (int d = 16; d <= 64; d += 2)
                    {
                        // (From above the counter, if it is in the way.)
                        Trace t;
                        t.startSolid = true;
                        for (int up = 40; up <= 160 && t.startSolid; up += 8)
                        {
                            const fx from[3] = {gun.pos[0] + cosine * d, gun.pos[1] + sine * d, gun.pos[2] + fxFromInt(up)};
                            const fx to[3] = {from[0], from[1], from[2] - fxFromInt(240)};
                            t = traceAll(g.move, false, from, to);
                        }
                        // (On the floor beside it: not up on the counter.)
                        if (t.startSolid || t.fraction >= kFractionOne || t.endPos[2] - kStandingFeet > gun.pos[2] + fxFromInt(8))
                            continue;
                        const int reach = std::max(std::abs(fxToInt(t.endPos[0] - gun.pos[0])),
                                                   std::abs(fxToInt(t.endPos[1] - gun.pos[1])));
                        if (reach < bestReach)
                        {
                            bestReach = reach;
                            for (int k = 0; k < 3; ++k)
                                best[k] = t.endPos[k];
                        }
                        break;
                    }
                }
                // (The one on the counter the player sees: a monster_generic
                // named "pistol", shown by drop_gun.)
                const int propName = nameOf(g, "pistol");
                int prop = -1;
                for (int i = 0; i < g.actors.count && prop < 0; ++i)
                    prop = propName != 0 && g.actors.states[i].name == propName ? i : -1;
                check(prop >= 0 && g.actors.states[prop].active, "... and the pistol shown on the counter is there");
                for (int k = 0; k < 3; ++k)
                    g.player.origin[k] = best[k];
                g.player.ducked = false;
                itemsTouch(g.logic, g.player);
                const bool taken = !g.actors.states[pistol].active;
                // Taken, it takes away the one shown (its killtarget).
                for (int n = 0; n < 3; ++n)
                    g.frame();
                check(prop >= 0 && !g.actors.states[prop].active,
                      "... and, taken, the one shown on the counter goes (killtarget)");
                std::printf("test_incident: ba_security2's pistol at %d %d %d; nearest a player stands: %d across (at "
                            "%d %d %d); %s\n",
                            fxToInt(gun.pos[0]), fxToInt(gun.pos[1]), fxToInt(gun.pos[2]), bestReach, fxToInt(best[0]),
                            fxToInt(best[1]), fxToInt(best[2]), taken ? "taken" : "NOT TAKEN");
                check(bestReach < (1 << 30) && taken, "... is taken from where the player stands beside it");
            }
        }
        activeGame = was;
    }

    /// Blue Shift's start (ba_tram1): the player is put down on the suit,
    /// inside a teleport to the tram. In the game the suit is taken first --
    /// the head-up display and the flashlight are there from the first
    /// frame of the ride.
    void testBlueShiftStart(const std::string &bshift)
    {
        const GameId was = activeGame;
        activeGame = kGameBlueShift;
        const std::unique_ptr<Game> game = load(bshift.c_str(), "ba_tram1");
        if (game != nullptr)
        {
            Game &g = *game;
            g.player.origin[0] = fxFromInt(80);
            g.player.origin[1] = fxFromInt(-304);
            g.player.origin[2] = fxFromInt(3126);
            for (int n = 0; n < 3; ++n)
                g.frame();
            std::printf("test_incident: ba_tram1, three frames in: at %d %d %d, the suit %s\n",
                        fxToInt(g.player.origin[0]), fxToInt(g.player.origin[1]), fxToInt(g.player.origin[2]),
                        (g.player.inv.have & kHaveSuit) ? "taken" : "NOT TAKEN");
            check(fxToInt(g.player.origin[2]) < 2000, "ba_tram1: the teleport puts the player in the tram");
            check((g.player.inv.have & kHaveSuit) != 0, "... with the suit they were put down on");
        }
        activeGame = was;
    }

    /// Blue Shift's ba_security2: Barney's vest and helmet on their shelf in
    /// the locker room. Where the game has them come to rest (its log,
    /// tools/ref/diag/bs_sec2_uniform.txt): the vest where the map put it,
    /// at z 220, the helmet dropped from 263 to 260.03 -- and each lying as
    /// its model's first sequence has it, which has no "idle".
    void testBlueShiftUniform(const std::string &bshift)
    {
        const GameId was = activeGame;
        activeGame = kGameBlueShift;
        const std::unique_ptr<Game> game = load(bshift.c_str(), "ba_security2");
        if (game != nullptr)
        {
            Game &g = *game;
            for (int n = 0; n < 3; ++n)
                g.frame();
            double vest = -1, helmet = -1;
            int posed = 0;
            for (int i = 0; i < g.actors.count; ++i)
            {
                const ActorState &a = g.actors.states[i];
                if (!a.active || a.kind != static_cast<std::uint8_t>(ActorKind::Item))
                    continue;
                const auto kind = static_cast<ItemKind>(a.item);
                if (kind != ItemKind::ArmorVest && kind != ItemKind::Helmet)
                    continue;
                (kind == ItemKind::ArmorVest ? vest : helmet) = a.pos[2] / 4096.0;
                const ModelView *model = actorModel(g.actors, a);
                posed += model != nullptr && model->header->clipCount != 0;
            }
            std::printf("test_incident: ba_security2's vest at z %.2f (the game 220.00), helmet at %.2f (260.03)\n",
                        vest, helmet);
            check(std::fabs(vest - 220) < 1 && std::fabs(helmet - 260.03) < 1,
                  "ba_security2: the vest and helmet lie on their shelf where the game has them");
            check(posed == 2, "... each with a clip to lie as (its first sequence)");
        }
        activeGame = was;
    }

    /// Blue Shift's env_renders of the normal mode (an amount of 0, which
    /// the game takes no notice of in that mode): ba_security2's gun on the
    /// floor, a model unseen until "drop_gun"; ba_tram1's bottom of the lift
    /// shaft, a brush unseen until "bottomslide".
    void testBlueShiftRender(const std::string &bshift)
    {
        const GameId was = activeGame;
        activeGame = kGameBlueShift;
        if (const std::unique_ptr<Game> game = load(bshift.c_str(), "ba_security2"))
        {
            Game &g = *game;
            g.frame();
            const int name = nameOf(g, "pistol");
            int gun = -1;
            for (int i = 0; i < g.actors.count && gun < 0; ++i)
                gun = g.actors.states[i].active && g.actors.states[i].name == name ? i : -1;
            check(gun >= 0, "ba_security2's gun on the floor");
            if (gun >= 0)
            {
                const bool before = (g.actors.states[gun].light & kActorLightUnseen) != 0;
                logicFire(g.logic, g.player, static_cast<std::uint16_t>(nameOf(g, "drop_gun")), -1, kUseToggle, 0);
                g.frame();
                const bool after = (g.actors.states[gun].light & kActorLightUnseen) != 0;
                std::printf("test_incident: ba_security2's gun %s, then after drop_gun %s\n", before ? "unseen" : "SEEN",
                            after ? "STILL UNSEEN" : "seen");
                check(before && !after, "ba_security2: the gun is unseen until its env_render shows it");
            }
        }
        if (const std::unique_ptr<Game> game = load(bshift.c_str(), "ba_tram1"))
        {
            Game &g = *game;
            g.frame();
            const int name = nameOf(g, "MonoRenderBottom");
            int brush = -1;
            for (std::uint32_t i = 0; i < g.view.logicCount && brush < 0; ++i)
                brush = g.view.logic[i].name == name && g.view.logic[i].brush != kNoBrush ? g.view.logic[i].brush : -1;
            check(brush >= 0, "ba_tram1's bottom of the lift shaft");
            if (brush >= 0)
            {
                const int before = g.brushStates[brush].look;
                logicFire(g.logic, g.player, static_cast<std::uint16_t>(nameOf(g, "bottomslide")), -1, kUseToggle, 0);
                g.frame();
                std::printf("test_incident: ba_tram1's MonoRenderBottom look %d, then after bottomslide %d\n", before,
                            g.brushStates[brush].look);
                check(before == kBrushUnseen && g.brushStates[brush].look == 0,
                      "ba_tram1: the shaft's bottom is unseen until its env_render shows it");
            }
        }
        activeGame = was;
    }

    /// Blue Shift's ba_security2 lift by the monitor room: its button
    /// (master mst_elev_buttons) fires the relay elevator_up, ON, into the
    /// button_target elevator_relay, which fires mgr_elevator_up: doors shut,
    /// the lift (a func_train between two corners) goes up 304 units. As the
    /// game's log of it (tools/ref/diag/bs_sec2_elevator.txt) has it.
    void testBlueShiftLift(const std::string &bshift)
    {
        const GameId was = activeGame;
        activeGame = kGameBlueShift;
        if (const std::unique_ptr<Game> game = load(bshift.c_str(), "ba_security2"))
        {
            Game &g = *game;
            auto recordNamed = [&](const char *name)
            {
                const int id = nameOf(g, name);
                for (std::uint32_t i = 0; i < g.view.logicCount; ++i)
                    if (g.view.logic[i].name == id)
                        return static_cast<int>(i);
                return -1;
            };
            for (int n = 0; n < 60; ++n)
                g.frame();
            const int lift = recordNamed("elevator"), relay = recordNamed("elevator_relay"),
                      manager = recordNamed("mgr_elevator_up"), master = recordNamed("mst_elev_buttons");
            check(lift >= 0 && relay >= 0 && manager >= 0 && master >= 0, "ba_security2's lift and its relays");
            if (lift >= 0 && relay >= 0 && manager >= 0 && master >= 0)
            {
                const BrushState &car = g.brushStates[g.view.logic[lift].brush];
                const fx bottom = car.pos[2];
                // What the player's USE finds, standing in it facing its button
                // (the game's log: the button, at once).
                g.player.origin[0] = fxFromInt(-448), g.player.origin[1] = fxFromInt(630),
                g.player.origin[2] = fxFromInt(228);
                const fx eye[3] = {g.player.origin[0], g.player.origin[1], g.player.origin[2] + g.player.viewHeight};
                fx sp, cp;
                fxSinCos(static_cast<std::uint16_t>(65536 * 20 / 360), sp, cp);
                const fx forward[3] = {0, -cp, -sp};
                const int found = logicFindUsable(g.logic, eye, forward);
                for (std::uint32_t i = 0; i < g.view.logicCount; ++i)
                {
                    const LogicRecord &r = g.view.logic[i];
                    if (r.kind != static_cast<std::uint8_t>(LogicKind::Button) || r.brush == kNoBrush)
                        continue;
                    const MoverHull &m = g.movers[r.brush];
                    if (std::abs(fxToInt(m.mins[0]) + 455) > 2 || fxToInt(m.mins[2]) > 300)
                        continue;
                    check(found == static_cast<int>(i) && logicMasterAllows(g.logic, found),
                          "ba_security2: USE in the lift finds its button, and it may be pressed");
                }
                logicFire(g.logic, g.player, static_cast<std::uint16_t>(nameOf(g, "elevator_up")), -1, kUseToggle, 0);
                check(g.logic.states[manager].running,
                      "... and its relay, through the button_target, sets the lift's multi_manager going");
                double highest = 0;
                for (int n = 0; n < 30 * 15; ++n)
                {
                    g.frame();
                    highest = std::max(highest, (car.pos[2] - bottom) / 4096.0);
                }
                std::printf("test_incident: ba_security2's lift went up %.1f units (the game 304)\n", highest);
                check(std::fabs(highest - 304) < 1, "ba_security2: called, the lift goes up as the game's");
            }
        }
        activeGame = was;
    }

    /// Blue Shift's ba_security2 firing range: the guard who gives Barney his
    /// pistol (the "wrangler", a monster_generic put at 648 1684 484). The
    /// game drops him to the floor, at 448.03, and he plays his give_gun and
    /// speak where he stands, never moving (tools/ref/diag/bs_sec2_range.txt).
    void testBlueShiftRangeGuard(const std::string &bshift)
    {
        const GameId was = activeGame;
        activeGame = kGameBlueShift;
        if (const std::unique_ptr<Game> game = load(bshift.c_str(), "ba_security2"))
        {
            Game &g = *game;
            g.player.origin[0] = fxFromInt(540), g.player.origin[1] = fxFromInt(1684),
            g.player.origin[2] = fxFromInt(484);
            const int name = nameOf(g, "wrangler");
            int guard = -1;
            for (int i = 0; i < g.actors.count && guard < 0; ++i)
                guard = g.actors.states[i].name == name ? i : -1;
            check(guard >= 0, "ba_security2's range guard");
            if (guard >= 0)
            {
                for (int n = 0; n < 30; ++n)
                    g.frame();
                const ActorState &a = g.actors.states[guard];
                const double start[3] = {a.pos[0] / 4096.0, a.pos[1] / 4096.0, a.pos[2] / 4096.0};
                logicFire(g.logic, g.player, static_cast<std::uint16_t>(nameOf(g, "mgr_give_gun")), -1, kUseToggle, 0);
                double worst = 0;
                for (int n = 0; n < 30 * 15; ++n)
                {
                    g.frame();
                    const double d[3] = {a.pos[0] / 4096.0 - 648, a.pos[1] / 4096.0 - 1684, a.pos[2] / 4096.0 - 448.03};
                    worst = std::max(worst, std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]));
                }
                std::printf("test_incident: ba_security2's range guard starts at %.2f %.2f %.2f (the game 648 1684 "
                            "448.03), yaw %d; through his scenes at most %.1f units off it\n",
                            start[0], start[1], start[2], a.yaw * 360 / 65536, worst);
                check(std::fabs(start[0] - 648) < 1 && std::fabs(start[1] - 1684) < 1 && std::fabs(start[2] - 448.03) < 1,
                      "ba_security2: the range guard stands on the floor where the game has him");
                check(worst < 1, "... and gives the pistol from there");
            }
        }
        activeGame = was;
    }

    /// Blue Shift's ba_tram1: a func_water (*90) whose box takes in a whole
    /// stretch of the tram's way, though its water is elsewhere in it. The
    /// game asks the brush's own shape, and nobody in the tram is ever in
    /// water; asked of its box, the player drowned on the ride.
    void testBlueShiftTramWater(const std::string &bshift)
    {
        const GameId was = activeGame;
        activeGame = kGameBlueShift;
        if (const std::unique_ptr<Game> game = load(bshift.c_str(), "ba_tram1"))
        {
            Game &g = *game;
            g.frame();
            // Above the track at its corners work38 and work39, in that box;
            // and a point the map's own tree has in its water.
            const fx ride1[3] = {fxFromInt(-2808), fxFromInt(72), fxFromInt(96)};
            const fx ride2[3] = {fxFromInt(-2624), fxFromInt(32), fxFromInt(126)};
            const fx water[3] = {fxFromInt(-3340), fxFromInt(4), fxFromInt(1218)};
            std::printf("test_incident: ba_tram1's water: on the ride %d, %d; in it %d\n", pointContents(g.move, ride1),
                        pointContents(g.move, ride2), pointContents(g.move, water));
            check(pointContents(g.move, ride1) == kContentsEmpty && pointContents(g.move, ride2) == kContentsEmpty,
                  "ba_tram1: the tram's way through a func_water's box is not in its water");
            check(pointContents(g.move, water) == kContentsWater, "... and its water is water");
        }
        activeGame = was;
    }

    /// Blue Shift's ba_elevator: the lift the player boards is a stand-in;
    /// as its doors shut (swap_stuff) it is put away in a store room and the
    /// real one is put in the shaft in its place -- both on corners they are
    /// put on, not taken to. Then the real one goes down its shaft with the
    /// player and the two scientists, stopping and shaking, and nobody is
    /// lost on the way (the game is lost only if they die before let_em_die).
    void testBlueShiftElevator(const std::string &bshift)
    {
        const GameId was = activeGame;
        activeGame = kGameBlueShift;
        if (const std::unique_ptr<Game> game = load(bshift.c_str(), "ba_elevator"))
        {
            Game &g = *game;
            auto recordNamed = [&](const char *name)
            {
                const int id = nameOf(g, name);
                for (std::uint32_t i = 0; i < g.view.logicCount; ++i)
                    if (g.view.logic[i].name == id && g.view.logic[i].brush != kNoBrush)
                        return static_cast<int>(i);
                return -1;
            };
            const int lift = recordNamed("elevator"), fake = recordNamed("fake_elevator");
            check(lift >= 0 && fake >= 0, "ba_elevator's lift and its stand-in");
            if (lift >= 0 && fake >= 0)
            {
                // In the stand-in, in the shaft, its button pressed.
                g.player.origin[0] = fxFromInt(-288), g.player.origin[1] = fxFromInt(1408),
                g.player.origin[2] = fxFromInt(3250);
                for (int n = 0; n < 30; ++n)
                    g.frame();
                logicFire(g.logic, g.player, static_cast<std::uint16_t>(nameOf(g, "mgr_elev_start")), -1, kUseToggle, 0);
                const BrushState &car = g.brushStates[g.view.logic[lift].brush];
                const fx built[3] = {car.pos[0], car.pos[1], car.pos[2]};
                double strayed = 0, lowest = 1e9;
                bool swapped = false;
                for (int n = 0; n < 30 * 150 && g.logic.reloadMs < 0; ++n)
                {
                    g.frame();
                    const double x = (car.pos[0] - built[0]) / 4096.0, y = (car.pos[1] - built[1]) / 4096.0;
                    // (In the shaft: its middle on the corners' column, -288 1408.)
                    if (std::fabs(x) > 1 || std::fabs(y) > 1)
                        swapped = true;
                    if (swapped)
                        strayed = std::max(strayed, std::hypot(x - (-288 - 368), y - (1408 - 1040)));
                    lowest = std::min(lowest, g.player.origin[2] / 4096.0);
                }
                std::printf("test_incident: ba_elevator: the lift %s, at most %.1f off its shaft; the player down to z "
                            "%.0f; the game %s\n",
                            swapped ? "put in its shaft" : "NEVER MOVED", strayed, lowest,
                            g.logic.reloadMs < 0 ? "goes on" : "LOST");
                check(swapped && strayed < 1, "ba_elevator: the lift is put in its shaft and keeps to it");
                check(lowest < 2000, "... and takes the player down");
                check(g.logic.reloadMs < 0, "... and nobody in it is lost on the way");
            }
        }
        activeGame = was;
    }

    /// Blue Shift's security monitors: ba_security2's three cameras have the
    /// map's scan lines (sprites/interlace.spr) hung just before them, and
    /// are cooked as monitors -- their picture torn and shaken on a DSi;
    /// ba_canal1's camera, a cut-scene's, has none and is not.
    void testBlueShiftMonitors(const std::string &bshift)
    {
        const GameId was = activeGame;
        activeGame = kGameBlueShift;
        for (const char *map : {"ba_security2", "ba_canal1"})
        {
            const std::unique_ptr<Game> game = load(bshift.c_str(), map);
            if (game == nullptr)
                continue;
            int cameras = 0, monitors = 0;
            for (std::uint32_t i = 0; i < game->view.logicCount; ++i)
            {
                const LogicRecord &r = game->view.logic[i];
                if (r.kind != static_cast<std::uint8_t>(LogicKind::Camera))
                    continue;
                ++cameras;
                monitors += (r.extra[2] & 4u) != 0;
            }
            std::printf("test_incident: %s: %d cameras, %d of them monitors\n", map, cameras, monitors);
            const bool security = std::string(map) == "ba_security2";
            check(cameras > 0 && monitors == (security ? cameras : 0),
                  security ? "ba_security2: its three cameras are monitors" : "ba_canal1: its cut-scene's camera is not");
            if (security)
                continue;
            // The opening's camera follows an unseen train (camera_target),
            // which is kept as a brush so that it rides and is found.
            int camera = -1;
            for (std::uint32_t i = 0; i < game->view.logicCount && camera < 0; ++i)
            {
                if (game->view.logic[i].kind == static_cast<std::uint8_t>(LogicKind::Camera))
                    camera = static_cast<int>(i);
            }
            bool trainFound = false;
            for (std::uint32_t i = 0; camera >= 0 && i < game->view.logicCount; ++i)
            {
                const LogicRecord &r = game->view.logic[i];
                trainFound |= r.kind == static_cast<std::uint8_t>(LogicKind::Train) &&
                              r.name == game->view.logic[camera].target && r.brush != kNoBrush;
            }
            check(trainFound, "ba_canal1: the train its camera looks at is kept as a brush");
        }
        activeGame = was;
    }

    /// Blue Shift's ba_security2, on camera 2's monitor: a worker (gina_push,
    /// a monster_generic of the hologram's shape, her origin her middle)
    /// stands on an unseen platform that rolls beside the cart she pushes --
    /// the game's push takes her along with it, step for step with the cart.
    void testBlueShiftCartWorker(const std::string &bshift)
    {
        const GameId was = activeGame;
        activeGame = kGameBlueShift;
        if (const std::unique_ptr<Game> game = load(bshift.c_str(), "ba_security2"))
        {
            Game &g = *game;
            const int name = nameOf(g, "gina_push");
            int worker = -1;
            for (int i = 0; i < g.actors.count && worker < 0; ++i)
                worker = g.actors.states[i].name == name ? i : -1;
            int cart = -1;
            for (std::uint32_t i = 0; i < g.view.logicCount && cart < 0; ++i)
            {
                const LogicRecord &r = g.view.logic[i];
                if (r.name == nameOf(g, "move_sample") && r.brush != kNoBrush &&
                    g.view.models[g.view.brushes[r.brush].model].mins[0] < 700) // (the cart, not the platform)
                    cart = r.brush;
            }
            check(worker >= 0 && cart >= 0, "ba_security2's cart and its worker");
            if (worker >= 0 && cart >= 0)
            {
                for (int n = 0; n < 30; ++n)
                    g.frame();
                const ActorState &a = g.actors.states[worker];
                const double startWorker = a.pos[0] / 4096.0, startCart = g.brushStates[cart].pos[0] / 4096.0;
                logicFire(g.logic, g.player, static_cast<std::uint16_t>(nameOf(g, "move_sample")), -1,
                          kUseToggle, 0);
                for (int n = 0; n < 30 * 6; ++n)
                    g.frame();
                const double byWorker = a.pos[0] / 4096.0 - startWorker, byCart = g.brushStates[cart].pos[0] / 4096.0 - startCart;
                std::printf("test_incident: ba_security2's cart went %.0f units in 6 s, its worker %.0f\n", byCart, byWorker);
                check(byCart > 200 && std::fabs(byWorker - byCart) < 8,
                      "ba_security2: the cart's worker keeps up with it, on the platform under her");
            }
        }
        activeGame = was;
    }
    /// Blue Shift's ba_maint: the G-Man ("patsy") is put on the passing tram
    /// by a script (moved there at once) as it is made seen and set off,
    /// and rides it away down its rails.
    void testBlueShiftGmanTram(const std::string &bshift)
    {
        const GameId was = activeGame;
        activeGame = kGameBlueShift;
        if (const std::unique_ptr<Game> game = load(bshift.c_str(), "ba_maint"))
        {
            Game &g = *game;
            const int name = nameOf(g, "patsy");
            int gman = -1;
            for (int i = 0; i < g.actors.count && gman < 0; ++i)
                gman = g.actors.states[i].name == name ? i : -1;
            int tram = -1;
            for (std::uint32_t i = 0; i < g.view.logicCount && tram < 0; ++i)
            {
                const LogicRecord &r = g.view.logic[i];
                if (r.name == nameOf(g, "passing_tram") && r.kind == static_cast<std::uint8_t>(LogicKind::TrackTrain))
                    tram = r.brush;
            }
            check(gman >= 0 && tram >= 0, "ba_maint's G-Man and the passing tram");
            if (gman >= 0 && tram >= 0)
            {
                for (int n = 0; n < 30; ++n)
                    g.frame();
                const ActorState &a = g.actors.states[gman];
                const BrushState &b = g.brushStates[tram];
                auto show = [&](const char *when)
                {
                    std::printf("test_incident: ba_maint %s: G-Man %.1f %.1f %.1f (flags %x, ground %d, script %d), tram %.1f %.1f %.1f\n",
                                when, a.pos[0] / 4096.0, a.pos[1] / 4096.0, a.pos[2] / 4096.0, a.flags,
                                a.groundMover, a.script, b.pos[0] / 4096.0, b.pos[1] / 4096.0, b.pos[2] / 4096.0);
                };
                show("before");
                logicFire(g.logic, g.player, static_cast<std::uint16_t>(nameOf(g, "mgr_tram")), -1, kUseToggle, 0);
                g.frame();
                show("fired");
                const double gx = a.pos[0] / 4096.0, gy = a.pos[1] / 4096.0, gz = a.pos[2] / 4096.0;
                const double tx = b.pos[0] / 4096.0, ty = b.pos[1] / 4096.0, tz = b.pos[2] / 4096.0;
                for (int n = 0; n < 30 * 4; ++n)
                {
                    g.frame();
                    if (n % 30 == 29)
                        show("riding");
                }
                const double tramWent = std::hypot(b.pos[0] / 4096.0 - tx, b.pos[1] / 4096.0 - ty);
                const double gmanWent = std::hypot(a.pos[0] / 4096.0 - gx, a.pos[1] / 4096.0 - gy);
                check(std::fabs(gx - 300) < 8 && std::fabs(gy + 3212) < 8 && gz > tz,
                      "ba_maint: the G-Man is put on his mark in the tram, above its floor");
                check(tramWent > 300 && std::fabs(gmanWent - tramWent) < 16 && std::fabs((a.pos[2] / 4096.0 - gz) -
                                                                                         (b.pos[2] / 4096.0 - tz)) < 8,
                      "ba_maint: the G-Man rides the tram away");
            }
        }
        activeGame = was;
    }
} // namespace

int main()
{
    testStyles();
    const char *dir = std::getenv("HLDS_VALVE_DIR");
    if (dir != nullptr && dir[0] != '\0')
    {
        testTramDoor(dir);
        testHinged(dir);
        testLift(dir);
        testFallingLift(dir);
        testValve(dir);
        testLights(dir);
        testWalks(dir);
        testMicrowave(dir);
        testPlacedOnWhatIsUnder(dir);
        testHazardLamps(dir);
        testWheelBridge(dir);
        testTargetFace(dir);
        testSigns(dir);
        testPaneWords(dir);
        testScenes(dir);
        testTripmine(dir);
        testSuitBehindGlass(dir);
        testPickUpReach(dir);
        // (Blue Shift, where it is installed beside Half-Life.)
        const std::filesystem::path bshift = std::filesystem::path(dir).parent_path() / "bshift";
        if (std::filesystem::exists(bshift / "maps" / "ba_tram1.bsp"))
        {
            testBlueShiftStart(bshift.string());
            testBlueShiftTramWater(bshift.string());
            testBlueShiftUniform(bshift.string());
            testBlueShiftPistol(bshift.string());
            testBlueShiftRender(bshift.string());
            testBlueShiftLift(bshift.string());
            testBlueShiftRangeGuard(bshift.string());
            testBlueShiftElevator(bshift.string());
            testBlueShiftMonitors(bshift.string());
            testBlueShiftCartWorker(bshift.string());
            testBlueShiftGmanTram(bshift.string());
        }
        else
            std::printf("test_incident: no Blue Shift beside Half-Life, its start was not tried\n");
    }
    else
    {
        std::printf("test_incident: HLDS_VALVE_DIR not set, the game's maps were not read\n");
    }
    if (g_failures == 0)
        std::printf("test_incident: ok\n");
    return g_failures == 0 ? 0 : 1;
}
