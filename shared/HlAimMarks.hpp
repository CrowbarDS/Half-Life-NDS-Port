#pragma once

// Two of the PlayStation 2 version's aids to someone playing with buttons:
// brackets round what USE would take, and Lock-On, which holds the view on
// an enemy while its button is held.
//
// Which thing the brackets are round is asked of the very functions a press
// of USE goes by, in the same order, so that they never say otherwise.
//
// Whoever draws or plays includes this, after HlMonsters.hpp. std-only and
// inline: the host tests run it.

#include "HlMonsters.hpp"

namespace hldata
{
    /// What the brackets are round: a record of the map's, or someone.
    struct UseMark
    {
        std::int16_t record = -1;
        std::int16_t person = -1;
        constexpr bool any() const { return record >= 0 || person >= 0; }
    };

    /// What a press of USE would take now, by someone looking along
    /// `forward` (Q12, unit); nothing for who has a train's controls or a
    /// gun's, which USE lets go of wherever they look.
    HL_SMALL inline UseMark useMark(LogicWorld &w, const PlayerState &player, const fx *forward)
    {
        UseMark mark;
        if (player.health <= 0 || trainDriven(w) >= 0 || tankManned(w) >= 0)
            return mark;
        int gun = -1;
        int found = trainToUse(w, player);
        if (found < 0)
            found = tankToUse(w, player, forward, gun);
        if (found < 0)
        {
            const fx eye[3] = {player.origin[0], player.origin[1], player.origin[2] + player.viewHeight};
            found = logicFindUsable(w, eye, forward);
            // (Someone comes before a box to pull, not before the rest.)
            if (found < 0 || w.records[found].kind == static_cast<std::uint8_t>(LogicKind::Pushable))
            {
                const int person = personInView(w, player, eye, forward);
                // (A zombie cop is one of the people, and takes no orders.)
                if (person >= 0 && !zombieCop(w.actors->states[person]))
                {
                    mark.person = static_cast<std::int16_t>(person);
                    return mark;
                }
            }
        }
        mark.record = static_cast<std::int16_t>(found);
        return mark;
    }

    /// The box `mark` is round, where it is now. False: gone, or the
    /// controls of a train that are all of it, with no place to mark.
    HL_SMALL inline bool useMarkBox(const LogicWorld &w, const UseMark &mark, fx *mins, fx *maxs)
    {
        if (mark.person >= 0)
        {
            if (w.actors == nullptr || mark.person >= w.actors->count)
                return false;
            const ActorState &actor = w.actors->states[mark.person];
            if (!actor.active || actor.ai >= kAiDying)
                return false;
            targetBox(actor, mins, maxs);
            return true;
        }
        if (mark.record < 0 || mark.record >= w.recordCount || w.states[mark.record].dead)
            return false;
        const LogicRecord &record = w.records[mark.record];
        const auto kind = static_cast<LogicKind>(record.kind);
        if (kind != LogicKind::TrackTrain && kind != LogicKind::TankControls)
        {
            if (!detail::usableBox(w, record, mins, maxs))
                return false;
            // (A charger that is a model is 48 tall, from its place up: its
            // box is round its foot.)
            if (record.brush == kNoBrush && (kind == LogicKind::HealthCharger || kind == LogicKind::SuitCharger))
            {
                mins[2] += fxFromInt(17);
                maxs[2] += fxFromInt(32);
            }
            return true;
        }
        for (int a = 0; a < 3; ++a)
        {
            mins[a] = fxFromInt(record.mins[a]);
            maxs[a] = fxFromInt(record.maxs[a]);
        }
        if (maxs[2] <= mins[2])
            return false;
        if (kind == LogicKind::TankControls)
            return true;
        // (A train's controls are kept where they were built: gone with it.
        // The box is put where its middle is, and not turned.)
        const MoverHull &hull = w.movers[record.brush];
        const Brush &built = w.brushes[record.brush];
        fx half[3], to[3];
        for (int a = 0; a < 3; ++a)
        {
            half[a] = (maxs[a] - mins[a]) / 2;
            to[a] = (mins[a] + maxs[a]) / 2 - built.origin[a];
        }
        for (int a = 0; a < 3; ++a)
        {
            const fx at = hull.origin[a] + static_cast<fx>((static_cast<std::int64_t>(hull.axes[a * 3]) * to[0] +
                                                            static_cast<std::int64_t>(hull.axes[a * 3 + 1]) * to[1] +
                                                            static_cast<std::int64_t>(hull.axes[a * 3 + 2]) * to[2]) >>
                                                           30);
            mins[a] = at - half[a];
            maxs[a] = at + half[a];
        }
        return true;
    }

#ifndef HLDS_CHILD
    // ------------------------------------------------------------- Lock-On

    /// How far from the middle of the view one is still taken (the sine of
    /// 40 degrees, Q12): nearly the width of the picture, so that whoever
    /// is plainly seen can be. The one nearest the middle comes first.
    inline constexpr fx kLockCone = 2633;
    /// How long someone it holds on to may be out of sight, and how often
    /// that is asked, in milliseconds.
    inline constexpr int kLockHiddenMs = 500, kLockLookMs = 100;

    struct LockOn
    {
        std::int16_t target = -1;
        std::int16_t hiddenMs = 0;
        std::int16_t lookMs = 0;
        bool over = false; ///< they are dead or gone: nobody else until its button is pressed again
    };

    /// A frame of it, for someone at `eye` who looks along `yaw` and `pitch`:
    /// those are turned to whoever it holds on to. `may`: the setting, and
    /// a view that is the player's own; `held`: its button.
    inline void lockTick(LogicWorld &w, const PlayerState &player, LockOn &lock, bool may, bool held, const fx *eye,
                         const fx *forward, const fx *right, const fx *up, std::uint16_t &yaw, std::int16_t &pitch, int ms)
    {
        if (!may || !held || player.health <= 0 || w.actors == nullptr || w.world == nullptr)
        {
            lock = LockOn();
            w.lockedOn.value = may ? kLockNone : kLockOff;
            return;
        }
        w.lockedOn.value = kLockNone;
        if (lock.over)
            return;
        lock.lookMs = static_cast<std::int16_t>(lock.lookMs - ms);
        const bool look = lock.lookMs <= 0;
        if (look)
            lock.lookMs = kLockLookMs;
        if (lock.target < 0)
        {
            fx way[3];
            if (look)
                lock.target = static_cast<std::int16_t>(detail::aimNearest(w, eye, forward, right, up, kLockCone, way, true));
            if (lock.target < 0)
                return;
            lock.hiddenMs = 0;
        }
        const ActorState &actor = w.actors->states[lock.target];
        fx mins[3], maxs[3], to[3], middle[3];
        if (actor.active && actor.ai < kAiDying)
        {
            targetBox(actor, mins, maxs);
            for (int a = 0; a < 3; ++a)
            {
                middle[a] = (mins[a] + maxs[a]) / 2;
                to[a] = middle[a] - eye[a];
            }
            if (look)
                lock.hiddenMs = traceShot(*w.world, eye, middle).fraction < kFractionOne
                                    ? static_cast<std::int16_t>(lock.hiddenMs + kLockLookMs)
                                    : std::int16_t(0);
        }
        else
        {
            lock.hiddenMs = kLockHiddenMs;
        }
        if (lock.hiddenMs >= kLockHiddenMs)
        {
            lock.target = -1;
            lock.over = true;
            return;
        }
        w.lockedOn.value = static_cast<std::int16_t>(lock.target + kLockFirst);
        // Turned a share of what is left each frame, quick at first and
        // slower as it comes near, a turn a second at the most.
        std::int32_t toYaw, toPitch;
        detail::autoaimAngles(to, toYaw, toPitch);
        const auto turned = [ms](std::int32_t left)
        {
            const std::int32_t most = 65 * ms;
            std::int32_t step = left * (ms < 80 ? ms : 80) / 80;
            step = step == 0 ? left : step;
            return step > most ? most : (step < -most ? -most : step);
        };
        yaw = static_cast<std::uint16_t>(yaw + turned(static_cast<std::int16_t>(toYaw - yaw)));
        pitch = static_cast<std::int16_t>(pitch + turned(toPitch - pitch));
    }
#endif
} // namespace hldata
