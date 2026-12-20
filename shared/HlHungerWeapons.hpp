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

    namespace guns
    {
        // What its guns share: a round each pull (or each tick the trigger is
        // held, as soon as the gun is ready again), spread by its own cone,
        // a clip that a reload fills from what is carried. Their state:
        //   loading 2, loadMs    a reload under way, until its rounds go in
        //   loading 10 + n, pumpMs  the AP9's burst: n rounds still to come,
        //                        the next when this runs out

        inline void say(LogicWorld &w, CommonSound sound, int pitch, int volume = 127)
        {
            if (w.heard != nullptr)
                w.heard->add(sound, nullptr, volume, 0, pitch);
        }

        /// One round from the clip, at `damage`, within `cone` (4096ths: the
        /// game's spread, x 4096) of where it aims -- autoaimed in `aim`
        /// (its sine, Q12; 0 not at all). Heard by monsters as far as
        /// `volume` says. (`flash`: the muzzle's, and the noise; a gun with
        /// more than one bullet a shot shows them once.)
        inline bool shoot(LogicWorld &w, PlayerState &player, WeaponState &state, const fx *eye, const fx *forward,
                          const fx *right, const fx *up, int cone, fx aim, int damage, std::uint32_t r1,
                          std::uint32_t r2, int volume = kNormalGunVolume, bool flash = true)
        {
            if (flash && w.actors != nullptr)
            {
                for (int i = 0; i < 3; ++i)
                    w.actors->noise[i] = eye[i];
                w.actors->noiseMs = 400;
                fx at[3];
                for (int i = 0; i < 3; ++i)
                    at[i] = eye[i] + forward[i] * 30 + right[i] * 6 - up[i] * 5;
                effectAdd(*w.actors, kEffectMuzzle, at, nullptr, 0, 50);
            }
            fx aimed[3] = {forward[0], forward[1], forward[2]};
            if (aim != 0)
                autoaim(w, player, eye, forward, right, up, aim, aimed);
            // (The game's spread: two draws of half either way, summed.)
            const int x = (static_cast<int>(r1 & 0xFFFF) - 32768 + static_cast<int>(r1 >> 16) - 32768) * cone >> 16;
            const int y = (static_cast<int>(r2 & 0xFFFF) - 32768 + static_cast<int>(r2 >> 16) - 32768) * cone >> 16;
            fx dir[3];
            for (int i = 0; i < 3; ++i)
                dir[i] = aimed[i] + ((right[i] * x + up[i] * y) >> kFxShift);
            aiWeaponVolume(w, volume);
            state.idleMs = 10000 + static_cast<int>((r1 ^ r2) % 5000);
            return fireLine(w, player, eye, dir, 8192, damage, true, true, nullptr, -1, nullptr, kDmgGeneric, false,
                            true);
        }

        /// The AP9 (the game's CWeaponEinarAP9): 40 rounds, as fast as an
        /// eighth of a second while the trigger is held, the MP5's rounds,
        /// aimed; the other trigger a burst of three, closer, not aimed, and
        /// then six tenths of a second. A reload takes 1.8 seconds to fill
        /// it, 2.9 before it fires again.
        inline std::uint32_t ap9(LogicWorld &w, PlayerState &player, WeaponState &state, const fx *eye,
                                 const fx *forward, const fx *right, const fx *up, bool attack, bool second,
                                 bool reload, int ms)
        {
            Arsenal &ars = *player.arsenal;
            std::int16_t &clip = ars.of[kThAp9Clip];
            std::int16_t &spare = ars.of[kThAp9];
            const int holds = kArsenalThMost[kThAp9Clip];
            std::uint32_t did = 0;
            auto chance = [&]() -> std::uint32_t
            {
                state.seed = state.seed * 1664525u + 1013904223u;
                return state.seed;
            };
            if (!attack && !second)
                state.clicked = false;
            if (state.loading == 2)
            {
                if ((state.loadMs -= ms) > 0)
                    return did;
                const int take = holds - clip < spare ? holds - clip : spare;
                clip = static_cast<std::int16_t>(clip + take);
                spare = static_cast<std::int16_t>(spare - take);
                state.loading = 0;
            }
            // One round: `burst` one of the three.
            auto fire = [&](bool burst) -> std::uint32_t
            {
                if (clip <= 0)
                {
                    if (!state.clicked)
                        say(w, CommonSound::Click, 100);
                    state.clicked = true;
                    state.cooldownMs = 200;
                    return 0;
                }
                --clip;
                const std::uint32_t r1 = chance(), r2 = chance();
                say(w, CommonSound::Ap9Fire, 94 + static_cast<int>((r1 >> 12) % 16));
                const bool hit = shoot(w, player, state, eye, forward, right, up, burst ? 143 : 287,
                                       burst ? 0 : 711, skillOf(w).plr9mmARBullet, r1, r2);
                static const char *const kShots[] = {"shoot1", "shoot2", "shoot3"};
                state.anim = kShots[(r2 >> 12) % 3];
                state.cooldownMs = burst ? 600 : 125;
                state.shells = 1;
                return kWeaponFired | kWeaponShell | (burst ? kWeaponSecondary : 0u) | (hit ? kWeaponHit : 0u);
            };
            // The rest of a burst, each round a moment after the last, the
            // triggers let go. (The game's comes in its idle, which a
            // trigger held keeps from it.)
            if (state.loading > 10 && !attack && !second && (state.pumpMs -= ms) <= 0)
            {
                --state.loading;
                state.pumpMs = 40;
                did |= fire(true);
                if (state.loading == 10)
                    state.loading = 0;
                return did;
            }
            auto startReload = [&]() -> bool
            {
                if (clip >= holds || spare <= 0 || state.cooldownMs > 0 || state.loading != 0)
                    return false;
                state.anim = "reload";
                state.loading = 2;
                state.loadMs = 1800;
                state.cooldownMs = 2900;
                state.idleMs = 10000 + static_cast<int>(chance() % 5000);
                return true;
            };
            if (reload && startReload())
                return did | kWeaponReload;
            if (second && state.cooldownMs <= 0 && state.loading == 0)
            {
                state.loading = 12;
                state.pumpMs = 40;
                return did | fire(true);
            }
            if (attack && state.cooldownMs <= 0 && state.loading == 0)
                return did | fire(false);
            // Empty, and the triggers let go: it reloads by itself.
            if (!attack && !second && clip == 0 && startReload())
                return did | kWeaponReload;
            if (!attack && !second && state.cooldownMs <= 0 && clip != 0 && (state.idleMs -= ms) <= 0)
            {
                state.anim = "idle1";
                state.idleMs = 20000;
            }
            return did;
        }

        /// The Taurus (the game's CWeaponEinarTaurus): ten of its own rounds,
        /// a quarter of a second apart, the pistol's, close and not aimed.
        /// Its last shows the slide back. A reload is two seconds.
        inline std::uint32_t taurus(LogicWorld &w, PlayerState &player, WeaponState &state, const fx *eye,
                                    const fx *forward, const fx *right, const fx *up, bool attack, bool reload,
                                    int ms)
        {
            Arsenal &ars = *player.arsenal;
            std::int16_t &clip = ars.of[kThTaurusClip];
            std::int16_t &spare = ars.of[kThTaurus];
            const int holds = kArsenalThMost[kThTaurusClip];
            std::uint32_t did = 0;
            auto chance = [&]() -> std::uint32_t
            {
                state.seed = state.seed * 1664525u + 1013904223u;
                return state.seed;
            };
            if (!attack)
                state.clicked = false;
            if (state.loading == 2)
            {
                if ((state.loadMs -= ms) > 0)
                    return did;
                const int take = holds - clip < spare ? holds - clip : spare;
                clip = static_cast<std::int16_t>(clip + take);
                spare = static_cast<std::int16_t>(spare - take);
                state.loading = 0;
            }
            auto startReload = [&]() -> bool
            {
                if (clip >= holds || spare <= 0 || state.cooldownMs > 0)
                    return false;
                state.anim = "reload2";
                state.loading = 2;
                state.loadMs = 2000;
                state.cooldownMs = 2000;
                state.idleMs = 5000 + static_cast<int>(chance() % 5000);
                return true;
            };
            if (reload && startReload())
                return did | kWeaponReload;
            if (attack && state.cooldownMs <= 0)
            {
                if (clip <= 0)
                {
                    if (!state.clicked)
                        say(w, CommonSound::Click, 100);
                    state.clicked = true;
                    state.cooldownMs = 200;
                    return did;
                }
                --clip;
                const std::uint32_t r1 = chance(), r2 = chance();
                say(w, CommonSound::TaurusFire, 98 + static_cast<int>((r1 >> 12) % 4),
                    117 + static_cast<int>((r2 >> 12) % 11));
                const bool hit =
                    shoot(w, player, state, eye, forward, right, up, 164, 0, skillOf(w).plr9mmBullet, r1, r2);
                static const char *const kShots[] = {"shoot", "shoot2", "shoot3"};
                state.anim = clip == 0 ? "shoot_empty" : kShots[(r2 >> 12) % 3];
                state.cooldownMs = 250;
                state.idleMs = 5000 + static_cast<int>(chance() % 5000);
                return did | kWeaponFired | (hit ? kWeaponHit : 0u);
            }
            if (!attack && clip == 0 && startReload())
                return did | kWeaponReload;
            // Nothing doing: one of its three idles, the second most often.
            if (!attack && state.cooldownMs <= 0 && clip != 0 && (state.idleMs -= ms) <= 0)
            {
                const std::uint32_t r = (chance() >> 12) % 10;
                state.anim = r < 3 ? "idle3" : (r < 6 ? "idle1" : "idle2");
                state.idleMs = 15000;
            }
            return did;
        }

        /// The two rifles (the game's CWeaponEinarSniper, the HK G36, and
        /// CWeaponEinarTFCSniper, `tfc`): five of the rifle rounds both take,
        /// the .357's, not aimed; nine a second from the hip, wide, or three
        /// quarters of a second apart through the sight, close. The other
        /// trigger puts the sight up -- the picture narrowed and green
        /// (Game, ScreenFade) -- or down. A reload takes the sight down: the
        /// G36's fills it in 3.3 s; the other's is lowered, filled in half
        /// a second, worked once the triggers are let go, and raised, two
        /// seconds before it fires. Its state:
        ///   Arsenal::zoomed    the sight is up (as the crossbow's)
        ///   loading 2, loadMs  a reload, until the rounds are in
        ///   loading 3          ... the TFC's, waiting to be worked: the
        ///                      triggers let go
        ///   loading 4, loadMs  ... and then raised when this runs out
        inline std::uint32_t rifle(LogicWorld &w, PlayerState &player, WeaponState &state, const fx *eye,
                                   const fx *forward, const fx *right, const fx *up, bool attack, bool second,
                                   bool reload, int ms, bool tfc)
        {
            Arsenal &ars = *player.arsenal;
            std::int16_t &clip = ars.of[tfc ? kThEinar1Clip : kThHkg36Clip];
            std::int16_t &spare = ars.of[kThRifle];
            const int holds = kArsenalThMost[kThHkg36Clip];
            std::uint32_t did = 0;
            auto chance = [&]() -> std::uint32_t
            {
                state.seed = state.seed * 1664525u + 1013904223u;
                return state.seed;
            };
            if (!attack)
                state.clicked = false;
            if (state.loading == 2)
            {
                if ((state.loadMs -= ms) > 0)
                    return did;
                const int take = holds - clip < spare ? holds - clip : spare;
                clip = static_cast<std::int16_t>(clip + take);
                spare = static_cast<std::int16_t>(spare - take);
                state.loading = tfc ? 3 : 0;
            }
            // (The TFC's: worked, then raised, each with the triggers let go.)
            if (!attack && !second)
            {
                if (state.loading == 3)
                {
                    const std::uint32_t r = chance();
                    say(w, CommonSound::ShotgunReload3, 93 + static_cast<int>((r >> 12) % 32),
                        102 + static_cast<int>((r >> 20) % 13));
                    state.loading = 4;
                    state.loadMs = 1000;
                }
                else if (state.loading == 4 && (state.loadMs -= ms) <= 0)
                {
                    state.anim = "autodraw";
                    state.loading = 0;
                }
            }
            auto startReload = [&]() -> bool
            {
                if (clip >= holds || spare <= 0 || state.cooldownMs > 0 || state.loading != 0)
                    return false;
                ars.zoomed = 0;
                state.anim = tfc ? "autoholster" : "reload";
                state.loading = 2;
                state.loadMs = tfc ? 500 : 3300;
                state.cooldownMs = state.secondMs = tfc ? 2000 : 3300;
                state.idleMs = tfc ? 5000 + static_cast<int>(chance() % 5000) : 20000;
                return true;
            };
            // The sight, up or down; three quarters of a second between.
            if (second && state.secondMs <= 0)
            {
                ars.zoomed = ars.zoomed ? 0 : 1;
                state.secondMs = 750;
                return did;
            }
            if (reload && startReload())
                return did | kWeaponReload;
            if (attack && state.cooldownMs <= 0)
            {
                // Under water, or empty: a click, and a quarter of a second.
                if (player.waterLevel == 3 || clip <= 0)
                {
                    if (!state.clicked)
                        say(w, CommonSound::Click, 100);
                    state.clicked = true;
                    state.cooldownMs = 250;
                    return did;
                }
                --clip;
                const bool sight = ars.zoomed != 0;
                const std::uint32_t r1 = chance(), r2 = chance();
                say(w, CommonSound::ThSniperFire, 100, 102 + static_cast<int>((r1 >> 12) % 13));
                // (Its spread: 0.004 through the sight, 0.08716 from the hip.)
                const bool hit = shoot(w, player, state, eye, forward, right, up, sight ? 16 : 357, 0,
                                       skillOf(w).plr357Bullet, r1, r2, kLoudGunVolume);
                state.anim = tfc ? (sight ? "fire" : "autofire") : "shoot1";
                state.cooldownMs = state.secondMs = sight ? 750 : 110;
                state.idleMs = tfc ? 15000 + static_cast<int>(chance() % 5000) : 20000;
                return did | kWeaponFired | (hit ? kWeaponHit : 0u);
            }
            // Empty, and the triggers let go: it reloads by itself.
            if (!attack && !second && clip == 0 && startReload())
                return did | kWeaponReload;
            // Nothing doing: the TFC's idle, now and then. (The G36 has none.)
            if (tfc && !attack && !second && state.loading == 0 && (state.idleMs -= ms) <= 0)
            {
                state.anim = "autoidle";
                state.idleMs = 15000 + static_cast<int>(chance() % 5000);
            }
            return did;
        }

        /// The chaingun (the game's CWeaponEinarChaingun, in the hornetgun's
        /// place): a hundred of the 9 mm in it, from those the pistol and the
        /// MP5 take. The trigger spins it up, 0.4 s; then each tenth of a
        /// second two rounds go, four of the MP5's bullets (two from its last
        /// round), wide and not aimed. Let go -- or the other trigger, a
        /// reload, empty -- it spins down, and nothing for 1.2 s. Its reload
        /// is the TFC rifle's: lowered, filled in half a second, worked once
        /// the triggers are let go, raised; two seconds before it fires.
        /// Its state:
        ///   loading 5          spinning
        ///   loading 2, loadMs  a reload, until the rounds are in
        ///   loading 3          ... waiting to be worked: the triggers let go
        ///   loading 4, loadMs  ... and then raised when this runs out
        ///   swingMiss          a case out every other burst
        inline std::uint32_t chaingun(LogicWorld &w, PlayerState &player, WeaponState &state, const fx *eye,
                                      const fx *forward, const fx *right, const fx *up, bool attack, bool second,
                                      bool reload, int ms)
        {
            Arsenal &ars = *player.arsenal;
            std::int16_t &clip = ars.of[kThChaingunClip];
            std::int16_t &spare = player.inv.ammo9mm;
            const int holds = kArsenalThMost[kThChaingunClip];
            std::uint32_t did = 0;
            auto chance = [&]() -> std::uint32_t
            {
                state.seed = state.seed * 1664525u + 1013904223u;
                return state.seed;
            };
            if (!attack)
                state.clicked = false;
            if (state.loading == 2)
            {
                if ((state.loadMs -= ms) > 0)
                    return did;
                const int take = holds - clip < spare ? holds - clip : spare;
                clip = static_cast<std::int16_t>(clip + take);
                spare = static_cast<std::int16_t>(spare - take);
                state.loading = 3;
            }
            if (!attack && !second)
            {
                if (state.loading == 3)
                {
                    say(w, CommonSound::ShotgunReload3, 93 + static_cast<int>((chance() >> 12) % 32));
                    state.loading = 4;
                    state.loadMs = 1000;
                }
                else if (state.loading == 4 && (state.loadMs -= ms) <= 0)
                {
                    state.anim = "draw";
                    state.loading = 0;
                }
            }
            const bool spinning = state.loading == 5;
            auto spinDown = [&]()
            {
                say(w, CommonSound::ChaingunSpinDown, 100);
                state.anim = "spindown";
                state.loading = 0;
                state.cooldownMs = state.secondMs = 1200;
                state.idleMs = 2000;
            };
            auto startReload = [&]() -> bool
            {
                if (clip >= holds || spare <= 0 || state.cooldownMs > 0 || state.loading != 0)
                    return false;
                state.anim = "holster";
                state.loading = 2;
                state.loadMs = 500;
                state.cooldownMs = state.secondMs = 2000;
                state.idleMs = 5000 + static_cast<int>(chance() % 5000);
                return true;
            };
            // The other trigger: spun down, if it is spinning.
            if (second && state.secondMs <= 0)
            {
                if (spinning)
                    spinDown();
                return did;
            }
            if (attack && state.cooldownMs <= 0)
            {
                // Under water, or empty: it spins down; else a click.
                if (player.waterLevel == 3 || clip <= 0)
                {
                    if (spinning)
                        spinDown();
                    else
                    {
                        if (!state.clicked)
                            say(w, CommonSound::Click, 100);
                        state.clicked = true;
                        state.cooldownMs = state.secondMs = 200;
                    }
                    return did;
                }
                if (!spinning)
                {
                    say(w, CommonSound::ChaingunSpinUp, 100);
                    aiWeaponVolume(w, kLoudGunVolume);
                    state.anim = "spinup";
                    state.loading = 5;
                    state.cooldownMs = state.secondMs = 400;
                    state.idleMs = 500;
                    return did;
                }
                --clip;
                const bool two = clip > 0;
                if (two)
                    --clip;
                bool hit = false;
                for (int b = 0; b < (two ? 4 : 2); ++b)
                {
                    const std::uint32_t r1 = chance(), r2 = chance();
                    hit = shoot(w, player, state, eye, forward, right, up, 410, 0, skillOf(w).plr9mmARBullet, r1, r2,
                                kLoudGunVolume, b == 0) ||
                          hit;
                }
                say(w, CommonSound::ChaingunFire, 94 + static_cast<int>((chance() >> 12) % 16));
                state.anim = "fire";
                state.cooldownMs = state.secondMs = 100;
                state.idleMs = 100;
                state.swingMiss ^= 1;
                state.shells = 1;
                return did | kWeaponFired | (state.swingMiss ? kWeaponShell : 0u) | (hit ? kWeaponHit : 0u);
            }
            if (reload)
            {
                if (spinning)
                {
                    spinDown();
                    return did;
                }
                if (startReload())
                    return did | kWeaponReload;
            }
            if (!attack && !second)
            {
                // Let go: it spins down once its moment is up.
                if (spinning)
                {
                    if ((state.idleMs -= ms) <= 0)
                        spinDown();
                    return did;
                }
                // Empty: it reloads by itself.
                if (clip == 0 && startReload())
                    return did | kWeaponReload;
                // Nothing doing: one of its two idles.
                if (state.loading == 0 && state.cooldownMs <= 0 && (state.idleMs -= ms) <= 0)
                {
                    const std::uint32_t r = chance();
                    state.anim = (r >> 12) & 1 ? "idle2" : "idle";
                    state.idleMs = 10000 + static_cast<int>((r >> 16) % 5000);
                }
            }
            return did;
        }
    } // namespace guns

    /// The medkit (the game's CWeaponEinarMedkit): eight charges as it comes,
    /// twelve at most. The trigger, short of full health, starts a heal; 1.2 s
    /// on -- the trigger held or not -- 25 health and a charge are gone, and
    /// it rests 1.2 s more (held, a heal each 2.4 s). Put away first, nothing
    /// is used. With none left: the charger's refusal, once a pull, and a
    /// second's rest. Its state:
    ///   loading 1, loadMs  a heal under way, done when this runs out
    inline std::uint32_t medkit(LogicWorld &w, PlayerState &player, WeaponState &state, bool attack, int ms)
    {
        std::int16_t &charges = player.arsenal->of[kThMedkit];
        constexpr int kMost = 100;
        if (!attack)
            state.clicked = false;
        if (state.loading == 1)
        {
            if ((state.loadMs -= ms) > 0)
                return 0;
            state.loading = 0;
            if (charges > 0)
                --charges;
            player.health = player.health + 25 > kMost ? kMost : player.health + 25;
            guns::say(w, CommonSound::Charge, 100);
            aiWeaponVolume(w, kNormalGunVolume);
            state.cooldownMs = 1200;
            state.idleMs = 1200;
            return 0;
        }
        if (attack && state.cooldownMs <= 0)
        {
            if (charges <= 0)
            {
                if (!state.clicked)
                    guns::say(w, CommonSound::MedkitDeny, 100, 102);
                state.clicked = true;
                state.cooldownMs = 1000;
                return 0;
            }
            if (player.health >= kMost)
                return 0;
            state.anim = "longuse";
            state.loading = 1;
            state.loadMs = 1200;
            return 0;
        }
        // Nothing doing: its idle, now and then.
        if (!attack && state.cooldownMs <= 0 && (state.idleMs -= ms) <= 0)
        {
            state.anim = "idle";
            state.idleMs = 20000;
        }
        return 0;
    }

    /// The flamethrower (the game's CEgon, in They Hunger): while the
    /// trigger is held, a flame each fifth of a second (kShotFlame), a gas
    /// each -- not under water, nor with none left (a click). No other
    /// trigger.
    namespace flame
    {
        inline constexpr int kFlyMs = 1100;
        inline constexpr int kSpeed = 400;
        /// What a flame does to what it burns: the egon's narrow beam's,
        /// one and a half times, twice over.
        inline int damage(const LogicWorld &w) { return skillOf(w).plrEgonNarrow * 3; }
    } // namespace flame

    inline std::uint32_t flamethrower(LogicWorld &w, PlayerState &player, WeaponState &state, const fx *eye,
                                      const fx *forward, const fx *right, const fx *up, bool attack, int ms)
    {
        std::int16_t &gas = player.arsenal->uranium;
        auto chance = [&]() -> std::uint32_t
        {
            state.seed = state.seed * 1664525u + 1013904223u;
            return state.seed;
        };
        if (!attack)
            state.clicked = false;
        if (attack && state.cooldownMs <= 0)
        {
            if (player.waterLevel == 3 || gas <= 0)
            {
                if (!state.clicked)
                    guns::say(w, CommonSound::Click, 100, 102);
                state.clicked = true;
                state.cooldownMs = 200;
                state.idleMs = 5000;
                return 0;
            }
            --gas;
            const std::uint32_t r = chance();
            guns::say(w, CommonSound::FlameFire, 93 + static_cast<int>((r >> 12) % 16));
            aiWeaponVolume(w, 450); // (EGON_PRIMARY_VOLUME)
            static const char *const kFires[] = {"fire1", "fire2", "fire3", "fire4"};
            state.anim = kFires[(r >> 20) & 3];
            // From a little ahead of the eye, right and up, straight along
            // the view.
            if (w.actors != nullptr)
            {
                fx from[3], velocity[3];
                for (int k = 0; k < 3; ++k)
                {
                    from[k] = eye[k] + forward[k] * 20 + right[k] * 5 + up[k] * 3;
                    velocity[k] = forward[k] * flame::kSpeed;
                }
                projectileAdd(*w.actors, kShotFlame, from, velocity, flame::kFlyMs);
            }
            state.cooldownMs = 200;
            state.idleMs = 500;
            return kWeaponFired;
        }
        // Nothing doing: its idle, or now and then a fidget.
        if (!attack && state.cooldownMs <= 0 && (state.idleMs -= ms) <= 0)
        {
            const std::uint32_t r = chance();
            const bool fidget = (r >> 12) & 1;
            state.anim = fidget ? "fidget1" : "idle1";
            state.idleMs = fidget ? 3000 : 10000 + static_cast<int>((r >> 16) % 5000);
        }
        return 0;
    }

    /// A flame in flight, a tick: on its way; gone at the first thing it
    /// meets, which burns if it can be hurt -- unless the flame is in water.
    /// (The player who let it go it passes through.)
    inline void flameTick(LogicWorld &w, PlayerState &player, Projectile &shot, int ms)
    {
        if ((shot.leftMs -= ms) <= 0 || w.world == nullptr || w.actors == nullptr)
        {
            shot.active = false;
            return;
        }
        ActorWorld &a = *w.actors;
        fx to[3];
        for (int k = 0; k < 3; ++k)
            to[k] = shot.pos[k] + fxTimesMs(shot.velocity[k], ms);
        const Shot line = traceShot(*w.world, shot.pos, to);
        std::int64_t reach = line.fraction;
        int struck = -1;
        for (int i = 0; i < a.count; ++i)
        {
            const ActorState &actor = a.states[i];
            if (!actor.active || !canBeHurt(actor.kind) || actor.ai >= kAiDying)
                continue;
            fx mins[3], maxs[3];
            targetBox(actor, mins, maxs);
            std::int64_t enter;
            if (lineEntersBox(shot.pos, to, mins, maxs, enter) && enter < reach)
            {
                reach = enter;
                struck = i;
            }
        }
        for (int k = 0; k < 3; ++k)
            shot.pos[k] += static_cast<fx>((static_cast<std::int64_t>(to[k] - shot.pos[k]) * reach) >> kFractionShift);
        if (struck < 0 && line.fraction >= kFractionOne)
            return;
        shot.active = false;
        if (pointContents(*w.world, shot.pos) == kContentsWater)
            return;
        if (struck >= 0)
            monsterHurt(w, struck, flame::damage(w), false, kHitBody, kDmgBurn, kAiPlayer, shot.pos);
        else if (line.mover >= 0)
        {
            // (A brush entity that breaks takes it as a blow.)
            const int taker = detail::blowTaker(w, line.mover);
            const fx speed = fxLength(shot.velocity);
            if (taker >= 0 && speed > 0)
            {
                for (int k = 0; k < 3; ++k)
                    w.struckFrom[k] = static_cast<fx>((static_cast<std::int64_t>(shot.velocity[k]) << kFxShift) / speed);
                logicStrike(w, player, taker, flame::damage(w), kDmgBurn, true);
            }
        }
    }

    // The pistol's silencer (the game's CGlock, in its game): the other
    // trigger puts it on -- the pistol put away, and out again with it on --
    // or takes it off, in the hand's clip of that. The rest of the pistol is
    // the core's (weaponsTickBody). Its state:
    //   loading  kSilencerOn or kSilencerOff while that goes on
    //   loadMs   until it is done (the game's m_flNextAttack)
    inline constexpr std::uint8_t kSilencerOn = 6, kSilencerOff = 7;

    /// Whether the pistol's silencer is on.
    inline bool silenced(const PlayerState &player)
    {
        return player.arsenal != nullptr && (player.arsenal->haveOf & kArsenalThSilencer) != 0;
    }

    /// The pistol in hand, a tick, before the core's own: true while its
    /// silencer goes on or comes off.
    inline bool silencer(PlayerState &player, WeaponState &state, bool attack, bool second, int ms)
    {
        Arsenal *ars = player.arsenal;
        if (ars == nullptr)
            return false;
        if (state.loading == kSilencerOn || state.loading == kSilencerOff)
        {
            // Done once its wait is, with both triggers let go (the game's
            // WeaponIdle): the pistol out again, as it is now.
            if (state.loadMs > 0)
                state.loadMs -= ms;
            if (state.loadMs > 0 || attack || second)
                return true;
            ars->haveOf = static_cast<std::uint16_t>(state.loading == kSilencerOn ? ars->haveOf | kArsenalThSilencer
                                                                                  : ars->haveOf & ~kArsenalThSilencer);
            state.loading = 0;
            state.loadMs = 0;
            state.anim = "draw";
            return true;
        }
        if (!second || state.cooldownMs > 0)
            return false;
        // (On: put away, out again in 0.95 seconds, firing in 1.9; off: its
        // clip, out again in 2.75, firing in 3.7.)
        const bool on = silenced(player);
        state.loading = on ? kSilencerOff : kSilencerOn;
        state.loadMs = on ? 2750 : 950;
        state.cooldownMs = on ? 3700 : 1900;
        state.anim = on ? "add_silencer" : "holster";
        state.seed = state.seed * 1664525u + 1013904223u;
        state.idleMs = 10000 + static_cast<int>((state.seed >> 8) % 5000);
        return true;
    }

    /// The chaingun put away spinning: heard spun down (the game's Holster).
    inline void chaingunPutAway(LogicWorld &w)
    {
        guns::say(w, CommonSound::ChaingunSpinDown, 100);
    }

    /// How many rounds the clip of They Hunger's gun `weapon` holds (0: not
    /// one of them).
    inline int clipMost(int weapon)
    {
        switch (weapon)
        {
        case kWeaponAp9: return kArsenalThMost[kThAp9Clip];
        case kWeaponTaurus: return kArsenalThMost[kThTaurusClip];
        case kWeaponHkg36: return kArsenalThMost[kThHkg36Clip];
        case kWeaponEinar1: return kArsenalThMost[kThEinar1Clip];
        case kWeaponHornetgun: return kArsenalThMost[kThChaingunClip];
        default: return 0;
        }
    }

    /// Whether weapon `weapon` in hand is one of They Hunger's own here.
    inline bool weaponOwns(int weapon)
    {
        return weapon == kWeaponShovel || weapon == kWeaponSpanner || weapon == kWeaponAp9 || weapon == kWeaponTaurus ||
               weapon == kWeaponHkg36 || weapon == kWeaponEinar1 || weapon == kWeaponHornetgun ||
               weapon == kWeaponMedkit || weapon == kWeaponEgon;
    }

    /// One of them in hand, a tick: what weaponsTick says it did (kWeapon*).
    inline std::uint32_t weaponTick(LogicWorld &w, PlayerState &player, WeaponState &state, const fx *eye,
                                    const fx *forward, const fx *right, const fx *up, bool attack, bool second,
                                    bool reload, int ms)
    {
        if (player.arsenal == nullptr)
            return 0;
        switch (player.inv.current)
        {
        case kWeaponShovel:
        case kWeaponSpanner:
            return melee::tick(w, player, state, eye, forward, attack, ms);
        case kWeaponAp9:
            return guns::ap9(w, player, state, eye, forward, right, up, attack, second, reload, ms);
        case kWeaponTaurus:
            return guns::taurus(w, player, state, eye, forward, right, up, attack, reload, ms);
        case kWeaponHkg36:
        case kWeaponEinar1:
            return guns::rifle(w, player, state, eye, forward, right, up, attack, second, reload, ms,
                               player.inv.current == kWeaponEinar1);
        case kWeaponHornetgun:
            return guns::chaingun(w, player, state, eye, forward, right, up, attack, second, reload, ms);
        case kWeaponMedkit:
            return medkit(w, player, state, attack, ms);
        case kWeaponEgon:
            return flamethrower(w, player, state, eye, forward, right, up, attack, ms);
        default:
            return 0;
        }
    }
} // namespace hldata::hunger
