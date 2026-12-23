// The monsters the story needs somewhere getting there, on the game's own
// maps (Half-Life's, and Blue Shift's and Opposing Force's beside it), as
// issue #21's gargantua did not: c2a1's, held at the foot of a rise, never
// came down into the room that kills it.
//
// - Every scripted walk or run (a scripted_sequence's or an
//   aiscripted_sequence's move to its mark), fired by its name -- or by the
//   multi_manager that starts it with another, as the story does: its actor,
//   from where the map starts it, must walk onto the mark -- not be put
//   there, which this port does to a walker held up out of the player's
//   sight (the game's never jumps: it stays where it is held). One that does
//   not is tried again from its actor's nearest other mark: the story plays
//   its scenes in order, and many put their people somewhere first.
// - Every trigger that only a monster sets off: a monster near it, with the
//   player standing in it, must come into it.
// - Chases the story waits on (kChases): the monster must come into the box.
//
// A report: one line for each that does not get there. Only a case in
// kChases, or one named in kMustArrive, fails the suite -- the others are to
// be held up against the game's own (tools/ref/diag), where the game's may
// not get there either. Held up so, most do not (December 2026). Those that
// did only in the game have a scene in tools/ref/diag/arr_*.txt, and those
// that now do here too are in kMustArrive. c1a3a's dead2 is caught by a
// barnacle on his way, or not, in both: as the game's, it thinks only every
// second or so with the player out of its sight, and he runs under it in a
// fifth of that. Caught, he stays caught (the port's was put on his mark,
// out of its mouth, until then).
// (Walkers sent along a path_corner chain are not looked at: the port's do
// not follow one.)
//
// HLDS_ARRIVALS_MAPS=c2a1,ba_tram2: only those maps. HLDS_ARRIVALS_LOG=1:
// a line for those that get there too.

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include "TestGame.hpp"
#include "hlds/AtomicWrite.hpp"

using namespace hlds;
using namespace hldata;
using namespace hldstest;

namespace
{
    /// A chase the story waits on: the monster called `monster` must come
    /// into the box of the record called `box`, after `fire` is fired, with
    /// the player (unhurt) going by `route` at a walk, and waiting at its
    /// end.
    struct Chase
    {
        const char *game, *map, *monster, *box, *fire;
        int route[6][3];
        int stops;
        int ms;
    };
    // c2a1: the gate opened ("restock"), the gargantua comes after the
    // player, who goes up the corridor, along the hall and down its ramp,
    // to the valve that sets off the trap (issue #21).
    const Chase kChases[] = {
        {"valve", "c2a1", "garg", "electro_hurt", "restock",
         {{0, 400, 100}, {0, 2128, 100}, {-500, 2128, 100}, {-900, 2128, 100}, {-1200, 2380, 100}}, 5, 90000},
    };

    /// Scripted walks that must get there: game, map, the script's mark.
    struct MustArrive
    {
        const char *game, *map;
        int mark[3];
    };
    const MustArrive kMustArrive[] = {
        {"valve", "t0a0", {1904, 700, -8}},       // cjumphole: a hologram, crouched under a pipe
        {"valve", "c2a5f", {1140, 1397, -1664}},  // barney_door2: to a mark well below his walkway
        {"gearbox", "of1a5", {-1976, -640, 336}}, // chase1: after the slave ahead of him (runn1)
    };

    struct Totals
    {
        int walks = 0, arrived = 0, fromOther = 0, put = 0, stuck = 0, brokenOff = 0, noActor = 0, busy = 0, there = 0;
        int triggers = 0, entered = 0, notEntered = 0, noMonster = 0;
    };

    bool wanted(const std::string &map)
    {
        const char *only = std::getenv("HLDS_ARRIVALS_MAPS");
        if (only == nullptr || only[0] == '\0')
            return true;
        const std::string list = std::string(",") + only + ",";
        return list.find("," + map + ",") != std::string::npos;
    }

    bool logAll() { return std::getenv("HLDS_ARRIVALS_LOG") != nullptr; }

    int nameOf(const Game &g, std::string_view name)
    {
        if (name.empty())
            return 0;
        const std::uint32_t hash = nameHash(std::string(name).c_str());
        for (std::uint32_t i = 1; i < g.view.nameCount; ++i)
        {
            if (g.view.nameHashes[i] == hash)
                return static_cast<int>(i);
        }
        return 0;
    }

    /// The map's entity of class `cls` (or `cls2`) nearest `at`, within
    /// `within` units: for the report.
    const Entity *entityAt(const std::vector<Entity> &entities, const char *cls, const char *cls2, const fx *at,
                           double within)
    {
        const Entity *best = nullptr;
        double bestD = within;
        for (const Entity &e : entities)
        {
            if (e.className() != cls && e.className() != cls2)
                continue;
            double o[3];
            if (!e.vec3("origin", o))
                continue;
            const double d = std::fabs(o[0] - fxToInt(at[0])) + std::fabs(o[1] - fxToInt(at[1])) +
                             std::fabs(o[2] - fxToInt(at[2])) * 0.25;
            if (d < bestD)
            {
                bestD = d;
                best = &e;
            }
        }
        return best;
    }

    std::string text(std::string_view s) { return s.empty() ? std::string("-") : std::string(s); }

    struct Map
    {
        std::string game, name, dir;
        std::vector<Entity> entities;
        std::unique_ptr<Game> g;
        Globals globals;
        Cheats cheats;
    };

    void begin(Map &m)
    {
        m.globals = Globals();
        restart(*m.g, &m.globals);
        m.cheats = Cheats();
        m.g->player.cheats = &m.cheats;
    }

    fx xyDistance(const fx *a, const fx *b)
    {
        const fx d[3] = {a[0] - b[0], a[1] - b[1], 0};
        return fxLength(d);
    }

    bool mustArrive(const Map &m, const fx *mark)
    {
        for (const MustArrive &k : kMustArrive)
        {
            if (m.game == k.game && m.name == k.map && fxToInt(mark[0]) == k.mark[0] &&
                fxToInt(mark[1]) == k.mark[1] && fxToInt(mark[2]) == k.mark[2])
                return true;
        }
        return false;
    }

    // ------------------------------------------------------------ the walks

    /// How one try at a walk went.
    struct Walk
    {
        int actor = -1;
        bool here = false; ///< (no actor taken:) one it could take is here, busy
        bool moved = false, put = false, broken = false, stuck = false;
        fx from[3] = {0, 0, 0}, at[3] = {0, 0, 0};
        int heldMs = 0, ms = 0;
        bool hasGoal = false;
        bool bad() const { return moved && (put || broken || stuck); }
        const char *what() const
        {
            return !moved ? "already there" : put ? "PUT THERE" : broken ? "BROKEN OFF" : stuck ? "STUCK" : "arrives";
        }
    };

    /// The multi_manager that starts the script named `name` together with
    /// another (of1a5's startrunning: the slave ahead, then the one that
    /// chases him) -- fired in its place, as the story does; -1 if none.
    int storyManager(const Game &g, std::uint16_t name)
    {
        if (name == 0)
            return -1;
        for (int i = 0; i < g.logic.recordCount; ++i)
        {
            const LogicRecord &r = g.view.logic[i];
            if (r.kind != static_cast<std::uint8_t>(LogicKind::MultiManager))
                continue;
            bool ours = false, other = false;
            for (int k = 0; k < r.auxCount; ++k)
            {
                const std::uint16_t target = g.logic.aux[r.firstAux + k].target;
                if (target == name)
                {
                    ours = true;
                    continue;
                }
                for (int j = 0; j < g.logic.recordCount && !other; ++j)
                    other = g.view.logic[j].name == target &&
                            g.view.logic[j].kind == static_cast<std::uint8_t>(LogicKind::Script);
            }
            if (ours && other)
                return i;
        }
        return -1;
    }

    /// One scripted walk: fired a second in (if it has not taken its actor
    /// by itself by then), and watched until its actor is on its mark, or
    /// held, or out of time. From where the map starts its actor; or, with
    /// `start`, from the mark of that other script of the same actor (the
    /// scene before, as the story has it there).
    Walk tryWalk(Map &m, int index, int start)
    {
        begin(m);
        Game &g = *m.g;
        const LogicRecord &record = g.view.logic[index];
        LogicState &state = g.logic.states[index];
        const fx *mark = record.move;
        Walk w;
        if (start >= 0)
        {
            const LogicRecord &before = g.view.logic[start];
            for (int i = 0; i < g.actors.count; ++i)
            {
                ActorState &a = g.actors.states[i];
                if (!a.active || a.name != record.extra[0])
                    continue;
                for (int k = 0; k < 3; ++k)
                    a.pos[k] = before.move[k];
                a.yaw = static_cast<std::uint16_t>(before.speed);
                actorToFloorAs(g.move, a, fxFromInt(18), fxFromInt(36));
            }
        }
        fx before = 0;
        int limit = 60000;
        for (; w.ms < limit; w.ms += 33)
        {
            // (By its name, as the story fires it: every script of that
            // name together, which wait for each other.)
            if (w.ms == 990 && state.phase == hldata::detail::kScriptIdle && !state.running && !state.dead)
            {
                if (const int manager = storyManager(g, record.name); manager >= 0)
                    logicUse(g.logic, g.player, manager, -1, kUseToggle);
                else if (record.name != 0)
                    logicFire(g.logic, g.player, record.name, -1, kUseToggle, 0);
                else
                    logicUse(g.logic, g.player, index, -1, kUseToggle);
            }
            const bool wasMoving = w.actor >= 0 && state.phase == hldata::detail::kScriptMoving &&
                                   g.actors.states[w.actor].script == index;
            if (wasMoving)
                before = xyDistance(g.actors.states[w.actor].pos, mark);
            g.frame();
            g.player.health = 100;
            if (w.actor < 0 && state.phase != hldata::detail::kScriptIdle &&
                state.bits < static_cast<std::uint32_t>(g.actors.count))
            {
                w.actor = static_cast<int>(state.bits);
                for (int a = 0; a < 3; ++a)
                    w.from[a] = g.actors.states[w.actor].pos[a];
                // (Time for the walk: two of what it should take at a walk's
                // pace, and ten seconds.)
                limit = w.ms + 10000 + static_cast<int>(fxToInt(xyDistance(w.from, mark)) * 2000 / 60);
            }
            if (w.actor < 0)
                continue;
            const ActorState &a = g.actors.states[w.actor];
            if (state.phase == hldata::detail::kScriptMoving && a.script == index)
            {
                w.moved = true;
                w.heldMs = state.travel[1];
                for (int k = 0; k < 3; ++k)
                    w.at[k] = a.pos[k];
                continue;
            }
            if (wasMoving)
            {
                // On its mark, or let go of: put there if it was not a few
                // steps from it the frame before.
                if (a.script == index &&
                    (state.phase == hldata::detail::kScriptHolding || state.phase == hldata::detail::kScriptPlaying))
                    w.put = before > fxFromInt(40);
                else
                    w.broken = true;
                break;
            }
            if (state.phase == hldata::detail::kScriptHolding || state.phase == hldata::detail::kScriptPlaying ||
                state.dead)
                break; // (got there with no walk to make)
        }
        if (w.actor < 0)
        {
            for (int i = 0; i < g.actors.count && !w.here; ++i)
            {
                const ActorState &a = g.actors.states[i];
                w.here = a.active && (record.extra[0] != 0 ? a.name == record.extra[0]
                                                           : record.damage != 0 && a.kind == record.damage - 1);
            }
            return w;
        }
        const ActorState &a = g.actors.states[w.actor];
        w.stuck = w.moved && !w.put && !w.broken && state.phase == hldata::detail::kScriptMoving;
        if (!w.put)
            for (int k = 0; k < 3; ++k)
                w.at[k] = a.pos[k];
        w.hasGoal = a.hasGoal;
        return w;
    }

    /// One scripted walk, from the map's start -- and, if its actor does not
    /// get there from there, from the nearest mark of another script of the
    /// same actor's (the scene before it, most likely: one that put it
    /// somewhere else first, as Blue Shift's and Opposing Force's scenes put
    /// their people in a room out of the way until they are wanted).
    void walkTo(Map &m, int index, Totals &totals)
    {
        const Game &g = *m.g;
        const LogicRecord &r = g.view.logic[index];
        const fx *mark = r.move;
        Walk w = tryWalk(m, index, -1);
        const Entity *e = entityAt(m.entities, "scripted_sequence", "aiscripted_sequence", mark, 64);
        const std::string who = e != nullptr ? text(e->value("targetname")) + " (" + text(e->value("m_iszEntity")) + ")"
                                             : "#" + std::to_string(index);
        const char *how = r.extra[3] == kScriptMoveRun ? "run" : "walk";
        if (w.actor < 0)
        {
            // Nobody it could take, from the start: one made later, or come
            // from another map -- or one who is here but in another scene.
            ++(w.here ? totals.busy : totals.noActor);
            if (logAll())
                std::printf("test_arrivals: %s %s %s %s: %s\n", m.game.c_str(), m.name.c_str(), who.c_str(), how,
                            w.here ? "its actor is busy" : "no actor");
            return;
        }
        ++totals.walks;
        int other = -1;
        Walk second;
        if (w.bad() && r.extra[0] != 0)
        {
            std::int64_t best = -1;
            for (std::uint32_t i = 0; i < g.view.logicCount; ++i)
            {
                const LogicRecord &o = g.view.logic[i];
                if (static_cast<int>(i) == index || o.kind != static_cast<std::uint8_t>(LogicKind::Script) ||
                    o.extra[0] != r.extra[0])
                    continue;
                std::int64_t d = 0;
                for (int k = 0; k < 3; ++k)
                {
                    const std::int64_t v = fxToInt(o.move[k] - mark[k]);
                    d += v * v;
                }
                if (d > 16 * 16 && (best < 0 || d < best))
                {
                    best = d;
                    other = static_cast<int>(i);
                }
            }
            if (other >= 0)
                second = tryWalk(m, index, other);
        }
        const bool fromOther = other >= 0 && second.actor >= 0 && !second.bad();
        if (!w.moved)
            ++totals.there;
        else if (!w.bad())
            ++totals.arrived;
        else if (fromOther)
            ++totals.fromOther;
        else if (w.put)
            ++totals.put;
        else if (w.broken)
            ++totals.brokenOff;
        else
            ++totals.stuck;
        if ((w.bad() && !fromOther) || logAll())
        {
            std::printf("test_arrivals: %s %s %s %s, kind %d from %d %d %d to %d %d %d: %s at %d %d %d (%d off), "
                        "held %d ms, %s, after %d ms",
                        m.game.c_str(), m.name.c_str(), who.c_str(), how, g.actors.states[w.actor].kind,
                        fxToInt(w.from[0]), fxToInt(w.from[1]), fxToInt(w.from[2]), fxToInt(mark[0]),
                        fxToInt(mark[1]), fxToInt(mark[2]), w.what(), fxToInt(w.at[0]), fxToInt(w.at[1]),
                        fxToInt(w.at[2]), fxToInt(xyDistance(w.at, mark)), w.heldMs, w.hasGoal ? "a way" : "no way",
                        w.ms);
            if (other >= 0 && second.actor >= 0)
                std::printf("; from its other mark %d %d %d: %s at %d %d %d (%d off), %s", fxToInt(second.from[0]),
                            fxToInt(second.from[1]), fxToInt(second.from[2]), second.what(), fxToInt(second.at[0]),
                            fxToInt(second.at[1]), fxToInt(second.at[2]), fxToInt(xyDistance(second.at, mark)),
                            second.hasGoal ? "a way" : "no way");
            std::printf("\n");
        }
        if (w.bad() && !fromOther && mustArrive(m, mark))
            check(false, (m.name + "'s " + who + " walks onto its mark").c_str());
    }

    // --------------------------------------------------------- the triggers

    bool inBox(const ActorState &a, const std::int16_t *mins, const std::int16_t *maxs)
    {
        const int x = fxToInt(a.pos[0]), y = fxToInt(a.pos[1]), z = fxToInt(a.pos[2]);
        return x + 16 >= mins[0] && x - 16 <= maxs[0] && y + 16 >= mins[1] && y - 16 <= maxs[1] && z + 36 >= mins[2] &&
               z <= maxs[2];
    }

    bool fights(const Game &g, int i)
    {
        const ActorState &a = g.actors.states[i];
        const auto kind = static_cast<ActorKind>(a.kind);
        return a.active && a.health > 0 && i < static_cast<int>(g.aiSlots.size()) && g.aiSlots[i] >= 0 &&
               kind != ActorKind::Scientist && kind != ActorKind::Guard && kind != ActorKind::Sitter &&
               kind != ActorKind::Pose && kind != ActorKind::Generic && kind != ActorKind::Cockroach &&
               kind != ActorKind::Rat && kind != ActorKind::Barnacle && kind != ActorKind::Leech &&
               kind != ActorKind::Turret && kind != ActorKind::Miniturret && kind != ActorKind::Sentry &&
               kind != ActorKind::Tripmine;
    }

    /// The floor under a place.
    void floorUnder(Game &g, int x, int y, int z, fx *at)
    {
        const fx from[3] = {fxFromInt(x), fxFromInt(y), fxFromInt(z)};
        const fx down[3] = {from[0], from[1], fxFromInt(z - 512)};
        const Trace t = traceAll(g.move, false, from, down);
        for (int i = 0; i < 3; ++i)
            at[i] = t.endPos[i];
    }

    /// Hold the player at `spot` for `ms`, and say whether one of
    /// `monsters` (any that fights, if empty) came into the box.
    int waitInBox(Game &g, const fx *spot, const std::int16_t *mins, const std::int16_t *maxs, int ms,
                  const std::vector<int> &monsters, int *nearest)
    {
        for (int t = 0; t < ms; t += 33)
        {
            for (int i = 0; i < 3; ++i)
            {
                g.player.origin[i] = spot[i];
                g.player.velocity[i] = 0;
            }
            g.frame();
            g.player.health = 100;
            for (const int i : monsters)
            {
                if (g.actors.states[i].active && inBox(g.actors.states[i], mins, maxs))
                    return i;
            }
        }
        if (nearest != nullptr)
        {
            *nearest = 1 << 30;
            const fx centre[3] = {fxFromInt((mins[0] + maxs[0]) / 2), fxFromInt((mins[1] + maxs[1]) / 2), 0};
            for (const int i : monsters)
                if (g.actors.states[i].active)
                    *nearest = std::min(*nearest, fxToInt(xyDistance(g.actors.states[i].pos, centre)));
        }
        return -1;
    }

    /// A trigger only a monster sets off: the fighting monsters within
    /// 1,536 units, the player put in it.
    void comeInto(Map &m, int index, Totals &totals)
    {
        begin(m);
        Game &g = *m.g;
        const LogicRecord &r = g.view.logic[index];
        const int cx = (r.mins[0] + r.maxs[0]) / 2, cy = (r.mins[1] + r.maxs[1]) / 2;
        std::vector<int> near;
        for (int i = 0; i < g.actors.count; ++i)
        {
            if (!fights(g, i))
                continue;
            const ActorState &a = g.actors.states[i];
            const int dx = fxToInt(a.pos[0]) - cx, dy = fxToInt(a.pos[1]) - cy;
            if (dx * dx + dy * dy <= 1536 * 1536)
                near.push_back(i);
        }
        // (Its name, for the report: its entity's, by the box's middle.)
        std::string name = "#" + std::to_string(index);
        if (r.name != 0)
        {
            for (const Entity &e : m.entities)
                if ((e.className() == "trigger_once" || e.className() == "trigger_multiple") &&
                    nameOf(g, e.value("targetname")) == r.name)
                    name = std::string(e.value("targetname"));
        }
        if (near.empty())
        {
            ++totals.noMonster;
            if (logAll())
                std::printf("test_arrivals: %s %s trigger %s at %d %d %d: no monster near\n", m.game.c_str(),
                            m.name.c_str(), name.c_str(), cx, cy, r.mins[2]);
            return;
        }
        ++totals.triggers;
        fx spot[3];
        floorUnder(g, cx, cy, r.maxs[2] - 1, spot);
        int nearest = 0;
        const int came = waitInBox(g, spot, r.mins, r.maxs, 60000, near, &nearest);
        ++(came >= 0 ? totals.entered : totals.notEntered);
        if (came < 0 || logAll())
            std::printf("test_arrivals: %s %s trigger %s at %d %d %d (%d monsters near): %s%s\n", m.game.c_str(),
                        m.name.c_str(), name.c_str(), cx, cy, r.mins[2], static_cast<int>(near.size()),
                        came >= 0 ? "a monster comes in, kind " : "NOBODY COMES, nearest ",
                        std::to_string(came >= 0 ? g.actors.states[came].kind : nearest).c_str());
    }

    void chase(Map &m, const Chase &k)
    {
        begin(m);
        Game &g = *m.g;
        const int name = nameOf(g, k.monster), box = nameOf(g, k.box);
        int monster = -1, record = -1;
        for (int i = 0; i < g.actors.count; ++i)
            if (g.actors.states[i].active && g.actors.states[i].name == name && name != 0)
                monster = i;
        for (std::uint32_t i = 0; i < g.view.logicCount; ++i)
            if (g.view.logic[i].name == box && box != 0 && g.view.logic[i].maxs[0] > g.view.logic[i].mins[0])
                record = static_cast<int>(i);
        check(monster >= 0 && record >= 0, (m.name + " has its " + k.monster + " and its " + k.box).c_str());
        if (monster < 0 || record < 0)
            return;
        m.cheats.god = true;
        logicFire(g.logic, g.player, static_cast<std::uint16_t>(nameOf(g, k.fire)), -1, kUseToggle, 0);
        const LogicRecord &r = g.view.logic[record];
        // (By the first stop until it comes after the player, as one who
        // leads it there would: c2a1's has two soldiers to burn first, and
        // turns from the last to whoever it then sees. Then on at 160 units
        // a second, the box looked at all the while.)
        fx spot[3];
        floorUnder(g, k.route[0][0], k.route[0][1], k.route[0][2], spot);
        if (logAll())
            std::printf("test_arrivals: %s %s player from %d %d %d\n", m.game.c_str(), m.name.c_str(),
                        fxToInt(spot[0]), fxToInt(spot[1]), fxToInt(spot[2]));
        const auto after = [&]() { return g.aiSlots[monster] >= 0 && g.aiMonsters[g.aiSlots[monster]].enemy == kAiPlayer; };
        int came = -1, ms = 0;
        for (; (ms < 2000 || (ms < 30000 && !after())) && came < 0; ms += 500)
            came = waitInBox(g, spot, r.mins, r.maxs, 500, {monster}, nullptr);
        check(after(), (m.name + "'s " + k.monster + " comes after the player").c_str());
        for (int stop = 1; stop < k.stops && came < 0; ++stop)
        {
            const int *a = k.route[stop - 1], *b = k.route[stop];
            const double length = std::hypot(b[0] - a[0], b[1] - a[1]);
            const int steps = std::max(1, static_cast<int>(length / (160 * 0.033)));
            for (int i = 1; i <= steps && came < 0; ++i, ms += 33)
            {
                floorUnder(g, a[0] + (b[0] - a[0]) * i / steps, a[1] + (b[1] - a[1]) * i / steps, b[2], spot);
                came = waitInBox(g, spot, r.mins, r.maxs, 33, {monster}, nullptr);
            }
        }
        for (const int end = ms + k.ms; ms < end && came < 0; ms += 1000)
        {
            came = waitInBox(g, spot, r.mins, r.maxs, 1000, {monster}, nullptr);
            const ActorState &a = g.actors.states[monster];
            if (logAll() && ms % 5000 < 1000 && ms < 30000)
                std::printf("test_arrivals: %s %s %s at %d %d %d, %d ms\n", m.game.c_str(), m.name.c_str(), k.monster,
                            fxToInt(a.pos[0]), fxToInt(a.pos[1]), fxToInt(a.pos[2]), ms);
        }
        const ActorState &a = g.actors.states[monster];
        std::printf("test_arrivals: %s %s %s into %s (%d %d %d .. %d %d %d): %s, at %d %d %d after %d ms\n",
                    m.game.c_str(), m.name.c_str(), k.monster, k.box, r.mins[0], r.mins[1], r.mins[2], r.maxs[0],
                    r.maxs[1], r.maxs[2], came >= 0 ? "comes in" : "DOES NOT COME", fxToInt(a.pos[0]),
                    fxToInt(a.pos[1]), fxToInt(a.pos[2]), ms);
        check(came >= 0, (m.name + "'s " + k.monster + " comes into " + k.box).c_str());
    }

    // ------------------------------------------------------------- the maps

    void playMap(const std::string &game, const std::filesystem::path &dir, const std::string &name, Totals &totals)
    {
        Map m;
        m.game = game;
        m.name = name;
        m.dir = dir.string();
        m.g = std::make_unique<Game>();
        std::string error;
        if (!m.g->bsp.load((dir / "maps" / (name + ".bsp")).string(), error) ||
            !parseEntities(m.g->bsp.entities, m.entities, error))
            return;
        // (Only a map with something to look at is cooked.)
        int wanted = 0;
        for (const Entity &e : m.entities)
        {
            const std::string_view cls = e.className();
            const int flags = std::atoi(std::string(e.value("spawnflags", "0")).c_str());
            const std::string_view move = e.value("m_fMoveTo");
            wanted += ((cls == "scripted_sequence" || cls == "aiscripted_sequence") && (move == "1" || move == "2")) ||
                      ((cls == "trigger_once" || cls == "trigger_multiple") && (flags & 3) == 3);
        }
        bool chased = false;
        for (const Chase &k : kChases)
            chased |= game == k.game && name == k.map;
        if (wanted == 0 && !chased)
            return;
        // (The game's own node graph, as the converter cooks with it.)
        {
            std::vector<std::uint8_t> bytes;
            const std::filesystem::path nod = dir / "maps" / "graphs" / (name + ".nod");
            if (std::filesystem::exists(nod) && readFile(nod, bytes, error))
                parseNodGraph(bytes, m.g->nodGraph, error);
        }
        finish(*m.g, &m.globals, m.dir.c_str());
        check(m.g->ok, (game + " " + name + " cooks").c_str());
        if (!m.g->ok)
            return;
        Game &g = *m.g;
        for (std::uint32_t i = 0; i < g.view.logicCount; ++i)
        {
            const LogicRecord &r = g.view.logic[i];
            if (r.kind == static_cast<std::uint8_t>(LogicKind::Script) &&
                (r.extra[3] == kScriptMoveWalk || r.extra[3] == kScriptMoveRun))
                walkTo(m, static_cast<int>(i), totals);
            else if ((r.kind == static_cast<std::uint8_t>(LogicKind::TriggerOnce) ||
                      r.kind == static_cast<std::uint8_t>(LogicKind::TriggerMultiple)) &&
                     (r.flags & kLogicMonsters) && (r.flags & kLogicNoPlayer))
                comeInto(m, static_cast<int>(i), totals);
        }
        for (const Chase &k : kChases)
            if (game == k.game && name == k.map)
                chase(m, k);
        std::fflush(stdout);
    }

    void playGame(const std::string &game, const std::filesystem::path &dir)
    {
        if (!std::filesystem::exists(dir / "maps"))
        {
            std::printf("test_arrivals: no %s beside the game, its maps were not played\n", game.c_str());
            return;
        }
        std::vector<std::string> maps;
        for (const auto &file : std::filesystem::directory_iterator(dir / "maps"))
        {
            if (file.path().extension() == ".bsp" && wanted(file.path().stem().string()))
                maps.push_back(file.path().stem().string());
        }
        std::sort(maps.begin(), maps.end());
        Totals totals;
        for (const std::string &map : maps)
            playMap(game, dir, map, totals);
        std::printf("test_arrivals: %s: %d scripted walks taken: %d arrive, %d only from their actor's other mark, "
                    "%d put there, %d stuck, %d broken off, %d already there; %d with no actor, %d with a busy one\n",
                    game.c_str(), totals.walks, totals.arrived, totals.fromOther, totals.put, totals.stuck, totals.brokenOff,
                    totals.there, totals.noActor, totals.busy);
        std::printf("test_arrivals: %s: %d monster-only triggers with monsters near: %d come into, %d not; %d with "
                    "none near\n",
                    game.c_str(), totals.triggers, totals.entered, totals.notEntered, totals.noMonster);
    }
} // namespace

int main()
{
    const char *dir = std::getenv("HLDS_VALVE_DIR");
    if (dir == nullptr || dir[0] == '\0')
    {
        std::printf("test_arrivals: HLDS_VALVE_DIR not set, the game's maps were not played\n");
        return 77;
    }
    const std::filesystem::path valve(dir);
    playGame("valve", valve);
    playGame("bshift", valve / ".." / "bshift");
    playGame("gearbox", valve / ".." / "gearbox");
    if (g_failures == 0)
        std::printf("test_arrivals: ok\n");
    return g_failures == 0 ? 0 : 1;
}
