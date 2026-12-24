// A demo sent map by map (shared/HlDemo.hpp): real bytes, over a radio that
// loses frames, to consoles going at their own pace.

#include <cstdio>
#include <cstdlib>
#include <algorithm>
#include <cstring>
#include <filesystem>
#include <memory>
#include <random>
#include <string>
#include <vector>

#include "HlAirBank.hpp"
#include "HlDemo.hpp"
#include "HlManifest.hpp"
#include "HlDemoSave.hpp"
#include "HlDemoSlots.hpp"
#include "HlLevel.hpp"

using namespace hldata;

namespace
{
    int g_failures = 0;
    void check(bool ok, const char *what)
    {
        if (!ok)
        {
            std::printf("FAIL: %s\n", what);
            ++g_failures;
        }
    }

    std::uint32_t g_seed = 77;
    int roll()
    {
        g_seed = g_seed * 1664525u + 1013904223u;
        return static_cast<int>((g_seed >> 8) % 100);
    }

    using Bytes = std::vector<std::uint8_t>;
    Bytes made(std::size_t size, unsigned seed)
    {
        Bytes out(size);
        for (std::size_t i = 0; i < size; ++i)
            out[i] = static_cast<std::uint8_t>((i * 31 + seed * 17 + (i >> 7)) & 0xFF);
        return out;
    }

    struct File
    {
        const char *name;
        std::uint32_t map;
        Bytes bytes;
        std::uint32_t crc;
        std::uint16_t serve;
    };

    File file(const char *name, std::size_t size, unsigned seed)
    {
        File f{name, nameHash(name), made(size, seed), 0, static_cast<std::uint16_t>(seed)};
        f.crc = crc32(f.bytes.data(), static_cast<std::uint32_t>(f.bytes.size()));
        return f;
    }

    /// A console taking one stream straight into its memory.
    struct Console
    {
        std::uint16_t token;
        int seat;
        AirReceiver taking;
        Bytes arena;
        int loss = 0;
        bool away = false;
        AirStream kind = AirStream::MapFull;
        void want(const File &f, std::uint32_t from = 0, std::uint32_t limit = 0)
        {
            if (arena.size() < f.bytes.size())
                arena.resize(f.bytes.size());
            taking.wantDirect(kind, f.name, arena.data(), from, limit);
        }
        void resumeFrom(const File &f)
        {
            const std::uint32_t from = taking.base;
            want(f, from);
        }
    };

    /// `frames` of the host's: up to `perFrame` pieces, each heard or lost by
    /// each console, and each console's answer heard or lost by the host. How
    /// many pieces were sent, of each stream, are added up in `sent`.
    void air(DemoServer &server, const std::vector<const File *> &files, std::vector<Console *> &consoles, int frames,
             int perFrame = 3, int *sent = nullptr)
    {
        std::uint8_t frame[kNetCmdBytes];
        std::uint8_t reply[kNetReplyBytes];
        for (int f = 0; f < frames; ++f)
        {
            server.frame();
            for (int p = 0; p < perFrame; ++p)
            {
                int stream;
                std::uint32_t index;
                if (!server.next(stream, index))
                    break;
                const AirSender &sender = server.streams[stream].air;
                const File *of = nullptr;
                for (const File *one : files)
                    of = one->map == server.streams[stream].map ? one : of;
                const int count = sender.pieceBytes(index);
                const int size = sender.piece(index, of->bytes.data() + index * kAirPiece, count, frame);
                if (sent != nullptr)
                    ++*sent;
                AirHead head;
                check(airRead(frame, size, head), "a piece reads back");
                for (Console *c : consoles)
                {
                    if (!c->away && roll() >= c->loss)
                        c->taking.frame(head);
                }
            }
            for (Console *c : consoles)
            {
                if (!c->away && c->taking.stream != AirStream::None && roll() >= c->loss)
                {
                    // (As the host's lobby hands it on: NetGame::airAsk.)
                    const int size = c->taking.ask(reply);
                    AirStream stream;
                    std::uint16_t serve;
                    if (airAskOf(reply, size, stream, serve) && demoServerHears(1, stream))
                        server.heard(c->seat, reply, size);
                }
            }
        }
    }

    bool same(const Console &c, const File &f)
    {
        return c.taking.done() && std::memcmp(c.arena.data(), f.bytes.data(), f.bytes.size()) == 0 &&
               c.taking.crc == crc32(c.arena.data(), static_cast<std::uint32_t>(f.bytes.size()));
    }

    /// What a console playing a demo may keep on the host's card: its two
    /// saves and its demo's own maps' state, and nothing else -- not another
    /// demo's maps, not anything it makes up.
    void testFilesAllowed()
    {
        check(demoFileAllowed(kDemoUplink, kDemoFileAuto) && demoFileAllowed(kDemoUplink, kDemoFileArrival),
              "a demo's saves are kept");
        check(demoFileAllowed(kDemoUplink, nameHash("hldemo2")) && demoFileAllowed(kDemoHazard, nameHash("t0a0d")) &&
                  demoFileAllowed(kDemoBootCamp, nameHash("ofboot4")),
              "... and the state of each of its maps");
        check(!demoFileAllowed(kDemoUplink, nameHash("t0a0")) && !demoFileAllowed(kDemoHazard, nameHash("hldemo1")),
              "... not another demo's maps'");
        check(demoFileAllowed(kDemoUplink, kDemoFileSlot1) && demoFileAllowed(kDemoHazard, kDemoFileSlot1 + kDemoSlots - 1),
              "... and its slots' saves");
        check(!demoFileAllowed(kDemoUplink, 0) && !demoFileAllowed(kDemoUplink, kDemoFileSlot1 + kDemoSlots) &&
                  !demoFileAllowed(kDemoUplink, 0xDEADBEEFu),
              "... nor anything else a console asks to keep");
    }

    // ------------------------------------------------------------ its slots

    std::string readAll(const std::string &path)
    {
        std::string out;
        if (std::FILE *file = std::fopen(path.c_str(), "rb"))
        {
            char piece[256];
            for (std::size_t got; (got = std::fread(piece, 1, sizeof(piece), file)) > 0;)
                out.append(piece, got);
            std::fclose(file);
        }
        return out;
    }
    void writeAll(const std::string &path, const std::string &bytes)
    {
        if (std::FILE *file = std::fopen(path.c_str(), "wb"))
        {
            std::fwrite(bytes.data(), 1, bytes.size(), file);
            std::fclose(file);
        }
    }
    bool there(const std::string &path)
    {
        std::FILE *file = std::fopen(path.c_str(), "rb");
        if (file != nullptr)
            std::fclose(file);
        return file != nullptr;
    }

    /// A slot keeps the maps left when it was saved, and gives them back
    /// when it is loaded, whatever the run did since; beginning again lets
    /// the run go, not the slots.
    void testSlots()
    {
        // (A folder of its own: std::filesystem, as macOS and Windows have
        // no mkdtemp in what this includes, or none at all.)
        std::error_code failed;
        const std::filesystem::path made =
            std::filesystem::temp_directory_path(failed) / ("hlds-demo-slots-" + std::to_string(std::random_device{}()));
        if (failed || !std::filesystem::create_directory(made, failed))
        {
            check(false, "a folder to try the slots in");
            return;
        }
        const std::string folder = made.generic_string() + "/";
        const std::string a = folder + detail::demoName(nameHash("hldemo1"));
        const std::string b = folder + detail::demoName(nameHash("hldemo2"));
        const std::string slot2 = folder + detail::demoName(kDemoFileSlot1 + 1);
        const std::string autoSave = folder + detail::demoName(kDemoFileAuto);
        const std::string arrival = folder + detail::demoName(kDemoFileArrival);

        check(demoSlotWord(folder, 1, kDemoUplink) == 0, "an empty slot: nothing said of it");
        check(!demoSlotBack(folder, 1), "an empty slot does not load");

        // The run so far: hldemo1 left, a save of hldemo2 put in slot 2.
        writeAll(a, "hldemo1 as left");
        writeAll(autoSave, "the run's own");
        SaveHeading heading;
        std::snprintf(heading.map, sizeof(heading.map), "hldemo2");
        heading.playSeconds = 754;
        const std::vector<std::uint8_t> save = writeSave(SaveData(), heading);
        writeAll(slot2, std::string(save.begin(), save.end()));
        check(demoSlotKeep(folder, 1), "slot 2 kept");
        const std::uint16_t word = demoSlotWord(folder, 1, kDemoUplink);
        check((word & kDemoSlotHeld) != 0 && demoSlotPlace(word) == 2 && demoSlotMinutes(word) == 12,
              "slot 2 said: on the second map, 12 minutes in");
        check(demoSlotWord(folder, 0, kDemoUplink) == 0 && demoSlotWord(folder, 2, kDemoUplink) == 0, "the others empty");

        // The same a map at a time, as the host does it: what the run has
        // left copied, what it has not let go of in the slot.
        {
            const std::string s1 = detail::demoSlotFolder(folder, 0);
            const std::string kept = s1 + detail::demoName(nameHash("hldemo1"));
            const std::string stale = s1 + detail::demoName(nameHash("hldemo2"));
            detail::demoMakeFolder(s1.substr(0, s1.size() - 1));
            writeAll(stale, "an older slot's");
            int maps = 0;
            while (netDemoMaps(kDemoUplink)[maps] != nullptr && maps < kDemoMapsMost)
                ++maps;
            int steps = 0;
            while (demoSlotKeepStep(folder, 0, kDemoUplink, steps))
                ++steps;
            check(steps == maps && !demoSlotKeepStep(folder, 0, kDemoUplink, steps), "a step for each of the demo's maps");
            check(readAll(kept) == "hldemo1 as left" && !there(stale), "slot 1 kept a map at a time");
            std::remove(kept.c_str());
            std::remove(s1.substr(0, s1.size() - 1).c_str());
        }

        // The run goes on: hldemo1 again, hldemo2 left too.
        writeAll(a, "hldemo1 later");
        writeAll(b, "hldemo2 later");
        writeAll(arrival, "arrived later");
        check(demoSlotBack(folder, 1), "slot 2 loaded");
        check(readAll(a) == "hldemo1 as left", "hldemo1 as it was when slot 2 was saved");
        check(!there(b), "hldemo2 as then: not left yet");
        check(!there(arrival), "an arrival of later let go");
        check(readAll(autoSave) == readAll(slot2), "the slot the run's own save: CONTINUE goes on from it");

        // Beginning again: the run let go, the slot kept.
        bool slotKept = true, runGone = true;
        if (DIR *dir = opendir(folder.c_str()))
        {
            while (const dirent *entry = readdir(dir))
            {
                if (demoRunFile(entry->d_name))
                    std::remove((folder + entry->d_name).c_str());
            }
            closedir(dir);
        }
        slotKept = there(slot2) && there(detail::demoSlotFolder(folder, 1) + detail::demoName(nameHash("hldemo1")));
        runGone = !there(a) && !there(autoSave);
        check(slotKept && runGone, "beginning again lets the run go, not the slot");
        check(!demoRunFile(".") && !demoRunFile(detail::demoName(kDemoFileSlot1).c_str()) &&
                  demoRunFile(detail::demoName(kDemoFileAuto).c_str()),
              "... by its name");

        std::filesystem::remove_all(made, failed);
    }

    void testRefusal()
    {
        check(netDemoRefusal(true) == nullptr, "a console in DSi mode may be sent it");
        check(std::strcmp(netDemoRefusal(false), "Needs a DSi or 3DS") == 0, "a console in DS mode is told why not");
    }

    void testArena()
    {
        DemoArena arena;
        check(arena.plan(8000, 1000, 2000), "planned");
        check(arena.count == 3 && arena.placeBytes == 2000 && arena.offsetOf(1) == 3000, "three places, past what is kept");
        DemoArena none;
        check(!none.plan(1500, 1000, 2000), "no room for one: says so");
        DemoArena two;
        check(two.plan(5000, 500, 2000) && two.count == 2, "room for two: two");

        const std::uint32_t a = 1, b = 2, c = 3, d = 4;
        using Role = DemoArena::Role;
        check(arena.take(a, 1500, Role::Current) == 0, "the map played");
        check(arena.take(b, 1500, Role::Next) == 1, "the next");
        check(arena.take(c, 3000, Role::Next) == -1, "too long for a place: no room");
        check(arena.take(b, 1500, Role::Next) == 1, "asked again: where it is");
        arena.arrived(a);
        arena.arrived(b);
        check(arena.isWhole(a) && arena.find(c) < 0, "what has come");
        // On to the next: what was played is kept to go back to.
        check(arena.changeTo(b, 1500) == 1, "on to the next: it is there");
        check(arena.places[1].role == Role::Current && arena.places[0].role == Role::Previous && arena.isWhole(b),
              "... the map played, and the last the one come from");
        // Back: at once, both still whole.
        check(arena.changeTo(a, 1500) == 0 && arena.isWhole(a) && arena.places[1].role == Role::Previous, "and back");
        check(arena.changeTo(b, 1500) == 1, "forward again");
        // What is given up: free first, then the one come from; never the map played.
        check(arena.take(c, 1500, Role::Next) == 2, "the next goes in what is free");
        arena.arrived(c);
        check(arena.take(d, 1500, Role::Next) == 0 && arena.find(a) < 0, "room for another next: the one come from gives way");
        const std::uint32_t e = 5;
        check(arena.take(e, 1500, Role::Next) == -1, "... but no next puts out a next, nor the map played");
        check(arena.changeTo(c, 1500) == 2 && arena.places[2].role == Role::Current, "on to it");
        check(arena.places[1].role == Role::Previous && arena.places[0].role == Role::Spare, "... the next not taken is spare");
        check(arena.take(e, 1500, Role::Next) == 0 && arena.find(b) == 1, "... and gives way before the one come from");
        check(arena.take(d, 1500, Role::Next) == 1 && arena.find(c) == 2 && arena.take(7, 1500, Role::Next) == -1,
              "the map played is never given up");
        arena.spoiled(c);
        check(!arena.isWhole(c), "a stream that came wrong is to be had again");

        // With two places: going on gives up the map come from; back, it is asked for again.
        two.take(a, 1500, Role::Current);
        two.arrived(a);
        two.take(b, 1500, Role::Next);
        two.arrived(b);
        two.changeTo(b, 1500);
        check(two.find(a) == 0, "two places: it stays until wanted");
        check(two.take(c, 1500, Role::Next) == 0 && two.find(a) < 0, "... and gives way to the next");
        check(two.changeTo(a, 1500) == 0 && !two.isWhole(a) && two.find(c) < 0, "going back, it is to be had again");
    }

    void testPrefetch()
    {
        DemoArena arena;
        arena.plan(8000, 0, 2000);
        const std::uint32_t links[3] = {nameHash("next"), nameHash("other"), nameHash("back")};
        check(netDemoPrefetch(arena, links, 3) == links[0], "the first way out first");
        arena.take(links[0], 100, DemoArena::Role::Next);
        check(netDemoPrefetch(arena, links, 3) == links[1], "what is coming is not asked for again");
        arena.arrived(links[0]);
        arena.take(links[1], 100, DemoArena::Role::Spare);
        check(netDemoPrefetch(arena, links, 3) == links[2], "... nor what is held");
        arena.take(links[2], 100, DemoArena::Role::Spare);
        check(netDemoPrefetch(arena, links, 3) == 0, "all held: nothing");
        check(netDemoPrefetch(arena, links, 0) == 0, "the last map: nothing");
    }

    /// A file up over a radio that loses every `lose`-th frame, either way.
    /// How many frames it took; -1: never.
    int upload(const Bytes &file, int lose, DemoUpTaker &taker, Bytes &room, bool spoil = false)
    {
        DemoUpSender sender;
        sender.begin(55, file.data(), static_cast<std::uint32_t>(file.size()));
        std::uint32_t n = 1;
        for (int frames = 0; frames < 200000; ++frames)
        {
            std::uint8_t bytes[kNetReplyBytes];
            const int size = sender.frame(bytes, sizeof(bytes));
            if (size == 0)
                continue;
            n = n * 1103515245u + 12345u;
            if (lose != 0 && (static_cast<unsigned>(n) >> 16) % lose == 0)
                continue;
            DemoUpHead head;
            if (!demoUpRead(bytes, size, head))
                return -1;
            if (!taker.taking(head))
            {
                room.assign(head.total, 0);
                taker.open(head, room.data());
            }
            std::uint8_t copy[kNetReplyBytes];
            if (spoil && head.at == 0)
            {
                std::memcpy(copy, head.data, static_cast<std::size_t>(head.count));
                copy[0] ^= 1;
                head.data = copy;
                spoil = false;
            }
            taker.take(head);
            std::uint8_t ack[32];
            const int said = demoAckWrite(1, head.what, head.crc, taker.upTo, ack, sizeof(ack));
            n = n * 1103515245u + 12345u;
            if (lose != 0 && (static_cast<unsigned>(n) >> 16) % lose == 0)
                continue;
            if (sender.heard(ack, said, 1))
                return frames;
        }
        return -1;
    }

    void testProgressUp()
    {
        Bytes file(48000);
        for (std::size_t i = 0; i < file.size(); ++i)
            file[i] = static_cast<std::uint8_t>(i * 31 + (i >> 8));
        for (const int lose : {0, 7, 3})
        {
            DemoUpTaker taker;
            Bytes room;
            check(upload(file, lose, taker, room) >= 0, "a save goes up, whatever is lost");
            check(taker.whole && room == file, "... and is what was sent");
        }
        {
            // Spoilt on the way: never whole until it has come again right.
            DemoUpTaker taker;
            Bytes room;
            check(upload(file, 0, taker, room, true) >= 0, "a spoilt file comes again");
            check(taker.whole && room == file, "... right");
        }
        // Another console's answer means nothing here.
        DemoUpSender sender;
        sender.begin(55, file.data(), 1000);
        std::uint8_t ack[32];
        const int said = demoAckWrite(2, 55, sender.crc, 1000, ack, sizeof(ack));
        check(!sender.heard(ack, said, 1) && sender.on, "another's answer is not this one's");
    }

    void testSaidAgain()
    {
        // A console that repeats what it wants keeps its place in the stream.
        DemoServer server;
        server.want(7, 1, 111, false, 0, "a", 60000, 1, 1);
        AirSender &air = server.streams[0].air;
        air.wants[1].base = 40;
        air.wants[1].have = 5;
        server.want(7, 1, 111, true, 40, "a", 60000, 1, 1);
        check(air.wants[1].base == 40 && air.wants[1].have == 5, "said again: what it holds is still known");
        check(server.streamIsLive(0), "... and it may now be wanted now");
    }

    void testOnePlace()
    {
        // Room for the map played alone: nothing got ready, and the next
        // takes its place when it is gone to.
        DemoArena arena;
        check(arena.plan(2500, 200, 2000), "one place fits");
        check(arena.count == 1, "only one");
        const std::uint32_t here = nameHash("here"), next = nameHash("next");
        check(arena.take(here, 0, DemoArena::Role::Current) == 0, "the map played has it");
        check(arena.take(next, 0, DemoArena::Role::Next) < 0, "the next has no room while it is played");
        arena.arrived(here);
        check(arena.changeTo(next, 0) == 0, "gone to: it takes the place");
        check(arena.find(here) < 0 && !arena.isWhole(next), "the old map is gone, the new one to come");
    }

    void testOneStream()
    {
        const File f = file("hldemo1", 40 * kAirPiece + 123, 1);
        DemoServer server;
        Console c{100, 1};
        c.want(f);
        server.want(c.token, c.seat, f.map, true, 0, f.name, static_cast<std::uint32_t>(f.bytes.size()), f.crc, f.serve);
        std::vector<Console *> consoles{&c};
        c.loss = 20;
        air(server, {&f}, consoles, 300);
        check(same(c, f), "a stream, straight into memory, whole and right through 20% loss");
        // (A piece come wrong is what the checksum is for.)
        c.arena[17] ^= 1;
        check(c.taking.crc != crc32(c.arena.data(), static_cast<std::uint32_t>(f.bytes.size())), "a bad stream is known");
        server.frame();
        check(!server.streams[0].on, "all had: the stream stops");
        c.arena[17] ^= 1;
        // Had again from the start.
        c.want(f);
        check(c.taking.base == 0 && !c.taking.done(), "... to be had again from the start");
    }

    void testResume()
    {
        const File f = file("hldemo2", 50 * kAirPiece, 2);
        DemoServer server;
        Console c{100, 1};
        c.want(f);
        server.want(c.token, c.seat, f.map, true, 0, f.name, static_cast<std::uint32_t>(f.bytes.size()), f.crc, f.serve);
        std::vector<Console *> consoles{&c};
        int sent = 0;
        air(server, {&f}, consoles, 8, 3, &sent);
        check(c.taking.base > 5 && !c.taking.done(), "part of it has come");
        // The link goes; it comes back on another seat, and takes it up where it stopped.
        c.away = true;
        server.lost(c.token);
        air(server, {&f}, consoles, 20);
        const std::uint32_t had = c.taking.base;
        check(had > 0, "what has come is kept");
        c.away = false;
        c.seat = 3;
        c.resumeFrom(f);
        server.want(c.token, c.seat, f.map, true, had, f.name, static_cast<std::uint32_t>(f.bytes.size()), f.crc, f.serve);
        check(server.receiverOf(c.token)->seat == 3, "who they are goes by their token, not their seat");
        int more = 0;
        air(server, {&f}, consoles, 40, 3, &more);
        check(same(c, f), "taken up where it stopped, on another seat: whole and right");
        check(sent + more <= 50 + 12, "and what had come was not sent again");
    }

    void testLiveFirst()
    {
        const File a = file("a", 30 * kAirPiece, 3), b = file("b", 30 * kAirPiece, 4), c = file("c", 30 * kAirPiece, 5),
                   d = file("d", 20 * kAirPiece, 6), e = file("e", 25 * kAirPiece, 12);
        DemoServer server;
        const auto ask = [&](std::uint16_t token, int seat, const File &f, bool live, std::uint32_t from = 0)
        { server.want(token, seat, f.map, live, from, f.name, static_cast<std::uint32_t>(f.bytes.size()), f.crc, f.serve); };
        Console ca{1, 1}, cb{2, 2}, cc{3, 3}, cd{4, 4}, ce{5, 5};
        ca.want(a);
        cb.want(b);
        cc.want(c);
        cd.want(d);
        ce.want(e);
        ask(1, 1, a, false);
        ask(2, 2, b, false);
        ask(5, 5, e, false);
        ask(3, 3, c, true);
        std::vector<Console *> consoles{&ca, &cb, &cc, &ce};
        // What is wanted now has the air until it can take no more.
        int stream;
        std::uint32_t index;
        check(server.next(stream, index) && server.streams[stream].map == c.map, "what is wanted now goes first");
        server.streams[stream].air.lately = NetSentLately(); // (only looked at: not sent)
        air(server, {&a, &b, &c, &d, &e}, consoles, 10, 1);
        check(cc.taking.base >= 8 && ca.taking.base == 0 && cb.taking.base == 0 && ce.taking.base == 0, "... before what is wanted for later");
        // All the streams busy: a live request puts out one for later, which goes on after.
        ask(4, 4, d, true);
        check(server.receiverOf(4)->stream >= 0, "a live request takes the place of one for later");
        int waiting = 0;
        for (const std::uint16_t token : {1, 2, 5})
            waiting += server.receiverOf(token)->stream < 0 ? 1 : 0;
        check(waiting == 1, "... which waits");
        consoles.push_back(&cd);
        air(server, {&a, &b, &c, &d, &e}, consoles, 400);
        check(same(ca, a) && same(cb, b) && same(cc, c) && same(cd, d) && same(ce, e), "and everyone has all of theirs in the end");
        // All live and full: one live request more waits its turn.
        DemoServer full;
        const auto fill = [&](std::uint16_t token, const File &f)
        { full.want(token, token, f.map, true, 0, f.name, static_cast<std::uint32_t>(f.bytes.size()), f.crc, f.serve); };
        fill(1, a);
        fill(2, b);
        fill(3, c);
        fill(4, d);
        fill(5, e);
        check(full.receiverOf(5)->stream < 0, "no stream to spare: it waits");
    }

    void testSharing()
    {
        const File f = file("shared", 60 * kAirPiece, 7);
        DemoServer server;
        Console slow{1, 1}, quick{2, 2};
        slow.want(f);
        quick.want(f);
        slow.loss = 50;
        quick.loss = 5;
        const auto ask = [&](const Console &c)
        { server.want(c.token, c.seat, f.map, true, 0, f.name, static_cast<std::uint32_t>(f.bytes.size()), f.crc, f.serve); };
        ask(slow);
        ask(quick);
        int streams = 0;
        for (const DemoServer::Stream &s : server.streams)
            streams += s.on ? 1 : 0;
        check(streams == 1, "two who want one map share one stream");
        std::vector<Console *> consoles{&slow, &quick};
        air(server, {&f}, consoles, 600);
        check(same(slow, f) && same(quick, f), "... each at its own pace, through its own losses");
        // One who leaves is nothing to the other.
        DemoServer other;
        Console stays{1, 1}, goes{2, 2};
        stays.want(f);
        goes.want(f);
        for (const Console *c : {&stays, &goes})
            other.want(c->token, c->seat, f.map, true, 0, f.name, static_cast<std::uint32_t>(f.bytes.size()), f.crc, f.serve);
        std::vector<Console *> both{&stays, &goes};
        air(other, {&f}, both, 5);
        other.leave(goes.token);
        goes.away = true;
        air(other, {&f}, both, 200);
        check(same(stays, f), "who leaves costs the other nothing");
        check(other.receiverOf(goes.token) == nullptr, "... and nothing is kept of them");
    }
    // A map's stream, then its track: the same console, one after the other;
    // and one asking for the track while another takes the map.
    void testTrack()
    {
        const File map = file("hldemo3", 30 * kAirPiece + 7, 5);
        const File track = file("track02", 12 * kAirPiece + 300, 6);
        DemoServer server;
        Console a{100, 1}, b{200, 2};
        b.kind = AirStream::Music;
        a.want(map);
        b.want(track);
        server.want(a.token, a.seat, map.map, true, 0, map.name, static_cast<std::uint32_t>(map.bytes.size()), map.crc, 4);
        server.want(b.token, b.seat, track.map, true, 0, track.name, static_cast<std::uint32_t>(track.bytes.size()), track.crc,
                    0x202, AirStream::Music);
        check(server.streams[0].air.stream == AirStream::MapFull && server.streams[1].air.stream == AirStream::Music,
              "a track is sent as one");
        std::vector<Console *> consoles{&a, &b};
        a.loss = b.loss = 15;
        air(server, {&map, &track}, consoles, 400);
        check(same(a, map), "the map, whole, beside a track");
        check(same(b, track), "the track, whole, beside a map");
        // The first console on to the track: the map's stream let go of.
        a.kind = AirStream::Music;
        a.arena.assign(a.arena.size(), 0);
        a.want(track);
        server.want(a.token, a.seat, track.map, true, 0, track.name, static_cast<std::uint32_t>(track.bytes.size()), track.crc,
                    0x202, AirStream::Music);
        air(server, {&map, &track}, consoles, 300);
        check(same(a, track), "then its track");
        server.frame();
        check(!server.streams[0].on && !server.streams[1].on, "all had: nothing more sent");
    }

    // A family of the game's for the child (dlplay/boss.dsl), as a map of a
    // demo needs it: sent as a stream of its own kind, beside a map's.
    void testFamily()
    {
        const File map = file("hldemo2", 25 * kAirPiece + 11, 7);
        const File family = file("boss", 116 * kAirPiece + 40, 9);
        DemoServer server;
        Console a{100, 1}, b{200, 2};
        b.kind = AirStream::Library;
        a.want(map);
        b.want(family);
        server.want(a.token, a.seat, map.map, true, 0, map.name, static_cast<std::uint32_t>(map.bytes.size()), map.crc, 4);
        server.want(b.token, b.seat, family.map, true, 0, family.name, static_cast<std::uint32_t>(family.bytes.size()),
                    family.crc, 0x401, AirStream::Library);
        check(server.streams[1].air.stream == AirStream::Library, "a family is sent as one");
        std::vector<Console *> consoles{&a, &b};
        a.loss = b.loss = 10;
        air(server, {&map, &family}, consoles, 600);
        check(same(b, family), "the family, whole, beside a map");
        check(same(a, map), "the map, whole, beside a family");
    }

    // A stream longer than the room it is wanted into: not taken at all.
    void testTooLong()
    {
        const File f = file("hldemo1", 20 * kAirPiece, 8);
        DemoServer server;
        Console c{100, 1};
        c.want(f, 0, 19 * kAirPiece);
        c.arena.assign(c.arena.size(), 0xAB);
        server.want(c.token, c.seat, f.map, true, 0, f.name, static_cast<std::uint32_t>(f.bytes.size()), f.crc, 1);
        std::vector<Console *> consoles{&c};
        air(server, {&f}, consoles, 5);
        check(c.taking.refused && !c.taking.known && !c.taking.done(), "too long for its room: refused");
        bool untouched = true;
        for (const std::uint8_t byte : c.arena)
            untouched = untouched && byte == 0xAB;
        check(untouched, "... and nothing of it written");
        Console d{101, 2};
        d.want(f, 0, 20 * kAirPiece);
        std::vector<Console *> fits{&d};
        server.want(d.token, d.seat, f.map, true, 0, f.name, static_cast<std::uint32_t>(f.bytes.size()), f.crc, 1);
        air(server, {&f}, fits, 100);
        check(same(d, f), "exactly its room: taken");
    }

    // Where a map's bank begins in its stream, and what a track is called.
    void testLayout()
    {
        check(demoBankAt(0) == 0 && demoBankAt(1) == 32 && demoBankAt(32) == 32 && demoBankAt(33) == 64,
              "the bank at the next 32");
        check(demoBankAt(3002118) % 32 == 0 && demoBankAt(3002118) - 3002118 < 32, "... a real map's");
        char name[kAirNameBytes];
        demoTrackName(2, name, sizeof(name));
        check(std::strcmp(name, "track02") == 0, "track 2's name");
        demoTrackName(17, name, sizeof(name));
        check(std::strcmp(name, "track17") == 0, "track 17's name");
        char tiny[4] = {'x', 'x', 'x', 'x'};
        demoTrackName(3, tiny, sizeof(tiny));
        check(tiny[0] == 0, "no room: nothing");
    }

    // A bank in memory: its members found by name, and nothing found in one
    // that is wrong.
    Bytes bank(const std::vector<std::pair<std::string, Bytes>> &members)
    {
        std::vector<std::pair<std::uint32_t, const Bytes *>> sorted;
        for (const auto &member : members)
            sorted.push_back({nameHash(member.first.c_str()), &member.second});
        std::sort(sorted.begin(), sorted.end());
        AirBankHeader header{};
        std::memcpy(header.magic, kAirBankMagic, 4);
        header.version = kAirBankVersion;
        header.count = static_cast<std::uint16_t>(sorted.size());
        Bytes out(sizeof(header) + sorted.size() * sizeof(AirBankEntry));
        std::memcpy(out.data(), &header, sizeof(header));
        for (std::size_t n = 0; n < sorted.size(); ++n)
        {
            out.resize((out.size() + 3) & ~std::size_t(3));
            AirBankEntry entry{};
            entry.name = sorted[n].first;
            entry.offset = static_cast<std::uint32_t>(out.size());
            entry.packed = entry.raw = static_cast<std::uint32_t>(sorted[n].second->size());
            entry.crc = crc32(sorted[n].second->data(), entry.packed);
            std::memcpy(out.data() + sizeof(header) + n * sizeof(entry), &entry, sizeof(entry));
            out.insert(out.end(), sorted[n].second->begin(), sorted[n].second->end());
        }
        return out;
    }

    void testBank()
    {
        std::vector<std::pair<std::string, Bytes>> members;
        for (int n = 0; n < 40; ++n)
            members.push_back({"snd/sound" + std::to_string(n) + ".hsn", made(100 + n * 13, static_cast<unsigned>(n))});
        members.push_back({kDemoTracksFile, Bytes{2, 3}});
        Bytes b = bank(members);
        bool all = true;
        for (const auto &member : members)
        {
            AirBankEntry entry;
            all = all && airBankFind(b.data(), static_cast<std::uint32_t>(b.size()), nameHash(member.first.c_str()), entry) &&
                  entry.raw == member.second.size() && entry.offset % 4 == 0 &&
                  std::memcmp(b.data() + entry.offset, member.second.data(), entry.raw) == 0;
        }
        check(all, "every member of a bank found where it lies");
        AirBankEntry entry;
        check(!airBankFind(b.data(), static_cast<std::uint32_t>(b.size()), nameHash("snd/none.hsn"), entry),
              "one it has not: not found");
        check(airBankFind(b.data(), static_cast<std::uint32_t>(b.size()), nameHash(kDemoTracksFile), entry) && entry.raw == 2 &&
                  b[entry.offset] == 2 && b[entry.offset + 1] == 3,
              "the tracks a map plays");
        // Cut short: what lies past the end is not found; nor is anything in
        // a table that says it is longer than the bank.
        const std::uint32_t lastName = nameHash(members.back().first.c_str());
        check(!airBankFind(b.data(), 12, lastName, entry), "a bank cut short in its table finds nothing");
        AirBankEntry far;
        bool farFound = false;
        for (const auto &member : members)
        {
            AirBankEntry e;
            if (airBankFind(b.data(), static_cast<std::uint32_t>(b.size()), nameHash(member.first.c_str()), e) &&
                (!farFound || e.offset > far.offset))
            {
                far = e;
                farFound = true;
            }
        }
        check(farFound && !airBankFind(b.data(), far.offset + far.packed - 1, far.name, entry), "a member cut short: not found");
        Bytes wrong = b;
        wrong[0] = 'X';
        check(!airBankFind(wrong.data(), static_cast<std::uint32_t>(wrong.size()), lastName, entry), "not a bank: nothing");
        Bytes counted = b;
        counted[6] = 0xFF;
        counted[7] = 0xFF;
        check(!airBankFind(counted.data(), static_cast<std::uint32_t>(counted.size()), lastName, entry),
              "a table longer than the bank: nothing");
        check(!airBankFind(nullptr, 0, lastName, entry), "no bank: nothing");
    }
    /// A track's file: its header, then `blocks` blocks.
    File trackFile(const char *name, std::uint32_t blocks, unsigned seed)
    {
        return file(name, DemoMusicFeed::kHeadBytes + blocks * DemoMusicFeed::kBlockBytes, seed);
    }

    /// Bytes of a track's pieces, as they come, through a feed: true if each
    /// block handed on is the file's own, `got` counting on from the first.
    bool feedOn(DemoMusicFeed &feed, const File &track, const std::uint8_t *data, std::size_t size, Bytes &slot,
                std::uint32_t &got)
    {
        bool right = true;
        std::size_t used = 0;
        while (used < size)
        {
            bool whole = false;
            used += feed.take(data + used, size - used, slot.data(), whole);
            if (whole)
            {
                const std::size_t at = DemoMusicFeed::kHeadBytes + got * DemoMusicFeed::kBlockBytes;
                right = right && at + DemoMusicFeed::kBlockBytes <= track.bytes.size() &&
                        std::memcmp(slot.data(), track.bytes.data() + at, DemoMusicFeed::kBlockBytes) == 0;
                ++got;
            }
        }
        return right;
    }

    void testMusicFeed()
    {
        constexpr std::uint32_t kBlocks = 9;
        const File track = trackFile("track03", kBlocks, 7);
        check(DemoMusicFeed::blocksOf(static_cast<std::uint32_t>(track.bytes.size())) == kBlocks,
              "a track's blocks, by its length");
        check(DemoMusicFeed::blocksOf(DemoMusicFeed::kHeadBytes) == 0 && DemoMusicFeed::blocksOf(3) == 0,
              "... none in a header alone");
        const std::uint32_t pieces = airPieces(static_cast<std::uint32_t>(track.bytes.size()));
        for (const std::uint32_t block : {0u, 1u, 3u, 7u, 8u})
        {
            DemoMusicFeed feed;
            std::uint32_t piece = feed.start(block);
            check(piece * kAirPiece <= DemoMusicFeed::kHeadBytes + block * DemoMusicFeed::kBlockBytes &&
                      (piece + 1) * kAirPiece > DemoMusicFeed::kHeadBytes + block * DemoMusicFeed::kBlockBytes,
                  "taken up at a block: asked from the piece it begins in");
            Bytes slot(DemoMusicFeed::kBlockBytes);
            std::uint32_t got = block;
            bool right = true;
            for (; piece < pieces; ++piece)
            {
                const std::size_t at = static_cast<std::size_t>(piece) * kAirPiece;
                const std::size_t size = std::min<std::size_t>(kAirPiece, track.bytes.size() - at);
                right = feedOn(feed, track, track.bytes.data() + at, size, slot, got) && right;
            }
            check(right && got == kBlocks, "taken up at any block: each block after it whole and right, in order");
        }
    }

    void testMusicLive()
    {
        // A track played as it comes, from block 5, through 15% loss: the
        // console takes a piece a frame, slower than the air could send.
        constexpr std::uint32_t kBlocks = 40;
        const File track = trackFile("track04", kBlocks, 8);
        DemoServer server;
        Console c{100, 1};
        c.kind = AirStream::Music;
        c.arena.assign(kAirWindow * kAirPiece, 0);
        DemoMusicFeed feed;
        const std::uint32_t from = feed.start(5);
        c.taking.wantFrom(AirStream::Music, track.name, c.arena.data(), from);
        server.want(c.token, c.seat, track.map, true, from, track.name, static_cast<std::uint32_t>(track.bytes.size()),
                    kBlocks * kMusicBlockWords, 0x204, AirStream::Music);
        std::vector<Console *> consoles{&c};
        c.loss = 15;
        Bytes slot(DemoMusicFeed::kBlockBytes);
        std::uint32_t got = 5;
        bool right = true;
        bool behind = true;
        int sent = 0;
        for (int f = 0; f < 2000 && got < kBlocks; ++f)
        {
            air(server, {&track}, consoles, 1, 3, &sent);
            behind = behind && c.taking.base <= c.taking.given + kAirWindow;
            const std::uint8_t *data;
            std::size_t size;
            if (c.taking.next(data, size))
                right = feedOn(feed, track, data, size, slot, got) && right;
        }
        check(right && got == kBlocks, "a track played as it comes: each block whole and right, in order");
        check(behind, "... never more come than its ring holds");
        const std::uint32_t wanted = airPieces(static_cast<std::uint32_t>(track.bytes.size())) - from;
        check(sent < static_cast<int>(wanted * 2), "... and not sent over and over");
        const std::uint8_t *data;
        std::size_t size;
        c.taking.next(data, size);
        check(c.taking.done(), "the end of it: done");
        server.frame();
        check(!server.streams[0].on, "... and its stream stops");
    }

    void testMusicBeside()
    {
        // Each console a map and a track: two wants of one token, a track
        // never shared, and a map waited for put before a track.
        const File map = file("hldemo1", 30 * kAirPiece, 9);
        const File track = trackFile("track05", 30, 10);
        DemoServer server;
        const auto wantMap = [&](std::uint16_t token, bool live)
        { server.want(token, token, map.map, live, 0, map.name, static_cast<std::uint32_t>(map.bytes.size()), map.crc, 4); };
        const auto wantTrack = [&](std::uint16_t token, std::uint32_t from)
        {
            server.want(token, token, track.map, true, from, track.name, static_cast<std::uint32_t>(track.bytes.size()),
                        30 * kMusicBlockWords, 0x205, AirStream::Music);
        };
        wantTrack(1, 0);
        wantTrack(2, 20);
        wantMap(1, true);
        check(server.receiverOf(1) != nullptr && server.receiverOf(1, true) != nullptr &&
                  server.receiverOf(1) != server.receiverOf(1, true),
              "a map and a track: two wants of one console");
        check(server.receiverOf(1, true)->stream >= 0 && server.receiverOf(2, true)->stream >= 0 &&
                  server.receiverOf(1, true)->stream != server.receiverOf(2, true)->stream,
              "one track for two consoles: a stream each");
        wantMap(2, true);
        check(server.receiverOf(2)->stream == server.receiverOf(1)->stream, "... a map is still shared");
        // The music alone given up: the map goes on.
        server.lost(1, true);
        server.frame();
        check(server.receiverOf(1)->stream >= 0 && server.receiverOf(1, true)->map == 0,
              "the track given up, not the map");
        wantTrack(1, 3);
        // All four streams busy (the map, three tracks): a map waited for
        // takes a track's place.
        wantTrack(3, 0);
        const File other = file("hldemo2", 20 * kAirPiece, 11);
        server.want(4, 4, other.map, true, 0, other.name, static_cast<std::uint32_t>(other.bytes.size()), other.crc, 6);
        check(server.receiverOf(4)->stream >= 0, "a map waited for takes a track's place");
        int playing = 0;
        for (const std::uint16_t token : {1, 2, 3})
            playing += server.receiverOf(token, true)->stream >= 0 ? 1 : 0;
        check(playing == 2, "... whose console waits for it");
        // Gone for good: both its wants with it.
        server.leave(2);
        check(server.receiverOf(2) == nullptr && server.receiverOf(2, true) == nullptr, "gone: neither kept");
    }
} // namespace

int main()
{
    testFilesAllowed();
    testSlots();
    // The demos' maps, the first where each begins.
    check(std::strcmp(netDemoMaps(kDemoUplink)[0], "hldemo1") == 0, "Uplink begins on hldemo1");
    check(netDemoMaps(kDemoUplink)[3] == nullptr, "Uplink has three maps");
    check(std::strcmp(netDemoMaps(kDemoHazard)[0], "t0a0") == 0, "the Hazard Course begins on t0a0");
    check(std::strcmp(netDemoMaps(kDemoHazard)[kDemoMapsMost - 1], "t0a0d") == 0, "the Hazard Course ends on t0a0d");
    check(std::strcmp(netDemoMaps(kDemoBootCamp)[0], "ofboot0") == 0 &&
              std::strcmp(netDemoMaps(kDemoBootCamp)[4], "ofboot4") == 0 && netDemoMaps(kDemoBootCamp)[5] == nullptr,
          "Boot Camp is ofboot0 to ofboot4");
    check(std::strcmp(netDemoTitle(kDemoBootCamp), "BOOT CAMP") == 0 && std::strcmp(netDemoTitle(kDemoUplink), "UPLINK") == 0,
          "each demo by its name");
    check(std::strcmp(kAirGroupNames[kDemoBootCamp], "bootcamp") == 0 && std::strcmp(kAirGroupNames[kDemoHazard], "hazard") == 0,
          "a demo's number is its air group's");
    testRefusal();
    testArena();
    testPrefetch();
    testOnePlace();
    testSaidAgain();
    testProgressUp();
    testOneStream();
    testResume();
    testLiveFirst();
    testSharing();
    testTrack();
    testMusicFeed();
    testMusicLive();
    testMusicBeside();
    testFamily();
    testTooLong();
    testLayout();
    testBank();
    if (g_failures == 0)
        std::printf("test_demo: ok\n");
    return g_failures == 0 ? 0 : 1;
}
