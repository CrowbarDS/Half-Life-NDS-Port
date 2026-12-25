// Decay played by two (shared/HlCoop.hpp): the host's monsters mind both
// players. With HLDS_VALVE_DIR and Decay installed beside that folder, on the
// game's own maps.

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <memory>
#include <string>

#include "HlCoopSync.hpp"
#include "NetHarness.hpp"
#include "TestGame.hpp"

using namespace hlds;
using namespace hldata;
using namespace hldstest;

namespace
{
    struct Two
    {
        Game g;
        Globals globals;
        PlayerState partner;
        CoopMinds coop;
        bool load(const std::string &decay, const char *map)
        {
            std::string error;
            if (!g.bsp.load(decay + "/maps/" + map + ".bsp", error))
                return false;
            finish(g, &globals, decay.c_str());
            if (!g.ok)
                return false;
            coopBegin(g.logic, coop, g.player, partner, static_cast<int>(g.view.actorCount), -1);
            return true;
        }
        CoopSender *sender = nullptr; ///< who is told what is heard and seen, if anyone
        void frame()
        {
            logicTick(g.logic, g.player, 33);
            g.logic.viewTurn = 0;
            logicGhostTouch(g.logic, partner);
            monstersTick(g.logic, g.player, 33);
            if (sender != nullptr)
            {
                coopHearHost(*sender, g.heard, partner);
                coopSeeHost(*sender, g.actors, partner);
            }
            g.drain();
        }
    };

    void put(PlayerState &player, const fx *at)
    {
        for (int k = 0; k < 3; ++k)
        {
            player.origin[k] = at[k];
            player.velocity[k] = 0;
        }
        player.onGround = true;
    }

    /// Each player in turn stood before each kind of monster of the map, the
    /// other far off: the monster fights whoever is there, and only them.
    void testBothFought(const std::string &decay, const char *map)
    {
        Two t;
        if (!t.load(decay, map))
        {
            check(false, (std::string(map) + " cooks").c_str());
            return;
        }
        int fought[2] = {}, tried[2] = {}, wrong = 0;
        for (int who = 0; who < 2; ++who)
        {
            for (int i = 0; i < static_cast<int>(t.g.view.actorCount); ++i)
            {
                ActorState &actor = t.g.actors.states[i];
                if (!actor.active || !(isMonster(actor.kind) || isGrunt(actor.kind)) || actor.ai >= kAiDying ||
                    actor.script >= 0 || (actor.flags & kActorPrisoner) || tried[who] >= 12)
                    continue;
                // Before it, ten feet off, where there is room.
                fx to[3] = {actor.pos[0], actor.pos[1], actor.pos[2] + kStandingFeet + fxFromInt(2)};
                fx sine, cosine;
                fxSinCos(actor.yaw, sine, cosine);
                to[0] += cosine * 120;
                to[1] += sine * 120;
                if (!positionFree(t.g.move, false, to))
                    continue;
                const fx away[3] = {fxFromInt(-7900), fxFromInt(-7900), fxFromInt(-7900)};
                PlayerState &here = who == 0 ? t.g.player : t.partner, &gone = who == 0 ? t.partner : t.g.player;
                here.health = gone.health = 30000;
                ++tried[who];
                for (int f = 0; f < 240 && here.health == 30000; ++f)
                {
                    put(here, to);
                    put(gone, away);
                    t.frame();
                }
                fought[who] += here.health < 30000;
                if (gone.health < 30000)
                    std::printf("    actor %d (kind %d) at %d %d %d: player %d lost %d from %d %d %d, kinds %d, %d there\n", i, actor.kind,
                                fxToInt(actor.pos[0]), fxToInt(actor.pos[1]), fxToInt(actor.pos[2]), 1 - who, 30000 - gone.health,
                                fxToInt(gone.hurtFrom[0]), fxToInt(gone.hurtFrom[1]), fxToInt(gone.hurtFrom[2]), gone.hurtKinds.value,
                                30000 - here.health);
                wrong += gone.health < 30000;
            }
        }
        std::printf("  %s: %d of %d monsters hurt the host's player, %d of %d the partner; %d hurt who was not there\n", map,
                    fought[0], tried[0], fought[1], tried[1], wrong);
        check(tried[0] > 0 && fought[0] > 0, (std::string(map) + ": the host's player is fought").c_str());
        check(tried[1] > 0 && fought[1] > 0, (std::string(map) + ": the partner is fought").c_str());
        check(wrong == 0, (std::string(map) + ": nobody is hurt from where they are not").c_str());
    }
    /// A map played by two, the partner's console told of it through a link
    /// that loses `loss` frames in a hundred and delays the rest a little:
    /// both players go about the map, and what both consoles show is
    /// compared as it goes, and once it has come to rest.
    /// ... `fight`: instead, the worst there can be: both stand where most of
    /// the monsters are, which hurt nobody enough, die of nothing and are
    /// brought in by every maker there is.
    void testInStep(const std::string &decay, const char *map, int loss, int seconds, bool fight = false)
    {
        Two t;
        Game there; // (the partner's console: the same map, its own copy)
        Globals theirs;
        std::string error;
        const bool cooked = t.load(decay, map) && there.bsp.load(decay + "/maps/" + map + ".bsp", error);
        if (cooked)
            finish(there, &theirs, decay.c_str());
        check(cooked && there.ok, (std::string(map) + " cooks for both").c_str());
        if (!cooked || !there.ok)
            return;
        auto sender = std::make_unique<CoopSender>();
        auto receiver = std::make_unique<CoopReceiver>();
        coopSenderBegin(*sender, t.g.logic);
        t.sender = sender.get();
        coopShownBegin(*receiver, there.logic);
        struct Flying
        {
            int due;
            std::vector<std::uint8_t> bytes;
        };
        std::vector<Flying> down;
        std::vector<std::pair<int, std::pair<std::uint16_t, std::uint32_t>>> up;
        std::uint32_t seed = 7;
        const auto draw = [&] { return (seed = seed * 1664525u + 1013904223u) >> 8; };
        constexpr int kRoom = 480;
        int now = 0, moved = 0, sizes[4] = {};
        fx worstBrush = 0, worstActor = 0;
        int worstBrushAt = -1, worstActorAt = -1;
        std::int64_t offSum = 0;
        int offCount = 0;
        std::vector<int> offs;
        int crowd = 0, maker = 0;
        std::vector<fx> brushStart;
        for (const BrushState &b : t.g.brushStates)
            brushStart.push_back(b.pos[0] + b.pos[1] + b.pos[2] + b.angles[0] + b.angles[1] + b.angles[2]);
        std::vector<char> brushMoved(brushStart.size(), 0);
        const auto exchange = [&](bool lossless)
        {
            ++now;
            t.frame();
            std::uint8_t frame[kRoom];
            const int size = coopHostWrite(*sender, t.g.logic, 33, frame, kRoom);
            ++sizes[size < 60 ? 0 : size < 180 ? 1 : size < 400 ? 2 : 3];
            if (lossless || static_cast<int>(draw() % 100) >= loss)
                down.push_back({now + 1 + static_cast<int>(draw() % 3), std::vector<std::uint8_t>(frame, frame + size)});
            for (std::size_t n = 0; n < down.size();)
            {
                if (down[n].due > now)
                {
                    ++n;
                    continue;
                }
                coopPartnerRead(*receiver, down[n].bytes.data(), static_cast<int>(down[n].bytes.size()));
                down.erase(down.begin() + static_cast<std::ptrdiff_t>(n));
            }
            coopPartnerShow(*receiver, there.logic, there.player, 33);
            if (receiver->any && (lossless || static_cast<int>(draw() % 100) >= loss))
                up.push_back({now + 1 + static_cast<int>(draw() % 3), {receiver->heard, receiver->before}});
            for (std::size_t n = 0; n < up.size();)
            {
                if (up[n].first > now)
                {
                    ++n;
                    continue;
                }
                coopHeard(*sender, up[n].second.first, up[n].second.second);
                up.erase(up.begin() + static_cast<std::ptrdiff_t>(n));
            }
        };
        // The two go from one thing the map has to the next, and use every
        // button and door that can be used: much sooner than anyone plays.
        const int frames = seconds * 30;
        for (int f = 0; f < frames; ++f)
        {
            t.g.player.health = t.partner.health = 30000;
            if (fight)
            {
                // Among whoever has the most others about them.
                if (f % 300 == 0)
                {
                    int best = -1, most = 0;
                    for (int i = 0; i < static_cast<int>(t.g.view.actorCount); ++i)
                    {
                        const ActorState &a = t.g.actors.states[i];
                        if (!a.active || !fights(a.kind))
                            continue;
                        int about = 0;
                        for (int j = 0; j < static_cast<int>(t.g.view.actorCount); ++j)
                        {
                            const ActorState &b = t.g.actors.states[j];
                            about += b.active && fights(b.kind) && std::abs(a.pos[0] - b.pos[0]) < fxFromInt(900) &&
                                     std::abs(a.pos[1] - b.pos[1]) < fxFromInt(900) && std::abs(a.pos[2] - b.pos[2]) < fxFromInt(200);
                        }
                        // (Not the same one twice running.)
                        if (about > most && (f / 300) % 3 == i % 3)
                        {
                            most = about;
                            best = i;
                        }
                    }
                    crowd = most > crowd ? most : crowd;
                    for (int p = 0; best >= 0 && p < 2; ++p)
                    {
                        for (int turn = 0; turn < 8; ++turn)
                        {
                            static const int kWay[8][2] = {{1, 0}, {0, 1}, {-1, 0}, {0, -1}, {1, 1}, {-1, 1}, {1, -1}, {-1, -1}};
                            const ActorState &a = t.g.actors.states[best];
                            const int *way = kWay[(turn + p * 4) & 7];
                            const fx at[3] = {a.pos[0] + fxFromInt(way[0] * 140), a.pos[1] + fxFromInt(way[1] * 140),
                                              a.pos[2] + kStandingFeet + fxFromInt(2)};
                            if (!positionFree(t.g.move, false, at))
                                continue;
                            put(p == 0 ? t.g.player : t.partner, at);
                            if (std::getenv("HLDS_COOP_TRACE") != nullptr)
                                std::printf("    second %d, player %d of %d together: at %d %d %d\n", f / 30, p, most, at[0] >> 12, at[1] >> 12,
                                            at[2] >> 12);
                            break;
                        }
                    }
                }
                t.g.player.velocity[0] = t.g.player.velocity[1] = t.partner.velocity[0] = t.partner.velocity[1] = 0;
                for (int i = 0; i < static_cast<int>(t.g.view.actorCount); ++i)
                {
                    ActorState &a = t.g.actors.states[i];
                    if (a.active && a.ai < kAiDying && fights(a.kind) && a.health > 0)
                        a.health = 20000;
                }
                if (f % 45 == 10)
                {
                    const int r = t.g.recordOfKind(LogicKind::Maker, maker++);
                    if (r < 0)
                        maker = 0;
                    else if (!t.g.states[static_cast<std::size_t>(r)].dead)
                        logicUse(t.g.logic, t.g.player, r, -1, kUseToggle);
                }
            }
            else if (f % 20 == 0)
            {
                for (int p = 0; p < 2; ++p)
                {
                    const ActorState &to = t.g.actors.states[draw() % t.g.view.actorCount];
                    fx at[3] = {to.pos[0] + fxFromInt(static_cast<int>(draw() % 300) - 150),
                                to.pos[1] + fxFromInt(static_cast<int>(draw() % 300) - 150), to.pos[2] + kStandingFeet + fxFromInt(2)};
                    if (positionFree(t.g.move, false, at))
                        put(p == 0 ? t.g.player : t.partner, at);
                }
                const int r = static_cast<int>(draw() % t.g.view.logicCount);
                const auto kind = static_cast<LogicKind>(t.g.view.logic[r].kind);
                if (!t.g.states[static_cast<std::size_t>(r)].dead &&
                    (kind == LogicKind::Door || kind == LogicKind::Button || kind == LogicKind::DoorRotating ||
                     kind == LogicKind::Train || kind == LogicKind::PlatRot || kind == LogicKind::Rotating ||
                     kind == LogicKind::TrackTrain || kind == LogicKind::Maker || kind == LogicKind::Breakable))
                    logicUse(t.g.logic, f % 40 ? t.g.player : t.partner, r, -1, kUseToggle);
            }
            exchange(false);
            for (std::size_t b = 0; b < brushStart.size(); ++b)
            {
                const BrushState &here = t.g.brushStates[b];
                if (!brushMoved[b] && here.pos[0] + here.pos[1] + here.pos[2] + here.angles[0] + here.angles[1] + here.angles[2] != brushStart[b])
                {
                    brushMoved[b] = 1;
                    ++moved;
                }
                for (int k = 0; k < 3; ++k)
                {
                    const fx d = std::abs(here.pos[k] - there.brushStates[b].pos[k]);
                    if (d > worstBrush)
                    {
                        worstBrush = d;
                        worstBrushAt = static_cast<int>(b);
                    }
                }
            }
            for (int i = 0; i < static_cast<int>(t.g.view.actorCount); ++i)
            {
                const ActorState &a = t.g.actors.states[i], &b = there.actors.states[i];
                if (!a.active || !b.active || a.kind == static_cast<std::uint8_t>(ActorKind::Item) || a.ai >= kAiDying)
                    continue;
                const fx d = std::max(std::abs(a.pos[0] - b.pos[0]), std::abs(a.pos[1] - b.pos[1]));
                offSum += d;
                ++offCount;
                offs.push_back(fxToInt(d));
                if (d > worstActor)
                {
                    if (std::getenv("HLDS_COOP_TRACE") != nullptr && d > fxFromInt(200))
                        std::printf("    [%d] actor %d kind %d ai %d: %d %d %d here, %d %d %d there\n", f, i, a.kind, a.ai, fxToInt(a.pos[0]),
                                    fxToInt(a.pos[1]), fxToInt(a.pos[2]), fxToInt(b.pos[0]), fxToInt(b.pos[1]), fxToInt(b.pos[2]));
                    worstActor = d;
                    worstActorAt = i;
                }
            }
        }
        const CoopCount c = sender->count;
        std::printf("  %s, %d%% lost, %d s: %u bytes a frame on average, %u the most wanted, %u of %u frames without room for all\n", map,
                    loss, seconds, c.bytes / c.frames, c.most, c.full, c.frames);
        if (fight)
            std::printf("    a fight: %d together at most; %u sounds and %u sights said\n", crowd, c.sounds, c.sights);
        std::printf("    frames under 60 bytes %d, under 180 %d, under 400 %d, more %d; said: %u brushes, %u actors, %u in flight\n",
                    sizes[0], sizes[1], sizes[2], sizes[3], c.brushes, c.actors, c.shots);
        std::printf("    %d brushes moved; a brush off by %d units at most (%d), an actor by %d (%d), %d.%02d on average\n", moved,
                    fxToInt(worstBrush), worstBrushAt, fxToInt(worstActor), worstActorAt,
                    offCount > 0 ? fxToInt(static_cast<fx>(offSum / offCount)) : 0,
                    offCount > 0 ? static_cast<int>((offSum / offCount * 100 / kFxOne) % 100) : 0);
        std::sort(offs.begin(), offs.end());
        if (!offs.empty())
            std::printf("    actors: 95 in 100 within %d units, 99 within %d\n", offs[offs.size() * 95 / 100], offs[offs.size() * 99 / 100]);
        // Let be, the two say the same of every brush, but for those that
        // never stop, and of who is there.
        put(t.g.player, t.g.player.origin);
        for (int f = 0; f < 200; ++f)
            exchange(false);
        for (int f = 0; f < 10; ++f)
            exchange(true);
        int different = 0, going = 0, who = 0;
        for (std::size_t b = 0; b < brushStart.size(); ++b)
        {
            const BrushState &here = t.g.brushStates[b], &far = there.brushStates[b];
            const CoopShown &shown = sender->shown[b];
            if (shown.speed[0] | shown.speed[1] | shown.speed[2] | shown.turn[0] | shown.turn[1] | shown.turn[2])
            {
                ++going;
                continue;
            }
            bool same = here.active == far.active;
            for (int k = 0; same && here.active && k < 3; ++k)
                same = std::abs(here.pos[k] - far.pos[k]) <= 16 && here.angles[k] == far.angles[k];
            if (!same && different++ < 6)
                std::printf("    brush %d: %d,%d,%d turned %d,%d,%d %s here, %d,%d,%d turned %d,%d,%d %s there\n", static_cast<int>(b),
                            here.pos[0], here.pos[1], here.pos[2], here.angles[0], here.angles[1], here.angles[2],
                            here.active ? "" : "gone", far.pos[0], far.pos[1], far.pos[2], far.angles[0], far.angles[1],
                            far.angles[2], far.active ? "" : "gone");
        }
        for (int i = 0; i < static_cast<int>(t.g.view.actorCount); ++i)
        {
            const ActorState &a = t.g.actors.states[i], &b = there.actors.states[i];
            if (a.kind != static_cast<std::uint8_t>(ActorKind::Item) && a.active != b.active)
                ++who;
        }
        std::printf("    at rest: %d brushes differ (%d still going), %d actors there on one only\n", different, going, who);
        check(fight || moved > 5, (std::string(map) + ": things moved").c_str());
        check(different == 0, (std::string(map) + ": every brush is where the host has it").c_str());
        check(who == 0, (std::string(map) + ": whoever is there is there on both").c_str());
    }
    /// Two consoles, each with the map, joined as they are in a game: every
    /// frame and event through the match's own code (HlNetGame.hpp).
    struct Pair
    {
        std::unique_ptr<Console> c[2];
        CoopGame coop[2];
        Globals globals[2];
        Air down, up;
        int now = 0;
        std::int64_t bytes = 0;
        int most = 0, frames = 0;

        bool load(const std::string &decay, const char *map, int loss)
        {
            down.lossPercent = up.lossPercent = loss;
            down.mostDelay = up.mostDelay = 1;
            for (int n = 0; n < 2; ++n)
            {
                c[n] = console(decay.c_str(), map, NetMatch::Role::Client, n, n == 0 ? "Gina" : "Colette");
                if (c[n] == nullptr || !c[n]->g().ok)
                    return false;
                const LevelView &v = c[n]->g().view;
                for (std::uint32_t e = 0; e < v.entityCount; ++e)
                {
                    if (v.entities[e].classId != static_cast<std::uint16_t>(EntityClass::InfoPlayerStart))
                        continue;
                    NetSpawn spawn;
                    for (int k = 0; k < 3; ++k)
                        spawn.pos[k] = v.entities[e].origin[k];
                    spawn.yaw = v.entities[e].angles[1];
                    c[n]->spawns.push_back(spawn);
                }
                for (std::uint32_t m = 0; m < v.modelRefCount && c[n]->model < 0; ++m)
                    if (std::strcmp(v.modelRefs[m].name, "player") == 0)
                        c[n]->model = static_cast<int>(m);
            }
            netBegin(*c[0]->match, testLinks(), NetMatch::Role::Host, 0, "Gina");
            netHostJoin(c[0]->match->host(), 1);
            return true;
        }
        void begin(int n)
        {
            Game &g = c[n]->g();
            c[n]->match->coop = &coop[n];
            netStart(*c[n]->match, g.logic, g.player, static_cast<int>(g.view.actorCount), c[n]->model < 0 ? 0 : c[n]->model,
                     c[n]->spawns.data(), static_cast<int>(c[n]->spawns.size()), 77u);
        }
        void tick()
        {
            ++now;
            for (int n = 0; n < 2; ++n)
            {
                Game &g = c[n]->g();
                logicTick(g.logic, g.player, 33);
                g.logic.viewTurn = 0;
                monstersTick(g.logic, g.player, 33);
                if (n == 1 && !c[1]->match->playing && netPlaced(*c[1]->match))
                    begin(1);
                netTick(*c[n]->match, g.logic, g.player, 0, 0, c[n]->did, false, 33);
                c[n]->did = 0;
                g.drain();
                g.player.hurt = 0;
            }
            std::uint8_t frame[kNetCmdBytes];
            const int size = netWrite(*c[0]->match, frame);
            bytes += size;
            most = size > most ? size : most;
            ++frames;
            down.now = up.now = now;
            down.send(frame, size);
            for (const auto &heard : down.land())
                netRead(*c[1]->match, heard.data(), static_cast<int>(heard.size()));
            std::uint8_t reply[kNetReplyBytes];
            up.send(reply, netWrite(*c[1]->match, reply, 200));
            for (const auto &heard : up.land())
                netRead(*c[0]->match, heard.data(), static_cast<int>(heard.size()), 1);
        }
    };

    /// The host is killed beside its partner and comes back at its start,
    /// the partner left free (nobody held in their place) before what killed
    /// it: it goes on to the partner until she is dead too.
    void testLeftAlone(const std::string &decay, const char *map, const int (&hostAt)[3], const int (&partnerAt)[3])
    {
        Pair t;
        if (!t.load(decay, map, 10))
        {
            check(false, (std::string(map) + " cooks").c_str());
            return;
        }
        t.begin(0);
        for (int f = 0; f < 60; ++f)
            t.tick();
        Game &host = t.c[0]->g(), &there = t.c[1]->g();
        const fx a[3] = {fxFromInt(hostAt[0]), fxFromInt(hostAt[1]), fxFromInt(hostAt[2])};
        const fx b[3] = {fxFromInt(partnerAt[0]), fxFromInt(partnerAt[1]), fxFromInt(partnerAt[2])};
        put(host.player, a);
        put(there.player, b);
        there.player.health = 30000;
        host.player.health = 1;
        int died = -1, blows = 0, last = -1, longest = 0;
        for (int f = 0; f < 45 * 30; ++f)
        {
            const int before = there.player.health;
            t.tick();
            if (died < 0 && host.player.health <= 0)
                died = last = f;
            // (Not what is over the most, which drains away one at a time.)
            if (there.player.health < before - 2)
            {
                ++blows;
                if (died >= 0)
                {
                    longest = std::max(longest, f - last);
                    last = f;
                }
            }
        }
        longest = std::max(longest, 45 * 30 - last);
        std::printf("  %s: the host dead at frame %d; the partner struck %d times in 45 s, the longest left alone %.1f s\n", map, died,
                    blows, longest / 30.0);
        check(died >= 0, (std::string(map) + ": the host is killed").c_str());
        check(blows >= 6 && longest < 12 * 30, (std::string(map) + ": the partner left alone goes on being fought").c_str());
    }

    void testPair(const std::string &decay, const char *map)
    {
        Pair t;
        if (!t.load(decay, map, 10))
        {
            check(false, (std::string(map) + " cooks").c_str());
            return;
        }
        t.begin(0);
        Game &host = t.c[0]->g(), &there = t.c[1]->g();
        // (The host's goes on alone for a while: the partner comes into a
        // map that is not as it was.)
        for (int f = 0; f < 60; ++f)
            t.tick();
        check(t.c[1]->match->playing && t.coop[0].here, (std::string(map) + ": the partner is in").c_str());
        check(there.logic.guest.value && !host.logic.guest.value, (std::string(map) + ": the host alone runs the map").c_str());
        const auto settle = [&](int frames) { for (int f = 0; f < frames; ++f) t.tick(); };
        const auto name = [&](const char *what) { return std::string(map) + ": " + what; };

        // Stood before the monsters, one after another: what they do to the
        // partner, their own console does to them, once each.
        host.player.health = there.player.health = 30000;
        int fought = 0, tried = 0;
        for (int i = 0; i < static_cast<int>(host.view.actorCount) && tried < 10; ++i)
        {
            const ActorState &actor = host.actors.states[i];
            if (!actor.active || !(isMonster(actor.kind) || isGrunt(actor.kind)) || actor.ai >= kAiDying || actor.script >= 0 ||
                (actor.flags & kActorPrisoner))
                continue;
            fx to[3] = {actor.pos[0], actor.pos[1], actor.pos[2] + kStandingFeet + fxFromInt(2)};
            fx sine, cosine;
            fxSinCos(actor.yaw, sine, cosine);
            to[0] += cosine * 120;
            to[1] += sine * 120;
            if (!positionFree(host.move, false, to))
                continue;
            const fx away[3] = {fxFromInt(-7900), fxFromInt(-7900), fxFromInt(-7900)};
            ++tried;
            const int before = there.player.health;
            for (int f = 0; f < 180; ++f)
            {
                put(there.player, to);
                put(host.player, away);
                host.player.health = 30000;
                t.tick();
            }
            fought += there.player.health < before;
        }
        for (int f = 0; f < 60; ++f)
        {
            const fx away[3] = {fxFromInt(-7900), fxFromInt(-7900), fxFromInt(-7900)};
            put(there.player, away);
            t.tick();
        }
        std::printf("  %s: %d of %d monsters hurt the partner on their own console: %d blows told, %d taken; health %d there, %d as the host has it\n",
                    map, fought, tried, t.coop[0].number, t.coop[1].number, there.player.health, t.coop[0].partner.health);
        check(fought > 0, name("the partner is fought").c_str());
        check(t.coop[0].number == t.coop[1].number, name("each blow is taken once").c_str());
        check(there.player.health == t.coop[0].partner.health, name("both have the same health for the partner").c_str());

        // The partner's shots: the host's monsters die of them.
        int shot = -1;
        for (int i = 0; i < static_cast<int>(host.view.actorCount) && shot < 0; ++i)
        {
            const ActorState &actor = host.actors.states[i];
            if (actor.active && actor.ai < kAiDying && actor.script < 0 && isMonster(actor.kind) && there.actors.states[i].active)
                shot = i;
        }
        check(shot >= 0, name("there is something to shoot").c_str());
        if (shot >= 0)
        {
            for (int n = 0; n < 6; ++n)
                monsterHurt(there.logic, shot, 20, true, kHitBody, kDmgBullet);
            const int before = host.actors.states[shot].health;
            settle(6);
            const int after = host.actors.states[shot].health;
            for (int n = 0; n < 40; ++n)
            {
                monsterHurt(there.logic, shot, 100, true, kHitBody, kDmgBullet);
                t.tick();
            }
            settle(30);
            const ActorState &here = host.actors.states[shot], &shown = there.actors.states[shot];
            std::printf("  %s: actor %d (kind %d) shot by the partner: %d, then %d; in the end %s on the host, %s there\n", map, shot, here.kind,
                        before, after, !here.active || here.ai >= kAiDying ? "dead" : "alive",
                        !shown.active || shown.ai >= kAiDying ? "dead" : "alive");
            check(before - after >= 30 || after <= 0, name("the partner's shots tell").c_str());
            check(!here.active || here.ai >= kAiDying, name("... and kill").c_str());
            check(!shown.active || shown.ai >= kAiDying, name("... on both").c_str());
        }

        // A door or a button used by the partner: it goes on both, the
        // same, and by the host's word.
        int used = 0, went = 0, agreed = 0;
        for (int r = 0; r < host.logic.recordCount && used < 12; ++r)
        {
            const LogicRecord &record = host.logic.records[r];
            if ((record.kind != static_cast<std::uint8_t>(LogicKind::Door) && record.kind != static_cast<std::uint8_t>(LogicKind::DoorRotating) &&
                 record.kind != static_cast<std::uint8_t>(LogicKind::Button)) ||
                record.brush == kNoBrush || host.logic.states[r].dead || host.logic.states[r].move != MoveState::AtBottom ||
                !logicMasterAllows(host.logic, r))
                continue;
            ++used;
            const BrushState &here = host.logic.brushStates[record.brush], &shown = there.logic.brushStates[record.brush];
            const BrushState was = here;
            logicUse(there.logic, there.player, r, -1, kUseSet);
            netUsed(*t.c[1]->match, r);
            const bool alone = std::memcmp(&shown.pos, &was.pos, sizeof(was.pos)) == 0;
            settle(25);
            const auto off = [](const BrushState &a, const BrushState &b)
            {
                fx most = 0;
                for (int k = 0; k < 3; ++k)
                    most = std::max(most, std::abs(a.pos[k] - b.pos[k]));
                return most;
            };
            went += host.logic.states[r].move != MoveState::AtBottom;
            settle(150);
            const bool same = off(here, shown) <= fxFromInt(8) && alone;
            agreed += same;
            if (!same)
                std::printf("    record %d (kind %d), brush %d: %d units apart%s\n", r, record.kind, record.brush, fxToInt(off(here, shown)),
                            alone ? "" : ", moved there at once");
        }
        std::printf("  %s: %d doors and buttons used by the partner: %d went, %d stand alike after it\n", map, used, went, agreed);
        check(used > 0 && went > 0, name("the partner's USE goes to the host").c_str());
        check(agreed == used, name("what was used stands alike on both").c_str());

        // Something lying about, taken by the partner: once, and gone on both.
        int taken = 0, gone = 0, things = 0;
        for (int i = 0; i < static_cast<int>(host.view.actorCount) && things < 4; ++i)
        {
            const ActorState &item = host.actors.states[i];
            if (!item.active || item.kind != static_cast<std::uint8_t>(ActorKind::Item) || item.item != static_cast<std::uint8_t>(ItemKind::Battery))
                continue;
            ++things;
            there.player.inv.armor = 0;
            there.player.inv.have |= kHaveSuit;
            const fx at[3] = {item.pos[0], item.pos[1], item.pos[2] + kStandingFeet};
            for (int f = 0; f < 30; ++f)
            {
                put(there.player, at);
                t.tick();
            }
            taken += there.player.inv.armor > 0;
            gone += !host.actors.states[i].active && !there.actors.states[i].active;
        }
        std::printf("  %s: %d batteries walked over by the partner: %d taken, %d gone on both\n", map, things, taken, gone);
        check(taken == things && gone == things, name("what the partner takes is theirs, and gone").c_str());

        // In the end, everything stands alike.
        settle(120);
        int apart = 0, states = 0, one = 0;
        for (int b = 0; b < host.logic.brushCount; ++b)
        {
            const BrushState &h = host.logic.brushStates[b], &g = there.logic.brushStates[b];
            bool same = h.active == g.active;
            for (int k = 0; same && h.active && k < 3; ++k)
                same = std::abs(h.pos[k] - g.pos[k]) <= fxFromInt(8);
            apart += !same;
        }
        for (int r = 0; r < host.logic.recordCount; ++r)
        {
            if (!hldata::detail::coopRecordTold(host.logic.records[r].kind))
                continue;
            const LogicState &h = host.logic.states[r], &g = there.logic.states[r];
            const bool same = h.dead == g.dead && h.running == g.running &&
                              (!hldata::detail::coopBitsTold(host.logic.records[r].kind) || h.bits == g.bits);
            states += !same;
            if (!same)
                std::printf("    record %d (kind %d): dead %d %d, running %d %d, bits %u %u\n", r, host.logic.records[r].kind, h.dead, g.dead,
                            h.running, g.running, h.bits, g.bits);
        }
        for (int i = 0; i < static_cast<int>(host.view.actorCount); ++i)
        {
            const ActorState &h = host.actors.states[i], &g = there.actors.states[i];
            const bool same = h.active == g.active && (!h.active || (h.kind == g.kind && h.item == g.item && h.model == g.model));
            one += !same;
            if (!same)
                std::printf("    actor %d: active %d %d, kind %d %d\n", i, h.active, g.active, h.kind, g.kind);
        }
        std::printf("  %s: %d frames, %lld bytes each on average, %d the longest; in the end %d brushes, %d records and %d actors differ\n", map,
                    t.frames, static_cast<long long>(t.bytes / t.frames), t.most, apart, states, one);
        check(t.most <= kNetCmdBytes, name("no frame is longer than the air takes").c_str());
        check(apart == 0, name("every brush stands alike").c_str());
        check(states == 0, name("every record that shows is alike").c_str());
        check(one <= 1, name("whoever is there is there on both").c_str());
    }
} // namespace

int main()
{
    activeGame = kGameDecay;
    const char *valve = std::getenv("HLDS_VALVE_DIR");
    const std::filesystem::path decay =
        valve != nullptr && *valve != '\0' ? gameBeside(valve, "decay") : std::filesystem::path();
    if (decay.empty() || !std::filesystem::exists(decay / "maps" / "dy_accident2.bsp"))
    {
        std::printf("test_coop: Decay is not installed beside HLDS_VALVE_DIR: not played\n");
        return 77;
    }
    // (A part of it, to run them side by side: HLDS_COOP_PART=fight, or the
    // name of a map.)
    const char *part = std::getenv("HLDS_COOP_PART");
    const auto wanted = [&](const char *name) { return part == nullptr || *part == '\0' || std::string(part) == name; };
    for (const char *map : {"dy_accident2", "dy_dampen"})
        if (wanted("fight"))
            testBothFought(decay.string(), map);
    for (const char *map : {"dy_accident2", "dy_dampen"})
        if (wanted(map))
            testInStep(decay.string(), map, 10, 60);
    for (const char *map : {"dy_accident2", "dy_dampen", "dy_dorms", "dy_alien"})
        if (wanted((std::string("fight ") + map).c_str()))
            testInStep(decay.string(), map, 10, 60, true);
    for (const char *map : {"dy_accident2", "dy_dampen"})
        if (wanted((std::string("pair ") + map).c_str()))
            testPair(decay.string(), map);
    if (wanted("left dy_accident2"))
        testLeftAlone(decay.string(), "dy_accident2", {-100, 1240, -160}, {-100, 1400, -160});
    if (g_failures == 0)
        std::printf("test_coop: ok\n");
    return g_failures == 0 ? 0 : 1;
}
