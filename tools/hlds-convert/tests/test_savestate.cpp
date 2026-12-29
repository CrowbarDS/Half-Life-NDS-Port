// A map's whole state, saved and laid back (shared/HlSaveState.hpp).
//
// What a state refuses, and that a door keeps its place through one, on rooms
// made here. With HLDS_VALVE_DIR, the test that matters is one that does not
// know what there is to forget:
// a real map is played for a while with things made to happen in it, its
// state taken; the same map begun afresh has that state laid over it; and
// then BOTH are played on, the same way, and must be the same to the byte
// when they are done. Whatever was not saved -- a door's timer, a monster's
// grudge, a queue of things due -- shows as the two parting company.

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <string>

#include "HlSaveState.hpp"
#include "TestGame.hpp"

using namespace hlds;
using namespace hldata;
using namespace hldstest;

namespace
{
    std::unique_ptr<Game> load(const char *dir, const std::string &map, Globals *globals)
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

    /// One tick, with something made to happen every so often -- the same
    /// for whoever is given the same `tick`: the player put at one of the
    /// map's nodes after another (so that what waits for them is walked
    /// into, and what hunts them hunts), and now and then something the
    /// map names set off (a door, a scene, a chain of things).
    void play(Game &g, int tick, WeaponState &weapon)
    {
        std::uint32_t chance = static_cast<std::uint32_t>(tick) * 2654435761u;
        if (tick % 20 == 0 && g.actors.nodeCount > 0)
        {
            const PathNode &node = g.actors.nodes[(tick / 20 * 7) % g.actors.nodeCount];
            g.player.origin[0] = node.pos[0];
            g.player.origin[1] = node.pos[1];
            g.player.origin[2] = node.pos[2] + fxFromInt(37);
            for (fx &v : g.player.velocity)
                v = 0;
        }
        if (tick % 45 == 30 && g.view.nameCount > 1)
        {
            const std::uint16_t name = static_cast<std::uint16_t>(1 + (chance >> 8) % (g.view.nameCount - 1));
            logicFire(g.logic, g.player, name, -1, kUseToggle, 0);
        }
        g.player.health = 100; // (it is about the map: they are not let die)
        // The trigger held now and then: rounds, marks on the walls, things hurt.
        const fx eye[3] = {g.player.origin[0], g.player.origin[1], g.player.origin[2] + g.player.viewHeight};
        fx sine = 0, cosine = 0;
        fxSinCos(static_cast<std::uint16_t>(tick * 911), sine, cosine);
        const fx forward[3] = {cosine, sine, 0}, right[3] = {sine, -cosine, 0}, up[3] = {0, 0, kFxOne};
        g.player.inv.have = 0xFF;
        g.player.inv.current = tick % 400 < 200 ? kWeaponGlock : kWeaponGrenade;
        g.player.inv.clipGlock = 17;
        g.player.inv.grenades = 5;
        weaponsTick(g.logic, g.player, weapon, eye, forward, right, up, tick % 90 < 30, false, 33);
        weapon.anim = nullptr;
        g.frame();
    }

    template <class T>
    std::size_t sizeOf(T &thing)
    {
        return stateBytes(thing);
    }
    /// Which field of `thing` byte `at` of its written form is in.
    template <class T>
    int fieldAt(T &thing, std::size_t at)
    {
        int field = 0, found = -1;
        std::size_t sum = 0;
        eachField(thing, [&](auto &f)
                  {
                      const std::size_t size = stateBytes(f);
                      if (found < 0 && at < sum + size)
                          found = field;
                      sum += size;
                      ++field;
                  });
        return found;
    }
    /// Says where in a map's state byte `at` (past the heading) is.
    void locate(Game &g, std::size_t at)
    {
        at -= sizeof(hldata::detail::StateHeading);
        LogicWorld &w = g.logic;
        std::size_t size = sizeOf(w);
        if (at < size)
        {
            std::printf("  in the logic world's own field %d\n", fieldAt(w, at));
            return;
        }
        at -= size;
        auto part = [&](const char *what, std::size_t each, int count) -> bool
        {
            if (each == 0 || at >= each * static_cast<std::size_t>(count))
            {
                at -= each * static_cast<std::size_t>(count);
                return false;
            }
            std::printf("  in %s %zu, byte %zu of its %zu\n", what, at / each, at % each, each);
            return true;
        };
        if (w.recordCount > 0 && part("logic state", sizeOf(w.states[0]), w.recordCount))
        {
            const std::size_t i = at / sizeOf(w.states[0]);
            std::printf("  (record kind %d, state field %d)\n", g.view.logic[i].kind, fieldAt(w.states[i], at % sizeOf(w.states[0])));
            return;
        }
        if (w.brushCount > 0 && part("brush state", sizeOf(w.brushStates[0]), w.brushCount))
            return;
        if (w.brushCount > 0 && part("mover", sizeOf(w.movers[0]), w.brushCount))
            return;
        if (part("corner state", 1, w.cornerCount))
            return;
        if (w.world->ladderCount > 0 && part("ladder", sizeOf(w.ladders[0]), w.world->ladderCount))
            return;
        size = sizeOf(g.actors);
        if (at < size)
        {
            std::printf("  in the actor world's own field %d\n", fieldAt(g.actors, at));
            return;
        }
        at -= size;
        if (g.actors.count > 0 && part("actor", sizeOf(g.actors.states[0]), g.actors.count))
        {
            const std::size_t i = at / sizeOf(g.actors.states[0]);
            std::printf("  (actor kind %d, field %d)\n", g.actors.states[i].kind,
                        fieldAt(g.actors.states[i], at % sizeOf(g.actors.states[0])));
            return;
        }
        if (part("link", 1, g.actors.linkCount))
            return;
        std::printf("  in the player's field %d\n", fieldAt(g.player, at));
    }

    void roundTrip(const char *dir, const std::string &map, int before, int after)
    {
        Globals globalsA, globalsB;
        std::unique_ptr<Game> a = load(dir, map, &globalsA);
        if (a == nullptr)
        {
            std::printf("test_savestate: %s does not cook here: left out\n", map.c_str());
            return;
        }
        const std::uint32_t level = a->view.header->crc32;
        WeaponState weaponA, weaponB;
        for (int t = 0; t < before; ++t)
            play(*a, t, weaponA);
        std::vector<std::uint8_t> saved = takeMapState(a->logic, a->player, level);
        appendState(saved, weaponA);
        const std::size_t withoutMinds = saved.size();
        aiAppendState(saved, a->actors); // (what the monsters think: HlAiSave.hpp)

        // Begun afresh, and the state laid over it.
        std::unique_ptr<Game> b = load(dir, map, &globalsB);
        check(b != nullptr, "the map cooks a second time");
        if (b == nullptr)
            return;
        globalsB = globalsA; // (the switches that span maps are the save's own business: HlSave.hpp)
        const std::size_t mapBytes = withoutMinds - stateBytes(weaponB);
        const bool laid = layMapState(saved.data(), mapBytes, b->logic, b->player, level);
        std::size_t at = mapBytes;
        const bool rest = readState(saved.data(), saved.size(), at, weaponB) && at == withoutMinds &&
                          aiLayState(saved.data() + at, saved.size() - at, b->actors);
        check(laid && rest, (map + ": its state can be laid over the map begun afresh").c_str());
        if (!laid)
            return;
        std::vector<std::uint8_t> again = takeMapState(b->logic, b->player, level);
        appendState(again, weaponB);
        aiAppendState(again, b->actors);
        check(again == saved, (map + ": laid back, it is what was taken").c_str());

        // Both played on, the same way.
        int parted = -1;
        for (int t = before; t < before + after && parted < 0; ++t)
        {
            play(*a, t, weaponA);
            play(*b, t, weaponB);
            {
                std::vector<std::uint8_t> x = takeMapState(a->logic, a->player, level), y = takeMapState(b->logic, b->player, level);
                aiAppendState(x, a->actors);
                aiAppendState(y, b->actors);
                if (x != y)
                    parted = t;
            }
        }
        int moving = 0, alive = 0, queued = 0;
        for (int i = 0; i < a->logic.recordCount; ++i)
            moving += a->logic.states[i].move == MoveState::GoingUp || a->logic.states[i].move == MoveState::GoingDown ||
                              a->logic.states[i].running
                          ? 1
                          : 0;
        for (int i = 0; i < a->actors.count; ++i)
            alive += a->actors.states[i].active ? 1 : 0;
        for (const LogicEvent &event : a->logic.events)
            queued += event.active ? 1 : 0;
        std::printf("test_savestate: %-7s %6zu bytes; at the save: %d things moving or running, %d due, %d actors there%s\n",
                    map.c_str(), saved.size(), moving, queued, alive, parted < 0 ? "" : "  <-- PARTED");
        if (parted >= 0)
        {
            // Where: which part of the state first differs.
            const std::vector<std::uint8_t> x = takeMapState(a->logic, a->player, level);
            const std::vector<std::uint8_t> y = takeMapState(b->logic, b->player, level);
            std::size_t first = 0;
            while (first < x.size() && first < y.size() && x[first] == y[first])
                ++first;
            std::printf("test_savestate: %s parted by tick %d; first difference at byte %zu of %zu\n", map.c_str(), parted,
                        first, x.size());
            locate(*a, first);
        }
        check(parted < 0, (map + ": played on from the save, it goes as it would have gone").c_str());
    }

    /// What is refused: `a` and `other` being two maps; `fresh`, `a` begun again.
    void refusals(Game *a, Game *other, Game *fresh)
    {
        const std::uint32_t level = a->view.header->crc32;
        std::vector<std::uint8_t> saved = takeMapState(a->logic, a->player, level);
        check(!layMapState(saved.data(), saved.size(), other->logic, other->player, other->view.header->crc32),
              "a state is not laid over another map");
        check(!layMapState(saved.data(), saved.size() - 1, a->logic, a->player, level) &&
                  !layMapState(saved.data(), 10, a->logic, a->player, level),
              "... nor if it is not all there");
        saved[5] ^= 0x40; // (its fingerprint of the layout)
        check(!layMapState(saved.data(), saved.size(), a->logic, a->player, level),
              "... nor if it was written by a build that lays things out otherwise");

        // A state as save version 6 wrote it, without the fields added since
        // for games between consoles: laid over a map begun afresh, with
        // those left as they began.
        std::vector<std::uint8_t> older = takeMapState(a->logic, a->player, level, hldata::detail::kStateV6);
        std::vector<std::uint8_t> current = takeMapState(a->logic, a->player, level);
        check(older.size() < current.size() && older != current, "a state of save version 6 is shorter");
        fresh->logic.sharing = true;
        fresh->logic.struckCount = 3;
        fresh->logic.struck[0] = 7;
        check(layMapState(older.data(), older.size(), fresh->logic, fresh->player, level),
              "a state of save version 6 is laid over the map");
        check(fresh->logic.sharing && fresh->logic.struckCount == 3 && fresh->logic.struck[0] == 7,
              "... and the fields added since keep what they had");
        check(takeMapState(fresh->logic, fresh->player, level, hldata::detail::kStateV6) == older,
              "... and the rest is what it said");
        older[5] ^= 0x40;
        check(!layMapState(older.data(), older.size(), fresh->logic, fresh->player, level),
              "... but not one with a layout of neither");

        // A state written before the doors' and buttons' places in their
        // lines were kept: laid over the map, with those left as they began.
        a->logic.lockSaid.waits[0].record = 4;
        a->logic.lockSaid.waits[0].lockedNext = 2;
        const std::vector<std::uint8_t> placeless = takeMapState(a->logic, a->player, level, hldata::detail::kStateBeforePlaces);
        check(placeless.size() < takeMapState(a->logic, a->player, level).size() && placeless.size() > older.size(),
              "a state from before the doors' places is shorter, and longer than version 6's");
        fresh->logic.lockSaid.waits[0] = {};
        check(layMapState(placeless.data(), placeless.size(), fresh->logic, fresh->player, level) &&
                  fresh->logic.lockSaid.waits[0].record == 0 &&
                  takeMapState(fresh->logic, fresh->player, level, hldata::detail::kStateBeforePlaces) == placeless,
              "... is laid over the map, the doors' places as they began, the rest as it said");
        a->logic.lockSaid.waits[0] = {};
    }

    void refusals(const char *dir)
    {
        Globals globals;
        std::unique_ptr<Game> a = load(dir, "c1a0", &globals);
        std::unique_ptr<Game> other = load(dir, "c1a1", &globals);
        std::unique_ptr<Game> fresh = load(dir, "c1a0", &globals);
        if (a == nullptr || other == nullptr || fresh == nullptr)
            return;
        refusals(a.get(), other.get(), fresh.get());
    }

    BrushBox door()
    {
        BrushBox box;
        box.className = "func_door";
        box.mins[0] = -32, box.mins[1] = -16, box.mins[2] = 0;
        box.maxs[0] = 32, box.maxs[1] = 16, box.maxs[2] = 64;
        box.keys = "\"targetname\" \"door\"\n\"speed\" \"50\"\n\"wait\" \"-1\"\n\"angles\" \"-90 0 0\"\n";
        return box;
    }

    std::unique_ptr<Game> room(const BoxRoom &made, Globals *globals)
    {
        auto game = std::make_unique<Game>();
        std::string error;
        if (!game->bsp.parse(buildBoxRoom(made), error))
            return nullptr;
        finish(*game, globals);
        return game->ok ? std::move(game) : nullptr;
    }

    /// The same on two rooms made here, one with a door and one with two;
    /// and what a state is for: a door on its way, laid over the room begun
    /// afresh, is on its way there, and goes on the same.
    void testRooms()
    {
        Globals globals;
        BoxRoom one;
        one.brushes.push_back(door());
        BoxRoom two = one;
        two.brushes.push_back(door());
        two.brushes[1].mins[1] = 40, two.brushes[1].maxs[1] = 72;
        two.brushes[1].keys = "\"targetname\" \"other\"\n";
        std::unique_ptr<Game> a = room(one, &globals), other = room(two, &globals), fresh = room(one, &globals);
        check(a != nullptr && other != nullptr && fresh != nullptr, "the rooms cook");
        if (a == nullptr || other == nullptr || fresh == nullptr)
            return;
        check(a->view.header->crc32 != other->view.header->crc32, "two rooms are two levels");
        refusals(a.get(), other.get(), fresh.get());

        std::unique_ptr<Game> played = room(one, &globals), begun = room(one, &globals);
        if (played == nullptr || begun == nullptr)
            return;
        const std::uint32_t level = played->view.header->crc32;
        const int door = played->recordOfKind(LogicKind::Door);
        check(door >= 0 && played->view.logic[door].brush != kNoBrush, "the room has its door");
        if (door < 0 || played->view.logic[door].brush == kNoBrush)
            return;
        const int brush = played->view.logic[door].brush;
        played->player.origin[0] = fxFromInt(100);
        begun->player.origin[0] = fxFromInt(100);
        logicUse(played->logic, played->player, door, -1, kUseToggle);
        for (int t = 0; t < 15; ++t)
            played->frame();
        const fx midway = played->brushStates[brush].pos[2];
        check(midway > 0 && played->states[door].move == MoveState::GoingUp, "(the door is on its way up)");
        const std::vector<std::uint8_t> saved = takeMapState(played->logic, played->player, level);
        check(begun->brushStates[brush].pos[2] == 0, "(begun afresh, it is not)");
        check(layMapState(saved.data(), saved.size(), begun->logic, begun->player, level),
              "a state is laid over its own room begun afresh");
        check(begun->brushStates[brush].pos[2] == midway && begun->states[door].move == MoveState::GoingUp,
              "... and the door is where it was, going the way it went");
        check(takeMapState(begun->logic, begun->player, level) == saved, "... and what is taken again is what was");
        for (int t = 0; t < 120; ++t)
        {
            played->frame();
            begun->frame();
        }
        check(played->brushStates[brush].pos[2] > midway &&
                  begun->brushStates[brush].pos[2] == played->brushStates[brush].pos[2] &&
                  takeMapState(begun->logic, begun->player, level) == takeMapState(played->logic, played->player, level),
              "... and played on, both go the same");
    }

    /// A state of a map as it was converted before, with other numbers for
    /// all that a conversion makes: laid over the map all the same, every
    /// thing as it was left, and nothing in it pointing past what there is.
    void convertedAgain(Game &played, Game &begun, const std::string &what)
    {
        const std::uint32_t level = begun.view.header->crc32;
        std::vector<MoverHull> hulls(begun.logic.movers, begun.logic.movers + begun.logic.brushCount);
        std::vector<BrushState> brushes(played.logic.brushStates, played.logic.brushStates + played.logic.brushCount);
        for (int i = 0; i < played.logic.brushCount; ++i)
            played.logic.movers[i].standing.root = played.logic.movers[i].crouched.root = 30000 + i;
        ActorWorld &a = played.actors;
        a.humanGibs = a.alienGibs = 900;
        a.effects[0].kind = 1;
        a.effects[0].sprite = 900;
        a.shots[0].active = true;
        a.shots[0].sprite = 900;
        a.gibs[0].active = true;
        a.gibs[0].model = 900;
        a.pieces[0].kind = 1;
        a.pieces[0].texture = 900;
        a.decals[0].active = true;
        a.decals[0].picture = 200;
        played.logic.events[0] = LogicEvent{};
        played.logic.events[0].active = true;
        played.logic.events[0].target = 60000;
        for (int i = 0; i < a.count; ++i)
        {
            a.states[i].clip = a.states[i].restClip = 9000;
            a.states[i].goalNode = a.states[i].fromNode = 9000;
            a.states[i].fires = 60000;
            if (i % 2 != 0)
                a.states[i].model = 900;
        }
        const std::vector<std::uint8_t> saved = takeMapState(played.logic, played.player, level ^ 1);
        bool same = true;
        check(layMapState(saved.data(), saved.size(), begun.logic, begun.player, level, &same) && !same,
              (what + ": a state of the map as converted before is laid over it").c_str());
        bool stands = true, hull = true;
        for (int i = 0; i < begun.logic.brushCount; ++i)
        {
            const LogicRecord *record =
                begun.view.brushes[i].logic != kNoLogic ? &begun.view.logic[begun.view.brushes[i].logic] : nullptr;
            // (A train is turned as its map has it.)
            stands = stands && ((record != nullptr && record->kind == static_cast<std::uint8_t>(LogicKind::Train)) ||
                                std::equal(brushes[i].pos, brushes[i].pos + 3, begun.logic.brushStates[i].pos));
            const bool box = record != nullptr && record->kind == static_cast<std::uint8_t>(LogicKind::Pushable);
            hull = hull && (box || (begun.logic.movers[i].standing.root == hulls[i].standing.root &&
                                    begun.logic.movers[i].crouched.root == hulls[i].crouched.root));
        }
        check(stands, (what + ": ... its doors where they were").c_str());
        check(hull, (what + ": ... met by the collision they have now").c_str());
        const ActorWorld &b = begun.actors;
        bool within = b.humanGibs < b.modelCount && b.alienGibs < b.modelCount && b.effects[0].kind == 0 &&
                      !b.shots[0].active && !b.gibs[0].active && b.pieces[0].kind == 0 && !begun.logic.events[0].active;
        for (const Decal &decal : b.decals)
            within = within && !decal.active;
        for (int i = 0; i < b.count; ++i)
        {
            const ActorState &s = b.states[i];
            const ModelView *model = s.model < b.modelCount ? &b.models[s.model] : nullptr;
            const int clips = model != nullptr && model->header != nullptr ? model->header->clipCount : 0;
            within = within && s.clip < clips && s.restClip < clips && s.goalNode < b.nodeCount && s.fromNode < b.nodeCount &&
                     s.fires < begun.logic.nameCount && (!s.active || model != nullptr);
        }
        check(within, (what + ": ... and nothing past what the map has").c_str());
        for (int t = 0; t < 200; ++t)
            begun.frame();
        check(!takeMapState(begun.logic, begun.player, level).empty(), (what + ": ... and it plays on").c_str());
    }

    void testConvertedAgain()
    {
        Globals globalsA, globalsB;
        BoxRoom made;
        made.brushes.push_back(door());
        std::unique_ptr<Game> played = room(made, &globalsA), begun = room(made, &globalsB);
        check(played != nullptr && begun != nullptr, "the room cooks");
        if (played == nullptr || begun == nullptr)
            return;
        logicUse(played->logic, played->player, played->recordOfKind(LogicKind::Door), -1, kUseToggle);
        for (int t = 0; t < 15; ++t)
            played->frame();
        convertedAgain(*played, *begun, "a room");
    }

    void testConvertedAgain(const char *dir, const std::string &map)
    {
        Globals globalsA, globalsB;
        std::unique_ptr<Game> played = load(dir, map, &globalsA), begun = load(dir, map, &globalsB);
        if (played == nullptr || begun == nullptr)
            return;
        WeaponState weapon;
        for (int t = 0; t < 200; ++t)
            play(*played, t, weapon);
        convertedAgain(*played, *begun, map);
    }

    /// The Arrival at the head of a save's state: as a save before version
    /// 12 kept it (room for four who came along), read with those four and
    /// no more; as this build keeps it, with all eight.
    void testOldArrival()
    {
        ArrivalOld old;
        old.valid = true;
        old.landmark = nameHash("c1a2toc1a2d");
        old.offset[1] = fxFromInt(-40);
        old.health = 77;
        old.inv.have = 3;
        old.changeTarget = nameHash("welcome");
        old.changeDelayMs = 500;
        old.train = nameHash("tram");
        old.trainSpeed = fxFromInt(3);
        old.visitors[3].model = nameHash("models/zombie.mdl");
        old.visitors[3].offset[0] = fxFromInt(12);
        std::vector<std::uint8_t> bytes;
        appendState(bytes, old);
        std::size_t at = 0;
        Arrival read;
        read.visitors[kOldVisitors].model = 1; // (to be cleared)
        check(readArrival(bytes.data(), bytes.size(), at, 11, read) && at == bytes.size() && read.valid &&
                  read.landmark == old.landmark && read.offset[1] == old.offset[1] && read.health == 77 &&
                  read.inv.have == 3 && read.changeTarget == old.changeTarget && read.changeDelayMs == 500 &&
                  read.train == old.train && read.trainSpeed == old.trainSpeed &&
                  read.visitors[3].model == old.visitors[3].model && read.visitors[3].offset[0] == fxFromInt(12) &&
                  read.visitors[kOldVisitors].model == 0,
              "an Arrival as a save of version 11 kept it reads, with its four who came along");
        check(read.carried.value.drownOwed == 0 && read.carried.value.drownBackMs == 2000 &&
                  read.carried.value.armorTenths == 0 && read.carried.value.suit.queue[0] < 0,
              "... carrying nothing more of the player");
        Arrival now = read;
        now.visitors[kMaxVisitors - 1].model = nameHash("models/headcrab.mdl");
        bytes.clear();
        appendState(bytes, now); // (as save version 12 kept it: no more)
        at = 0;
        Arrival twelve;
        twelve.carried.value.drownOwed = 5; // (to be cleared)
        check(readArrival(bytes.data(), bytes.size(), at, 12, twelve) && at == bytes.size() &&
                  twelve.visitors[kMaxVisitors - 1].model == now.visitors[kMaxVisitors - 1].model &&
                  twelve.carried.value.drownOwed == 0,
              "... as save version 12 kept it, with all eight and nothing more of the player");
        now.carried.value.drownOwed = 20;
        now.carried.value.drownBackMs = 900;
        now.carried.value.armorTenths = 6;
        now.carried.value.suit.queue[1] = static_cast<std::int8_t>(kSuitDmg5);
        now.carried.value.suit.againMs[kSuitDmg5] = 30000;
        bytes.clear();
        appendArrival(bytes, now);
        at = 0;
        Arrival back;
        check(readArrival(bytes.data(), bytes.size(), at, kSaveVersion, back) && at == bytes.size() &&
                  back.visitors[kMaxVisitors - 1].model == now.visitors[kMaxVisitors - 1].model &&
                  back.visitors[3].model == now.visitors[3].model && back.carried.value.drownOwed == 20 &&
                  back.carried.value.drownBackMs == 900 && back.carried.value.armorTenths == 6 &&
                  back.carried.value.suit.queue[1] == kSuitDmg5 && back.carried.value.suit.againMs[kSuitDmg5] == 30000,
              "... and as this build keeps it, with all eight and what it carries of the player");
    }

    /// A room `made`, played `before` frames after `setup` -- and saved; the
    /// same room begun afresh, the state laid over it; then both played on
    /// `after` frames, `same` holding of the two at every one of them, and
    /// their states the same at the end: a load goes on as a run that never
    /// saved does. Returns the room played, for more checks.
    template <class Setup, class Same>
    std::unique_ptr<Game> savedMidway(const char *what, const BoxRoom &made, int before, int after, Setup setup,
                                      Same same)
    {
        Globals globalsA, globalsB;
        std::unique_ptr<Game> played = room(made, &globalsA), begun = room(made, &globalsB);
        check(played != nullptr && begun != nullptr, (std::string(what) + ": the room cooks").c_str());
        if (played == nullptr || begun == nullptr)
            return nullptr;
        const std::uint32_t level = played->view.header->crc32;
        setup(*played);
        for (int t = 0; t < before; ++t)
            played->frame();
        const std::vector<std::uint8_t> saved = takeMapState(played->logic, played->player, level);
        check(layMapState(saved.data(), saved.size(), begun->logic, begun->player, level) &&
                  takeMapState(begun->logic, begun->player, level) == saved,
              (std::string(what) + ": saved part way, it is laid back as it was").c_str());
        int parted = -1;
        for (int t = 0; t < after && parted < 0; ++t)
        {
            played->frame();
            begun->frame();
            if (!same(*played, *begun))
                parted = t;
        }
        check(parted < 0 && takeMapState(begun->logic, begun->player, level) ==
                                takeMapState(played->logic, played->player, level),
              (std::string(what) + ": ... and played on, it goes as the run that never saved").c_str());
        if (parted >= 0)
            std::printf("test_savestate: %s parted %d frames after the load\n", what, parted);
        return played;
    }

    /// What the game keeps of the player beside where they are (save version
    /// 13): health drowning took, still being given back; the armour's
    /// tenths; the suit's lines still to say and when each may be said again.
    /// And a state laid out as version 12 did is read without them, as then.
    void testPlayerKept()
    {
        BoxRoom made;
        auto setup = [](Game &g) {
            g.player.origin[2] = fxFromInt(36);
            g.player.health = 40;
            g.player.drownOwed = 30; // (out of the water again, after it)
            g.player.drownBackMs = 700;
            g.player.inv.armor = 50;
            g.player.armorTenths = 7;
            g.player.inv.have |= 1; // (the suit)
            g.player.suit.waitMs = 1500;
            suitUpdate(g.player, kSuitDmg4, 30000);
            suitUpdate(g.player, kSuitDmg5, 30000);
        };
        auto same = [](const Game &a, const Game &b) {
            return a.player.health == b.player.health && a.player.drownOwed == b.player.drownOwed &&
                   a.player.drownBackMs == b.player.drownBackMs && a.player.armorTenths == b.player.armorTenths &&
                   std::equal(std::begin(a.player.suit.queue), std::end(a.player.suit.queue),
                              std::begin(b.player.suit.queue)) &&
                   a.player.suit.waitMs == b.player.suit.waitMs &&
                   a.player.suit.againMs[kSuitDmg4] == b.player.suit.againMs[kSuitDmg4];
        };
        std::unique_ptr<Game> played = savedMidway("mid-drown", made, 10, 240, setup, same);
        if (played == nullptr)
            return;
        check(played->player.health == 70 && played->player.drownOwed == 0 && played->player.suit.queue[0] < 0,
              "(by the end, the health drowning took is given back and the suit has said its lines)");

        // As a build of save version 12 laid it out: none of these, and they
        // keep what the map began with.
        Globals globals;
        std::unique_ptr<Game> fresh = room(made, &globals);
        if (fresh == nullptr)
            return;
        const std::uint32_t level = played->view.header->crc32;
        setup(*played);
        const std::vector<std::uint8_t> old =
            takeMapState(played->logic, played->player, level, hldata::detail::kStateBeforeCarried);
        check(old.size() < takeMapState(played->logic, played->player, level).size() &&
                  layMapState(old.data(), old.size(), fresh->logic, fresh->player, level) &&
                  fresh->player.health == 40 && fresh->player.drownOwed == 0 && fresh->player.drownBackMs == 2000 &&
                  fresh->player.armorTenths == 0 && fresh->player.suit.queue[0] < 0 &&
                  takeMapState(fresh->logic, fresh->player, level, hldata::detail::kStateBeforeCarried) == old,
              "a state as save version 12 laid it out is read as then: nothing owed, no tenths, the suit silent");
    }

    /// A fade in its colour, part way (env_fade's rendercolor): saved, it
    /// comes back red, not black.
    void testFadeKept()
    {
        BoxRoom made;
        made.extraEntities = "{\n\"classname\" \"env_fade\"\n\"targetname\" \"red\"\n\"rendercolor\" \"255 0 0\"\n"
                             "\"renderamt\" \"255\"\n\"duration\" \"4\"\n\"holdtime\" \"2\"\n}\n";
        auto setup = [](Game &g) {
            g.player.origin[2] = fxFromInt(36);
            const int fade = g.recordOfKind(LogicKind::Fade);
            check(fade >= 0, "the room has its env_fade");
            if (fade >= 0)
                logicUse(g.logic, g.player, fade, -1, kUseToggle, 0);
        };
        std::uint16_t colour = 0;
        int level = -1;
        auto same = [&](const Game &a, const Game &b) {
            if (level < 0)
            {
                colour = b.logic.fadeColour;
                level = b.logic.fadeLevel;
            }
            return a.logic.fading == b.logic.fading && a.logic.fadeLevel == b.logic.fadeLevel &&
                   a.logic.fadeColour == b.logic.fadeColour;
        };
        savedMidway("mid-red-fade", made, 60, 240, setup, same);
        check(colour == 31 && level > 64 && level < 192,
              "(loaded part way, the fade is red and half over the picture)");
    }

#if HLDS_WITH(HUNGER)
    /// They Hunger's camera that moves (trigger_camera's moveto): saved on
    /// its way, it goes on at the speed it had, not from a standstill.
    void testGlideKept()
    {
        BoxRoom made;
        made.mins[0] = -512, made.maxs[0] = 512;
        made.maxs[2] = 192;
        BrushBox look;
        look.className = "func_wall_toggle";
        look.mins[0] = 300, look.mins[1] = -16, look.mins[2] = 0;
        look.maxs[0] = 332, look.maxs[1] = 16, look.maxs[2] = 64;
        look.keys = "\"targetname\" \"look\"\n";
        made.brushes.push_back(look);
        made.extraEntities =
            "{\n\"classname\" \"trigger_camera\"\n\"targetname\" \"cam\"\n\"target\" \"look\"\n"
            "\"origin\" \"-300 0 100\"\n\"wait\" \"20\"\n\"spawnflags\" \"4\"\n\"moveto\" \"c1\"\n"
            "\"speed\" \"25\"\n\"acceleration\" \"50\"\n\"deceleration\" \"500\"\n}\n"
            "{\n\"classname\" \"path_corner\"\n\"targetname\" \"c1\"\n\"target\" \"c2\"\n"
            "\"origin\" \"-300 0 100\"\n\"speed\" \"25\"\n}\n"
            "{\n\"classname\" \"path_corner\"\n\"targetname\" \"c2\"\n\"target\" \"c3\"\n"
            "\"origin\" \"0 0 100\"\n\"speed\" \"25\"\n}\n"
            "{\n\"classname\" \"path_corner\"\n\"targetname\" \"c3\"\n\"target\" \"c1\"\n"
            "\"origin\" \"0 0 100\"\n\"speed\" \"25\"\n\"wait\" \"60\"\n}\n";
        int cam = -1;
        auto setup = [&](Game &g) {
            g.player.origin[1] = fxFromInt(-100);
            g.player.origin[2] = fxFromInt(36);
            cam = g.recordOfKind(LogicKind::Camera);
            check(cam >= 0, "the room has its camera");
            if (cam >= 0)
                logicUse(g.logic, g.player, cam, -1, kUseToggle, 0);
        };
        auto same = [&](const Game &a, const Game &b) {
            return cam >= 0 && a.logic.camera == b.logic.camera && a.logic.states[cam].base[0] == b.logic.states[cam].base[0] &&
                   a.logic.states[cam].base[1] == b.logic.states[cam].base[1] &&
                   a.logic.states[cam].base[2] == b.logic.states[cam].base[2];
        };
        std::unique_ptr<Game> played = savedMidway("mid-camera", made, 91, 151, setup, same);
        if (played != nullptr && cam >= 0)
            check(played->logic.camera == cam && fxToInt(played->logic.states[cam].base[0]) > -200,
                  "(the camera was on its way when it was saved, and goes on)");
    }
#endif
} // namespace

int main()
{
    testRooms();
    testConvertedAgain();
    testOldArrival();
    testPlayerKept();
    testFadeKept();
#if HLDS_WITH(HUNGER)
    testGlideKept();
#endif
    const char *dir = std::getenv("HLDS_VALVE_DIR");
    if (dir == nullptr || dir[0] == '\0')
    {
        std::printf("test_savestate: HLDS_VALVE_DIR not set, the game's maps were not read\n");
        if (g_failures == 0)
            std::printf("test_savestate: ok\n");
        return g_failures == 0 ? 0 : 1;
    }
    refusals(dir);
    for (const char *map : {"c1a0", "c1a2", "c2a5"})
        testConvertedAgain(dir, map);
    // (HLDS_STATE_MAPS: other maps than these, comma separated.)
    const char *asked = std::getenv("HLDS_STATE_MAPS");
    const std::string list = asked != nullptr ? asked : "c0a0,c1a0,c1a0c,c1a1,c1a1a,c1a2,c1a3,c2a2,c2a5";
    for (std::size_t at = 0; at < list.size();)
    {
        const std::size_t comma = std::min(list.find(',', at), list.size());
        roundTrip(dir, list.substr(at, comma - at), 400, 400);
        at = comma + 1;
    }
    if (g_failures == 0)
        std::printf("test_savestate: ok\n");
    return g_failures == 0 ? 0 : 1;
}
