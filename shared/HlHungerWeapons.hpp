#pragma once

// They Hunger's weapons in the player's hands (kWeaponFirstHunger on, and
// those that took Half-Life's places): a tick at a time, handed them by the
// core's weaponsTick in its game only. Their state is the weapon's own
// (WeaponState), in the fields set afresh whenever another weapon is taken in
// hand (weaponsTickBody's `minded`). Included by HlMonsters.hpp, in its
// game's program (and the host's) only.

namespace hldata::hunger
{
    namespace melee
    {
        // The shovel and the spanner (the game's CWeaponEinarShovel and
        // CWeaponEinarSpanner): the crowbar's blow and sounds, by their own
        // measures. Its state:
        //   loadMs    a swing that met nothing is tried again when this runs out
        //   swingMiss which of the hand's swings is next
        struct Measure
        {
            std::uint8_t whole;  ///< a blow after a second's rest
            std::uint8_t heels;  ///< ... and one on the heels of the last
            std::int16_t missMs; ///< after a swing at the air
            std::int16_t hitMs;  ///< after one that lands (none if it kills)
            const char *misses[2];
        };
        // (The crowbar's ten, times 1.2 and 0.6; times 0.8 and 0.4.)
        inline constexpr Measure kShovel = {kCrowbarBlow * 6 / 5, kCrowbarBlow * 3 / 5, 500, 250,
                                            {"attack1miss", "attack2"}};
        inline constexpr Measure kSpanner = {kCrowbarBlow * 4 / 5, kCrowbarBlow * 2 / 5, 400, 200,
                                             {"attack1", "attack2"}};

        inline void heard(LogicWorld &w, int met)
        {
            aiWeaponVolume(w, met == kMetFlesh || met == kMetKilled ? kCrowbarBodyHitVolume : kCrowbarWallHitVolume);
        }

        inline std::uint32_t tick(LogicWorld &w, PlayerState &player, WeaponState &state, const fx *eye,
                                  const fx *forward, bool attack, int ms)
        {
            const bool shovel = player.inv.current == kWeaponShovel;
            const Measure &m = shovel ? kShovel : kSpanner;
            std::uint32_t did = 0;
            auto chance = [&]() -> std::uint32_t
            {
                state.seed = state.seed * 1664525u + 1013904223u;
                return state.seed >> 8;
            };
            // A blow that landed: one of the shovel's three swings that land,
            // the spanner's two in turn; and the pause, unless it killed
            // (which in the game ends the matter there).
            auto landed = [&](int met)
            {
                static const char *const kShovelHits[] = {"attack1", "attack2hit", "attack3hit"};
                state.anim = shovel ? kShovelHits[chance() % 3] : m.misses[state.swingMiss++ % 2];
                state.loadMs = 0;
                if (met != kMetKilled)
                    state.cooldownMs = m.hitMs;
                heard(w, met);
                did |= kWeaponHit;
            };
            // A swing that met nothing, a tenth of a second on, without a
            // sound: it may land then.
            if (state.loadMs > 0 && (state.loadMs -= ms) <= 0)
            {
                const int met = hldata::detail::crowbarBlow(w, player, state, eye, forward, state.blow);
                if (met != kMetNothing)
                    landed(met);
            }
            if (attack && state.cooldownMs <= 0)
            {
                state.blow = state.readyMs >= 1000 ? m.whole : m.heels;
                state.readyMs = 0;
                state.idleMs = 10000 + static_cast<int>(chance() % 5000);
                did |= kWeaponFired;
                const int met = hldata::detail::crowbarBlow(w, player, state, eye, forward, state.blow);
                if (met != kMetNothing)
                {
                    landed(met);
                    return did;
                }
                // At the air: the hand's two swings in turn (one time in four
                // the other way round), and the crowbar's swish.
                if (chance() % 4 == 0)
                    ++state.swingMiss;
                state.anim = m.misses[state.swingMiss++ % 2];
                if (w.heard != nullptr)
                    w.heard->add(CommonSound::CrowbarMiss, nullptr, 127, 0, 94 + static_cast<int>(chance() % 16));
                state.cooldownMs = m.missMs;
                state.loadMs = 100;
                return did;
            }
            // Nothing doing: the shovel's three idles (the first most often
            // but one), the spanner's one now and then.
            if (state.cooldownMs <= 0 && (state.idleMs -= ms) <= 0)
            {
                if (shovel)
                {
                    const std::uint32_t r = chance() % 10;
                    state.anim = r == 9 ? "idle2" : (r >= 5 ? "idle1" : "idle3");
                    state.idleMs = r >= 5 && r < 9 ? 2800 : 5400;
                }
                else
                {
                    state.anim = "idle";
                    state.idleMs = 5000 + static_cast<int>(chance() % 5000);
                }
            }
            return did;
        }
    } // namespace melee

    /// Whether weapon `weapon` in hand is one of They Hunger's own here.
    inline bool weaponOwns(int weapon) { return weapon == kWeaponShovel || weapon == kWeaponSpanner; }

    /// One of them in hand, a tick: what weaponsTick says it did (kWeapon*).
    inline std::uint32_t weaponTick(LogicWorld &w, PlayerState &player, WeaponState &state, const fx *eye,
                                    const fx *forward, const fx *, const fx *, bool attack, bool, bool, int ms)
    {
        switch (player.inv.current)
        {
        case kWeaponShovel:
        case kWeaponSpanner:
            return melee::tick(w, player, state, eye, forward, attack, ms);
        default:
            return 0;
        }
    }
} // namespace hldata::hunger
