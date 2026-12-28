#pragma once

// What Half-Life's PlayStation 2 maps have and the PC's have not (the family
// kFamilyPs2: dll/family/, loaded with those maps and with nothing else): the
// wall units that are models (HlUnits.hpp), the balls of light its monsters
// come out of (HlWarpBall.hpp), and a trigger_random. The core reaches it by
// the hooks it sets as it comes (expansionHooks, HlLogic.hpp), and has none of
// its code: a card made from the PC's game pays nothing for it.
//
// Half-Life's program only. Decay's has the same in its core (HlDecay.hpp),
// and the host's suites play these there.
//
// Included at the end of HlMonsters.hpp.

#include "HlMapRules.hpp"
#include "HlUnits.hpp"
#include "HlWarpBall.hpp"

namespace hldata::ps2
{
    namespace detail
    {
        inline void use(LogicWorld &w, PlayerState &player, int index, int caller, int useType, int depth)
        {
            switch (static_cast<LogicKind>(w.records[index].kind))
            {
            case LogicKind::EyeScanner: units::eyeUse(w, player, index, caller, depth); break;
            case LogicKind::HitCounter: units::hitsForgotten(w, index); break;
            case LogicKind::TriggerRandom: maprules::randomUse(w, player, index, useType, depth); break;
            case LogicKind::WarpBall:
                // (As in Decay: what it fires goes though the last one plays.)
                warpball::use(w, player, index);
                logicUseTargets(w, player, index, kUseToggle, depth);
                break;
            default: break;
            }
        }

        inline void tick(LogicWorld &w, PlayerState &player, int index, int ms)
        {
            if (w.records[index].kind == static_cast<std::uint8_t>(LogicKind::WarpBall))
            {
                warpball::tick(w, player, index, ms);
                return;
            }
            if (w.records[index].kind == static_cast<std::uint8_t>(LogicKind::HitCounter))
            {
                units::hitsTick(w, player, index);
                return;
            }
            if (w.records[index].kind != static_cast<std::uint8_t>(LogicKind::EyeScanner))
                return;
            units::eyeTick(w, player, index, ms);
            units::eyeShow(w, index);
        }
    } // namespace detail

    /// The family's hooks set (or, gone, cleared).
    inline void familyRegister(bool on)
    {
        expansionHooks.ps2Use = on ? &detail::use : nullptr;
        expansionHooks.ps2Tick = on ? &detail::tick : nullptr;
        expansionHooks.chargerShow = on ? &units::chargerShow : nullptr;
        expansionHooks.beamCarried = on ? &units::beamCarried : nullptr;
    }
} // namespace hldata::ps2
