// Decay played by two (shared/HlCoop.hpp): the host's monsters mind both
// players. With HLDS_VALVE_DIR and Decay installed beside that folder, on the
// game's own maps.

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <map>
#include <memory>
#include <string>

#include "HlCoopSync.hpp"
#include "HlSaveState.hpp"
#include "CoopPair.hpp"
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

    /// A place of the mod's map, on the map played: the disc has two of them
    /// laid out from elsewhere.
    struct Shift
    {
        int by[3] = {0, 0, 0};
        explicit Shift(const char *map)
        {
            if (activeEdition != kEditionPs2)
                return;
            if (std::strcmp(map, "dy_accident2") == 0)
                by[0] = 933, by[1] = 1113, by[2] = -361;
            else if (std::strcmp(map, "dy_dorms") == 0)
                by[0] = -1102, by[1] = -365, by[2] = 12;
        }
        fx x(int at) const { return fxFromInt(at + by[0]); }
        fx y(int at) const { return fxFromInt(at + by[1]); }
        fx z(int at) const { return fxFromInt(at + by[2]); }
    };

    /// One player on top of the other, on either console: dy_dorms's way on is
    /// a vent over a bench, too high for one alone.
    void testClimbed(const std::string &decay)
    {
        const char *const map = "dy_dorms";
        const Shift by(map);
        for (int n = 0; n < 2; ++n) // (who climbs)
        {
            Pair t;
            if (!t.load(decay, map, 0))
            {
                check(false, "dy_dorms cooks");
                return;
            }
            t.begin(0);
            const std::string who = std::string(map) + (n == 0 ? ", the host" : ", the partner");
            LogicWorld &w = t.c[0]->g().logic;
            for (int r = 0; r < w.recordCount; ++r)
            {
                fx lo[3], hi[3];
                if (w.records[r].kind == static_cast<std::uint8_t>(LogicKind::Breakable) && hldata::detail::usableBox(w, w.records[r], lo, hi) &&
                    lo[0] >= by.x(2965) && hi[0] <= by.x(2981) && lo[1] > by.y(600) && hi[1] < by.y(800))
                    logicStrike(w, t.c[0]->g().player, r, 2000, kDmgGeneric, true);
            }
            Game *const g[2] = {&t.c[0]->g(), &t.c[1]->g()};
            const fx under[3] = {by.x(3012), by.y(701), by.z(744 + 18)};
            const fx over[3] = {by.x(3012), by.y(701), by.z(744 + 36 + 37)};
            const auto run = [&](int frames, const MoveCommand &way)
            {
                for (int f = 0; f < frames; ++f)
                {
                    for (int m = 0; m < 2; ++m)
                    {
                        MoveCommand still;
                        still.duck = true;
                        const MoveCommand &does = m == n ? way : still;
                        playerMove(g[m]->player, does, g[m]->move, kPlayerTick), playerMove(g[m]->player, does, g[m]->move, kPlayerTick);
                        g[m]->player.health = 100;
                    }
                    t.tick();
                }
            };
            for (int f = 0; f < 90; ++f)
                t.tick(); // (both are in)
            put(g[1 - n]->player, under);
            g[1 - n]->player.ducked = true;
            fx aside[3] = {under[0], under[1] + fxFromInt(100), by.z(724 + 37)};
            put(g[n]->player, aside);
            run(15, MoveCommand());
            put(g[n]->player, over);
            g[n]->player.ducked = false;
            run(30, MoveCommand());
            const PlayerState &climber = g[n]->player;
            const int feet = fxToInt(climber.origin[2]) - (climber.ducked ? 18 : 36);
            check(climber.onGround && std::abs(feet - fxToInt(by.z(780))) <= 2, (who + ": stands on the other").c_str());
            check(std::abs(g[1 - n]->player.origin[2] - under[2]) <= fxFromInt(1), (who + ": ... who stays where they are").c_str());
            MoveCommand up;
            up.forward = 1;
            up.forwardXY[0] = -kFxOne, up.forwardXY[1] = 0;
            up.rightXY[0] = 0, up.rightXY[1] = kFxOne;
            int highest = 0;
            for (int f = 0; f < 60 && climber.origin[0] > by.x(2950); ++f)
            {
                up.jump = up.duck = f >= 3; // (a step first)
                run(1, up);
                highest = std::max(highest, fxToInt(climber.origin[2]) - (climber.ducked ? 18 : 36));
            }
            std::printf("  %s: stood at %d on the other, up to %d in a jump; now at %d %d %d\n", who.c_str(), feet, highest, fxToInt(climber.origin[0]),
                        fxToInt(climber.origin[1]), fxToInt(climber.origin[2]));
            check(climber.origin[0] <= by.x(2950) && climber.origin[2] > by.z(824), (who + ": ... and climbs into the vent from there").c_str());
        }
    }

    /// The link goes, both ways or one: neither console runs a step of the
    /// mission until it is back, and they go on as they were.
    void testHeld(const std::string &decay, const char *map)
    {
        for (int way = 0; way < 3; ++way) // (both, to the partner, to the host)
        {
            Pair t;
            if (!t.load(decay, map, 10))
            {
                check(false, (std::string(map) + " cooks").c_str());
                return;
            }
            t.begin(0);
            static constexpr const char *kWay[] = {"the link lost", "the host not heard", "the partner not heard"};
            const auto name = [&](const char *what) { return std::string(map) + ", " + kWay[way] + ": " + what; };
            for (int f = 0; f < 150; ++f)
                t.tick();
            check(!coopHeld(*t.c[0]->match) && !coopHeld(*t.c[1]->match), name("they play before it").c_str());
            t.cutDown = way != 2;
            t.cutUp = way != 1;
            for (int f = 0; f < 45; ++f)
                t.tick();
            const auto state = [&](int n) {
                Game &g = t.c[n]->g();
                return takeMapState(g.logic, g.player, 1);
            };
            check(coopHeld(*t.c[0]->match) && coopHeld(*t.c[1]->match), name("both stand still").c_str());
            const std::vector<std::uint8_t> was[2] = {state(0), state(1)};
            const int steps[2] = {t.steps[0], t.steps[1]};
            for (int f = 0; f < 30 * 30; ++f)
                t.tick();
            for (int n = 0; n < 2; ++n)
                check(t.steps[n] == steps[n] && state(n) == was[n], name("nothing has moved in half a minute").c_str());
            t.cutDown = t.cutUp = false;
            int until = 0;
            while ((coopHeld(*t.c[0]->match) || coopHeld(*t.c[1]->match)) && until < 100)
            {
                t.tick();
                ++until;
            }
            const int apart = std::abs((t.steps[0] - steps[0]) - (t.steps[1] - steps[1]));
            check(until < 20 && apart < 10, name("both go on, at once").c_str());
            for (int f = 0; f < 150; ++f)
                t.tick();
            Game &host = t.c[0]->g(), &there = t.c[1]->g();
            int differ = 0;
            for (int i = 0; i < static_cast<int>(host.view.actorCount); ++i)
                differ += host.actors.states[i].active != there.actors.states[i].active &&
                          host.actors.states[i].kind != static_cast<std::uint8_t>(ActorKind::Item);
            check(differ == 0 && there.player.health == t.coop[0].partner.health, name("and are the same after it").c_str());
            std::printf("  %s, %s: %d steps and none in 30 s; on again after %d frames, %d apart; %d actors differ\n", map, kWay[way],
                        steps[0], until, apart, differ);
        }
    }

    /// The partner's console is switched off, and comes back to the mission
    /// as it stands: the same map, laid to the last byte, the partner where
    /// and as they were, and the two alike as they go on.
    void testRejoin(const std::string &decay, const char *map)
    {
        const auto name = [&](const char *what) { return std::string(map) + ", come back to: " + what; };
        Pair t;
        if (!t.load(decay, map, 10))
        {
            check(false, (std::string(map) + " cooks").c_str());
            return;
        }
        t.begin(0);
        Game &host = t.c[0]->g();
        for (int f = 0; f < 60; ++f)
            t.tick();
        // Something behind them: the partner before a few monsters, some shot.
        {
            Game &there = t.c[1]->g();
            const fx away[3] = {fxFromInt(-7900), fxFromInt(-7900), fxFromInt(-7900)};
            int met = 0;
            for (int i = 0; i < static_cast<int>(host.view.actorCount) && met < 5; ++i)
            {
                const ActorState &actor = host.actors.states[i];
                if (!actor.active || !(isMonster(actor.kind) || isGrunt(actor.kind)) || actor.ai >= kAiDying || actor.script >= 0)
                    continue;
                fx to[3] = {actor.pos[0], actor.pos[1], actor.pos[2] + kStandingFeet + fxFromInt(2)};
                fx sine, cosine;
                fxSinCos(actor.yaw, sine, cosine);
                to[0] += cosine * 120;
                to[1] += sine * 120;
                if (!positionFree(host.move, false, to))
                    continue;
                if (++met & 1)
                    netSay(*t.c[1]->match, netEvent(NetEventType::CoopStruck, 0, i, 400, static_cast<int>(kDmgBlast)));
                for (int f = 0; f < 90; ++f)
                {
                    put(there.player, to);
                    put(host.player, away);
                    host.player.health = 30000;
                    there.player.health = 80;
                    t.tick();
                }
            }
            // (What they carry, that the host is to know.)
            there.player.inv.have = 1u | 1u << kWeaponGlock | 1u << kWeaponShotgun;
            there.player.inv.current = kWeaponShotgun;
            there.player.inv.clipShotgun = 5;
            there.player.inv.ammoBuck = 37;
            there.player.inv.ammo9mm = 141;
            if (there.player.arsenal != nullptr)
                there.player.arsenal->uranium = 66;
            t.coop[1].lampOn = true;
            t.coop[1].lampCharge = 40000;
            there.player.health = 61;
            // (Where nobody is after them: the last blow would be the host's
            // to count, and not theirs yet.)
            for (int f = 0; f < 90; ++f)
            {
                put(there.player, t.c[1]->spawns.back().pos);
                put(host.player, away);
                host.player.health = 30000;
                there.player.health = 61;
                there.player.inv.armor = 23;
                t.tick();
            }
        }
        const PlayerState before = t.c[1]->g().player;
        // Off it goes.
        t.away = true;
        for (int f = 0; f < 60; ++f)
            t.tick();
        check(coopHeld(*t.c[0]->match), name("the host stands still").c_str());
        netHostLeave(t.c[0]->match->host(), 1);
        t.coop[0].hold.waiting = true;
        const auto stateOf = [](Game &g) { return takeMapState(g.logic, g.player, 7); };
        const std::vector<std::uint8_t> stands = stateOf(host);
        const int steps = t.steps[0];
        for (int f = 0; f < 300; ++f)
            t.tick();
        check(t.steps[0] == steps && stateOf(host) == stands, name("and nothing moves in it").c_str());

        // What it is sent.
        MissionHead head = coopPartnerKept(t.coop[0], host.logic);
        head.digest = crc32(stands.data(), static_cast<std::uint32_t>(stands.size()));
        missionSeal(head, stands);
        std::vector<std::uint8_t> sent(sizeof(head) + stands.size());
        std::memcpy(sent.data(), &head, sizeof(head));
        std::memcpy(sent.data() + sizeof(head), stands.data(), stands.size());
        MissionHead got;
        for (const std::size_t at : {std::size_t(9), sizeof(head) + 5, sent.size() - 1})
        {
            std::vector<std::uint8_t> spoilt = sent;
            spoilt[at] ^= 0x10;
            check(!missionRead(spoilt.data(), spoilt.size(), got), name("one that is damaged is refused").c_str());
        }
        check(!missionRead(sent.data(), sent.size() - 1, got), name("one that is cut short is refused").c_str());
        check(missionRead(sent.data(), sent.size(), got), name("it is read").c_str());

        // Another console altogether: nothing of the mission in it.
        t.c[1] = console(decay.c_str(), map, NetMatch::Role::Client, 1, "Colette");
        t.coop[1] = CoopGame();
        t.c[1]->model = t.c[0]->model;
        t.c[1]->spawns = t.c[0]->spawns;
        netHostJoin(t.c[0]->match->host(), 1);
        t.away = false;
        t.loading = true;
        for (int f = 0; f < 30; ++f)
            t.tick();
        check(netPlaced(*t.c[1]->match) && t.steps[0] == steps, name("it is linked, and the host waits yet").c_str());
        Game &there = t.c[1]->g();
        const std::uint8_t *save = sent.data() + sizeof(got);
        const bool laid = layMapState(save, got.bytes, there.logic, there.player, 7);
        const std::vector<std::uint8_t> has = stateOf(there);
        check(laid && crc32(has.data(), static_cast<std::uint32_t>(has.size())) == got.digest, name("its map is the host's, to the byte").c_str());
        bool lampOn = false;
        std::int32_t lampCharge = 0;
        check(missionPlace(got, there.player, lampOn, lampCharge), name("what they carry is known").c_str());
        t.c[1]->match->resumes = true;
        t.begin(1);
        t.loading = false;
        const int bodies = t.c[1]->match->firstActor;
        check(bodies >= 0 && !there.actors.states[bodies + 1].active, name("no body of their own stands where they do").c_str());
        const PlayerState &after = there.player;
        int off = 0;
        for (int k = 0; k < 3; ++k)
            off = std::max(off, std::abs(fxToInt(after.origin[k] - before.origin[k])));
        std::printf("  %s: %d bytes sent; the partner put %d units from where they were, health %d (%d), armour %d (%d)\n", map,
                    static_cast<int>(sent.size()), off, after.health, before.health, after.inv.armor, before.inv.armor);
        check(off <= 40, name("they are where they were").c_str());
        check(after.health == before.health && after.inv.armor == before.inv.armor, name("as well as they were").c_str());
        check(after.inv.have == before.inv.have && after.inv.current == before.inv.current && after.inv.clipShotgun == before.inv.clipShotgun &&
                  after.inv.ammoBuck == before.inv.ammoBuck && after.inv.ammo9mm == before.inv.ammo9mm && lampOn && lampCharge == 40000 &&
                  (after.arsenal == nullptr || after.arsenal->uranium == 66),
              name("with what they carried").c_str());
        for (int f = 0; f < 60; ++f)
            t.tick();
        check(t.steps[0] == steps && t.steps[1] > 0 && coopHeld(*t.c[1]->match) && stateOf(host) == stands,
              name("neither goes on before the host says so").c_str());
        const int theirs = t.steps[1];
        coopResume(*t.c[0]->match, host.logic);
        for (int f = 0; f < 20; ++f)
            t.tick();
        const int apart = std::abs((t.steps[0] - steps) - (t.steps[1] - theirs));
        check(t.steps[0] > steps + 5 && t.steps[1] > theirs + 5 && apart < 10, name("both go on, at once").c_str());
        check(t.coop[0].here && after.health > 0 && t.c[1]->match->spawns == 1, name("nobody has come in anew").c_str());
        for (int f = 0; f < 150; ++f)
            t.tick();
        int differ = 0, moved = 0;
        for (int i = 0; i < static_cast<int>(host.view.actorCount); ++i)
        {
            const ActorState &a = host.actors.states[i], &b = there.actors.states[i];
            differ += a.active != b.active && a.kind != static_cast<std::uint8_t>(ActorKind::Item);
            if (a.active && b.active && isMonster(a.kind))
                for (int k = 0; k < 2; ++k)
                    moved += std::abs(fxToInt(a.pos[k] - b.pos[k])) > 64;
        }
        for (int b = 0; b < host.logic.brushCount; ++b)
            for (int k = 0; k < 3; ++k)
                differ += std::abs(fxToInt(host.logic.brushStates[b].pos[k] - there.logic.brushStates[b].pos[k])) > 40;
        check(differ == 0 && moved == 0, name("and are the same after it").c_str());
        check(t.coop[0].partner.health == there.player.health, name("with one health for the partner").c_str());
        std::printf("  %s: on again, %d steps apart; %d actors or brushes differ, %d monsters are elsewhere\n", map, apart, differ, moved);
    }

    /// A checkpoint: made at a quiet moment and not before, and what both
    /// consoles begin again from, alike.
    void testKeep(const std::string &decay, const char *map)
    {
        const auto name = [&](const char *what) { return std::string(map) + ", a checkpoint: " + what; };
        Pair t;
        if (!t.load(decay, map, 10))
        {
            check(false, (std::string(map) + " cooks").c_str());
            return;
        }
        t.begin(0);
        Game &host = t.c[0]->g();
        const auto stateOf = [](Game &g) { return takeMapState(g.logic, g.player, 7); };
        NetMatch &match = *t.c[0]->match;
        // Until the first is due; at the most a minute of it.
        int first = -1;
        for (int f = 0; f < 1800 && first < 0; ++f)
        {
            t.tick();
            // (Nobody walks here: what the movement would say of them.)
            host.player.onGround = t.c[1]->g().player.onGround = true;
            if (coopKeepDue(match, host.logic, host.player, 33))
                first = f;
        }
        std::printf("  %s: the first after %d ms\n", map, first * 33);
        check(first >= CoopCalm::kCalmMs / 33 - 2, name("one, once it has been quiet a while").c_str());
        if (first < 0)
        {
            const CoopGame &c = t.coop[0];
            const PlayerState &a = host.player, &b = c.partner;
            int after = 0, shots = 0;
            for (int i = 0; host.actors.ai != nullptr && i < host.actors.count && i < host.actors.ai->actorCount; ++i)
                after += host.actors.ai->slotOf[i] >= 0 && host.actors.ai->monsters[host.actors.ai->slotOf[i]].enemy != -1;
            for (const Projectile &shot : host.actors.shots)
                shots += shot.active;
            std::printf("  here %d told %d carry %x end %d camera %d/%d fading %d shake %d; host %d %d %d %d, partner %d %d %d %d; %d enemies, %d shots\n",
                        c.here, c.toldCount, c.carryHas, static_cast<int>(host.logic.missionEndMs), static_cast<int>(host.logic.camera),
                        static_cast<int>(c.screen.camera), host.logic.fading, static_cast<int>(host.logic.shakeMs), static_cast<int>(a.health),
                        a.onGround, a.onLadder, static_cast<int>(a.waterLevel), static_cast<int>(b.health), b.onGround, b.onLadder,
                        static_cast<int>(b.waterLevel), after, shots);
            return;
        }
        coopKept(t.coop[0], host.player);
        // Not again at once, nor for time alone.
        CoopCalm &calm = t.coop[0].calm;
        const auto due = [&](int steps) {
            for (int f = 0; f < steps; ++f)
                if (coopKeepDue(match, host.logic, host.player, 33))
                    return true;
            return false;
        };
        check(!due(300), name("no other at once").c_str());
        calm.sinceMs = CoopCalm::kApartMs;
        check(!due(300), name("nor where the last one was").c_str());
        calm.at[1][0] += fxFromInt(CoopCalm::kFar + 40);
        check(due(300), name("but some way on").c_str());
        // What keeps one back.
        const auto keptBack = [&](const char *what, auto &&set) {
            const PlayerState was = host.player, partner = t.coop[0].partner;
            const std::uint8_t carry = t.coop[0].carryHas;
            const std::int32_t end = host.logic.missionEndMs;
            const std::int16_t camera = static_cast<std::int16_t>(host.logic.camera);
            set();
            check(!coopQuiet(match, host.logic, host.player), name(what).c_str());
            host.player = was;
            t.coop[0].partner = partner;
            t.coop[0].carryHas = carry;
            host.logic.missionEndMs = end;
            host.logic.camera = camera;
        };
        check(coopQuiet(match, host.logic, host.player), name("quiet, as they stand").c_str());
        keptBack("not with one in the air", [&] { host.player.onGround = false; });
        keptBack("not with the partner in the air", [&] { t.coop[0].partner.onGround = false; });
        keptBack("not with one dead", [&] { t.coop[0].partner.health = 0; });
        keptBack("not before what they carry is known", [&] { t.coop[0].carryHas = 1; });
        keptBack("not once the mission is over", [&] { host.logic.missionEndMs = 100; });
        keptBack("not while a camera has them", [&] { host.logic.camera = 0; });
        if (host.actors.ai != nullptr)
        {
            AiWorld &ai = *host.actors.ai;
            int tried = 0, held = 0;
            for (int i = 0; i < host.actors.count && i < ai.actorCount; ++i)
            {
                const int slot = ai.slotOf[i];
                if (slot < 0 || !host.actors.states[i].active || host.actors.states[i].ai >= kAiDying)
                    continue;
                const auto enemy = ai.monsters[slot].enemy;
                for (const int who : {static_cast<int>(kAiPlayer), match.firstActor + 1})
                {
                    ai.monsters[slot].enemy = static_cast<decltype(ai.monsters[slot].enemy)>(who);
                    ++tried;
                    held += !coopQuiet(match, host.logic, host.player);
                }
                ai.monsters[slot].enemy = enemy;
            }
            std::printf("  %s: %d of %d enemies hold it back\n", map, held, tried);
            check(tried == held, name("not with anyone after either").c_str());
        }

        // Made: as the host has it, and both begin again from the one file.
        calm.any = true;
        MissionHead head = coopPartnerKept(t.coop[0], host.logic);
        const std::vector<std::uint8_t> stands = stateOf(host);
        head.digest = crc32(stands.data(), static_cast<std::uint32_t>(stands.size()));
        head.number = 1;
        missionSeal(head, stands);
        {
            // (A save's: how they came in before it, the console's own after.)
            std::vector<std::uint8_t> state;
            Arrival came{};
            appendArrival(state, came);
            state.insert(state.end(), stands.begin(), stands.end());
            check(savedMapCrc(state) == head.digest, name("known by a save's own bytes").c_str());
            state.insert(state.end(), 40, 7);
            check(savedMapCrc(state) == head.digest, name("whatever follows them").c_str());
            state.resize(200);
            check(savedMapCrc(state) == 0, name("and not by a part of them").c_str());
        }
        const PlayerState were[2] = {host.player, t.c[1]->g().player};
        const int model = t.c[0]->model;
        Pair u;
        check(u.load(decay, map, 10), name("the map again").c_str());
        for (int n = 0; n < 2; ++n)
        {
            Game &g = u.c[n]->g();
            check(layMapState(stands.data(), head.bytes, g.logic, g.player, 7), name("it is laid").c_str());
            const std::vector<std::uint8_t> has = stateOf(g);
            check(crc32(has.data(), static_cast<std::uint32_t>(has.size())) == head.digest, name("the same on both, to the byte").c_str());
            if (n == 0)
            {
                // (The host's own place is the save's to say: placeFromSave.)
                Arsenal *const arsenal = g.player.arsenal;
                g.player = were[0];
                g.player.arsenal = arsenal;
            }
            else
            {
                bool lampOn = false;
                std::int32_t lampCharge = 0;
                check(missionPlace(head, g.player, lampOn, lampCharge), name("what the partner carries").c_str());
            }
            u.c[n]->match->resumes = true;
            u.c[n]->model = model;
        }
        u.begin(0);
        u.c[0]->match->resumes = false;
        const int bodies = u.c[0]->match->firstActor;
        for (int f = 0; f < 60; ++f)
        {
            u.tick();
            if (u.c[1]->match->playing)
                u.c[1]->match->resumes = false;
        }
        check(!coopHeld(*u.c[0]->match) && !coopHeld(*u.c[1]->match) && u.steps[0] > 20 && u.steps[1] > 20, name("both go on").c_str());
        for (int n = 0; n < 2; ++n)
        {
            const PlayerState &is = u.c[n]->g().player;
            int off = 0;
            for (int k = 0; k < 3; ++k)
                off = std::max(off, std::abs(fxToInt(is.origin[k] - were[n].origin[k])));
            check(off <= 40 && is.health == were[n].health && is.inv.have == were[n].inv.have,
                  name(n == 0 ? "the host as they were" : "the partner as they were").c_str());
        }
        check(bodies >= 0 && u.coop[0].here && u.c[0]->g().actors.states[bodies + 1].active && !u.c[0]->g().actors.states[bodies].active,
              name("the partner is seen, and the host is not in their own way").c_str());
        for (int f = 0; f < 240; ++f)
            u.tick();
        Game &a = u.c[0]->g(), &b = u.c[1]->g();
        int differ = 0, elsewhere = 0;
        for (int i = 0; i < static_cast<int>(a.view.actorCount); ++i)
        {
            const ActorState &x = a.actors.states[i], &y = b.actors.states[i];
            differ += x.active != y.active && x.kind != static_cast<std::uint8_t>(ActorKind::Item);
            if (x.active && y.active && isMonster(x.kind))
                for (int k = 0; k < 2; ++k)
                    elsewhere += std::abs(fxToInt(x.pos[k] - y.pos[k])) > 64;
        }
        for (int m = 0; m < a.logic.brushCount; ++m)
            for (int k = 0; k < 3; ++k)
                differ += std::abs(fxToInt(a.logic.brushStates[m].pos[k] - b.logic.brushStates[m].pos[k])) > 40;
        std::printf("  %s: begun again, %d actors or brushes differ, %d monsters are elsewhere\n", map, differ, elsewhere);
        check(differ == 0 && elsewhere == 0, name("and stay alike").c_str());
    }

    /// The grades by themselves, and what a card keeps of them.
    void testBook()
    {
        const auto mark = [](int a, int b, int c) { return static_cast<std::uint32_t>(a | b << 10 | c << 20); };
        const MissionMarks marks{mark(100, 150, 250), mark(14, 10, 5), mark(75, 60, 45)};
        const auto graded = [&](int damage, int kills, int shots, int hits) {
            MissionTally did;
            MissionTally::add(did.damage, damage);
            did.shots = static_cast<std::uint16_t>(shots), did.hits = static_cast<std::uint16_t>(hits);
            const MissionGrades g = missionGrade(marks, did, kills);
            return std::string{gradeLetter(g.damage), gradeLetter(g.kills), gradeLetter(g.aim), gradeLetter(g.whole)};
        };
        check(graded(100, 14, 100, 75) == "AAAA", "grades: an A is had at its mark");
        check(graded(101, 13, 100, 74) == "BBBB", "grades: and a B just short of it");
        check(graded(250, 5, 100, 45) == "CCCC", "grades: a C at its own");
        check(graded(251, 4, 100, 44) == "DDDD", "grades: under them all, a D");
        check(graded(0, 0, 0, 0) == "ADDC", "grades: no shot fired is a D for the aim");
        check(graded(0, 20, 50, 23) == "AACA", "grades: the whole is the mean, its fraction dropped");
        check(graded(120, 20, 50, 23) == "BACB", "grades: 0, 1 and 2 are a B");
        check(graded(1 << 20, 20, 32767, 32767) == "DAAB", "grades: more than there is room to count");
        MissionTally much;
        much.shots = much.hits = 0x7FFF;
        much.fired(true);
        check(much.shots == 0x7FFF && much.hits == 0x7FFF, "grades: nor counted round to nothing");

        MissionBook book;
        check(book.open(0) && book.open(1) && !book.open(2) && !book.open(decay::kMissionBonus), "book: the first two, with nothing done");
        check(!book.open(-1) && !book.open(decay::kMissionCount), "book: nor what is no mission");
        const MissionGrades good{0, 0, 0, 0}, fair{1, 1, 1, 1};
        const MissionGrades both[2] = {good, good}, first[2] = {good, fair}, second[2] = {fair, good};
        book.won(0, nullptr);
        check(book.best[0][0] == kGradeNone && !book.open(2), "book: the one with no grade is done, and has none");
        book.won(1, first);
        check(book.open(2) && !book.open(3), "book: one won opens the next alone");
        check(book.best[1][0] == kGradeA && book.best[1][1] == 1, "book: each has their own");
        for (int i = 2; i < decay::kMissionBonus; ++i)
            check(!book.won(i, decay::missionGraded(i) ? both : nullptr), "book: the bonus stays shut");
        check(!book.open(decay::kMissionBonus), "book: with one B of the second player's");
        check(book.won(1, second), "book: an A in another run opens it, whichever mission that is");
        check(book.open(decay::kMissionBonus) && book.best[1][0] == kGradeA, "book: and nobody's best is made worse");
        check(!book.won(1, both), "book: it is news once");
        int graded_ = 0;
        for (int i = 0; i < decay::kMissionBonus; ++i)
            graded_ += decay::missionGraded(i);
        check(graded_ == 9, "book: nine are graded");
        check(decay::missionOf("dy_fubar") == 9 && decay::missionOf("dy_") == -1 && decay::missionOf("c1a0") == -1, "book: by their maps' names");
        check(std::string(decay::missionAfter("dy_accident1")) == "dy_accident2" && std::string(decay::missionAfter("dy_fubar")) == "dy_outro" &&
                  decay::missionAfter("dy_outro") == nullptr && decay::missionAfter("dy_alien") == nullptr && decay::missionAfter("c1a0") == nullptr,
              "book: what comes after each");
    }

    /// A mission won: what each of the two did is counted once, on their own
    /// console or the host's, goes with a checkpoint, and both consoles come
    /// to the same grades.
    void testGrades(const std::string &decay, const char *map)
    {
        const auto name = [&](const char *what) { return std::string(map) + ", graded: " + what; };
        Pair t;
        if (!t.load(decay, map, 10))
        {
            check(false, (std::string(map) + " cooks").c_str());
            return;
        }
        t.begin(0);
        for (int f = 0; f < 90; ++f)
            t.tick();
        Game &host = t.c[0]->g(), &there = t.c[1]->g();
        // (Each fires at the floor, at the sky, at a monster put before them.)
        const auto shoot = [&](int n, bool up) {
            Game &g = t.c[n]->g();
            WeaponState weapon;
            g.player.inv.have |= 1u << kWeaponShotgun;
            g.player.inv.current = kWeaponShotgun;
            g.player.inv.clipShotgun = 8;
            fx eye[3] = {g.player.origin[0], g.player.origin[1], g.player.origin[2] + g.player.viewHeight};
            const fx forward[3] = {0, 0, up ? kFxOne : -kFxOne}, right[3] = {0, -kFxOne, 0}, over[3] = {kFxOne, 0, 0};
            for (int f = 0; f < 60 && g.player.inv.clipShotgun == 8; ++f)
                weaponsTick(g.logic, g.player, weapon, eye, forward, right, over, true, false, 33);
            check(g.player.inv.clipShotgun == 7, name("a shot is fired").c_str());
        };
        shoot(0, false);
        shoot(0, true);
        shoot(1, false);
        check(t.coop[0].own.shots == 2 && t.coop[0].own.hits < 2 && t.coop[1].own.shots == 1, name("a shell is one shot, whatever flies out of it").c_str());
        // Killed: two by the host, one by the partner, whose console only claims it.
        int left[2] = {2, 1};
        for (int i = 0; i < static_cast<int>(host.view.actorCount) && left[0] + left[1] > 0; ++i)
        {
            const ActorState &actor = host.actors.states[i];
            if (!actor.active || !isMonster(actor.kind) || actor.ai >= kAiDying || actor.script >= 0 || !there.actors.states[i].active)
                continue;
            const int n = left[0] > 0 ? 0 : 1;
            for (int tries = 0; tries < 40 && actor.active && actor.ai < kAiDying; ++tries)
            {
                monsterHurt(t.c[n]->g().logic, i, 400, true, kHitBody);
                for (int f = 0; f < 4; ++f)
                    t.tick();
            }
            if (!actor.active || actor.ai >= kAiDying)
                --left[n];
            // (One that is dead is not killed again.)
            for (int again = 0; again < 3; ++again)
                monsterHurt(t.c[n]->g().logic, i, 5, true, kHitBody);
        }
        check(left[0] == 0 && left[1] == 0, name("three are there to be killed").c_str());
        for (int f = 0; f < 30; ++f)
            t.tick();
        const std::uint16_t *kills = host.logic.coop.value.kills;
        std::printf("  %s: %d and %d killed\n", map, kills[0], kills[1]);
        check(kills[0] == 2 && kills[1] == 1, name("each kill is whoever's it was, once").c_str());
        // Hurt: the host's player here; the partner by a fall (their console
        // alone knows) and by something of the map's (the host does it).
        const std::uint16_t was[2] = {t.coop[0].own.damage, t.coop[1].own.damage};
        host.player.health = there.player.health = 100;
        host.player.inv.armor = 50;
        playerTakeDamage(host.player, 20);
        playerTakeDamage(there.player, 7, kDmgFall);
        t.tick();
        t.coop[0].partner.health = 90;
        coopHurtNoted(t.coop[0].partner, 11, nullptr, kDmgSlash);
        for (int f = 0; f < 60; ++f)
            t.tick();
        check(t.coop[0].own.damage >= was[0] + 20 && t.coop[1].own.damage >= was[1] + 18, name("what they took, all of it, armour or not").c_str());
        check(coopCarryTally(t.coop[0].carry).damage == t.coop[1].own.damage && coopCarryTally(t.coop[0].carry).shots == t.coop[1].own.shots,
              name("the host knows the partner's").c_str());
        // Into a checkpoint and out of it.
        {
            MissionHead head = coopPartnerKept(t.coop[0], host.logic);
            const CoopGame were[2] = {t.coop[0], t.coop[1]};
            for (int n = 0; n < 2; ++n)
            {
                coopStart(*t.c[n]->match, t.c[n]->g().logic);
                check(t.coop[n].own.shots == 0 && t.c[n]->g().logic.coop.value.kills[0] == 0, name("a mission begun has counted nothing").c_str());
                coopDoneBefore(*t.c[n]->match, t.c[n]->g().logic, head);
                check(t.coop[n].own.shots == were[n].own.shots && t.coop[n].own.damage == were[n].own.damage, name("gone back to, as much as then").c_str());
                t.coop[n] = were[n];
            }
            check(kills[0] == 2 && kills[1] == 1, name("and the kills").c_str());
        }
        // Won.
        for (int i = 0; i < host.logic.recordCount; ++i)
            if (host.logic.records[i].kind == static_cast<std::uint8_t>(LogicKind::MissionEnd) && (host.logic.records[i].extra[2] & kMissionWon))
                logicUse(host.logic, host.player, i, -1, kUseOn, 0);
        for (int f = 0; f < 60; ++f)
            t.tick();
        const MissionTally at[2] = {t.coop[0].own, t.coop[1].own};
        playerTakeDamage(host.player, 5);
        playerTakeDamage(there.player, 5);
        t.tick();
        check(t.coop[0].own.damage == at[0].damage && t.coop[1].own.damage == at[1].damage, name("nothing counts once it is over").c_str());
        check(!t.coop[1].result.on, name("no result before the host says it").c_str());
        coopWon(*t.c[0]->match, host.logic);
        const int steps = t.steps[0];
        for (int f = 0; f < 40; ++f)
            t.tick();
        const CoopResult &a = t.coop[0].result, &b = t.coop[1].result;
        check(a.on && b.on && a.graded && b.graded, name("the result is on both").c_str());
        check(t.steps[0] == steps && coopHeld(*t.c[1]->match), name("which stand still for it").c_str());
        for (int p = 0; p < 2; ++p)
        {
            check(a.did[p].damage == at[p].damage && a.did[p].shots == at[p].shots && a.did[p].hits == at[p].hits && a.kills[p] == kills[p],
                  name("as each counted it").c_str());
            check(std::memcmp(&a.did[p], &b.did[p], sizeof(MissionTally)) == 0 && a.kills[p] == b.kills[p] &&
                      std::memcmp(&a.grades[p], &b.grades[p], sizeof(MissionGrades)) == 0,
                  name("the same on the two").c_str());
            std::printf("  %s: player %d: damage %d %c, kills %d %c, %d of %d shots %c: %c\n", map, p + 1, a.did[p].damage,
                        gradeLetter(a.grades[p].damage), a.kills[p], gradeLetter(a.grades[p].kills), a.did[p].hits, a.did[p].shots,
                        gradeLetter(a.grades[p].aim), gradeLetter(a.grades[p].whole));
        }
    }

    /// The two files of a card: which is written, and which gone back to.
    void testSlots()
    {
        const std::vector<std::uint8_t> save(400, 0x5A);
        std::vector<std::uint8_t> files[2];
        const auto fileOf = [&](std::uint32_t secret, int number, std::uint32_t stamp) {
            MissionHead head;
            head.secret = secret;
            head.map = 9;
            head.number = static_cast<std::int16_t>(number);
            missionSeal(head, save);
            const MissionFile file = missionFile(stamp);
            std::vector<std::uint8_t> bytes(sizeof(file) + sizeof(head) + save.size());
            std::memcpy(bytes.data(), &file, sizeof(file));
            std::memcpy(bytes.data() + sizeof(file), &head, sizeof(head));
            std::memcpy(bytes.data() + sizeof(file) + sizeof(head), save.data(), save.size());
            return bytes;
        };
        MissionSlots s;
        const auto write = [&](std::uint32_t secret, int number) {
            const int n = s.next();
            const std::uint32_t stamp = s.stamp();
            files[n] = fileOf(secret, number, stamp);
            MissionHead head;
            std::memcpy(&head, files[n].data() + sizeof(MissionFile), sizeof(head));
            s.wrote(n, head, stamp);
            return n;
        };
        const auto switchedOn = [&] {
            MissionSlots now;
            for (int n = 0; n < 2; ++n)
                now.read(n, files[n].data(), files[n].size());
            return now;
        };
        check(s.back(1, false) == -1 && s.back(1, true) == -1, "slots: nothing to go back to at first");
        const int one = write(1, 1), two = write(1, 2), three = write(1, 3);
        check(one != two && three == one, "slots: the two are written in turn");
        check(s.back(1, false) == three && s.back(1, true) == two, "slots: back to the last, and to the one before");
        check(s.back(2, false) == -1, "slots: never to another mission's");
        check(switchedOn().back(1, false) == three && switchedOn().next() == two, "slots: the same after the console was off");
        // Gone back to the one before: the next goes over the one that was the trouble.
        s.at = two;
        check(s.back(1, false) == two && s.back(1, true) == -1, "slots: gone back, there is none before");
        check(s.next() == three, "slots: and it is not written over");
        const int again = write(1, 3);
        check(s.find(1, 3) == again && s.find(1, 2) == two && s.find(1, 4) == -1, "slots: found by its number");
        // (The partner's card may hold two of a number.)
        const int newer = write(1, 3);
        check(newer != again && s.find(1, 3) == newer && switchedOn().find(1, 3) == newer, "slots: of two with one number, the later");
        // Switched off in the middle of a write: any length of the file.
        write(1, 4);
        const int last = s.at;
        const std::vector<std::uint8_t> whole = files[last];
        bool well = true;
        for (std::size_t size = 0; size < whole.size(); size += 7)
        {
            files[last].assign(whole.begin(), whole.begin() + static_cast<std::ptrdiff_t>(size));
            MissionSlots now = switchedOn();
            int from = now.back(1, false);
            MissionHead head;
            if (from == last && !missionRead(files[from].data() + sizeof(MissionFile), size - sizeof(MissionFile), head))
            {
                now.failed(from);
                from = now.back(1, false);
            }
            well = well && from == 1 - last && missionRead(files[from].data() + sizeof(MissionFile), files[from].size() - sizeof(MissionFile), head);
        }
        check(well, "slots: one cut short leaves the other");
        s.failed(last);
        check(s.at == 1 - last && s.next() == last, "slots: one that failed is written again");
        // In the lobby: this card's last, or the partner's, made after it.
        {
            MissionSlots mine;
            MissionOffer theirs{true, 5, 9, 1000};
            check(mine.latest() == -1 && missionNewer(mine, theirs), "slots: the partner's, where there is none");
            check(!missionNewer(mine, MissionOffer()), "slots: and not one nobody has");
            mine.one[0] = {true, 7, 5, 9, 900, 1};
            mine.one[1] = {true, 8, 5, 9, 1000, 2};
            check(mine.latest() == 1 && mine.madeAt(5, 900) == 0 && mine.madeAt(6, 900) == -1, "slots: the last, and one by when it was made");
            check(!missionNewer(mine, theirs), "slots: the same one on both cards is no news");
            theirs.made = 950;
            check(!missionNewer(mine, theirs), "slots: nor one made before");
            theirs.made = 1200, theirs.secret = 6;
            check(missionNewer(mine, theirs), "slots: one made after is, whichever console hosted it");
        }
        // A new mission: over the older, and then the other.
        s.at = -1;
        const int fresh = write(7, 1);
        check(s.back(7, false) == fresh && s.back(7, true) == -1, "slots: a new mission has its own alone");
    }

    /// One of the two dies: the mission is lost, on both consoles, and
    /// neither comes back into it. And won, it is won on both.
    void testEnd(const std::string &decay, const char *map, bool swapped = false)
    {
        for (int how = 0; how < 3; ++how) // (the host dies, the partner dies, won)
        {
            Pair t;
            t.swapped = swapped;
            if (!t.load(decay, map, 10))
            {
                check(false, (std::string(map) + " cooks").c_str());
                return;
            }
            for (int n = 0; n < 2; ++n)
                t.c[n]->g().logic.globals = &t.globals[n];
            t.begin(0);
            for (int f = 0; f < 60; ++f)
                t.tick();
            Game &host = t.c[0]->g(), &there = t.c[1]->g();
            const auto name = [&](const char *what) {
                static constexpr const char *kHow[] = {"the host dead", "the partner dead", "won"};
                return std::string(map) + ", " + kHow[how] + ": " + what;
            };
            check(host.logic.missionEndMs < 0 && there.logic.missionEndMs < 0, name("not over before it").c_str());
            if (how < 2)
                (how == 0 ? host : there).player.health = 0;
            for (int i = 0; how == 2 && i < host.logic.recordCount; ++i)
            {
                const LogicRecord &r = host.logic.records[i];
                if (r.kind == static_cast<std::uint8_t>(LogicKind::MissionEnd) && (r.extra[2] & kMissionWon))
                    logicUse(host.logic, host.player, i, -1, kUseOn, 0);
            }
            for (int f = 0; f < 30; ++f)
                t.tick();
            for (const Game *g : {&host, &there})
            {
                check(g->logic.missionEndMs > 0 && g->logic.missionWon == (how == 2), name("over, on both").c_str());
                check(g->logic.fading && logicFrozen(g->logic), name("the screen goes dark, nobody moves").c_str());
            }
            check(!there.logic.fadeFrom && there.logic.fadeWholeMs == host.logic.fadeWholeMs &&
                      there.logic.fadeHoldMs == host.logic.fadeHoldMs && std::abs(there.logic.fadeMs - host.logic.fadeMs) < 200,
                  name("the same dark comes on both").c_str());
            for (int f = 0; f < 200; ++f)
                t.tick();
            check(how == 2 || (how == 0 ? host : there).player.health <= 0, name("nobody comes back").c_str());
            for (int f = 0; f < 240; ++f)
                t.tick();
            check(host.logic.missionEndMs == 0, name("then the host takes them on").c_str());
        }
    }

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
        const Shift by(map);
        const fx a[3] = {by.x(hostAt[0]), by.y(hostAt[1]), by.z(hostAt[2])};
        const fx b[3] = {by.x(partnerAt[0]), by.y(partnerAt[1]), by.z(partnerAt[2])};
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

    /// A wall charger, used by the partner on their console: seen by both.
    void testUnits(const std::string &decay, const char *map)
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
        const auto name = [&](const char *what) { return std::string(map) + ": " + what; };
        const int charger = host.recordOfKind(LogicKind::HealthCharger);
        const LogicRecord &record = host.view.logic[charger];
        ActorState *const arms[2] = {units::part(host.logic, record.extra[1]), units::part(there.logic, record.extra[1])};
        ActorState *const tanks[2] = {units::part(host.logic, record.extra[2]), units::part(there.logic, record.extra[2])};
        check(arms[0] != nullptr && arms[1] != nullptr && tanks[0] != nullptr && tanks[1] != nullptr, name("a charger's models").c_str());
        if (arms[0] == nullptr || arms[1] == nullptr || tanks[0] == nullptr || tanks[1] == nullptr)
            return;
        // (Before it, a little to one side; and nobody to fight.)
        for (int i = 0; i < static_cast<int>(host.view.actorCount); ++i)
            if (isMonster(host.actors.states[i].kind) || isGrunt(host.actors.states[i].kind))
                host.actors.states[i].active = false;
        fx sine, cosine;
        fxSinCos(arms[0]->yaw, sine, cosine);
        const fx by[3] = {arms[0]->pos[0] + 40 * cosine - 15 * sine, arms[0]->pos[1] + 40 * sine + 15 * cosine, arms[0]->pos[2]};
        const auto in = [&](const char *clip)
        {
            return units::clipOf(host.actors, *arms[0]) == nameHash(clip) && units::clipOf(there.actors, *arms[1]) == nameHash(clip);
        };
        const auto stay = [&](int frames, bool used)
        {
            for (int f = 0; f < frames; ++f)
            {
                put(there.player, by);
                if (used)
                    logicUse(there.logic, there.player, charger, -1, kUseSet);
                t.tick();
            }
        };
        there.player.inv.have |= kHaveSuit;
        host.player.health = 100;
        stay(90, false);
        check(in("prep_shot"), name("a charger wakes for the partner, on both").c_str());
        const int off = static_cast<std::int16_t>(arms[0]->aimYaw - arms[1]->aimYaw);
        check(arms[1]->aimYaw != 0 && off < 1000 && off > -1000, name("... and turns to them, on both").c_str());
        there.player.health = 20;
        stay(60, true);
        check(in("shot_idle"), name("... gives them the shot, on both").c_str());
        stay(15, false);
        stay(90, false);
        check(in("prep_shot"), name("... and draws it back, on both").c_str());
        check(tanks[0]->reach < 0 && tanks[0]->reach == tanks[1]->reach, name("... its tank as empty on both").c_str());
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
        check(there.logic.coop.value.guest && !host.logic.coop.value.guest, (std::string(map) + ": the host alone runs the map").c_str());
        // (Neither has moved: with no animation a body is not seen at all.)
        for (int n = 0; n < 2; ++n)
            check(t.c[n]->other(1 - n).clip >= 0, (std::string(map) + ": who stands still from the first is seen by the other").c_str());
        for (const Game *g : {&host, &there})
            check(!g->logic.flatFalls.value && !g->logic.lampBanned.value && !g->logic.weaponsStay.value && g->logic.matchAutoaim.value < 0,
                  (std::string(map) + ": the campaign's rules, not a match's").c_str());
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
            // (Time for one beside it as well: they come a second apart.)
            for (int f = 0; f < 90; ++f)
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
    /// What the partner does to the map and the map to them: boxes pushed and
    /// pulled, a wheel turned, a door that stops for them, triggers meant for
    /// one or for both, what is written and shown on their screen.
    void testHands(const std::string &decay, const char *map)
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
        const auto name = [&](const char *what) { return std::string(map) + ": " + what; };
        const fx away[3] = {fxFromInt(-7900), fxFromInt(-7900), fxFromInt(-7900)};
        host.player.health = there.player.health = 30000;
        for (int i = 0; i < static_cast<int>(host.view.actorCount); ++i)
            if (isMonster(host.actors.states[i].kind) || isGrunt(host.actors.states[i].kind))
                host.actors.states[i].active = false; // (nobody in the way)

        // Each box, walked into from whichever side there is room at: it goes
        // that way on both; and pulled back with USE held.
        int boxes = 0, pushed = 0, pulled = 0, apart = 0, byHost = 0;
        for (int r = 0; r < host.logic.recordCount; ++r)
        {
            const LogicRecord &record = host.logic.records[r];
            if (record.kind != static_cast<std::uint8_t>(LogicKind::Pushable) || record.brush == kNoBrush)
                continue;
            const MoverHull &hull = host.logic.movers[record.brush];
            const BrushState &here = host.logic.brushStates[record.brush], &shown = there.logic.brushStates[record.brush];
            bool went = false, tried = false, back = false;
            for (int side = 0; side < 4 && !went; ++side)
            {
                const int axis = side >> 1, way = side & 1 ? 1 : -1;
                fx at[3] = {(hull.mins[0] + hull.maxs[0]) / 2, (hull.mins[1] + hull.maxs[1]) / 2, hull.mins[2] + kStandingFeet + fxFromInt(1)};
                at[axis] = (way > 0 ? hull.mins[axis] : hull.maxs[axis]) - way * fxFromInt(24);
                if (!positionFree(there.move, false, at))
                    continue;
                tried = true;
                MoveCommand cmd;
                cmd.forward = 1;
                cmd.forwardXY[axis] = way * kFxOne;
                cmd.forwardXY[1 - axis] = cmd.rightXY[axis] = 0;
                cmd.rightXY[1 - axis] = kFxOne;
                const fx from = here.pos[axis];
                const auto walk = [&](Game &who, Game &other, int frames)
                {
                    for (int f = 0; f < frames; ++f)
                    {
                        put(other.player, away);
                        playerMove(who.player, cmd, who.move, kPlayerTick);
                        t.tick();
                        if (std::getenv("HLDS_COOP_TRACE") != nullptr && f < 12)
                            std::printf("      [%d] %s at %d.%02d touches %d speed %d; box %d.%02d there %d.%02d, v %d, bits %u\n", f, &who == &host ? "he" : "she",
                                        who.player.origin[axis] >> 12, (who.player.origin[axis] & 4095) * 100 / 4096, who.player.touchedMover,
                                        fxToInt(who.player.touchVelocity[axis]), here.pos[axis] >> 12, (here.pos[axis] & 4095) * 100 / 4096,
                                        shown.pos[axis] >> 12, (shown.pos[axis] & 4095) * 100 / 4096, fxToInt(host.logic.states[r].travel[axis]),
                                        host.logic.states[r].bits);
                    }
                };
                put(there.player, at);
                walk(there, host, 45);
                const fx stopped[3] = {there.player.origin[0], there.player.origin[1], there.player.origin[2]};
                const int touches = there.player.touchedMover, ground = there.player.onGround ? there.player.groundMover : -9;
                went = (here.pos[axis] - from) * way > fxFromInt(8);
                if (!went)
                {
                    // (Would the host's own player have moved it?)
                    put(host.player, at);
                    host.player.touchedMover = -1;
                    walk(host, there, 45);
                    byHost += (here.pos[axis] - from) * way > fxFromInt(8);
                    if (std::getenv("HLDS_COOP_TRACE") != nullptr)
                        std::printf("    box %d side %d from %d %d %d: she got to %d %d %d (touch %d of %d, ground %d); he moved it %d\n", r, side, fxToInt(at[0]), fxToInt(at[1]),
                                    fxToInt(at[2]), fxToInt(stopped[0]), fxToInt(stopped[1]), fxToInt(stopped[2]), touches, record.brush, ground,
                                    fxToInt((here.pos[axis] - from) * way));
                    host.player.touchedMover = -1;
                    continue;
                }
                for (int f = 0; f < 10; ++f) // (let go of)
                {
                    there.player.touchedMover = -1;
                    t.tick();
                }
                const fx rest = here.pos[axis];
                cmd.forward = -1;
                cmd.use = true;
                for (int f = 0; f < 45; ++f)
                {
                    put(host.player, away);
                    playerMove(there.player, cmd, there.move, kPlayerTick);
                    there.logic.coop.value.heldOn = static_cast<std::int16_t>(r);
                    t.tick();
                }
                there.logic.coop.value.heldOn = -1;
                back = (rest - here.pos[axis]) * way > fxFromInt(4);
            }
            if (!tried)
                continue;
            for (int f = 0; f < 40; ++f)
            {
                there.player.touchedMover = -1;
                t.tick();
            }
            ++boxes;
            pushed += went;
            pulled += back;
            for (int k = 0; k < 3; ++k)
                apart += std::abs(here.pos[k] - shown.pos[k]) > fxFromInt(1);
        }
        std::printf("  %s: %d boxes walked into by the partner: %d pushed, %d of them pulled back; %d off afterwards; %d more moved for the host\n", map, boxes, pushed,
                    pulled, apart, byHost);
        // (The disc's dy_dampen has none that move: they are the mod's.)
        const bool none = activeEdition == kEditionPs2 && boxes == 0;
        check((none || pushed > 0) && byHost == 0, name("the partner pushes what the host would").c_str());
        check(pulled * 2 >= pushed, name("... and pulls them").c_str());
        check(apart == 0, name("... to the same place on both").c_str());

        // A wheel turned by them, for as long as they hold it.
        int wheels = 0, turned = 0, stood = 0;
        for (int r = 0; r < host.logic.recordCount; ++r)
        {
            if (host.logic.records[r].kind != static_cast<std::uint8_t>(LogicKind::MomentaryButton) || host.logic.states[r].dead ||
                !logicMasterAllows(host.logic, r))
                continue;
            ++wheels;
            put(there.player, away);
            const std::int32_t from = host.logic.states[r].phase;
            for (int f = 0; f < 20; ++f)
            {
                there.logic.coop.value.heldOn = static_cast<std::int16_t>(r);
                t.tick();
            }
            there.logic.coop.value.heldOn = -1;
            for (int f = 0; f < 10; ++f)
                t.tick();
            const std::int32_t then = host.logic.states[r].phase;
            turned += then != from;
            t.tick();
            stood += !host.logic.states[r].running;
        }
        std::printf("  %s: %d wheels held by the partner: %d turned, %d let go of\n", map, wheels, turned, stood);
        check(wheels > 0 && turned == wheels && stood == wheels, name("the partner turns wheels").c_str());

        // The screen: written on, faded, shaken; held, and all they carry
        // taken, on theirs alone.
        host.logic.coop.value.shown[0] = 0;
        host.logic.coop.value.shownCount = 1;
        host.logic.fading = true;
        host.logic.fadeFrom = false;
        host.logic.fadeMs = 0;
        host.logic.fadeWholeMs = 4000;
        host.logic.fadeHoldMs = 500;
        host.logic.fadeDark = 200;
        host.logic.fadeColour = 0x7FFF;
        host.logic.coop.value.shaken = true;
        shakeStart(host.logic, fxFromInt(5), 2000);
        there.logic.shownCount = 0;
        there.player.inv.grenades = 3;
        host.player.inv.grenades = 3;
        host.logic.coop.value.stripped = true;
        for (int n = 0; n < 2; ++n)
            t.c[n]->g().logic.globals = &t.globals[n];
        logicSetFrozen(host.logic, true);
        for (int f = 0; f < 30; ++f)
            t.tick();
        std::printf("  %s: %d messages, a fade %d of 255 in %04x there (%d here), a shake of %d; %s, %d grenades\n", map, there.logic.shownCount,
                    there.logic.fadeLevel, there.logic.fadeColour, host.logic.fadeLevel, fxToInt(there.logic.shakeAmplitude),
                    logicFrozen(there.logic) ? "held" : "free", there.player.inv.grenades);
        check(there.logic.shownCount == 1, name("what is written is written there, once").c_str());
        check(std::abs(there.logic.fadeLevel - host.logic.fadeLevel) <= 12 && there.logic.fadeLevel > 20 && there.logic.fadeColour == 0x7FFF,
              name("a fade is theirs too").c_str());
        check(there.logic.shakeAmplitude == fxFromInt(5) && there.logic.shakeMs > 0, name("a shake too").c_str());
        check(logicFrozen(there.logic), name("held there too").c_str());
        check(there.player.inv.grenades == 0 && host.player.inv.grenades == 3, name("what is taken from them is theirs alone").c_str());
        logicSetFrozen(host.logic, false);
        for (int f = 0; f < 10; ++f)
            t.tick();
        check(!logicFrozen(there.logic), name("... and let go").c_str());
    }

    /// A door closing on the partner stops for them, wherever the host is,
    /// and hurts them if it hurts.
    void testDoors(const std::string &decay, const char *map)
    {
        Pair t;
        if (!t.load(decay, map, 0))
        {
            check(false, (std::string(map) + " cooks").c_str());
            return;
        }
        t.begin(0);
        for (int f = 0; f < 60; ++f)
            t.tick();
        Game &host = t.c[0]->g(), &there = t.c[1]->g();
        const fx away[3] = {fxFromInt(-7900), fxFromInt(-7900), fxFromInt(-7900)};
        for (int i = 0; i < static_cast<int>(host.view.actorCount); ++i)
            if (isMonster(host.actors.states[i].kind) || isGrunt(host.actors.states[i].kind))
                host.actors.states[i].active = false;
        int doors = 0, stopped = 0, passed = 0, hurt = 0, hurting = 0;
        for (int r = 0; r < host.logic.recordCount && doors < 16; ++r)
        {
            const LogicRecord &record = host.logic.records[r];
            LogicState &state = host.logic.states[r];
            if (record.kind != static_cast<std::uint8_t>(LogicKind::Door) || record.brush == kNoBrush || state.dead || state.phase != 0 ||
                state.move != MoveState::AtBottom || record.waitMs < 0 || !host.logic.movers[record.brush].solid)
                continue;
            const fx rest[3] = {(host.logic.movers[record.brush].mins[0] + host.logic.movers[record.brush].maxs[0]) / 2,
                                (host.logic.movers[record.brush].mins[1] + host.logic.movers[record.brush].maxs[1]) / 2,
                                host.logic.movers[record.brush].mins[2] + kStandingFeet + fxFromInt(1)};
            put(there.player, away);
            put(host.player, away);
            // (Opened, and held there.)
            state.move = MoveState::GoingUp;
            for (int f = 0; f < 240 && state.move == MoveState::GoingUp; ++f)
            {
                put(host.player, away);
                put(there.player, away);
                t.tick();
            }
            if (state.move != MoveState::AtTop || !positionFree(host.move, false, rest))
                continue;
            ++doors;
            there.player.health = 30000;
            state.timer = 1;
            bool reached = false, shut = false;
            for (int f = 0; f < 240 && !reached; ++f)
            {
                put(host.player, away);
                put(there.player, rest);
                t.tick();
                reached = state.move == MoveState::GoingUp;
                shut = shut || state.move == MoveState::AtBottom;
            }
            stopped += reached;
            passed += shut;
            for (int f = 0; f < 5; ++f)
                t.tick();
            hurting += reached && record.damage > 0;
            hurt += reached && record.damage > 0 && there.player.health < 30000;
            put(there.player, away);
            for (int f = 0; f < 20; ++f)
                t.tick();
        }
        std::printf("  %s: %d doors closed on the partner: %d opened again, %d shut through them; %d of %d that hurt did\n", map, doors, stopped,
                    passed, hurt, hurting);
        check(doors > 0 && stopped == doors && passed == 0, (std::string(map) + ": doors stop for the partner").c_str());
        check(hurt == hurting, (std::string(map) + ": ... and hurt them if they hurt").c_str());
    }

    /// Each thing the partner throws or fires that flies, let go by a monster:
    /// it is hurt on the host.
    void testThrown(const std::string &decay, const char *map)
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
        const fx away[3] = {fxFromInt(-7900), fxFromInt(-7900), fxFromInt(-7900)};
        struct Kind
        {
            std::uint8_t kind;
            const char *name;
            int ms;
        };
        constexpr Kind kinds[] = {{kShotGrenade, "grenade", 400},   {kShotContact, "launched grenade", 5000}, {kShotSatchel, "satchel", 0x3FFFFFFF},
                                  {kShotRocket, "rocket", 5000},    {kShotSnark, "snark", 15000},             {kShotBolt, "bolt", 5000},
                                  {kShotHornet, "hornet", 5000}, {kShotMine, "mine", 2500},
                                  {kShotDisplacer, "displacer's ball", 5000}};
        for (const Kind &kind : kinds)
        {
            int tried = 0, hurt[2] = {};
            for (int i = 0; i < static_cast<int>(host.view.actorCount) && tried < 6; ++i)
            {
                ActorState &actor = host.actors.states[i];
                if (!actor.active || actor.ai >= kAiDying || !fights(actor.kind) || isTurret(actor.kind) || actor.script >= 0 ||
                    !there.actors.states[i].active)
                    continue;
                fx at[3] = {actor.pos[0] + fxFromInt(60), actor.pos[1], actor.pos[2] + fxFromInt(kind.kind == kShotSnark ? 40 : 12)};
                fx feet[3] = {actor.pos[0] + fxFromInt(60), actor.pos[1], actor.pos[2] + kStandingFeet + fxFromInt(2)};
                if (!positionFree(host.move, false, feet))
                    continue;
                ++tried;
                // By the partner, and the same by the host's own player: what
                // each does. (To whoever it goes for: a snark chooses.)
                for (int who = 1; who >= 0; --who)
                {
                    Game &from = who != 0 ? there : host;
                    std::vector<int> before;
                    actor.health = 20000;
                    for (int o = 0; o < static_cast<int>(host.view.actorCount); ++o)
                        before.push_back(host.actors.states[o].health);
                    const fx slow[3] = {-fxFromInt(20), 0, 0}, fast[3] = {-fxFromInt(kind.kind == kShotBolt ? 2000 : kind.kind == kShotSnark ? 150 : 600), 0, 0},
                             off[3] = {-kFxOne, 0, 0};
                    const bool lies = kind.kind == kShotGrenade || kind.kind == kShotSatchel;
                    if (Projectile *shot = projectileAdd(from.actors, kind.kind, at, kind.kind == kShotMine ? off : lies ? slow : fast, kind.ms);
                        shot != nullptr && (kind.kind == kShotSnark || kind.kind == kShotDisplacer))
                        shot->sprite = 0; // (no bite yet; not landed)
                    int lost = 0;
                    for (int f = 0; f < 120; ++f)
                    {
                        for (Projectile &shot : from.actors.shots)
                            if (f == 10 && shot.active && shot.kind == kShotSatchel)
                                shot.sprite = 1; // (set off)
                        there.player.health = host.player.health = 30000;
                        put(there.player, away);
                        put(host.player, away);
                        t.tick();
                        for (int o = 0; o < static_cast<int>(host.view.actorCount); ++o)
                            lost = std::max(lost, fights(host.actors.states[o].kind) ? before[static_cast<std::size_t>(o)] - host.actors.states[o].health : 0);
                    }
                    hurt[who] += lost > 0;
                    // (The host's first, and the partner's console told: a
                    // shot it shows is the host's to take away.)
                    for (Projectile &shot : host.actors.shots)
                        shot.active = false;
                    for (int f = 0; f < 30; ++f)
                        t.tick();
                    for (Projectile &shot : there.actors.shots)
                        shot.active = false;
                }
                actor.health = 100;
            }
            std::printf("  %s: the partner's %s let go by %d monsters: %d hurt, %d by the host's\n", map, kind.name, tried, hurt[1], hurt[0]);
            check(hurt[1] > 0 && hurt[1] + 1 >= hurt[0], (std::string(map) + ": the partner's " + kind.name + " hurts").c_str());
        }
    }

    /// Triggers meant for the first player, the second, or both together;
    /// and teleports for one of them.
    void testMeantFor(const std::string &decay, const char *map, bool swapped = false)
    {
        Pair t;
        t.swapped = swapped;
        // (Whose number of the map's the host's player has; and the partner.)
        const std::uint32_t hosts = swapped ? kForSecond : kForFirst, others = swapped ? kForFirst : kForSecond;
        if (!t.load(decay, map, 0))
        {
            check(false, (std::string(map) + " cooks").c_str());
            return;
        }
        t.begin(0);
        for (int f = 0; f < 60; ++f)
            t.tick();
        Game &host = t.c[0]->g(), &there = t.c[1]->g();
        const fx away[3] = {fxFromInt(-7900), fxFromInt(-7900), fxFromInt(-7900)};
        for (int i = 0; i < static_cast<int>(host.view.actorCount); ++i)
            if (isMonster(host.actors.states[i].kind) || isGrunt(host.actors.states[i].kind))
                host.actors.states[i].active = false;
        // What each starts with: what the map says, and the suit.
        const Inventory &a = host.player.inv, &b = there.player.inv;
        std::printf("  %s: both start with %02x, armour %d\n", map, a.have, a.armor);
        check((a.have & 1) != 0 && a.have == b.have && a.armor == b.armor && a.clipShotgun == b.clipShotgun, (std::string(map) + ": both start alike").c_str());
        // (And the lobby has a picture of it: test_decay says from where.)
        bool spawn = false;
        check(hldata::netIntermissionPoint(host.view, 0, spawn) != nullptr, (std::string(map) + ": there is a place to picture it from").c_str());

        int tried[4] = {}, right[4] = {}, ports = 0, portsRight = 0;
        for (int r = 0; r < host.logic.recordCount; ++r)
        {
            const LogicRecord &record = host.logic.records[r];
            const auto kind = static_cast<LogicKind>(record.kind);
            const std::uint32_t whom = record.extra[3];
            const fx middle[3] = {fxFromInt(record.mins[0] + record.maxs[0]) / 2, fxFromInt(record.mins[1] + record.maxs[1]) / 2,
                                  fxFromInt(record.mins[2] + record.maxs[2]) / 2};
            if (kind == LogicKind::TriggerTeleport && (whom == kForFirst || whom == kForSecond) && logicMasterAllows(host.logic, r) &&
                logicMasterAllows(there.logic, r))
            {
                // (Theirs and the other's are in one place: this one alone.)
                for (int n = 0; n < 2; ++n)
                    for (int o = 0; o < host.logic.recordCount; ++o)
                        if (host.logic.records[o].kind == record.kind)
                            t.c[n]->g().logic.states[o].dead = o != r;
                bool sent[2];
                put(host.player, middle);
                put(there.player, middle);
                t.tick();
                sent[0] = std::abs(host.player.origin[0] - middle[0]) > fxFromInt(8) || std::abs(host.player.origin[1] - middle[1]) > fxFromInt(8);
                sent[1] = std::abs(there.player.origin[0] - middle[0]) > fxFromInt(8) || std::abs(there.player.origin[1] - middle[1]) > fxFromInt(8);
                ++ports;
                portsRight += sent[0] == (whom == hosts) && sent[1] == (whom == others);
                continue;
            }
            if ((kind != LogicKind::TriggerOnce && kind != LogicKind::TriggerMultiple) || whom < kForFirst || whom > kForBoth ||
                host.logic.states[r].dead || !logicMasterAllows(host.logic, r))
                continue;
            LogicState &state = host.logic.states[r];
            // The host's player alone, the partner alone, both.
            bool fired[3];
            for (int who = 0; who < 3; ++who)
            {
                state.dead = false;
                put(host.player, away);
                put(there.player, away);
                for (int f = 0; f < 6; ++f)
                    t.tick();
                state.timer = -1;
                state.dead = false;
                fired[who] = false;
                for (int f = 0; f < 10; ++f)
                {
                    host.player.health = there.player.health = 30000;
                    put(host.player, who != 1 ? middle : away);
                    put(there.player, who != 0 ? middle : away);
                    t.tick();
                    fired[who] = fired[who] || state.dead || state.timer >= 0;
                }
            }
            ++tried[whom];
            const bool good = fired[0] == (whom == hosts) && fired[1] == (whom == others) && fired[2];
            right[whom] += good;
            if (!good)
                std::printf("    flags %04x, kind %d, box %d %d %d to %d %d %d\n", record.flags, record.kind, record.mins[0], record.mins[1], record.mins[2],
                            record.maxs[0], record.maxs[1], record.maxs[2]);
                std::printf("    record %d, for %u: %d %d %d (at %d %d %d, they are at %d %d %d and %d %d %d, health %d %d)\n", r, whom, fired[0], fired[1],
                            fired[2], fxToInt(middle[0]), fxToInt(middle[1]), fxToInt(middle[2]), fxToInt(host.player.origin[0]),
                            fxToInt(host.player.origin[1]), fxToInt(host.player.origin[2]), fxToInt(t.coop[0].partner.origin[0]),
                            fxToInt(t.coop[0].partner.origin[1]), fxToInt(t.coop[0].partner.origin[2]), host.player.health, t.coop[0].partner.health);
        }
        std::printf("  %s: %d of %d triggers for the first alone, %d of %d for the second, %d of %d for both, %d of %d teleports\n", map, right[1],
                    tried[1], right[2], tried[2], right[3], tried[3], portsRight, ports);
        // (The disc's dy_uplink has none that ask for one of the two.)
        const bool none = activeEdition == kEditionPs2 && std::strcmp(map, "dy_uplink") == 0;
        check((tried[1] + tried[2] + tried[3] + ports > 0) != none && right[1] == tried[1] && right[2] == tried[2] && right[3] == tried[3] &&
                  portsRight == ports,
              (std::string(map) + ": triggers mind who comes").c_str());
    }

    /// Who is who: the host Gina, or Colette, on both consoles and in what is
    /// kept of the mission.
    void testSeats(const std::string &decay, const char *map)
    {
        for (const bool swapped : {false, true})
        {
            const auto name = [&](const char *what) { return std::string(map) + (swapped ? ", swapped: " : ": ") + what; };
            Pair t;
            t.swapped = swapped;
            if (!t.load(decay, map, 0))
            {
                check(false, name("cooks").c_str());
                return;
            }
            t.begin(0);
            check(t.c[0]->spawns.size() == 2, name("a place for each").c_str());
            for (int n = 0; n < 2; ++n)
            {
                for (int f = 0; n == 1 && f < 60 && !t.c[1]->match->playing; ++f)
                    t.tick();
                const NetMatch &match = *t.c[n]->match;
                const int w = n ^ (swapped ? 1 : 0);
                check(match.seat(n) == w && match.seat(1 - n) == 1 - w, name("each knows who is who").c_str());
                const fx *at = t.c[n]->spawns[static_cast<std::size_t>(w)].pos, *is = t.c[n]->g().player.origin;
                check(std::abs(at[0] - is[0]) < fxFromInt(24) && std::abs(at[1] - is[1]) < fxFromInt(24), name("comes in at her own place").c_str());
            }
            for (int f = 0; f < 60; ++f)
                t.tick();
            for (int n = 0; n < 2; ++n)
                check(t.c[n]->g().actors.states[t.c[n]->match->firstActor + 1 - n].body == ((n == 1) != swapped ? 1 : 0), name("and is seen as herself").c_str());
            const MissionHead head = coopPartnerKept(t.coop[0], t.c[0]->g().logic);
            check(((head.carried & kMissionSwapped) != 0) == swapped && (head.carried & kMissionCarried) != 0, name("a checkpoint says it").c_str());
        }
    }

    /// A name of the map, fired on the host's console.
    void fireName(Pair &t, const char *name)
    {
        Game &host = t.c[0]->g();
        const std::uint32_t hash = nameHash(name);
        std::uint16_t id = 0;
        for (std::uint32_t n = 1; n < host.view.nameCount; ++n)
            id = host.view.nameHashes[n] == hash ? static_cast<std::uint16_t>(n) : id;
        check(id != 0, (std::string(name) + " is a name of the map").c_str());
        logicFire(host.logic, host.player, id, -1, kUseToggle, 0);
    }

    /// The laser that mirrors turn, on both consoles the same: its beams and
    /// its colour, whatever is done to it.
    void testLaser(const std::string &decay, const char *map)
    {
        Pair t;
        if (!t.load(decay, map, 10))
        {
            check(false, (std::string(map) + " cooks").c_str());
            return;
        }
        t.begin(0);
        int compared = 0, differ = 0, shown = 0;
        for (const char *what : {"lab_init", "mirror01_mm", "yellowlaser", "mirror01_mm", "mirror03_mm", "redlaser", "mirror02_mm",
                                 "collar_zap", "mirror03_mm", "bluelaser", "mirror02_mm"})
        {
            for (int f = 0; f < 75; ++f)
                t.tick();
            const Game &host = t.c[0]->g(), &there = t.c[1]->g();
            for (int i = 0; i < host.logic.recordCount; ++i)
            {
                const LogicRecord &r = host.logic.records[i];
                if (r.kind != static_cast<std::uint8_t>(LogicKind::Beam) || !(r.maxs[1] & kBeamPlaced))
                    continue;
                fx a[2][3], b[2][3];
                beamEnds(host.logic, i, a[0], a[1]);
                beamEnds(there.logic, i, b[0], b[1]);
                const bool on = host.logic.states[i].running;
                const bool same = on == there.logic.states[i].running &&
                                  (!on || (std::memcmp(a, b, sizeof(a)) == 0 && effectColour(host.logic, r) == effectColour(there.logic, r)));
                ++compared;
                shown += on;
                differ += !same;
                if (!same)
                    std::printf("    before %s: record %d on %d %d, to %d,%d and %d,%d\n", what, i, on, there.logic.states[i].running,
                                fxToInt(a[1][0]), fxToInt(a[1][1]), fxToInt(b[1][0]), fxToInt(b[1][1]));
            }
            fireName(t, what);
        }
        std::printf("  %s: %d beams looked at, %d on, %d not alike\n", map, compared, shown, differ);
        check(shown > 20 && differ == 0, (std::string(map) + ": the laser is alike on both").c_str());
    }

    /// The last mission's emitter and flyer, on both consoles: where each has
    /// the flyer and how tipped, where the lens looks, and the ends of the
    /// beams they carry.
    void testFlyer(const std::string &decay, const char *map)
    {
        Pair t;
        if (!t.load(decay, map, 10))
        {
            check(false, (std::string(map) + " cooks").c_str());
            return;
        }
        t.begin(0);
        const Game &host = t.c[0]->g(), &there = t.c[1]->g();
        int craft = -1, lens = -1;
        for (int i = 0; i < host.actors.count; ++i)
        {
            craft = alienFlyer(host.actors.states[i]) ? i : craft;
            lens = host.actors.states[i].kind == static_cast<std::uint8_t>(ActorKind::FocusEmitter) ? i : lens;
        }
        check(craft >= 0 && lens >= 0, (std::string(map) + ": its flyer and its emitter are there").c_str());
        if (craft < 0 || lens < 0)
            return;
        fireName(t, "openemitter");
        for (int f = 0; f < 60 * 13; ++f)
            t.tick();
        fireName(t, "emittertarget_special");
        fireName(t, "aflyer");
        int frames = 0, on = 0, notOn = 0, farBeams = 0, worstOff = 0, worstTurn = 0, worstBeam = 0;
        std::int64_t off = 0, turned = 0;
        for (int f = 0; f < 60 * 70; ++f)
        {
            t.tick();
            const ActorState &a = host.actors.states[craft], &b = there.actors.states[craft];
            if (f < 60 || !a.active || !b.active)
                continue;
            ++frames;
            const int far = fxToInt(aiDist(a.pos, b.pos));
            int turn = 0;
            for (const std::int32_t d : {a.wantPitch - b.wantPitch, a.wantYaw - b.wantYaw, a.yaw - b.yaw})
                turn = std::max(turn, std::abs(static_cast<int>(static_cast<std::int16_t>(d))) * 360 / 65536);
            off += far;
            turned += turn;
            worstOff = std::max(worstOff, far);
            worstTurn = std::max(worstTurn, turn);
            for (int i = 0; i < host.logic.recordCount; ++i)
            {
                const LogicRecord &r = host.logic.records[i];
                if (r.kind != static_cast<std::uint8_t>(LogicKind::Beam) || !(r.maxs[1] & kBeamCarried))
                    continue;
                if (host.logic.states[i].running != there.logic.states[i].running)
                {
                    ++notOn;
                    continue;
                }
                if (!host.logic.states[i].running)
                    continue;
                ++on;
                fx x[2][3], y[2][3];
                beamEnds(host.logic, i, x[0], x[1]);
                beamEnds(there.logic, i, y[0], y[1]);
                const int apart = std::max(fxToInt(aiDist(x[0], y[0])), fxToInt(aiDist(x[1], y[1])));
                worstBeam = std::max(worstBeam, apart);
                farBeams += apart > 48;
            }
        }
        const ActorState &a = host.actors.states[lens], &b = there.actors.states[lens];
        std::printf("  %s: %d frames; the flyer %d units off (at worst %d), %d degrees (%d); its beams on %d, %d not alike, "
                    "%d more than 48 off (at worst %d); the lens at %d %d and %d %d, its clip %d and %d\n",
                    map, frames, frames > 0 ? static_cast<int>(off / frames) : 0, worstOff,
                    frames > 0 ? static_cast<int>(turned / frames) : 0, worstTurn, on, notOn, farBeams, worstBeam,
                    static_cast<int>(a.aimYaw), static_cast<int>(a.aimPitch), static_cast<int>(b.aimYaw), static_cast<int>(b.aimPitch),
                    a.clip, b.clip);
        check(frames > 60 * 60, (std::string(map) + ": the flyer flies on both").c_str());
        check(frames > 0 && off / frames <= 20 && turned / frames <= 6, (std::string(map) + ": ... the same way").c_str());
        check(on > 400 && notOn * 50 < on && farBeams * 20 < on, (std::string(map) + ": ... its beams with it").c_str());
        check(a.aimYaw == b.aimYaw && a.aimPitch == b.aimPitch && a.clip == b.clip && a.aimYaw != 0,
              (std::string(map) + ": the lens looks the same way on both").c_str());
    }

    /// A weapon in the hands of the player of console `n`, for `count` ticks:
    /// what it did in all.
    std::uint32_t holds(Pair &t, int n, WeaponState &state, const fx *forward, bool attack, bool second, int count)
    {
        Console &c = *t.c[n];
        Game &g = c.g();
        std::uint32_t all = 0;
        for (int f = 0; f < count; ++f)
        {
            const fx eye[3] = {g.player.origin[0], g.player.origin[1], g.player.origin[2] + fxFromInt(28)};
            const fx right[3] = {forward[1], -forward[0], 0}, up[3] = {0, 0, kFxOne};
            const std::uint32_t did = weaponsTick(g.logic, g.player, state, eye, forward, right, up, attack, false, 33, second);
            c.did |= did;
            all |= did;
            t.tick();
        }
        return all;
    }

    /// The displacers of the dormitories: one for each player, and its place
    /// in Xen for each.
    void testDisplacer(const std::string &decay, const char *map, bool swapped = false)
    {
        Pair t;
        t.swapped = swapped;
        if (!t.load(decay, map, 10))
        {
            check(false, (std::string(map) + " cooks").c_str());
            return;
        }
        Arsenal carried[2];
        for (int n = 0; n < 2; ++n)
            t.c[n]->g().player.arsenal = &carried[n];
        t.begin(0);
        for (int f = 0; f < 60; ++f)
            t.tick();
        Game &host = t.c[0]->g(), &there = t.c[1]->g();
        const fx away[3] = {fxFromInt(-7900), fxFromInt(-7900), fxFromInt(-7900)};
        // (Gina's, Colette's; then the host's, the partner's.)
        const fx hers[2][3] = {{fxFromInt(1241), fxFromInt(3025), 0}, {fxFromInt(1289), fxFromInt(2842), 0}};
        const fx lie[2][3] = {{hers[swapped][0], hers[swapped][1], 0}, {hers[!swapped][0], hers[!swapped][1], 0}};
        int items[2] = {-1, -1};
        for (int i = 0; i < host.actors.count; ++i)
        {
            const ActorState &actor = host.actors.states[i];
            if (actor.kind != static_cast<std::uint8_t>(ActorKind::Item) || (actor.item & 0xFF) != static_cast<std::uint32_t>(ItemKind::Displacer))
                continue;
            for (int n = 0; n < 2; ++n)
                if (std::abs(actor.pos[0] - lie[n][0]) < fxFromInt(8) && std::abs(actor.pos[1] - lie[n][1]) < fxFromInt(8))
                    items[n] = i;
        }
        check(items[0] >= 0 && items[1] >= 0, "a displacer lies there for each");
        if (items[0] < 0 || items[1] < 0)
            return;
        const auto stand = [&](int n, int on)
        {
            const fx *at = host.actors.states[items[on]].pos;
            const fx feet[3] = {at[0], at[1], at[2] + kStandingFeet + fxFromInt(1)};
            for (int f = 0; f < 40; ++f)
            {
                put(t.c[n]->g().player, feet);
                put(t.c[1 - n]->g().player, away);
                host.player.health = there.player.health = 30000;
                t.tick();
            }
        };
        for (int n = 0; n < 2; ++n)
        {
            Game &g = t.c[n]->g();
            stand(n, 1 - n);
            check(!hasWeapon(g.player, kWeaponDisplacer) && host.actors.states[items[1 - n]].active, "the other's is not theirs to take");
        }
        for (int n = 0; n < 2; ++n)
        {
            Game &g = t.c[n]->g();
            stand(n, n);
            check(hasWeapon(g.player, kWeaponDisplacer) && g.player.arsenal->uranium >= 60 && !host.actors.states[items[n]].active &&
                      !there.actors.states[items[n]].active,
                  "their own is, with its uranium");
            // (And they have it still after a lost link, or a checkpoint.)
            PlayerState again;
            Arsenal hands;
            again.arsenal = &hands;
            bool lamp = false;
            std::int32_t charge = 0;
            coopCarryPut(coopCarryOf(g.player, false, 0), again, lamp, charge);
            check(hasWeapon(again, kWeaponDisplacer) && hands.uranium == g.player.arsenal->uranium, "... and is kept with what they carry");
        }
        // Away with it: to the place of each, the ball going off behind them.
        const fx forward[3] = {kFxOne, 0, 0}, xen[2][3] = {{fxFromInt(-636), fxFromInt(-858), fxFromInt(-560)},
                                                          {fxFromInt(-1088), fxFromInt(-224), fxFromInt(-560)}};
        for (int n = 1; n >= 0; --n)
        {
            Game &g = t.c[n]->g(), &other = t.c[1 - n]->g();
            WeaponState state;
            const fx back[3] = {lie[n][0], lie[n][1], fxFromInt(528 + 40)};
            put(g.player, back);
            put(other.player, away);
            g.player.inv.current = kWeaponDisplacer;
            g.player.arsenal->uranium = 59;
            holds(t, n, state, forward, false, false, 40);
            holds(t, n, state, forward, false, true, 2);
            check(g.player.arsenal->uranium == 59 && std::abs(g.player.origin[0] - back[0]) < fxFromInt(4), "short of uranium, it stays");
            g.player.arsenal->uranium = 100;
            holds(t, n, state, forward, false, false, 30);
            other.logic.fading = g.logic.fading = false;
            holds(t, n, state, forward, false, true, 1);
            int balls = 0;
            for (const Projectile &shot : g.actors.shots)
                balls += shot.active && shot.kind == kShotDisplacer;
            const bool faded = g.logic.fading;
            std::printf("  %s: player %d comes out at %d %d %d\n", map, n + 1, fxToInt(g.player.origin[0]), fxToInt(g.player.origin[1]),
                        fxToInt(g.player.origin[2]));
            const int w = n ^ (swapped ? 1 : 0);
            check(std::abs(g.player.origin[0] - xen[w][0]) < fxFromInt(4) && std::abs(g.player.origin[1] - xen[w][1]) < fxFromInt(4) &&
                      std::abs(g.player.origin[2] - xen[w][2] - kStandingFeet) < fxFromInt(4),
                  "their own place in Xen");
            check(g.player.arsenal->uranium == 40 && balls == 1 && faded, "for sixty, a ball left, and a green flash");
            bool told = false;
            for (int f = 0; f < 60; ++f)
            {
                put(other.player, away);
                t.tick();
                told = told || other.logic.fading;
            }
            check(!told, "... theirs alone");
        }
    }

    /// The last mission's players: an alien slave's claws and its beam, by
    /// the partner and by the host's.
    void testVorti(const std::string &decay, const char *map)
    {
        Pair t;
        if (!t.load(decay, map, 10))
        {
            check(false, (std::string(map) + " cooks").c_str());
            return;
        }
        Arsenal carried[2];
        for (int n = 0; n < 2; ++n)
            t.c[n]->g().player.arsenal = &carried[n];
        t.begin(0);
        for (int f = 0; f < 60; ++f)
            t.tick();
        Game &host = t.c[0]->g(), &there = t.c[1]->g();
        const fx away[3] = {fxFromInt(-7900), fxFromInt(-7900), fxFromInt(-7900)};
        for (int n = 0; n < 2; ++n)
        {
            const PlayerState &p = t.c[n]->g().player;
            check(hasWeapon(p, kWeaponVorti) && p.inv.current == kWeaponVorti && (weaponBits(p) & ~1u) == 1u << kWeaponVorti,
                  "each has its claws, and nothing else");
        }
        int tried = 0;
        for (int i = 0; i < host.actors.count && tried < 2; ++i)
        {
            ActorState &actor = host.actors.states[i];
            if (!actor.active || actor.ai >= kAiDying || !fights(actor.kind) || isTurret(actor.kind) || isMachine(actor.kind) ||
                !there.actors.states[i].active)
                continue;
            const fx claw[3] = {actor.pos[0] + fxFromInt(44), actor.pos[1], actor.pos[2] + kStandingFeet + fxFromInt(2)};
            if (!positionFree(host.move, false, claw))
                continue;
            ++tried;
            for (int n = 1; n >= 0; --n)
            {
                Game &g = t.c[n]->g(), &other = t.c[1 - n]->g();
                const fx still[3] = {actor.pos[0], actor.pos[1], actor.pos[2]};
                // (As it stands now: held where it is, looked at.)
                for (const bool beam : {false, true})
                {
                    WeaponState state;
                    actor.health = 2000;
                    g.player.health = 50;
                    int bolts = 0;
                    std::uint32_t did = 0;
                    for (int f = 0; f < (beam ? 130 : 40); ++f)
                    {
                        for (int k = 0; k < 3; ++k)
                            actor.pos[k] = still[k];
                        const fx at[3] = {still[0] + fxFromInt(44), still[1], claw[2]};
                        put(g.player, at);
                        put(other.player, away);
                        other.player.health = 30000;
                        const int middle = (fxToInt(still[2]) + 20) - (fxToInt(at[2]) + 28);
                        fx way[3] = {-fxFromInt(44), 0, fxFromInt(middle)};
                        const fx length = fxLength(way);
                        for (fx &k : way)
                            k = static_cast<fx>((static_cast<std::int64_t>(k) << kFxShift) / length);
                        g.player.health = f == 0 ? 50 : g.player.health;
                        did |= holds(t, n, state, way, !beam && f < 12, beam && f < 100, 1);
                        for (const Effect &e : other.actors.effects)
                            bolts += e.kind == kEffectBolt && e.colour == decay::vorti::kColour;
                    }
                    const int lost = 2000 - actor.health;
                    std::printf("  %s: monster %d (kind %d), by player %d's %s: %d lost, they have %d; %d beams seen there\n", map, i, actor.kind,
                                n + 1, beam ? "beam" : "claws", lost, g.player.health, bolts);
                    check(lost > 0, "it is hurt");
                    check(!beam || bolts > 0, "... and the other sees the beam");
                }
            }
        }
        check(tried > 0, "someone to try them on");
    }

    /// The outro as it plays by itself, both consoles taken from scene to
    /// scene by its teleports: through the dark place, which ends when the
    /// sprite gets to its route's end, to a camera for each, and the credits.
    void testOutro(const std::string &decay, const char *map)
    {
        Pair t;
        if (!t.load(decay, map, 10))
        {
            check(false, (std::string(map) + " cooks").c_str());
            return;
        }
        t.begin(0);
        const LevelView &v = t.c[0]->g().view;
        const auto nameOf = [&](int record) { return record >= 0 ? v.nameHashes[v.logic[record].name] : 0u; };
        int train = -1, credits = -1;
        for (std::uint32_t i = 0; i < v.logicCount; ++i)
        {
            train = v.logic[i].kind == static_cast<std::uint8_t>(LogicKind::SpriteTrain) ? static_cast<int>(i) : train;
            credits = nameOf(static_cast<int>(i)) == nameHash("roll_the_credits") ? static_cast<int>(i) : credits;
        }
        check(train >= 0 && credits >= 0, "the sprite's route and the credits are there");
        if (train < 0 || credits < 0)
            return;
        // Where each scene is watched from, by the first player and the second.
        static constexpr int kScenes[5][2][3] = {{{-352, -544, 1568}, {352, -480, 1568}},
                                                 {{544, -1392, 1728}, {-40, -2112, 1920}},
                                                 {{-2976, -2400, -2688}, {-2848, -2720, -2688}},
                                                 {{-416, 288, 1568}, {608, 160, 1568}},
                                                 {{248, -2080, 1928}, {248, -2016, 1928}}};
        int seen[2] = {0, 0};
        bool camera[2] = {false, false}, rolled = false;
        for (int f = 0; f < 70 * 30 && !rolled; ++f)
        {
            for (int n = 0; n < 2; ++n) // (they stand, and fall)
                for (int step = 0; step < 2 && t.c[n]->match->playing; ++step)
                    playerMove(t.c[n]->g().player, MoveCommand(), t.c[n]->g().move, kPlayerTick);
            t.tick();
            for (int n = 0; n < 2; ++n)
            {
                const Game &g = t.c[n]->g();
                if (seen[n] < 5 && std::abs(g.player.origin[0] - fxFromInt(kScenes[seen[n]][n][0])) < fxFromInt(8) &&
                    std::abs(g.player.origin[1] - fxFromInt(kScenes[seen[n]][n][1])) < fxFromInt(8) &&
                    std::abs(g.player.origin[2] - fxFromInt(kScenes[seen[n]][n][2])) < fxFromInt(64))
                {
                    std::printf("  %s: scene %d for player %d at %d ms\n", map, seen[n] + 1, n + 1, f * 33);
                    ++seen[n];
                }
                camera[n] = camera[n] || nameOf(g.logic.camera) == nameHash(n == 0 ? "p1cam" : "p2cam");
            }
            rolled = t.c[0]->g().states[static_cast<std::size_t>(credits)].running;
        }
        for (int n = 0; n < 2; ++n)
            check(t.c[n]->g().logic.musicRequest == decay::missionTrack(map), n == 0 ? "the last scene's music" : "... for the partner too");
        check(seen[0] == 5 && seen[1] == 5, "each is taken to their own place in every scene");
        for (int n = 0; n < 2; ++n)
        {
            fx at[3];
            spriteTrainAt(t.c[n]->g().states[static_cast<std::size_t>(train)], at);
            check(std::abs(at[0] + fxFromInt(1344)) < fxFromInt(2) && std::abs(at[1] + fxFromInt(2976)) < fxFromInt(2) &&
                      std::abs(at[2] + fxFromInt(2112)) < fxFromInt(2),
                  "the sprite gets to the end of its route, on both");
        }
        check(camera[0] && camera[1], "each sees the last one by a camera of their own");
        check(rolled, "and the credits roll");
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
    for (const char *map : {"dy_dampen", "dy_uplink"})
        if (wanted((std::string("hands ") + map).c_str()))
            testHands(decay.string(), map);
    for (const char *map : {"dy_dampen", "dy_hazard"})
        if (wanted((std::string("doors ") + map).c_str()))
            testDoors(decay.string(), map);
    for (const char *map : {"dy_accident1", "dy_dorms", "dy_lasers", "dy_uplink"})
        if (wanted((std::string("meant ") + map).c_str()))
            testMeantFor(decay.string(), map);
    for (const char *map : {"dy_accident1", "dy_dorms", "dy_uplink"})
        if (wanted((std::string("swapped ") + map).c_str()))
        {
            testSeats(decay.string(), map);
            testMeantFor(decay.string(), map, true);
        }
    if (wanted("swapped end"))
        testEnd(decay.string(), "dy_accident2", true);
    // (The disc's dy_dorms has no displacer, and its dy_lasers no laser that
    // goes by itself: what they check is the mod's.)
    const bool mod = activeEdition != kEditionPs2;
    if (mod && wanted("swapped displacer"))
        testDisplacer(decay.string(), "dy_dorms", true);
    for (const char *map : {"dy_accident2", "dy_uplink"})
        if (wanted((std::string("end ") + map).c_str()))
            testEnd(decay.string(), map);
    for (const char *map : {"dy_accident2", "dy_dampen"})
        if (wanted((std::string("held ") + map).c_str()))
            testHeld(decay.string(), map);
    for (const char *map : {"dy_accident2", "dy_dampen", "dy_uplink", "dy_dorms"})
        if (wanted((std::string("rejoin ") + map).c_str()))
            testRejoin(decay.string(), map);
    if (mod && wanted("laser dy_lasers"))
        testLaser(decay.string(), "dy_lasers");
    if (wanted("flyer dy_fubar"))
        testFlyer(decay.string(), "dy_fubar");
    if (wanted("climbed dy_dorms"))
        testClimbed(decay.string());
    if (mod && wanted("displacer dy_dorms"))
        testDisplacer(decay.string(), "dy_dorms");
    if (wanted("vorti dy_alien"))
        testVorti(decay.string(), "dy_alien");
    if (wanted("outro dy_outro"))
        testOutro(decay.string(), "dy_outro");
    if (wanted("slots"))
        testSlots();
    if (wanted("book"))
        testBook();
    for (const char *map : {"dy_accident2", "dy_uplink"})
        if (wanted((std::string("grades ") + map).c_str()))
            testGrades(decay.string(), map);
    for (const char *map : {"dy_accident2", "dy_dampen", "dy_uplink", "dy_dorms"})
        if (wanted((std::string("keep ") + map).c_str()))
            testKeep(decay.string(), map);
    if (wanted("thrown dy_dampen"))
        testThrown(decay.string(), "dy_dampen");
    if (wanted("units dy_accident2"))
        testUnits(decay.string(), "dy_accident2");
    if (wanted("left dy_accident2"))
        testLeftAlone(decay.string(), "dy_accident2", {-100, 1240, -160}, {-100, 1400, -160});
    if (g_failures == 0)
        std::printf("test_coop: ok\n");
    return g_failures == 0 ? 0 : 1;
}
