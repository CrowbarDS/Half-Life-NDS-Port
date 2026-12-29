// Every mission of Decay played through from its start to its end by two
// players who only do what they can come to (MissionPlayer.hpp): what stops
// them stops anyone. With HLDS_VALVE_DIR and Decay installed beside that
// folder; HLDS_MISSION is the map, else all of them, one after another.
// (Not dy_outro, which plays itself and has no end to come to: test_coop's.)
//
// HLDS_PLAY_TRACE says all they do, and what they never came to if they stop;
// HLDS_PLAY_MOST ends it after so many seconds, HLDS_PLAY_SEED has them do
// things in some other order; HLDS_PLAY_SOLO has one play both (HlCoopSolo.hpp).

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <map>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "CoopPair.hpp"
#include "MissionPlayer.hpp"

using namespace hlds;
using namespace hldata;
using namespace hldstest;

namespace
{
    /// A mission played through by two who only do what they can come to
    /// (MissionPlayer.hpp): whether they came to its end, in the order of
    /// `seed` -- what they do first is chance, and some orders strand them.
    bool testPlayed(const std::string &decay, const char *map, unsigned seed)
    {
        // (HLDS_PLAY_SOLO: by one, who has both women on one console and
        // moves the one at a time -- as they do here with two.)
        const char *alone = std::getenv("HLDS_PLAY_SOLO");
        const bool solo = alone != nullptr && *alone != '\0' && *alone != '0';
        Pair t;
        CoopSolo both;
        Arsenal carried;
        t.away = solo;
        if (!t.load(decay, map, 0))
        {
            check(false, (std::string(map) + " cooks").c_str());
            return true;
        }
        if (solo)
        {
            netHostLeave(t.c[0]->match->host(), 1);
            t.coop[0].solo = &both;
            t.c[0]->g().player.arsenal = &carried;
        }
        for (int n = 0; n < (solo ? 1 : 2); ++n)
        {
            // (... and what the map sets of itself, as it begins.)
            LogicWorld &w = t.c[n]->g().logic;
            w.globals = &t.globals[n];
            for (int r = 0; r < w.recordCount; ++r)
                if (w.records[r].kind == static_cast<std::uint8_t>(LogicKind::EnvGlobal) && (w.records[r].flags & kLogicStartOpen) &&
                    t.globals[n].get(w.records[r].extra[0]) < 0)
                    t.globals[n].set(w.records[r].extra[0], static_cast<std::uint8_t>(w.records[r].extra[2]));
        }
        if (solo)
            coopSoloBegin(t.coop[0]);
        t.begin(0);
        const bool said = std::getenv("HLDS_PLAY_TRACE") != nullptr;
        int watchFrom = 0, watchTo = -1;
        if (const char *watch = std::getenv("HLDS_PLAY_WATCH"))
            std::sscanf(watch, "%d-%d", &watchFrom, &watchTo);
        std::map<int, int> watched;
        Game &host = t.c[0]->g();
        LogicWorld &w = host.logic;
        struct Who
        {
            PlayerState &player;
            MoveWorld &move;
        };
        Who first{host.player, host.move}, second{solo ? t.coop[0].partner : t.c[1]->g().player, solo ? host.move : t.c[1]->g().move};
        Who *who[2] = {&first, &second};
        const auto nameOf = [&](int r) { return w.records[r].name < host.view.nameCount ? host.view.nameHashes[w.records[r].name] : 0u; };
        const auto over = [&] { return w.missionEndMs >= 0 || w.pendingChange >= 0; };
        int clock = 0;
        std::map<int, int> people;
        std::vector<int> met(static_cast<std::size_t>(host.view.actorCount) + 1, 0); // (frames each has been about)
        const bool wide = std::strcmp(map, "dy_uplink") == 0, guarded = wide;
        const auto run = [&](int frames, int walks = -1, const MoveCommand &way = MoveCommand())
        {
            for (int f = 0; f < frames && !over(); ++f, ++clock)
            {
                for (int i = 0; i < static_cast<int>(host.view.actorCount); ++i)
                {
                    ActorState &a = host.actors.states[i];
                    met[static_cast<std::size_t>(i)] = a.active ? met[static_cast<std::size_t>(i)] + 1 : 0;
                    // (dy_uplink's Rosenberg may not be hurt once: whatever sees
                    // him, or is about to, is dealt with first.)
                    for (int m = 0; guarded && a.active && isPerson(a.kind) && m < static_cast<int>(host.view.actorCount); ++m)
                    {
                        const ActorState &foe = host.actors.states[m];
                        if (!foe.active || !fights(foe.kind) || foe.ai >= kAiDying || foe.health <= 0 || isPerson(foe.kind) || foe.script >= 0)
                            continue;
                        const fx eyes[3] = {a.pos[0], a.pos[1], a.pos[2] + fxFromInt(50)}, his[3] = {foe.pos[0], foe.pos[1], foe.pos[2] + fxFromInt(40)};
                        if (std::abs(eyes[0] - his[0]) < fxFromInt(1500) && std::abs(eyes[1] - his[1]) < fxFromInt(1500) && lineClear(host.move, eyes, his))
                            monsterHurt(w, m, 400, false, kHitBody, kDmgBlast);
                    }
                }
                for (int n = 0; n < 2; ++n)
                {
                    who[n]->player.health = 30000;
                    const MoveCommand still = n == walks ? way : MoveCommand();
                    if (solo && n == 1)
                    {
                        // (Changed over to, she is the one who walks; left, her
                        // console moves her: coopSoloStep.)
                        if (walks != 1)
                            continue;
                        coopTurn(w, 1);
                        playerMove(who[1]->player, way, host.move, kPlayerTick), playerMove(who[1]->player, way, host.move, kPlayerTick);
                        coopTurn(w, 0);
                        both.owedMs = -33; // (moved for this frame)
                        continue;
                    }
                    if (t.c[n]->match->playing)
                        playerMove(who[n]->player, still, who[n]->move, kPlayerTick), playerMove(who[n]->player, still, who[n]->move, kPlayerTick);
                }
                t.tick();
                // (HLDS_PLAY_WATCH=5-12: what those records do, as they do it.)
                for (int r = watchFrom; r <= watchTo && r < w.recordCount; ++r)
                {
                    const LogicState &now = w.states[r];
                    const int is = static_cast<int>(now.move) | now.dead << 4 | now.running << 5 | now.target << 8;
                    if (int &was = watched[r]; is != was)
                        std::printf("    %4d.%d s: record %d (kind %d): move %d%s%s, target %d\n", clock / 30, clock % 30 / 3, r, w.records[r].kind,
                                    static_cast<int>(now.move), now.dead ? ", dead" : "", now.running ? ", running" : "", now.target), was = is;
                }
                for (int i = 0; said && i < static_cast<int>(host.view.actorCount); ++i)
                {
                    const ActorState &a = host.actors.states[i];
                    int &was = people[i];
                    const int is = !a.active ? 1 : !isPerson(a.kind) ? 2 : a.ai >= kAiDying ? 3 : a.script >= 0 ? 100 + a.script : 4;
                    if (is != was && (was != 0 || is >= 3) && (is != 2 || was > 2) && (is != 1 || was > 2))
                        std::printf("    %4d.%d s: person %d %s %d at %d %d %d, health %d\n", clock / 30, clock % 30 / 3, i,
                                    is == 1 ? "gone" : is == 2 ? "no person" : is == 3 ? "dies" : is == 4 ? "free" : "in script", is >= 100 ? is - 100 : 0,
                                    fxToInt(a.pos[0]), fxToInt(a.pos[1]), fxToInt(a.pos[2]), a.health);
                    was = is;
                }
            }
        };
        run(90);
        enum class Do : std::uint8_t { Stand, Use, Strike, Ride, Kill, Take };
        struct Deed
        {
            Do what;
            int index, player; // (player 2: both)
            Reach::Place at, other;
            std::size_t far;
            bool leans = false; ///< not in it: against what shuts it off
        };
        std::map<std::pair<int, int>, int> times; // (how often each was done)
        Reach::Ways ways[2];
        Reach reach[2] = {Reach(ways[0]), Reach(ways[1])};
        const char *length = std::getenv("HLDS_PLAY_MOST"); // (seconds of play)
        const int most = length != nullptr ? std::atoi(length) : 60 * 60;
        reach[0].strides = reach[1].strides = wide;
        std::uint64_t stood[2] = {};
        int lastNew = 0, deeds = 0, kills = 0;
        unsigned dice = seed * 7919u;
        const auto put2 = [&](int n, const Reach::Place &at)
        {
            // (A lift there may have come up since: on top of it, or not there
            // at all if there is no more room.)
            fx feet[3] = {at.at[0], at.at[1], at.at[2]};
            for (int up = 0; up < 18 && !positionFree(who[n]->move, at.crouched, feet); ++up)
                feet[2] += kFxOne;
            if (!positionFree(who[n]->move, at.crouched, feet))
                return;
            put(who[n]->player, feet);
            who[n]->player.ducked = at.crouched;
        };
        const auto boxOfRecord = [](const LogicRecord &record, fx *lo, fx *hi)
        {
            for (int k = 0; k < 3; ++k)
                lo[k] = fxFromInt(record.mins[k]), hi[k] = fxFromInt(record.maxs[k]);
        };
        // Is this volume beside whoever stands there, and not where they are?
        const auto leant = [&](int r, const fx *at)
        {
            const auto kind = static_cast<LogicKind>(w.records[r].kind);
            if (kind != LogicKind::TriggerOnce && kind != LogicKind::TriggerMultiple)
                return false;
            fx lo[3], hi[3];
            boxOfRecord(w.records[r], lo, hi);
            for (int k = 0; k < 2; ++k)
                if (at[k] + fxFromInt(16) < lo[k] || at[k] - fxFromInt(16) > hi[k])
                    return true;
            return false;
        };
        const auto middle = [](const ActorState &a, fx *out)
        {
            out[0] = a.pos[0], out[1] = a.pos[1], out[2] = a.pos[2] + fxFromInt(isTurret(a.kind) && (a.flags & kActorCeiling) ? -16 : 30);
        };
        // Where the two must stand for what is made for two: gone to in order,
        // when there is nothing else, as soon as it can be come to.
        struct Step
        {
            const char *map;
            int player, x, y, z, frames;
            bool press = false; ///< what is used there, from wherever it can be reached
            bool push = false;  ///< the box nearest there is pushed to it
            bool turn = false;  ///< the wheel there is turned until what the next step presses is let through
            bool both = false;  ///< the other comes along, if they can: not left on the lift it moves
        };
        static constexpr Step kSteps[] = {
            // (The scan station takes one at a time: the other outside.)
            {"dy_accident1", 1, 1600, -400, -1500, 30}, {"dy_accident1", 1, 1600, -324, -1500, 10}, {"dy_accident1", 0, 1600, -400, -1500, 30},
            {"dy_accident1", 0, 1600, -320, -1500, 10}, {"dy_accident1", 0, 1600, -284, -1500, 10}, {"dy_accident1", 0, 1600, -144, -1500, 600},
            {"dy_accident1", 0, 1600, -320, -1500, 10}, {"dy_accident1", 0, 1600, -400, -1500, 30}, {"dy_accident1", 1, 1600, -284, -1500, 10}, {"dy_accident1", 1, 1600, -144, -1500, 600},
            {"dy_accident1", 1, 1600, -320, -1500, 10}, {"dy_accident1", 0, 1400, 0, -1500, 30},
            // (The booth after the lift: the first player's alone, and it
            // turns down whoever has the other one in it. No frames: only to
            // be left alone.)
            {"dy_accident1", 0, -68, 2800, -524, 600},
            // (The sample, on its cart, pushed into the lift.)
            {"dy_accident1", 0, -560, 1747, -780, 900, false, true}, {"dy_accident1", 0, -560, 1817, -780, 300, false, true}, {"dy_accident1", 0, -235, 1820, -780, 900, false, true},
            {"dy_accident1", 1, 11, 2799, -524, 0}, {"dy_accident1", 1, 59, 2800, -524, 0},
            // (The lift is wound up, a floor at each push, from one end of the bar
            // and the other by turns.)
            {"dy_hazard", 0, -1412, -128, -808, 100, true}, {"dy_hazard", 0, -1412, -32, -808, 100, true}, {"dy_hazard", 0, -1412, -128, -808, 100, true},
            {"dy_hazard", 0, -1412, -32, -808, 100, true}, {"dy_hazard", 0, -1412, -128, -808, 100, true}, {"dy_hazard", 0, -1412, -32, -808, 100, true},
            {"dy_hazard", 0, -1412, -128, -808, 100, true}, {"dy_hazard", 0, -1412, -32, -808, 100, true}, {"dy_hazard", 0, -1412, -128, -808, 100, true},
            // (... and down through the hatch in its roof, to its button.)
            {"dy_hazard", 0, -1650, -56, 388, 30}, {"dy_hazard", 0, -1801, -132, 400, 300, true},
            // (The big emitter's lift, by its bar: a stop at each push, from one
            // end of it and the other by turns. Nobody can ride through the
            // roof: whoever is left standing on it holds it there.)
            {"dy_focus", 0, -1088, 192, -16, 150, true, false, false, true}, {"dy_focus", 0, -1088, 288, -16, 150, true, false, false, true},
            {"dy_focus", 0, -1088, 192, -16, 150, true, false, false, true}, {"dy_focus", 0, -1088, 288, -16, 150, true, false, false, true},
            {"dy_focus", 0, -1088, 192, -16, 150, true, false, false, true}, {"dy_focus", 0, -1088, 288, -16, 150, true, false, false, true},
            {"dy_focus", 0, -1088, 192, -16, 150, true, false, false, true}, {"dy_focus", 0, -1088, 288, -16, 150, true, false, false, true},
            {"dy_focus", 0, -1088, 192, -16, 150, true, false, false, true}, {"dy_focus", 0, -1088, 288, -16, 150, true, false, false, true},
            // (The dish: let go of where it hears something, and not past it.)
            {"dy_uplink", 0, 1088, -1197, 184, 1500, false, false, true}, {"dy_uplink", 0, 1492, -1739, 394, 60, true},
            // (The way out over the roof, by two doors of which one is always
            // shut: he presses, she stands between them; then he runs.)
            {"dy_dampen", 1, -445, -8, 712, 10}, {"dy_dampen", 0, 29, -79, 714, 150, true}, {"dy_dampen", 1, -560, -8, 712, 200},
            {"dy_dampen", 0, 29, -79, 714, 3, true}, {"dy_dampen", 0, -445, -8, 712, 150}, {"dy_dampen", 0, -560, -8, 712, 60},
            // (The laser, by its three colours and three mirrors: purple with
            // no mirror, green past the third, orange past the second, white.)
            {"dy_lasers", 0, 1345, -384, 34, 130, true}, {"dy_lasers", 1, 849, -164, -56, 130, true}, {"dy_lasers", 1, 849, -164, -56, 130, true},
            {"dy_lasers", 0, 1345, -384, 34, 130, true}, {"dy_lasers", 0, 1473, -384, 34, 130, true}, {"dy_lasers", 1, 526, -76, -56, 130, true},
            {"dy_lasers", 1, 526, -76, -56, 130, true}, {"dy_lasers", 0, 1473, -384, 34, 130, true}, {"dy_lasers", 0, 1217, -384, 34, 130, true},
            {"dy_lasers", 1, 718, 62, -56, 130, true}, {"dy_lasers", 1, 718, 62, -56, 130, true}, {"dy_lasers", 0, 1217, -384, 34, 150, true},
        };
        const auto isDoor = [&](int r)
        {
            return w.records[r].kind == static_cast<std::uint8_t>(LogicKind::Door) || w.records[r].kind == static_cast<std::uint8_t>(LogicKind::DoorRotating);
        };
        const auto doorsNow = [&]
        {
            std::vector<MoveState> all;
            for (int r = 0; r < w.recordCount; ++r)
                if (isDoor(r) && !w.states[r].dead)
                    all.push_back(w.states[r].move);
            return all;
        };
        const auto doorGoes = [&]
        {
            for (int r = 0; r < w.recordCount; ++r)
                if (isDoor(r) && !w.states[r].dead && (w.states[r].move == MoveState::GoingUp || w.states[r].move == MoveState::GoingDown))
                    return true;
            return false;
        };
        std::size_t step = 0;
        bool going = false; // (one step follows the other as soon as it can)
        // (What a step is to press, or to stand in, is left to it.)
        std::vector<char> kept(static_cast<std::size_t>(w.recordCount), 0);
        const auto isAt = [&](int r, const Step &s)
        {
            fx lo[3], hi[3];
            const int at[3] = {s.x, s.y, s.z};
            if (s.push)
                return false;
            if (!s.press && !s.turn)
            {
                const LogicRecord &t = w.records[r];
                return t.kind == static_cast<std::uint8_t>(LogicKind::TriggerMultiple) && t.mins[0] <= s.x && t.maxs[0] >= s.x && t.mins[1] <= s.y &&
                       t.maxs[1] >= s.y && t.mins[2] <= s.z + 36 && t.maxs[2] >= s.z - 36;
            }
            if (w.records[r].brush == kNoBrush || w.records[r].kind != static_cast<std::uint8_t>(s.turn ? LogicKind::MomentaryButton : LogicKind::Button) ||
                !hldata::detail::usableBox(w, w.records[r], lo, hi))
                return false;
            for (int k = 0; k < 3; ++k)
                if (fxToInt(lo[k]) > at[k] + 4 || fxToInt(hi[k]) < at[k] - 4)
                    return false;
            return true;
        };
        for (const Step &s : kSteps)
            for (int r = 0; std::strcmp(s.map, map) == 0 && r < w.recordCount; ++r)
                if (isAt(r, s))
                    kept[static_cast<std::size_t>(r)] = 1;
        while (!over() && clock - lastNew < 150 * 30 && clock < most * 30)
        {
            std::vector<Deed> deed;
            bool again[2];
            for (int n = 0; n < 2; ++n)
            {
                // (Looked for again only if something is elsewhere.)
                std::uint64_t now = 1469598103934665603ull;
                const auto mix = [&](std::int64_t v) { now = (now ^ static_cast<std::uint64_t>(v)) * 1099511628211ull; };
                for (int b = 0; b < who[n]->move.moverCount; ++b)
                {
                    const MoverHull &hull = who[n]->move.movers[b];
                    mix(hull.solid);
                    for (int k = 0; k < 3; ++k)
                        mix(hull.mins[k] >> 12), mix(hull.maxs[k] >> 12);
                    for (int k = 0; hull.turned && k < 9; ++k)
                        mix(hull.axes[k] >> 22);
                }
                // (Out of doors, where a search is long: nor if they only went
                // about in what was found.)
                const Reach::Place here{{who[n]->player.origin[0], who[n]->player.origin[1], who[n]->player.origin[2]}, who[n]->player.ducked};
                const bool about = wide && reach[n].has(here);
                for (int k = 0; k < 3 && !about; ++k)
                    mix(who[n]->player.origin[k] >> 15);
                again[n] = now != stood[n];
                stood[n] = now;
            }
            if (again[0] || again[1])
            {
                const auto look = [&](int n)
                {
                    if (again[n] || !wide)
                        reach[n].from(who[n]->move, who[n]->player.origin, who[n]->player.ducked);
                };
                std::thread other(look, 1);
                look(0);
                other.join();
                // (Nothing there needs one to stand on the other.)
                if (!wide)
                {
                    const Reach alone = reach[0];
                    reach[0].helped(reach[1]);
                    reach[1].helped(alone);
                }
            }
            if (said)
                std::printf("  %4d s: %zu and %zu places\n", clock / 30,
                            reach[0].places.size(), reach[1].places.size()), std::fflush(stdout);
            const auto put1 = [&](Do what, int index, int player, const Reach::Place *p, const Reach::Place *q = nullptr)
            {
                deed.push_back({what, index, player, *p, q != nullptr ? *q : *p, static_cast<std::size_t>(p - reach[player == 1 ? 1 : 0].places.data())});
            };
            for (int r = 0; r < w.recordCount; ++r)
            {
                const LogicRecord &record = w.records[r];
                const LogicState &state = w.states[r];
                const auto kind = static_cast<LogicKind>(record.kind);
                if (state.dead || kept[static_cast<std::size_t>(r)])
                    continue;
                fx lo[3], hi[3];
                if (kind == LogicKind::TriggerOnce || kind == LogicKind::TriggerMultiple || kind == LogicKind::TriggerTeleport || kind == LogicKind::TriggerPush ||
                    (kind == LogicKind::ChangeLevel && (record.flags & kLogicTouch)) || (kind == LogicKind::MissionEnd && (record.flags & kLogicTouch)))
                {
                    if (!logicMasterAllows(w, r) || ((record.flags & kLogicNoPlayer)) || state.timer >= 0)
                        continue;
                    boxOfRecord(record, lo, hi);
                    const Reach::Place *p[2] = {reach[0].touching(lo, hi), reach[1].touching(lo, hi)};
                    const bool leans = p[0] == nullptr && p[1] == nullptr;
                    // (One in a doorway that is shut behind it: leant into, from
                    // less than a stride off. Only if neither can be in it: the
                    // other may be behind that door.)
                    if ((kind == LogicKind::TriggerOnce || kind == LogicKind::TriggerMultiple) &&
                        (record.extra[3] == kForBoth || leans))
                        for (int n = 0; n < 2; ++n)
                            if (p[n] == nullptr)
                                p[n] = reach[n].touching(lo, hi, fxFromInt(24));
                    if (record.extra[3] == kForBoth && kind != LogicKind::ChangeLevel)
                    {
                        if (p[0] != nullptr && p[1] != nullptr)
                            put1(Do::Stand, r, 2, p[0], p[1]);
                        continue;
                    }
                    for (int n = 0; n < 2; ++n)
                        if (p[n] != nullptr && (record.extra[3] == static_cast<std::uint32_t>(n == 0 ? kForFirst : kForSecond) ||
                                                record.extra[3] != static_cast<std::uint32_t>(n == 0 ? kForSecond : kForFirst)))
                        {
                            put1(Do::Stand, r, n, p[n]);
                            deed.back().leans = leans;
                            if (kind != LogicKind::TriggerTeleport && kind != LogicKind::TriggerPush)
                                break;
                        }
                    continue;
                }
                const bool door = kind == LogicKind::Door || kind == LogicKind::DoorRotating;
                const bool used = (kind == LogicKind::Button && !(record.flags & kLogicTouch)) || kind == LogicKind::EyeScanner ||
                                  (kind == LogicKind::MomentaryButton && !(record.flags & kLogicTriggerOnly)) ||
                                  ((door || kind == LogicKind::ButtonTarget) && (record.flags & kLogicUseOnly));
                const bool touched = (kind == LogicKind::Button && (record.flags & kLogicTouch)) || (door && !(record.flags & kLogicUseOnly) && nameOf(r) == 0);
                const bool breaks = kind == LogicKind::Breakable && !(record.flags & kLogicTriggerOnly) && breakMaterial(record) != 7;
                const bool shot = kind == LogicKind::GunTarget || (kind == LogicKind::ButtonTarget && !(record.flags & kLogicUseOnly));
                const bool thin = kind == LogicKind::Door && hldata::detail::usableBox(w, record, lo, hi) &&
                                  (hi[0] - lo[0] < fxFromInt(40) || hi[1] - lo[1] < fxFromInt(40)); // (shut on them, or beside them)
                const bool rides = !thin && record.brush != kNoBrush && (kind == LogicKind::Train || kind == LogicKind::PlatRot || (door && record.move[2] != 0));
                if ((!used && !touched && !breaks && !rides && !shot) || (kind == LogicKind::GunTarget && !state.running))
                    continue;
                if (!hldata::detail::usableBox(w, record, lo, hi) || (door && used && state.move != MoveState::AtBottom) || !logicMasterAllows(w, r))
                    continue;
                // (A lift with a cage over its floor: one gets on, the other
                // works it.)
                const auto *aboard = rides && kind == LogicKind::Train ? reach[1].upon(record.brush, lo, hi) : nullptr;
                if (aboard != nullptr)
                {
                    put1(Do::Ride, r, 1, aboard);
                    continue;
                }
                for (int n = 0; n < 2; ++n)
                {
                    const Reach::Place *p = nullptr;
                    if (used || touched)
                        p = reach[n].touching(lo, hi, touched ? fxFromInt(20) : fxFromInt(34));
                    else if (breaks || shot)
                        p = reach[n].touching(lo, hi, breaks ? fxFromInt(60) : fxFromInt(600));
                    else
                    {
                        fx top[2][3] = {{lo[0], lo[1], hi[2] - fxFromInt(2)}, {hi[0], hi[1], hi[2] + fxFromInt(40)}};
                        p = reach[n].touching(top[0], top[1]);
                    }
                    if (p == nullptr)
                        continue;
                    put1(used ? Do::Use : touched ? Do::Stand : breaks || shot ? Do::Strike : Do::Ride, r, n, p);
                    break;
                }
            }
            for (int i = 0; i < static_cast<int>(host.view.actorCount); ++i)
            {
                const ActorState &a = host.actors.states[i];
                if (!a.active)
                    continue;
                if (a.kind == static_cast<std::uint8_t>(ActorKind::Item) && (a.light & kActorLightUnseen) == 0)
                {
                    const fx lo[3] = {a.pos[0] - fxFromInt(16), a.pos[1] - fxFromInt(16), a.pos[2]},
                             hi[3] = {a.pos[0] + fxFromInt(16), a.pos[1] + fxFromInt(16), a.pos[2] + fxFromInt(16)};
                    for (int n = 0; n < 2; ++n)
                        if (const Reach::Place *p = reach[n].touching(lo, hi))
                            put1(Do::Take, i, n, p);
                    continue;
                }
                if (!fights(a.kind) || met[static_cast<std::size_t>(i)] < 60 || a.ai >= kAiDying || a.health <= 0 || (a.flags & kActorPrisoner) || a.script >= 0 ||
                    a.kind == static_cast<std::uint8_t>(ActorKind::FocusEmitter))
                    continue;
                fx mid[3];
                middle(a, mid);
                bool found = false;
                for (int n = 0; n < 2 && !found; ++n)
                    for (std::size_t k = 0; k < reach[n].places.size() && !found; k += 7)
                    {
                        const Reach::Place &p = reach[n].places[k];
                        const std::int64_t dx = fxToInt(p.at[0] - mid[0]), dy = fxToInt(p.at[1] - mid[1]), dz = fxToInt(p.at[2] - mid[2]);
                        if (dx * dx + dy * dy + dz * dz > 700 * 700 || !lineClear(host.move, p.at, mid))
                            continue;
                        put1(Do::Kill, i, n, &p);
                        found = true;
                    }
            }
            const auto isSent = [&](int i)
            {
                const auto kind = static_cast<LogicKind>(w.records[i].kind);
                return kind == LogicKind::TriggerTeleport || kind == LogicKind::TriggerPush;
            };
            // (To have leant against its door is not to have been in it.)
            const auto key = [&](const Deed &d) { return std::pair<int, int>(d.index + (d.what == Do::Kill || d.what == Do::Take ? 1000000 : d.leans ? 2000000 : 0), d.what == Do::Take || (d.what == Do::Stand && isSent(d.index)) ? d.player : 0); };
            // (HLDS_PLAY_SEED: in some other order. Where something shuts for
            // good behind the first one through, the order is what matters.)
            for (Deed &d : deed)
                if (seed != 0)
                    d.far = (d.far / 400 + 1) * (400 + (dice = dice * 1103515245u + 12345u) / 65536u % 1200);
            // What was done least first; of those the killing, then the nearest.
            std::stable_sort(deed.begin(), deed.end(), [&](const Deed &a, const Deed &b)
                             {
                                 const int ta = a.what == Do::Kill ? -1 : times[key(a)], tb = b.what == Do::Kill ? -1 : times[key(b)];
                                 return ta != tb ? ta < tb : a.far < b.far;
                             });
            if (said)
                std::printf("  %zu deeds to do\n", deed.size()), std::fflush(stdout);
            int fresh = 0, left = 0;
            const int idle = clock - lastNew;
            bool lasts = false;
        again:
            for (const Deed &d : deed)
            {
                int &done = times[key(d)];
                // (What was done before is done again only while nothing new
                // turns up, and no more than a few times.)
                const int most = d.what == Do::Take || d.what == Do::Strike ? 1 : d.what == Do::Ride ? 6 : reach[d.player == 1 ? 1 : 0].places.size() < 400 ? 60 : 12; // (shut in)
                if (over() || (d.what != Do::Kill && done >= 1 && (fresh > 0 || idle < 90 * (done + 1))) || done >= most)
                    continue;
                const int n = d.player == 1 ? 1 : 0;
                fx was[3];
                if (d.what == Do::Stand || d.what == Do::Kill)
                    if (d.what == Do::Kill ? !host.actors.states[d.index].active : w.states[d.index].dead)
                        continue;
                // (What there is no way back from is left for last.)
                if (d.what != Do::Kill && done == 0 && !lasts && deed.size() > 1)
                {
                    bool stays = true;
                    for (int m = 0; m < 2 && stays; ++m)
                    {
                        if (d.player != 2 && m != n)
                            continue;
                        Reach back(ways[m]);
                        back.strides = wide;
                        const Reach::Place &to = m == 1 && d.player == 2 ? d.other : d.at;
                        back.from(who[m]->move, to.at, to.crouched, who[m]->player.origin);
                        stays = back.found;
                    }
                    if (!stays)
                    {
                        ++left;
                        continue;
                    }
                }
                if (done++ == 0)
                    ++fresh, lastNew = clock;
                ++deeds;
                const fx before[3] = {who[n]->player.origin[0], who[n]->player.origin[1], who[n]->player.origin[2]};
                const bool low = who[n]->player.ducked;
                put2(n, d.at);
                if (d.player == 2)
                    put2(1, d.other);
                std::copy(d.at.at, d.at.at + 3, was);
                const std::vector<MoveState> doors = doorsNow();
                if (said)
                {
                    std::fflush(stdout);
                    static constexpr const char *kWhat[] = {"stand", "use", "strike", "ride", "kill", "take"};
                    const int kind = d.what == Do::Kill || d.what == Do::Take ? host.actors.states[d.index].kind : w.records[d.index].kind;
                    std::printf("    %4d s: player %d %s %d (kind %d) at %d %d %d\n", clock / 30, d.player, kWhat[static_cast<int>(d.what)], d.index, kind,
                                fxToInt(was[0]), fxToInt(was[1]), fxToInt(was[2]));
                }
                run(3);
                if (d.what == Do::Use)
                {
                    const bool turns = w.records[d.index].kind == static_cast<std::uint8_t>(LogicKind::MomentaryButton);
                    for (int f = 0; f < (turns ? 1500 : 1) && !over() && !w.states[d.index].dead; ++f)
                    {
                        w.useHeld.value = true;
                        logicUse(w, n == 0 ? host.player : t.coop[0].partner, d.index, -1, turns ? kUseSet : kUseToggle);
                        w.useHeld.value = false;
                        if (turns)
                            run(1);
                    }
                }
                else if (d.what == Do::Strike)
                {
                    logicStrike(w, host.player, d.index, 2000, kDmgGeneric, true);
                    run(3);
                    put(who[n]->player, before); // (not down with the floor they broke)
                    who[n]->player.ducked = low;
                }
                else if (d.what == Do::Kill)
                {
                    monsterHurt(w, d.index, 400, false, kHitBody, kDmgBlast);
                    ++kills;
                    run(3);
                    put(who[n]->player, before); // (from where there may be no way back)
                    who[n]->player.ducked = low;
                    continue;
                }
                else if (d.what == Do::Stand && (w.records[d.index].brush != kNoBrush || leant(d.index, who[n]->player.origin)))
                {
                    // (Walked into: that is what a door opens at.)
                    fx lo[3], hi[3];
                    if (w.records[d.index].brush == kNoBrush)
                        boxOfRecord(w.records[d.index], lo, hi);
                    else
                        hldata::detail::usableBox(w, w.records[d.index], lo, hi);
                    // (A door on a hinge: where it hangs, not all it sweeps.)
                    if (w.records[d.index].kind == static_cast<std::uint8_t>(LogicKind::DoorRotating))
                        for (int k = 0; k < 2; ++k)
                            lo[k] = fxFromInt(w.brushes[w.records[d.index].brush].mins[k]), hi[k] = fxFromInt(w.brushes[w.records[d.index].brush].maxs[k]);
                    // (First along it to its middle, then at it: beside a
                    // doorway the wall is met, not the door.)
                    const int across = hi[0] - lo[0] < hi[1] - lo[1] ? 0 : 1;
                    for (int f = 0; f < 14; ++f)
                    {
                        const fx *at = who[n]->player.origin;
                        const fx aside = (lo[1 - across] + hi[1 - across]) / 2 - at[1 - across];
                        const bool along = f < 5 && std::abs(aside) > fxFromInt(8);
                        const int axis = along ? 1 - across : across;
                        const fx to = along ? aside : (lo[across] + hi[across]) / 2 - at[across];
                        MoveCommand way;
                        way.forward = 1;
                        way.forwardXY[axis] = to < 0 ? -kFxOne : kFxOne, way.forwardXY[1 - axis] = 0;
                        way.rightXY[0] = way.forwardXY[1], way.rightXY[1] = -way.forwardXY[0];
                        run(1, n, way);
                    }
                    // (Nothing for it: back a step. Left leaning on a lift's
                    // doors, they are past its edge, and it cannot go.)
                    if (w.records[d.index].brush == kNoBrush && !w.states[d.index].dead && w.states[d.index].timer < 0)
                    {
                        MoveCommand way;
                        way.forward = 1;
                        way.forwardXY[across] = lo[across] > was[across] ? -kFxOne : kFxOne, way.forwardXY[1 - across] = 0;
                        way.rightXY[0] = way.forwardXY[1], way.rightXY[1] = -way.forwardXY[0];
                        run(8, n, way);
                    }
                }
                else if (d.what == Do::Stand && w.records[d.index].kind == static_cast<std::uint8_t>(LogicKind::TriggerPush))
                {
                    // (Carried off, they go one way and another as they fly.)
                    MoveCommand way;
                    way.forward = 1;
                    const int turn = done & 7;
                    way.forwardXY[0] = turn == 0 || turn == 1 || turn == 7 ? kFxOne : turn >= 3 && turn <= 5 ? -kFxOne : 0;
                    way.forwardXY[1] = turn >= 1 && turn <= 3 ? kFxOne : turn >= 5 ? -kFxOne : 0;
                    way.rightXY[0] = way.forwardXY[1], way.rightXY[1] = -way.forwardXY[0];
                    run(60, n, way);
                }
                run(d.what == Do::Kill ? 3 : 12);
                // (Stayed on for as long as it goes, and then: what is there
                // to be done up here?)
                if (d.what == Do::Ride && w.records[d.index].kind == static_cast<std::uint8_t>(LogicKind::Train) && w.states[d.index].running)
                {
                    for (int f = 0; f < 400 && !over() && w.states[d.index].running; ++f)
                        run(1);
                    break;
                }
                // (Not left up against something, nor at the edge of a lift
                // that goes: on its sill, its roof comes down on them, and it
                // stops.)
                const fx *stood = who[n]->player.origin;
                const bool goes = std::any_of(w.records, w.records + w.recordCount,
                                              [&](const LogicRecord &r)
                                              {
                                                  if (r.brush == kNoBrush || r.kind != static_cast<std::uint8_t>(LogicKind::Train) || !w.states[&r - w.records].running)
                                                      return false;
                                                  const MoverHull &hull = w.movers[r.brush];
                                                  return stood[0] > hull.mins[0] && stood[0] < hull.maxs[0] && stood[1] > hull.mins[1] && stood[1] < hull.maxs[1] &&
                                                         stood[2] > hull.mins[2] && stood[2] < hull.maxs[2] + fxFromInt(40);
                                              });
                if (d.what == Do::Stand && d.player != 2 && (d.at.tight || goes) && positionFree(who[n]->move, low, before) &&
                    std::abs(who[n]->player.origin[0] - was[0]) + std::abs(who[n]->player.origin[1] - was[1]) < fxFromInt(60))
                {
                    put(who[n]->player, before);
                    who[n]->player.ducked = low;
                }
                // (A door set going, by what they stood in or pressed: where they
                // can come to is looked at again, once it has gone its way.)
                if (doorsNow() != doors)
                {
                    for (int f = 0; f < 90 && !over() && doorGoes(); ++f)
                        run(1);
                    break;
                }
                // (Taken somewhere else, or gone for good: what is there to be
                // done has changed.)
                if (lasts && d.what != Do::Kill)
                    break;
                // (Done again, for a door that does not stay open: is there a
                // way now?)
                if (done > 1 && d.what != Do::Kill && d.what != Do::Take)
                {
                    run(18);
                    break;
                }
                if (std::abs(who[n]->player.origin[0] - was[0]) + std::abs(who[n]->player.origin[1] - was[1]) + std::abs(who[n]->player.origin[2] - was[2]) >
                    fxFromInt(200))
                    break;
            }
            for (; fresh == 0 && (idle > 90 || going) && step < std::size(kSteps) && !over(); ++step)
            {
                const Step &s = kSteps[step];
                if (std::strcmp(s.map, map) != 0 || s.frames == 0)
                    continue;
                going = true;
                if (s.push)
                {
                    int box = -1;
                    fx c[3] = {}, best = 0;
                    const auto of = [&](int r, fx *out)
                    {
                        const MoverHull &hull = w.movers[w.records[r].brush];
                        for (int k = 0; k < 3; ++k)
                            out[k] = (hull.mins[k] + hull.maxs[k]) / 2;
                    };
                    for (int r = 0; r < w.recordCount; ++r)
                        if (w.records[r].kind == static_cast<std::uint8_t>(LogicKind::Pushable) && w.records[r].brush != kNoBrush && !w.states[r].dead)
                        {
                            of(r, c);
                            const fx far = std::abs(c[0] - fxFromInt(s.x)) + std::abs(c[1] - fxFromInt(s.y));
                            if (std::abs(c[2] - fxFromInt(s.z)) < fxFromInt(60) && (box < 0 || far < best))
                                box = r, best = far;
                        }
                    if (box < 0)
                        break; // (not come up yet)
                    const MoverHull &hull = w.movers[w.records[box].brush];
                    const fx to[2] = {fxFromInt(s.x), fxFromInt(s.y)};
                    of(box, c);
                    const int axis = std::abs(to[0] - c[0]) > std::abs(to[1] - c[1]) ? 0 : 1, way = to[axis] > c[axis] ? 1 : -1;
                    fx at[3] = {c[0], c[1], hull.mins[2] + kStandingFeet + fxFromInt(1)};
                    at[axis] = (way > 0 ? hull.mins[axis] : hull.maxs[axis]) - way * fxFromInt(24);
                    const fx lo[3] = {at[0] - fxFromInt(14), at[1] - fxFromInt(14), at[2] - fxFromInt(30)}, hi[3] = {at[0] + fxFromInt(14), at[1] + fxFromInt(14), at[2] + fxFromInt(30)};
                    const Reach::Place *behind = reach[s.player].touching(lo, hi);
                    if (said)
                        std::printf("    %4d s: player %d pushes %d from %d %d %d to %d %d%s\n", clock / 30, s.player, box, fxToInt(c[0]), fxToInt(c[1]), fxToInt(c[2]), s.x,
                                    s.y, behind != nullptr ? "" : ": cannot come behind it");
                    if (behind == nullptr)
                        break;
                    put2(s.player, *behind);
                    if (positionFree(who[s.player]->move, false, at))
                        put(who[s.player]->player, at); // (at its middle)
                    MoveCommand go;
                    go.forward = 1;
                    go.forwardXY[axis] = way * kFxOne, go.forwardXY[1 - axis] = 0;
                    go.rightXY[1 - axis] = kFxOne, go.rightXY[axis] = 0;
                    int f = 0;
                    for (; f < s.frames && !over() && (to[axis] - c[axis]) * way > fxFromInt(55); ++f) // (it slides on)
                    {
                        run(1, s.player, go), of(box, c);
                    }
                    if (said)
                        std::printf("    %4d s: it is at %d %d %d\n", clock / 30, fxToInt(c[0]), fxToInt(c[1]), fxToInt(c[2]));
                    lastNew = clock;
                    run(60);
                    continue;
                }
                const bool hand = s.press || s.turn;
                const int near = hand ? 4 : 14, high = hand ? 4 : 20;
                const fx lo[3] = {fxFromInt(s.x - near), fxFromInt(s.y - near), fxFromInt(s.z - high)}, hi[3] = {fxFromInt(s.x + near), fxFromInt(s.y + near), fxFromInt(s.z + high)};
                int n = s.player;
                const Reach::Place *p = reach[n].touching(lo, hi, hand ? fxFromInt(34) : 0);
                if (p == nullptr && hand)
                    p = reach[n = 1 - n].touching(lo, hi, fxFromInt(34)); // (whoever can)
                bool open = !hand;
                for (int r = 0; !open && r < w.recordCount; ++r)
                    open = !w.states[r].dead && isAt(r, s) && logicMasterAllows(w, r);
                if (p == nullptr || !open)
                    break;
                put2(n, *p);
                if (const Reach::Place *beside = s.both ? reach[1 - n].touching(lo, hi, hand ? fxFromInt(34) : 0) : nullptr; beside != nullptr)
                    put2(1 - n, *beside);
                if (said)
                    std::printf("    %4d s: player %d %s %d %d %d\n", clock / 30, n, s.press ? "presses what is at" : s.turn ? "turns what is at" : "goes to", s.x, s.y, s.z);
                for (int r = 0; s.press && r < w.recordCount; ++r)
                    if (!w.states[r].dead && isAt(r, s))
                        logicUse(w, n == 0 ? host.player : t.coop[0].partner, r, -1, kUseToggle);
                lastNew = clock;
                if (s.turn)
                {
                    const auto takes = [&](const Step &what)
                    {
                        for (int r = 0; r < w.recordCount; ++r)
                            if (!w.states[r].dead && isAt(r, what) && logicMasterAllows(w, r))
                                return r;
                        return -1;
                    };
                    const int wheel = takes(s);
                    int f = 0;
                    for (; f < s.frames && !over() && takes(kSteps[step + 1]) < 0; ++f)
                    {
                        w.useHeld.value = true;
                        logicUse(w, n == 0 ? host.player : t.coop[0].partner, wheel, -1, kUseSet);
                        w.useHeld.value = false;
                        run(1);
                    }
                    if (said)
                        std::printf("    %4d s: turned for %d frames\n", clock / 30, f);
                    continue;
                }
                run(s.frames);
            }
            // (Nothing else has been found to do for a while: they go.)
            if (fresh == 0 && left > 0 && !lasts && idle > 450)
            {
                lasts = true;
                goto again;
            }
            if (fresh == 0)
                run(30);
        }
        const char *how = w.pendingChange >= 0 ? "on to the next map" : w.missionEndMs < 0 ? "NOT FINISHED" : w.missionWon ? "won" : "LOST";
        std::printf("  %s%s: %s after %d min %02d s; %d deeds, %d blows; the last places %zu and %zu\n", map, solo ? ", played by one" : "", how, clock / 1800, clock / 30 % 60, deeds, kills,
                    reach[0].places.size(), reach[1].places.size());
        if (said && w.pendingChange < 0 && (w.missionEndMs < 0 || !w.missionWon))
        {
            for (int n = 0; n < 2; ++n)
            {
                std::printf("    player %d at %d %d %d\n", n, fxToInt(who[n]->player.origin[0]), fxToInt(who[n]->player.origin[1]), fxToInt(who[n]->player.origin[2]));
                reach[n].from(who[n]->move, who[n]->player.origin, who[n]->player.ducked);
            }
            if (const char *to = std::getenv("HLDS_PLAY_PLACES"))
                if (std::FILE *f = std::fopen((std::string(to) + "/" + map + ".places").c_str(), "w"))
                {
                    for (int n = 0; n < 2; ++n)
                        for (const Reach::Place &q : reach[n].places)
                            std::fprintf(f, "%d %d %d %d\n", n, fxToInt(q.at[0]), fxToInt(q.at[1]), fxToInt(q.at[2]));
                    std::fclose(f);
                }
            // (HLDS_PLAY_LOOK="x y z": what is in the way there.)
            int look[3];
            if (const char *at = std::getenv("HLDS_PLAY_LOOK"); at != nullptr && std::sscanf(at, "%d %d %d", &look[0], &look[1], &look[2]) == 3)
            {
                const fx p[3] = {fxFromInt(look[0]), fxFromInt(look[1]), fxFromInt(look[2])};
                MoveWorld bare = host.move;
                bare.boxCount = 0;
                std::printf("    there: standing %d, crouched %d", positionFree(bare, false, p), positionFree(bare, true, p));
                bare.moverCount = 0;
                std::printf("; of the world alone %d, %d\n", positionFree(bare, false, p), positionFree(bare, true, p));
                for (int b = 0; b < host.move.moverCount; ++b)
                {
                    const MoverHull &m = host.move.movers[b];
                    if (m.solid && p[0] + fxFromInt(20) > m.mins[0] && p[0] - fxFromInt(20) < m.maxs[0] && p[1] + fxFromInt(20) > m.mins[1] &&
                        p[1] - fxFromInt(20) < m.maxs[1] && p[2] + fxFromInt(40) > m.mins[2] && p[2] - fxFromInt(40) < m.maxs[2])
                        std::printf("    there: brush %d, %d %d %d to %d %d %d\n", b, fxToInt(m.mins[0]), fxToInt(m.mins[1]), fxToInt(m.mins[2]), fxToInt(m.maxs[0]),
                                    fxToInt(m.maxs[1]), fxToInt(m.maxs[2]));
                }
            }
            // What was never come to, and how near they are to it.
            for (int r = 0; r < w.recordCount; ++r)
            {
                const LogicRecord &record = w.records[r];
                const auto kind = static_cast<LogicKind>(record.kind);
                if (w.states[r].dead || times.count({r, 0}) != 0 ||
                    (kind != LogicKind::TriggerOnce && kind != LogicKind::TriggerMultiple && kind != LogicKind::Button && kind != LogicKind::EyeScanner &&
                     kind != LogicKind::MomentaryButton && kind != LogicKind::Door && kind != LogicKind::DoorRotating && kind != LogicKind::Breakable))
                    continue;
                fx lo[3], hi[3];
                if (record.brush == kNoBrush)
                    boxOfRecord(record, lo, hi);
                else if (!hldata::detail::usableBox(w, record, lo, hi))
                    continue;
                std::int64_t best = 1ll << 60;
                const Reach::Place *near = nullptr;
                for (int n = 0; n < 2; ++n)
                    for (const Reach::Place &p : reach[n].places)
                    {
                        std::int64_t off = 0;
                        for (int k = 0; k < 3; ++k)
                        {
                            const std::int64_t d = p.at[k] < lo[k] ? lo[k] - p.at[k] : p.at[k] > hi[k] ? p.at[k] - hi[k] : 0;
                            off += (d >> 12) * (d >> 12);
                        }
                        if (off < best)
                            best = off, near = &p;
                    }
                if (near != nullptr && (best < 500 * 500 || (kind != LogicKind::Door && kind != LogicKind::DoorRotating && kind != LogicKind::Breakable)))
                    std::printf("    never: record %d kind %d%s%s, box %d %d %d to %d %d %d; %d off, from %d %d %d\n", r, record.kind,
                                logicMasterAllows(w, r) ? "" : ", locked", nameOf(r) != 0 ? ", named" : "", fxToInt(lo[0]), fxToInt(lo[1]), fxToInt(lo[2]), fxToInt(hi[0]), fxToInt(hi[1]),
                                fxToInt(hi[2]), static_cast<int>(std::sqrt(static_cast<double>(best))), fxToInt(near->at[0]), fxToInt(near->at[1]), fxToInt(near->at[2]));
            }
            for (int i = 0; i < static_cast<int>(host.view.actorCount); ++i)
            {
                const ActorState &a = host.actors.states[i];
                if (a.active && fights(a.kind) && !isPerson(a.kind) && a.ai < kAiDying)
                    std::printf("    left: %d (kind %d) at %d %d %d, ai %d, health %d\n", i, a.kind, fxToInt(a.pos[0]), fxToInt(a.pos[1]), fxToInt(a.pos[2]), a.ai, a.health);
                if (a.active && isPerson(a.kind))
                    std::printf("    person %d (kind %d) at %d %d %d, ai %d, script %d (record at %d %d %d), health %d\n", i, a.kind, fxToInt(a.pos[0]), fxToInt(a.pos[1]),
                                fxToInt(a.pos[2]), a.ai, a.script, a.script >= 0 ? fxToInt(w.records[a.script].move[0]) : 0,
                                a.script >= 0 ? fxToInt(w.records[a.script].move[1]) : 0, a.script >= 0 ? fxToInt(w.records[a.script].move[2]) : 0, a.health);
            }
        }
        return w.pendingChange >= 0 || (w.missionEndMs >= 0 && w.missionWon);
    }
} // namespace

int main()
{
    activeGame = kGameDecay;
    const char *valve = std::getenv("HLDS_VALVE_DIR");
    const std::filesystem::path decay = valve != nullptr && *valve != '\0' ? gameBeside(valve, "decay") : std::filesystem::path();
    if (decay.empty() || !std::filesystem::exists(decay / "maps" / "dy_accident2.bsp"))
    {
        std::printf("test_missions: Decay is not installed beside HLDS_VALVE_DIR: not played\n");
        return 77;
    }
    const char *one = std::getenv("HLDS_MISSION");
    for (const char *map : {"dy_accident1", "dy_accident2", "dy_hazard", "dy_uplink", "dy_dampen", "dy_dorms", "dy_signal", "dy_focus",
                            "dy_lasers", "dy_fubar", "dy_alien"})
        if (one == nullptr || *one == '\0' || std::strcmp(one, map) == 0)
        {
            // (HLDS_PLAY_SEED: that order and no other. Else up to five are tried.)
            const char *order = std::getenv("HLDS_PLAY_SEED");
            bool done = false;
            if (order != nullptr)
                done = testPlayed(decay.string(), map, static_cast<unsigned>(std::atoi(order)));
            for (unsigned seed = 0; order == nullptr && seed < 5 && !done; ++seed)
                done = testPlayed(decay.string(), map, seed);
            check(done, (std::string(map) + ": can be played to its end").c_str());
        }
    if (g_failures == 0)
        std::printf("test_missions: ok\n");
    return g_failures == 0 ? 0 : 1;
}
