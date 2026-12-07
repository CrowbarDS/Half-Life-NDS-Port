#pragma once

// Those who come along across a level change, and what they think: taken
// as the old map is left, given to each who found a place in the new one
// (HlVisitorMinds.hpp says how). Here, beside the minds' save
// (HlSaveState.hpp, HlAiSave.hpp), for a schedule goes by its id.
//
// std-only and inline: the host tests run it.

#include "HlSaveState.hpp"
#include "HlVisitorMinds.hpp"

namespace hldata
{
    /// Taken as the map is left: of each of `arrival`'s visitors that has a
    /// mind (`from`: makeArrival's, which actor each is).
    inline void visitorMindsCarry(const ActorWorld &a, const Arrival &arrival, const std::int16_t *from,
                                  const Landmark *landmark, VisitorMinds &out)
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

    /// Given to those who found a place in the map just arrived in (`at`:
    /// where each of the Arrival's visitors is here, -1 not; applyArrival's),
    /// by the landmark `landmark`. Instead of what applyArrival gave them of
    /// the Arrival's.
    inline void visitorMindsArrive(ActorWorld &a, const VisitorMinds &carried, const std::int16_t *at,
                                   const Landmark *landmark)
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
} // namespace hldata
