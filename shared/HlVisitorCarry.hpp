#pragma once

// Those who come along across a level change, and what they think: taken
// as the old map is left, given to each who found a place in the new one
// (HlVisitorMinds.hpp says how). Here, beside the minds' save
// (HlSaveState.hpp, HlAiSave.hpp), for a schedule goes by its id.
//
// std-only and inline: the host tests run it.

#include "HlFullGuest.hpp"
#include "HlSaveState.hpp"
#include "HlVisitorMinds.hpp"

namespace hldata
{
    /// Taken as the map is left: of each of `arrival`'s visitors that has a
    /// mind (`from`: makeArrival's, which actor each is).
    HL_FULL_APART void visitorMindsCarry(const ActorWorld &a, const Arrival &arrival, const std::int16_t *from,
                                  const Landmark *landmark, VisitorMinds &out)
#if HL_FULL_HAS_BODY
    {
        out = VisitorMinds();
        if (a.ai == nullptr || from == nullptr || landmark == nullptr)
            return;
        out.now = a.ai->now;
        for (int k = 0; k < 3; ++k)
            out.landmark[k] = landmark->origin[k];
        for (int v = 0; v < kMaxVisitors; ++v)
        {
            out.from[v] = from[v];
            const Arrival::Visitor &visitor = arrival.visitors[v];
            if (visitor.model == 0 || from[v] < 0 || from[v] >= a.count || !(visitor.light & kVisitorMind))
                continue;
            const AiMonster *mind = aiFind(a, from[v]);
            if (mind == nullptr)
                continue;
            VisitorMind carried;
            carried.visitor = v;
            carried.health = a.states[from[v]].health;
            carried.ai = a.states[from[v]].ai;
            carried.mind = *mind;
            carried.mind.scheduleId = aiScheduleId(mind->schedule);
            carried.mind.schedule = nullptr;
            out.minds.push_back(carried);
        }
    }
#else
    ;
#endif

    /// Given to those who found a place in the map just arrived in (`at`:
    /// where each of the Arrival's visitors is here, -1 not; applyArrival's),
    /// by the landmark `landmark`. Instead of what applyArrival gave them of
    /// the Arrival's.
    HL_FULL_APART void visitorMindsArrive(ActorWorld &a, const VisitorMinds &carried, const std::int16_t *at,
                                   const Landmark *landmark)
#if HL_FULL_HAS_BODY
    {
        if (a.ai == nullptr || at == nullptr || landmark == nullptr)
            return;
        fx shift[3];
        for (int k = 0; k < 3; ++k)
            shift[k] = landmark->origin[k] - carried.landmark[k];
        const std::int32_t now = a.ai->now;
        // Whom it means: the player still; one who came along, where he is
        // here; anyone else, no one.
        auto who = [&](std::int16_t ref) -> std::int16_t
        {
            if (ref < 0)
                return ref;
            for (int v = 0; v < kMaxVisitors; ++v)
            {
                if (carried.from[v] == ref)
                    return at[v];
            }
            return kAiNone;
        };
        // A time of the old map's clock, on this one's (0 and -1 are "not
        // set": kept as they are).
        auto clock = [&](std::int32_t &t)
        {
            if (t != 0 && t != -1)
                t = t - carried.now + now;
        };
        auto move = [&](fx *p)
        {
            for (int k = 0; k < 3; ++k)
                p[k] += shift[k];
        };
        for (const VisitorMind &one : carried.minds)
        {
            const int to = one.visitor >= 0 && one.visitor < kMaxVisitors ? at[one.visitor] : -1;
            AiMonster *place = to >= 0 ? aiOf(a, to) : nullptr;
            if (place == nullptr)
                continue;
            AiMonster m = one.mind;
            m.actor = static_cast<std::int16_t>(to);
            m.schedule = aiScheduleById(m.scheduleId);
            // What it was doing, begun again from here; what it was in the
            // middle of here (a script's, a clip's) is not.
            m.scheduleIndex = m.schedule != nullptr ? m.scheduleIndex : 0;
            m.taskStatus = kTaskStatusNew;
            if (m.scripted || m.state == kStateScript)
            {
                m.scripted = false;
                m.state = kStateNone;
                m.idealState = m.enemy != kAiNone ? kStateCombat : kStateAlert;
                m.schedule = nullptr;
                m.scheduleIndex = 0;
            }
            m.activity = kActReset;
            m.seqFinished = false;
            m.enemy = who(m.enemy);
            for (int k = 0; k < kAiOldEnemies; ++k)
            {
                m.oldEnemy[k] = who(m.oldEnemy[k]);
                move(m.oldEnemyAt[k]);
            }
            move(m.enemyLkp);
            move(m.lastPosition);
            move(m.moveGoal);
            move(m.vec1);
            m.seenCount = 0;
            m.audibleCount = 0;
            m.soundTypes = 0;
            m.moveAsked = m.movePlanned = m.moveNear = false;
            m.moveBudget = -1;
            m.round = AiMoveRound();
            m.leaf = 0;
            clock(m.moveWaitFinished);
            clock(m.lastYawMs);
            clock(m.eventCheckMs);
            clock(m.thinkMs);
            clock(m.waitFinished);
            clock(m.hungryTime);
            clock(m.lastEnemySightTime);
            clock(m.time1);
            clock(m.time2);
            clock(m.time3);
            clock(m.talk.useTime);
            clock(m.talk.stopTalk);
            clock(m.talk.lastSmelled);
            clock(m.talk.painTime);
            clock(m.talk.fearTime);
            clock(m.talk.healTime);
            // (A barnacle keeps how far down the world is beneath it in
            // time2: another map's, another way down.)
            if (a.states[to].kind == static_cast<std::uint8_t>(ActorKind::Barnacle))
                m.time2 = 0;
            m.squadLeader = who(m.squadLeader);
            for (std::int16_t &member : m.squadMember)
                member = who(member);
            m.other = who(m.other);
            m.targetEnt = who(m.targetEnt);
            m.talk.target = who(m.talk.target);
            *place = m;
            ActorState &actor = a.states[to];
            if (one.health > 0)
                actor.health = one.health;
            actor.ai = one.ai;
        }
    }
#else
    ;
#endif

    // What goes along across a level change, and into a save, of what the
    // maps share and of the visitors' minds: the game's core's (dll/hl/
    // Game.arm.cpp) own steps, here as parts (HlFullGuest.hpp) that a DS
    // guest leaves out.

    /// As the map is left: those of the map's own global entities that go
    /// by the Arrival's landmark (none of them among its visitors), and the
    /// visitors' minds.
    HL_FULL_PART void carryLeave(const LogicWorld &w, const ActorWorld &a, const EntityRecord *entities,
                                 std::uint32_t count, const Landmark *landmarks, std::uint32_t landmarkCount,
                                 const std::vector<GlobalEnt> &table, std::uint32_t map, Arrival &arrival,
                                 std::int16_t *from, std::vector<GlobalCarried> &carried, VisitorMinds &minds)
#if HL_FULL_HAS_BODY
    {
        globalsOffVisitors(w, entities, count, arrival, from);
        const Landmark *at = arrival.landmark != 0 ? findLandmark(landmarks, landmarkCount, arrival.landmark) : nullptr;
        globalsCarry(w, entities, count, table, map, at, carried);
        visitorMindsCarry(a, arrival, from, at, minds);
    }
#else
    ;
#endif

    /// ... and in the map arrived in (`landed`: applyArrival found the
    /// landmark; `at`: where each visitor is here): what they thought, given
    /// to those who came along, and what came along of what the maps share
    /// (only by a landmark: without one there is nowhere to put it).
    HL_FULL_PART void carryArrive(LogicWorld &w, ActorWorld &a, const EntityRecord *entities, std::uint32_t count,
                                  const Landmark *landmarks, std::uint32_t landmarkCount, std::uint32_t landmark,
                                  bool landed, const std::int16_t *at, std::vector<GlobalEnt> &table,
                                  std::uint32_t map, std::vector<GlobalCarried> &carried, VisitorMinds &minds)
#if HL_FULL_HAS_BODY
    {
        const Landmark *here = landed ? findLandmark(landmarks, landmarkCount, landmark) : nullptr;
        if (landed)
            visitorMindsArrive(a, minds, at, here);
        minds = VisitorMinds();
        globalsArrive(w, entities, count, table, map, here, landed ? carried : std::vector<GlobalCarried>());
        std::vector<GlobalCarried>().swap(carried);
    }
#else
    ;
#endif

    /// Each list in no more room than it needs (Game::settleVisited's).
    HL_FULL_PART void carryTighten(std::vector<GlobalEnt> &table, std::vector<GlobalCarried> &carried,
                                   VisitorMinds &minds)
#if HL_FULL_HAS_BODY
    {
        std::vector<GlobalEnt> fresh = table;
        table.swap(fresh);
        std::vector<GlobalCarried> going = carried;
        carried.swap(going);
        std::vector<VisitorMind> thinking = minds.minds;
        minds.minds.swap(thinking);
    }
#else
    ;
#endif

    /// The table of what the maps share, into a save ...
    HL_FULL_PART void globalsToSave(const std::vector<GlobalEnt> &table, SaveData &save)
#if HL_FULL_HAS_BODY
    {
        for (const GlobalEnt &entry : table)
        {
            save.entName.push_back(entry.name);
            save.entMap.push_back(entry.map);
            save.entState.push_back(entry.state);
        }
    }
#else
    ;
#endif

    /// ... and out of one.
    HL_FULL_PART void globalsFromSave(const SaveData &save, std::vector<GlobalEnt> &table)
#if HL_FULL_HAS_BODY
    {
        for (std::size_t i = 0; i < save.entName.size(); ++i)
        {
            GlobalEnt entry;
            entry.name = save.entName[i];
            entry.map = save.entMap[i];
            entry.state = save.entState[i] == kGlobalDead ? kGlobalDead : kGlobalOn;
            table.push_back(entry);
        }
    }
#else
    ;
#endif
} // namespace hldata
