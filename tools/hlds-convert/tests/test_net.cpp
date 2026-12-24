// A game between consoles (shared/HlNet.hpp, HlNetGame.hpp), played here by
// several games in one process joined by a link that loses frames: what is
// said once arrives once, in order, whatever is lost on the way.

#include <cstdio>
#include <fstream>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <memory>
#include <vector>

#include "HlGuest.hpp"
#include "HlNet.hpp"
#include "HlNetAir.hpp"
#include "HlNetGame.hpp"
#include "HlNetMaps.hpp"
#include "HlPreview.hpp"
#include "HlView.hpp"
#include "TestGame.hpp"

using namespace hldata;
using namespace hldstest;

// (A match's exchanges, which the console keeps only while there is a match:
// here each match its own, kept as long as the tests run.)
static hldata::NetLinks &testLinks()
{
    static std::deque<hldata::NetLinks> kept;
    return kept.emplace_back();
}

namespace
{
    std::uint32_t g_seed = 2024;
    std::uint32_t rnd()
    {
        g_seed = g_seed * 1664525u + 1013904223u;
        return g_seed >> 8;
    }

    /// The air: a frame put in comes out some frames later, or not at all.
    struct Air
    {
        int lossPercent = 20;
        int mostDelay = 5;
        struct Frame
        {
            int due;
            std::vector<std::uint8_t> bytes;
        };
        std::deque<Frame> flying;
        int now = 0;
        void send(const std::uint8_t *bytes, int size)
        {
            if (size <= 0 || static_cast<int>(rnd() % 100) < lossPercent)
                return;
            flying.push_back({now + 1 + static_cast<int>(rnd() % (mostDelay + 1)),
                              std::vector<std::uint8_t>(bytes, bytes + size)});
        }
        /// The frames that land this tick, oldest first (a later one may
        /// overtake an earlier: the radio does not do that, but nothing
        /// here may depend on it).
        std::vector<std::vector<std::uint8_t>> land()
        {
            std::vector<std::vector<std::uint8_t>> out;
            for (auto it = flying.begin(); it != flying.end();)
            {
                if (it->due <= now)
                {
                    out.push_back(std::move(it->bytes));
                    it = flying.erase(it);
                }
                else
                    ++it;
            }
            return out;
        }
    };

    NetEvent numbered(NetEventType type, int from, int n)
    {
        NetEvent e;
        e.type = type;
        e.from = static_cast<std::uint8_t>(from);
        e.v[0] = static_cast<std::int16_t>(n);
        e.v[5] = static_cast<std::int16_t>(n * 7);
        return e;
    }

    void testPacking()
    {
        NetPlayer p;
        p.pos[0] = -12345;
        p.pos[1] = 321;
        p.pos[2] = 16000;
        p.yaw = 54321;
        p.pitch = -100;
        p.velocity[0] = -128;
        p.velocity[2] = 127;
        p.weapon = 5;
        p.flags = kNetHere | kNetAlive | kNetFiring;
        p.health = 87;
        p.spawns = 200;
        std::uint8_t bytes[64];
        hldata::detail::NetOut out{bytes, bytes + sizeof(bytes)};
        hldata::detail::put(out, p);
        check(out.ok && out.at - bytes == kNetPlayerBytes, "a player's state is sixteen bytes");
        NetPlayer q;
        hldata::detail::NetIn in{bytes, out.at};
        hldata::detail::get(in, q);
        check(in.ok && q.pos[0] == p.pos[0] && q.pos[2] == p.pos[2] && q.yaw == p.yaw && q.pitch == p.pitch &&
                  q.velocity[0] == p.velocity[0] && q.velocity[2] == p.velocity[2] && q.weapon == p.weapon &&
                  q.flags == p.flags && q.health == p.health && q.spawns == p.spawns,
              "... and reads back as it was written");

        NetEvent e;
        e.type = NetEventType::Hit;
        e.from = 2;
        e.a = 1;
        e.v[0] = 40;
        e.v[5] = -32768;
        hldata::detail::NetOut eo{bytes, bytes + sizeof(bytes)};
        hldata::detail::put(eo, e);
        check(eo.ok && eo.at - bytes == kNetEventBytes, "an event is fifteen bytes");
        NetEvent f;
        hldata::detail::NetIn ei{bytes, eo.at};
        hldata::detail::get(ei, f);
        check(f.type == e.type && f.from == 2 && f.a == 1 && f.v[0] == 40 && f.v[5] == -32768, "... and reads back");
        NetEvent hello;
        hello.type = NetEventType::Hello;
        std::strncpy(hello.text, "A name far too long for it", kNetTextBytes - 1);
        hldata::detail::NetOut ho{bytes, bytes + sizeof(bytes)};
        hldata::detail::put(ho, hello);
        hldata::detail::NetIn hi{bytes, ho.at};
        hldata::detail::get(hi, f);
        check(ho.at - bytes == kNetEventBytes && std::strcmp(f.text, "A name far ") == 0,
              "a name is eleven letters of it, and ends");

        // A frame cut short, or of something else, is not read.
        NetHost host;
        netHostJoin(host, 1);
        std::uint8_t frame[kNetCmdBytes];
        const int size = netHostWrite(host, p, frame);
        NetClient client;
        client.token = 77;
        host.clients[1].token = 77;
        const int resized = netHostWrite(host, p, frame);
        check(resized == size, "(the host's frame is as long whoever is in it)");
        check(size > 0 && size <= kNetCmdBytes && netClientRead(client, frame, size), "a client reads the host's frame");
        check(!netClientRead(client, frame, 20), "... not one cut short");
        frame[0] ^= 0xFF;
        check(!netClientRead(client, frame, size), "... nor one of another game");
        frame[0] ^= 0xFF;
        frame[2] = kNetVersion + 1;
        check(!netClientRead(client, frame, size), "... nor of another version of this one");
    }

    /// A host and three clients say three hundred things each through bad
    /// air; a fourth of the way in, one client leaves and another comes.
    void testEvents()
    {
        auto host = std::make_unique<NetHost>();
        std::unique_ptr<NetClient> clients[kNetPlayers];
        Air down[kNetPlayers], up[kNetPlayers];
        int hostSaid = 0, clientSaid[kNetPlayers] = {};
        int hostHeardFrom[kNetPlayers] = {};   // the next number the host expects of each
        int clientHeard[kNetPlayers] = {};     // ... and each client of the host
        int clientFirst[kNetPlayers] = {};     // the host's number each began at
        bool wrong = false;
        for (int c = 1; c < kNetPlayers; ++c)
        {
            clients[c] = std::make_unique<NetClient>();
            clients[c]->token = static_cast<std::uint16_t>(100 + c);
            netHostJoin(*host, c);
        }
        const int kSay = 300;
        int quiet = 0;
        for (int tick = 0; tick < 20000 && quiet < 200; ++tick)
        {
            // Client 2 goes at tick 150; someone new takes its place at 400.
            if (tick == 150)
            {
                netHostLeave(*host, 2);
                clients[2].reset();
            }
            if (tick == 400)
            {
                clients[2] = std::make_unique<NetClient>();
                clients[2]->token = 999;
                netHostJoin(*host, 2);
                clientSaid[2] = 0;
                hostHeardFrom[2] = 0;
                clientFirst[2] = clientHeard[2] = hostSaid;
                up[2].flying.clear();
                down[2].flying.clear();
            }
            // Everyone says something now and then.
            if (hostSaid < kSay && rnd() % 3 == 0 && host->out.count < NetOutbox::kMost)
                host->out.add(numbered(NetEventType::Score, 0, hostSaid++));
            for (int c = 1; c < kNetPlayers; ++c)
                if (clients[c] && clientSaid[c] < kSay && rnd() % 3 == 0 && clients[c]->out.count < NetOutbox::kMost)
                    clients[c]->out.add(numbered(NetEventType::Shot, c, clientSaid[c]++));

            std::uint8_t frame[kNetCmdBytes];
            NetPlayer mine;
            mine.pos[0] = static_cast<std::int16_t>(tick);
            const int size = netHostWrite(*host, mine, frame);
            wrong = wrong || size <= 0 || size > kNetCmdBytes;
            for (int c = 1; c < kNetPlayers; ++c)
            {
                down[c].now = up[c].now = tick;
                if (!clients[c])
                    continue;
                down[c].send(frame, size);
                for (const auto &bytes : down[c].land())
                    netClientRead(*clients[c], bytes.data(), static_cast<int>(bytes.size()));
                NetEvent e;
                while (clients[c]->in.take(e))
                {
                    wrong = wrong || e.type != NetEventType::Score || e.v[0] != clientHeard[c] ||
                            e.v[5] != static_cast<std::int16_t>(clientHeard[c] * 7);
                    ++clientHeard[c];
                }
                std::uint8_t reply[kNetReplyBytes];
                NetPlayer theirs;
                theirs.pos[1] = static_cast<std::int16_t>(c * 100 + tick % 50);
                const int length = netClientWrite(*clients[c], theirs, reply);
                wrong = wrong || length <= 0 || length > kNetReplyBytes;
                up[c].send(reply, length);
                for (const auto &bytes : up[c].land())
                    netHostRead(*host, c, bytes.data(), static_cast<int>(bytes.size()));
                while (host->clients[c].in.take(e))
                {
                    wrong = wrong || e.type != NetEventType::Shot || e.from != c || e.v[0] != hostHeardFrom[c];
                    ++hostHeardFrom[c];
                }
            }
            bool all = hostSaid == kSay && tick > 400;
            for (int c = 1; c < kNetPlayers; ++c)
                all = all && clients[c] && clientSaid[c] == kSay && hostHeardFrom[c] == kSay && clientHeard[c] == kSay;
            quiet = all ? quiet + 1 : 0;
            if (all && host->out.count == 0)
                break;
        }
        check(!wrong, "every event arrives in its order, once, through air that loses a fifth of the frames");
        bool whole = hostSaid == kSay;
        for (int c = 1; c < kNetPlayers; ++c)
            whole = whole && hostHeardFrom[c] == kSay && clientHeard[c] == kSay;
        check(whole, "... all of them: three hundred from each to the host and from the host to each");
        check(clientFirst[2] > 0 && clientFirst[2] < kSay,
              "(the one who came late began at what the host was saying then, not at the beginning)");
        check(host->out.count == 0 && host->out.lost == 0, "... and the host keeps nothing that everyone has");
        check(host->players[1].pos[1] / 100 == 1 && host->players[3].pos[1] / 100 == 3 &&
                  (host->players[1].flags & kNetHere),
              "the host knows where each client is");
        check(clients[1]->players[0].pos[0] > 0 && clients[1]->players[3].pos[1] / 100 == 3,
              "... and each client where the host and the other clients are");
    }

    /// A file of 300 KB sent to a client through air of a kind.
    int sendFile(const std::vector<std::uint8_t> &file, int loss, int delay, std::vector<std::uint8_t> &got,
                 FileReceiver &receiver, FileSender &sender)
    {
        Air down, up;
        down.lossPercent = up.lossPercent = loss;
        down.mostDelay = up.mostDelay = delay;
        receiver.open("map:/lvl/crossfire.lvl");
        got.clear();
        int ticks = 0;
        std::uint8_t frame[kNetCmdBytes];
        for (; ticks < 100000 && !receiver.done(); ++ticks)
        {
            down.now = up.now = ticks;
            const int ask = receiver.ask(frame);
            if (ask > 0)
                up.send(frame, ask);
            for (const auto &bytes : up.land())
                sender.asked(2, bytes.data(), static_cast<int>(bytes.size()));
            // The host sends two pieces a frame while someone lacks any.
            std::uint32_t index;
            for (int n = 0; n < 2 && sender.next(static_cast<std::uint32_t>(file.size()), index); ++n)
            {
                const std::size_t at = static_cast<std::size_t>(index) * kNetFilePiece;
                const std::size_t left = file.size() - at;
                const int count = left < kNetFilePiece ? static_cast<int>(left) : kNetFilePiece;
                down.send(frame, sender.piece(static_cast<std::uint32_t>(file.size()), index, file.data() + at,
                                              count, frame));
            }
            for (const auto &bytes : down.land())
            {
                // (The first frame says how long it is: room is made then.)
                if (receiver.known && got.size() != receiver.total)
                    got.resize(receiver.total);
                receiver.piece(2, bytes.data(), static_cast<int>(bytes.size()), got.empty() ? nullptr : got.data(),
                               static_cast<std::uint32_t>(got.size()));
            }
        }
        return ticks;
    }

    void testFile()
    {
        std::vector<std::uint8_t> file(300 * 1024 + 123);
        for (std::size_t i = 0; i < file.size(); ++i)
            file[i] = static_cast<std::uint8_t>(rnd());
        std::vector<std::uint8_t> got;
        FileReceiver receiver;
        FileSender sender;
        const int bad = sendFile(file, 20, 5, got, receiver, sender);
        check(receiver.done() && !receiver.missing && got == file,
              "a file of 300 KB arrives whole, byte for byte, through air that loses a fifth of the frames");
        check(std::strcmp(sender.name, "map:/lvl/crossfire.lvl") == 0 && sender.to == 2,
              "... the host knowing which file, and for whom");
        const int good = sendFile(file, 2, 1, got, receiver, sender);
        check(receiver.done() && got == file, "... and through good air");
        const int perfect = static_cast<int>(file.size()) / (2 * kNetFilePiece);
        check(good < perfect * 11 / 10 && bad < perfect * 3 / 2,
              "losing a frame costs that frame and little more: nothing is sent twice that came");
        std::printf("  (300 KB at two pieces a frame: %d frames with nothing lost, %d through good air, %d through bad)\n",
                    perfect, good, bad);

        // A file there is not.
        std::uint8_t frame[kNetCmdBytes];
        receiver.open("map:/none");
        const int ask = receiver.ask(frame);
        check(ask > 0 && ask <= kNetReplyBytes && sender.asked(2, frame, ask) && sender.fresh,
              "a second file is a new asking");
        receiver.piece(2, frame, sender.piece(0xFFFFFFFFu, 0, nullptr, 0, frame), nullptr, 0);
        check(receiver.done() && receiver.missing, "the host says when there is no such file");
        // A piece meant for someone else, or of an earlier asking.
        std::uint8_t small[16] = {};
        receiver.open("map:/a");
        sender.asked(2, frame, receiver.ask(frame));
        const int other = sender.piece(10, 0, file.data(), 10, frame);
        check(!receiver.piece(3, frame, other, small, sizeof(small)), "a piece for another client is not taken");
        receiver.open("map:/b");
        check(!receiver.piece(2, frame, other, small, sizeof(small)), "... nor one of the file asked for before");
        // An empty file is a file.
        receiver.open("map:/empty");
        sender.asked(2, frame, receiver.ask(frame));
        receiver.piece(2, frame, sender.piece(0, 0, nullptr, 0, frame), nullptr, 0);
        check(receiver.done() && !receiver.missing && receiver.total == 0, "a file of no bytes is there, and done");
        // A frame saying another length, after the first said one: not this
        // file's, its piece not taken, the length as it was.
        std::uint8_t room[2 * kNetFilePiece] = {};
        receiver.open("map:/c");
        sender.asked(2, frame, receiver.ask(frame));
        receiver.piece(2, frame, sender.piece(sizeof(room), 1, file.data(), 10, frame), room, sizeof(room));
        const int longer = sender.piece(sizeof(room) + 1, 0, file.data(), kNetFilePiece, frame);
        receiver.piece(2, frame, longer, room, sizeof(room));
        check(receiver.total == sizeof(room) && receiver.base == 0 && room[0] == 0,
              "a file's length is the first said: a frame saying another is not taken");
        receiver.piece(2, frame, sender.piece(0xFFFFFFFFu, 0, nullptr, 0, frame), nullptr, 0);
        check(!receiver.missing, "... nor, once it is known, one saying there is no such file");
    }

    /// What a console is told that no game of ours says: refused, or
    /// brought within what the game knows, never used to reach past a table.
    void testBadEvents()
    {
        NetMatch match;
        netBegin(match, testLinks(), NetMatch::Role::Client, 1, "Client");
        match.me = 1;
        LogicWorld w;
        PlayerState player;
        player.health = 100;
        player.inv.armor = 0;
        auto apply = [&](NetEventType type, int from, int a, int v0, int v1 = 0)
        {
            NetEvent event = netEvent(type, a, v0, v1);
            event.from = static_cast<std::uint8_t>(from);
            hldata::detail::netApply(match, w, player, event);
        };
        apply(NetEventType::Died, 200, 0, 0);
        check(match.noticeCount == 0, "an event of no player's is refused");
        apply(NetEventType::NextTurn, 0, 200, 0);
        check(match.vote.chooser == -1, "a vote's chooser who is no player is nobody");
        apply(NetEventType::NextTurn, 0, 3, 0);
        check(match.vote.chooser == 3, "... and one who is, them");
        apply(NetEventType::NextDecided, 0, 200, 0);
        check(match.vote.decided == -1, "a map decided that is not on the vote's list is none of it");
        apply(NetEventType::Team, 0, 2, 9);
        check(match.profiles[2].team == 0, "a team that is not one is none");
        apply(NetEventType::Team, 0, 2, 2);
        check(match.profiles[2].team == 2, "... and one that is, that");
        apply(NetEventType::Profile, 2, 0, 250);
        check(match.profiles[2].model == 0, "a character that is not one is the first");
        apply(NetEventType::Profile, 2, 0, 3);
        check(match.profiles[2].model == 3, "... and one that is, that one");
        match.playing = true;
        apply(NetEventType::Hit, 2, 1, -50, match.spawns);
        check(player.health == 100, "a hit of less than nothing heals nobody");
        apply(NetEventType::Hit, 2, 1, 30, match.spawns);
        check(player.health == 70, "... and a hit hurts");
    }

    /// One stream sent to guests at once (HlNetAir.hpp), each hearing the
    /// host through air of its own and each taking the pieces on as a
    /// loader would, a few a frame or none. `late`: guest 1 comes when the
    /// others are half way. `quiet`: guest 2 stops answering a third of the
    /// way. Returns the host's frames.
    struct AirGuest
    {
        AirReceiver receiver;
        std::vector<std::uint8_t> ring = std::vector<std::uint8_t>(kAirWindow * kAirPiece);
        std::vector<std::uint8_t> got;
        Air down, up;
        bool here = true;
    };
    int sendAir(const std::vector<std::uint8_t> &stream, int guests, int loss, int delay, bool late, bool quiet,
                std::vector<AirGuest> &out, AirSender &sender)
    {
        out.assign(static_cast<std::size_t>(guests), AirGuest());
        unsigned mask = 0;
        for (int g = 0; g < guests; ++g)
        {
            AirGuest &guest = out[static_cast<std::size_t>(g)];
            guest.receiver.want(AirStream::Map, "", guest.ring.data());
            guest.down.lossPercent = guest.up.lossPercent = loss;
            guest.down.mostDelay = guest.up.mostDelay = delay;
            if (!(late && g == 0))
                mask |= 1u << (g + 1);
        }
        sender.begin(AirStream::Map, "stalkyard", static_cast<std::uint32_t>(stream.size()), 7, mask, 2);
        if (late)
            out[0].here = false;
        std::uint8_t frame[kNetCmdBytes];
        int ticks = 0;
        for (; ticks < 200000; ++ticks)
        {
            bool all = true;
            for (int g = 0; g < guests; ++g)
                all = all && (out[static_cast<std::size_t>(g)].receiver.done() || !out[static_cast<std::size_t>(g)].here);
            if (all && sender.done() && (!late || out[0].here))
                break;
            if (late && !out[0].here && sender.percent() >= 50)
            {
                out[0].here = true;
                sender.add(1);
            }
            for (int g = 0; g < guests; ++g)
            {
                AirGuest &guest = out[static_cast<std::size_t>(g)];
                guest.down.now = guest.up.now = ticks;
                if (!guest.here)
                    continue;
                if (quiet && g == 1 && guest.got.size() > stream.size() / 3)
                    continue; // (gone silent: it hears, it says nothing, it takes nothing)
                const int ask = guest.receiver.ask(frame);
                if (ask > 0)
                    guest.up.send(frame, ask);
                for (const auto &bytes : guest.up.land())
                    sender.asked(g + 1, bytes.data(), static_cast<int>(bytes.size()));
            }
            sender.frame();
            // Two frames of the host's a frame, every guest hearing each.
            std::uint32_t index;
            for (int n = 0; n < 2 && sender.next(index); ++n)
            {
                const int size = sender.piece(index, stream.data() + index * kAirPiece, sender.pieceBytes(index), frame);
                for (AirGuest &guest : out)
                    guest.down.send(frame, size);
            }
            for (int g = 0; g < guests; ++g)
            {
                AirGuest &guest = out[static_cast<std::size_t>(g)];
                for (const auto &bytes : guest.down.land())
                {
                    AirHead head;
                    if (guest.here && airRead(bytes.data(), static_cast<int>(bytes.size()), head))
                        guest.receiver.frame(head);
                }
                if (!guest.here || (quiet && g == 1 && guest.got.size() > stream.size() / 3))
                    continue;
                // The loader: up to six pieces a frame, sometimes none (it
                // is busy with what it read).
                const int take = static_cast<int>(rnd() % 8) - 1;
                const std::uint8_t *data;
                std::size_t size;
                for (int n = 0; n < take && guest.receiver.next(data, size); ++n)
                    guest.got.insert(guest.got.end(), data, data + size);
            }
        }
        // (What is left: the last piece handed on is let go.)
        for (AirGuest &guest : out)
        {
            const std::uint8_t *data;
            std::size_t size;
            while (guest.here && !(quiet && &guest == &out[1]) && guest.receiver.next(data, size))
                guest.got.insert(guest.got.end(), data, data + size);
        }
        return ticks;
    }

    /// A guest's supply, for a GuestCursor: a stream through the air with
    /// one guest, the host sending as it is asked.
    struct AirTestSupply : GuestSupply
    {
        const std::vector<std::uint8_t> *stream = nullptr;
        AirSender sender;
        AirGuest guest;
        int ticks = 0;
        bool more(const std::uint8_t *&data, std::size_t &size) override
        {
            std::uint8_t frame[kNetCmdBytes];
            for (int spins = 0; spins < 100000; ++spins)
            {
                if (guest.receiver.next(data, size))
                    return true;
                if (guest.receiver.done())
                    return false;
                guest.down.now = guest.up.now = ++ticks;
                const int ask = guest.receiver.ask(frame);
                if (ask > 0)
                    guest.up.send(frame, ask);
                for (const auto &bytes : guest.up.land())
                    sender.asked(1, bytes.data(), static_cast<int>(bytes.size()));
                sender.frame();
                std::uint32_t index;
                for (int n = 0; n < 2 && sender.next(index); ++n)
                    guest.down.send(frame, sender.piece(index, stream->data() + index * kAirPiece,
                                                        sender.pieceBytes(index), frame));
                for (const auto &bytes : guest.down.land())
                {
                    AirHead head;
                    if (airRead(bytes.data(), static_cast<int>(bytes.size()), head))
                        guest.receiver.frame(head);
                }
            }
            return false;
        }
    };

    std::vector<std::uint8_t> readAll(const std::string &path)
    {
        std::vector<std::uint8_t> bytes;
        if (std::FILE *file = std::fopen(path.c_str(), "rb"))
        {
            std::fseek(file, 0, SEEK_END);
            bytes.resize(static_cast<std::size_t>(std::ftell(file)));
            std::fseek(file, 0, SEEK_SET);
            if (std::fread(bytes.data(), 1, bytes.size(), file) != bytes.size())
                bytes.clear();
            std::fclose(file);
        }
        return bytes;
    }

    void testAir()
    {
        // The Download Play parameter.
        std::uint8_t param[kNetDlParamBytes];
        NetDlParam dl;
        dl.channel = 6;
        for (int i = 0; i < 6; ++i)
            dl.host[i] = static_cast<std::uint8_t>(0x10 + i);
        netDlWrite(dl, param);
        NetDlParam back;
        check(netDlRead(param, back) && back.channel == 6 && back.host[5] == 0x15,
              "the program's parameter says where its host is");
        std::uint8_t junk[kNetDlParamBytes] = {};
        check(!netDlRead(junk, back), "... and a console started another way finds none");
        param[4] = static_cast<std::uint8_t>(kNetVersion + 1);
        check(!netDlRead(param, back), "... nor one from another version of the game");

        // A receiver whose memory was let go of (a stream given up, a demo's
        // family handed on) takes nothing more: a piece heard late would
        // otherwise be written at address 0 on.
        {
            std::vector<std::uint8_t> room(kAirWindow * kAirPiece);
            std::vector<std::uint8_t> bytes(3 * kAirPiece);
            AirSender one;
            one.begin(AirStream::Library, "boss", static_cast<std::uint32_t>(bytes.size()), 9, 1u << 1, 2);
            AirReceiver taking;
            taking.wantDirect(AirStream::Library, "boss", room.data(), 0, static_cast<std::uint32_t>(room.size()));
            std::uint8_t frame[kNetCmdBytes];
            AirHead head;
            check(airRead(frame, one.piece(0, bytes.data(), kAirPiece, frame), head) && taking.frame(head) && taking.base == 1,
                  "a piece taken while there is room");
            taking.ring = nullptr;
            check(airRead(frame, one.piece(2, bytes.data() + 2 * kAirPiece, kAirPiece, frame), head) && !taking.frame(head) &&
                      taking.have == 0,
                  "... and none once its memory is let go of");
        }

        std::vector<std::uint8_t> stream(400 * 1024 + 77);
        for (std::size_t i = 0; i < stream.size(); ++i)
            stream[i] = static_cast<std::uint8_t>(rnd());
        AirSender sender;
        std::vector<AirGuest> guests;
        const int perfect = static_cast<int>(airPieces(static_cast<std::uint32_t>(stream.size()))) / 2;
        int frames[3] = {};
        const int losses[3] = {0, 5, 20};
        for (int l = 0; l < 3; ++l)
        {
            frames[l] = sendAir(stream, 7, losses[l], losses[l] == 0 ? 0 : 4, false, false, guests, sender);
            bool whole = sender.done();
            for (const AirGuest &guest : guests)
                whole = whole && guest.receiver.done() && guest.got == stream;
            check(whole, losses[l] == 0 ? "a stream of 400 KB reaches seven guests at once, byte for byte"
                         : losses[l] == 5 ? "... through air that loses one frame in twenty to each"
                                          : "... and one in five");
        }
        check(guests[0].receiver.skill == 2 && std::strcmp(guests[0].receiver.name, "stalkyard") == 0,
              "... each told which map, and how hard");
        check(frames[0] < perfect * 12 / 10 && frames[1] < perfect * 2,
              "seven hear what is sent once: the frames are those of one guest, and little more");
        std::printf("  (400 KB to seven at two pieces a frame: %d frames at best, %d with nothing lost, %d, %d with 5%%, "
                    "20%%)\n",
                    perfect, frames[0], frames[1], frames[2]);

        sendAir(stream, 4, 5, 3, true, false, guests, sender);
        bool lateWhole = true;
        for (const AirGuest &guest : guests)
            lateWhole = lateWhole && guest.got == stream;
        check(lateWhole && sender.done(), "a guest that comes half way is sent it from the start, and all have it");

        sendAir(stream, 4, 5, 3, false, true, guests, sender);
        check(!sender.wants[2].on && guests[0].got == stream && guests[2].got == stream && guests[3].got == stream &&
                  sender.done(),
              "a guest that goes silent is left out, and the others finish");

        // A guest that has it already (a base it was sent for another map).
        sender.begin(AirStream::Base, "match", 137519, 9, 1u << 1);
        std::uint8_t frame[kNetReplyBytes];
        const int have = airHave(AirStream::Base, 9, 137519, frame);
        check(have > 0 && sender.asked(1, frame, have) && sender.done(), "... and one that has it says so at once");
        check(!sender.asked(1, frame, airHave(AirStream::Base, 8, 137519, frame)),
              "an answer about another sending is not taken");

        // A guest that has lost its place, saying over and over that it has
        // nothing: no sign of life, or the match would wait for it for ever.
        {
            const auto answer = [&](std::uint32_t first)
            {
                hldata::detail::NetOut out{frame, frame + sizeof(frame)};
                out.u16(kNetMagic);
                out.u8(kNetVersion);
                out.u8(kNetFrameAirAsk);
                out.u8(static_cast<std::uint8_t>(AirStream::Map));
                out.u16(5);
                out.u32(first);
                out.u32(0);
                out.u32(0);
                out.u32(first + kAirWindow);
                return static_cast<int>(out.at - frame);
            };
            sender.begin(AirStream::Map, "doublecross", 1000000, 5, 1u << 1);
            check(sender.asked(1, frame, answer(100)) && sender.wants[1].base == 100, "a guest says how far it is");
            bool left = false;
            for (std::uint32_t n = 0; n <= kAirSilentFrames + 1 && !left; ++n)
            {
                sender.asked(1, frame, answer(0));
                left = sender.frame() != 0;
            }
            check(left && sender.done(), "one that goes back to nothing is left out in the end");
        }

        // A map's picture (HlPreview.hpp): whole in one window, so the
        // window's slots are the file, in order, once it has all come.
        {
            std::vector<std::uint8_t> picture(sizeof(PreviewHeader) + kPreviewWidth * kPreviewHeight * 2);
            for (std::uint8_t &b : picture)
                b = static_cast<std::uint8_t>(rnd());
            check(airPieces(static_cast<std::uint32_t>(picture.size())) <= kAirWindow,
                  "a map's picture is fewer pieces than a window");
            AirSender sends;
            sends.begin(AirStream::Preview, "stalkyard", static_cast<std::uint32_t>(picture.size()), 3, 1u << 4);
            AirReceiver takes;
            std::vector<std::uint8_t> ring(airPieces(static_cast<std::uint32_t>(picture.size())) * kAirPiece);
            takes.want(AirStream::Preview, "", ring.data());
            Air down, up;
            down.lossPercent = up.lossPercent = 20;
            std::uint8_t frame[kNetCmdBytes];
            int ticks = 0;
            for (; ticks < 5000 && !(takes.known && takes.base >= takes.pieces()); ++ticks)
            {
                down.now = up.now = ticks;
                up.send(frame, takes.ask(frame));
                for (const auto &bytes : up.land())
                    sends.asked(4, bytes.data(), static_cast<int>(bytes.size()));
                sends.frame();
                std::uint32_t index;
                if (sends.next(index))
                    down.send(frame, sends.piece(index, picture.data() + index * kAirPiece, sends.pieceBytes(index), frame));
                for (const auto &bytes : down.land())
                {
                    AirHead head;
                    if (airRead(bytes.data(), static_cast<int>(bytes.size()), head))
                        takes.frame(head);
                }
            }
            check(takes.known && takes.base >= takes.pieces() && std::memcmp(ring.data(), picture.data(), picture.size()) == 0 &&
                      std::strcmp(takes.name, "stalkyard") == 0,
                  "a console without a map's picture is sent the host's, byte for byte, named, through lossy air");
            std::printf("  (a map's picture: %d frames at one piece a frame through 20%% loss)\n", ticks);
        }

        // The real streams, as a guest's loaders read them.
        const char *card = std::getenv("HLDS_AIR_DIR");
        if (card == nullptr)
        {
            std::printf("  (HLDS_AIR_DIR not set: the card's streams were not sent)\n");
            return;
        }
        for (const char *name : {"common.hgs", "match.base.hgs", "stalkyard.hgs"})
        {
            const std::vector<std::uint8_t> bytes = readAll(std::string(card) + "/" + name);
            if (bytes.empty())
            {
                std::printf("  (%s is not in %s)\n", name, card);
                continue;
            }
            AirTestSupply supply;
            supply.stream = &bytes;
            supply.guest.down.lossPercent = supply.guest.up.lossPercent = 10;
            supply.guest.receiver.want(AirStream::Map, "", supply.guest.ring.data());
            supply.sender.begin(AirStream::Map, name, static_cast<std::uint32_t>(bytes.size()), 1, 1u << 1);
            auto cursor = std::make_unique<GuestCursor>(supply);
            bool ok = cursor->start();
            std::uint32_t members = 0;
            std::vector<std::uint8_t> member;
            while (ok && cursor->next())
            {
                member.resize(cursor->member().rawSize);
                ok = cursor->read(member.data(), cursor->member().rawSize) == cursor->member().rawSize;
                ++members;
            }
            char what[96];
            std::snprintf(what, sizeof(what), "%s (%u KB) through the air: every member read as a loader reads it",
                          name, static_cast<unsigned>(bytes.size() / 1024));
            check(ok && cursor->ended() && members == cursor->header().members, what);
            std::printf("  (%s: %d frames at two pieces a frame through 10%% loss, %.1f s at 60)\n", name,
                        supply.ticks, supply.ticks / 60.0);
        }
    }

    void testGlide()
    {
        NetGlide glide;
        NetPlayer heard;
        heard.pos[0] = 400; // 100 units
        netGlide(glide, heard, 17);
        check(glide.pos[0] == 100 * 4096, "someone first heard of is put where they are");
        heard.pos[0] = 440; // ten units on
        for (int n = 0; n < 30; ++n)
            netGlide(glide, heard, 17);
        check(glide.pos[0] > 109 * 4096 && glide.pos[0] <= 110 * 4096, "... and then glides to where they are heard to be");
        heard.pos[0] = 4000;
        netGlide(glide, heard, 17);
        check(glide.pos[0] == 1000 * 4096, "... but is put there if it is far");
        heard.pos[0] = 4020;
        ++heard.spawns;
        netGlide(glide, heard, 17);
        check(glide.pos[0] == 1005 * 4096, "... or if they have been put somewhere, however near");
    }

    // ------------------------------------------------------------ a match

    /// One console: a whole game of its own, and its account of the match.
    struct Console
    {
        std::unique_ptr<Game> game;
        std::unique_ptr<NetMatch> match = std::make_unique<NetMatch>();
        std::vector<NetSpawn> spawns;
        std::uint32_t did = 0; ///< what its player's weapon did this tick, as weaponsTick would say
        int model = -1;
        bool gone = false;

        Game &g() { return *game; }
        PlayerState &player() { return game->player; }
        ActorState &other(int p) { return game->actorStates[match->firstActor + p]; }
    };

    std::unique_ptr<Console> console(const char *dir, const char *map, NetMatch::Role role, int me, const char *name)
    {
        auto c = std::make_unique<Console>();
        c->game = std::make_unique<Game>();
        std::string error;
        if (!c->game->bsp.load(std::string(dir) + "/maps/" + map + ".bsp", error))
        {
            check(false, (std::string(dir) + "/maps/" + map + ".bsp loads").c_str());
            return nullptr;
        }
        finish(*c->game, nullptr, dir);
        const LevelView &v = c->game->view;
        for (std::uint32_t e = 0; e < v.entityCount; ++e)
        {
            if (v.entities[e].classId != static_cast<std::uint16_t>(EntityClass::InfoPlayerDeathmatch))
                continue;
            NetSpawn spawn;
            for (int i = 0; i < 3; ++i)
                spawn.pos[i] = v.entities[e].origin[i];
            spawn.yaw = v.entities[e].angles[1];
            spawn.team = kNetSpawnAny;
            c->spawns.push_back(spawn);
        }
        // (Capture the Flag's own, as NetGame::mapLoaded has them.)
        for (std::uint32_t e = 0; e < v.entityCount; ++e)
        {
            if (v.entities[e].classId != static_cast<std::uint16_t>(EntityClass::CtfSpawn))
                continue;
            NetSpawn spawn;
            for (int i = 0; i < 3; ++i)
                spawn.pos[i] = v.entities[e].origin[i];
            spawn.yaw = v.entities[e].angles[1];
            spawn.team = static_cast<std::uint8_t>(v.entities[e].flags <= 2 ? v.entities[e].flags : 0);
            c->spawns.push_back(spawn);
        }
        int model = -1;
        for (std::uint32_t m = 0; m < v.modelRefCount; ++m)
            if (std::strcmp(v.modelRefs[m].name, "player") == 0)
                model = static_cast<int>(m);
        netBegin(*c->match, testLinks(), role, static_cast<std::uint16_t>(500 + me), name);
        c->model = model;
        if (role == NetMatch::Role::Host)
            netStart(*c->match, c->game->logic, c->game->player, static_cast<int>(v.actorCount), model, c->spawns.data(),
                 static_cast<int>(c->spawns.size()), 77u * static_cast<unsigned>(me + 1));
        return c;
    }

    /// Consoles (three, unless said) and the air between them.
    struct Room
    {
        int count = 3;
        /// More than four: the host's frames every other tick (NetGame's
        /// rate), each client answering what it has.
        bool halfRate = false;
        /// A client's match begins once the host has said which player it
        /// is; or, as on a console, when it is told to (startAll).
        bool startWhenPlaced = true;
        std::unique_ptr<Console> c[kNetPlayers];
        Air down[kNetPlayers], up[kNetPlayers];
        int now = 0;

        void tick(int ms = 33)
        {
            ++now;
            for (int n = 0; n < count; ++n)
            {
                if (c[n]->gone)
                    continue;
                Game &g = c[n]->g();
                g.player.onGround = true; // (nobody is walking: they stand where they are put)
                logicTick(g.logic, g.player, ms);
                monstersTick(g.logic, g.player, ms);
                // (A client's match begins when the host has said which player it is.)
                if (startWhenPlaced && !c[n]->match->playing && netPlaced(*c[n]->match))
                    netStart(*c[n]->match, g.logic, g.player, static_cast<int>(g.view.actorCount), c[n]->model,
                             c[n]->spawns.data(), static_cast<int>(c[n]->spawns.size()), 77u * static_cast<unsigned>(n + 1));
                netTick(*c[n]->match, g.logic, g.player, static_cast<std::uint16_t>(n * 1000), 0, c[n]->did, false, ms);
                c[n]->did = 0;
                g.heard.count = 0;
                g.player.hurt = 0;
            }
            std::uint8_t frame[kNetCmdBytes];
            const int size = halfRate && (now & 1) ? 0 : netWrite(*c[0]->match, frame);
            for (int n = 1; n < count; ++n)
            {
                down[n].now = up[n].now = now;
                if (c[n]->gone)
                    continue;
                down[n].send(frame, size);
                for (const auto &bytes : down[n].land())
                    netRead(*c[n]->match, bytes.data(), static_cast<int>(bytes.size()));
                std::uint8_t reply[kNetReplyBytes];
                up[n].send(reply, netWrite(*c[n]->match, reply));
                for (const auto &bytes : up[n].land())
                    netRead(*c[0]->match, bytes.data(), static_cast<int>(bytes.size()), n);
            }
        }
        void run(int ticks)
        {
            for (int n = 0; n < ticks; ++n)
                tick();
        }
        /// Every console's match begins (the host's again: with the rules
        /// as they are now).
        void startAll()
        {
            for (int n = 0; n < count; ++n)
            {
                Game &g = c[n]->g();
                netStart(*c[n]->match, g.logic, g.player, static_cast<int>(g.view.actorCount), c[n]->model,
                         c[n]->spawns.data(), static_cast<int>(c[n]->spawns.size()), 77u * static_cast<unsigned>(n + 1));
            }
        }
    };

    /// The lobby: three consoles with no map loaded.
    void testLobby()
    {
        std::unique_ptr<NetMatch> m[3];
        Air down[3], up[3];
        static const char *const kNames[] = {"Host", "Anna", "Bob"};
        static LogicWorld none;
        static PlayerState nobody;
        for (int n = 0; n < 3; ++n)
        {
            m[n] = std::make_unique<NetMatch>();
            netBegin(*m[n], testLinks(), n == 0 ? NetMatch::Role::Host : NetMatch::Role::Client, static_cast<std::uint16_t>(40 + n),
                     kNames[n]);
            if (n > 0)
                netHostJoin(m[0]->host(), n);
        }
        auto run = [&](int ticks)
        {
            for (int t = 0; t < ticks; ++t)
            {
                std::uint8_t frame[kNetCmdBytes];
                for (int n = 0; n < 3; ++n)
                    netTick(*m[n], none, nobody, 0, 0, 0, false, 17);
                const int size = netWrite(*m[0], frame);
                for (int n = 1; n < 3; ++n)
                {
                    down[n].now = up[n].now = down[n].now + 1;
                    down[n].send(frame, size);
                    for (const auto &bytes : down[n].land())
                        netRead(*m[n], bytes.data(), static_cast<int>(bytes.size()));
                    std::uint8_t reply[kNetReplyBytes];
                    up[n].send(reply, netWrite(*m[n], reply));
                    for (const auto &bytes : up[n].land())
                        netRead(*m[0], bytes.data(), static_cast<int>(bytes.size()), n);
                }
            }
        };
        run(60);
        bool named = true;
        for (int n = 0; n < 3; ++n)
            for (int p = 0; p < 3; ++p)
                named = named && std::strcmp(m[n]->names[p], kNames[p]) == 0 && netHere(*m[n], p);
        check(named && m[1]->me == 1 && m[2]->me == 2,
              "in the lobby, with no map loaded, everyone learns who is there and what they are called");
        check(!netHere(*m[1], 3), "... and that the fourth place is empty");
        netSay(*m[0], netEvent(NetEventType::Start, 0, 0x1234, 0x5678, 20, 10));
        run(30);
        bool started = true;
        for (int n = 1; n < 3; ++n)
            started = started && m[n]->passedCount == 1 && m[n]->passed[0].type == NetEventType::Start &&
                      m[n]->passed[0].v[0] == 0x1234 && m[n]->passed[0].v[2] == 20;
        check(started, "the host's word to start reaches each of them, once, with which map and what limits");

        // Each says when its map is loaded; the host hears who, and says go.
        for (int n = 0; n < 3; ++n)
            m[n]->passedCount = 0;
        netSay(*m[1], netEvent(NetEventType::Ready));
        run(30);
        bool readyHeard = m[0]->passedCount == 1 && m[0]->passed[0].type == NetEventType::Ready && m[0]->passed[0].from == 1;
        check(readyHeard, "a client's word that it is ready reaches the host, from that client, once");
        m[0]->passedCount = 0;
        netSay(*m[2], netEvent(NetEventType::Ready));
        netSay(*m[0], netEvent(NetEventType::Go));
        run(30);
        bool went = m[0]->passedCount == 1 && m[0]->passed[0].from == 2;
        for (int n = 1; n < 3; ++n)
            went = went && m[n]->passedCount == 1 && m[n]->passed[0].type == NetEventType::Go;
        check(went, "... and the host's word to go reaches every client");
        for (int n = 0; n < 3; ++n)
            m[n]->passedCount = 0;
        netSay(*m[0], netEvent(NetEventType::Cancel));
        run(30);
        bool cancelled = true;
        for (int n = 1; n < 3; ++n)
            cancelled = cancelled && m[n]->passedCount == 1 && m[n]->passed[0].type == NetEventType::Cancel;
        check(cancelled, "... as does its word that the match is not to begin after all");
    }

    /// Version 2's frames and what goes in them: eight players and still
    /// room; the room's card, the bars, a wall's facing, there and back.
    void testWire()
    {
        NetHost host;
        for (int c = 1; c < kNetPlayers; ++c)
            netHostJoin(host, c);
        for (int n = 0; n < 100; ++n)
            host.out.add(numbered(NetEventType::Shot, 0, n));
        NetPlayer mine;
        std::uint8_t frame[kNetCmdBytes];
        const int size = netHostWrite(host, mine, frame);
        const int events = frame[kNetHostFixedBytes - 1];
        check(size > 0 && size <= kNetCmdBytes && events >= 30,
              "a host's frame of eight players fits the radio, with thirty events and more in it");
        NetClient client;
        client.token = 9;
        for (int n = 0; n < 40; ++n)
            client.out.add(numbered(NetEventType::Shot, 0, n));
        std::uint8_t reply[kNetReplyBytes];
        const int replySize = netClientWrite(client, mine, reply);
        check(replySize > 0 && replySize <= kNetReplyBytes, "... and a client's, full, fits its own");

        NetRoomInfo room;
        room.mode = kNetModeTeamplay;
        room.most = 8;
        room.guests = true;
        room.mapHash = nameHash("crossfire");
        std::uint8_t card[kNetRoomBytes];
        netRoomWrite(room, card);
        NetRoomInfo back;
        check(netRoomRead(card, kNetRoomBytes, back) && back.version == kNetVersion && back.mode == kNetModeTeamplay &&
                  back.most == 8 && back.guests && back.mapHash == nameHash("crossfire"),
              "what a host's beacon says of its match reads back as it was");
        check(!netRoomRead(card, 0, back) && back.version == 0, "a host that says nothing is one of an older build");
        room.game = 2; // (hldata::kGameOpFor)
        room.guests = false;
        netRoomWrite(room, card);
        check(netRoomRead(card, kNetRoomBytes, back) && back.game == 2 && !back.guests,
              "... and which game it is, beside whether guests are let in");
        room.guests = true;
        netRoomWrite(room, card);
        check(netRoomRead(card, kNetRoomBytes, back) && back.game == 2 && back.guests, "... either way");
        check(netBars(60) == 4 && netBars(20) == 2 && netBars(0) == 0 && netBars(-50) == 4 && netBars(-95) == 0 &&
                  netShareBars(60) == 4 && netShareBars(30) == 2 && netShareBars(0) == 0,
              "a signal's strength, and a link's answers, as bars");
        // (How many of the host's frames a client answered.)
        NetHost h2;
        netHostJoin(h2, 1);
        std::uint8_t r[kNetReplyBytes];
        NetClient one;
        one.token = 5;
        for (int n = 0; n < 60; ++n)
        {
            netHostWrite(h2, mine, frame);
            if (n % 2 == 0)
                netHostRead(h2, 1, r, netClientWrite(one, mine, r));
        }
        check(netLinkShare(h2, 1) == 30, "the host counts the frames a client answered, of its last sixty");
        const fx facing[3] = {2896, -2896, 0};
        std::int16_t low, high;
        netPackNormal(facing, low, high);
        fx unpacked[3];
        netUnpackNormal(low, high, unpacked);
        bool near = true;
        for (int i = 0; i < 3; ++i)
            near = near && unpacked[i] - facing[i] < 16 && facing[i] - unpacked[i] < 16;
        check(near, "a wall's facing, packed in two numbers, comes back as it was");
        check(fallDamage(700, true) == 10 && fallDamage(500, true) == 0 && fallDamage(700, false) == fallDamage(700) &&
                  fallDamage(1024, true) == 10,
              "a match's falls cost a flat 10 past the safe speed; a realistic one, as the game alone has them");
    }

    /// A lobby of `count` consoles through bad air: the host's rules, and each
    /// one's profile and spray to all.
    struct Lobby
    {
        int count = 0;
        std::unique_ptr<NetMatch> m[kNetPlayers];
        Air down[kNetPlayers], up[kNetPlayers];
        std::uint8_t sprays[kNetPlayers][kNetSprayBytes] = {};
        NetChatLog logs[kNetPlayers] = {};
        LogicWorld none;
        PlayerState nobody;

        void add(int n)
        {
            m[n] = std::make_unique<NetMatch>();
            char name[kNetTextBytes];
            std::snprintf(name, sizeof(name), "P%d", n);
            netBegin(*m[n], testLinks(), n == 0 ? NetMatch::Role::Host : NetMatch::Role::Client, static_cast<std::uint16_t>(70 + n),
                     name);
            // (What is said kept, as a DSi keeps it: after netBegin, which
            // begins the match afresh.)
            m[n]->chatLog = &logs[n];
            for (int i = 0; i < kNetSprayBytes; ++i)
                sprays[n][i] = static_cast<std::uint8_t>(rnd());
            NetProfile profile;
            profile.top = static_cast<std::uint8_t>(10 + n * 20);
            profile.bottom = static_cast<std::uint8_t>(200 - n * 10);
            profile.sprayColour = static_cast<std::uint8_t>(n % 9);
            netSetProfile(*m[n], profile, sprays[n]);
            if (n > 0)
                netHostJoin(m[0]->host(), n);
            count = n + 1 > count ? n + 1 : count;
        }
        void run(int ticks)
        {
            for (int t = 0; t < ticks; ++t)
            {
                std::uint8_t frame[kNetCmdBytes];
                for (int n = 0; n < count; ++n)
                    if (m[n])
                        netTick(*m[n], none, nobody, 0, 0, 0, false, 17);
                const int size = netWrite(*m[0], frame);
                for (int n = 1; n < count; ++n)
                {
                    if (!m[n])
                        continue;
                    down[n].now = up[n].now = down[n].now + 1;
                    down[n].send(frame, size);
                    for (const auto &bytes : down[n].land())
                        netRead(*m[n], bytes.data(), static_cast<int>(bytes.size()));
                    std::uint8_t reply[kNetReplyBytes];
                    up[n].send(reply, netWrite(*m[n], reply));
                    for (const auto &bytes : up[n].land())
                        netRead(*m[0], bytes.data(), static_cast<int>(bytes.size()), n);
                }
            }
        }
        /// Whether console `n` knows player `p` as `p` made themself.
        bool knows(int n, int p) const
        {
            const NetProfile &profile = m[n]->profiles[p];
            return profile.known && profile.top == 10 + p * 20 && profile.bottom == 200 - p * 10 &&
                   profile.sprayColour == p % 9 && profile.sprayWhole() &&
                   std::memcmp(profile.spray, sprays[p], kNetSprayBytes) == 0;
        }
    };

    void testLobbyOfEight()
    {
        Lobby lobby;
        lobby.add(0);
        NetRules rules;
        rules.mode = kNetModeTeamplay;
        rules.flags = kRuleWeaponsStay | kRuleAutoaim;
        rules.most = kNetPlayers;
        netSetRules(*lobby.m[0], rules);
        for (int n = 1; n < 6; ++n)
            lobby.add(n);
        lobby.run(400);
        bool all = true;
        for (int n = 0; n < 6; ++n)
            for (int p = 0; p < 6; ++p)
                all = all && lobby.knows(n, p);
        check(all, "six in a lobby through bad air: each has everyone's profile and spray, byte for byte");
        // Two come late.
        lobby.add(6);
        lobby.add(7);
        lobby.run(400);
        bool late = true;
        for (int n = 0; n < kNetPlayers; ++n)
            for (int p = 0; p < kNetPlayers; ++p)
                late = late && lobby.knows(n, p);
        check(late, "two more come late: they have everyone's, and everyone theirs -- eight");
        bool lost = lobby.m[0]->host().out.lost == 0;
        for (int n = 1; n < kNetPlayers; ++n)
            lost = lost && lobby.m[n]->client().out.lost == 0;
        check(lost, "... and nothing was dropped for want of room, the sprays and all");

        // The teams: the host's word, the same on every console, no more
        // than one apart.
        bool same = true;
        int sizes[3] = {0, 0, 0};
        for (int p = 0; p < kNetPlayers; ++p)
        {
            const int team = lobby.m[0]->profiles[p].team;
            sizes[team < 3 ? team : 0]++;
            for (int n = 1; n < kNetPlayers; ++n)
                same = same && lobby.m[n]->profiles[p].team == team;
        }
        check(same && sizes[0] == 0 && sizes[1] == 4 && sizes[2] == 4,
              "teamplay: everyone on a team, four and four, and every console agrees");
        // Asking: to the other team is refused while it would make five and three...
        const int was = lobby.m[3]->profiles[3].team;
        netAskTeam(*lobby.m[3], 3 - was);
        lobby.run(100);
        check(lobby.m[3]->profiles[3].team == was && lobby.m[5]->profiles[3].team == was,
              "a player who asks for the other team is refused while it would make them five to three");
        // ... and given when it would not: one of the other team asks first.
        int other = -1;
        for (int p = 1; p < kNetPlayers && other < 0; ++p)
            if (lobby.m[0]->profiles[p].team != was)
                other = p;
        netAskTeam(*lobby.m[other], was);
        lobby.run(100);
        netAskTeam(*lobby.m[3], 3 - was);
        lobby.run(100);
        check(lobby.m[other]->profiles[other].team == 3 - was || lobby.m[3]->profiles[3].team == 3 - was,
              "... and given when the teams stay no more than one apart");
        bool rulesKnown = true;
        for (int n = 1; n < kNetPlayers; ++n)
            rulesKnown = rulesKnown && lobby.m[n]->rules.mode == kNetModeTeamplay &&
                         lobby.m[n]->rules.flags == (kRuleWeaponsStay | kRuleAutoaim) && lobby.m[n]->rules.most == 8;
        check(rulesKnown, "every console has the host's rules");
        // The rules said before the start arrive before it.
        rules.flags = kRuleFriendlyFire;
        netSetRules(*lobby.m[0], rules);
        netSay(*lobby.m[0], netEvent(NetEventType::Start, 0, 1, 2, 20, 10, 2));
        for (int n = 1; n < kNetPlayers; ++n)
            lobby.m[n]->passedCount = 0;
        bool ordered = true;
        for (int t = 0; t < 60; ++t)
        {
            lobby.run(1);
            for (int n = 1; n < kNetPlayers; ++n)
                if (lobby.m[n]->passedCount > 0 && lobby.m[n]->passed[0].type == NetEventType::Start)
                    ordered = ordered && lobby.m[n]->rules.flags == kRuleFriendlyFire;
        }
        bool startedAll = true;
        for (int n = 1; n < kNetPlayers; ++n)
            startedAll = startedAll && lobby.m[n]->rules.flags == kRuleFriendlyFire;
        check(ordered && startedAll, "the rules said before the start are known before the start is");
    }

    /// What a player types: to everyone, whole, once, in order, through bad
    /// air -- a client's passed on by the host.
    void testChat()
    {
        Lobby lobby;
        for (int n = 0; n < 4; ++n)
            lobby.add(n);
        lobby.run(200);
        const char *longest = "12345678901234567890123456789012345678901234567890123456789";
        check(std::strlen(longest) == static_cast<std::size_t>(kNetChatBytes - 1), "(the longest a message may be)");
        check(netSayChat(*lobby.m[2], longest), "a client says the longest there may be");
        check(netSayChat(*lobby.m[0], "x"), "the host says one letter");
        check(netSayChat(*lobby.m[3], "hello there, all of you"), "another client says something");
        check(!netSayChat(*lobby.m[1], ""), "nothing is not said");
        {
            NetMatch keepsNone;
            netBegin(keepsNone, testLinks(), NetMatch::Role::Client, 99, "DS");
            check(!netSayChat(keepsNone, "hi"), "a console that keeps no chat (a DS) says none");
        }
        const char *cut = "this is far too long to be said whole, so the end of it goes: GONE";
        check(netSayChat(*lobby.m[1], cut), "a message too long is said, cut short");
        lobby.run(300);
        auto has = [&](int n, int who, const char *text) {
            int seen = 0;
            for (const NetChatLine &line : lobby.m[n]->chatLog->lines)
                seen += line.who == who && std::strcmp(line.text, text) == 0 ? 1 : 0;
            return seen == 1;
        };
        bool all = true;
        for (int n = 0; n < 4; ++n)
        {
            all = all && has(n, 2, longest) && has(n, 0, "x") && has(n, 3, "hello there, all of you");
            all = all && lobby.m[n]->chatLog->stamp == 4;
        }
        check(all, "every console has each message once, whole -- its own as it said it");
        char shorter[kNetChatBytes] = {};
        std::memcpy(shorter, cut, kNetChatBytes - 1);
        bool cutAll = true;
        for (int n = 0; n < 4; ++n)
            cutAll = cutAll && has(n, 1, shorter);
        check(cutAll, "... the long one cut at the longest a message may be");
        // The newest last: the ring keeps the last four.
        check(netSayChat(*lobby.m[2], "one more"), "one more");
        lobby.run(200);
        const NetChatLog &seen = *lobby.m[1]->chatLog;
        const NetChatLine &newest = seen.lines[(seen.next + NetChatLog::kLines - 1) % NetChatLog::kLines];
        check(newest.who == 2 && std::strcmp(newest.text, "one more") == 0 && seen.stamp == 5,
              "the newest is last, and the oldest has gone");
    }

    /// The host lets in no more than its rules say.
    void testTooMany()
    {
        Lobby lobby;
        lobby.add(0);
        NetRules rules;
        rules.most = 4;
        netSetRules(*lobby.m[0], rules);
        for (int n = 1; n < 5; ++n)
            lobby.add(n);
        lobby.run(200);
        int refused = 0;
        for (int n = 1; n < 5; ++n)
            refused += lobby.m[n]->refused ? 1 : 0;
        // (Which of them is the fifth is whichever the host heard last:
        // through this air, not always the last to begin.)
        check(refused == 1, "with four to play, the fifth the host hears from is told so, and no other");
        bool four = true;
        for (int n = 0; n < 5; ++n)
            for (int p = 0; p < 5; ++p)
                four = four && (n == p || (n > 0 && lobby.m[n]->refused) || (p > 0 && lobby.m[p]->refused) ||
                                lobby.knows(n, p));
        check(four, "... and the four play on, knowing each other");
    }

    /// A player the host sends away stays away while its game lasts: known
    /// by the radio's address, though the console calls itself something new
    /// each time it joins; online, where there is no address, by its token.
    void testBans()
    {
        NetMatch match;
        LogicWorld w;
        PlayerState player;
        netBegin(match, testLinks(), NetMatch::Role::Host, 0, "Host");
        auto hello = [&](int c, std::uint32_t console, std::uint16_t token)
        {
            netHostJoin(match.host(), c);
            match.host().clients[c].console = console;
            match.host().clients[c].token = token;
            match.host().players[c].flags = kNetHere;
            const int before = match.host().out.count;
            NetEvent event = netEvent(NetEventType::Hello);
            std::strcpy(event.text, "Back");
            event.from = static_cast<std::uint8_t>(c);
            hldata::detail::netApply(match, w, player, event);
            for (int n = before; n < match.host().out.count; ++n)
            {
                const NetEvent &said = match.host().out.at(static_cast<std::uint16_t>(match.host().out.first + n));
                if (said.type == NetEventType::Bye && said.a == c && said.v[0] == kNetRefuseKicked)
                    return false;
            }
            return true;
        };
        check(hello(2, 0xAABBCCDDu, 7), "a console is let in");
        netBan(match, 2);
        netHostLeave(match.host(), 2);
        check(!hello(3, 0xAABBCCDDu, 9), "sent away, it is not let back in, though it calls itself something new");
        check(hello(4, 0x11223344u, 7), "... and another console is, though it calls itself what that one did");
        netBan(match, 4);
        netHostLeave(match.host(), 4);
        check(hello(5, 0, 12), "online, a console is let in");
        netBan(match, 5);
        netHostLeave(match.host(), 5);
        check(!hello(5, 0, 12), "... and sent away, it is known by its token");
        for (int n = 0; n < 8; ++n)
            netBan(match, 6);
        check(hello(3, 0xAABBCCDDu, 9), "the host keeps the latest it sent away: the oldest are let back in");
    }

    /// A match on: a console the host holds no place for is told so; one back
    /// to its place is let in, its place moved to where the radio put it,
    /// and told the match as it stands once its map is up.
    void testComeBack()
    {
        NetMatch match;
        LogicWorld w;
        PlayerState player;
        netBegin(match, testLinks(), NetMatch::Role::Host, 0, "Host");
        auto said = [&](int before, NetEventType type, int a, int v0 = -1)
        {
            for (int n = before; n < match.host().out.count; ++n)
            {
                const NetEvent &e = match.host().out.at(static_cast<std::uint16_t>(match.host().out.first + n));
                if (e.type == type && e.a == a && (v0 < 0 || e.v[0] == v0))
                    return true;
            }
            return false;
        };
        auto hello = [&](int c)
        {
            netHostJoin(match.host(), c);
            match.host().players[c].flags = kNetHere;
            const int before = match.host().out.count;
            NetEvent event = netEvent(NetEventType::Hello);
            std::strcpy(event.text, "Back");
            event.from = static_cast<std::uint8_t>(c);
            hldata::detail::netApply(match, w, player, event);
            return !said(before, NetEventType::Bye, c, kNetRefuseMatchOn);
        };
        check(hello(2), "in the lobby, a console is let in");
        match.frags[2] = 5;
        match.deaths[2] = 2;
        match.profiles[2].model = 3;
        match.playing = true;
        match.strangers = 1u << 3;
        check(!hello(3), "a match on: a console with no place held is told so");
        match.strangers = 0;
        match.names[3][0] = 0;

        // Player 2's link lost, their place held; their console back as 3.
        netHostLeave(match.host(), 2);
        int before = match.host().out.count;
        netSwapSeats(match, 2, 3);
        check(std::strcmp(match.names[3], "Back") == 0 && match.frags[3] == 5 && match.deaths[3] == 2 &&
                  match.profiles[3].model == 3 && match.names[2][0] == 0 && match.frags[2] == 0,
              "a place moved: name, score and look go with it");
        check(said(before, NetEventType::Roster, 2) && said(before, NetEventType::Score, 3, 5),
              "... and everyone is told who is where");
        check(hello(3), "... and back to it, the console is let in");

        // Its map up: everyone's score, and what is taken.
        match.frags[0] = 4;
        match.taken[0].actor = 12;
        match.taken[0].ms = 9000;
        before = match.host().out.count;
        netCatchUp(match);
        check(said(before, NetEventType::Score, 0, 4) && said(before, NetEventType::Score, 3, 5) &&
                  said(before, NetEventType::Taken, kNetPlayers, 12),
              "come back: told the scores and what is taken");

        // A client told a match is on.
        NetMatch client;
        netBegin(client, testLinks(), NetMatch::Role::Client, 5, "New");
        client.me = 4;
        NetEvent no = netEvent(NetEventType::Bye, 4, kNetRefuseMatchOn);
        hldata::detail::netApply(client, w, player, no);
        check(client.refused == kNetRefuseMatchOn, "a console told a match is on is out, and knows why");
    }

    /// A console come back mid-match, loading its map: the stream goes on
    /// without it, past more events than the host can hold; heard again, it
    /// follows from there, and has what is said after.
    void testWaitless()
    {
        NetHost host;
        NetClient a, b;
        a.token = 11;
        b.token = 22;
        netHostJoin(host, 1);
        netHostJoin(host, 2);
        NetPlayer mine;
        std::uint8_t frame[kNetCmdBytes], reply[kNetReplyBytes];
        auto exchange = [&](NetClient &client, int who)
        {
            const int size = netHostWrite(host, mine, frame);
            netClientRead(client, frame, size);
            const int back = netClientWrite(client, mine, reply);
            netHostRead(host, who, reply, back);
        };
        // Both in step.
        for (int n = 0; n < 3; ++n)
        {
            exchange(a, 1);
            exchange(b, 2);
        }
        check(a.me == 1 && b.me == 2, "(both have their places)");
        NetEvent event;
        while (a.in.take(event) || b.in.take(event))
        {
        }
        // B loads: not waited for, while A takes 200 events.
        host.clients[2].waitless = true;
        int lost = host.out.lost;
        for (int n = 0; n < 200; ++n)
        {
            host.out.add(numbered(NetEventType::Shot, 0, n));
            exchange(a, 1);
            while (a.in.take(event))
            {
            }
        }
        check(host.out.lost == lost, "one loading is not waited for: nothing is lost for the rest");
        // B back: it follows from here, and has what is said now.
        const int back = netClientWrite(b, mine, reply);
        netHostRead(host, 2, reply, back);
        check(!host.clients[2].waitless, "heard again, it is waited for");
        host.out.add(numbered(NetEventType::Go, 0, 7));
        for (int n = 0; n < 3; ++n)
        {
            exchange(a, 1);
            exchange(b, 2);
        }
        bool go = false;
        while (b.in.take(event))
            go = go || (event.type == NetEventType::Go && event.v[0] == 7);
        check(go, "... and has what is said after");
        netHostWrite(host, mine, frame); // (what both have, forgotten)
        check(host.out.count == 0, "... and says it has it, as A does");
    }

    /// The scores of a teamplay match, as the host keeps them.
    void testTeamScore()
    {
        NetMatch match;
        netBegin(match, testLinks(), NetMatch::Role::Host, 0, "Host");
        for (int c = 1; c < 4; ++c)
        {
            netHostJoin(match.host(), c);
            match.host().players[c].flags = kNetHere;
        }
        match.rules.mode = kNetModeTeamplay;
        const int teams[4] = {1, 2, 1, 2};
        for (int p = 0; p < 4; ++p)
            match.profiles[p].team = static_cast<std::uint8_t>(teams[p]);
        hldata::detail::netScore(match, 1, 0); // 0 kills 1: across
        check(match.frags[0] == 1 && match.teamFrags[1] == 1 && match.teamFrags[2] == 0, "a kill: a frag, for the team");
        hldata::detail::netScore(match, 2, 0); // 0 kills 2: a teammate
        check(match.frags[0] == 0 && match.teamFrags[1] == 0 && match.deaths[2] == 1,
              "a teammate killed: a frag less for the killer, and for the team");
        hldata::detail::netScore(match, 3, 3); // a death by their own hand
        check(match.frags[3] == -1 && match.teamFrags[2] == -1, "a death by one's own hand: a frag less");
        hldata::detail::netScore(match, 3, 1); // 1 kills 3: a teammate
        check(match.frags[1] == -1 && match.teamFrags[2] == -2 && match.deaths[3] == 2, "... the other team's too");
        check(netTeammates(match, 0, 2) && !netTeammates(match, 0, 1) && !netTeammates(match, 0, 0),
              "teammates cannot hurt each other, without friendly fire");
        match.rules.flags |= kRuleFriendlyFire;
        check(!netTeammates(match, 0, 2), "... and can, with it");
        match.rules.mode = kNetModeDeathmatch;
        match.rules.flags = 0;
        check(!netTeammates(match, 0, 2), "... and in a free-for-all there are no teams");
    }

    void testMatchEnd()
    {
        NetMatch match;
        netBegin(match, testLinks(), NetMatch::Role::Host, 0, "Host");
        netHostJoin(match.host(), 1);
        match.host().players[1].flags = kNetHere;
        match.playing = true;

        // The last minute: said once, and not for a limit of one minute.
        match.minuteLimit = 1;
        check(!netLastMinute(match), "a limit of a minute has no last minute to warn of");
        match.minuteLimit = 5;
        match.playedMs = 4 * 60000 - 1;
        check(!netLastMinute(match), "not before the last minute");
        match.playedMs = 4 * 60000;
        check(netLastMinute(match), "the last minute begins");
        match.warned = true;
        check(!netLastMinute(match), "... and is said once");
        match.warned = false;

        // A kill: the weapon goes with it.
        match.mine.weapon = kWeaponShotgun;
        hldata::detail::netNotice(match, NetEventType::Died, 1, 0);
        check(match.noticeCount == 1 && match.notices[0].weapon == kWeaponShotgun, "a kill says what did it");
        hldata::detail::netNotice(match, NetEventType::Died, 1, 1);
        check(match.notices[1].weapon == 0, "... a death by one's own hand does not");
        hldata::detail::netNotice(match, NetEventType::Died, 0);
        check(match.notices[2].weapon == 0, "... nor a death by nobody");
        char line[40];
        netKillLine(line, sizeof(line), "Gordon", "Barney", kWeaponShotgun);
        check(std::strcmp(line, "Gordon killed Barney (shotgun)") == 0, "what a kill says");
        netKillLine(line, sizeof(line), "ABCDEFGHIJK", "abcdefghijk", kWeaponCrossbow);
        check(std::strcmp(line, "ABCDEFGHIJ killed abcdefghij (crossbow)") == 0, "the longest names cut; the words stay");
        netKillLine(line, sizeof(line), "A", "B", kWeaponNone);
        check(std::strcmp(line, "A killed B") == 0, "no weapon known: no weapon said");

        // The end: once, to everyone, and the scores stay as they were.
        hldata::detail::netScore(match, 1, 0);
        check(match.frags[0] == 1 && match.deaths[1] == 1, "a kill counts before the end");
        const int before = match.host().out.count;
        netEndMatch(match);
        check(match.over && match.host().out.count == before + 1, "END MATCH: over, and told to everyone");
        netEndMatch(match);
        check(match.host().out.count == before + 1, "... once");
        hldata::detail::netScore(match, 1, 0);
        hldata::detail::netScore(match, 0, 0);
        check(match.frags[0] == 1 && match.deaths[1] == 1 && match.deaths[0] == 0 && match.host().out.count == before + 1,
              "a death after the end changes nothing");
        check(!netLastMinute(match), "no warning once it is over");

        NetMatch client;
        netBegin(client, testLinks(), NetMatch::Role::Client, 7, "Client");
        client.playing = true;
        netEndMatch(client);
        check(!client.over, "only the host ends a match");
    }

    void testWinnerChooser()
    {
        NetFinal final;
        final.count = 3;
        final.order[0] = 2;
        final.order[1] = 0;
        final.order[2] = 1;
        final.rows[2].team = 1;
        final.rows[0].team = 2;
        final.rows[1].team = 2;
        check(netWinnerChooser(final, false) == 2, "the top player chooses");
        final.winnerTeam = 2;
        check(netWinnerChooser(final, true) == 0, "in teamplay, the top player of the winning team");
        final.rows[0].gone = true;
        check(netWinnerChooser(final, true) == 1, "... the next of them, if that one has left");
        final.rows[1].gone = true;
        check(netWinnerChooser(final, true) == 2, "... and all of them gone: whoever is first");
        final.winnerTeam = 0;
        check(netWinnerChooser(final, true) == 2, "teams level: the top player");
        final.rows[2].gone = true;
        check(netWinnerChooser(final, false) == -1, "nobody left: nobody");
    }

    void testFinalScores()
    {
        NetMatch match;
        netBegin(match, testLinks(), NetMatch::Role::Host, 0, "Host");
        for (int c = 1; c < 4; ++c)
        {
            netHostJoin(match.host(), c);
            match.host().players[c].flags = kNetHere;
        }
        const char *const names[4] = {"Ann", "Bob", "Cid", "Dee"};
        for (int p = 0; p < 4; ++p)
            std::strcpy(match.names[p], names[p]);
        match.playing = true;
        match.rules.totals = true;
        // Bob and Cid level on frags: the fewer deaths first.
        match.frags[1] = 5; match.deaths[1] = 3;
        match.frags[2] = 5; match.deaths[2] = 1;
        match.frags[0] = 2; match.frags[3] = -1;
        for (int n = 0; n < 3; ++n)
            hldata::detail::netCount(match, 3, 1);
        hldata::detail::netCount(match, 1, 2);
        hldata::detail::netCount(match, 2, 1);
        hldata::detail::netCount(match, 0, 0);
        hldata::detail::netCount(match, 0, kNetPlayers);
        netEndMatch(match);
        const NetFinal &final = match.final;
        check(final.count == 4 && final.order[0] == 2 && final.order[1] == 1 && final.order[2] == 0 && final.order[3] == 3,
              "the final scores: most frags first, then fewest deaths");
        char line[64];
        netFinalTitle(match, line, sizeof(line));
        check(std::strcmp(line, "Cid WINS") == 0, "the winner is named");
        check(final.mostKills == 1 && final.kills == 4 && final.longestStreak == 1 && final.streak == 3 &&
                  final.mostSuicides == 0 && final.suicides == 2,
              "the match's facts: kills, a streak broken by a death, deaths by one's own hand");
        netFinalFacts(final, line, sizeof(line));
        check(std::strcmp(line, "Kills Bob 4  Streak Bob 3  Suicides Ann 2") == 0, "... in a line");
        check(match.sessionFrags[2] == 5 && match.sessionDeaths[1] == 3, "the session's totals");

        // Who leaves stays, grey; the rest as they were.
        const std::uint16_t stamp = final.stamp;
        match.host().players[1].flags = 0;
        match.names[1][0] = 0;
        match.frags[1] = 0;
        hldata::detail::netFinalWatch(match);
        check(final.rows[1].gone && std::strcmp(final.rows[1].name, "Bob") == 0 && final.rows[1].frags == 5 &&
                  final.stamp != stamp && !final.rows[2].gone,
              "who leaves stays on the scores, greyed");
        // Who comes later is not on them.
        match.host().players[4].flags = kNetHere;
        hldata::detail::netFinalWatch(match);
        check(final.count == 4, "... who comes later is not on them");

        // A draw.
        NetMatch level;
        netBegin(level, testLinks(), NetMatch::Role::Host, 0, "Host");
        netHostJoin(level.host(), 1);
        level.host().players[1].flags = kNetHere;
        level.playing = true;
        netEndMatch(level);
        netFinalTitle(level, line, sizeof(line));
        check(std::strcmp(line, "A DRAW") == 0, "level on frags and deaths: a draw");
        netFinalFacts(level.final, line, sizeof(line));
        check(line[0] == 0, "... and nothing happened: no facts");

        // Teams.
        NetMatch teams;
        netBegin(teams, testLinks(), NetMatch::Role::Host, 0, "Host");
        netHostJoin(teams.host(), 1);
        teams.host().players[1].flags = kNetHere;
        teams.playing = true;
        teams.rules.mode = kNetModeTeamplay;
        teams.profiles[0].team = 1;
        teams.profiles[1].team = 2;
        teams.teamFrags[1] = 2;
        teams.teamFrags[2] = 7;
        netEndMatch(teams);
        netFinalTitle(teams, line, sizeof(line));
        check(teams.final.winnerTeam == 2 && std::strcmp(line, "TEAM 2 WINS") == 0, "the winning team");
    }

    int far(const fx *a, const fx *b)
    {
        fx d[3] = {a[0] - b[0], a[1] - b[1], a[2] - b[2]};
        return fxToInt(fxLength(d));
    }

    void testMatch(const char *dir)
    {
        Room room;
        static const char *const kNames[] = {"Host", "Anna", "Bob"};
        for (int n = 0; n < room.count; ++n)
        {
            room.c[n] = console(dir, "crossfire", n == 0 ? NetMatch::Role::Host : NetMatch::Role::Client, n, kNames[n]);
            if (!room.c[n])
            {
                check(false, "crossfire loads");
                return;
            }
            if (n > 0)
                netHostJoin(room.c[0]->match->host(), n);
        }
        check(room.c[0]->spawns.size() >= 4 && room.c[0]->model >= 0,
              "crossfire has its places to come in at, and the players' model");
        room.run(90);
        check(room.c[1]->match->me == 1 && room.c[2]->match->me == 2 && room.c[1]->match->playing,
              "each client is told by the host which player it is");

        // ---- everyone is seen by everyone, where they are
        bool seen = true, named = true, apart = true;
        for (int n = 0; n < room.count; ++n)
        {
            for (int p = 0; p < room.count; ++p)
            {
                if (p == n)
                    continue;
                const ActorState &actor = room.c[n]->other(p);
                // (Their middle, where the players' model has its origin.)
                const fx *middle = room.c[p]->player().origin;
                seen = seen && actor.active && actor.kind == static_cast<std::uint8_t>(ActorKind::Player) &&
                       far(actor.pos, middle) <= 2 && (actor.flags & kActorSolid) && actor.clip >= 0 &&
                       room.c[n]->g().actorBoxes[room.c[n]->match->firstActor + p].active;
                named = named && std::strcmp(room.c[n]->match->names[p], kNames[p]) == 0;
                apart = apart && far(room.c[n]->player().origin, room.c[p]->player().origin) > 100;
            }
        }
        check(seen, "each console sees the other two where they are, solid, in a clip of the players' model");
        check(named, "... and knows what they are called");
        check(apart, "they came in at different places");
        bool empty = true;
        for (int i = 0; i < room.c[1]->g().actors.count; ++i)
        {
            const ActorState &actor = room.c[1]->g().actorStates[i];
            empty = empty && (!actor.active || actor.kind == static_cast<std::uint8_t>(ActorKind::Item) ||
                              actor.kind == static_cast<std::uint8_t>(ActorKind::Furniture) ||
                              actor.kind == static_cast<std::uint8_t>(ActorKind::Player));
        }
        check(empty, "nobody of the map's own is in the match");

        // ---- a shot at the middle of one, where their body is drawn, hits
        {
            Console &shooter = *room.c[0];
            const int target = 1;
            // (Put where the host has a clear line to them, a hundred units off.)
            for (int k = 0; k < 8; ++k)
            {
                fx sine, cosine;
                fxSinCos(static_cast<std::uint16_t>(k * 8192), sine, cosine);
                const fx to[3] = {shooter.player().origin[0] + cosine * 100, shooter.player().origin[1] + sine * 100,
                                  shooter.player().origin[2]};
                if (!lineClear(shooter.g().logic.world[0], shooter.player().origin, to))
                    continue;
                for (int i = 0; i < 3; ++i)
                    room.c[target]->player().origin[i] = to[i];
                break;
            }
            room.run(30);
            const fx eye[3] = {shooter.player().origin[0], shooter.player().origin[1],
                               shooter.player().origin[2] + fxFromInt(28)};
            const ActorState &seenAt = shooter.other(target);
            fx dir[3] = {seenAt.pos[0] - eye[0], seenAt.pos[1] - eye[1], seenAt.pos[2] - eye[2]};
            const fx length = fxLength(dir);
            for (int i = 0; i < 3 && length > 0; ++i)
                dir[i] = static_cast<fx>((static_cast<std::int64_t>(dir[i]) << kFxShift) / length);
            if (lineClear(shooter.g().logic.world[0], eye, seenAt.pos))
            {
                const int health = room.c[target]->player().health;
                fireLine(shooter.g().logic, shooter.player(), eye, dir, 8192, 8, true, kMarkShot, nullptr);
                room.run(40);
                check(room.c[target]->player().health < health,
                      "a shot at a player's middle, where their body is drawn, hits them");
                room.c[target]->player().health = 100;
            }
            else
                std::printf("test_net: (no clear line from the host to a player: the shot at a middle not tried)\n");
        }

        // ---- a hit: claimed by the shooter, taken by the victim, once
        Console &anna = *room.c[1], &bob = *room.c[2], &host = *room.c[0];
        PlayerState expected = bob.player();
        playerHurt(expected, 30);
        monsterHurt(anna.g().logic, anna.match->firstActor + 2, 30, true, kHitBody);
        room.run(40);
        check(bob.player().health == expected.health && bob.player().health < 100,
              "Anna's shot on Bob, as her console sees him, hurts Bob on his own: once, and as much");
        check(host.player().health == 100 && anna.player().health == 100, "... and nobody else");
        // A blast near him, from her grenade.
        const int before = bob.player().health;
        fx blast[3] = {bob.player().origin[0] + fxFromInt(40), bob.player().origin[1], bob.player().origin[2]};
        radiusDamage(anna.g().logic, anna.player(), blast, 60, 200, -1);
        room.run(40);
        check(bob.player().health < before && bob.player().health > 0, "a blast of hers near him hurts him too");
        // The head: three times a bullet.
        expected = bob.player();
        playerHurt(expected, 10 * 3);
        monsterHurt(anna.g().logic, anna.match->firstActor + 2, 10, true, kHitHead);
        room.run(40);
        check(bob.player().health == expected.health, "a bullet in the head is three");

        // ---- a death: scored by the host, known to all; and back after a while
        const std::uint8_t spawnsBefore = bob.match->spawns;
        monsterHurt(anna.g().logic, anna.match->firstActor + 2, 500, true, kHitBody);
        room.run(45);
        check(bob.player().health <= 0, "enough of it kills him");
        bool scored = true;
        for (int n = 0; n < room.count; ++n)
            scored = scored && room.c[n]->match->frags[1] == 1 && room.c[n]->match->deaths[2] == 1 &&
                     room.c[n]->match->frags[2] == 0 && room.c[n]->match->frags[0] == 0;
        check(scored, "... a frag for Anna and a death for Bob, on every console");
        check(!(anna.other(2).flags & kActorSolid) && anna.match->pose[2] == kPoseDead,
              "... and he lies there, in nobody's way");
        // She goes on firing at him where he fell: none of it is his next life's.
        for (int n = 0; n < 6; ++n)
        {
            fx from[3] = {anna.player().origin[0], anna.player().origin[1], anna.player().origin[2]};
            const ActorState &body = anna.other(2);
            fx at[3] = {body.pos[0], body.pos[1], body.pos[2]};
            fx dir[3] = {at[0] - from[0], at[1] - from[1], at[2] - from[2]};
            const fx length = fxLength(dir);
            for (int i = 0; i < 3 && length > 0; ++i)
                dir[i] = static_cast<fx>((static_cast<std::int64_t>(dir[i]) << kFxShift) / length);
            fireLine(anna.g().logic, anna.player(), from, dir, 8192, 8, true, kMarkShot, nullptr);
            room.run(10);
        }

        bool told = false;
        for (int k = 0; k < host.match->noticeCount; ++k)
            told = told || (host.match->notices[k].type == NetEventType::Died && host.match->notices[k].who == 2 &&
                            host.match->notices[k].other == 1);
        check(told, "... and the host's screen can say who killed whom");
        room.run(120);
        check(bob.player().health == 100 && bob.match->spawns == static_cast<std::uint8_t>(spawnsBefore + 1) &&
                  (bob.player().inv.have & (1u << kWeaponGlock)) && bob.match->respawned,
              "three seconds on he is back, whole, with a pistol");
        check((anna.other(2).flags & kActorSolid) && anna.match->pose[2] != kPoseDead, "... and is seen to be");
        // A claim on his last life that only arrives now: not his to take.
        netSay(*anna.match, netEvent(NetEventType::Hit, 2, 40, spawnsBefore));
        room.run(30);
        check(bob.player().health == 100, "nothing his killer fired at his body, or at his last life, hurts him back here");
        // Falling to his death is nobody's frag.
        room.run(200); // (long past any blame)
        bob.player().health = 0;
        room.run(45);
        bool own = true;
        for (int n = 0; n < room.count; ++n)
            own = own && room.c[n]->match->frags[2] == -1 && room.c[n]->match->deaths[2] == 2 &&
                  room.c[n]->match->frags[1] == 1;
        check(own, "a death by nobody else costs him a frag, and gives nobody one");
        room.run(120);

        // ---- something to pick up, wanted by two at once
        int item = -1;
        for (int i = 0; i < host.g().actors.count && item < 0; ++i)
        {
            const ActorState &actor = host.g().actorStates[i];
            if (actor.active && actor.kind == static_cast<std::uint8_t>(ActorKind::Item) &&
                actor.item == static_cast<std::uint8_t>(ItemKind::Shotgun))
                item = i;
        }
        check(item >= 0, "crossfire has a shotgun lying about");
        if (item >= 0)
        {
            for (Console *who : {&anna, &bob})
            {
                for (int i = 0; i < 3; ++i)
                    who->player().origin[i] = host.g().actorStates[item].pos[i];
                who->player().origin[2] += fxFromInt(36);
            }
            room.run(40);
            const bool hers = (anna.player().inv.have & (1u << kWeaponShotgun)) != 0;
            const bool his = (bob.player().inv.have & (1u << kWeaponShotgun)) != 0;
            check(hers != his, "two reach for one shotgun: one of them has it, and only one");
            bool gone = true;
            for (int n = 0; n < room.count; ++n)
                gone = gone && !room.c[n]->g().actorStates[item].active;
            check(gone, "... and it is gone from where it lay, on every console");
            // (They stand on it still: it is theirs again the moment it is back. Away.)
            anna.player().origin[0] += fxFromInt(200);
            bob.player().origin[0] -= fxFromInt(200);
            room.run(kNetWeaponBackMs / 33 - 60);
            bool still = true;
            for (int n = 0; n < room.count; ++n)
                still = still && !room.c[n]->g().actorStates[item].active;
            check(still, "... for twenty seconds");
            room.run(120);
            bool back = true;
            for (int n = 0; n < room.count; ++n)
                back = back && room.c[n]->g().actorStates[item].active;
            check(back, "... and then it is back, for all of them");
        }

        // ---- a long jump module: one, worn by who takes it, back in 30 s
        int jump = -1;
        for (int i = 0; i < host.g().actors.count && jump < 0; ++i)
        {
            const ActorState &actor = host.g().actorStates[i];
            if (actor.active && actor.kind == static_cast<std::uint8_t>(ActorKind::Item) &&
                actor.item == static_cast<std::uint8_t>(ItemKind::LongJump))
                jump = i;
        }
        check(jump >= 0, "crossfire has a long jump module lying about, as itself");
        if (jump >= 0)
        {
            Arsenal kit;
            anna.player().arsenal = &kit;
            for (int i = 0; i < 3; ++i)
                anna.player().origin[i] = host.g().actorStates[jump].pos[i];
            anna.player().origin[2] += fxFromInt(36);
            room.run(40);
            check((kit.have & kArsenalLongJump) != 0, "... she takes it, and wears it");
            anna.player().origin[0] += fxFromInt(200);
            room.run(kNetWeaponBackMs / 33 + 60);
            bool still = true;
            for (int n = 0; n < room.count; ++n)
                still = still && !room.c[n]->g().actorStates[jump].active;
            check(still, "... it is not back with the weapons, at twenty seconds");
            room.run((kNetItemBackMs - kNetWeaponBackMs) / 33);
            bool back = true;
            for (int n = 0; n < room.count; ++n)
                back = back && room.c[n]->g().actorStates[jump].active;
            check(back, "... but with the batteries, at thirty");
            anna.player().arsenal = nullptr;
        }

        // ---- the map's machinery: used by one, moves for all
        int door = -1, trigger = -1;
        for (int i = 0; i < host.g().logic.recordCount; ++i)
        {
            const LogicRecord &record = host.g().logic.records[i];
            const auto kind = static_cast<LogicKind>(record.kind);
            if (door < 0 && (kind == LogicKind::Door || kind == LogicKind::Button) && record.brush != kNoBrush &&
                host.g().logic.states[i].move == MoveState::AtBottom && !host.g().logic.states[i].dead)
                door = i;
            if (trigger < 0 && kind == LogicKind::TriggerMultiple && !(record.flags & kLogicNoPlayer) &&
                host.g().logic.states[i].timer < 0 && !host.g().logic.states[i].dead)
                trigger = i;
        }
        check(door >= 0, "crossfire has a door or a button");
        if (door >= 0)
        {
            logicUse(bob.g().logic, bob.player(), door, -1, kUseSet);
            netUsed(*bob.match, door);
            const bool went = bob.g().logic.states[door].move != MoveState::AtBottom;
            room.run(20);
            bool all = went;
            for (int n = 0; n < room.count; ++n)
                all = all && (room.c[n]->g().logic.states[door].move != MoveState::AtBottom ||
                              room.c[n]->g().logic.states[door].timer >= 0);
            check(!went || all, "what Bob uses goes on every console");
        }
        if (trigger >= 0)
        {
            const LogicRecord &record = host.g().logic.records[trigger];
            for (int i = 0; i < 3; ++i)
                anna.player().origin[i] = fxFromInt((record.mins[i] + record.maxs[i]) / 2);
            room.run(12);
            bool all = true;
            for (int n = 0; n < room.count; ++n)
                all = all && (room.c[n]->g().logic.states[trigger].timer >= 0 || room.c[n]->g().logic.states[trigger].dead);
            check(all, "a trigger Anna walks into fires on every console, by where each sees her");
        }

#if HLDS_WITH(OPFOR)
        // ---- a shock bolt's glow shell, as HlOpforShock gives it on Bob as
        // Anna's console sees him: his console is told with the hit, and
        // tells the others; gone everywhere once it has run out.
        anna.other(2).shellMs.value = 1500;
        monsterHurt(anna.g().logic, anna.match->firstActor + 2, 1, true, kHitBody);
        room.run(30);
        check(bob.match->shellMs > 0 && bob.match->shellMs <= 1500 && (bob.match->mine.flags & kNetShocked) != 0,
              "a shock bolt's shell on Bob, as Anna's console sees him, is on his own console");
        check(host.other(2).shellMs.value != 0 && anna.other(2).shellMs.value != 0, "... and seen on the others'");
        room.run(80);
        check(bob.match->shellMs == 0 && (bob.match->mine.flags & kNetShocked) == 0 && host.other(2).shellMs.value == 0 &&
                  anna.other(2).shellMs.value == 0,
              "... and gone from all of them once it has run out");
#endif

        // ---- someone leaves
        bob.gone = true;
        netHostLeave(host.match->host(), 2);
        room.run(60);
        check(!host.other(2).active && !anna.other(2).active && !host.g().actorBoxes[host.match->firstActor + 2].active,
              "Bob leaves: he is gone from the others' maps");
        const int health = anna.player().health;
        monsterHurt(host.g().logic, host.match->firstActor + 1, 20, true, kHitBody);
        room.run(40);
        check(anna.player().health < health, "... and the match goes on between those who stay");
        check(host.match->host().out.lost == 0 && anna.match->client().out.lost == 0, "nothing was ever dropped for want of room");

        // ---- the end
        host.match->fragLimit = 1; // (Anna has one already)
        room.run(40);
        check(host.match->over && anna.match->over, "the frag limit reached, the match is over for everyone");
    }

    /// A teamplay match on crossfire, four of them: the rules said before it
    /// begins, and played.
    /// A player who dies leaves a box of what they held, which anyone takes
    /// once it is down, and which is gone after two minutes.
    void testBoxes(const char *dir)
    {
        Room room;
        static const char *const kNames[] = {"Host", "Anna", "Bob"};
        for (int n = 0; n < room.count; ++n)
        {
            room.c[n] = console(dir, "crossfire", n == 0 ? NetMatch::Role::Host : NetMatch::Role::Client, n, kNames[n]);
            if (!room.c[n])
                return;
            if (n > 0)
                netHostJoin(room.c[0]->match->host(), n);
        }
        room.run(90);
        Console &host = *room.c[0], &anna = *room.c[1], &bob = *room.c[2];
        bool pooled = true;
        for (int n = 0; n < room.count; ++n)
            pooled = pooled && room.c[n]->match->boxCount == kNetBoxes && room.c[n]->match->boxFirst >= 0 &&
                     room.c[n]->match->boxFirst == host.match->boxFirst &&
                     !room.c[n]->g().actorStates[room.c[n]->match->boxFirst].active;
        check(pooled, "boxes: crossfire keeps its boxes for the dead, asleep, the same on every console");
        if (!pooled)
            return;
        const int first = host.match->boxFirst;

        // ---- Bob dies with his MP5 in hand, running: the box is thrown on
        PlayerState &him = bob.player();
        him.inv.have |= static_cast<std::uint8_t>(1u << kWeaponMp5);
        him.inv.current = kWeaponMp5;
        him.inv.clipMp5 = 23;
        him.inv.ammo9mm = 120;
        him.inv.ammoAr = 3;
        const fx diedAt[3] = {him.origin[0], him.origin[1], him.origin[2]};
        him.velocity[0] = fxFromInt(200);
        him.health = 0;
        room.run(45);
        bool left = true;
        for (int n = 0; n < room.count; ++n)
        {
            const ActorState &box = room.c[n]->g().actorStates[first];
            left = left && box.active && box.gun == kWeaponMp5 && box.ammo == 23 && box.mood == 120 &&
                   box.bursts == 3 && !box.airborne;
        }
        check(left, "boxes: Bob's death leaves his MP5 in a box on every console, its rounds and grenades in it, down");
        const ActorState &hostBox = host.g().actorStates[first];
        bool together = true;
        for (int n = 1; n < room.count; ++n)
            together = together && far(room.c[n]->g().actorStates[first].pos, hostBox.pos) <= 1;
        check(together, "boxes: ... where it lies the same on every console");
        check(hostBox.pos[2] < diedAt[2] && hostBox.pos[0] > diedAt[0] + fxFromInt(8),
              "boxes: ... thrown on as he ran, and fallen to the floor");
        check(host.match->boxMs[0] > 0, "boxes: the host counts its time");
        // One who comes back is told of it.
        const int said = host.match->host().out.count;
        netCatchUp(*host.match);
        bool told = false;
        for (int k = said; k < host.match->host().out.count; ++k)
            told = told ||
                   host.match->host().out.at(static_cast<std::uint16_t>(host.match->host().out.first + k)).type ==
                       NetEventType::Box;
        check(told, "boxes: one who comes back is told of it");
        room.run(120); // (Bob is back)

        // ---- Anna, who has no MP5, takes it
        PlayerState &her = anna.player();
        takeWeapon(her, kWeaponMp5);
        her.inv.current = kWeaponGlock;
        her.inv.ammo9mm = 200;
        her.inv.ammoAr = 9;
        for (int i = 0; i < 3; ++i)
            her.origin[i] = hostBox.pos[i];
        her.origin[2] += fxFromInt(36);
        room.run(40);
        check(hasWeapon(her, kWeaponMp5) && her.inv.clipMp5 == 23 && her.inv.ammo9mm == 250 && her.inv.ammoAr == 10,
              "boxes: Anna takes his MP5 with its rounds, and what he carried, to as much as she may carry");
        check(her.inv.current == kWeaponMp5, "boxes: ... and has it out, heavier than her pistol");
        bool gone = true;
        for (int n = 0; n < room.count; ++n)
            gone = gone && !room.c[n]->g().actorStates[first].active;
        check(gone && host.match->boxMs[0] == 0, "boxes: ... and it is gone from every console, for good");
        her.origin[0] += fxFromInt(200); // (away)

        // ---- the host dies with a pistol; Anna, who has one, takes its rounds
        PlayerState &mine = host.player();
        mine.inv.current = kWeaponGlock;
        mine.inv.clipGlock = 11;
        mine.inv.ammo9mm = 40;
        mine.velocity[0] = 0;
        mine.health = 0;
        room.run(45);
        const ActorState &second = host.g().actorStates[first];
        check(second.active && anna.g().actorStates[first].active && second.gun == kWeaponGlock && second.ammo == 11 &&
                  second.mood == 40,
              "boxes: the host's own death leaves a box too, in the first free place");
        her.inv.ammo9mm = 100;
        for (int i = 0; i < 3; ++i)
            her.origin[i] = second.pos[i];
        her.origin[2] += fxFromInt(36);
        room.run(40);
        check(her.inv.ammo9mm == 100 + 40 + 11 && her.inv.clipGlock != 11,
              "boxes: a pistol to one who has one is its rounds, as what she carries");
        her.origin[0] += fxFromInt(200);
        room.run(120);

        // ---- one nobody takes is gone after its time
        bob.player().inv.current = kWeaponCrowbar;
        bob.player().health = 0;
        room.run(45);
        check(host.g().actorStates[first].active && bob.g().actorStates[first].active &&
                  host.g().actorStates[first].gun == kWeaponCrowbar,
              "boxes: a crowbar is left too");
        host.match->boxMs[0] = 100;
        room.run(20);
        gone = true;
        for (int n = 0; n < room.count; ++n)
            gone = gone && !room.c[n]->g().actorStates[first].active;
        check(gone, "boxes: two minutes on, a box nobody took is gone from every console");
    }

    /// A player at a mounted gun: the others see it theirs, turned where
    /// they turn it, and see and hear what it fires -- which hurts only as
    /// their console says.
    void testTanks(const char *dir, const char *map, int variant)
    {
        Room room;
        static const char *const kNames[] = {"Host", "Anna", "Bob"};
        for (int n = 0; n < room.count; ++n)
        {
            room.c[n] = console(dir, map, n == 0 ? NetMatch::Role::Host : NetMatch::Role::Client, n, kNames[n]);
            if (!room.c[n])
                return;
            if (n > 0)
                netHostJoin(room.c[0]->match->host(), n);
        }
        room.run(90);
        Console &anna = *room.c[1], &bob = *room.c[2];
        LogicWorld &hers = anna.g().logic;
        // Her hands on the first controls, as tankUse puts them there.
        int controls = -1, tank = -1;
        for (int i = 0; i < hers.recordCount && tank < 0; ++i)
        {
            if (hers.records[i].kind != static_cast<std::uint8_t>(LogicKind::TankControls))
                continue;
            for (int t = 0; t < hers.recordCount; ++t)
            {
                if (hers.records[t].kind == static_cast<std::uint8_t>(LogicKind::Tank) &&
                    hers.records[t].name == hers.records[i].target)
                {
                    controls = i;
                    tank = t;
                }
            }
        }
        const std::string what = std::string("tanks (") + map + "): ";
        check(tank >= 0 && static_cast<int>((hers.records[tank].extra[2] >> 29) & 3) == variant,
              (what + "the map has a gun at its controls, of its kind").c_str());
        if (tank < 0)
            return;
        hers.states[controls].bits = static_cast<std::uint32_t>(tank) + 1;
        for (int k = 0; k < 3; ++k)
            hers.states[controls].base[k] = anna.player().origin[k];
        hers.states[tank].phase = 1;
        hers.states[tank].timer = 0;
        const auto rest = static_cast<std::uint16_t>(hers.records[tank].extra[0]);
        const auto yaw = static_cast<std::uint16_t>(rest + 1500);
        auto frame = [&](bool attack)
        {
            tankControl(hers, anna.player(), yaw, -300, attack, 33);
            room.tick();
        };
        for (int n = 0; n < 40; ++n)
            frame(false);
        bool theirs = true;
        for (Console *who : {room.c[0].get(), &bob})
        {
            const LogicState &gun = who->g().logic.states[tank];
            theirs = theirs && gun.phase == 1 && static_cast<std::uint16_t>(gun.travel[0]) == yaw &&
                     who->match->tankOf[1] == tank + 1 &&
                     std::abs(static_cast<std::int16_t>(static_cast<std::uint16_t>(gun.bits) - yaw)) < 200;
        }
        check(theirs, (what + "the others see it hers, turned where she turns it").c_str());
        // Bob may not take it from her.
        {
            LogicWorld &his = bob.g().logic;
            const LogicRecord &c = his.records[controls];
            PlayerState at = bob.player();
            at.origin[0] = fxFromInt((c.mins[0] + c.maxs[0]) / 2);
            at.origin[1] = fxFromInt((c.mins[1] + c.maxs[1]) / 2);
            at.origin[2] = fxFromInt((c.mins[2] + c.maxs[2]) / 2) - at.viewHeight;
            const fx forward[3] = {kFxOne, 0, 0};
            tankUse(his, at, forward);
            check(tankManned(his) < 0, (what + "nobody else takes it while she has it").c_str());
        }
        // She fires: the others see it.
        auto seen = [&](Console &who)
        {
            int count = 0;
            for (const Effect &e : who.g().actors.effects)
                count += e.kind == (variant == kTankMortar ? kEffectBurst : kEffectTracer) && e.leftMs > 0;
            return count;
        };
        const int bobSaw = seen(bob);
        int most = 0;
        // (Fired at once, the next round not for seconds; through the host
        // to Bob some frames later.)
        for (int n = 0; n < 30; ++n)
        {
            frame(n < 6);
            const int now = seen(bob);
            most = now - bobSaw > most ? now - bobSaw : most;
        }
        check(most > 0, (what + "what she fires is seen on the others' consoles").c_str());
        // She walks away: let go, on every console.
        anna.player().origin[0] += fxFromInt(100);
        for (int n = 0; n < 30; ++n)
            frame(false);
        bool free = true;
        for (int n = 0; n < room.count; ++n)
            free = free && room.c[n]->g().logic.states[tank].phase == 0 && room.c[n]->match->tankOf[1] == 0;
        check(free, (what + "she lets go, and it is nobody's on any console").c_str());
    }

    /// op4cp_park's points to hold: its pictures on the screen cooked (four
    /// pieces of parkhud, at 0.4); in a match, the host's on every console
    /// -- grey once the map has begun, then a point taken shown in the
    /// colour of the team that took it -- and that team given a point for
    /// it each time the map's clock comes round.
    void testCapturePoints(const char *dir)
    {
        const std::string gearbox = std::string(dir) + "/../gearbox";
        if (!std::ifstream(gearbox + "/maps/op4cp_park.bsp"))
        {
            std::printf("test_net: no gearbox beside the game, op4cp_park's points not held\n");
            return;
        }
        check(netMapCtf("op4cp_park"), "op4cp_park: a match on it is Capture the Flag's");
        Room room;
        room.startWhenPlaced = false;
        static const char *const kNames[] = {"Host", "Anna", "Bob"};
        for (int n = 0; n < room.count; ++n)
        {
            room.c[n] = console(gearbox.c_str(), "op4cp_park", n == 0 ? NetMatch::Role::Host : NetMatch::Role::Client, n,
                                kNames[n]);
            if (!room.c[n])
            {
                check(false, "op4cp_park loads");
                return;
            }
            if (n == 0)
            {
                NetRules rules;
                rules.mode = kNetModeCtf;
                netSetRules(*room.c[0]->match, rules);
            }
            else
                netHostJoin(room.c[0]->match->host(), n);
        }
        const LogicWorld &w = room.c[0]->g().logic;
        int icons = 0, cells = 0, sized = 0;
        for (int r = 0; r < w.recordCount; ++r)
        {
            if (w.records[r].kind != static_cast<std::uint8_t>(LogicKind::HudIcon))
                continue;
            ++icons;
            const std::uint32_t e = w.records[r].extra[2];
            cells |= (e & 0xFF) < 8 ? 1 << (e & 0xFF) : 0x100;
            sized += ((e >> 8) & 0xFF) == 51 && ((e >> 16) & 0xFF) == 13;
        }
        check(icons == 12 && cells == 15 && sized == 12, "op4cp_park: its twelve pictures on the screen, in four cells, 51 by 13");
        room.run(120); // (the lobby: everyone)
        {
            // (The teams, now everyone is here.)
            NetRules rules = room.c[0]->match->rules;
            netSetRules(*room.c[0]->match, rules);
        }
        room.run(30);
        for (int n = 0; n < room.count; ++n)
        {
            room.c[n]->match->rules.mode = kNetModeCtf;
            hldata::detail::netCtfStart(*room.c[n]->match, room.c[n]->g().view);
        }
        room.startAll();
        // Five seconds in, the points nobody's: grey, in the game's four slots.
        room.run(200);
        constexpr std::uint32_t kGrey = 8 | 8 << 5 | 8 << 10;
        auto shownIn = [&](int n, int slot) -> int { return room.c[n]->match->iconShown[slot] - 1; };
        bool grey = true;
        for (int n = 0; n < room.count; ++n)
        {
            for (int slot : {0, 1, 3, 4})
                grey = grey && shownIn(n, slot) >= 0 && w.records[shownIn(n, slot)].extra[1] == kGrey &&
                       w.records[shownIn(n, slot)].extra[0] == static_cast<std::uint32_t>(slot);
            grey = grey && shownIn(n, 2) < 0 && shownIn(n, 5) < 0;
        }
        check(grey, "op4cp_park: once it has begun, every console shows its four points, grey");
        // Anna walks onto the first point (slot 0's): her team's.
        const int team = room.c[1]->match->profiles[1].team;
        int point = -1;
        for (int r = 0; r < w.recordCount && point < 0; ++r)
        {
            const LogicRecord &record = w.records[r];
            if (record.kind != static_cast<std::uint8_t>(LogicKind::CtfGeneric) || record.extra[0] != static_cast<std::uint32_t>(team) ||
                record.extra[1] != 0)
                continue;
            for (int i = 0; i < w.recordCount; ++i)
            {
                if (w.records[i].kind == static_cast<std::uint8_t>(LogicKind::HudIcon) && w.records[i].name == record.target &&
                    w.records[i].extra[0] == 0)
                    point = r;
            }
        }
        check((team == 1 || team == 2) && point >= 0, "op4cp_park: Anna on a team, and the first point has its trigger for it");
        if (point < 0)
            return;
        const LogicRecord &zone = w.records[point];
        PlayerState &anna = room.c[1]->player();
        const fx back[3] = {anna.origin[0], anna.origin[1], anna.origin[2]};
        for (int k = 0; k < 3; ++k)
            anna.origin[k] = fxFromInt((zone.mins[k] + zone.maxs[k]) / 2);
        room.run(30);
        for (int k = 0; k < 3; ++k)
            anna.origin[k] = back[k];
        room.run(30);
        const std::uint32_t colour = team == 1 ? (255 >> 3 | (128 >> 3) << 5) : (255 >> 3) << 5;
        bool held = true;
        for (int n = 0; n < room.count; ++n)
            held = held && shownIn(n, 0) >= 0 && w.records[shownIn(n, 0)].extra[1] == colour &&
                   w.records[shownIn(n, 0)].name == zone.target && shownIn(n, 1) >= 0 &&
                   w.records[shownIn(n, 1)].extra[1] == kGrey;
        check(held, "op4cp_park: the point she took is her team's colour on every console, the others still grey");
        // The map's clock comes round a minute in: a point for her team, on
        // every console; none for the other.
        room.run(1700);
        bool scored = true;
        for (int n = 0; n < room.count; ++n)
            scored = scored && room.c[n]->match->captures[team] == 1 && room.c[n]->match->captures[3 - team] == 0;
        char text[160];
        std::snprintf(text, sizeof(text), "op4cp_park: a minute in, her team has a point for it, the other none (host %d / %d)",
                      room.c[0]->match->captures[team], room.c[0]->match->captures[3 - team]);
        check(scored, text);
    }

    void testTeamMatch(const char *dir)
    {
        Room room;
        room.count = 4;
        room.startWhenPlaced = false;
        static const char *const kNames[] = {"Host", "Anna", "Bob", "Cleo"};
        std::uint8_t spray[kNetSprayBytes];
        for (int i = 0; i < kNetSprayBytes; ++i)
            spray[i] = static_cast<std::uint8_t>(i * 7);
        for (int n = 0; n < room.count; ++n)
        {
            room.c[n] = console(dir, "crossfire", n == 0 ? NetMatch::Role::Host : NetMatch::Role::Client, n, kNames[n]);
            if (!room.c[n])
            {
                check(false, "crossfire loads");
                return;
            }
            NetProfile profile;
            profile.top = static_cast<std::uint8_t>(n * 50);
            netSetProfile(*room.c[n]->match, profile, spray);
            if (n == 0)
            {
                NetRules rules;
                rules.mode = kNetModeTeamplay;
                rules.flags = kRuleWeaponsStay | kRuleAutoaim;
                rules.most = 8;
                netSetRules(*room.c[0]->match, rules);
            }
            else
                netHostJoin(room.c[0]->match->host(), n);
        }
        room.run(150); // (the lobby: everyone, their profiles, the teams)
        room.startAll();
        room.run(60);
        Console &host = *room.c[0];
        bool rules = true;
        for (int n = 0; n < room.count; ++n)
            rules = rules && room.c[n]->match->playing && room.c[n]->g().logic.weaponsStay.value &&
                    room.c[n]->g().logic.flatFalls.value && room.c[n]->g().logic.lampBanned.value &&
                    room.c[n]->g().logic.matchAutoaim.value == 1;
        check(rules, "every console plays by the host's rules: weapons stay, a flat fall, no lamp, autoaim");
        // Who is with whom.
        int shooter = 1, mate = -1, foe = -1;
        const int team = host.match->profiles[shooter].team;
        for (int p = 0; p < room.count; ++p)
        {
            if (p == shooter)
                continue;
            if (host.match->profiles[p].team == team && mate < 0)
                mate = p;
            else if (host.match->profiles[p].team != team && foe < 0)
                foe = p;
        }
        check(team != 0 && mate >= 0 && foe >= 0, "four on two teams: each has a teammate and two to fight");
        if (mate < 0 || foe < 0)
            return;
        Console &s = *room.c[shooter], &m = *room.c[mate], &f = *room.c[foe];
        monsterHurt(s.g().logic, s.match->firstActor + mate, 30, true, kHitBody);
        room.run(40);
        check(m.player().health == 100, "no friendly fire: a teammate's shot does not hurt");
        monsterHurt(s.g().logic, s.match->firstActor + foe, 30, true, kHitBody);
        room.run(40);
        check(f.player().health < 100, "... one of the other team's does");

        // ---- who the crosshair is on (the game's status line)
        {
            const ActorWorld &a = *s.g().logic.actors;
            bool named = true;
            int tried = 0;
            for (const int p : {mate, foe})
            {
                // (From 30 units off, on a side of them with no wall there.)
                const ActorState &body = a.states[s.match->firstActor + p];
                const fx sides[4][3] = {{kFxOne, 0, 0}, {-kFxOne, 0, 0}, {0, kFxOne, 0}, {0, -kFxOne, 0}};
                int side = -1;
                for (int k = 0; k < 4 && side < 0; ++k)
                {
                    const fx back[3] = {body.pos[0] - 30 * sides[k][0], body.pos[1] - 30 * sides[k][1], body.pos[2]};
                    side = traceShot(*s.g().logic.world, body.pos, back).fraction >= kFractionOne ? k : -1;
                }
                if (side < 0)
                    continue;
                ++tried;
                const fx *ahead = sides[side];
                const fx eye[3] = {body.pos[0] - 30 * ahead[0], body.pos[1] - 30 * ahead[1], body.pos[2]};
                const fx above[3] = {0, 0, kFxOne};
                named = named && netAimedPlayer(s.g().logic, *s.match, eye, ahead) == p &&
                        netAimedPlayer(s.g().logic, *s.match, eye, above) != p;
            }
            check(named && tried > 0, "the crosshair on a teammate or a foe names them, and not when it looks away");
            const ActorState &own = a.states[s.match->firstActor + shooter];
            const fx eye[3] = {own.pos[0] - fxFromInt(30), own.pos[1], own.pos[2]};
            const fx ahead[3] = {kFxOne, 0, 0};
            check(netAimedPlayer(s.g().logic, *s.match, eye, ahead) != shooter, "... never the player themselves");
        }

        // ---- weapons stay
        int item = -1;
        for (int i = 0; i < host.g().actors.count && item < 0; ++i)
        {
            const ActorState &actor = host.g().actorStates[i];
            if (actor.active && actor.kind == static_cast<std::uint8_t>(ActorKind::Item) &&
                actor.item == static_cast<std::uint8_t>(ItemKind::Shotgun))
                item = i;
        }
        if (item >= 0)
        {
            for (Console *who : {&s, &f})
            {
                for (int i = 0; i < 3; ++i)
                    who->player().origin[i] = host.g().actorStates[item].pos[i];
                who->player().origin[2] += fxFromInt(36);
            }
            room.run(60);
            const bool both = (s.player().inv.have & (1u << kWeaponShotgun)) && (f.player().inv.have & (1u << kWeaponShotgun));
            bool there = true;
            for (int n = 0; n < room.count; ++n)
                there = there && room.c[n]->g().actorStates[item].active;
            check(both && there, "weapons stay: two take one shotgun, both have it, and it is still there for all");
            const int ammo = s.player().inv.ammoBuck;
            room.run(90); // (still standing on it)
            check(s.player().inv.ammoBuck == ammo, "... and who has it does not take it again");
            s.player().origin[0] += fxFromInt(200);
            f.player().origin[0] -= fxFromInt(200);
        }

        // ---- a spray
        const fx eye[3] = {host.player().origin[0], host.player().origin[1], host.player().origin[2] + fxFromInt(28)};
        bool sprayed = false, missed = false, tested = false;
        for (int k = 0; k < 16 && !sprayed; ++k)
        {
            fx sine, cosine;
            fxSinCos(static_cast<std::uint16_t>(k * 4096), sine, cosine);
            const fx forward[3] = {cosine, sine, 0};
            sprayed = netSpray(*host.match, host.g().logic, host.player(), eye, forward);
        }
        if (!sprayed)
        {
            // (Nothing near that way: the floor, under their feet.)
            const fx down[3] = {0, 0, -kFxOne};
            sprayed = netSpray(*host.match, host.g().logic, host.player(), eye, down);
        }
        check(sprayed, "the host sprays on the wall it faces");
        room.run(40);
        bool seen = true;
        for (int n = 1; n < room.count; ++n)
            seen = seen && room.c[n]->match->sprays[0].active &&
                   far(room.c[n]->match->sprays[0].at, host.match->sprays[0].at) <= 1;
        check(seen, "... and every console has it on that wall");
        fx ahead[3] = {kFxOne, 0, 0};
        check(!netSpray(*host.match, host.g().logic, host.player(), eye, ahead), "... and not again so soon");
        room.run(kNetSprayWaitMs / 33 + 10);
        // Into the air: a way with nothing within reach, if there is one here.
        for (int k = 0; k < 16 && !tested; ++k)
        {
            fx sine, cosine;
            fxSinCos(static_cast<std::uint16_t>(k * 4096), sine, cosine);
            const fx forward[3] = {cosine, sine, 0};
            fx to[3];
            for (int i = 0; i < 3; ++i)
                to[i] = eye[i] + forward[i] * kNetSprayReach;
            if (hldata::detail::pointTrace(*host.g().logic.world, eye, to).hit)
                continue;
            tested = true;
            missed = !netSpray(*host.match, host.g().logic, host.player(), eye, forward);
        }
        check(!tested || missed, "nothing is sprayed on the air");
        check(host.match->host().out.lost == 0, "nothing was dropped for want of room");
    }

    /// Six on crossfire, the host's frames every other tick: they still see
    /// each other, and a death is scored on every console.
    void testHalfRate(const char *dir)
    {
        Room room;
        room.count = 6;
        room.halfRate = true;
        for (int n = 0; n < room.count; ++n)
        {
            char name[kNetTextBytes];
            std::snprintf(name, sizeof(name), "P%d", n);
            room.c[n] = console(dir, "crossfire", n == 0 ? NetMatch::Role::Host : NetMatch::Role::Client, n, name);
            if (!room.c[n])
            {
                check(false, "crossfire loads");
                return;
            }
            if (n > 0)
                netHostJoin(room.c[0]->match->host(), n);
        }
        room.run(150);
        bool seen = true;
        for (int n = 0; n < room.count; ++n)
            for (int p = 0; p < room.count; ++p)
                seen = seen && (p == n || (room.c[n]->other(p).active &&
                                           far(room.c[n]->other(p).pos, room.c[p]->player().origin) < 60));
        check(seen, "six at half the rate: each sees the other five where they are");
        monsterHurt(room.c[1]->g().logic, room.c[1]->match->firstActor + 5, 500, true, kHitBody);
        room.run(60);
        bool scored = true;
        for (int n = 0; n < room.count; ++n)
            scored = scored && room.c[n]->match->frags[1] == 1 && room.c[n]->match->deaths[5] == 1;
        check(scored, "... and a death is scored on every console");
    }
} // namespace

namespace
{
    /// Opposing Force's matches: a map's own start (game_player_equip):
    /// op4_meanie's pistol, wrench and grapple, and its long jump -- and not
    /// the crowbar; and the displacer.
    void testOpForMatch(const char *dir)
    {
        const std::string gearbox = std::string(dir) + "/../gearbox";
        if (!std::ifstream(gearbox + "/maps/op4_meanie.bsp"))
        {
            std::printf("test_net: no gearbox beside the game, op4_meanie not played\n");
            return;
        }
        auto c = console(gearbox.c_str(), "op4_meanie", NetMatch::Role::Client, 1, "Equip");
        if (c == nullptr)
            return;
        int equips = 0;
        for (int r = 0; r < c->g().logic.recordCount; ++r)
            equips += c->g().logic.records[r].kind == static_cast<std::uint8_t>(LogicKind::PlayerEquip) &&
                      c->g().logic.records[r].auxCount == 4;
        Arsenal ars{};
        c->player().arsenal = &ars;
        c->player().inv.armor = 0;
        netStart(*c->match, c->g().logic, c->player(), static_cast<int>(c->g().view.actorCount), c->model,
                 c->spawns.data(), static_cast<int>(c->spawns.size()), 5u);
        const PlayerState &p = c->player();
        check(equips == 1 && hasWeapon(p, kWeaponGlock) && hasWeapon(p, kWeaponPipeWrench) &&
                  hasWeapon(p, kWeaponGrapple) && !hasWeapon(p, kWeaponCrowbar) && p.inv.armor == 0 &&
                  (ars.have & kArsenalLongJump) && hasWeapon(p, p.inv.current),
              "op4_meanie's start: its pistol, wrench, grapple and long jump, no crowbar; one of them in hand");

        // The displacer in a match: its ball on another player sends them
        // to a place players come in at -- told by the one it was let go
        // by, done by their own console; its other fire sends its own
        // player to one.
        Game &g = c->g();
        auto atSpot = [&](const PlayerState &who)
        {
            for (const NetSpawn &spot : c->spawns)
            {
                if (who.origin[0] == spot.pos[0] && who.origin[1] == spot.pos[1] &&
                    who.origin[2] >= spot.pos[2] && who.origin[2] <= spot.pos[2] + kFxOne)
                    return true;
            }
            return false;
        };
        c->match->playing = true;
        c->match->me = 1; // (no host here to give it a place: as if it had)
        c->player().origin[0] = fxFromInt(4000);
        NetEvent away = netEvent(NetEventType::Away, c->match->me, static_cast<std::uint8_t>(c->match->spawns + 1));
        away.from = 0;
        hldata::detail::netApply(*c->match, g.logic, c->player(), away);
        const bool stayed = c->player().origin[0] == fxFromInt(4000);
        away.v[0] = c->match->spawns;
        hldata::detail::netApply(*c->match, g.logic, c->player(), away);
        check(stayed && atSpot(c->player()),
              "the displacer's ball, told of: this life sent to a place players come in at (not a life before)");
        ActorState &other = g.actorStates[c->match->firstActor + 0];
        other.active = true;
        other.kind = static_cast<std::uint8_t>(ActorKind::Player);
        other.health = kNetActorHealth;
        other.flags = kActorSolid;
        Projectile ball{};
        ball.active = true;
        ball.kind = kShotDisplacer;
        for (int i = 0; i < 3; ++i)
            ball.pos[i] = other.pos[i];
        hldata::opfor::displacer::detail::land(g.logic, c->player(), ball, c->match->firstActor + 0);
        check((other.flags & kActorSentAway) != 0 && other.health == kNetActorHealth,
              "... and, let go, it marks the other player it met, unhurt, for their console to send away");
        c->player().origin[0] = fxFromInt(4000);
        check(hldata::opfor::displacer::away(g.logic, c->player()) && atSpot(c->player()),
              "its other fire, in a match: to a place players come in at");

        // The knife in a match: a blow at another player from behind (they
        // face the way it goes) does a hundred times as much; from in
        // front, its own.
        {
            g.actors.shared = true;
            other.flags = kActorSolid;
            other.mood = 0;
            other.ai = 0;
            PlayerState &me = c->player();
            me.health = 100;
            const fx eye[3] = {me.origin[0], me.origin[1], me.origin[2] + fxFromInt(28)};
            const fx forward[3] = {kFxOne, 0, 0};
            for (int i = 0; i < 3; ++i)
                other.pos[i] = eye[i];
            other.pos[0] += fxFromInt(30);
            auto stab = [&](std::uint16_t yaw) -> int
            {
                other.yaw = yaw;
                other.health = kNetActorHealth;
                WeaponState weapon;
                hldata::opfor::knife::tick(g.logic, me, weapon, eye, forward, true, false, 16);
                g.drain();
                return kNetActorHealth - other.health;
            };
            const int behind = stab(0), front = stab(32768), side = stab(16384 + 1000);
            const int whole = skillOpfor(skillLevelOf(g.logic)).plrKnife;
            char text[160];
            std::snprintf(text, sizeof(text), "the knife in a match: %d from behind, %d from in front, %d from the side (of %d)",
                          behind, front, side, whole);
            check(behind == whole * 100 && front == whole && side == whole, text);
            g.actors.shared = false;
            check(stab(0) == whole, "... and alone, its own from behind too");
        }

        // A penguin in a match goes for the other players as well, as the
        // game's goes for any player: let go beside one, it bites; not one
        // who is down, nor outside a match (where only what fights is its).
        {
            PlayerState &me = c->player();
            me.origin[0] += fxFromInt(3000); // (out of its way)
            auto bitten = [&](bool match, bool up) -> int
            {
                g.actors.shared = match;
                other.flags = up ? kActorSolid : 0;
                other.health = kNetActorHealth;
                for (Projectile &shot : g.actors.shots)
                    shot.active = false;
                const fx at[3] = {other.pos[0] - fxFromInt(24), other.pos[1], other.pos[2]};
                const fx still[3] = {0, 0, 0};
                if (Projectile *shot = projectileAdd(g.actors, kShotPenguin, at, still, hldata::opfor::penguin::kLifeMs))
                    shot->sprite = 0; // (as the weapon lets it go)
                for (int t = 0; t < 6; ++t)
                {
                    monstersTick(g.logic, me, 33);
                    g.drain();
                }
                return kNetActorHealth - other.health;
            };
            const int matchUp = bitten(true, true), matchDown = bitten(true, false), alone = bitten(false, true);
            char text[160];
            std::snprintf(text, sizeof(text), "a penguin in a match bites another player (%d), not one down (%d), nor alone (%d)",
                          matchUp, matchDown, alone);
            check(matchUp > 0 && matchDown == 0 && alone == 0, text);
            g.actors.shared = false;
        }

        // The grapple in a match holds another player, as the game's: it
        // pulls the player to them, bites them up close, and the other
        // trigger alone lets go. Alone, it lets go of them at once.
        {
            PlayerState &me = c->player();
            me.origin[0] -= fxFromInt(3000);
            me.health = 100;
            for (int i = 0; i < 3; ++i)
                me.velocity[i] = 0;
            const fx eye[3] = {me.origin[0], me.origin[1], me.origin[2] + fxFromInt(28)};
            const fx forward[3] = {kFxOne, 0, 0}, right[3] = {0, -kFxOne, 0}, up[3] = {0, 0, kFxOne};
            for (int i = 0; i < 3; ++i)
                other.pos[i] = eye[i];
            other.pos[0] += fxFromInt(45); // (a wall is not far beyond)
            other.flags = kActorSolid;
            other.health = kNetActorHealth;
            auto shoot = [&](bool match, WeaponState &weapon)
            {
                g.actors.shared = match;
                for (int t = 0; t < 30 && weapon.loading != hldata::opfor::grapple::kStuck; ++t)
                {
                    hldata::opfor::grapple::tick(g.logic, me, weapon, eye, forward, right, up, true, false, 33);
                    if (t > 12 && weapon.loading == hldata::opfor::grapple::kOff)
                        break;
                }
            };
            WeaponState held;
            shoot(true, held);
            const bool stuck = held.loading == hldata::opfor::grapple::kStuck &&
                               held.swingMiss == hldata::opfor::grapple::kMedium && held.retryMs == c->match->firstActor;
            const bool pulled = me.velocity[0] > 0;
            const fx nearEye[3] = {other.pos[0] - fxFromInt(40), eye[1], eye[2]};
            for (int t = 0; t < 20; ++t)
                hldata::opfor::grapple::tick(g.logic, me, held, nearEye, forward, right, up, true, false, 33);
            g.drain();
            const int bitten = kNetActorHealth - other.health;
            hldata::opfor::grapple::tick(g.logic, me, held, nearEye, forward, right, up, false, true, 33);
            const bool letGo = held.loading == hldata::opfor::grapple::kOff;
            WeaponState alone;
            shoot(false, alone);
            const int damage = skillOpfor(skillLevelOf(g.logic)).plrGrapple;
            char text[200];
            std::snprintf(text, sizeof(text),
                          "the grapple in a match holds another player (%d), pulls the player to them (%d), bites (%d of "
                          "%d), lets go on the other trigger (%d); alone, not held (%d)",
                          stuck, pulled, bitten, damage, letGo, alone.loading);
            check(stuck && pulled && bitten >= damage && bitten % damage == 0 && letGo &&
                      alone.loading == hldata::opfor::grapple::kOff,
                  text);
            g.actors.shared = false;
        }
    }

    /// Opposing Force's Capture the Flag maps, as cooked: op4ctf_hairball's
    /// flags and their stands, each team's (as the map numbers them), its
    /// places to come in at and to put power-ups at, its five power-ups,
    /// and its own rules.
    void testCtfCook(const char *dir)
    {
        const std::string gearbox = std::string(dir) + "/../gearbox";
        if (!std::ifstream(gearbox + "/maps/op4ctf_hairball.bsp"))
        {
            std::printf("test_net: no gearbox beside the game, op4ctf_hairball not cooked\n");
            return;
        }
        auto c = console(gearbox.c_str(), "op4ctf_hairball", NetMatch::Role::Host, 0, "Ctf");
        if (c == nullptr)
            return;
        const LevelView &v = c->g().view;
        int flags[3] = {}, bases[3] = {}, powerups = 0;
        for (std::uint32_t i = 0; i < v.actorCount; ++i)
        {
            const ActorRecord &actor = v.actors[i];
            const std::uint32_t team = actor.item & kCtfTeamMask;
            if (actor.kind == static_cast<std::uint8_t>(ActorKind::CtfFlag) && team <= 2)
                ++flags[team];
            if (actor.kind == static_cast<std::uint8_t>(ActorKind::CtfBase) && team <= 2)
                ++bases[team];
            const std::uint32_t item = actor.item & 0xFF;
            if (actor.kind == static_cast<std::uint8_t>(ActorKind::Item) &&
                item >= static_cast<std::uint32_t>(ItemKind::CtfRegeneration) &&
                item <= static_cast<std::uint32_t>(ItemKind::CtfAccelerator))
                powerups |= 1 << (item - static_cast<std::uint32_t>(ItemKind::CtfRegeneration));
        }
        int spawns[3] = {}, powerupSpawns = 0, detect = 0;
        std::uint32_t rules = 0, most = 0;
        for (std::uint32_t e = 0; e < v.entityCount; ++e)
        {
            const EntityRecord &entity = v.entities[e];
            if (entity.classId == static_cast<std::uint16_t>(EntityClass::CtfSpawn) && entity.flags <= 2)
                ++spawns[entity.flags];
            powerupSpawns += entity.classId == static_cast<std::uint16_t>(EntityClass::CtfPowerupSpawn);
            if (entity.classId == static_cast<std::uint16_t>(EntityClass::CtfDetect))
            {
                ++detect;
                rules = entity.reserved[0];
                most = entity.flags;
            }
        }
        check(flags[1] == 1 && flags[2] == 1 && flags[0] == 0 && bases[1] == 1 && bases[2] == 1 && bases[0] == 0,
              "op4ctf_hairball: a flag and a stand of each team's");
        check(spawns[1] + spawns[2] + spawns[0] == 12 && spawns[1] > 0 && spawns[2] > 0 && powerupSpawns == 5,
              "... its twelve places to come in at, each team's, and five for power-ups");
        check(powerups == 0x1F, "... its five power-ups, one of each");
        check(detect == 1 && rules == (30u | 30u << 16) && most == 10,
              "... and its rules: a flag home after 30 s, a power-up back after 30, ten captures win");
    }

    // Capture the Flag decided by the map; a life begun at a place of the
    // player's team, with what the map gives that team.
    void testCtfPlay(const char *dir)
    {
        const std::string gearbox = std::string(dir) + "/../gearbox";
        check(netMapCtf("op4ctf_power") && netMapCtf("op4cp_park") && !netMapCtf("op4_meanie") && !netMapCtf("crossfire"),
              "Capture the Flag: the maps made for it, op4ctf_* and op4cp_*, and no others");
        NetRules rules;
        rules.mode = kNetModeCtf;
        check(rules.teams() && rules.ctf(), "... is played in two teams");
        // Each team seen as its own: a choice of the team's kept, any other
        // the team's at its place.
        const GameId was = activeGame;
        activeGame = kGameOpFor;
        check(characterTotal() == kCharacterCount + 4 && std::strcmp(characterFile(kCharacterCount), "ctf_barney") == 0 &&
                  std::strcmp(characterFile(kCharacterCount + 3), "ctf_scientist") == 0,
              "Opposing Force's characters: the profile's, then its teams' own four");
        check(ctfCharacter(2, 1) == 2 && ctfCharacter(7, 1) == 7 && ctfCharacter(0, 1) == kCharacterCount &&
                  ctfCharacter(0, 2) == 0 && ctfCharacter(2, 2) == 5 && ctfCharacter(4, 0) == 4,
              "... Black Mesa keeps a cleansuit or Otis, Shephard on it is its Barney; Opposing Force keeps him");
        {
            NetMatch seen;
            seen.rules.mode = kNetModeCtf;
            seen.profiles[1].model = 0;
            seen.profiles[1].team = 1;
            const int ctf = netCharacter(seen, 1);
            seen.rules.mode = kNetModeTeamplay;
            check(ctf == kCharacterCount && netCharacter(seen, 1) == 0, "... and only in Capture the Flag");
        }
        activeGame = was;
        if (!std::ifstream(gearbox + "/maps/op4ctf_power.bsp"))
        {
            std::printf("test_net: no gearbox beside the game, op4ctf_power not played\n");
            return;
        }
        auto c = console(gearbox.c_str(), "op4ctf_power", NetMatch::Role::Client, 1, "Ctf");
        if (c == nullptr)
            return;
        int teamEquips[3] = {};
        for (int r = 0; r < c->g().logic.recordCount; ++r)
        {
            const LogicRecord &record = c->g().logic.records[r];
            if (record.kind == static_cast<std::uint8_t>(LogicKind::PlayerEquip) && record.extra[1] <= 2)
                ++teamEquips[record.extra[1]];
        }
        check(teamEquips[1] == 1 && teamEquips[2] == 1 && teamEquips[0] == 0,
              "op4ctf_power: what each team starts with, by its game_team_master");
        Arsenal ars{};
        c->player().arsenal = &ars;
        for (int team = 1; team <= 2; ++team)
        {
            c->match->rules.mode = kNetModeCtf;
            for (int p = 0; p < kNetPlayers; ++p)
                c->match->profiles[p].team = static_cast<std::uint8_t>(team);
            netStart(*c->match, c->g().logic, c->player(), static_cast<int>(c->g().view.actorCount), c->model,
                     c->spawns.data(), static_cast<int>(c->spawns.size()), 5u + static_cast<unsigned>(team));
            const PlayerState &p = c->player();
            bool ours = false;
            for (const NetSpawn &spot : c->spawns)
            {
                ours = ours || (spot.team == team && p.origin[0] == spot.pos[0] && p.origin[1] == spot.pos[1] &&
                                p.origin[2] >= spot.pos[2] && p.origin[2] <= spot.pos[2] + kFxOne);
            }
            check(ours, team == 1 ? "a Black Mesa player comes in at one of Black Mesa's places"
                                  : "an Opposing Force player at one of its own");
            check(hasWeapon(p, kWeaponGrapple) && hasWeapon(p, kWeaponCrowbar) == (team == 1) &&
                      hasWeapon(p, kWeaponKnife) == (team == 2),
                  team == 1 ? "... with Black Mesa's crowbar, not the knife" : "... with its knife, not the crowbar");
        }
    }

    // Capture the Flag's flags, as the host has them: taken by an enemy,
    // captured at home, dropped where their carrier dies, home again after
    // the map's time; and a console hearing it all comes to the same.
    void testCtfFlags(const char *dir)
    {
        const std::string gearbox = std::string(dir) + "/../gearbox";
        if (!std::ifstream(gearbox + "/maps/op4ctf_hairball.bsp"))
        {
            std::printf("test_net: no gearbox beside the game, op4ctf_hairball's flags not played\n");
            return;
        }
        auto c = console(gearbox.c_str(), "op4ctf_hairball", NetMatch::Role::Host, 0, "Host");
        auto heard = console(gearbox.c_str(), "op4ctf_hairball", NetMatch::Role::Client, 1, "Client");
        if (c == nullptr || heard == nullptr)
            return;
        NetMatch &m = *c->match;
        // (As NetGame::mapLoaded sets them.)
        for (NetMatch *each : {&m, heard->match.get()})
        {
            each->rules.mode = kNetModeCtf;
            hldata::detail::netCtfStart(*each, c->g().view);
        }
        check(m.flags[1].actor >= 0 && m.flags[2].actor >= 0, "op4ctf_hairball: a flag of each team's in the match");
        m.profiles[0].team = kCtfOpposingForce;
        PlayerState &me = c->player();
        me.health = 100;
        auto standAt = [&](const fx *feet)
        {
            for (int i = 0; i < 3; ++i)
                me.origin[i] = feet[i];
            me.origin[2] += fxFromInt(kNetMiddleUp);
        };
        // What the host has said, passed on to the other console.
        int told = m.host().out.count;
        auto pass = [&]()
        {
            const NetOutbox &out = m.host().out;
            for (; told < out.count; ++told)
            {
                const NetEvent &event = out.events[(out.head + told) % NetOutbox::kMost];
                if (event.type == NetEventType::Flag)
                    hldata::detail::netFlagHeard(*heard->match, event);
            }
        };
        hldata::detail::netCtfHost(m, c->g().logic, me, 33);
        standAt(m.flags[2].home);
        hldata::detail::netCtfHost(m, c->g().logic, me, 33);
        const bool ownStays = m.flags[2].state == kNetFlagHome;
        standAt(m.flags[1].home);
        hldata::detail::netCtfHost(m, c->g().logic, me, 33);
        check(ownStays && m.flags[1].state == kNetFlagCarried && m.flags[1].carrier == 0,
              "a player's own flag stays where it is; the other team's they take");
        pass();
        check(heard->match->flags[1].state == kNetFlagCarried && heard->match->flags[1].carrier == 0,
              "... and the other consoles hear who has it");
        standAt(m.flags[2].home);
        hldata::detail::netCtfHost(m, c->g().logic, me, 33);
        pass();
        check(m.captures[2] == 1 && m.captures[1] == 0 && m.flags[1].state == kNetFlagHome &&
                  heard->match->captures[2] == 1 && heard->match->flags[1].state == kNetFlagHome,
              "carried to their own at home: a capture for their team, the flag home again");
        standAt(m.flags[1].home);
        hldata::detail::netCtfHost(m, c->g().logic, me, 33);
        fx died[3];
        for (int i = 0; i < 3; ++i)
            died[i] = me.origin[i] + fxFromInt(200);
        for (int i = 0; i < 3; ++i)
            me.origin[i] = died[i];
        me.health = 0;
        hldata::detail::netCtfHost(m, c->g().logic, me, 33);
        pass();
        check(m.flags[1].state == kNetFlagDropped && fxToInt(m.flags[1].pos[0]) == fxToInt(died[0]) &&
                  m.flags[1].pos[2] < died[2] && heard->match->flags[1].state == kNetFlagDropped,
              "its carrier dead: it falls where they were");
        for (int n = 0; n < 1000 && m.flags[1].state == kNetFlagDropped; ++n)
            hldata::detail::netCtfHost(m, c->g().logic, me, 33);
        pass();
        check(m.flags[1].state == kNetFlagHome && heard->match->flags[1].state == kNetFlagHome,
              "... and after the map's thirty seconds lying there, it is home");
        hldata::detail::netCtfShow(m, c->g().logic, me);
        check(c->g().actorStates[m.flags[1].actor].active, "a flag at home is shown");
        // Where a player touches it: the game's boxes, the flag's 16 each way
        // and 72 high, theirs a unit more all round than their hull.
        auto takes = [&](int dx, int dz, bool ducked)
        {
            m.flags[1].state = kNetFlagHome;
            m.flags[1].carrier = kNetPlayers;
            me.health = 100;
            me.ducked = ducked;
            const int at[3] = {fxToInt(m.flags[1].home[0]) + dx, fxToInt(m.flags[1].home[1]),
                               fxToInt(m.flags[1].home[2]) + dz};
            for (int i = 0; i < 3; ++i)
                me.origin[i] = fxFromInt(at[i]);
            hldata::detail::netCtfHost(m, c->g().logic, me, 33);
            return m.flags[1].state == kNetFlagCarried;
        };
        check(takes(33, 36, false) && !takes(34, 36, false) && takes(-33, 36, false) && !takes(-34, 36, false),
              "a flag is touched from up to 33 units off sideways");
        check(takes(0, 109, false) && !takes(0, 110, false) && takes(0, -37, false) && !takes(0, -38, false),
              "... from a middle up to 109 above its feet and 37 below, standing");
        check(takes(0, 91, true) && !takes(0, 92, true) && takes(0, -19, true) && !takes(0, -20, true),
              "... and up to 91 above and 19 below, crouched");
        me.ducked = false;
    }

    /// Capture the Flag's lines, the game's own (cooked from its
    /// titles.txt into a map with flags): each player sees the one for
    /// them -- the taker, their team, the other team -- and the carrier is
    /// told again every twenty seconds.
    void testCtfLines(const char *dir)
    {
        const std::string gearbox = std::string(dir) + "/../gearbox";
        if (!std::ifstream(gearbox + "/maps/op4ctf_hairball.bsp"))
        {
            std::printf("test_net: no gearbox beside the game, op4ctf_hairball's lines not said\n");
            return;
        }
        auto c = console(gearbox.c_str(), "op4ctf_hairball", NetMatch::Role::Host, 0, "Host");
        auto mate = console(gearbox.c_str(), "op4ctf_hairball", NetMatch::Role::Client, 1, "Mate");
        auto foe = console(gearbox.c_str(), "op4ctf_hairball", NetMatch::Role::Client, 2, "Foe");
        if (c == nullptr || mate == nullptr || foe == nullptr)
            return;
        const LevelView &v = c->g().view;
        int first = -1, lines = 0, worded = 0;
        for (std::uint32_t i = 0; i < v.messageCount; ++i)
        {
            if (!(v.messages[i].flags & kMessageCtf))
                continue;
            first = first < 0 ? static_cast<int>(i) : first;
            ++lines;
            worded += v.strings[v.messages[i].text] != 0 && v.messages[i].x == -1 && v.messages[i].y == -1;
        }
        check(lines == kCtfLineCount && worded == kCtfLineCount, "a map with flags has the game's nine lines for them, in the middle");
        if (first < 0)
            return;
        Console *all[3] = {c.get(), mate.get(), foe.get()};
        for (int n = 0; n < 3; ++n)
        {
            Console *each = all[n];
            each->match->me = n;
            each->match->rules.mode = kNetModeCtf;
            hldata::detail::netCtfStart(*each->match, each->g().view);
            each->match->playing = true;
            each->match->profiles[0].team = each->match->profiles[1].team = kCtfOpposingForce;
            each->match->profiles[2].team = kCtfBlackMesa;
        }
        PlayerState &me = c->player();
        me.health = 100;
        // What each console's player is shown now: the line, or -1.
        auto said = [&](Console &who) -> int
        {
            LogicWorld &w = who.g().logic;
            w.shownCount = 0;
            hldata::detail::netCtfLines(*who.match, w, 33);
            return w.shownCount == 1 ? static_cast<int>(w.shown[0]) - first : -1;
        };
        auto pass = [&]()
        {
            const NetOutbox &out = c->match->host().out;
            for (int n = 0; n < out.count; ++n)
            {
                const NetEvent &event = out.events[(out.head + n) % NetOutbox::kMost];
                if (event.type == NetEventType::Flag)
                    for (Console *each : {mate.get(), foe.get()})
                        hldata::detail::netFlagHeard(*each->match, event);
            }
            c->match->host().out.count = 0;
        };
        auto standAt = [&](const fx *feet)
        {
            for (int i = 0; i < 3; ++i)
                me.origin[i] = feet[i];
            me.origin[2] += fxFromInt(kNetMiddleUp);
        };
        NetMatch &m = *c->match;
        hldata::detail::netCtfHost(m, c->g().logic, me, 33);
        pass();
        standAt(m.flags[kCtfBlackMesa].home);
        hldata::detail::netCtfHost(m, c->g().logic, me, 33);
        pass();
        const int took = said(*c), teamTook = said(*mate), lost = said(*foe);
        char text[160];
        std::snprintf(text, sizeof(text), "the other flag taken: the taker, their team and the other team each told theirs (%d %d %d)",
                      took, teamTook, lost);
        check(took == kCtfLineGot && teamTook == kCtfLineTeamGot && lost == kCtfLineLost, text);
        check(said(*c) == -1, "... once");
        // What is heard: by the team that took it, on every console, as
        // loud wherever they are.
        auto heardOn = [&](Console &who, SoundQueue &q)
        {
            LogicWorld &w = who.g().logic;
            SoundQueue *was = w.heard;
            w.heard = &q;
            hldata::detail::netCtfSounds(*who.match, w);
            w.heard = was;
        };
        {
            bool every = true;
            for (Console *each : all)
                every = every && each->match->ctfHeard == hldata::detail::kCtfHeardTakenOf;
            SoundQueue q;
            heardOn(*foe, q);
            check(every && q.count == 1 && q.events[0].sound == static_cast<std::uint16_t>(CommonSound::CtfFlagTakenOf) &&
                      (q.events[0].flags & kSoundHere) && foe->match->ctfHeard == 0,
                  "... and heard everywhere, on every console, as taken by Opposing Force");
        }
        // The stands: each team's light always, its second skin while its
        // flag is away; and the light of the flag carried, with it.
        {
            for (Console *each : {c.get(), foe.get()})
                hldata::detail::netCtfShow(*each->match, each->g().logic, each == c.get() ? me : each->player());
            const NetMatch &f = *foe->match;
            const int bm = m.ctfBase[kCtfBlackMesa], of = m.ctfBase[kCtfOpposingForce];
            bool carried = false;
            for (int n = 0; n < m.ctfLightCount; ++n)
                carried = carried || (m.ctfLightTeam[n] == kCtfBlackMesa && m.ctfLightAt[n][0] == me.origin[0] &&
                                      m.ctfLightAt[n][2] == me.origin[2]);
            check(bm >= 0 && of >= 0 && c->g().actorStates[bm].skin == 1 && c->g().actorStates[of].skin == 0 &&
                      foe->g().actorStates[f.ctfBase[kCtfBlackMesa]].skin == 1,
                  "a stand shows its second skin while its flag is away, on every console");
            check(m.ctfLightCount == 3 && carried && f.ctfLightCount == 2,
                  "... a light at each stand, and one with the flag carried (not seen yet by who has not heard of the carrier)");
        }
        int reminded = -1, at = 2; // (two frames since it was taken)
        for (int n = 1; n <= 700 && reminded < 0; ++n)
        {
            reminded = said(*c);
            at = n + 2;
        }
        std::snprintf(text, sizeof(text), "... and the carrier told again twenty seconds on (%d ms)", at * 33);
        check(reminded == kCtfLineGot && at * 33 >= hldata::detail::kNetCtfRemindMs && at * 33 < hldata::detail::kNetCtfRemindMs + 100, text);
        standAt(m.flags[kCtfOpposingForce].home);
        hldata::detail::netCtfHost(m, c->g().logic, me, 33);
        pass();
        const int captured = said(*c), teamCaptured = said(*mate), oursCaptured = said(*foe);
        std::snprintf(text, sizeof(text), "brought home: each side told theirs (%d %d %d)", captured, teamCaptured, oursCaptured);
        check(captured == kCtfLineCaptured && teamCaptured == kCtfLineTeamCaptured && oursCaptured == kCtfLineOursCaptured, text);
        {
            bool every = true;
            for (Console *each : all)
                every = every && (each->match->ctfHeard & hldata::detail::kCtfHeardCaptureOf) &&
                      !(each->match->ctfHeard & hldata::detail::kCtfHeardCaptureBm);
            SoundQueue q;
            heardOn(*foe, q);
            check(every && q.count == 1 && q.events[0].sound == static_cast<std::uint16_t>(CommonSound::CtfCaptureOf),
                  "... and Opposing Force's capture heard by all");
        }
        hldata::detail::netCtfShow(m, c->g().logic, me);
        check(c->g().actorStates[m.ctfBase[kCtfBlackMesa]].skin == 0 && m.ctfLightCount == 2,
              "... home again: its stand as it was, and no light carried");
        // The points, as the game's: one for the take, ten for the capture,
        // each told in a Score's v[4]; and frags and points shown together.
        {
            std::snprintf(text, sizeof(text), "points: one for the take, ten for the capture (%d), shown with the frags",
                          m.ctfPoints[0]);
            check(m.ctfPoints[0] == 11 && netShownFrags(m, 0) == m.frags[0] + 11, text);
            const NetOutbox &out = m.host().out;
            m.host().out.count = 0;
            // Killing a carrier by the killer's own stand: two and one.
            const int before = m.ctfPoints[0];
            m.flags[kCtfOpposingForce].state = kNetFlagCarried;
            m.flags[kCtfOpposingForce].carrier = 2;
            for (int i = 0; i < 3; ++i)
                m.host().players[2].pos[i] = static_cast<std::int16_t>(fxToInt(m.ctfBaseAt[kCtfOpposingForce][i]) * 4);
            m.host().players[2].pos[0] = static_cast<std::int16_t>(m.host().players[2].pos[0] + 100 * 4);
            hldata::detail::netScore(m, 2, 0);
            const int carrierKill = m.ctfPoints[0] - before;
            int told = -1;
            for (int n = 0; n < out.count; ++n)
            {
                const NetEvent &event = out.events[(out.head + n) % NetOutbox::kMost];
                if (event.type == NetEventType::Score && event.a == 0)
                    told = event.v[4];
            }
            check(told == m.ctfPoints[0], "... everyone told a player's points in their Score");
            // Killing who had just hurt a carrier: one to the carrier.
            m.flags[kCtfOpposingForce].state = kNetFlagHome;
            m.flags[kCtfOpposingForce].carrier = kNetPlayers;
            m.flags[kCtfBlackMesa].state = kNetFlagCarried;
            m.flags[kCtfBlackMesa].carrier = 1;
            m.playedMs += 60000;
            hldata::detail::netCtfShot(m, 1, 2);
            m.playedMs += 5000;
            for (int i = 0; i < 3; ++i)
                m.host().players[2].pos[i] = 0x7000;
            const int carrier = m.ctfPoints[1], killer = m.ctfPoints[0];
            hldata::detail::netScore(m, 2, 0);
            const int defended = m.ctfPoints[1] - carrier, plain = m.ctfPoints[0] - killer;
            m.playedMs += 6000; // (past the map's ten seconds)
            hldata::detail::netScore(m, 2, 0);
            const int late = m.ctfPoints[1] - carrier - defended;
            hldata::detail::netScore(m, 0, 0);
            const int self = m.ctfPoints[0] - killer - plain;
            std::snprintf(text, sizeof(text),
                          "a carrier killed by the killer's stand: two and one (%d); a carrier defended: one to them (%d, "
                          "%d late), none to the killer far off (%d); none for oneself (%d)",
                          carrierKill, defended, late, plain, self);
            check(carrierKill == 3 && defended == 1 && late == 0 && plain == 0 && self == 0, text);
        }
        // Dropped, then brought back by one of its own team.
        m.flags[kCtfOpposingForce].state = kNetFlagDropped;
        for (int i = 0; i < 3; ++i)
            m.flags[kCtfOpposingForce].pos[i] = m.flags[kCtfOpposingForce].home[i] + fxFromInt(i == 0 ? 300 : 0);
        standAt(m.flags[kCtfOpposingForce].pos);
        hldata::detail::netCtfHost(m, c->g().logic, me, 33);
        pass();
        const int back = said(*c), theirsBack = said(*foe);
        std::snprintf(text, sizeof(text), "a flag brought back: its team and the other told theirs (%d %d)", back, theirsBack);
        check(back == kCtfLineOursBack && theirsBack == kCtfLineTheirsBack, text);
    }

    void testCtfPowerups(const char *dir)
    {
        const std::string gearbox = std::string(dir) + "/../gearbox";
        if (!std::ifstream(gearbox + "/maps/op4ctf_hairball.bsp"))
        {
            std::printf("test_net: no gearbox beside the game, op4ctf_hairball's power-ups not played\n");
            return;
        }
        auto c = console(gearbox.c_str(), "op4ctf_hairball", NetMatch::Role::Host, 0, "Host");
        if (c == nullptr)
            return;
        NetMatch &m = *c->match;
        m.rules.mode = kNetModeCtf;
        hldata::detail::netCtfStart(m, c->g().view);
        LogicWorld &w = c->g().logic;
        int count = 0, of[6] = {-1, -1, -1, -1, -1, -1};
        for (const NetMatch::NetPowerup &up : m.powerups)
        {
            if (up.actor < 0)
                continue;
            ++count;
            const int which = c->g().actorStates[up.actor].item - static_cast<int>(ItemKind::CtfRegeneration) + 1;
            if (which >= 1 && which <= 5)
                of[which] = up.actor;
        }
        check(count == 5 && of[1] >= 0 && of[2] >= 0 && of[3] >= 0 && of[4] >= 0 && of[5] >= 0 &&
                  m.powerupSpotCount == 5 && m.powerupBackMs == 30000,
              "op4ctf_hairball: its five power-ups, five places for them, back after 30 s");
        // Flag 4 (all of hairball's): each starts at one of the places,
        // alike on every console.
        {
            auto other = console(gearbox.c_str(), "op4ctf_hairball", NetMatch::Role::Client, 1, "Other");
            if (other == nullptr)
                return;
            other->match->rules.mode = kNetModeCtf;
            hldata::detail::netCtfStart(*other->match, other->g().view);
            hldata::detail::netCtfPlace(m, c->g().logic);
            hldata::detail::netCtfPlace(*other->match, other->g().logic);
            int flagged = 0, moved = 0, placed = 0;
            bool same = true, apart = true;
            for (int k = 0; k < NetMatch::kMostPowerups; ++k)
            {
                const int actor = m.powerups[k].actor;
                if (actor < 0)
                    continue;
                flagged += (c->g().view.actors[actor].item & kItemCtfRandomPlace) != 0;
                const fx *at = c->g().actorStates[actor].pos;
                const fx *there = other->g().actorStates[actor].pos;
                same = same && at[0] == there[0] && at[1] == there[1] && at[2] == there[2];
                moved += at[0] != c->g().view.actors[actor].origin[0] || at[1] != c->g().view.actors[actor].origin[1];
                for (int s = 0; s < m.powerupSpotCount; ++s)
                    placed += at[0] >> 10 == m.powerupSpots[s][0] && at[1] >> 10 == m.powerupSpots[s][1];
                for (int j = 0; j < k; ++j)
                {
                    const int before = m.powerups[j].actor;
                    apart = apart && !(before >= 0 && c->g().actorStates[before].pos[0] == at[0] &&
                                       c->g().actorStates[before].pos[1] == at[1]);
                }
            }
            char line[200];
            std::snprintf(line, sizeof(line),
                          "flag 4: each power-up starts at a place for them (%d of %d flagged, %d at places, %d moved), "
                          "none on another, alike on every console",
                          flagged, count, placed, moved);
            check(flagged == 5 && placed == 5 && moved > 0 && apart && same && !m.powerupsToPlace, line);
        }
        PlayerState &me = c->player();
        Arsenal arsenal;
        me.arsenal = &arsenal;
        me.health = 100;
        me.inv.have |= kHaveSuit;
        auto carrierOf = [&](int actor)
        {
            for (const NetMatch::NetPowerup &up : m.powerups)
                if (up.actor == actor)
                    return up.away ? static_cast<int>(up.carrier) : -1;
            return -1;
        };
        hldata::detail::netGrant(m, w, me, of[1], 0);
        check(powerupCarried(me) == kPowerupRegeneration && !c->g().actorStates[of[1]].active && carrierOf(of[1]) == 0,
              "a power-up taken: carried, gone from where it lay");
        hldata::detail::netGrant(m, w, me, of[5], 0);
        check(powerupCarried(me) == kPowerupRegeneration && c->g().actorStates[of[5]].active && carrierOf(of[5]) == -1,
              "... and no other while it is");
        for (int n = 0; n < 30; ++n)
            hldata::detail::netPowerupTick(m, me, 33);
        const int after = me.health;
        auto heard = [&](SoundQueue &q)
        {
            SoundQueue *was = w.heard;
            w.heard = &q;
            hldata::detail::netCtfSounds(m, w);
            w.heard = was;
        };
        SoundQueue charge;
        heard(charge);
        for (int n = 0; n < 2000; ++n)
            hldata::detail::netPowerupTick(m, me, 33);
        SoundQueue charged;
        heard(charged);
        check(charge.count == 1 && charge.events[0].sound == static_cast<std::uint16_t>(CommonSound::CtfHealthCharge) &&
                  (charge.events[0].flags & kSoundLoopOn) && charge.events[0].tag == soundTagCharge(false) &&
                  charged.count == 1 && (charged.events[0].flags & kSoundLoopOff) &&
                  charged.events[0].tag == soundTagCharge(false) && !m.charging[0],
              "regeneration's charging heard going round while it gives, and stopped at 150");
        char text[200];
        std::snprintf(text, sizeof(text), "regeneration: a point of health each half second, past 100, to 150 (%d in a second)",
                      after - 100);
        check(after == 102 && me.health == kNetPowerupMost, text);
        // Let go of while alive (the game's thrown power-up): what is over
        // 100 goes as fast as it came, and no further.
        arsenal.haveOf = static_cast<std::uint16_t>(arsenal.haveOf & ~kArsenalOfPowerup);
        for (int n = 0; n < 30; ++n)
            hldata::detail::netPowerupTick(m, me, 33);
        const int falling = me.health;
        for (int n = 0; n < 2000; ++n)
            hldata::detail::netPowerupTick(m, me, 33);
        std::snprintf(text, sizeof(text), "... without it, what is over 100 lost as fast (%d after a second), to 100 (%d)",
                      falling, me.health);
        check(falling == 148 && me.health == 100, text);
        me.inv.armor = 120;
        for (int n = 0; n < 1000; ++n)
            hldata::detail::netPowerupTick(m, me, 33);
        check(me.inv.armor == 100, "... and armour over 100 without the portable HEV, the same");
        me.health = 150;
        hldata::detail::netGrant(m, w, me, of[1], 0);
        me.health = 0;
        const int dead = me.health;
        hldata::detail::netPowerupTick(m, me, 1000);
        hldata::detail::netCtfHost(m, w, me, 33);
        check(dead == me.health && carrierOf(of[1]) == kNetPlayers, "... none to the dead; their power-up let go");
        me.health = 100;
        arsenal.haveOf = static_cast<std::uint16_t>(arsenal.haveOf & ~kArsenalOfPowerup);
        int told = m.host().out.count;
        for (int n = 0; n < 1000 && !c->g().actorStates[of[1]].active; ++n)
            hldata::detail::netCtfHost(m, w, me, 33);
        bool said = false, atSpot = false;
        const ActorState &back = c->g().actorStates[of[1]];
        for (int s = 0; s < m.powerupSpotCount; ++s)
            atSpot = atSpot || (back.pos[0] >> 10 == m.powerupSpots[s][0] && back.pos[1] >> 10 == m.powerupSpots[s][1] &&
                                back.pos[2] >> 10 <= m.powerupSpots[s][2] + 64);
        for (const NetOutbox &out = m.host().out; told < out.count; ++told)
        {
            const NetEvent &event = out.events[(out.head + told) % NetOutbox::kMost];
            said = said || (event.type == NetEventType::Back && event.v[0] == of[1] && event.v[4] == 1 &&
                            event.v[1] == back.pos[0] >> 10);
        }
        check(back.active && atSpot && said && m.host().out.count > 0,
              "... back after the map's time, at one of its places, and everyone told where");
        me.inv.have |= static_cast<std::uint8_t>(1u << kWeaponGlock | 1u << kWeaponShotgun | 1u << kWeaponMp5);
        me.inv.current = kWeaponGlock;
        me.inv.ammo9mm = 0;
        me.inv.ammoBuck = 0;
        me.inv.ammoAr = 0;
        hldata::detail::netGrant(m, w, me, of[4], 0);
        m.ctfHeard = 0;
        hldata::detail::netPowerupTick(m, me, 33);
        const int first = me.inv.ammo9mm;
        check(m.ctfHeard == hldata::detail::kCtfHeardBackpack, "the backpack's round heard");
        m.ctfHeard = 0;
        int rounds = 0;
        for (int n = 0; n < 30; ++n) // (a second more)
            hldata::detail::netPowerupTick(m, me, 33);
        rounds = me.inv.ammo9mm;
        std::snprintf(text, sizeof(text), "the backpack: a round for the gun in hand at once, then each 0.75 s (%d, %d)", first,
                      rounds);
        check(powerupCarried(me) == kPowerupBackpack && first == 1 && rounds == 2 && me.inv.ammoBuck == 0, text);
        me.inv.current = kWeaponMp5;
        for (int n = 0; n < 30; ++n)
            hldata::detail::netPowerupTick(m, me, 33);
        const int grenades = me.inv.ammoAr;
        for (int n = 0; n < 330; ++n) // (eleven seconds: the next round due after ten)
            hldata::detail::netPowerupTick(m, me, 33);
        std::snprintf(text, sizeof(text), "... and with the MP5, a grenade for it each ten seconds (%d, then %d)", grenades,
                      static_cast<int>(me.inv.ammoAr));
        check(grenades == 1 && me.inv.ammoAr == 2, text);
        check(netAccelerated(10) == 16 && netAccelerated(7) == 11 && netAccelerated(3) == 5 && netAccelerated(100) == 160,
              "the accelerator: 1.6 times as hard, to the nearest point");
        arsenal.haveOf = static_cast<std::uint16_t>(arsenal.haveOf & ~kArsenalOfPowerup);
        for (NetMatch::NetPowerup &up : m.powerups)
            up.carrier = up.actor == of[4] ? kNetPlayers : up.carrier;
        hldata::detail::netGrant(m, w, me, of[3], 0);
        check(powerupCarried(me) == kPowerupLongJump && (arsenal.have & kArsenalLongJump), "the long jump: worn");
        // Where one comes back, as the game picks: never a place another
        // power-up is within 128 units of; while Opposing Force is two or
        // more behind, only its places; Black Mesa behind, any.
        // (The others out of the way; one beside the first place, its box
        // within 128 units though its feet are not.)
        std::int16_t spots[NetMatch::kMostPowerupSpots][3];
        std::memcpy(spots, m.powerupSpots, sizeof(spots));
        const int spotCount = m.powerupSpotCount;
        ActorWorld &a = *w.actors;
        int self = -1;
        fx was[6][3] = {};
        for (int k = 1; k <= 5; ++k)
            for (int i = 0; i < 3; ++i)
                was[k][i] = a.states[of[k]].pos[i];
        for (int k = 0; k < NetMatch::kMostPowerups; ++k)
        {
            self = m.powerups[k].actor == of[2] ? k : self;
            if (m.powerups[k].actor >= 0)
                a.states[m.powerups[k].actor].pos[2] += fxFromInt(10000);
        }
        for (int i = 0; i < 3; ++i)
            a.states[of[5]].pos[i] = static_cast<fx>(m.powerupSpots[0][i]) * 1024 + fxFromInt(i == 0 ? 140 : 0);
        m.powerupSpotTeam[0] = 0;
        m.powerupSpotTeam[1] = kCtfOpposingForce;
        m.powerupSpotTeam[2] = kCtfBlackMesa;
        m.powerupSpotTeam[3] = 0;
        m.powerupSpotTeam[4] = kCtfBlackMesa;
        auto spread = [&](int blackMesa, int opposingForce, int &seen)
        {
            m.captures[1] = static_cast<std::int16_t>(blackMesa);
            m.captures[2] = static_cast<std::int16_t>(opposingForce);
            seen = 0;
            for (int n = 0; n < 400; ++n)
            {
                const int s = hldata::detail::netPowerupSpot(m, a, self);
                seen |= s < 0 ? 1 << 8 : 1 << s;
            }
        };
        int even = 0, ofBehind = 0, bmBehind = 0, oneBehind = 0;
        spread(0, 0, even);
        spread(2, 0, ofBehind);
        spread(0, 3, bmBehind);
        spread(1, 0, oneBehind);
        std::snprintf(text, sizeof(text),
                      "a power-up's place: none another is near (%#x), only Opposing Force's while two behind (%#x), any "
                      "while Black Mesa is (%#x)",
                      even, ofBehind, bmBehind);
        check(even == 0x1E && ofBehind == 0x2 && bmBehind == 0x1E && oneBehind != 0 && !(oneBehind & 0x101), text);
        for (int s = 0; s < m.powerupSpotCount; ++s)
            for (int i = 0; i < 3; ++i)
                m.powerupSpots[s][i] = m.powerupSpots[0][i];
        check(hldata::detail::netPowerupSpot(m, a, self) == -1, "... none free: none (the map's own place for it)");
        m.powerupSpotCount = 0;
        hldata::detail::netGrant(m, w, me, of[2], 1);
        for (int n = 0; n < 1000 && !c->g().actorStates[of[2]].active; ++n)
            hldata::detail::netCtfHost(m, w, me, 33);
        const ActorRecord &placed = c->g().view.actors[of[2]];
        check(c->g().actorStates[of[2]].active && c->g().actorStates[of[2]].pos[0] == placed.origin[0] &&
                  c->g().actorStates[of[2]].pos[1] == placed.origin[1],
              "one taken by a player who is not there: back after its time, where the map put it with no place free");
        for (int k = 1; k <= 5; ++k)
            for (int i = 0; i < 3; ++i)
                a.states[of[k]].pos[i] = k == 2 ? a.states[of[k]].pos[i] : was[k][i];
        std::memcpy(m.powerupSpots, spots, sizeof(spots));
        m.powerupSpotCount = spotCount;
        m.captures[1] = m.captures[2] = 0;
    }

    void testCtfRules(const char *dir)
    {
        const std::string gearbox = std::string(dir) + "/../gearbox";
        if (!std::ifstream(gearbox + "/maps/op4ctf_power.bsp") || !std::ifstream(gearbox + "/maps/op4ctf_mortar.bsp"))
        {
            std::printf("test_net: no gearbox beside the game, Capture the Flag's rules not read\n");
            return;
        }
        // What counts for points, as each map says (op4ctf_power its own);
        // the game's where it says none (op4ctf_mortar).
        int got[2][3] = {};
        const char *const maps[2] = {"op4ctf_power", "op4ctf_mortar"};
        for (int n = 0; n < 2; ++n)
        {
            auto c = console(gearbox.c_str(), maps[n], NetMatch::Role::Host, 0, "Host");
            if (c == nullptr)
                return;
            NetMatch &m = *c->match;
            m.rules.mode = kNetModeCtf;
            hldata::detail::netCtfStart(m, c->g().view);
            got[n][0] = m.baseDefendDist;
            got[n][1] = m.defendCarrierMs;
            got[n][2] = m.captureAssistMs;
        }
        char text[200];
        std::snprintf(text, sizeof(text), "Capture the Flag's scoring rules, the map's (%d %d %d) or the game's (%d %d %d)",
                      got[0][0], got[0][1], got[0][2], got[1][0], got[1][1], got[1][2]);
        check(got[0][0] == 256 && got[0][1] == 8000 && got[0][2] == 8000 && got[1][0] == 192 && got[1][1] == 10000 &&
                  got[1][2] == 10000,
              text);
    }

    void testIdle()
    {
        NetIdleWatch w;
        NetPlayer p;
        p.pos[0] = 100;
        p.yaw = 2000;
        const std::uint32_t most = 300; // (five minutes, in seconds here)
        check(!w.step(p, true, 0, most) && !w.step(p, true, most - 1, most), "idle: not before its time");
        check(w.step(p, true, most, most), "... a player doing nothing for the host's time: idle");
        NetIdleWatch turns;
        turns.step(p, true, 0, most);
        p.yaw = 2001;
        check(!turns.step(p, true, most, most) && !turns.step(p, true, 2 * most - 1, most) && turns.step(p, true, 2 * most, most),
              "... one that turns, even a little: counted again from then");
        NetIdleWatch moves;
        moves.step(p, true, 0, most);
        p.pos[2] = 4;
        check(!moves.step(p, true, most, most), "... one that moves: not idle");
        NetIdleWatch arms;
        arms.step(p, true, 0, most);
        p.weapon = 3;
        check(!arms.step(p, true, most, most), "... one that changes weapon: not idle");
        NetIdleWatch loading;
        loading.step(p, true, 0, most);
        check(!loading.step(p, false, most * 3, most) && !loading.step(p, true, most * 3 + 1, most) &&
                  loading.step(p, true, most * 4, most),
              "... not counted while it is not to be (lobby, scores, loading): from when it is again");
        NetIdleWatch never;
        never.step(p, true, 0, 0);
        check(!never.step(p, true, 1000000, 0), "... the host's setting off: never idle");
        NetIdleWatch wraps;
        wraps.step(p, true, 0xFFFFFF00u, most);
        check(!wraps.step(p, true, 0xFFFFFF00u + most - 1, most) && wraps.step(p, true, 0xFFFFFF00u + most, most),
              "... and the clock going round is no trouble");
    }
    /// op4ctf_mortar's mortars in a match: kept; a gun turned on one console
    /// is turned on the others; used, it fires on every console, but only
    /// the console of the player who used it has a shell that hurts.
    void testCtfMortar(const char *dir)
    {
        const std::string gearbox = std::string(dir) + "/../gearbox";
        if (!std::ifstream(gearbox + "/maps/op4ctf_mortar.bsp"))
        {
            std::printf("test_net: no gearbox beside the game, op4ctf_mortar's mortars not played\n");
            return;
        }
        Room room;
        static const char *const kNames[] = {"Host", "Anna", "Bob"};
        for (int n = 0; n < room.count; ++n)
        {
            room.c[n] = console(gearbox.c_str(), "op4ctf_mortar", n == 0 ? NetMatch::Role::Host : NetMatch::Role::Client, n,
                                kNames[n]);
            if (!room.c[n])
                return;
            if (n > 0)
                netHostJoin(room.c[0]->match->host(), n);
        }
        room.run(90);
        auto gunOf = [&](int n, int record) -> ActorState *
        {
            Game &g = room.c[n]->g();
            for (int i = 0; i < g.actors.count; ++i)
            {
                ActorState &gun = g.actorStates[i];
                if (gun.kind == static_cast<std::uint8_t>(ActorKind::Mortar) && gun.name == g.view.logic[record].name)
                    return &gun;
            }
            return nullptr;
        };
        Game &anna = room.c[1]->g();
        const int mortar = anna.recordOfKind(LogicKind::Mortar);
        int wheel = -1, button = -1;
        for (std::uint32_t i = 0; mortar >= 0 && i < anna.view.logicCount; ++i)
        {
            const LogicRecord &r = anna.view.logic[i];
            if (r.target != anna.view.logic[mortar].name)
                continue;
            if (r.kind == static_cast<std::uint8_t>(LogicKind::MortarWheel) && r.extra[0] == 0)
                wheel = static_cast<int>(i);
            if (r.kind == static_cast<std::uint8_t>(LogicKind::Button))
                button = static_cast<int>(i);
        }
        bool kept = mortar >= 0 && room.c[1]->match->playing;
        for (int n = 0; n < room.count && kept; ++n)
            kept = gunOf(n, mortar) != nullptr && gunOf(n, mortar)->active;
        check(kept && wheel >= 0 && button >= 0, "op4ctf_mortar: in a match, its mortar is kept, with its wheel and button");
        if (!kept || wheel < 0 || button < 0)
            return;
        // Anna holds its wheel a second.
        for (int t = 0; t < 30; ++t)
        {
            logicUse(anna.logic, anna.player, wheel, -1, kUseSet);
            room.tick();
        }
        room.run(10);
        const std::int32_t up = gunOf(1, mortar)->aimPitch;
        check(up > 40 * 65536 / 360 && gunOf(0, mortar)->aimPitch == up && gunOf(2, mortar)->aimPitch == up &&
                  gunOf(0, mortar)->aimYaw == gunOf(1, mortar)->aimYaw,
              "... the gun one player turns is turned for the others");
        // Anna presses its button.
        anna.logic.mortarMatch.value.usedHere = static_cast<std::int16_t>(button);
        anna.logic.mortarMatch.value.usedHereMs = 0;
        logicUse(anna.logic, anna.player, button, -1, kUseSet);
        netUsed(*room.c[1]->match, button);
        const Projectile *shell[3] = {};
        for (int t = 0; t < 30; ++t)
        {
            room.tick();
            for (int n = 0; n < room.count; ++n)
                for (const Projectile &shot : room.c[n]->g().actors.shots)
                    if (shot.active && shot.kind == kShotMortar && shell[n] == nullptr)
                        shell[n] = &shot;
        }
        using hldata::opfor::mortar::kShellSeen;
        check(shell[0] != nullptr && shell[1] != nullptr && shell[2] != nullptr,
              "... used, it fires on every console");
        if (shell[0] == nullptr || shell[1] == nullptr || shell[2] == nullptr)
            return;
        check(!(shell[1]->sprite & kShellSeen) && (shell[0]->sprite & kShellSeen) && (shell[2]->sprite & kShellSeen),
              "... the shell that hurts only on the console of the player who used it");
        check(shell[0]->velocity[0] == shell[1]->velocity[0] && shell[2]->velocity[1] == shell[1]->velocity[1],
              "... each going the same way");
    }
} // namespace

int main()
{
    testIdle();
    testPacking();
    testEvents();
    testFile();
    testBadEvents();
    testAir();
    testGlide();
    testLobby();
    testWire();
    testLobbyOfEight();
    testTooMany();
    testBans();
    testComeBack();
    testWaitless();
    testChat();
    testTeamScore();
    testMatchEnd();
    testFinalScores();
    testWinnerChooser();
    const char *dir = std::getenv("HLDS_VALVE_DIR");
    if (dir == nullptr || dir[0] == '\0')
        std::printf("test_net: HLDS_VALVE_DIR not set, no match was played\n");
    else
    {
        testMatch(dir);
        testBoxes(dir);
        testTanks(dir, "crossfire", kTankMortar);
        testTanks(dir, "stalkyard", kTankGun);
        testTeamMatch(dir);
        testHalfRate(dir);
        testOpForMatch(dir);
        testCtfCook(dir);
        testCtfPlay(dir);
        testCtfFlags(dir);
        testCtfLines(dir);
        testCtfPowerups(dir);
        testCtfRules(dir);
        testCtfMortar(dir);
        testCapturePoints(dir);
    }
    if (g_failures == 0)
        std::printf("test_net: ok\n");
    return g_failures == 0 ? 0 : 1;
}
