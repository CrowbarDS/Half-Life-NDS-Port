#pragma once

// The expansions' map rules: game_counter, game_counter_set (maprules.cpp)
// and trigger_playerfreeze. Blue Shift and Opposing Force both have them, so
// both families send them here (HlShift.hpp, HlOpfor.hpp); each game's
// program has only its own family, so neither can lean on the other's.
//
// (Decay's maps have them too: HlDecay.hpp; and trigger_random with
// Half-Life's PlayStation 2 maps: HlPs2.hpp.)
//
// Included by those headers, at the end of HlMonsters.hpp.

#include "HlGameBuild.hpp"

#if HLDS_WITH(SHIFT) || HLDS_WITH(OPFOR) || HLDS_WITH(UNITS)

namespace hldata::maprules
{
    /// A game_counter at its limit: fires, and is done or starts again.
    inline void gameCounterReached(LogicWorld &w, PlayerState &player, int index, int depth)
    {
        const LogicRecord &record = w.records[index];
        LogicState &state = w.states[index];
        if (static_cast<std::int32_t>(record.extra[1]) + state.phase != static_cast<std::int32_t>(record.extra[0]))
            return;
        logicUseTargets(w, player, index, kUseToggle, depth);
        if (record.extra[2] & 1)
            state.dead = true;
        if (record.extra[2] & 2)
            state.phase = 0;
    }

    /// One name of its list, any as likely as another.
    inline void randomUse(LogicWorld &w, PlayerState &player, int index, int useType, int depth)
    {
        const LogicRecord &record = w.records[index];
        if (record.auxCount == 0)
            return;
        const std::uint32_t n = (hldata::detail::effectChance(w) & 0xFFFFu) * record.auxCount >> 16;
        logicFire(w, player, w.aux[record.firstAux + n].target, index, useType, depth);
    }

    /// Record `index` used, if it is one of the map's rules: true if it was.
    inline bool use(LogicWorld &w, PlayerState &player, int index, int useType, int depth)
    {
        const LogicRecord &record = w.records[index];
        LogicState &state = w.states[index];
        switch (static_cast<LogicKind>(record.kind))
        {
        case LogicKind::GameCounter:
            if (!logicMasterAllows(w, index))
                break;
            state.phase += useType == kUseOff ? -1 : (useType == kUseSet ? 0 : 1);
            gameCounterReached(w, player, index, depth);
            break;

        case LogicKind::GameCounterSet:
            if (!logicMasterAllows(w, index))
                break;
            // (Straight to the counts: a use carries no number here.)
            for (int i = 0; i < w.recordCount && record.target != 0; ++i)
            {
                if (w.records[i].name == logicTargetOf(w, index) &&
                    w.records[i].kind == static_cast<std::uint8_t>(LogicKind::GameCounter) && !w.states[i].dead)
                {
                    w.states[i].phase = static_cast<std::int32_t>(record.extra[0]) -
                                        static_cast<std::int32_t>(w.records[i].extra[1]);
                    gameCounterReached(w, player, i, depth + 1);
                }
            }
            if (record.extra[2] & 1)
                state.dead = true;
            break;

        case LogicKind::PlayerFreeze:
            // The player held or let go, the other way from now, whatever
            // the use: the game's looks only at whether the player is held
            // (a camera that takes the controls holds them too).
            logicSetFrozen(w, !logicFrozen(w));
            break;

        default:
            return false;
        }
        return true;
    }
} // namespace hldata::maprules

#endif
