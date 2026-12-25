#pragma once

// The sprite trains of Opposing Force's maps and of Decay's, used and ticked
// by each game's own code (HlOpfor.hpp, HlDecay.hpp).

#include "HlEffects.hpp"
#include "HlLogic.hpp"

#if HLDS_WITH(OPFOR) || HLDS_WITH(DECAY)
namespace hldata::detail
{
    // env_spritetrain (LogicKind::SpriteTrain): a sprite taken from path
    // corner to corner as a func_train is (the game's CSpriteTrain), but
    // with no brush to move -- where it is, its state: `base`, and
    // `phase` of `travel` from it (spriteTrainAt). `bits`: the corner it
    // is at, or (kTrainHeadingTo) on its way to; `hurt`: put on its
    // route; `timer`: its wait at a corner, its own to count.
    inline constexpr std::uint32_t kTrainHeadingTo = 0x10000;

    inline void spriteTrainArrive(LogicWorld &w, PlayerState &player, int index, std::uint16_t corner);

    /// Off to the corner after the one it is at: from where it is, at the
    /// speed the corner it leaves gives (if any) -- or put on it at once
    /// if that one says so (SF_CORNER_TELEPORT).
    inline void spriteTrainNext(LogicWorld &w, PlayerState &player, int index)
    {
        LogicState &state = w.states[index];
        const auto at = static_cast<std::uint16_t>(state.bits);
        if (at == kNoCorner || at >= w.cornerCount || w.corners[at].next == kNoCorner)
        {
            state.running = false; // the end of the line
            return;
        }
        const PathCorner &here = w.corners[at];
        if (here.speed != 0)
            state.speed = here.speed;
        fx now[3];
        spriteTrainAt(state, now);
        const PathCorner &to = w.corners[here.next];
        for (int a = 0; a < 3; ++a)
        {
            state.base[a] = (to.flags & kCornerTeleport) ? to.pos[a] : now[a];
            state.travel[a] = (to.flags & kCornerTeleport) ? 0 : to.pos[a] - now[a];
        }
        state.phase = 0;
        state.timer = -1;
        if (to.flags & kCornerTeleport)
        {
            spriteTrainArrive(w, player, index, here.next);
            return;
        }
        state.bits = here.next | kTrainHeadingTo;
        state.move = MoveState::GoingUp;
    }

    /// At a corner: what it fires, then its wait (or, one that says so,
    /// to be used again) before the next.
    inline void spriteTrainArrive(LogicWorld &w, PlayerState &player, int index, std::uint16_t corner)
    {
        LogicState &state = w.states[index];
        const PathCorner &here = w.corners[corner];
        state.bits = corner;
        for (int a = 0; a < 3; ++a)
        {
            state.base[a] = here.pos[a];
            state.travel[a] = 0;
        }
        state.phase = 0;
        state.move = MoveState::AtBottom;
        logicFire(w, player, here.fireTarget, index, kUseToggle, 0);
        if (here.flags & kCornerWaitForUse)
        {
            state.running = false;
            state.timer = -1;
            return;
        }
        state.timer = here.waitMs > 0 ? here.waitMs : 0;
    }

    /// Each frame: put on its first corner the first time (and, with no
    /// name to be used by, set off); on its way, along it at its speed;
    /// at a corner, its wait.
    inline void spriteTrainTick(LogicWorld &w, PlayerState &player, int index, int ms)
    {
        const LogicRecord &record = w.records[index];
        LogicState &state = w.states[index];
        if (state.hurt == 0)
        {
            state.hurt = 1;
            state.speed = record.speed;
            state.bits = kNoCorner;
            if (record.firstAux < w.cornerCount)
                spriteTrainArrive(w, player, index, record.firstAux);
            state.timer = -1;
            state.running = (record.flags & kLogicStartOpen) != 0;
            if (state.running)
                spriteTrainNext(w, player, index);
            return;
        }
        if (!state.running)
            return;
        if (state.move == MoveState::GoingUp)
        {
            const fx distance = fxLength(state.travel);
            std::int32_t step = kFractionOne;
            if (distance > 0 && state.speed > 0)
            {
                const std::int64_t travelMs = (static_cast<std::int64_t>(distance) * 1000) / state.speed;
                if (travelMs > ms)
                    step = static_cast<std::int32_t>((static_cast<std::int64_t>(ms) << kFractionShift) / travelMs);
            }
            std::int32_t phase = state.phase + step;
            if (phase > kFractionOne || phase < state.phase)
                phase = kFractionOne;
            state.phase = phase;
            if (phase == kFractionOne)
                spriteTrainArrive(w, player, index, static_cast<std::uint16_t>(state.bits));
            return;
        }
        if (state.timer >= 0 && (state.timer -= ms) <= 0)
        {
            state.timer = -1;
            spriteTrainNext(w, player, index);
        }
    }

    /// Used: stopped, it sets off (on to where it was going); going, it
    /// stops where it is -- the game's SF_TRAIN_WAIT_RETRIGGER.
    inline void spriteTrainUse(LogicWorld &w, PlayerState &player, int index)
    {
        LogicState &state = w.states[index];
        if (state.hurt == 0)
            spriteTrainTick(w, player, index, 0);
        if (state.running)
        {
            state.running = false;
            return;
        }
        state.running = true;
        if (state.bits & kTrainHeadingTo)
        {
            // (Stopped on its way: on to the same corner, from here.)
            fx now[3];
            spriteTrainAt(state, now);
            const PathCorner &to = w.corners[static_cast<std::uint16_t>(state.bits)];
            for (int a = 0; a < 3; ++a)
            {
                state.base[a] = now[a];
                state.travel[a] = to.pos[a] - now[a];
            }
            state.phase = 0;
            state.move = MoveState::GoingUp;
            return;
        }
        spriteTrainNext(w, player, index);
    }
} // namespace hldata::detail
#endif
