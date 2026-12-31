// The console's own side of online play (dll/online/NetRelay.arm.cpp: the
// program's very source, over tests/console/'s stand-ins for the wireless
// library and its sockets) against the relay's core, on a network that loses
// datagrams and goes away: SEARCH FOR PLAYERS from start to end, and a room
// opened after it.

#include "net/NetRelay.hpp" // (the program's, before the stand-ins)
#include "net/OnlineApi.hpp"

#include "console/Stub.hpp"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <filesystem>
#include <vector>

#include "HlGame.hpp"
#include "HlSeek.hpp"
#include "Relay.hpp"

extern "C" bool GetOnlineAPI(std::uint32_t version, hlrt::OnlineFuncs *out);

using namespace hldata;
using hlrelay::Address;
using hlrelay::Out;
using hlrelay::Relay;
using hlrt::netrelay::Connect;
using hlrt::netrelay::Link;
using hlrt::netrelay::Seek;

Global global;

namespace
{
    int g_failures = 0;
    void check(bool ok, const char *what)
    {
        std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
        if (!ok)
            ++g_failures;
    }

    std::uint32_t g_seed = 77;
    std::uint32_t rnd()
    {
        g_seed = g_seed * 1664525u + 1013904223u;
        return g_seed >> 8;
    }

    std::uint32_t g_blanks = 1000; ///< the console's clock
    std::uint32_t nowMs() { return static_cast<std::uint32_t>(static_cast<std::uint64_t>(g_blanks) * 1000 / 60); }

    // The network: the access point up or not, how much it loses, and the
    // relay at the other end (or none).
    bool g_ap = true;
    unsigned g_loss = 0; ///< of a hundred
    Relay *g_relay = nullptr;
    bool g_oldRelay = false; ///< one before Seek: it lets it fall
    std::deque<std::vector<std::uint8_t>> g_toConsole;
    constexpr std::uint32_t kRelayIp = 0x01020304;
    constexpr std::uint16_t kPort = 27500;
    const Address kConsole{0x0A000001, 4000};
    int g_sockets = 0;  ///< open now
    int g_yields = 0;   ///< cothread_yield's
    int g_files = 0;    ///< the card's files asked for
    bool g_joined = false;
    int g_seeksSent = 0;
    int g_heard = 0;    ///< the frames of the game's that came
    // The console's link to the access point, as dswifi has it: gone with the
    // access point, and not back with it -- only joined again. (g_says: the
    // driver says so; up to v0.8.0's it went on saying it was associated.)
    bool g_link = false;
    bool g_says = true;
    bool g_lost = false; ///< a link it had, since it last joined
    std::uint32_t g_joinAt = 0;
    int g_joins = 0;
    constexpr std::uint32_t kJoinBlanks = 3 * 60; ///< to join, and get an address
    bool linked()
    {
        if (g_link && !g_ap)
        {
            g_link = false;
            g_lost = true;
        }
        if (g_joined && !g_link && !g_lost && g_ap && g_blanks - g_joinAt >= kJoinBlanks)
            g_link = true;
        return g_link;
    }

    void deliver(const std::vector<Out> &out)
    {
        for (const Out &one : out)
            if (one.to == kConsole && linked() && rnd() % 100 >= g_loss)
                g_toConsole.push_back(one.bytes);
    }

    std::filesystem::path g_card;
    hlrt::OnlineFuncs f;

    void frames(int n, bool step, Seek *went = nullptr, int *online = nullptr)
    {
        for (int i = 0; i < n; ++i)
        {
            ++g_blanks;
            linked();
            if (g_relay != nullptr && g_blanks % 6 == 0)
            {
                std::vector<Out> out;
                g_relay->tick(nowMs(), out);
                deliver(out);
            }
            if (step && g_blanks % 4 == 0)
            {
                int count = -1;
                const Seek at = static_cast<Seek>(f.seekStep(count));
                if (went != nullptr)
                    *went = at;
                if (online != nullptr)
                    *online = count;
            }
        }
    }

    /// Another console, told to the relay by hand: it comes in as `n`.
    struct Other
    {
        Address at;
        std::uint32_t session = 0;
    };
    Other comeIn(Relay &relay, int n)
    {
        Other me{{0x0B000000u + static_cast<std::uint32_t>(n), 5000}, 0};
        std::vector<Out> out;
        std::uint8_t bytes[64], cookie[kRelayCookieBytes] = {}, token[kRelayTokenBytes];
        relay.receive(me.at, bytes, relayHelloWrite(bytes, 9000u + static_cast<std::uint32_t>(n)), nowMs(), out);
        for (const Out &one : out)
            relayChallengeRead(one.bytes.data(), static_cast<int>(one.bytes.size()), cookie);
        out.clear();
        relay.receive(me.at, bytes, relayEnterWrite(bytes, 9000u + static_cast<std::uint32_t>(n), cookie, nullptr),
                      nowMs(), out);
        for (const Out &one : out)
            relayWelcomeRead(one.bytes.data(), static_cast<int>(one.bytes.size()), me.session, token);
        return me;
    }
    void openRoom(Relay &relay, const Other &host)
    {
        std::vector<Out> out;
        std::uint8_t bytes[kRelayHeadBytes + kRelayOpenBytes];
        RelayOpen open;
        std::snprintf(open.name, sizeof(open.name), "BARNEY");
        open.most = 4;
        open.room[0] = 1;
        relay.receive(host.at, bytes, relayOpenWrite(bytes, host.session, open), nowMs(), out);
    }
    void seekAs(Relay &relay, const Other &me, const char *name)
    {
        std::vector<Out> out;
        std::uint8_t bytes[kRelaySeekBytes];
        relay.receive(me.at, bytes, relaySeekWrite(bytes, me.session, hldata::activeGame, name), nowMs(), out);
        deliver(out);
    }

    /// Going online as the title does it, a step a frame.
    Connect goOnline(int most)
    {
        f.connectBegin();
        Connect at = Connect::Off;
        for (int i = 0; i < most; ++i)
        {
            frames(1, false);
            at = static_cast<Connect>(f.connectStep());
            if (at == Connect::Ready || at == Connect::Failed)
                break;
        }
        return at;
    }

    void testSearch()
    {
        Relay relay;
        g_relay = &relay;
        g_loss = 0;
        check(goOnline(600) == Connect::Ready && f.ready() && relay.peers() == 1, "a console goes online");
        check(f.seek("GORDON"), "... and looks for players");
        check(relay.peers() == 1, "... in the session it has");

        Seek went = Seek::Lost;
        int online = -1;
        g_yields = g_files = 0;
        frames(60, true, &went, &online);
        check(went == Seek::On && online == 0, "nobody else is there");
        check(relay.seekers() == 1, "the relay knows it looks");
        char name[kNetTextBytes];
        bool match = false;
        check(!f.seekNews(name, match), "... and there is nothing to say");

        const Other barney = comeIn(relay, 1);
        seekAs(relay, barney, "BARNEY");
        frames(6 * 60, true, &went, &online);
        check(went == Seek::On && online == 1, "one more is counted");
        check(f.seekNews(name, match) && std::strcmp(name, "BARNEY") == 0 && !match, "... and told of");
        check(!f.seekNews(name, match), "... once");
        check(g_yields == 0 && g_files == 0, "in play it lets no other thread run, and reads no file");

        // A minute of a network that loses a third of all: still there.
        g_loss = 33;
        const int seeksBefore = g_seeksSent;
        bool lost = false;
        for (int i = 0; i < 60; ++i)
        {
            seekAs(relay, barney, "BARNEY");
            frames(60, true, &went, &online);
            lost = lost || went == Seek::Lost || went == Seek::NoSearch;
        }
        check(!lost && went == Seek::On && online == 1, "a third of all lost for a minute: still there");
        check(g_seeksSent - seeksBefore >= 10 && g_seeksSent - seeksBefore <= 14, "... asking every five seconds, and no more");
        g_loss = 0;

        // A map loading: not heard of for twenty seconds, and forgotten.
        frames(20 * 60, false);
        check(relay.seekers() == 0, "silent for twenty seconds, it is forgotten");
        frames(3 * 60, true, &went, &online);
        check(relay.seekers() == 1 && went == Seek::On, "... and comes back by itself");

        // The relay started again: it knows nobody.
        Relay after;
        g_relay = &after;
        frames(15 * 60, true, &went, &online);
        check(after.seekers() == 1 && went == Seek::On, "the relay started again: it is there again");

        // The network gone.
        g_ap = false;
        frames(3 * 60, true, &went, &online);
        check(went != Seek::Lost, "the network gone a moment is waited for");
        frames(80 * 60, true, &went, &online);
        check(went == Seek::Lost && online == -1, "... and gone for long, it is lost");
        f.powerDown();
        check(!f.ready() && g_sockets == 0, "... and let go of, its socket too");

        // Again, in play: the card is not read.
        g_files = g_yields = 0;
        f.connectAgain();
        frames(30 * 60, true, &went, &online);
        check(went == Seek::Lost && !f.ready() && g_sockets == 0, "tried again with no network: lost again");
        g_ap = true;
        f.connectAgain();
        for (int i = 0; i < 20 * 60 && !f.ready(); ++i)
            frames(1, true, &went, &online);
        check(f.ready() && f.seek("GORDON"), "the network back: online again");
        frames(3 * 60, true, &went, &online);
        check(went == Seek::On, "... and asking again");
        check(g_files == 0 && g_yields == 0, "... with no file read, and no other thread let run");

        // A room opened: the search is over for the relay, and the host is
        // in its room.
        check(f.host("GORDON", 4), "a room opened after it");
        for (int i = 0; i < 120; ++i)
        {
            frames(1, false);
            f.clients();
        }
        check(after.rooms() == 1 && after.seekers() == 0 && after.peers() == 1, "... is there, and nobody looks any more");
        f.powerDown();
        check(after.rooms() == 0 && after.peers() == 0 && g_sockets == 0, "... and all of it gone as it is left");
    }

    void testOldRelay()
    {
        Relay relay;
        g_relay = &relay;
        g_oldRelay = true;
        g_loss = 10;
        check(goOnline(900) == Connect::Ready && f.seek("GORDON"), "a relay with no search: online all the same");
        Seek went = Seek::Lost;
        int online = 0;
        int waited = 0;
        for (; waited < 60 && went != Seek::NoSearch; ++waited)
            frames(60, true, &went, &online);
        check(went == Seek::NoSearch && online == -1 && waited >= 10 && waited <= 40, "... and that it has none is known");
        g_oldRelay = false;
        g_loss = 0;
        f.powerDown();
    }

    void testMenuTakesOver()
    {
        // ONLINE chosen while the search is on its way: it goes on, and is
        // not begun again.
        Relay relay;
        g_relay = &relay;
        f.connectBegin();
        for (int i = 0; i < 8; ++i)
        {
            frames(1, false);
            f.connectStep();
        }
        g_files = 0;
        check(goOnline(600) == Connect::Ready && g_files == 0 && g_sockets == 1, "the menu goes on with what the search began");
        f.connectCancel();
        check(f.ready(), "... and cancelled too late, it is online");
        f.powerDown();
        f.connectBegin();
        frames(1, false);
        f.connectStep();
        f.connectCancel();
        int online = 0;
        check(static_cast<Seek>(f.seekStep(online)) == Seek::Lost && g_sockets == 0, "cancelled in time, it is off");

        // A map loading as the search goes online, whichever step it is at.
        bool all = true;
        for (int step = 1; step <= 6; ++step)
        {
            Relay fresh;
            g_relay = &fresh;
            f.connectBegin();
            f.connectStep();
            Seek went = Seek::Coming;
            for (int i = 0; i < step; ++i)
                frames(4, true, &went, &online);
            frames(40 * 60, false);
            for (int i = 0; i < 60 && !f.ready(); ++i)
                frames(4, true, &went, &online);
            all = all && f.ready();
            f.powerDown();
        }
        check(all, "a map loaded for forty seconds meanwhile does not end it");
        g_relay = &relay;
    }

    /// A frame of a host's, a client's or a console that looks: what NetGame
    /// asks of the library each frame.
    void play(int n, Relay *relay = nullptr, const Other *host = nullptr)
    {
        for (int i = 0; i < n; ++i)
        {
            frames(1, false);
            std::uint8_t bytes[kNetCmdBytes];
            int from = 0;
            while (f.take(bytes, from) > 0)
                ++g_heard;
            f.found();
            // (The host of the room it is in, which goes on well: it answers
            // who knocks, and pings.)
            if (relay == nullptr || g_blanks % 60 != 0)
                continue;
            std::vector<Out> out;
            relay->receive(host->at, bytes, relaySmallWrite(bytes, RelayKind::Ping, host->session), nowMs(), out);
            deliver(out);
            for (int ticket = 1; ticket < 256 && !f.joined(); ++ticket)
            {
                out.clear();
                relay->receive(host->at, bytes, relayAnswerWrite(bytes, host->session, ticket, true), nowMs(), out);
                deliver(out);
            }
        }
    }

    /// The Wi-Fi goes for `gone` seconds, whatever the console is doing, with
    /// a driver that says so and with one that does not: it joins again, and
    /// goes on where it was.
    void testWifiDrop(int gone, bool says)
    {
        char what[96];
        const auto said = [&](const char *text)
        {
            std::snprintf(what, sizeof(what), "%s (gone %d s, the driver %s)", text, gone, says ? "says so" : "says nothing");
            return what;
        };
        const auto drop = [&]
        {
            g_ap = false;
            play(gone * 60);
            g_ap = true;
            play(35 * 60);
        };
        g_loss = 0;
        g_says = says;
        g_ap = true;

        // Looking for games.
        {
            Relay relay;
            g_relay = &relay;
            check(goOnline(900) == Connect::Ready && f.scan(), said("looking"));
            play(120);
            drop();
            // (A room opened meanwhile by another: found.)
            openRoom(relay, comeIn(relay, 1));
            play(180);
            check(f.found() == 1, said("... the list comes again by itself"));
            f.powerDown();
        }
        // Hosting: the same room, with who was in it.
        {
            Relay relay;
            g_relay = &relay;
            check(goOnline(900) == Connect::Ready && f.host("GORDON", 4), said("hosting"));
            play(120);
            check(relay.rooms() == 1, said("... its room is there"));
            g_ap = false;
            play(gone * 60);
            check(f.reconnecting() && f.letGo() == nullptr, said("... it says it is joining again"));
            g_ap = true;
            play(35 * 60);
            check(relay.rooms() == 1 && !f.reconnecting() && f.letGo() == nullptr, said("... and its room again, the same"));
            const Other guest = comeIn(relay, 2);
            check(relay.peers() == 2 && guest.session != 0, said("... on the same relay"));
            f.powerDown();
            check(relay.rooms() == 0, said("... closed as it leaves"));
        }
        // In another's room, a match on: the same place, and what the host
        // says is heard again.
        {
            Relay relay;
            g_relay = &relay;
            const Other host = comeIn(relay, 1);
            openRoom(relay, host);
            check(goOnline(900) == Connect::Ready && f.scan(), said("a guest"));
            play(180, &relay, &host);
            f.setName("GORDON");
            check(f.found() == 1 && f.join(0), said("... asks to come in"));
            play(90, &relay, &host);
            check(f.joined(), said("... is let in"));
            g_ap = false;
            play(gone * 60, &relay, &host);
            check(f.reconnecting() && f.letGo() == nullptr, said("... it says it is joining again"));
            g_ap = true;
            play(35 * 60, &relay, &host);
            check(f.joined() && !f.reconnecting() && f.letGo() == nullptr, said("... and is in its place again"));
            const int before = g_heard;
            const std::uint8_t frame[4] = {1, 2, 3, 4};
            std::uint8_t bytes[64];
            std::vector<Out> out;
            relay.receive(host.at, bytes, relayDataWrite(bytes, host.session, 0, frame, sizeof(frame)), nowMs(), out);
            deliver(out);
            play(2, &relay, &host);
            check(g_heard == before + 1, said("... where it hears the host"));
            f.powerDown();
        }
        check(g_sockets == 0, said("no socket left open"));
        g_says = true;
    }

    /// The relay itself not to be reached for `gone` seconds, the Wi-Fi well
    /// all the while: what is said of it, and a host's room kept.
    void testRelaySilent(int gone)
    {
        char what[96];
        const auto said = [&](const char *text)
        {
            std::snprintf(what, sizeof(what), "%s (the relay silent %d s)", text, gone);
            return what;
        };
        const auto link = [] {
            int ms = 0, lost = 0;
            return static_cast<Link>(f.link(ms, lost));
        };
        g_loss = 0;
        g_ap = true;
        Relay relay;
        g_relay = &relay;
        check(goOnline(900) == Connect::Ready && f.host("GORDON", 4), said("hosting"));
        play(120);
        check(link() == Link::Good, said("... all is well"));
        g_relay = nullptr;
        play(8 * 60);
        check(link() == Link::NoAnswer, said("... after 8 s it says there is no answer"));
        play((gone - 8) * 60);
        g_relay = &relay;
        play(30 * 60);
        check(link() == Link::Good && relay.rooms() == 1 && f.letGo() == nullptr, said("... and the same room again"));
        f.powerDown();

        // With nobody there at all: said, and it does not end the search.
        check(goOnline(900) == Connect::Ready && f.scan(), said("looking"));
        play(120);
        check(link() == Link::Good && f.found() == 0, said("... no games, and that is known"));
        g_relay = nullptr;
        play(8 * 60);
        check(link() == Link::NoAnswer, said("... no answer, and that is said too"));
        play(120 * 60);
        g_relay = &relay;
        play(30 * 60);
        check(link() == Link::Good, said("... two minutes later it finds the relay again"));
        f.powerDown();
        check(g_sockets == 0, said("no socket left open"));
    }

    void testNoFile()
    {
        g_relay = nullptr;
        std::filesystem::remove(g_card / "server.ini");
        check(goOnline(10) == Connect::Failed && f.why()[0] != 0, "no server.ini: not online, and why is said");
    }
} // namespace

// ------------------------------------------------- what the console asks
std::uint32_t Global::vblanks() { return g_blanks; }
std::string Global::dataPath(const char *name) const
{
    ++g_files;
    return (g_card / name).string();
}
bool isDSiMode() { return true; }
void cothread_yield() { ++g_yields; }
bool Wifi_InitDefault(int) { return true; }
int Wifi_GetInitFailStage() { return 0; }
void Wifi_InternetMode() {}
void Wifi_ScanMode() {}
bool Wifi_LibraryModeReady() { return true; }
void Wifi_AutoConnect()
{
    g_joined = true;
    g_link = g_lost = false;
    g_joinAt = g_blanks;
    ++g_joins;
}
void Wifi_DisconnectAP() { g_joined = g_link = g_lost = false; }
int Wifi_AssocStatus()
{
    if (linked() || (g_lost && !g_says))
        return ASSOCSTATUS_ASSOCIATED;
    return g_joined && !g_lost ? 0 : ASSOCSTATUS_CANNOTCONNECT;
}
int Wifi_GetNumAP() { return 0; }
void Wifi_GetAPData(int, Wifi_AccessPoint *ap) { *ap = {}; }
void Wifi_SetIP(u32, u32, u32, u32, u32) {}
int Wifi_ConnectSecureAP(Wifi_AccessPoint *, const u8 *, std::size_t) { return -1; }
u32 Wifi_GetIP() { return kConsole.ip; }
int Wifi_GetData(int, int size, u8 *out)
{
    std::memset(out, 7, static_cast<std::size_t>(size));
    return size;
}
u32 Wifi_GetStats(int) { return 0; }
void Wifi_LwipInstall() {}
int Wifi_LwipResolveBegin(const char *) { return 0; }
int Wifi_LwipResolvePoll(std::uint32_t *address)
{
    *address = kRelayIp;
    return 1;
}
void Wifi_LwipResolveCancel() {}
u16 htons(u16 value) { return value; }
int socket(int, int, int)
{
    ++g_sockets;
    g_toConsole.clear();
    return 3;
}
int closesocket(int)
{
    --g_sockets;
    return 0;
}
int sendto(int, const void *bytes, std::size_t size, int, const sockaddr *, socklen_t)
{
    const auto *from = static_cast<const std::uint8_t *>(bytes);
    const bool seek = from[3] == static_cast<std::uint8_t>(RelayKind::Seek);
    g_seeksSent += seek;
    if (g_relay == nullptr || !linked() || rnd() % 100 < g_loss || (seek && g_oldRelay))
        return static_cast<int>(size);
    // (A copy of its own size: a read past it is seen.)
    const std::vector<std::uint8_t> copy(from, from + size);
    std::vector<Out> out;
    g_relay->receive(kConsole, copy.data(), static_cast<int>(size), nowMs(), out);
    deliver(out);
    return static_cast<int>(size);
}
int recvfrom(int, void *into, std::size_t room, int, sockaddr *from, socklen_t *)
{
    if (g_toConsole.empty())
        return -1;
    const std::vector<std::uint8_t> one = g_toConsole.front();
    g_toConsole.pop_front();
    const std::size_t size = one.size() < room ? one.size() : room;
    std::memcpy(into, one.data(), size);
    auto *at = reinterpret_cast<sockaddr_in *>(from);
    at->sin_addr.s_addr = kRelayIp;
    at->sin_port = kPort;
    return static_cast<int>(size);
}

int main()
{
    std::setvbuf(stdout, nullptr, _IOLBF, 0);
    g_card = std::filesystem::temp_directory_path() / ("hl_test_console_" + std::to_string(std::rand()) + "_" +
                                                       std::to_string(reinterpret_cast<std::uintptr_t>(&g_card) >> 12));
    std::filesystem::create_directories(g_card);
    if (std::FILE *file = std::fopen((g_card / "server.ini").string().c_str(), "wb"))
    {
        std::fputs("host = relay.test\nport = 27500\n", file);
        std::fclose(file);
    }
    check(GetOnlineAPI(hlrt::kOnlineApiVersion, &f), "the library gives its functions");
    testSearch();
    testOldRelay();
    testMenuTakesOver();
    testWifiDrop(6, true);
    testWifiDrop(20, true);
    testWifiDrop(20, false);
    testRelaySilent(9);
    testRelaySilent(25);
    testNoFile();
    std::filesystem::remove_all(g_card);
    std::printf("%s\n", g_failures == 0 ? "all passed" : "FAILED");
    return g_failures == 0 ? 0 : 1;
}
