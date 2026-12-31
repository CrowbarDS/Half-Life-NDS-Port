// Players the host no longer hears (shared/HlNetQuiet.hpp): when everyone is
// told, when their body leaves the world, when they are let go; and one heard
// again, who follows the match from there.

#include <cstdio>
#include <cstring>
#include <deque>

#include "HlNetGame.hpp"
#include "HlNetQuiet.hpp"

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

    NetLinks &testLinks()
    {
        static std::deque<NetLinks> kept;
        return kept.emplace_back();
    }

    /// A player heard until `last`, then silent: what is said, and when (in
    /// tenths of a second after it was last heard; -1: never), looked at
    /// every other vblank, as at 30 frames a second.
    struct Course
    {
        int silent = -1, out = -1, gone = -1, others = 0;
    };
    Course course(const NetQuietTimes &times, std::uint32_t from, std::uint32_t settled, std::uint32_t most = 100 * 60)
    {
        NetQuietWatch w;
        w.reset(from);
        std::uint32_t now = from;
        for (; now - from < settled; now += 2)
        {
            w.heard(now);
            if (w.step(now, times) != NetQuiet::None)
                check(false, "one that is heard: nothing said");
        }
        const std::uint32_t last = w.heardAt;
        Course c;
        for (; now - last < most && c.gone < 0; now += 2)
        {
            const int at = static_cast<int>((now - last) / 6);
            switch (w.step(now, times))
            {
            case NetQuiet::None: break;
            case NetQuiet::Silent: c.silent = c.silent < 0 ? at : 9999; break;
            case NetQuiet::Out: c.out = c.out < 0 ? at : 9999; break;
            case NetQuiet::Gone: c.gone = at; break;
            default: ++c.others; break;
            }
        }
        return c;
    }

    void testTimes()
    {
        constexpr std::uint32_t kLong = 60 * 60;
        // (And with the clock going round in the middle of it.)
        for (const std::uint32_t from : {1000u, 0xFFFFFFFFu - kLong - 200u})
        {
            Course c = course(kNetQuietLocal, from, kLong);
            check(c.silent == 30 && c.out == -1 && c.gone == 50 && c.others == 0,
                  "a match by local wireless: said after 3 s, let go after 5");
            c = course(kNetQuietOnline, from, kLong);
            check(c.silent == 30 && c.out == 50 && c.gone == 650 && c.others == 0,
                  "online: said after 3 s, out of the world after 5, let go after 65");
            c = course(kNetQuietLobbyOnline, from, kLong);
            check(c.silent == 30 && c.out == -1 && c.gone == 650 && c.others == 0,
                  "in a lobby online: its place kept while its network comes back");
            c = course(kNetQuietGuest, from, kLong);
            check(c.silent == 30 && c.out == 50 && c.gone == 100 && c.others == 0,
                  "sent the game: out of the world after 5 s, let go after 10");
            c = course(kNetQuietLobby, from, kLong);
            check(c.silent == 30 && c.out == -1 && c.gone == 100 && c.others == 0, "in a lobby: let go after 10 s");
            c = course(kNetQuietLoading, from, 0);
            check(c.silent == -1 && c.out == -1 && c.gone == 900 && c.others == 0,
                  "come back, its map to load: 90 s, and nothing said");
            // Only just come.
            c = course(kNetQuietLocal, from, 60);
            check(c.gone == 100, "a match that has only just begun: let go after 10 s");
            c = course(kNetQuietLobby, from, 60);
            check(c.gone == 290, "one just come to the lobby: let go 30 s after it came");
        }
    }

    void testBack()
    {
        NetQuietWatch w;
        w.reset(0);
        const std::uint32_t at = 10000;
        w.heard(at);
        check(w.step(at + 179, kNetQuietOnline) == NetQuiet::None, "under 3 s: nothing");
        check(w.step(at + 180, kNetQuietOnline) == NetQuiet::Silent && w.silent, "3 s: silent");
        w.heard(at + 200);
        check(w.step(at + 202, kNetQuietOnline) == NetQuiet::Back && !w.silent, "heard again: back");
        check(w.step(at + 204, kNetQuietOnline) == NetQuiet::None, "... said once");
        check(w.step(at + 600, kNetQuietOnline) == NetQuiet::Out && w.silent && w.out,
              "looked at only after 6 s: out of the world at once");
        check(w.step(at + 602, kNetQuietOnline) == NetQuiet::None, "... once");
        w.heard(at + 700);
        check(w.step(at + 702, kNetQuietOnline) == NetQuiet::Returned && !w.silent && !w.out, "heard again: returned");
        check(w.step(at + 704, kNetQuietOnline) == NetQuiet::None, "... once");

        // This console busy itself: it is not their silence.
        w.heard(at + 1000);
        w.excuse(at + 1900, 890);
        check(w.step(at + 1900, kNetQuietLocal) == NetQuiet::None, "the host busy for 15 s: nobody is let go for it");
        w.heard(at + 2000);
        w.excuse(at + 2010, 900);
        check(w.step(at + 2010, kNetQuietLocal) == NetQuiet::None && w.heardAt == at + 2010,
              "... nor for having been heard since it last looked");
    }

    /// Online: one silent past 5 s is not waited for, and is no body in the
    /// world; heard again it is where it says, and is told what it missed.
    void testReturned()
    {
        NetMatch host, away, other;
        netBegin(host, testLinks(), NetMatch::Role::Host, 0, "Host");
        netBegin(away, testLinks(), NetMatch::Role::Client, 11, "Away");
        netBegin(other, testLinks(), NetMatch::Role::Client, 22, "Other");
        LogicWorld none;
        PlayerState nobody;
        netHostJoin(host.host(), 1);
        netHostJoin(host.host(), 2);
        std::uint8_t frame[kNetCmdBytes], reply[kNetReplyBytes];
        const auto turn = [&](bool hearsAway)
        {
            for (NetMatch *m : {&host, &away, &other})
                netLobby(*m, none, nobody);
            const int size = netWrite(host, frame);
            netRead(other, frame, size);
            netRead(host, reply, netWrite(other, reply), 2);
            if (!hearsAway)
                return;
            netRead(away, frame, size);
            netRead(host, reply, netWrite(away, reply), 1);
        };
        for (int n = 0; n < 20; ++n)
            turn(true);
        check(std::strcmp(host.names[1], "Away") == 0 && std::strcmp(other.names[1], "Away") == 0, "(both are in)");

        // Everyone told; then its body out, and the others' events go on.
        other.noticeCount = away.noticeCount = 0;
        host.host().out.add(netEvent(NetEventType::Quiet, 1, 1));
        host.host().players[1] = NetPlayer();
        host.host().players[1].flags = kNetHere;
        host.host().clients[1].waitless = true;
        const int lost = host.host().out.lost;
        for (int n = 0; n < 300; ++n)
        {
            host.frags[2] = static_cast<std::int16_t>(n);
            host.host().out.add(netEvent(NetEventType::Score, 2, static_cast<std::int16_t>(n), 1));
            turn(false);
        }
        turn(false);
        check(host.host().out.lost == lost && other.frags[2] == 299, "one silent holds nobody up: the others have every event");
        check(other.noticeCount == 1 && other.notices[0].type == NetEventType::Quiet && other.notices[0].who == 1 &&
                  other.notices[0].other == 1,
              "the others are told who is not heard");
        check(netHere(other, 1) && (netPlayer(other, 1).flags & (kNetInGame | kNetAlive)) == 0,
              "its place is kept, its body is not there");
        check(away.frags[2] != 299, "(it has missed the scores)");

        // Heard again.
        netRead(host, reply, netWrite(away, reply), 1);
        check(!host.host().clients[1].waitless, "heard again, it is waited for");
        netCatchUp(host);
        host.host().out.add(netEvent(NetEventType::Quiet, 1, 0));
        for (int n = 0; n < 20; ++n)
            turn(true);
        check(away.frags[2] == 299 && std::strcmp(away.names[2], "Other") == 0, "... and told the scores it missed");
        check(other.noticeCount == 2 && other.notices[1].type == NetEventType::Quiet && other.notices[1].other == 0,
              "the others are told it is back");
        bool own = false;
        for (int n = 0; n < away.noticeCount; ++n)
            own = own || away.notices[n].type == NetEventType::Quiet;
        check(!own, "... but not itself");
        check(host.host().out.lost == lost, "nothing was lost on the way");

        // Let go without hearing that it was: the host's frames say so.
        check(away.client().unplaced == 0, "a client that has its place knows it");
        netHostLeave(host.host(), 1);
        for (int n = 0; n < 100; ++n)
            turn(true);
        check(away.client().unplaced >= 90 && other.client().unplaced == 0, "... one let go hears that it has none");
    }
} // namespace

int main()
{
    testTimes();
    testBack();
    testReturned();
    if (g_failures != 0)
        return 1;
    std::printf("players no longer heard: all good\n");
    return 0;
}
