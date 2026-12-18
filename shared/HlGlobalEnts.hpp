#pragma once

// The things maps share.
//
// An entity with a globalname is one thing, though each map that has it has
// a copy: c1a2's crates are c1a2d's, and the elevator's doors are c1a1c's
// and c1a2's. It is in one map at a time. The game keeps a table of them --
// each name, the map it is in now, and whether it is there at all -- and
// every map, as it begins or is come back to, goes by it:
//
//   - a name it has never seen: the thing is here, and the table says so;
//   - one that is gone (broken, taken away): it is gone here too;
//   - one that is in another map: here it is not there -- not drawn, not
//     solid, doing nothing -- until it comes back.
//
// It goes from one map to the next with the player when it is where they
// are: seen from the landmark, and in the landmark's transition volume if
// the map gives it one. Its namesake in the next map then takes on all it
// was -- where it was moved to, open or shut, how far along -- and the
// table has it in the next map. (A crate pushed into c1a2d is there, and
// back in c1a2 if pushed back; one broken stays broken in both.)
//
// Not a train: one the player rides goes along its own way (Arrival::train).
// Someone (Blue Shift's pool barnacles, the apache, Otis's body) goes along
// here, not as a visitor (HlTransition.hpp): into their namesake's place.
//
// The table is the game's for the whole of it, and goes into a save; what
// crosses is made as a map is left and used as the next is come into. Both
// are grown only as a map is loaded, never during play.
//
// std-only and inline: the host tests run it.

#include "HlFullGuest.hpp"
#include <vector>

#include "HlTransition.hpp"

namespace hldata
{
    /// One name in the table.
    struct GlobalEnt
    {
        std::uint32_t name = 0; ///< nameHash of the globalname
        std::uint32_t map = 0;  ///< nameHash of the map it is in
        std::uint8_t state = kGlobalOn; ///< kGlobalOn, kGlobalOff or kGlobalDead
    };

    /// One that goes into the next map: all it is, its places as from where
    /// it would be at rest.
    struct GlobalCarried
    {
        std::uint32_t name = 0;
        /// LogicKind -- or, for someone (`actor`), ActorKind: the namesake
        /// has to be one too.
        std::uint8_t kind = 0;
        /// One of the people or monsters: where they stand is `rest`, from
        /// the landmark; then `yaw` and `health`. (Nothing of `state` or
        /// `brush`.)
        bool actor = false;
        std::uint16_t yaw = 0;
        std::int16_t health = 0;
        /// Its state. `base` is less where it is (`brush.pos`).
        LogicState state;
        /// Its brush's. `pos` is how far it is from where it was built.
        BrushState brush;
        /// The low corner of its brush where it was built, from the landmark:
        /// the namesake's is put there (as the game lines them up: their
        /// boxes' low corners, which a copy of one brush has in one place).
        fx rest[3] = {0, 0, 0};
    };

    namespace detail
    {
        HL_FULL_APART GlobalEnt *globalFind(std::vector<GlobalEnt> &table, std::uint32_t name)
#if HL_FULL_HAS_BODY
        {
            for (GlobalEnt &entry : table)
            {
                if (entry.name == name)
                    return &entry;
            }
            return nullptr;
        }
#else
        ;
#endif
        HL_FULL_APART const GlobalEnt *globalFind(const std::vector<GlobalEnt> &table, std::uint32_t name)
#if HL_FULL_HAS_BODY
        {
            return globalFind(const_cast<std::vector<GlobalEnt> &>(table), name);
        }
#else
        ;
#endif

        /// The record or actor an entity record of the map names, if it
        /// is one of its global ones and names something it has; -1 if not.
        HL_FULL_APART int globalIndex(const LogicWorld &w, const EntityRecord &entity, bool &actor)
#if HL_FULL_HAS_BODY
        {
            if (entity.classId != static_cast<std::uint16_t>(EntityClass::GlobalName) || entity.reserved[0] == 0)
                return -1;
            actor = (entity.flags & kGlobalOfActor) != 0;
            const std::uint32_t i = entity.reserved[1];
            if (actor)
                return w.actors != nullptr && i < static_cast<std::uint32_t>(w.actors->recordCount)
                           ? static_cast<int>(i)
                           : -1;
            return i < static_cast<std::uint32_t>(w.recordCount) ? static_cast<int>(i) : -1;
        }
#else
        ;
#endif

        /// Whether it is here: an actor not taken away (a body is still
        /// one); a record not taken away -- dead, and its brush gone with it
        /// (a breakable broken; one only used up still stands).
        HL_FULL_APART bool globalHere(const LogicWorld &w, int i, bool actor)
#if HL_FULL_HAS_BODY
        {
            if (actor)
                return w.actors->states[i].active;
            const std::uint16_t brush = w.records[i].brush;
            return !w.states[i].dead || (brush != kNoBrush && brush < w.brushCount && w.brushStates[brush].active);
        }
#else
        ;
#endif

        /// Not here: gone, or in another map.
        HL_FULL_APART void globalAway(LogicWorld &w, int i, bool actor)
#if HL_FULL_HAS_BODY
        {
            if (actor)
            {
                ActorState &one = w.actors->states[i];
                if (!one.active)
                    return;
                aiSquadLeave(*w.actors, i);
                one.active = false;
                actorPlaceBox(*w.actors, i);
                return;
            }
            w.states[i].dead = true;
            w.states[i].timer = -1;
            const std::uint16_t brush = w.records[i].brush;
            if (brush != kNoBrush && brush < w.brushCount && w.brushStates[brush].active)
            {
                logicSetBrushActive(w, brush, false);
                if (w.actors != nullptr)
                    decalsOffBrush(*w.actors, brush);
            }
        }
#else
        ;
#endif

        /// Whether a box is where it would go with the player: seen from
        /// the landmark's leaf (at its middle or a corner), and in one of
        /// the landmark's transition volumes if the map has any.
        HL_FULL_APART bool globalGoes(const LogicWorld &w, const Landmark &here, const fx *mins, const fx *maxs)
#if HL_FULL_HAS_BODY
        {
            bool any = false, in = false;
            for (int r = 0; r < w.recordCount && !in; ++r)
            {
                const LogicRecord &record = w.records[r];
                if (record.kind != static_cast<std::uint8_t>(LogicKind::Transition) || record.extra[0] != here.hash)
                    continue;
                any = true;
                in = true;
                for (int a = 0; a < 3; ++a)
                    in = in && maxs[a] >= fxFromInt(record.mins[a]) && mins[a] <= fxFromInt(record.maxs[a]);
            }
            if (any && !in)
                return false;
            if (w.world == nullptr)
                return true;
            const int from = worldLeaf(*w.world, here.origin);
            for (int corner = 0; corner < 9; ++corner)
            {
                fx p[3];
                for (int a = 0; a < 3; ++a)
                {
                    // (A unit inside: a corner is on the faces of the leaves
                    // round it.)
                    p[a] = corner == 8 ? (mins[a] + maxs[a]) / 2
                                       : ((corner >> a) & 1) ? maxs[a] - kFxOne : mins[a] + kFxOne;
                }
                if (leafSees(*w.world, from, worldLeaf(*w.world, p)))
                    return true;
            }
            return false;
        }
#else
        ;
#endif
    } // namespace detail

    /// What the table says, made so in the map `map` (its name's hash): as
    /// it begins (after logicInit), and again once a state is laid over it
    /// (a save's, a map come back to), which may have from before what has
    /// gone or moved on since. What is here and not in the table goes into
    /// it.
    HL_FULL_APART void globalsSettle(LogicWorld &w, const EntityRecord *entities, std::uint32_t count,
                              std::vector<GlobalEnt> &table, std::uint32_t map)
#if HL_FULL_HAS_BODY
    {
        if (map == 0)
            return;
        for (std::uint32_t e = 0; e < count; ++e)
        {
            bool actor = false;
            const int i = detail::globalIndex(w, entities[e], actor);
            if (i < 0)
                continue;
            const std::uint32_t name = entities[e].reserved[0];
            GlobalEnt *entry = detail::globalFind(table, name);
            if (entry == nullptr)
            {
                if (detail::globalHere(w, i, actor))
                {
                    GlobalEnt fresh;
                    fresh.name = name;
                    fresh.map = map;
                    table.push_back(fresh);
                }
                continue;
            }
            if (entry->state == kGlobalDead || entry->map != map)
                detail::globalAway(w, i, actor);
        }
    }
#else
    ;
#endif

    /// What of the map's own has gone from it since, gone for good in the
    /// table: as it is left, and before a save of it.
    HL_FULL_APART void globalsNote(const LogicWorld &w, const EntityRecord *entities, std::uint32_t count,
                            std::vector<GlobalEnt> &table, std::uint32_t map)
#if HL_FULL_HAS_BODY
    {
        if (map == 0)
            return;
        for (std::uint32_t e = 0; e < count; ++e)
        {
            bool actor = false;
            const int i = detail::globalIndex(w, entities[e], actor);
            if (i < 0)
                continue;
            GlobalEnt *entry = detail::globalFind(table, entities[e].reserved[0]);
            if (entry != nullptr && entry->map == map && !detail::globalHere(w, i, actor))
                entry->state = kGlobalDead;
        }
    }
#else
    ;
#endif

    /// Those of the map's own that go with the player by the landmark
    /// `here`, into `out` (emptied first).
    HL_FULL_APART void globalsCarry(const LogicWorld &w, const EntityRecord *entities, std::uint32_t count,
                             const std::vector<GlobalEnt> &table, std::uint32_t map, const Landmark *here,
                             std::vector<GlobalCarried> &out)
#if HL_FULL_HAS_BODY
    {
        out.clear();
        if (map == 0 || here == nullptr)
            return;
        for (std::uint32_t e = 0; e < count; ++e)
        {
            bool actor = false;
            const int i = detail::globalIndex(w, entities[e], actor);
            if (i < 0)
                continue;
            const GlobalEnt *entry = detail::globalFind(table, entities[e].reserved[0]);
            if (actor)
            {
                // (Not one dead or dying: on the other side it would stand
                // up whole.)
                const ActorState &one = w.actors->states[i];
                if (entry == nullptr || entry->map != map || entry->state == kGlobalDead || !one.active ||
                    (actorThinks(one.kind) && one.ai >= kAiDying))
                    continue;
                const fx mins[3] = {one.pos[0] - fxFromInt(16), one.pos[1] - fxFromInt(16), one.pos[2]};
                const fx maxs[3] = {one.pos[0] + fxFromInt(16), one.pos[1] + fxFromInt(16),
                                    one.pos[2] + fxFromInt(72)};
                if (!detail::globalGoes(w, *here, mins, maxs))
                    continue;
                GlobalCarried someone;
                someone.name = entities[e].reserved[0];
                someone.kind = one.kind;
                someone.actor = true;
                someone.yaw = one.yaw;
                someone.health = one.health;
                for (int a = 0; a < 3; ++a)
                    someone.rest[a] = one.pos[a] - here->origin[a];
                out.push_back(someone);
                continue;
            }
            const LogicRecord &record = w.records[i];
            if (entry == nullptr || entry->map != map || entry->state == kGlobalDead ||
                record.brush == kNoBrush || record.brush >= w.brushCount || !detail::globalHere(w, i, false))
                continue;
            const MoverHull &hull = w.movers[record.brush];
            if (!detail::globalGoes(w, *here, hull.mins, hull.maxs))
                continue;
            const Brush &brush = w.brushes[record.brush];
            GlobalCarried one;
            one.name = entities[e].reserved[0];
            one.kind = record.kind;
            one.state = w.states[i];
            one.brush = w.brushStates[record.brush];
            for (int a = 0; a < 3; ++a)
            {
                one.state.base[a] -= one.brush.pos[a];
                one.brush.pos[a] -= brush.origin[a];
                one.rest[a] = fxFromInt(brush.mins[a]) - here->origin[a];
            }
            out.push_back(one);
        }
    }
#else
    ;
#endif

    /// Someone of the map's own who is one of its global entities does not
    /// go along as a visitor as well: out of `arrival` (and `from`, which of
    /// the map's actors each visitor is: makeArrival's).
    HL_FULL_APART void globalsOffVisitors(const LogicWorld &w, const EntityRecord *entities, std::uint32_t count,
                                   Arrival &arrival, std::int16_t *from)
#if HL_FULL_HAS_BODY
    {
        if (from == nullptr)
            return;
        for (int v = 0; v < kMaxVisitors; ++v)
        {
            for (std::uint32_t e = 0; e < count && from[v] >= 0; ++e)
            {
                bool actor = false;
                if (detail::globalIndex(w, entities[e], actor) == from[v] && actor)
                {
                    arrival.visitors[v] = Arrival::Visitor();
                    from[v] = -1;
                }
            }
        }
    }
#else
    ;
#endif

    /// Come into the map `map` by the landmark `here`: what came along is
    /// put in its namesakes, and is in this map now. Then whoever of the
    /// map's own came back as a visitor (its own actor, here again) is in
    /// this map in the table too. Call after the visitors are placed
    /// (applyArrival), and after globalsSettle.
    HL_FULL_APART void globalsArrive(LogicWorld &w, const EntityRecord *entities, std::uint32_t count,
                              std::vector<GlobalEnt> &table, std::uint32_t map, const Landmark *here,
                              const std::vector<GlobalCarried> &carried)
#if HL_FULL_HAS_BODY
    {
        if (map == 0)
            return;
        for (const GlobalCarried &one : carried)
        {
            for (std::uint32_t e = 0; e < count && here != nullptr && one.actor; ++e)
            {
                bool actor = false;
                const int i = detail::globalIndex(w, entities[e], actor);
                if (i < 0 || !actor || entities[e].reserved[0] != one.name || w.actors->records[i].kind != one.kind)
                    continue;
                ActorState &someone = w.actors->states[i];
                someone.active = true;
                for (int a = 0; a < 3; ++a)
                    someone.pos[a] = here->origin[a] + one.rest[a];
                someone.yaw = one.yaw;
                someone.health = one.health;
                actorPlaceBox(*w.actors, i);
                GlobalEnt *entry = detail::globalFind(table, one.name);
                if (entry == nullptr)
                {
                    table.emplace_back();
                    entry = &table.back();
                    entry->name = one.name;
                }
                entry->map = map;
                entry->state = kGlobalOn;
                break;
            }
            for (std::uint32_t e = 0; e < count && here != nullptr && !one.actor; ++e)
            {
                bool actor = false;
                const int i = detail::globalIndex(w, entities[e], actor);
                if (i < 0 || actor || entities[e].reserved[0] != one.name || w.records[i].kind != one.kind ||
                    w.records[i].brush == kNoBrush || w.records[i].brush >= w.brushCount)
                    continue;
                const std::uint16_t b = w.records[i].brush;
                const Brush &brush = w.brushes[b];
                fx pos[3];
                for (int a = 0; a < 3; ++a)
                    pos[a] = brush.origin[a] + one.brush.pos[a] + one.rest[a] + here->origin[a] - fxFromInt(brush.mins[a]);
                // (Whom it fires and its master are this map's: names and
                // records are each map's own.)
                LogicState state = one.state;
                state.master = w.states[i].master;
                state.target = w.states[i].target;
                for (int a = 0; a < 3; ++a)
                    state.base[a] += pos[a];
                w.states[i] = state;
                BrushState &at = w.brushStates[b];
                at.active = one.brush.active;
                at.look = one.brush.look;
                at.frame = one.brush.frame;
                at.scroll = one.brush.scroll;
                logicPlaceBrushTurned(w, b, pos, one.brush.angles);
                GlobalEnt *entry = detail::globalFind(table, one.name);
                if (entry == nullptr)
                {
                    table.emplace_back();
                    entry = &table.back();
                    entry->name = one.name;
                }
                entry->map = map;
                entry->state = kGlobalOn;
                break;
            }
        }
        // (Someone is known by name: the visitor took their own place back,
        // or a stranger took it, who is not them.)
        for (std::uint32_t e = 0; e < count && w.actors != nullptr && w.actors->records != nullptr; ++e)
        {
            bool actor = false;
            const int i = detail::globalIndex(w, entities[e], actor);
            if (i < 0 || !actor)
                continue;
            const ActorState &one = w.actors->states[i];
            const std::uint16_t own = w.actors->records[i].name;
            GlobalEnt *entry = detail::globalFind(table, entities[e].reserved[0]);
            if (entry == nullptr || entry->map == map || entry->state == kGlobalDead || !one.active ||
                own == 0 || w.nameHashes == nullptr || own >= w.nameCount || one.nameHash != w.nameHashes[own])
                continue;
            entry->map = map;
        }
    }
#else
    ;
#endif
} // namespace hldata
