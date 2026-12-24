#pragma once

// Blue Shift's own (the family kFamilyShift: dll/family/, loaded with each
// Blue Shift map and with nothing else). What of it the core reaches is the
// hooks it sets as it comes (expansionHooks, HlLogic.hpp); the core names
// none of its code, and none of it is in the program.
//
// Its armour (item_armorvest, item_helmet) and its batteries' 20; its map
// rules (game_counter, game_counter_set, trigger_playerfreeze: HlMapRules.hpp,
// which Opposing Force's family uses too); its warp balls (env_warpball); its monster_generic that turns its
// head to whom it talks to (spawnflag 8). Rosenberg, a scientist of its own, is the core's:
// a bit of his (kPersonRosenberg) where the scientists' code asks.
//
// Included at the end of HlMonsters.hpp.

#include "HlGame.hpp"
#include "HlMapRules.hpp"
#include "HlWarpBall.hpp"

namespace hldata::shift
{
    namespace detail
    {
        /// What it has of items: true if `item` is one (then `took`, whether
        /// it was taken). Armour is the suit's: without one, it is left lying.
        inline bool itemTake(PlayerState &player, std::uint8_t item, std::uint32_t &, const SkillData &, bool &took)
        {
            int amount;
            switch (static_cast<ItemKind>(item))
            {
            case ItemKind::ArmorVest: amount = 60; break;
            case ItemKind::Helmet: amount = 40; break;
            // (Its skill.cfg's one difference from Half-Life's: 20 at every
            // level. Only in a Blue Shift game: a build with every family
            // linked in -- the host's -- has this in Half-Life's too.)
            case ItemKind::Battery:
                if (activeGame != kGameBlueShift)
                    return false;
                amount = 20;
                break;
            default: return false;
            }
            Inventory &inv = player.inv;
            took = (inv.have & kHaveSuit) != 0 && inv.armor < 100;
            if (took)
                inv.armor = static_cast<std::int16_t>(inv.armor + amount > 100 ? 100 : inv.armor + amount);
            return true;
        }

        /// Its logic kinds used: a warp ball plays, unless it is playing,
        /// and fires its target; the map's rules (HlMapRules.hpp).
        inline void logicUseHook(LogicWorld &w, PlayerState &player, int index, int useType, int depth)
        {
            if (w.records[index].kind != static_cast<std::uint8_t>(LogicKind::WarpBall))
            {
                maprules::use(w, player, index, useType, depth);
                return;
            }
            if (w.states[index].running)
                return;
            warpball::use(w, player, index);
            logicUseTargets(w, player, index, kUseToggle, depth);
        }

        /// Blue Shift's (kActorHeadTurns): while it says a scripted line,
        /// its head to whom it says it to; then back (MonsterThink).
        inline void genericRunAI(AiCtx &c)
        {
            if (!(c.me.flags & kActorHeadTurns))
                return;
            c.m.capability |= kCapTurnHead;
            if (c.m.talk.target == kAiNone)
                return;
            if (c.ai.now > c.m.talk.stopTalk)
            {
                talk::headReset(c);
                c.m.talk.target = kAiNone;
            }
            else
            {
                talk::headTurnTo(c, c.m.talk.target);
            }
        }
    } // namespace detail

    /// The family's hooks set (or, gone, cleared).
    inline void familyRegister(bool on)
    {
        expansionHooks.itemTake = on ? &detail::itemTake : nullptr;
        expansionHooks.logicUse = on ? &detail::logicUseHook : nullptr;
        expansionHooks.logicTick = on ? &warpball::tick : nullptr;
        expansionHooks.genericRunAI = on ? &detail::genericRunAI : nullptr;
    }
} // namespace hldata::shift
