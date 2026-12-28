// A mission of Decay's played by one, who changes over between its two women
// (HlCoopSolo.hpp). With HLDS_VALVE_DIR and Decay installed beside that
// folder; HLDS_SOLO_MAP is one map, else a few of them.

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include "CoopPair.hpp"
#include "HlSaveState.hpp"

using namespace hlds;
using namespace hldata;
using namespace hldstest;

namespace
{
    /// One console with a mission on it, and nobody at the other end.
    struct Solo
    {
        Pair pair;
        CoopSolo solo;
        Arsenal carried; ///< the player's
        Game &g() { return pair.c[0]->g(); }
        NetMatch &match() { return *pair.c[0]->match; }
        CoopGame &coop() { return pair.coop[0]; }
        PlayerState &her() { return pair.coop[0].partner; }
        bool load(const std::string &decay, const char *map, bool swapped = false)
        {
            pair.swapped = swapped;
            pair.away = true;
            if (!pair.load(decay, map, 0))
                return false;
            netHostLeave(match().host(), 1);
            coop().solo = &solo;
            g().player.arsenal = &carried;
            return true;
        }
        void begin(const MissionHead *head = nullptr)
        {
            coopSoloBegin(coop(), head);
            pair.begin(0);
        }
        /// As a frame of the console goes, the player standing.
        void run(int frames, const MoveCommand &way = MoveCommand())
        {
            for (int f = 0; f < frames; ++f)
            {
                playerMove(g().player, way, g().move, kPlayerTick), playerMove(g().player, way, g().move, kPlayerTick);
                pair.tick();
            }
        }
    };

    bool sameWoman(const PlayerState &a, const Arsenal &had, const PlayerState &b)
    {
        return std::memcmp(a.origin, b.origin, sizeof(a.origin)) == 0 && a.health == b.health && a.ducked == b.ducked &&
               a.onGround == b.onGround && a.inv.have == b.inv.have && a.inv.current == b.inv.current && a.inv.armor == b.inv.armor &&
               a.inv.clipGlock == b.inv.clipGlock && a.inv.ammo9mm == b.inv.ammo9mm && a.gravityPercent.value == b.gravityPercent.value &&
               b.arsenal != nullptr && std::memcmp(&had, b.arsenal, sizeof(had)) == 0;
    }

    /// The two of them there, each as herself; and changed over to and back,
    /// with nothing of either lost.
    void testSwitch(const std::string &decay, const char *map, bool swapped)
    {
        const auto name = [&](const char *what) { return std::string(map) + (swapped ? ", begun as Colette: " : ": ") + what; };
        Solo t;
        if (!t.load(decay, map, swapped))
            return check(false, name("cooks").c_str());
        t.begin();
        t.run(60);
        Game &g = t.g();
        NetMatch &match = t.match();
        const int who = swapped ? 1 : 0;
        check(!coopHeld(match) && t.pair.steps[0] >= 60, name("nobody is waited for").c_str());
        check(t.coop().here && match.seat(0) == who && match.seat(1) == 1 - who, name("both are there").c_str());
        const PlayerState *const at[2] = {&g.player, &t.her()};
        for (int p = 0; p < 2; ++p)
        {
            const fx *spawn = t.pair.c[0]->spawns[static_cast<std::size_t>(match.seat(p))].pos;
            check(std::abs(at[p]->origin[0] - spawn[0]) < fxFromInt(24) && std::abs(at[p]->origin[1] - spawn[1]) < fxFromInt(24) &&
                      at[p]->health > 0 && at[p]->onGround,
                  name(p == 0 ? "the player at her own place, standing" : "the other at hers, standing").c_str());
        }
        const ActorState &seen = g.actors.states[match.firstActor + 1];
        check(seen.active && !g.actors.states[match.firstActor].active && seen.body == who, name("the other is seen as herself").c_str());

        // (Something of each one's own, to be known by.)
        g.player.health = 71, t.her().health = 43;
        g.player.inv.have |= 1u << kWeaponGlock, g.player.inv.clipGlock = 9, g.player.inv.ammo9mm = 77;
        t.her().inv.ammo9mm = 12, t.her().inv.armor = 31;
        g.player.arsenal->uranium = 5, t.her().arsenal->uranium = 40;
        t.coop().own.shots = 11, t.solo.tally.shots = 22;
        g.logic.coop.value.kills[0] = 3, g.logic.coop.value.kills[1] = 4;
        t.run(4);
        const PlayerState were[2] = {g.player, t.her()};
        const Arsenal had[2] = {*g.player.arsenal, *t.her().arsenal};
        const std::uint8_t head = seen.body;
        for (int f = 0; f < 900 && g.logic.fading; ++f)
            t.run(1); // (the map's own fade, as it begins)
        check(coopSoloMay(match, g.logic, g.player), name("she may be changed over to").c_str());
        coopSoloSwitch(match, g.logic, g.player);
        check(sameWoman(were[1], had[1], g.player) && sameWoman(were[0], had[0], t.her()), name("changed over").c_str());
        check(match.seat(0) == 1 - who, name("the player is the other now").c_str());
        t.run(8);
        check(sameWoman(were[1], had[1], g.player) && sameWoman(were[0], had[0], t.her()), name("... and stays so").c_str());
        check(seen.active && seen.body != head && std::abs(seen.pos[0] - were[0].origin[0]) < fxFromInt(4) &&
                  std::abs(seen.pos[1] - were[0].origin[1]) < fxFromInt(4),
              name("the one left is seen where she was left").c_str());
        const CoopResult result = (coopWon(match, g.logic), t.coop().result);
        check(result.did[0].shots == 22 && result.did[1].shots == 11 && result.kills[0] == 4 && result.kills[1] == 3,
              name("what each did goes with her").c_str());
        t.coop().result = CoopResult();
        coopSoloSwitch(match, g.logic, g.player);
        t.run(8);
        check(sameWoman(were[0], had[0], g.player) && sameWoman(were[1], had[1], t.her()) && match.seat(0) == who && seen.body == head,
              name("and back, as they were").c_str());

        // Not while something has hold of the player.
        const auto held = [&](const char *what, auto &&set) {
            const PlayerState player = g.player, her = t.her();
            const auto camera = g.logic.camera;
            const auto end = g.logic.missionEndMs;
            set();
            check(!coopSoloMay(match, g.logic, g.player), name(what).c_str());
            g.player = player, t.her() = her;
            g.logic.camera = camera;
            g.logic.missionEndMs = end;
        };
        held("not when dead", [&] { g.player.health = 0; });
        held("not to one dead", [&] { t.her().health = 0; });
        held("not from a camera", [&] { g.logic.camera = 0; });
        held("not once the mission is over", [&] { g.logic.missionEndMs = 100; });

        // Each monster goes on after the one it was after.
        AiWorld &ai = *g.actors.ai;
        const auto after = [&](int i) { // (which woman)
            const int p = ai.monsters[ai.slotOf[i]].enemy == kAiPlayer ? (ai.coop->minds(i) ? 1 : 0) : ai.monsters[ai.slotOf[i]].enemy - match.firstActor;
            return p == 0 || p == 1 ? match.seat(p) : -1;
        };
        std::vector<int> minds, whom;
        for (int i = 0; i < g.actors.count && i < ai.actorCount && i < 256; ++i)
            if (ai.slotOf[i] >= 0)
            {
                coopMind(g.actors, i, static_cast<int>(minds.size()) & 1);
                ai.monsters[ai.slotOf[i]].enemy =
                    static_cast<std::int16_t>(minds.size() & 2 ? static_cast<int>(kAiPlayer) : match.firstActor + 1 - (static_cast<int>(minds.size()) & 1));
                minds.push_back(i);
                whom.push_back(after(i));
            }
        coopSoloSwitch(match, g.logic, g.player);
        int wrong = 0;
        for (std::size_t n = 0; n < minds.size(); ++n)
            wrong += whom[n] < 0 || after(minds[n]) != whom[n];
        check(wrong == 0, name("the monsters are after whom they were").c_str());
        std::printf("  %s: %zu minds\n", map, minds.size());
    }

    /// What moves takes her along, and what hurts, pushes or sends off does
    /// that to her, with the player somewhere else.
    void testPlaces(const std::string &decay, const char *map)
    {
        const auto name = [&](const char *what) { return std::string(map) + ", left alone: " + what; };
        Solo t;
        if (!t.load(decay, map))
            return check(false, name("cooks").c_str());
        t.begin();
        t.run(30);
        Game &g = t.g();
        LogicWorld &w = g.logic;
        const PlayerState begun = t.her();
        const auto again = [&](const fx *to) {
            Arsenal *const arsenal = t.her().arsenal;
            t.her() = begun;
            t.her().arsenal = arsenal;
            put(t.her(), to);
            t.her().onGround = false;
            t.her().groundMover = -1;
            t.solo.hurtWaitMs = 0;
        };
        const fx apart[3] = {g.player.origin[0], g.player.origin[1], g.player.origin[2]};

        // Carried: on top of each brush she can stand on, up and along.
        int stood = 0, rode = 0, turned = 0, wentRound = 0;
        for (int b = 0; b < w.brushCount && stood < 12; ++b)
        {
            BrushState &brush = w.brushStates[b];
            const MoverHull &hull = w.movers[b];
            if (!brush.active || !hull.solid)
                continue;
            fx to[3];
            for (int k = 0; k < 2; ++k)
                to[k] = (hull.mins[k] + hull.maxs[k]) / 2;
            to[2] = hull.maxs[2] + kStandingFeet + fxFromInt(1);
            if (!positionFree(g.move, false, to))
                continue;
            again(to);
            t.run(6);
            put(g.player, apart);
            if (!t.her().onGround || t.her().groundMover != b)
                continue;
            ++stood;
            const fx before[3] = {t.her().origin[0], t.her().origin[1], t.her().origin[2]};
            for (int f = 0; f < 4; ++f)
            {
                fx at[3] = {brush.pos[0] + fxFromInt(2), brush.pos[1], brush.pos[2] + fxFromInt(3)};
                logicPlaceBrushTurned(w, b, at, brush.angles);
                t.run(1);
                put(g.player, apart);
            }
            const int up = fxToInt(t.her().origin[2] - before[2] + kFxOne / 2), along = fxToInt(t.her().origin[0] - before[0] + kFxOne / 2);
            rode += std::abs(up - 12) <= 1 && std::abs(along - 8) <= 1;
            if (std::getenv("HLDS_SOLO_TRACE") != nullptr)
                std::printf("    brush %d: up %d along %d\n", b, up, along);
            if (brush.angles[0] == 0 && brush.angles[2] == 0)
            {
                const std::uint16_t yaw = t.coop().yaw;
                const std::uint16_t round[3] = {brush.angles[0], static_cast<std::uint16_t>(brush.angles[1] + 2048), brush.angles[2]};
                const fx at[3] = {brush.pos[0], brush.pos[1], brush.pos[2]};
                logicPlaceBrushTurned(w, b, at, round);
                t.run(1);
                ++turned;
                if (std::getenv("HLDS_SOLO_TRACE") != nullptr)
                    std::printf("    brush %d: turned %d, on it %d\n", b, static_cast<std::uint16_t>(t.coop().yaw - yaw),
                                t.her().onGround && t.her().groundMover == b);
                wentRound += static_cast<std::uint16_t>(t.coop().yaw - yaw) == 2048;
            }
        }
        std::printf("  %s: %d brushes stood on, %d carried her, %d of %d turned her\n", map, stood, rode, wentRound, turned);
        check(stood > 0 && rode * 4 >= stood * 3, name("she rides what she stands on").c_str());

        // The places that do something.
        int hurt = 0, hurts = 0, sent = 0, sends = 0;
        for (int i = 0; i < w.recordCount; ++i)
        {
            const LogicRecord &record = w.records[i];
            const auto kind = static_cast<LogicKind>(record.kind);
            if ((kind != LogicKind::TriggerHurt && kind != LogicKind::TriggerTeleport) || w.states[i].dead || (record.flags & kLogicNoPlayer) ||
                !logicMasterAllows(w, i))
                continue;
            fx to[3];
            for (int k = 0; k < 3; ++k)
                to[k] = fxFromInt((record.mins[k] + record.maxs[k]) / 2);
            if (record.brush >= 0 && record.brush < w.brushCount)
                for (int k = 0; k < 3; ++k)
                    to[k] += w.brushStates[record.brush].pos[k];
            if (!positionFree(g.move, false, to))
                continue;
            again(to);
            if (kind == LogicKind::TriggerHurt)
            {
                if (w.states[i].running || static_cast<std::int32_t>(record.extra[0]) <= 1)
                    continue;
                if (!hldata::detail::playerInVolume(w, t.her(), record))
                    continue;
                const int health = t.her().health;
                t.run(3);
                ++hurts;
                hurt += t.her().health < health;
            }
            else
            {
                if (!hldata::detail::playerInVolume(w, t.her(), record))
                    continue;
                w.coop.value.swapped = false;
                t.match().rules.flags &= static_cast<decltype(t.match().rules.flags)>(~kRuleSwapped);
                const bool hers = record.extra[3] != kForFirst;
                t.run(3);
                ++sends;
                const bool there = std::abs(t.her().origin[0] - record.move[0]) < fxFromInt(64) &&
                                   std::abs(t.her().origin[1] - record.move[1]) < fxFromInt(64);
                sent += there == hers;
            }
            t.solo.deadMs = 0;
            t.coop().result = CoopResult();
            w.missionEndMs = -1;
            g.player.health = 100;
            put(g.player, apart);
        }
        std::printf("  %s: hurt by %d of %d, sent off by %d of %d\n", map, hurt, hurts, sent, sends);
        check(hurt == hurts, name("hurt where it hurts").c_str());
        check(sent == sends, name("sent off by those meant for her").c_str());
    }

    /// She falls, and it costs her; and with her the mission is lost.
    void testDeath(const std::string &decay, const char *map)
    {
        const auto name = [&](const char *what) { return std::string(map) + ", " + what; };
        for (const bool over : {false, true}) // (whom the player is)
        {
            Solo t;
            if (!t.load(decay, map))
                return check(false, name("cooks").c_str());
            t.begin();
            t.run(30);
            Game &g = t.g();
            if (over)
                coopSoloSwitch(t.match(), g.logic, g.player);
            t.her().velocity[2] = fxFromInt(-900);
            t.her().onGround = false;
            const int health = t.her().health;
            t.her().origin[2] += fxFromInt(20);
            t.run(6);
            check(t.her().health < health, name("a fall costs her").c_str());
            const int stays = g.player.health;
            playerTakeDamage(t.her(), 500, kDmgFall);
            t.run(6);
            const bool lost = coopLostBy(g.logic, 1) >= 0;
            check(t.her().health <= 0 && g.player.health == stays, name("her death is her own").c_str());
            check(!lost || (g.logic.missionEndMs >= 0 && !g.logic.missionWon), name("and it loses the mission").c_str());
            check(!coopSoloMay(t.match(), g.logic, g.player), name("nobody to change over to").c_str());
            if (lost)
                continue;
            t.run(static_cast<int>(kNetRespawnMs) / 33 + 10);
            check(t.her().health > 0, name("or she comes back").c_str());
        }
    }

    /// The woman left defends herself: with her own rounds, against who is
    /// after either of them, and nobody else.
    void testDefence(const std::string &decay, const char *map)
    {
        const auto name = [&](const char *what) { return std::string(map) + ", " + what; };
        enum Case { kAfterHer, kAfterPlayer, kUnaware, kPlayerBetween, kClose, kCases };
        for (int which = 0; which < kCases; ++which)
        {
            Solo t;
            if (!t.load(decay, map))
                return check(false, name("cooks").c_str());
            t.begin();
            t.run(90);
            Game &g = t.g();
            ActorWorld &a = g.actors;
            PlayerState &her = t.her();
            // Somebody to be fired at, a way off where she can see them.
            int foe = -1;
            for (int i = 0; i < a.count && foe < 0; ++i)
                if (a.states[i].active && isMonster(a.states[i].kind) && a.states[i].ai < kAiDying && a.states[i].script < 0 &&
                    a.states[i].kind != static_cast<std::uint8_t>(ActorKind::Barnacle) && aiFind(a, i) != nullptr &&
                    classRelationship(kClassPlayer, actorClass(a.states[i])) >= kRelDislike)
                    foe = i;
            if (foe < 0)
                return std::printf("  %s: nobody there to fight\n", map), void();
            const fx eye[3] = {her.origin[0], her.origin[1], her.origin[2] + her.viewHeight};
            // (Not past the player, whom she would not fire by.)
            const std::uint16_t toPlayer = fxAtan2Turns(g.player.origin[1] - eye[1], g.player.origin[0] - eye[0]);
            // (With nothing before it there, lower than her eye: the edge of
            // what she stands on may hide it.)
            int off = 0;
            fx way[2] = {0, 0};
            for (int n = 0; n < 16; ++n)
            {
                fx s, c;
                fxSinCos(static_cast<std::uint16_t>(n * 4096), s, c);
                if (std::abs(static_cast<std::int16_t>(n * 4096 - toPlayer)) <= 8000)
                    continue;
                for (int at = 250; at > off && at >= 40; at -= 30)
                {
                    const fx past[3] = {eye[0] + c * (at + 40), eye[1] + s * (at + 40), eye[2]};
                    const fx there[3] = {eye[0] + c * at, eye[1] + s * at, her.origin[2] - fxFromInt(24)};
                    if (traceShot(g.move, eye, past).fraction < kFractionOne || traceShot(g.move, eye, there).fraction < kFractionOne)
                        continue;
                    off = at, way[0] = c, way[1] = s;
                }
            }
            const int away = which == kClose ? 40 : off;
            check(away >= 40, name("(there is room about her)").c_str());
            if (away < 40)
                return;
            ActorState &it = a.states[foe];
            const auto put = [&] {
                for (int k = 0; k < 2; ++k)
                    it.pos[k] = her.origin[k] + way[k] * away;
                it.pos[2] = her.origin[2] - (which == kClose ? 0 : fxFromInt(36));
                AiMonster *m = aiFind(a, foe);
                if (m == nullptr)
                    return;
                coopMind(a, foe, which == kAfterPlayer ? 0 : 1);
                m->enemy = which == kUnaware ? kAiNone : kAiPlayer;
                actorPlaceBox(a, foe);
            };
            // (These alone: a map may give her better. As a slave, what the
            // map gives: the claws and the beam.)
            const bool slave = std::strcmp(map, "dy_alien") == 0;
            if (!slave)
                her.inv.have = (her.inv.have & kHaveSuit) | 1u << kWeaponGlock | 1u << kWeaponCrowbar | 1u << kWeaponSatchel | 1u << kWeaponGrenade;
            her.inv.current = slave ? kWeaponVorti : kWeaponGrenade;
            her.inv.clipGlock = 3;
            her.inv.ammo9mm = 100;
            it.health = 30;
            const int stays = g.player.health;
            const std::uint32_t mines = her.inv.have;
            int fired = 0, armed = -1;
            for (int f = 0; f < 300 && it.active && it.ai < kAiDying; ++f)
            {
                her.health = 100;
                put();
                if (which == kPlayerBetween)
                {
                    for (int k = 0; k < 2; ++k)
                        g.player.origin[k] = her.origin[k] + way[k] * (away / 2);
                    g.player.origin[2] = her.origin[2];
                    g.player.velocity[0] = g.player.velocity[1] = g.player.velocity[2] = 0;
                }
                const int had = her.inv.clipGlock + her.inv.ammo9mm;
                t.run(1);
                fired += had - her.inv.clipGlock - her.inv.ammo9mm;
                if (armed < 0 && her.inv.current != kWeaponGrenade)
                    armed = her.inv.current;
            }
            const bool dead = !it.active || it.ai >= kAiDying || it.health <= 0;
            const std::uint16_t *kills = g.logic.coop.value.kills;
            std::printf("  %s, case %d: kind %d at %d, %d fired with %d, %s, kills %d and %d\n", map, which, it.kind, away, fired, armed,
                        dead ? "dead" : "alive", kills[0], kills[1]);
            if (slave)
                check(dead == (which == kAfterHer || which == kAfterPlayer || which == kClose) && kills[0] == 0,
                      name(dead ? "nobody is struck who should not be" : "a slave strikes too").c_str());
            else if (which == kAfterHer || which == kAfterPlayer)
                check(dead && fired >= 4 && armed == kWeaponGlock && kills[1] == 1 && kills[0] == 0 && t.solo.tally.shots == fired,
                      name(which == kAfterHer ? "who is after her is shot" : "who is after the player is shot").c_str());
            else if (which == kClose)
                check(dead && fired == 0 && armed == kWeaponCrowbar && kills[1] == 1, name("close by, she strikes").c_str());
            else
                check(!dead && fired == 0, name(which == kUnaware ? "who has not noticed them is let be" : "nothing is fired through the player").c_str());
            check(g.player.health == stays || which == kPlayerBetween || which == kAfterPlayer, name("the player is not hurt by it").c_str());
            check(her.inv.have == mines, name("nothing that blows up is used").c_str());
            if (which == kAfterHer && !slave)
            {
                t.run(150);
                check(her.inv.clipGlock == gunKind(kWeaponGlock).holds, name("and she loads again after it").c_str());
            }
        }
    }

    /// A checkpoint of one played alone goes on alone, and with two.
    void testKept(const std::string &decay, const char *map)
    {
        const auto name = [&](const char *what) { return std::string(map) + ", a checkpoint: " + what; };
        Solo t;
        if (!t.load(decay, map))
            return check(false, name("cooks").c_str());
        t.begin();
        t.run(30);
        Game &g = t.g();
        coopSoloSwitch(t.match(), g.logic, g.player);
        bool due = false;
        for (int f = 0; f < 1800 && !due; ++f)
        {
            t.run(1);
            due = coopKeepDue(t.match(), g.logic, g.player, 33);
        }
        check(due, name("one is made, once it is quiet").c_str());
        t.her().health = 44;
        t.her().inv.ammo9mm = 33;
        t.solo.lampOn = true, t.solo.lampCharge = 60000;
        t.solo.tally.shots = 9;
        t.run(1);
        MissionHead head = coopPartnerKept(t.coop(), g.logic);
        const std::vector<std::uint8_t> stands = takeMapState(g.logic, g.player, 7);
        head.digest = crc32(stands.data(), static_cast<std::uint32_t>(stands.size()));
        missionSeal(head, stands);
        check((head.carried & kMissionSwapped) != 0 && (head.carried & kMissionCarried) != 0, name("it says who was played").c_str());
        const PlayerState were[2] = {g.player, t.her()};
        for (const bool two : {false, true})
        {
            Solo u;
            Pair pair;
            Pair &p = two ? pair : u.pair;
            p.swapped = true;
            if (two ? !pair.load(decay, map, 0) : !u.load(decay, map, true))
                return check(false, name("the map again").c_str());
            for (int n = 0; n < (two ? 2 : 1); ++n)
            {
                Game &h = p.c[n]->g();
                check(layMapState(stands.data(), head.bytes, h.logic, h.player, 7), name("it is laid").c_str());
                Arsenal *const arsenal = h.player.arsenal;
                bool lampOn = false;
                std::int32_t charge = 0;
                if (n == 0)
                {
                    h.player = were[0];
                    h.player.arsenal = arsenal;
                }
                else
                {
                    missionPlace(head, h.player, lampOn, charge);
                }
                p.c[n]->match->resumes = true;
                p.c[n]->model = t.pair.c[0]->model;
            }
            if (two)
                pair.begin(0);
            else
                u.begin(&head);
            p.c[0]->match->resumes = false;
            for (int f = 0; f < 60; ++f)
            {
                p.tick();
                if (two && p.c[1]->match->playing)
                    p.c[1]->match->resumes = false;
            }
            const PlayerState *const is[2] = {&p.c[0]->g().player, two ? &p.c[1]->g().player : &u.her()};
            for (int n = 0; n < 2; ++n)
            {
                bool near = true;
                for (int k = 0; k < 3; ++k)
                    near = near && std::abs(is[n]->origin[k] - were[n].origin[k]) < fxFromInt(24);
                check(near && is[n]->health == were[n].health && is[n]->inv.have == were[n].inv.have && is[n]->inv.ammo9mm == were[n].inv.ammo9mm,
                      name(two ? (n == 0 ? "gone on with by two, the host" : "gone on with by two, the partner")
                               : (n == 0 ? "gone on with, the player" : "gone on with, the other"))
                          .c_str());
            }
            check(p.c[0]->match->seat(0) == 1, name("and each is who she was").c_str());
            if (!two)
                check(u.solo.lampOn && u.solo.lampCharge > 59000 && u.solo.tally.shots == 9, name("with her lamp and what she did").c_str());
        }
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
        std::printf("test_solo: Decay is not installed beside HLDS_VALVE_DIR: not played\n");
        return 77;
    }
    const char *one = std::getenv("HLDS_SOLO_MAP");
    const auto wanted = [&](const char *map) { return one == nullptr || *one == '\0' || std::strcmp(one, map) == 0; };
    for (const char *map : {"dy_accident1", "dy_accident2", "dy_dampen", "dy_uplink"})
        if (wanted(map))
        {
            testSwitch(decay.string(), map, false);
            testSwitch(decay.string(), map, true);
            testDeath(decay.string(), map);
            testDefence(decay.string(), map);
            testKept(decay.string(), map);
        }
    for (const char *map : {"dy_accident2", "dy_dampen", "dy_dorms", "dy_alien"})
        if (wanted(map))
            testPlaces(decay.string(), map);
    if (wanted("dy_alien"))
        testDefence(decay.string(), "dy_alien");
    if (g_failures == 0)
        std::printf("test_solo: ok\n");
    return g_failures == 0 ? 0 : 1;
}
