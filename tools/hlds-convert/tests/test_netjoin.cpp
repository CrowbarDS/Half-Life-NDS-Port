// Coming into a match that is on, and watching one (shared/HlNetGame.hpp,
// HlNetWatch.hpp): a console at the door, let in or not; who watches, out of
// the world, off the scores, and back in to play; and what they see.

#include <cstdio>

#include "HlNetWatch.hpp"
#include "NetHarness.hpp"

using namespace hldata;
using namespace hldstest;

namespace
{
    /// The host's events said since `before`: whether one is of `type`.
    bool said(NetMatch &match, int before, NetEventType type, int a, int v0 = -1)
    {
        for (int n = before; n < match.host().out.count; ++n)
        {
            const NetEvent &e = match.host().out.at(static_cast<std::uint16_t>(match.host().out.first + n));
            if (e.type == type && e.a == a && (v0 < 0 || e.v[0] == v0))
                return true;
        }
        return false;
    }

    void here(NetMatch &match, int c, const char *name)
    {
        netHostJoin(match.host(), c);
        match.host().players[c].flags = kNetHere;
        std::snprintf(match.names[c], kNetTextBytes, "%s", name);
    }

    void hello(NetMatch &match, int c, const char *name)
    {
        static LogicWorld w;
        static PlayerState player;
        NetEvent event = netEvent(NetEventType::Hello);
        std::snprintf(event.text, kNetTextBytes, "%s", name);
        event.from = static_cast<std::uint8_t>(c);
        hldata::detail::netApply(match, w, player, event);
    }

    /// The host's side of the door, with no map.
    void testDoor()
    {
        NetMatch match;
        netBegin(match, testLinks(), NetMatch::Role::Host, 0, "Host");
        match.rules.most = 2;
        match.rules.mapHash = 0x89ABCDEF;
        here(match, 1, "Anna");
        match.playing = true;

        // Nobody is to be asked: told a match is on.
        netHostJoin(match.host(), 2);
        match.host().players[2].flags = kNetHere;
        match.strangers = 1u << 2;
        int before = match.host().out.count;
        hello(match, 2, "Bob");
        check(said(match, before, NetEventType::Bye, 2, kNetRefuseMatchOn) && match.knocking == 0,
              "a match on, and nobody new wanted: told so");

        // The host is asked.
        match.doorOpen = true;
        before = match.host().out.count;
        hello(match, 2, "Bob");
        check(!said(match, before, NetEventType::Bye, 2) && match.knocking == 1u << 2 &&
                  std::strcmp(match.knockNames[2], "Bob") == 0,
              "the door open: the host knows who asks");
        check(said(match, before, NetEventType::Door, 2, static_cast<std::int16_t>(0xCDEF)),
              "... and they are told to wait, and of which map");
        check(!netHere(match, 2) && match.names[2][0] == 0 && netPlayerCount(match) == 2,
              "... but they are nobody in the match yet");
        std::uint8_t frame[kNetCmdBytes];
        netWrite(match, frame);
        check((match.host().players[2].flags & kNetHere) == 0, "... nor anyone the others hear of");

        // Let in, to watch: as many play already as may.
        match.frags[2] = 9; // (someone's before them)
        before = match.host().out.count;
        netLetIn(match, 2);
        check(netHere(match, 2) && netWatching(match, 2) && !netPlays(match, 2) && match.knocking == 0 &&
                  match.strangers == 0 && match.frags[2] == 0 && std::strcmp(match.names[2], "Bob") == 0,
              "let in: there, called what they said, watching, with no score");
        check(said(match, before, NetEventType::Roster, 2) && said(match, before, NetEventType::Watch, 0, 1 << 2),
              "... and everyone is told who came and that they watch");
        hldata::detail::netSetWatch(match, 2, false);
        check(netWatching(match, 2), "all places taken: they cannot play");
        netAskWatch(match, true);
        check(!netWatching(match, 0) && netPlayerCount(match) == 2, "the host always plays");
        hldata::detail::netSetWatch(match, 1, true);
        hldata::detail::netSetWatch(match, 2, false);
        check(!netWatching(match, 2) && netPlays(match, 2), "someone goes to watch, which leaves a place to play");
        hldata::detail::netSetWatch(match, 1, false);
        check(netWatching(match, 1), "... and none for them, until someone else watches");

        // A seat changed keeps who watches.
        netSwapSeats(match, 2, 3);
        check(!netWatching(match, 2) && !netWatching(match, 3) && netWatching(match, 1), "two who play, changed over");
        netSwapSeats(match, 1, 3);
        check(netWatching(match, 3) && !netWatching(match, 1), "one who watches, given another place, watches still");

        // The match over: not now.
        match.over = true;
        hldata::detail::netSetWatch(match, 3, false);
        check(netWatching(match, 3), "the match over, who plays does not change");
        match.strangers = 1u << 4;
        before = match.host().out.count;
        hello(match, 4, "Eve");
        check(said(match, before, NetEventType::Bye, 4, kNetRefuseMatchOn) && match.knocking == 0,
              "... and nobody is asked about");

        // The one who asks.
        NetMatch client;
        LogicWorld w;
        PlayerState player;
        netBegin(client, testLinks(), NetMatch::Role::Client, 5, "New");
        client.me = 4;
        hldata::detail::netApply(client, w, player, netEvent(NetEventType::Door, 4, static_cast<std::int16_t>(0xCDEF),
                                                             static_cast<std::int16_t>(0x89AB)));
        check(client.atDoor && client.doorMap == 0x89ABCDEF && client.refused == 0, "at the door, they know the map");
        hldata::detail::netApply(client, w, player, netEvent(NetEventType::Bye, 4, kNetRefuseNo));
        check(client.refused == kNetRefuseNo, "told no, they know that");
    }

    /// A team match: who watches is on no team, and out of the sums.
    void testTeams()
    {
        NetMatch match;
        netBegin(match, testLinks(), NetMatch::Role::Host, 0, "Host");
        NetRules rules;
        rules.mode = kNetModeTeamplay;
        rules.most = 8;
        here(match, 1, "Anna");
        here(match, 2, "Bob");
        netSetRules(match, rules);
        const int was = match.profiles[1].team;
        check(was == 1 || was == 2, "a team match: Anna has a team");
        hldata::detail::netSetWatch(match, 1, true);
        check(match.profiles[1].team == 0, "watching, she has none");
        netSetRules(match, rules);
        check(match.profiles[1].team == 0, "... nor is she given one with the rest");
        hldata::detail::netSetWatch(match, 1, false);
        check(match.profiles[1].team != 0, "playing, she has one again");
    }

    int apart(const fx *a, const fx *b)
    {
        const fx d[3] = {a[0] - b[0], a[1] - b[1], a[2] - b[2]};
        return fxToInt(fxLength(d));
    }

    void testWatch(const char *dir)
    {
        Room room;
        static const char *const kNames[] = {"Host", "Anna", "Bob"};
        for (int n = 0; n < room.count; ++n)
        {
            room.c[n] = console(dir, "crossfire", n == 0 ? NetMatch::Role::Host : NetMatch::Role::Client, n, kNames[n]);
            if (!room.c[n])
                return;
        }
        Console &host = *room.c[0], &anna = *room.c[1], &bob = *room.c[2];
        host.match->rules.most = 8;
        netHostJoin(host.match->host(), 1);
        // Bob comes when the match is on.
        room.startWhenPlaced = false;
        netHostJoin(host.match->host(), 2);
        host.match->strangers = 1u << 2;
        host.match->doorOpen = true;
        room.run(60);
        {
            Game &g = anna.g();
            netStart(*anna.match, g.logic, g.player, static_cast<int>(g.view.actorCount), anna.model, anna.spawns.data(),
                     static_cast<int>(anna.spawns.size()), 154);
        }
        room.run(60);
        check(host.match->knocking == 1u << 2 && std::strcmp(host.match->knockNames[2], "Bob") == 0 && bob.match->atDoor,
              "Bob, come while the match is on, is at the door, and the host knows");
        check(!netHere(*anna.match, 2) && !anna.other(2).active, "... and Anna sees nobody");
        const std::uint8_t look = bob.match->myProfile.top;
        netLetIn(*host.match, 2);
        room.run(60);
        check(netWatching(*bob.match, 2) && netWatching(*anna.match, 2) && std::strcmp(anna.match->names[2], "Bob") == 0,
              "let in: he and she both know he watches");
        check(host.match->profiles[2].top == look, "... and he looks as he said at the door");
        {
            Game &g = bob.g();
            netStart(*bob.match, g.logic, g.player, static_cast<int>(g.view.actorCount), bob.model, bob.spawns.data(),
                     static_cast<int>(bob.spawns.size()), 231);
        }
        room.run(120);
        check(bob.match->steppedOut && !anna.other(2).active && !host.other(2).active && bob.other(0).active &&
                  bob.other(1).active,
              "his map up, he sees them, and they do not see him");
        check(bob.player().inv.current == kWeaponNone && bob.player().health > 0, "... with nothing in his hands, and not dead");
        // A blast everywhere hurts him nowhere.
        radiusDamage(host.g().logic, host.player(), anna.player().origin, 50, 300, -1);
        room.run(60);
        check(bob.player().health == 100 && host.match->deaths[2] == 0 && bob.match->deaths[2] == 0, "nothing hurts him");
        NetFinal final;
        (void)final;

        // What he sees.
        NetWatchView view;
        const fx at[3] = {fxFromInt(0), fxFromInt(0), fxFromInt(0)};
        view.begin(at, 0);
        NetWatchInput in;
        view.step(*bob.match, bob.g().logic, in, 33);
        check(view.who == 0 && view.mode == NetWatchMode::Behind && view.eyesOf() == -1 &&
                  apart(view.pos, bob.other(0).pos) < 140,
              "he looks at the first of them, from behind");
        in.step = 1;
        view.step(*bob.match, bob.g().logic, in, 33);
        check(view.who == 1 && apart(view.pos, bob.other(1).pos) < 140, "the next");
        view.step(*bob.match, bob.g().logic, in, 33);
        check(view.who == 0, "... and round to the first again");
        in.step = -1;
        view.step(*bob.match, bob.g().logic, in, 33);
        check(view.who == 1, "... and the other way round");
        in.step = 0;
        in.pick = 2;
        view.step(*bob.match, bob.g().logic, in, 33);
        check(view.who == 1, "his own name is nobody to follow");
        in.pick = 0;
        view.step(*bob.match, bob.g().logic, in, 33);
        check(view.who == 0 && view.mode == NetWatchMode::Behind, "a name touched: that one");
        std::int8_t names[kNetPlayers];
        check(netWatchList(*bob.match, names) == 2 && names[0] == 0 && names[1] == 1, "the names he has: the two who play");
        // Whatever way he turns, a wall is not looked through.
        in = NetWatchInput();
        bool clear = true;
        for (int k = 0; k < 64; ++k)
        {
            view.yaw = static_cast<std::uint16_t>(k * 1024);
            view.pitch = (k % 5 - 2) * 4096;
            view.step(*bob.match, bob.g().logic, in, 33);
            const fx eye[3] = {bob.other(0).pos[0], bob.other(0).pos[1], bob.other(0).pos[2] + fxFromInt(28)};
            clear = clear && lineClear(bob.g().logic.world[0], eye, view.pos);
        }
        check(clear, "turned all round them, nothing is between");
        in.mode = static_cast<int>(NetWatchMode::Eyes);
        view.step(*bob.match, bob.g().logic, in, 33);
        check(view.mode == NetWatchMode::Eyes && view.eyesOf() == 0 && view.yaw == netPlayer(*bob.match, 0).yaw,
              "EYES: through their eyes, the way they look");
        in = NetWatchInput();
        in.pick = 1;
        view.step(*bob.match, bob.g().logic, in, 33);
        check(view.mode == NetWatchMode::Eyes && view.eyesOf() == 1, "another name: through theirs");
        in.pick = 0;
        view.step(*bob.match, bob.g().logic, in, 33);
        in = NetWatchInput();
        in.mode = static_cast<int>(NetWatchMode::Free);
        view.step(*bob.match, bob.g().logic, in, 33);
        check(view.mode == NetWatchMode::Free, "FLY: on his own");
        check(view.shown() == NetWatchMode::Free, "... and is said to be");
        const Trace start = traceAll(*bob.g().logic.world, true, view.pos, view.pos);
        check(!start.startSolid && apart(view.pos, bob.other(0).pos) > 24 && apart(view.pos, bob.other(0).pos) < 140,
              "... from behind them, out of their head and out of the walls");
        in = NetWatchInput();
        in.forward = 4096;
        view.pitch = 0;
        const fx from[3] = {view.pos[0], view.pos[1], view.pos[2]};
        view.step(*bob.match, bob.g().logic, in, 100);
        const int flown = apart(from, view.pos);
        check(flown <= 41, "he flies no faster than he should");
        // Ten thousand ways to go: never into a wall.
        bool out = true;
        int most = 0;
        for (int k = 0; k < 10000; ++k)
        {
            if (k % 37 == 0)
            {
                view.yaw = static_cast<std::uint16_t>(rnd());
                view.pitch = static_cast<std::int32_t>(rnd() % 28000) - 14000;
            }
            view.step(*bob.match, bob.g().logic, in, 33);
            Trace t = traceAll(*bob.g().logic.world, true, view.pos, view.pos);
            out = out && !t.startSolid;
            const int went = apart(from, view.pos);
            most = went > most ? went : most;
        }
        check(out, "he flies ten thousand frames and is never in a wall");
        check(most > 500, "... and gets about the map");
        in = NetWatchInput();
        in.step = 1;
        view.step(*bob.match, bob.g().logic, in, 33);
        check(view.mode == NetWatchMode::Free, "flying, nothing but a name or a view ends it");
        in.step = 0;
        in.pick = 1;
        view.step(*bob.match, bob.g().logic, in, 33);
        check(view.mode == NetWatchMode::Behind && view.who == 1, "... a name does: that one, from behind");

        // He plays.
        netAskWatch(*bob.match, false);
        room.run(60);
        check(!bob.match->steppedOut && bob.player().health == 100 && bob.player().inv.current != kWeaponNone &&
                  anna.other(2).active && host.other(2).active,
              "he asks to play, and is among them");
        monsterHurt(bob.g().logic, bob.match->firstActor + 1, 500, true, kHitBody);
        room.run(60);
        check(host.match->frags[2] == 1 && anna.match->deaths[1] == 1, "... and his frags count");

        // Dead, she goes to watch: the score is what it was, and she stays out.
        netAskWatch(*anna.match, true);
        room.run(200);
        check(anna.match->steppedOut && host.match->deaths[1] == 1 && !host.other(1).active,
              "someone dead goes to watch: no second death, and they do not come back in");
        // The host would too: they play on, whatever is asked.
        netAskWatch(*host.match, true);
        room.run(60);
        check(!host.match->steppedOut && bob.other(0).active && netPlayerCount(*host.match) == 2 && !host.match->over,
              "the host does not watch: they are still in the match");
        // Nobody left to follow (as she has it): she flies, until there is.
        view.begin(at, 0);
        view.step(*anna.match, anna.g().logic, NetWatchInput(), 33);
        check(view.who == 0 || view.who == 2, "she sees who plays");
        anna.match->watching |= 1u << 2 | 1u;
        view.step(*anna.match, anna.g().logic, NetWatchInput(), 33);
        check(view.who == -1 && view.shown() == NetWatchMode::Free, "nobody left to follow: she flies");
        anna.match->watching &= static_cast<std::uint8_t>(~(1u << 2 | 1u));
        view.step(*anna.match, anna.g().logic, NetWatchInput(), 33);
        check(view.who >= 0 && view.shown() == NetWatchMode::Behind, "... and follows again when somebody plays");
        // The end: only who plays is on the scores.
        netEndMatch(*host.match);
        room.run(60);
        check(host.match->over && anna.match->over && bob.match->over, "the match ends for everyone");
        check(anna.match->steppedOut && !host.match->steppedOut, "... who watched still out of the world");
        // The next one begins the same way.
        host.match->over = anna.match->over = bob.match->over = false;
        room.startAll();
        room.run(60);
        check(!host.match->steppedOut && anna.match->steppedOut && !bob.match->steppedOut && bob.other(0).active &&
                  !bob.other(1).active && host.other(2).active,
              "in the next match, who watched watches, and who played plays");
    }
} // namespace

int main()
{
    testDoor();
    testTeams();
    const char *dir = std::getenv("HLDS_VALVE_DIR");
    if (dir == nullptr || dir[0] == '\0')
        std::printf("test_netjoin: HLDS_VALVE_DIR not set, no match was watched\n");
    else
        testWatch(dir);
    if (g_failures == 0)
        std::printf("test_netjoin: ok\n");
    return g_failures == 0 ? 0 : 1;
}
