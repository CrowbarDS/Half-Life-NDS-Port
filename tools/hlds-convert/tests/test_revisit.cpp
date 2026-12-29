// The maps the player has left, kept to come back to (HlMapStore.hpp): a
// map's state streamed to the card a piece at a time is the very state a
// save holds; laid back over the map begun afresh, it is the map as it was
// left -- a door opened is open, a monster killed lies where it fell; a map
// cooked again since is not laid back over; the oldest let go to make room;
// who went along with the player is not left behind as well.
//
// With HLDS_VALVE_DIR (the game's maps); without it, nothing is run.

#include <algorithm>
#include <cstring>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "HlGlobalEnts.hpp"
#include "HlMapStore.hpp"
#include "HlVisitorCarry.hpp"
#include "TestGame.hpp"

using namespace hlds;
using namespace hldata;
using namespace hldstest;

namespace
{
    /// A folder of files in memory.
    struct MemoryCard : SaveCard
    {
        std::map<std::string, std::vector<std::uint8_t>> files;
        bool read(const char *name, std::vector<std::uint8_t> &out, std::size_t most) override
        {
            const auto at = files.find(name);
            if (at == files.end())
                return false;
            out.assign(at->second.begin(), at->second.begin() + std::min(most, at->second.size()));
            return true;
        }
        bool write(const char *name, const std::uint8_t *bytes, std::size_t size) override
        {
            files[name].assign(bytes, bytes + size);
            return true;
        }
        bool remove(const char *name) override { return files.erase(name) != 0; }
        bool rename(const char *from, const char *to) override
        {
            const auto at = files.find(from);
            if (at == files.end())
                return false;
            files[to] = at->second;
            files.erase(at);
            return true;
        }
        bool append(const char *name, const std::uint8_t *bytes, std::size_t size, bool first) override
        {
            if (first)
                files[name].clear();
            files[name].insert(files[name].end(), bytes, bytes + size);
            return true;
        }
        bool readAt(const char *name, std::size_t offset, std::size_t size, std::vector<std::uint8_t> &out) override
        {
            out.clear();
            const auto at = files.find(name);
            if (at == files.end())
                return false;
            if (offset < at->second.size())
                out.assign(at->second.begin() + static_cast<std::ptrdiff_t>(offset),
                           at->second.begin() + static_cast<std::ptrdiff_t>(std::min(offset + size, at->second.size())));
            return true;
        }
    };

    std::unique_ptr<Game> map(const char *valve, const char *name)
    {
        auto g = std::make_unique<Game>();
        std::string error;
        if (g->bsp.load(std::string(valve) + "/maps/" + name + ".bsp", error))
            finish(*g, nullptr, valve);
        else
            check(false, (std::string(name) + " loads").c_str());
        return g;
    }

    /// A while of the map going on, with the player about it.
    void play(Game &g, int ticks)
    {
        for (int tick = 0; tick < ticks; ++tick)
        {
            if (tick % 20 == 0 && g.actors.nodeCount > 0)
            {
                const PathNode &node = g.actors.nodes[(tick / 20 * 7) % g.actors.nodeCount];
                g.player.origin[0] = node.pos[0];
                g.player.origin[1] = node.pos[1];
                g.player.origin[2] = node.pos[2] + fxFromInt(37);
            }
            g.player.health = 100;
            g.frame();
        }
    }

    std::vector<std::uint8_t> everything(Game &g)
    {
        std::vector<std::uint8_t> bytes = takeMapState(g.logic, g.player, g.view.header->crc32);
        aiAppendState(bytes, g.actors);
        return bytes;
    }

    struct VectorSink
    {
        std::vector<std::uint8_t> bytes;
        static bool put(void *context, const std::uint8_t *data, std::size_t size)
        {
            auto *sink = static_cast<VectorSink *>(context);
            sink->bytes.insert(sink->bytes.end(), data, data + size);
            return true;
        }
    };
    struct VectorSource
    {
        const std::vector<std::uint8_t> *bytes;
        std::size_t at = 0;
        static std::size_t get(void *context, std::uint8_t *data, std::size_t most)
        {
            auto *source = static_cast<VectorSource *>(context);
            const std::size_t n = std::min(most, source->bytes->size() - source->at);
            std::memcpy(data, source->bytes->data() + source->at, n);
            source->at += n;
            return n;
        }
    };

    std::uint32_t storedBytes(Game &g)
    {
        const std::uint32_t map = sizeof(hldata::detail::StateHeading) +
                                  hldata::detail::stateHeading(g.logic, g.player, g.view.header->crc32).bytes;
        const std::uint32_t minds = sizeof(hldata::detail::AiStateHeading) +
                                    hldata::detail::aiStateHeading(*g.actors.ai, g.actors, aiStateCount(g.actors)).bytes;
        return map + minds;
    }

    void testStreamIsTheState(const char *valve, const char *name)
    {
        auto game = map(valve, name);
        if (!game->ok)
            return;
        Game &g = *game;
        play(g, 300);
        const std::vector<std::uint8_t> memory = everything(g);
        std::uint8_t buffer[kMapStorePiece];
        VectorSink sink;
        hldata::detail::StreamOut out;
        out.sink = VectorSink::put;
        out.context = &sink;
        out.buffer = buffer;
        out.capacity = sizeof(buffer);
        streamMapState(out, g.logic, g.player, g.view.header->crc32);
        aiStreamState(out, g.actors);
        out.flush();
        check(sink.bytes == memory && sink.bytes.size() == storedBytes(g),
              (std::string(name) + ": a state streamed a piece at a time is the state a save holds").c_str());

        auto fresh = map(valve, name);
        VectorSource source{&sink.bytes};
        hldata::detail::StreamIn in;
        in.source = VectorSource::get;
        in.context = &source;
        in.buffer = buffer;
        in.capacity = sizeof(buffer);
        PlayerState left = fresh->player;
        const bool laid = layMapStateStream(in, fresh->logic, left, fresh->view.header->crc32) &&
                          aiLayStream(in, fresh->actors);
        fresh->player = left;
        check(laid && everything(*fresh) == memory,
              (std::string(name) + ": ... and laid back from the stream, the map is as it was").c_str());
    }

    void testComeBack(const char *valve)
    {
        auto game = map(valve, "c1a1");
        if (!game->ok)
            return;
        Game &g = *game;
        // A door opened, a monster dead, a while gone by.
        int door = -1;
        for (std::uint32_t i = 0; i < g.view.logicCount && door < 0; ++i)
        {
            const LogicRecord &r = g.view.logic[i];
            if (r.kind == static_cast<std::uint8_t>(LogicKind::Door) && r.brush != kNoBrush &&
                !(r.flags & kLogicStartOpen) && r.waitMs < 0)
                door = static_cast<int>(i);
        }
        int monster = -1;
        for (int i = 0; i < g.actors.count && monster < 0; ++i)
        {
            const ActorState &a = g.actors.states[i];
            if (a.active && fights(a.kind) && canBeHurt(a.kind))
                monster = i;
        }
        check(door >= 0 && monster >= 0, "c1a1 has a door that stays open and a monster");
        if (door < 0 || monster < 0)
            return;
        g.player.origin[0] = fxFromInt(-4000); // (out of everyone's way)
        logicUse(g.logic, g.player, door, -1, kUseToggle);
        // (Shot down, a few rounds at a time: a body, not gibs.)
        for (int n = 0; n < 40 && g.actors.states[monster].ai < kAiDying; ++n)
        {
            monsterHurt(g.logic, monster, 8, true);
            g.frame();
        }
        play(g, 200);
        const fx doorAt[3] = {g.brushStates[g.view.logic[door].brush].pos[0],
                              g.brushStates[g.view.logic[door].brush].pos[1],
                              g.brushStates[g.view.logic[door].brush].pos[2]};
        const ActorState body = g.actors.states[monster];
        check(g.logic.states[door].move == MoveState::AtTop && body.ai >= kAiDying, "... the door is open, the monster down");

        // Left: kept on the card, with someone who went along.
        MemoryCard card;
        RunIndex run;
        std::uint8_t buffer[kMapStorePiece];
        std::int16_t went[kMaxVisitors];
        for (std::int16_t &one : went)
            one = -1;
        went[0] = static_cast<std::int16_t>(monster == 0 ? 1 : 0);
        const bool stored = runStore(card, run, "c1a1", g.view.header->crc32, storedBytes(g), went, 0, buffer,
                                     [&](hldata::detail::StreamOut &out)
                                     {
                                         streamMapState(out, g.logic, g.player, g.view.header->crc32);
                                         aiStreamState(out, g.actors);
                                     });
        check(stored && run.count == 1 && card.files.count("run/c1a1.mst") == 1 && card.files.count(kRunIndexFile) == 1,
              "left, the map is kept on the card, and the run's index with it");
        RunIndex again;
        check(runIndexRead(card, again) && again.count == 1 && std::strcmp(again.entries[0].name, "c1a1") == 0,
              "... the index reads back");

        // Come back to: begun afresh, then laid over; the one who went along
        // (and got there) is not in it.
        auto back = map(valve, "c1a1");
        std::vector<std::uint8_t> scratch;
        run.entries[0].landed = 1;
        check(runCheck(card, run.entries[0], scratch), "... whole, and of this map");
        const int other = went[0];
        const bool wasThere = back->actors.states[other].active;
        const bool laid = runLay(card, run.entries[0], scratch, buffer,
                                 [&](hldata::detail::StreamIn &in)
                                 {
                                     PlayerState left = back->player;
                                     const bool ok = layMapStateStream(in, back->logic, left, back->view.header->crc32);
                                     aiLayStream(in, back->actors);
                                     runSendAway(back->actors, run.entries[0].sentAway, run.entries[0].landed);
                                     return ok;
                                 });
        check(laid, "... and laid back over the map begun afresh");
        const BrushState &doorBack = back->brushStates[back->view.logic[door].brush];
        check(doorBack.pos[0] == doorAt[0] && doorBack.pos[1] == doorAt[1] && doorBack.pos[2] == doorAt[2] &&
                  back->logic.states[door].move == MoveState::AtTop,
              "come back to: the door opened is open");
        const ActorState &bodyBack = back->actors.states[monster];
        check(bodyBack.active && bodyBack.ai >= kAiDying && bodyBack.pos[0] == body.pos[0] && bodyBack.pos[1] == body.pos[1],
              "... the monster killed lies where it fell");
        check(!wasThere || !back->actors.states[other].active, "... and who went along with the player is not here");

        // A save made now has the map left in it; loaded on a card whose
        // folder was emptied since, the folder is as the save had it.
        {
            SaveIndex list;
            SaveData save;
            save.map = "c1a1a";
            SaveHeading heading;
            check(saveSlotWrite(card, list, kSlotQuick, save, heading, &run, false),
                  "a save is made with the map left in it");
            SaveData read;
            check(saveSlotRead(card, kSlotQuick, read) && read.visited.size() == 1 && !read.visitedByRef &&
                      std::strcmp(read.visited[0].name, "c1a1") == 0,
                  "... read back, it lists it");
            check(saveFileWhole(card, saveSlotFile(kSlotQuick)), "... and the file is whole, the map's file in it too");
            RunIndex emptied;
            runClear(card, emptied, 5);
            runFromSave(card, kSlotQuick, read, emptied, 6, scratch);
            check(emptied.count == 1 && emptied.runId == 6 && runCheck(card, emptied.entries[0], scratch),
                  "... and loaded, the map left is back in the run's folder, whole");
            // The one made coming into a map only names the folder.
            check(saveSlotWrite(card, list, kSlotArrival, save, heading, &emptied, true), "the arrival save names the folder");
            SaveData arrival;
            check(saveSlotRead(card, kSlotArrival, arrival) && arrival.visitedByRef && arrival.visitedRunId == 6,
                  "... read back, by reference");
            runFromSave(card, kSlotArrival, arrival, emptied, 7, scratch);
            check(emptied.count == 1, "... and loaded on the same run, the folder is kept as it is");
            // The game's own save names the folder too, and can be let go of
            // though it is not the player's to delete.
            check(saveSlotWrite(card, list, kSlotAuto, save, heading, &emptied, true), "the game's own save names the folder");
            SaveData own;
            check(saveSlotRead(card, kSlotAuto, own) && own.visitedByRef && own.visitedRunId == emptied.runId,
                  "... read back, by reference");
            const std::size_t ownBytes = card.files.at(saveSlotFile(kSlotAuto)).size();
            check(saveSlotWrite(card, list, kSlotManual, save, heading, &emptied) &&
                      card.files.at(saveSlotFile(kSlotManual)).size() > ownBytes,
                  "... smaller than a save holding the maps left");
            RunIndex same = emptied;
            runFromSave(card, kSlotAuto, own, same, 77, scratch);
            check(same.count == emptied.count && same.runId == emptied.runId, "... loaded on the same folder, it stays");
            check(!saveSlotDelete(card, list, kSlotAuto), "the player cannot delete it");
            check(saveSlotForget(card, list, kSlotAuto) && list.slots[kSlotAuto].status != kSaveGood &&
                      card.files.count(saveSlotFile(kSlotAuto)) == 0,
                  "... the game can");
            RunIndex other = emptied;
            other.runId = 99;
            runFromSave(card, kSlotArrival, arrival, other, 8, scratch);
            check(other.count == 0, "... on another run, nothing of it is");
            // (... which let go of the folder's files: back from the save.)
            RunIndex restored;
            runFromSave(card, kSlotQuick, read, restored, 9, scratch);
            check(restored.count == 1 && card.files.count("run/c1a1.mst") == 1,
                  "... and back again from the save that holds them");
            run = restored;
            // A map file spoilt on the card spoils a save made with it: the
            // old one is kept.
            card.files["run/c1a1.mst"][200] ^= 0x33;
            check(!saveSlotWrite(card, list, kSlotQuick, save, heading, &run, false) &&
                      saveFileWhole(card, saveSlotFile(kSlotQuick)),
                  "a save of a spoilt map file fails, and the save before it stays");
            card.files["run/c1a1.mst"][200] ^= 0x33;
        }

        // A map converted again since: laid over all the same, those in it
        // thinking afresh.
        check(runCheck(card, run.entries[0], scratch) &&
                  runLay(card, run.entries[0], scratch, buffer,
                         [&](hldata::detail::StreamIn &in)
                         {
                             PlayerState left = back->player;
                             bool same = true;
                             return layMapStateStream(in, back->logic, left, back->view.header->crc32 ^ 1u, &same) && !same;
                         }) &&
                  back->logic.states[door].move == MoveState::AtTop,
              "a map converted again since is laid back over, the door as open");
        // A file spoilt on the card: not either.
        card.files["run/c1a1.mst"][100] ^= 0x55;
        check(!runCheck(card, run.entries[0], scratch), "... nor a file spoilt on the card");

        // The oldest let go to make room.
        for (int n = 0; n < kStoredMapsMost + 2; ++n)
        {
            char name[16];
            std::snprintf(name, sizeof(name), "m%d", n);
            runStore(card, run, name, 1, 100, nullptr, 0, buffer,
                     [](hldata::detail::StreamOut &out)
                     {
                         std::uint8_t zero[100] = {};
                         out.put(zero, sizeof(zero));
                     });
        }
        check(run.count == kStoredMapsMost && runFind(run, "c1a1") < 0 && runFind(run, "m0") < 0 && runFind(run, "m1") < 0 &&
                  runFind(run, "m13") >= 0 && card.files.count("run/m0.mst") == 0,
              "more maps left than are kept: the oldest are let go, files and all");
        runClear(card, run, 77);
        check(run.count == 0 && run.runId == 77 && card.files.count("run/m13.mst") == 0, "a new run keeps nothing");
    }
    /// c1a2 left for c1a2d and come back to, the order the console takes:
    /// what goes along made, the map kept, the next begun and arrived in,
    /// played, left by its way back, and c1a2 laid back. A monster that was
    /// after the player still is, the crate moved is where it was left, the
    /// box broken is broken -- and the minds were laid, not thought afresh.
    void testFightAndCratesComeBack(const char *valve)
    {
        auto game = map(valve, "c1a2");
        if (!game->ok)
            return;
        Game &g = *game;
        auto changeTo = [](Game &on, const char *landmark)
        {
            for (int i = 0; i < on.logic.recordCount; ++i)
            {
                const LogicRecord &r = on.logic.records[i];
                if (r.kind == static_cast<std::uint8_t>(LogicKind::ChangeLevel) && r.extra[1] == nameHash(landmark))
                    return i;
            }
            return -1;
        };
        const int out = changeTo(g, "c1a2toc1a2d");
        check(out >= 0, "c1a2 has its way to c1a2d");
        if (out < 0)
            return;

        // What goes along, as the player stands at the landmark: the monster
        // to watch must be one who stays.
        std::int16_t went[kMaxVisitors];
        auto leave = [&](Game &from, int change)
        {
            const Landmark *at = findLandmark(from.view.landmarks, from.view.landmarkCount,
                                              from.logic.records[change].extra[1]);
            for (int k = 0; k < 3; ++k)
                from.player.origin[k] = at->origin[k];
            return makeArrival(from.logic, from.view.landmarks, from.view.landmarkCount, from.player, change,
                               from.view.modelRefs, went);
        };
        leave(g, out);
        auto goes = [&](int actor)
        {
            for (std::int16_t w : went)
                if (w == actor)
                    return true;
            return false;
        };
        // A monster who stays behind, shown the player (from the nearest path
        // node it can see, not too near) until it is after them.
        auto provoke = [&](int i)
        {
            const ActorState &z = g.actors.states[i];
            const fx eye[3] = {z.pos[0], z.pos[1], z.pos[2] + fxFromInt(48)};
            fx stand[3] = {0, 0, 0};
            std::int64_t best = -1;
            for (int k = 0; k < g.actors.nodeCount; ++k)
            {
                const PathNode &node = g.actors.nodes[k];
                const fx at[3] = {node.pos[0], node.pos[1], node.pos[2] + fxFromInt(36)};
                std::int64_t d = 0;
                for (int a = 0; a < 3; ++a)
                    d += static_cast<std::int64_t>(fxToInt(at[a] - eye[a])) * fxToInt(at[a] - eye[a]);
                if (d < 64 * 64 || (best >= 0 && d >= best) || !lineClear(*g.logic.world, eye, at))
                    continue;
                best = d;
                for (int a = 0; a < 3; ++a)
                    stand[a] = at[a];
            }
            for (int n = 0; best >= 0 && n < 300; ++n)
            {
                for (int a = 0; a < 3; ++a)
                    g.player.origin[a] = stand[a];
                g.player.health = 100;
                g.frame();
                if (aiOf(g.actors, i)->enemy == kAiPlayer)
                    return true;
            }
            return false;
        };
        int monster = -1;
        for (int i = 0; i < g.actors.count && monster < 0; ++i)
        {
            const ActorState &a = g.actors.states[i];
            if (a.active && a.script < 0 && fights(a.kind) && canBeHurt(a.kind) && !goes(i) &&
                aiOf(g.actors, i) != nullptr && provoke(i))
                monster = i;
        }
        check(monster >= 0, "c1a2 has a monster who stays behind, and the player provokes it");
        if (monster < 0)
            return;

        // A crate moved, a box broken.
        int crate = -1, box = -1;
        for (int i = 0; i < g.logic.recordCount; ++i)
        {
            const LogicRecord &r = g.logic.records[i];
            if (r.brush == kNoBrush)
                continue;
            if (crate < 0 && r.kind == static_cast<std::uint8_t>(LogicKind::Pushable))
                crate = i;
            if (box < 0 && r.kind == static_cast<std::uint8_t>(LogicKind::Breakable) && r.name == 0 &&
                !(r.flags & kLogicTriggerOnly))
                box = i;
        }
        check(crate >= 0 && box >= 0, "c1a2 has a crate and a box");
        if (crate < 0 || box < 0)
            return;
        fx crateAt[3];
        for (int k = 0; k < 3; ++k)
            crateAt[k] = g.brushStates[g.logic.records[crate].brush].pos[k];
        crateAt[0] += fxFromInt(40);
        logicPlaceBrush(g.logic, crate, crateAt);
        logicStrike(g.logic, g.player, box, 10000, kDmgGeneric, true);
        g.frame();
        check(g.logic.states[box].dead, "... the box broken");
        for (int k = 0; k < 3; ++k)
            crateAt[k] = g.brushStates[g.logic.records[crate].brush].pos[k];

        // Left: the arrival made where the player stands, the map kept.
        const Arrival arrival = leave(g, out);
        MemoryCard card;
        RunIndex run;
        std::uint8_t buffer[kMapStorePiece];
        g.logic.pendingChange = -1;
        check(runStore(card, run, "c1a2", g.view.header->crc32, storedBytes(g), went, runFamiliesOf(g.actors), buffer,
                       [&](hldata::detail::StreamOut &o)
                       {
                           streamMapState(o, g.logic, g.player, g.view.header->crc32);
                           aiStreamState(o, g.actors);
                       }),
              "c1a2 left, it is kept");

        // c1a2d: arrived in, played a while, left by the way back.
        auto next = map(valve, "c1a2d");
        if (!next->ok)
            return;
        Game &d = *next;
        std::uint8_t placed = 0;
        applyArrival(d.logic, d.view.landmarks, d.view.landmarkCount, d.view.nameHashes, d.view.nameCount, d.player,
                     arrival, d.view.modelRefs, &placed);
        run.entries[0].landed = placed;
        for (int n = 0; n < 60; ++n)
        {
            d.player.health = 100;
            d.frame();
        }
        const int back = changeTo(d, "c1a2toc1a2d");
        check(back >= 0, "c1a2d has its way back to c1a2");
        if (back < 0)
            return;
        const Arrival home = leave(d, back);

        // c1a2 again: begun afresh, laid back over, arrived in.
        auto again = map(valve, "c1a2");
        Game &h = *again;
        std::vector<std::uint8_t> scratch;
        check(runCheck(card, run.entries[0], scratch), "... c1a2's file is whole");
        bool minds = false;
        const bool laid = runLay(card, run.entries[0], scratch, buffer,
                                 [&](hldata::detail::StreamIn &in)
                                 {
                                     PlayerState left = h.player;
                                     if (!layMapStateStream(in, h.logic, left, h.view.header->crc32))
                                         return false;
                                     minds = aiLayStream(in, h.actors);
                                     runSendAway(h.actors, run.entries[0].sentAway, run.entries[0].landed);
                                     return true;
                                 });
        applyArrival(h.logic, h.view.landmarks, h.view.landmarkCount, h.view.nameHashes, h.view.nameCount, h.player,
                     home, h.view.modelRefs);
        check(laid && minds, "come back to c1a2: the map and its monsters' minds are laid back");
        const AiMonster *mind = aiOf(h.actors, monster);
        check(mind != nullptr && mind->enemy == kAiPlayer, "... the monster is still after the player");
        const fx *crateBack = h.brushStates[h.logic.records[crate].brush].pos;
        check(crateBack[0] == crateAt[0] && crateBack[1] == crateAt[1] && crateBack[2] == crateAt[2],
              "... the crate is where it was left");
        check(h.logic.states[box].dead && !h.brushStates[h.logic.records[box].brush].active,
              "... and the box broken is broken");
    }

    /// The ChangeLevel record of `on` by the landmark `landmark`, or -1.
    int wayBy(Game &on, const char *landmark)
    {
        for (int i = 0; i < on.logic.recordCount; ++i)
        {
            const LogicRecord &r = on.logic.records[i];
            if (r.kind == static_cast<std::uint8_t>(LogicKind::ChangeLevel) && r.extra[1] == nameHash(landmark))
                return i;
        }
        return -1;
    }

    /// The logic record of `on` that is the global entity `name` of kind
    /// `kind`, or -1.
    int sharedRecord(const Game &on, std::uint32_t name, LogicKind kind)
    {
        for (std::uint32_t e = 0; e < on.view.entityCount; ++e)
        {
            const EntityRecord &entity = on.view.entities[e];
            if (entity.classId == static_cast<std::uint16_t>(EntityClass::GlobalName) &&
                !(entity.flags & kGlobalOfActor) && entity.reserved[0] == name &&
                on.view.logic[entity.reserved[1]].kind == static_cast<std::uint8_t>(kind))
                return static_cast<int>(entity.reserved[1]);
        }
        return -1;
    }

    const GlobalEnt *sharedEntry(const std::vector<GlobalEnt> &table, std::uint32_t name)
    {
        for (const GlobalEnt &entry : table)
            if (entry.name == name)
                return &entry;
        return nullptr;
    }

    bool sharedHere(const Game &on, int record)
    {
        return !on.logic.states[record].dead || on.brushStates[on.logic.records[record].brush].active;
    }

    /// What the maps share (HlGlobalEnts.hpp): c1a2's crates are c1a2d's.
    /// One pushed by the way across goes across, and back, where it was
    /// put; one broken is broken in both; one left behind is not in the
    /// other map as well. And the elevator's doors from c1a1c come into
    /// c1a2 as they were, open.
    void testSharedGoAcross(const char *valve)
    {
        auto game = map(valve, "c1a2");
        if (!game->ok)
            return;
        Game &g = *game;
        std::vector<GlobalEnt> table;
        const std::uint32_t c1a2 = nameHash("c1a2"), c1a2d = nameHash("c1a2d");
        globalsSettle(g.logic, g.view.entities, g.view.entityCount, table, c1a2);
        check(table.size() >= 9, "c1a2's crates are in the table");
        const int out = wayBy(g, "c1a2toc1a2d");
        check(out >= 0, "c1a2 has its way to c1a2d");
        if (out < 0)
            return;
        const Landmark *mark = findLandmark(g.view.landmarks, g.view.landmarkCount, g.logic.records[out].extra[1]);
        // A crate the landmark sees, one it does not, and a box to break.
        std::uint32_t crateName = 0, farName = 0, boxName = 0;
        int crate = -1, box = -1;
        for (std::uint32_t e = 0; e < g.view.entityCount; ++e)
        {
            const EntityRecord &entity = g.view.entities[e];
            if (entity.classId != static_cast<std::uint16_t>(EntityClass::GlobalName) || (entity.flags & kGlobalOfActor))
                continue;
            const int r = static_cast<int>(entity.reserved[1]);
            const LogicRecord &rec = g.logic.records[r];
            if (rec.brush == kNoBrush)
                continue;
            const MoverHull &hull = g.logic.movers[rec.brush];
            const bool seen = hldata::detail::globalGoes(g.logic, *mark, hull.mins, hull.maxs);
            if (rec.kind == static_cast<std::uint8_t>(LogicKind::Pushable) && seen && crate < 0)
            {
                crate = r;
                crateName = entity.reserved[0];
            }
            else if (rec.kind == static_cast<std::uint8_t>(LogicKind::Pushable) && !seen && farName == 0)
                farName = entity.reserved[0];
            else if (rec.kind == static_cast<std::uint8_t>(LogicKind::Breakable) && seen && box < 0 &&
                     !(rec.flags & kLogicTriggerOnly))
            {
                box = r;
                boxName = entity.reserved[0];
            }
        }
        check(crate >= 0 && box >= 0, "c1a2 has a shared crate and box by the way across");
        if (crate < 0 || box < 0)
            return;
        fx crateAt[3];
        for (int k = 0; k < 3; ++k)
            crateAt[k] = g.brushStates[g.logic.records[crate].brush].pos[k];
        crateAt[1] += fxFromInt(16);
        logicPlaceBrush(g.logic, g.logic.records[crate].brush, crateAt);
        logicStrike(g.logic, g.player, box, 10000, kDmgGeneric, true);
        g.frame();
        check(!sharedHere(g, box), "... the box broken");
        for (int k = 0; k < 3; ++k)
            crateAt[k] = g.brushStates[g.logic.records[crate].brush].pos[k];
        fx crateMins[3];
        for (int k = 0; k < 3; ++k)
            crateMins[k] = g.logic.movers[g.logic.records[crate].brush].mins[k] - mark->origin[k];

        // Left by the way across.
        globalsNote(g.logic, g.view.entities, g.view.entityCount, table, c1a2);
        check(sharedEntry(table, boxName) != nullptr && sharedEntry(table, boxName)->state == kGlobalDead,
              "... gone for good in the table");
        std::vector<GlobalCarried> carried;
        globalsCarry(g.logic, g.view.entities, g.view.entityCount, table, c1a2, mark, carried);
        bool crateGoes = false;
        for (const GlobalCarried &one : carried)
            crateGoes = crateGoes || one.name == crateName;
        check(crateGoes, "... the crate goes along");
        for (int k = 0; k < 3; ++k)
            g.player.origin[k] = mark->origin[k];
        const Arrival arrival =
            makeArrival(g.logic, g.view.landmarks, g.view.landmarkCount, g.player, out, g.view.modelRefs);

        // c1a2d, begun afresh: the box gone, the crates there before arriving
        // in c1a2 still -- then the one that came along is here.
        auto next = map(valve, "c1a2d");
        if (!next->ok)
            return;
        Game &d = *next;
        globalsSettle(d.logic, d.view.entities, d.view.entityCount, table, c1a2d);
        const int dCrate = sharedRecord(d, crateName, LogicKind::Pushable);
        const int dBox = sharedRecord(d, boxName, LogicKind::Breakable);
        const int dFar = farName != 0 ? sharedRecord(d, farName, LogicKind::Pushable) : -1;
        check(dCrate >= 0 && dBox >= 0, "c1a2d has the crate and the box");
        if (dCrate < 0 || dBox < 0)
            return;
        check(!sharedHere(d, dBox), "... the box is broken in c1a2d too");
        check(!sharedHere(d, dCrate), "... the crate is not in c1a2d before it comes");
        applyArrival(d.logic, d.view.landmarks, d.view.landmarkCount, d.view.nameHashes, d.view.nameCount, d.player,
                     arrival, d.view.modelRefs);
        const Landmark *dMark = findLandmark(d.view.landmarks, d.view.landmarkCount, arrival.landmark);
        globalsArrive(d.logic, d.view.entities, d.view.entityCount, table, c1a2d, dMark, carried);
        check(sharedHere(d, dCrate), "... and is there once it has");
        bool same = true;
        for (int k = 0; k < 3; ++k)
            same = same && d.logic.movers[d.logic.records[dCrate].brush].mins[k] - dMark->origin[k] == crateMins[k];
        check(same, "... where it was put");
        check(sharedEntry(table, crateName)->map == c1a2d, "... the table has it in c1a2d");
        if (dFar >= 0)
            check(!sharedHere(d, dFar), "... one left behind in c1a2 is not in c1a2d");
        for (int n = 0; n < 30; ++n)
            d.frame();

        // Back to c1a2 (begun afresh: what was not kept), by the same way.
        const int back = wayBy(d, "c1a2toc1a2d");
        check(back >= 0, "c1a2d has its way back");
        if (back < 0)
            return;
        globalsNote(d.logic, d.view.entities, d.view.entityCount, table, c1a2d);
        globalsCarry(d.logic, d.view.entities, d.view.entityCount, table, c1a2d, dMark, carried);
        for (int k = 0; k < 3; ++k)
            d.player.origin[k] = dMark->origin[k];
        const Arrival home =
            makeArrival(d.logic, d.view.landmarks, d.view.landmarkCount, d.player, back, d.view.modelRefs);
        auto again = map(valve, "c1a2");
        Game &h = *again;
        globalsSettle(h.logic, h.view.entities, h.view.entityCount, table, c1a2);
        check(!sharedHere(h, box) && !sharedHere(h, crate), "back in c1a2: the box broken, the crate not yet back");
        applyArrival(h.logic, h.view.landmarks, h.view.landmarkCount, h.view.nameHashes, h.view.nameCount, h.player,
                     home, h.view.modelRefs);
        globalsArrive(h.logic, h.view.entities, h.view.entityCount, table, c1a2,
                      findLandmark(h.view.landmarks, h.view.landmarkCount, home.landmark), carried);
        const fx *crateBack = h.brushStates[h.logic.records[crate].brush].pos;
        check(sharedHere(h, crate) && crateBack[0] == crateAt[0] && crateBack[1] == crateAt[1] &&
                  crateBack[2] == crateAt[2],
              "... then the crate is back where it was pushed to");
        check(sharedEntry(table, crateName)->map == c1a2, "... and the table has it in c1a2");
    }

    /// c1a1c's elevator doors, opened, come into c1a2 open.
    void testSharedDoors(const char *valve)
    {
        auto game = map(valve, "c1a1c");
        if (!game->ok)
            return;
        Game &g = *game;
        std::vector<GlobalEnt> table;
        const std::uint32_t c1a1c = nameHash("c1a1c"), c1a2 = nameHash("c1a2");
        globalsSettle(g.logic, g.view.entities, g.view.entityCount, table, c1a1c);
        int out = -1;
        for (int i = 0; i < g.logic.recordCount && out < 0; ++i)
        {
            const LogicRecord &r = g.logic.records[i];
            if (r.kind == static_cast<std::uint8_t>(LogicKind::ChangeLevel) &&
                std::strcmp(g.view.strings + r.extra[0], "c1a2") == 0)
                out = i;
        }
        check(out >= 0, "c1a1c has its way to c1a2");
        if (out < 0)
            return;
        const Landmark *mark = findLandmark(g.view.landmarks, g.view.landmarkCount, g.logic.records[out].extra[1]);
        std::uint32_t doorName = nameHash("c1a2_trans_ele1");
        int door = -1;
        for (const LogicKind kind : {LogicKind::Door, LogicKind::DoorRotating})
            door = door >= 0 ? door : sharedRecord(g, doorName, kind);
        check(door >= 0, "c1a1c has the elevator's door");
        if (door < 0)
            return;
        // Opened all the way.
        logicUse(g.logic, g.player, door, -1, kUseOn, 0);
        for (int n = 0; n < 600 && g.logic.states[door].move != MoveState::AtTop; ++n)
            g.frame();
        const MoveState was = g.logic.states[door].move;
        check(was == MoveState::AtTop || was == MoveState::GoingUp, "... opened");
        fx doorMins[3];
        for (int k = 0; k < 3; ++k)
            doorMins[k] = g.logic.movers[g.logic.records[door].brush].mins[k] - mark->origin[k];
        std::vector<GlobalCarried> carried;
        globalsNote(g.logic, g.view.entities, g.view.entityCount, table, c1a1c);
        globalsCarry(g.logic, g.view.entities, g.view.entityCount, table, c1a1c, mark, carried);
        for (int k = 0; k < 3; ++k)
            g.player.origin[k] = mark->origin[k];
        const Arrival arrival =
            makeArrival(g.logic, g.view.landmarks, g.view.landmarkCount, g.player, out, g.view.modelRefs);

        auto next = map(valve, "c1a2");
        if (!next->ok)
            return;
        Game &h = *next;
        globalsSettle(h.logic, h.view.entities, h.view.entityCount, table, c1a2);
        applyArrival(h.logic, h.view.landmarks, h.view.landmarkCount, h.view.nameHashes, h.view.nameCount, h.player,
                     arrival, h.view.modelRefs);
        const Landmark *hMark = findLandmark(h.view.landmarks, h.view.landmarkCount, arrival.landmark);
        globalsArrive(h.logic, h.view.entities, h.view.entityCount, table, c1a2, hMark, carried);
        int there = -1;
        for (const LogicKind kind : {LogicKind::Door, LogicKind::DoorRotating})
            there = there >= 0 ? there : sharedRecord(h, doorName, kind);
        check(there >= 0, "c1a2 has the elevator's door");
        if (there < 0 || hMark == nullptr)
            return;
        check(h.logic.states[there].move == was, "... in c1a2 it is as it was left");
        bool same = true;
        for (int k = 0; k < 3; ++k)
            same = same && h.logic.movers[h.logic.records[there].brush].mins[k] - hMark->origin[k] == doorMins[k];
        check(same, "... and where");
        check(sharedEntry(table, doorName) != nullptr && sharedEntry(table, doorName)->map == c1a2,
              "... the table has it in c1a2");
    }
} // namespace

namespace
{
    /// A monster with no name near the way out, after the player, goes
    /// along as the game takes it: in the Arrival, before those who have
    /// nothing to do with the player, and standing in the next map.
    void testAttackersFollow(const char *valve)
    {
        auto game = map(valve, "c1a2");
        if (!game->ok)
            return;
        Game &g = *game;
        const int out = wayBy(g, "c1a2toc1a2d");
        check(out >= 0, "c1a2 has its way to c1a2d");
        if (out < 0)
            return;
        const Landmark *at = findLandmark(g.view.landmarks, g.view.landmarkCount, g.logic.records[out].extra[1]);
        for (int k = 0; k < 3; ++k)
            g.player.origin[k] = at->origin[k];
        std::int16_t went[kMaxVisitors];
        makeArrival(g.logic, g.view.landmarks, g.view.landmarkCount, g.player, out, g.view.modelRefs, went);
        int monster = -1;
        for (const std::int16_t who : went)
        {
            if (who >= 0 && monster < 0 && g.actors.states[who].nameHash == 0 && fights(g.actors.states[who].kind) &&
                aiOf(g.actors, who) != nullptr)
                monster = who;
        }
        check(monster >= 0, "a monster with no name by c1a2's way to c1a2d would come along");
        if (monster < 0)
            return;
        // After the player, and hurt: the first to come, there being no one
        // who follows; and it comes as it is.
        AiMonster &mind = *aiOf(g.actors, monster);
        mind.enemy = kAiPlayer;
        mind.memory |= kMemoryProvoked;
        for (int k = 0; k < 3; ++k)
            mind.enemyLkp[k] = at->origin[k] + fxFromInt(k == 2 ? 0 : 50);
        g.actors.states[monster].health = 3;
        const Arrival arrival =
            makeArrival(g.logic, g.view.landmarks, g.view.landmarkCount, g.player, out, g.view.modelRefs, went);
        check(went[0] == monster, "... and after the player, it comes first");
        VisitorMinds minds;
        visitorMindsCarry(g.actors, arrival, went, at, minds);
        check(minds.minds.size() >= 1 && minds.minds[0].visitor == 0, "... its mind with it");

        auto next = map(valve, "c1a2d");
        if (!next->ok)
            return;
        Game &d = *next;
        std::uint8_t placed = 0;
        std::int16_t to[kMaxVisitors];
        applyArrival(d.logic, d.view.landmarks, d.view.landmarkCount, d.view.nameHashes, d.view.nameCount, d.player,
                     arrival, d.view.modelRefs, &placed, to);
        const Landmark *come = findLandmark(d.view.landmarks, d.view.landmarkCount, arrival.landmark);
        bool stands = false;
        for (int i = d.actors.recordCount; i < d.actors.count && come != nullptr; ++i)
        {
            const ActorState &a = d.actors.states[i];
            stands = stands || (a.active && a.kind == g.actors.states[monster].kind &&
                                std::abs(fxToInt(a.pos[0] - come->origin[0] - arrival.visitors[0].offset[0])) <= 1 &&
                                std::abs(fxToInt(a.pos[1] - come->origin[1] - arrival.visitors[0].offset[1])) <= 1);
        }
        check((placed & 1) && stands && to[0] >= d.actors.recordCount,
              "... it stands in c1a2d where it was from the landmark, in a place kept for those who come");
        visitorMindsArrive(d.actors, minds, to, come);
        const AiMonster *there = to[0] >= 0 ? aiFind(d.actors, to[0]) : nullptr;
        check(there != nullptr && there->enemy == kAiPlayer && (there->memory & kMemoryProvoked) &&
                  d.actors.states[to[0]].health == 3,
              "... in c1a2d it is after the player still, as hurt as it was");
        check(there != nullptr && come != nullptr && there->enemyLkp[0] == come->origin[0] + fxFromInt(50) &&
                  there->enemyLkp[2] == come->origin[2],
              "... and looks for them where it last saw them, from this map's landmark");
        // And goes on: it thinks, and is after them.
        for (int n = 0; n < 60; ++n)
        {
            d.player.health = 100;
            d.frame();
        }
        const AiMonster *later = to[0] >= 0 ? aiFind(d.actors, to[0]) : nullptr;
        check(later != nullptr && d.actors.states[to[0]].active &&
                  (later->enemy == kAiPlayer || d.actors.states[to[0]].ai >= kAiDying),
              "... and a while after, it still is");
    }

    // What a build before version 12 wrote, four at most coming along.
    RunEntryOld oldEntry(const RunEntry &entry)
    {
        RunEntryOld old{};
        std::memcpy(old.name, entry.name, sizeof(old.name));
        old.level = entry.level;
        old.bytes = entry.bytes;
        old.crc = entry.crc;
        old.stamp = entry.stamp;
        for (int v = 0; v < kOldVisitors; ++v)
            old.sentAway[v] = entry.sentAway[v];
        old.landed = entry.landed;
        return old;
    }
    std::vector<std::uint8_t> oldIndex(const RunIndex &index)
    {
        std::vector<std::uint8_t> bytes(4 + 12);
        std::memcpy(bytes.data(), kRunIndexMagicOld, 4);
        std::memcpy(bytes.data() + 4, &index, 12);
        for (int k = 0; k < kStoredMapsMost; ++k)
        {
            const RunEntryOld old = oldEntry(index.entries[k]);
            const auto *at = reinterpret_cast<const std::uint8_t *>(&old);
            bytes.insert(bytes.end(), at, at + sizeof(old));
        }
        const std::uint32_t crc = crc32(bytes.data(), static_cast<std::uint32_t>(bytes.size()));
        const auto *at = reinterpret_cast<const std::uint8_t *>(&crc);
        bytes.insert(bytes.end(), at, at + 4);
        return bytes;
    }
    /// A kept map's file with the heading of version 1; `crc` its tail's.
    std::vector<std::uint8_t> oldMapFile(const std::vector<std::uint8_t> &file, std::uint32_t &crc)
    {
        MapStoreHead head;
        std::memcpy(&head, file.data(), sizeof(head));
        MapStoreHeadOld old{};
        std::memcpy(old.magic, head.magic, 4);
        old.version = 1;
        old.flags = head.flags;
        old.map = head.map;
        old.level = head.level;
        old.bytes = head.bytes;
        old.stamp = head.stamp;
        for (int v = 0; v < kOldVisitors; ++v)
            old.sentAway[v] = head.sentAway[v];
        std::vector<std::uint8_t> bytes(sizeof(old));
        std::memcpy(bytes.data(), &old, sizeof(old));
        bytes.insert(bytes.end(), file.begin() + sizeof(head), file.end() - sizeof(MapStoreTail));
        MapStoreTail tail{crc32(bytes.data(), static_cast<std::uint32_t>(bytes.size())), {}};
        std::memcpy(tail.magic, kMapStoreEnd, 4);
        crc = tail.crc;
        const auto *at = reinterpret_cast<const std::uint8_t *>(&tail);
        bytes.insert(bytes.end(), at, at + sizeof(tail));
        return bytes;
    }

    /// What a build before version 12 left on the card -- a map's state and
    /// its monsters' minds with four spare places, not eight; a kept map's
    /// file with the heading of version 1; the run's index and a save's
    /// trailer of RunEntryOld -- is read, and laid, as it was meant.
    void testOldForms(const char *valve)
    {
        auto game = map(valve, "c1a1");
        if (!game->ok)
            return;
        Game &g = *game;
        play(g, 120);
        const std::uint32_t level = g.view.header->crc32;
        const int fewer = kMaxVisitors - kOldVisitors;
        check(g.actors.count - g.actors.recordCount == kMaxVisitors, "a map has room for eight to come along");
        std::vector<std::uint8_t> state, minds;
        {
            const hldata::detail::FewerActors scope(g.logic, fewer);
            g.ai.actorCount -= fewer;
            state = takeMapState(g.logic, g.player, level);
            aiAppendState(minds, g.actors);
            g.ai.actorCount += fewer;
        }
        check(g.actors.count - g.actors.recordCount == kMaxVisitors && g.ai.actorCount == g.actors.count,
              "(written as a build before did)");
        auto back = map(valve, "c1a1");
        check(layMapState(state.data(), state.size(), back->logic, back->player, level) &&
                  back->actors.count == g.actors.count,
              "a map's state written with four spare places lays over the map with eight");
        bool same = true;
        for (int i = 0; i < g.actors.count - fewer; ++i)
        {
            const ActorState &a = g.actors.states[i], &b = back->actors.states[i];
            same = same && a.active == b.active && a.pos[0] == b.pos[0] && a.pos[1] == b.pos[1] && a.ai == b.ai;
        }
        for (int i = g.actors.count - fewer; i < g.actors.count; ++i)
            same = same && !back->actors.states[i].active;
        check(same, "... everyone as they were, the four places more empty");
        check(aiLayState(minds.data(), minds.size(), back->actors), "... and so are its monsters' minds");
        bool thoughts = true;
        int thinking = 0;
        for (int i = 0; i < g.actors.count - fewer; ++i)
        {
            const AiMonster *a = aiFind(g.actors, i), *b = aiFind(back->actors, i);
            if (a == nullptr)
                continue;
            ++thinking;
            thoughts = thoughts && b != nullptr && a->enemy == b->enemy && a->scheduleId == b->scheduleId &&
                       a->maxHealth == b->maxHealth;
        }
        check(thinking > 0 && thoughts, "... as they were");

        // A kept map's file and the run's index as a build before wrote
        // them: read, checked and laid back.
        MemoryCard card;
        RunIndex run;
        std::uint8_t buffer[kMapStorePiece];
        std::int16_t went[kMaxVisitors];
        for (std::int16_t &one : went)
            one = -1;
        int someone = -1;
        for (int i = 0; i < g.actors.recordCount && someone < 0; ++i)
            someone = g.actors.states[i].active && aiFind(g.actors, i) != nullptr ? i : -1;
        went[0] = static_cast<std::int16_t>(someone);
        check(someone >= 0 && runStore(card, run, "c1a1", level, storedBytes(g), went, 0, buffer,
                                       [&](hldata::detail::StreamOut &o)
                                       {
                                           streamMapState(o, g.logic, g.player, level);
                                           aiStreamState(o, g.actors);
                                       }),
              "c1a1 kept");
        std::uint32_t crc = 0;
        card.files["run/c1a1.mst"] = oldMapFile(card.files["run/c1a1.mst"], crc);
        run.entries[0].bytes = static_cast<std::uint32_t>(card.files["run/c1a1.mst"].size());
        run.entries[0].crc = crc;
        card.files[kRunIndexFile] = oldIndex(run);
        RunIndex read;
        check(runIndexRead(card, read) && read.count == 1 && read.entries[0].sentAway[0] == someone &&
                  read.entries[0].sentAway[kOldVisitors] == -1 && read.entries[0].sentAway[kMaxVisitors - 1] == -1 &&
                  read.entries[0].bytes == run.entries[0].bytes,
              "the run's index as a build before wrote it reads, with no more who went along");
        read.entries[0].landed = 1;
        auto laidBack = map(valve, "c1a1");
        std::vector<std::uint8_t> scratch;
        check(runCheck(card, read.entries[0], scratch), "... its map's file, of version 1, is whole");
        bool mindsBack = false;
        const bool laid = runLay(card, read.entries[0], scratch, buffer,
                                 [&](hldata::detail::StreamIn &in)
                                 {
                                     PlayerState left = laidBack->player;
                                     if (!layMapStateStream(in, laidBack->logic, left, level))
                                         return false;
                                     mindsBack = aiLayStream(in, laidBack->actors);
                                     runSendAway(laidBack->actors, read.entries[0].sentAway, read.entries[0].landed);
                                     return true;
                                 });
        check(laid && mindsBack && !laidBack->actors.states[someone].active,
              "... and is laid back, minds and all, without who went along");

        // A save's trailer of RunEntryOld.
        SaveIndex list;
        SaveData save;
        save.map = "c1a1a";
        SaveHeading heading;
        check(saveSlotWrite(card, list, kSlotQuick, save, heading, &read, false), "a save holding it is made");
        std::vector<std::uint8_t> &file = card.files[saveSlotFile(kSlotQuick)];
        SaveHeader header;
        std::memcpy(&header, file.data(), sizeof(header));
        const std::size_t at = kSaveHeadBytes + header.payloadBytes;
        VisitedHead head;
        std::memcpy(&head, file.data() + at, sizeof(head));
        check((head.flags & kVisitedWide) && head.count == 1, "... its table of this build's");
        std::vector<RunEntryOld> olds;
        for (int k = 0; k < head.count; ++k)
        {
            RunEntry entry;
            std::memcpy(&entry, file.data() + at + sizeof(head) + k * sizeof(entry), sizeof(entry));
            olds.push_back(oldEntry(entry));
        }
        const std::size_t oldTable = olds.size() * sizeof(RunEntryOld);
        std::vector<std::uint8_t> rebuilt(file.begin(), file.begin() + static_cast<std::ptrdiff_t>(at));
        head.flags = static_cast<std::uint16_t>(head.flags & ~kVisitedWide);
        head.bytes = static_cast<std::uint32_t>(head.bytes - head.count * sizeof(RunEntry) + oldTable);
        head.tableCrc = crc32(reinterpret_cast<const std::uint8_t *>(olds.data()), static_cast<std::uint32_t>(oldTable));
        const auto *headAt = reinterpret_cast<const std::uint8_t *>(&head);
        rebuilt.insert(rebuilt.end(), headAt, headAt + sizeof(head));
        const auto *tableAt = reinterpret_cast<const std::uint8_t *>(olds.data());
        rebuilt.insert(rebuilt.end(), tableAt, tableAt + oldTable);
        rebuilt.insert(rebuilt.end(), file.begin() + static_cast<std::ptrdiff_t>(at + sizeof(head) + head.count * sizeof(RunEntry)),
                       file.end());
        file = rebuilt;
        SaveData readSave;
        check(saveSlotRead(card, kSlotQuick, readSave) && readSave.visited.size() == 1 &&
                  readSave.visited[0].sentAway[0] == someone && readSave.visited[0].sentAway[kOldVisitors] == -1,
              "a save's trailer as a build before wrote it reads");
        check(saveFileWhole(card, saveSlotFile(kSlotQuick)), "... the save is whole");
        RunIndex emptied;
        runClear(card, emptied, 5);
        runFromSave(card, kSlotQuick, readSave, emptied, 6, scratch);
        check(emptied.count == 1 && runCheck(card, emptied.entries[0], scratch),
              "... and loaded, its map's file is back in the run's folder, whole");
    }

    /// A small map file, for the folder's own tests.
    bool storeSmall(MemoryCard &card, RunIndex &run, const char *name, std::uint8_t families = 0)
    {
        std::uint8_t buffer[kMapStorePiece];
        return runStore(card, run, name, 1, 100, nullptr, families, buffer,
                        [](hldata::detail::StreamOut &out)
                        {
                            std::uint8_t zero[100] = {};
                            out.put(zero, sizeof(zero));
                        });
    }

    /// The game's own save loaded after the maps have changed since it was
    /// made (ways taken after it): the maps left before it are still as it
    /// had them; those left after it are not its, and go.
    void testOlderSaveKeepsEarlier()
    {
        MemoryCard card;
        RunIndex run;
        runClear(card, run, 3);
        check(storeSmall(card, run, "ma") && storeSmall(card, run, "mb"), "two maps left");
        SaveIndex list;
        SaveData save;
        save.map = "mc";
        SaveHeading heading;
        check(saveSlotWrite(card, list, kSlotAuto, save, heading, &run, true), "the game's save in the third, naming the folder");
        // On: the third left, the first come back to (no longer kept).
        check(storeSmall(card, run, "mc"), "... the third left");
        runDrop(card, run, runFind(run, "ma"));
        runIndexWrite(card, run);
        SaveData older;
        check(saveSlotRead(card, kSlotAuto, older) && older.visitedByRef && older.visitedGeneration < run.generation,
              "... the save is older than the folder");
        std::vector<std::uint8_t> scratch;
        const std::uint32_t was = run.generation;
        runFromSave(card, kSlotAuto, older, run, 9, scratch);
        check(run.runId == 3 && runFind(run, "mb") >= 0 && card.files.count("run/mb.mst") == 1,
              "loaded: the map left before it and not since is kept, as it was");
        check(runFind(run, "mc") < 0 && card.files.count("run/mc.mst") == 0, "... the one left after it is not");
        check(runFind(run, "ma") < 0 && run.generation > was, "... (the one come back to since is gone), and the folder has changed");
        RunIndex onCard;
        check(runIndexRead(card, onCard) && onCard.count == run.count && onCard.generation == run.generation,
              "... the index on the card says so");
        // A save made later than the folder (it went back): nothing of it is.
        SaveData later = older;
        later.visitedGeneration = run.generation + 5;
        runFromSave(card, kSlotAuto, later, run, 10, scratch);
        check(run.count == 0 && run.runId == 10, "a save of the run the folder does not know: nothing kept");
    }

    /// Who came in from next door and stays: their families are noted with
    /// the map kept, for the code they need to be loaded coming back.
    void testKeptFamilies(const char *valve)
    {
        auto game = map(valve, "c1a2");
        if (!game->ok)
            return;
        Game &g = *game;
        check(runFamiliesOf(g.actors) == 0, "a map with no one come in: no families noted");
        const int spare = g.actors.recordCount;
        check(spare < g.actors.count, "c1a2 has spare places");
        if (spare >= g.actors.count)
            return;
        g.actors.states[spare].kind = static_cast<std::uint8_t>(ActorKind::Grunt);
        g.actors.states[spare].active = true;
        const std::uint8_t families = runFamiliesOf(g.actors);
        check(families == familyBit(kFamilyMilitary), "a soldier come in: the soldiers' family");
        MemoryCard card;
        RunIndex run;
        check(storeSmall(card, run, "c1a2", families), "the map kept");
        RunIndex onCard;
        check(runIndexRead(card, onCard) && onCard.count == 1 && onCard.entries[0].families == families,
              "... the index on the card has them");
        g.actors.states[spare].active = false;
        check(runFamiliesOf(g.actors) == 0, "... not once he has gone");
    }
} // namespace

int main()
{
    const char *valve = std::getenv("HLDS_VALVE_DIR");
    if (valve == nullptr || *valve == '\0')
    {
        std::printf("test_revisit: HLDS_VALVE_DIR not set, the game's maps were not read\n");
        return 77;
    }
    for (const char *name : {"c1a0", "c1a1", "c2a2d", "c4a1"})
        testStreamIsTheState(valve, name);
    testComeBack(valve);
    testFightAndCratesComeBack(valve);
    testSharedGoAcross(valve);
    testSharedDoors(valve);
    testAttackersFollow(valve);
    testOldForms(valve);
    testOlderSaveKeepsEarlier();
    testKeptFamilies(valve);
    if (g_failures == 0)
        std::printf("test_revisit: ok\n");
    return g_failures == 0 ? 0 : 1;
}
