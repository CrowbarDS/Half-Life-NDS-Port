#pragma once

// Opposing Force's weapons in the player's hands (kWeaponFirstOpFor on): the
// family's, a tick at a time through familyHooks.weaponTick, which the core's
// weaponsTick hands them to. Their state is the weapon's own (WeaponState),
// in the fields a melee weapon has no other use for -- set afresh whenever
// another weapon is taken in hand (weaponsTickBody's `minded`). Included by
// HlOpfor.hpp.

namespace hldata::opfor::wrench
{
    // The pipe wrench (the game's CPipewrench): the crowbar's blow, a little
    // slower; and a big swing, wound up while the other trigger is held.
    //   loading   1 while the big swing is wound up
    //   pumpMs    ... how long it has been
    //   loadMs    a swing that met nothing is tried again when this runs out
    //   swingMiss which of the hand's three swings is next

    inline constexpr hldata::detail::MeleeSounds kSounds = {
        {CommonSound::WrenchFlesh1, CommonSound::WrenchFlesh2, CommonSound::WrenchFlesh3}, 3,
        {CommonSound::WrenchHit1, CommonSound::WrenchHit2}, true};
    /// The big swing's: its own on flesh; off a wall the wrench's ring, and
    /// no mark.
    inline constexpr hldata::detail::MeleeSounds kBigSounds = {
        {CommonSound::WrenchBigFlesh1, CommonSound::WrenchBigFlesh2, CommonSound::WrenchBigFlesh1}, 2,
        {CommonSound::WrenchHit1, CommonSound::WrenchHit2}, false};
    inline constexpr const char *kHits[] = {"attack1hit", "attack2hit", "attack3hit"};
    inline constexpr const char *kMisses[] = {"attack1miss", "attack2miss", "attack3miss"};

    inline void heard(LogicWorld &w, int met)
    {
        aiWeaponVolume(w, met == kMetFlesh || met == kMetKilled ? kCrowbarBodyHitVolume : kCrowbarWallHitVolume);
    }

    inline std::uint32_t tick(LogicWorld &w, PlayerState &player, WeaponState &state, const fx *eye, const fx *forward,
                              bool attack, bool second, int ms)
    {
        if (player.inv.current != kWeaponPipeWrench)
            return 0;
        std::uint32_t did = 0;
        auto chance = [&]() -> std::uint32_t
        {
            state.seed = state.seed * 1664525u + 1013904223u;
            return state.seed >> 8;
        };
        // A swing that met nothing, a tenth of a second on, without a sound:
        // it may land then, and the hand shows it did.
        if (state.loadMs > 0 && (state.loadMs -= ms) <= 0)
        {
            const int met = hldata::detail::crowbarBlow(w, player, state, eye, forward, state.blow, kSounds);
            if (met != kMetNothing)
            {
                state.anim = kHits[(state.swingMiss + 2) % 3];
                state.cooldownMs = 500;
                heard(w, met);
                did |= kWeaponHit;
            }
        }
        // The big swing, wound up: on as long as it is held, and a second
        // at the least. Let go, it comes down -- the longer it was wound,
        // the harder, (seconds x the wrench's + 25), and (the game's next
        // attack pushed on all the while it was) as a blow on the heels of
        // the last, half of that. No mark on a wall; a second before
        // anything else.
        if (state.loading == 1)
        {
            state.pumpMs += ms;
            state.cooldownMs = 100;
            state.idleMs = 200;
            if (second || state.pumpMs < 1000)
                return did;
            state.loading = 0;
            const int damage = (state.pumpMs * skillOpfor(skillLevelOf(w)).plrPipewrench / 1000 + 25) / 2;
            if (w.heard != nullptr)
                w.heard->add(CommonSound::WrenchBigMiss, nullptr, 127, 0, 94 + static_cast<int>(chance() % 16));
            const int met = hldata::detail::crowbarBlow(w, player, state, eye, forward, damage, kBigSounds);
            state.anim = met != kMetNothing ? "attackbighit" : "attackbigmiss";
            state.cooldownMs = 1000;
            state.idleMs = 1200;
            state.readyMs = 0;
            if (met != kMetNothing)
            {
                heard(w, met);
                did |= kWeaponHit;
            }
            return did | kWeaponFired | kWeaponSecondary;
        }
        if (state.cooldownMs > 0)
            return did;
        if (second)
        {
            state.loading = 1;
            state.pumpMs = 0;
            state.loadMs = 0;
            state.cooldownMs = 100;
            state.anim = "attackbigwind";
            return did;
        }
        if (attack)
        {
            // A whole blow after a second's rest, half of one on the heels
            // of the last; the hand's three swings in turn, at the air or
            // landing.
            const int whole = skillOpfor(skillLevelOf(w)).plrPipewrench;
            state.blow = static_cast<std::uint8_t>(state.readyMs >= 1000 ? whole : whole / 2);
            state.readyMs = 0;
            const int n = state.swingMiss++ % 3;
            const int met = hldata::detail::crowbarBlow(w, player, state, eye, forward, state.blow, kSounds);
            state.idleMs = 1000;
            did |= kWeaponFired;
            if (met == kMetNothing)
            {
                state.anim = kMisses[n];
                if (w.heard != nullptr)
                    w.heard->add(n % 2 ? CommonSound::WrenchMiss2 : CommonSound::WrenchMiss1, nullptr, 127, 0);
                state.cooldownMs = 750;
                state.loadMs = 100;
                return did;
            }
            state.anim = kHits[n];
            state.cooldownMs = 500;
            heard(w, met);
            return did | kWeaponHit;
        }
        // Nothing doing: one of its three idles, the third most often.
        if ((state.idleMs -= ms) <= 0)
        {
            const std::uint32_t r = chance() % 10;
            state.anim = r < 5 ? "idle3" : (r < 9 ? "idle1" : "idle2");
            state.idleMs = r >= 5 && r < 9 ? 2000 : 3000;
        }
        return did;
    }
} // namespace hldata::opfor::wrench

namespace hldata::opfor::knife
{
    // The knife (the game's CKnife): the crowbar's blow without its rest --
    // always the knife's whole ten -- quicker after a blow that lands. Its
    // swing heard every time; the hand's three swings at the air in turn,
    // one of its two that land in place of it when it does. In a match, as
    // the game's multiplayer, a blow from behind -- the one struck facing
    // the way the blow goes, within a quarter turn -- does a hundred times
    // as much.
    inline constexpr hldata::detail::MeleeSounds kSounds = {
        {CommonSound::KnifeFlesh1, CommonSound::KnifeFlesh2, CommonSound::KnifeFlesh1}, 2,
        {CommonSound::KnifeWall1, CommonSound::KnifeWall2}, true};
    inline constexpr const char *kSwings[] = {"attack1miss", "attack2", "attack3"};
    inline constexpr const char *kHits[] = {"attack2hit", "attack3hit"};

    inline constexpr int kBackstab = 100;

    /// The blow; in a match, whoever of the other players it struck from
    /// behind takes the rest of the hundred times (their claims are what
    /// their actors lost: HlNetGame.hpp).
    inline int blow(LogicWorld &w, PlayerState &player, WeaponState &state, const fx *eye, const fx *forward, int whole)
    {
        ActorWorld *a = w.actors;
        if (a == nullptr || !a->shared)
            return hldata::detail::crowbarBlow(w, player, state, eye, forward, whole, kSounds);
        constexpr int kMost = 32;
        std::int16_t who[kMost], before[kMost];
        int count = 0;
        for (int i = 0; i < a->count && count < kMost; ++i)
        {
            if (a->states[i].active && a->states[i].kind == static_cast<std::uint8_t>(ActorKind::Player))
            {
                who[count] = static_cast<std::int16_t>(i);
                before[count++] = a->states[i].health;
            }
        }
        const int met = hldata::detail::crowbarBlow(w, player, state, eye, forward, whole, kSounds);
        for (int n = 0; n < count; ++n)
        {
            ActorState &other = a->states[who[n]];
            const int lost = before[n] - other.health;
            if (lost <= 0)
                continue;
            fx facing[3];
            aiForward(other.yaw, facing);
            if (static_cast<std::int64_t>(facing[0]) * forward[0] + static_cast<std::int64_t>(facing[1]) * forward[1] <= 0)
                continue;
            const int left = other.health - lost * (kBackstab - 1);
            other.health = static_cast<std::int16_t>(left > 1 ? left : 1);
        }
        return met;
    }

    inline std::uint32_t tick(LogicWorld &w, PlayerState &player, WeaponState &state, const fx *eye, const fx *forward,
                              bool attack, bool, int ms)
    {
        std::uint32_t did = 0;
        const int whole = skillOpfor(skillLevelOf(w)).plrKnife;
        // (A swing that met nothing, a tenth of a second on: it may land.)
        if (state.loadMs > 0 && (state.loadMs -= ms) <= 0)
        {
            const int met = blow(w, player, state, eye, forward, whole);
            if (met != kMetNothing)
            {
                state.anim = kHits[state.swingHit++ % 2];
                state.cooldownMs = 250;
                wrench::heard(w, met);
                did |= kWeaponHit;
            }
        }
        if (!attack || state.cooldownMs > 0)
            return did;
        const int n = state.swingMiss++ % 3;
        state.anim = kSwings[n];
        if (w.heard != nullptr)
            w.heard->add(static_cast<CommonSound>(static_cast<int>(CommonSound::KnifeSwing1) + n), nullptr, 127, 0);
        did |= kWeaponFired;
        const int met = blow(w, player, state, eye, forward, whole);
        if (met == kMetNothing)
        {
            state.cooldownMs = 500;
            state.loadMs = 100;
            return did;
        }
        state.anim = kHits[state.swingHit++ % 2];
        state.cooldownMs = 250;
        wrench::heard(w, met);
        return did | kWeaponHit;
    }
} // namespace hldata::opfor::knife

namespace hldata::opfor::eagle
{
    // The Desert Eagle (the game's CEagle): seven of the .357's rounds a
    // clip; its laser sight, on the other trigger, puts a dot where it
    // points and makes it all but exact, and slower. Its state:
    //   Arsenal::of[kOfEagleClip]   what is in it; Inventory::ammo357 the rest
    //   kArsenalOfEagleLaser       the laser on (kept, as the game's is)
    //   loading 2, loadMs           a reload under way, and how long it has
    //   pumpMs                      the dot out of sight after a shot (ms)
    //   pumpShells                  the dot has been seen (its sound heard)
    inline constexpr int kHolds = 7;
    inline constexpr int kConeLaser = 4, kConeLoose = 410; ///< the game's 0.001 and 0.1, in 4096ths

    inline void say(LogicWorld &w, CommonSound sound, int pitch = 100)
    {
        if (w.heard != nullptr)
            w.heard->add(sound, nullptr, 127, 0, pitch);
    }

    inline std::uint32_t tick(LogicWorld &w, PlayerState &player, WeaponState &state, const fx *eye, const fx *forward,
                              const fx *right, const fx *up, bool attack, bool second, bool reload, int ms)
    {
        Arsenal *ars = player.arsenal;
        if (ars == nullptr || w.world == nullptr)
            return 0;
        std::int16_t &clip = ars->of[kOfEagleClip];
        std::int16_t &spare = player.inv.ammo357;
        const bool laser = (ars->haveOf & kArsenalOfEagleLaser) != 0;
        std::uint32_t did = 0;
        auto chance = [&]() -> std::uint32_t
        {
            state.seed = state.seed * 1664525u + 1013904223u;
            return state.seed >> 8;
        };
        if (!attack && !second)
            state.clicked = false;
        // A reload under way: the rounds go in when the hand has done.
        if (state.loading == 2)
        {
            if ((state.loadMs -= ms) > 0)
                return did;
            const int take = kHolds - clip < spare ? kHolds - clip : spare;
            clip = static_cast<std::int16_t>(clip + take);
            spare = static_cast<std::int16_t>(spare - take);
            state.loading = 0;
        }
        // The dot, where it points (not while it reloads, nor just after a
        // shot); heard as it comes.
        if (state.pumpMs > 0)
            state.pumpMs -= ms;
        if (laser && state.pumpMs <= 0)
        {
            w.laser.value.on = true;
            laserDot(*w.world, eye, forward, w.laser.value.at);
            if (!state.pumpShells)
                say(w, CommonSound::EagleSight);
            state.pumpShells = 1;
        }
        // The other trigger: the laser on, or off (heard going), half a
        // second between.
        if (second && state.secondMs <= 0)
        {
            ars->haveOf = static_cast<std::uint16_t>(ars->haveOf ^ kArsenalOfEagleLaser);
            if (laser)
            {
                w.laser.value.on = false;
                say(w, CommonSound::EagleSight2);
            }
            state.pumpShells = 0;
            state.secondMs = 500;
        }
        auto startReload = [&]() -> bool
        {
            if (clip >= kHolds || spare <= 0 || state.cooldownMs > 0)
                return false;
            state.anim = clip > 0 ? "reload" : "reload_noshot";
            state.loading = 2;
            state.loadMs = 1500;
            state.pumpMs = laser ? 1600 : 0;
            state.idleMs = 10000 + static_cast<int>(chance() % 5000);
            return true;
        };
        if (reload && startReload())
            return did | kWeaponReload;
        if (attack && state.cooldownMs <= 0)
        {
            // Under water, or empty: a click.
            if (player.waterLevel == 3 || clip <= 0)
            {
                if (!state.clicked)
                    say(w, CommonSound::Click);
                state.clicked = true;
                state.cooldownMs = player.waterLevel == 3 ? 150 : 200;
                return did;
            }
            --clip;
            say(w, CommonSound::EagleShot, 100);
            if (w.actors != nullptr)
            {
                for (int i = 0; i < 3; ++i)
                    w.actors->noise[i] = eye[i];
                w.actors->noiseMs = 400;
                fx at[3];
                for (int i = 0; i < 3; ++i)
                    at[i] = eye[i] + forward[i] * 30 + right[i] * 6 - up[i] * 5;
                effectAdd(*w.actors, kEffectMuzzle, at, nullptr, 0, 50);
            }
            fx aimed[3];
            autoaim(w, player, eye, forward, right, up, 711, aimed); // (AUTOAIM_10DEGREES)
            const int cone = laser ? kConeLaser : kConeLoose;
            const int x = (static_cast<int>(chance() % 65536) - 32768 + static_cast<int>(chance() % 65536) - 32768) * cone >> 16;
            const int y = (static_cast<int>(chance() % 65536) - 32768 + static_cast<int>(chance() % 65536) - 32768) * cone >> 16;
            fx dir[3];
            for (int i = 0; i < 3; ++i)
                dir[i] = aimed[i] + ((right[i] * x + up[i] * y) >> kFxShift);
            const bool hit = fireLine(w, player, eye, dir, 8192, skillOpfor(skillLevelOf(w)).plrEagle, true, true,
                                      nullptr, -1, nullptr, kDmgGeneric, false, true);
            aiWeaponVolume(w, kNormalGunVolume);
            state.cooldownMs = laser ? 500 : 220;
            state.secondMs = state.cooldownMs;
            state.anim = clip == 0 ? "shoot_empty" : "shoot";
            state.idleMs = 10000 + static_cast<int>(chance() % 5000);
            state.shells = 1;
            if (laser)
            {
                state.pumpMs = 600; // (the dot back six tenths of a second on)
                w.laser.value.on = false;
            }
            return did | kWeaponFired | kWeaponShell | (hit ? kWeaponHit : 0u);
        }
        // Empty, and the trigger let go: it reloads by itself.
        if (!attack && clip == 0 && spare > 0 && startReload())
            return did | kWeaponReload;
        // Nothing doing: one of its idles -- with the laser on, its own two.
        if (!attack && !second && state.cooldownMs <= 0 && clip != 0 && (state.idleMs -= ms) <= 0)
        {
            const int r = static_cast<int>(chance() % 100);
            if (laser)
            {
                state.anim = r >= 50 ? "idle5" : "idle4";
                state.idleMs = r >= 50 ? 2000 : 2500;
            }
            else
            {
                state.anim = r <= 30 ? "idle1" : (r > 60 ? "idle3" : "idle2");
                state.idleMs = r > 60 ? 1633 : 2500;
            }
        }
        return did;
    }
} // namespace hldata::opfor::eagle

namespace hldata::opfor::m249
{
    // The M249 (the game's CM249): 50 rounds in its belt, as fast as it
    // can, its cone tighter crouched and wider on the move; every round
    // pushes the player back. In a match, as the game's multiplayer: its
    // cones wider, and the push up or down too, but not along x or y where
    // they already go back fast. Its state:
    //   Arsenal::of[kOfM249Clip]   what is in it; of[kOf556] the rest
    //   loading 2, loadMs          the belt going in: the rounds are in a
    //                              second after the reload starts
    //   loading 3, pumpMs          ... then the gun closes on it, 1.33 s
    //                              after the start, once the trigger is let
    //                              go (the game's WeaponIdle: m_bReloading)
    //   pumpShells                 the belt the hand shows (the model's body:
    //                              its last eight rounds), read by the game
    //   swingMiss                  a link or a case out next, by turns
    inline constexpr int kHolds = 50;
    /// The game's cones (m249_wide_spread 0): 2 degrees crouched, 10 on the
    /// move, 4 else -- in 4096ths.
    inline constexpr int kConeDucked = 71, kConeMoving = 357, kConeStill = 143;
    /// ... and in a match (m249_wide_spread): 3, 15 and 6 degrees.
    inline constexpr int kMatchConeDucked = 107, kMatchConeMoving = 535, kMatchConeStill = 214;

    /// RecalculateBody: the belt's last eight rounds, as the game shows
    /// them (one fewer than are left, but none at none).
    inline constexpr std::uint8_t belt(int clip)
    {
        return static_cast<std::uint8_t>(clip == 0 ? 8 : (clip > 0 && clip <= 7 ? 9 - clip : 0));
    }

    inline std::uint32_t tick(LogicWorld &w, PlayerState &player, WeaponState &state, const fx *eye, const fx *forward,
                              const fx *right, const fx *up, bool attack, bool second, bool reload, int ms)
    {
        Arsenal *ars = player.arsenal;
        if (ars == nullptr || w.world == nullptr)
            return 0;
        std::int16_t &clip = ars->of[kOfM249Clip];
        std::int16_t &spare = ars->of[kOf556];
        std::uint32_t did = 0;
        auto chance = [&]() -> std::uint32_t
        {
            state.seed = state.seed * 1664525u + 1013904223u;
            return state.seed >> 8;
        };
        if (!attack)
            state.clicked = false;
        // The belt going in: nothing else for a second; then the rounds.
        if (state.loading == 2)
        {
            if (state.pumpMs > 0)
                state.pumpMs -= ms;
            if ((state.loadMs -= ms) > 0)
                return did;
            const int take = kHolds - clip < spare ? kHolds - clip : spare;
            clip = static_cast<std::int16_t>(clip + take);
            spare = static_cast<std::int16_t>(spare - take);
            state.loading = 3;
        }
        // ... and the gun closed on it, the trigger let go.
        if (state.loading == 3)
        {
            if (state.pumpMs > 0)
                state.pumpMs -= ms;
            if (state.pumpMs <= 0 && !attack && !second)
            {
                state.loading = 0;
                state.anim = "reload_end";
            }
        }
        if (state.loading != 3)
            state.pumpShells = belt(clip);
        auto startReload = [&]() -> bool
        {
            if (clip >= kHolds || spare <= 0)
                return false;
            state.anim = "reload_start";
            state.loading = 2;
            state.loadMs = 1000;
            state.pumpMs = 1330;
            state.cooldownMs = 3780;
            state.idleMs = 3780;
            return true;
        };
        if (reload && state.loading != 2 && startReload())
            return did | kWeaponReload;
        if (attack && state.cooldownMs <= 0)
        {
            // Under water, or empty: a click (none while it reloads).
            if (player.waterLevel == 3 || clip <= 0)
            {
                if (!state.clicked && state.loading == 0)
                {
                    if (w.heard != nullptr)
                        w.heard->add(CommonSound::Click, nullptr, 127, 0);
                    state.clicked = true;
                }
                state.cooldownMs = 150;
                return did;
            }
            --clip;
            state.pumpShells = belt(clip);
            ++state.swingMiss;
            if (w.heard != nullptr)
                w.heard->add(CommonSound::SawFire1, nullptr, 127, 0, 94 + static_cast<int>(chance() % 16));
            if (w.actors != nullptr)
            {
                for (int i = 0; i < 3; ++i)
                    w.actors->noise[i] = eye[i];
                w.actors->noiseMs = 400;
                fx at[3];
                for (int i = 0; i < 3; ++i)
                    at[i] = eye[i] + forward[i] * 30 + right[i] * 6 - up[i] * 5;
                effectAdd(*w.actors, kEffectMuzzle, at, nullptr, 0, 50);
            }
            fx aimed[3];
            autoaim(w, player, eye, forward, right, up, 357, aimed); // (AUTOAIM_5DEGREES)
            // (On the move: the keys that move them, as the game asks --
            // here, that they are moving along the ground.)
            const bool moving = player.velocity[0] != 0 || player.velocity[1] != 0;
            const bool match = w.actors != nullptr && w.actors->shared;
            const int cone = match ? (player.ducked ? kMatchConeDucked : (moving ? kMatchConeMoving : kMatchConeStill))
                                   : (player.ducked ? kConeDucked : (moving ? kConeMoving : kConeStill));
            const int x = (static_cast<int>(chance() % 65536) - 32768 + static_cast<int>(chance() % 65536) - 32768) * cone >> 16;
            const int y = (static_cast<int>(chance() % 65536) - 32768 + static_cast<int>(chance() % 65536) - 32768) * cone >> 16;
            fx dir[3];
            for (int i = 0; i < 3; ++i)
                dir[i] = aimed[i] + ((right[i] * x + up[i] * y) >> kFxShift);
            const bool hit = fireLine(w, player, eye, dir, 8192, skillOpfor(skillLevelOf(w)).plr556Bullet, true, true,
                                      nullptr, -1, nullptr, kDmgGeneric, false, true);
            aiWeaponVolume(w, kNormalGunVolume);
            // Each round pushes them back along the way they look (not up
            // or down: the game keeps their fall as it was). In a match up
            // or down as well; along x or y only while they go back slower
            // than the most speed (or the push up, if that is 10 or more)
            // and 100.
            if (match)
            {
                const fx rise = forward[2] * 35;
                const fx least = -((rise >= fxFromInt(10) ? rise : kMaxSpeed) + fxFromInt(100));
                for (int i = 0; i < 2; ++i)
                    if (player.velocity[i] > least)
                        player.velocity[i] -= forward[i] * 35;
                player.velocity[2] -= rise;
            }
            else
            {
                player.velocity[0] -= forward[0] * 35;
                player.velocity[1] -= forward[1] * 35;
            }
            state.cooldownMs = 67 + (state.cooldownMs > -ms ? state.cooldownMs : -ms);
            state.idleMs = 200;
            static constexpr const char *kShoot[] = {"shoot1", "shoot2", "shoot3"};
            state.anim = kShoot[chance() % 3];
            state.shells = 1;
            return did | kWeaponFired | kWeaponShell | (hit ? kWeaponHit : 0u);
        }
        // Empty, the trigger let go and ready: it reloads by itself.
        if (!attack && !second && clip == 0 && state.loading == 0 && state.cooldownMs <= 0 && startReload())
            return did | kWeaponReload;
        // Nothing doing: mostly its slow idle, now and then the other.
        if (!attack && !second && state.loading == 0 && (state.idleMs -= ms) <= 0)
        {
            const bool slow = chance() % 100 < 95;
            state.anim = slow ? "slowidle" : "idle2";
            state.idleMs = slow ? 5000 : 6160;
        }
        return did;
    }
} // namespace hldata::opfor::m249

namespace hldata::opfor::rifle
{
    // The shock rifle (the game's CShockRifle): a roach that fires a bolt
    // (HlOpforShock.hpp) five times a second, from up to ten charges it
    // grows back, one each half second from a second after the last shot
    // (heard), only while in hand; under water, a shot lets all of it go at
    // once, 100 a charge to 150 units a charge round -- the player too. Put
    // away empty, it is taken out with one. In a match it is twice as quick,
    // as the game's multiplayer: ten shots a second, a charge each quarter
    // second (from a second after the last shot all the same). Its state:
    //   Arsenal::of[kOfShocks]  its charge
    //   loading                 1 once taken out (0: just in hand)
    //   loadMs                  until the next charge comes back
    inline constexpr int kChargeMs = 500, kAfterShotMs = 1000, kShotMs = 200;
    inline constexpr int kMatchChargeMs = 250, kMatchShotMs = 100;

    inline std::uint32_t tick(LogicWorld &w, PlayerState &player, WeaponState &state, const fx *eye, const fx *forward,
                              const fx *right, const fx *up, bool attack, int ms)
    {
        Arsenal *ars = player.arsenal;
        if (ars == nullptr || w.world == nullptr)
            return 0;
        std::int16_t &charge = ars->of[kOfShocks];
        const std::int16_t most = kArsenalOfMost[kOfShocks];
        const bool match = w.actors != nullptr && w.actors->shared;
        const int chargeMs = match ? kMatchChargeMs : kChargeMs;
        const int shotMs = match ? kMatchShotMs : kShotMs;
        auto chance = [&]() -> std::uint32_t
        {
            state.seed = state.seed * 1664525u + 1013904223u;
            return state.seed >> 8;
        };
        // Just taken out: never empty, and its charge comes back half a
        // second on (Deploy, Holster).
        if (state.loading == 0)
        {
            state.loading = 1;
            state.loadMs = chargeMs;
            if (charge <= 0)
                charge = 1;
        }
        // Its charge coming back (Reload: RechargeAmmo, loud).
        state.loadMs -= ms;
        while (charge < most && state.loadMs < 0)
        {
            ++charge;
            if (w.heard != nullptr)
                w.heard->add(CommonSound::ShockRecharge, nullptr, 127, 0);
            state.loadMs += chargeMs;
        }
        if (charge >= most && state.loadMs < 0)
            state.loadMs = 0;
        if (attack && state.cooldownMs <= 0)
        {
            // Under water: all of it at once, around the player.
            if (player.waterLevel == 3)
            {
                if (charge <= 0)
                    return 0;
                if (w.heard != nullptr)
                    w.heard->add(CommonSound::ShockDischarge, nullptr, 102 + static_cast<int>(chance() % 13), 0);
                const int n = charge;
                charge = 0;
                radiusDamage(w, player, player.origin, n * 100, n * 150, -1, kDmgBlast | kDmgAlwaysGib, kAiPlayer);
                state.cooldownMs = shotMs;
                return kWeaponFired;
            }
            if (charge <= 0)
                return 0;
            --charge;
            state.loadMs = kAfterShotMs;
            if (w.heard != nullptr)
                w.heard->add(CommonSound::ShockFire, nullptr, 115, 0);
            fx from[3];
            for (int i = 0; i < 3; ++i)
                from[i] = eye[i] + forward[i] * 16 + right[i] * 9 - up[i] * 7;
            if (w.actors != nullptr)
            {
                for (int i = 0; i < 3; ++i)
                    w.actors->noise[i] = eye[i];
                w.actors->noiseMs = 400;
                Effect &flash = effectAdd(*w.actors, kEffectSprite, from, nullptr, 12, 80);
                flash.sprite = static_cast<std::uint16_t>(CommonSprite::Glow);
                flash.colour = 0x7BC4; // (cyan: 4, 30, 30)
                // (Straight along the view: the game's bolt is not aimed for
                // the player. Its: it strikes not the one who fired it.)
                if (Projectile *bolt = shock::fire(*w.actors, from, forward))
                    bolt->sprite = shock::kThePlayers;
            }
            aiWeaponVolume(w, kLoudGunVolume);
            state.cooldownMs = shotMs;
            state.anim = "fire";
            state.idleMs = 330;
            return kWeaponFired;
        }
        // Nothing doing: one of its two idles.
        if (!attack && state.cooldownMs <= 0 && (state.idleMs -= ms) <= 0)
        {
            const bool third = chance() % 100 < 75;
            state.anim = third ? "idle3" : "idle1";
            state.idleMs = third ? 3400 : 3367;
        }
        return 0;
    }
} // namespace hldata::opfor::rifle

namespace hldata::opfor::displacer
{
    // The displacer (the game's CDisplacer), fed from the uranium of the
    // gauss and the egon: wound up for a second (its think, each tenth, past
    // 0.9 s, then a tenth more), then a ball (HlOpforDisplacer.hpp) for 20
    // of it, again 2.5 s from the trigger; on the other trigger, wound up as
    // long to take the player to Xen or back, for 60, again 1.5 s from the
    // trigger or 2 s from there -- where there is nowhere to go, refused,
    // for nothing. Short of what it takes, refused. Put away wound up, what
    // it was wound up for is spent all the same (weaponsTick). Its state:
    //   loading   2 while wound up for the ball, 3 to take the player away
    //   loadMs    ... until it is done
    inline constexpr int kBallUranium = 20, kAwayUranium = 60;
    inline constexpr int kWindMs = 1000, kRefusedMs = 500;
    inline constexpr int kBallAgainMs = 2500, kAwayAgainMs = 1500, kThereAgainMs = 2000;
    inline constexpr int kIdleMs = 3000;

    inline std::uint32_t gunTick(LogicWorld &w, PlayerState &player, WeaponState &state, const fx *eye,
                                 const fx *forward, const fx *right, const fx *up, bool attack, bool second, int ms)
    {
        Arsenal *ars = player.arsenal;
        if (ars == nullptr || w.world == nullptr)
            return 0;
        std::int16_t &uranium = ars->uranium;
        auto chance = [&]() -> std::uint32_t
        {
            state.seed = state.seed * 1664525u + 1013904223u;
            return state.seed >> 8;
        };
        auto heard = [&](CommonSound sound, int volume)
        {
            if (w.heard != nullptr)
                w.heard->add(sound, nullptr, volume, 0);
        };
        if (!attack && !second)
            state.clicked = false;
        // Wound up: done.
        if (state.loading >= 2)
        {
            if ((state.loadMs -= ms) > 0)
                return 0;
            const bool away = state.loading == 3;
            state.loading = 0;
            if (!away)
            {
                // Displace: its ball, from the gun along the view.
                if (uranium < kBallUranium)
                    return 0;
                uranium = static_cast<std::int16_t>(uranium - kBallUranium);
                heard(CommonSound::DisplacerFire, 127);
                state.anim = "fire";
                fx from[3];
                for (int i = 0; i < 3; ++i)
                    from[i] = eye[i] + forward[i] * 22 + right[i] * 8 - up[i] * 12;
                if (w.actors != nullptr)
                    fire(*w.actors, from, forward, true);
                return kWeaponFired;
            }
            // Teleport: to Xen or back, 60 of it; nowhere to go, refused
            // (and again when the trigger said).
            if (uranium >= kAwayUranium && displacer::away(w, player))
            {
                uranium = static_cast<std::int16_t>(uranium - kAwayUranium);
                state.cooldownMs = kThereAgainMs;
                state.idleMs = 0;
                return 0;
            }
            heard(CommonSound::DisplacerDeny, 115);
            return 0;
        }
        // A trigger: wound up for what it does, or refused.
        if ((attack || second) && state.cooldownMs <= 0)
        {
            const bool away = !attack;
            if (uranium < (away ? kAwayUranium : kBallUranium))
            {
                // (Once a pull of the trigger, as the game's empty sound.)
                if (!state.clicked)
                    heard(CommonSound::DisplacerDeny, 115);
                state.clicked = true;
                state.cooldownMs = kRefusedMs;
                return 0;
            }
            state.loading = away ? 3 : 2;
            state.loadMs = kWindMs;
            state.cooldownMs = away ? kAwayAgainMs : kBallAgainMs;
            state.anim = "spinup";
            state.idleMs = 0;
            heard(away ? CommonSound::DisplacerSpin2 : CommonSound::DisplacerSpin, 127);
            return 0;
        }
        // Nothing doing: one of its two idles, every three seconds.
        if (state.cooldownMs <= 0 && (state.idleMs -= ms) <= 0)
        {
            state.anim = chance() % 2 == 0 ? "idle1" : "idle2";
            state.idleMs = kIdleMs;
        }
        return 0;
    }
} // namespace hldata::opfor::displacer

namespace hldata::opfor::spores
{
    // The spore launcher (the game's CSporeLauncher): five spores in it,
    // twenty more carried, loaded one at a time. Its rocket (HlOpforTrooper
    // .hpp, kShotSporeRocket) goes straight on at 2,400 units a second and
    // bursts at what it meets; on the other trigger its grenade
    // (kShotSporeThrown) is thrown at 800, bounces, and bursts at what can
    // be hurt or two seconds on. Empty and idle, it loads itself; a shot
    // stops a load. Its state:
    //   Arsenal::of[kOfSporeClip]  what is in it; of[kOfSpores] the rest
    //   loading                    1 reached for one (or one just in), 2 one
    //                              going in, 3 aimed again
    //   loadMs                     ... until that is done
    inline constexpr int kHolds = 5;
    inline constexpr int kReachMs = 660, kLoadMs = 1000, kAimMs = 830, kShotMs = 500;
    inline constexpr int kRocketSpeed = 2400, kThrowSpeed = 800;

    inline std::uint32_t tick(LogicWorld &w, PlayerState &player, WeaponState &state, const fx *eye, const fx *forward,
                              const fx *right, const fx *up, bool attack, bool second, bool reload, int ms)
    {
        Arsenal *ars = player.arsenal;
        if (ars == nullptr || w.world == nullptr)
            return 0;
        std::int16_t &clip = ars->of[kOfSporeClip];
        std::int16_t &spare = ars->of[kOfSpores];
        auto chance = [&]() -> std::uint32_t
        {
            state.seed = state.seed * 1664525u + 1013904223u;
            return state.seed >> 8;
        };
        auto heard = [&](CommonSound sound, int volume)
        {
            if (w.heard != nullptr)
                w.heard->add(sound, nullptr, volume, 0);
        };
        // A trigger: a spore out, if there is one in it (none: nothing, as
        // the game's). Either stops a load (not while reaching for one).
        if ((attack || second) && state.cooldownMs <= 0)
        {
            state.loading = 0;
            state.cooldownMs = kShotMs;
            state.secondMs = kShotMs;
            state.idleMs = kShotMs;
            if (clip <= 0)
                return 0;
            --clip;
            heard(attack ? CommonSound::SporeFire : CommonSound::SporeAltFire, 127);
            fx from[3];
            for (int i = 0; i < 3; ++i)
                from[i] = eye[i] + forward[i] * 16 + right[i] * 8 - up[i] * 8;
            fx aimed[3];
            autoaim(w, player, eye, forward, right, up, 711, aimed); // (AUTOAIM_10DEGREES)
            if (w.actors != nullptr)
            {
                for (int i = 0; i < 3; ++i)
                    w.actors->noise[i] = eye[i];
                w.actors->noiseMs = 400;
                fx velocity[3];
                for (int i = 0; i < 3; ++i)
                    velocity[i] = attack ? aimed[i] * kRocketSpeed : player.velocity[i] + aimed[i] * kThrowSpeed;
                if (Projectile *shot = projectileAdd(*w.actors, attack ? kShotSporeRocket : kShotSporeThrown, from,
                                                     velocity, attack ? spore::kRocketMs : spore::kThrownFuseMs))
                    shot->sprite = 0xFFFF;
            }
            aiWeaponVolume(w, kLoudGunVolume);
            state.anim = "fire";
            return kWeaponFired;
        }
        // A load under way: reached for one, one goes in (heard), a second
        // on it is in -- and the next, while there is room and spores; then
        // aimed again.
        if (state.loading != 0)
        {
            if ((state.loadMs -= ms) > 0)
                return 0;
            if (state.loading == 2)
            {
                ++clip;
                --spare;
                state.loading = 1;
            }
            if (state.loading == 1 && clip < kHolds && spare > 0)
            {
                state.loading = 2;
                state.loadMs += kLoadMs;
                state.anim = "reload_load";
                heard(CommonSound::SporeReload, 89);
                return 0;
            }
            if (state.loading != 3)
            {
                state.loading = 3;
                state.loadMs += kAimMs;
                state.anim = "reload_aim";
                return 0;
            }
            state.loading = 0;
            state.idleMs = 0;
            return 0;
        }
        if (state.cooldownMs > 0)
            return 0;
        // The reload button, or empty and nothing doing: it reaches for one
        // (no shot until it has).
        state.idleMs -= ms;
        if ((reload || (clip == 0 && !attack && !second && state.idleMs <= 0)) && clip < kHolds && spare > 0)
        {
            state.loading = 1;
            state.loadMs = kReachMs;
            state.cooldownMs = kReachMs;
            state.secondMs = kReachMs;
            state.anim = "reload_reach";
            return kWeaponReload;
        }
        // Nothing doing: one of its idles; the fidget pets it.
        if (!attack && !second && state.idleMs <= 0)
        {
            const int r = static_cast<int>(chance() % 100);
            state.anim = r < 75 ? "idle" : (r < 95 ? "idle2" : "fidget");
            state.idleMs = r < 75 ? 2000 : 4000;
            if (r >= 95)
                heard(CommonSound::SporePet, 89);
        }
        return 0;
    }
} // namespace hldata::opfor::spores

namespace hldata::opfor::grapple
{
    // The barnacle grapple (the game's CBarnacleGrapple and its tongue's tip,
    // CBarnacleGrappleTip). Held down, it coughs its tongue out a third of a
    // second on; the tip goes straight on, faster each fiftieth of a second
    // up to 1,600 units a second, until it meets something. What it can hold
    // (sizeOf): a small thing is pulled in to the player; a bigger one, or
    // what is fixed -- a barnacle, the walls made to be held
    // (kGrippyTexture) -- pulls the player to it, weightless, until the
    // trigger is let go. Whatever it holds that is not fixed is bitten
    // when the player comes up against it. Its state:
    //   loading      kOff, kCharge (the tongue on its way out), kFlying, kStuck
    //   loadMs       kCharge: until the tip goes; kFlying: how long it has flown
    //   dentAt       where the tip is
    //   dentNormal   ... and the way it flies (Q12, unit)
    //   swingMiss    what it holds (kSmall ...)
    //   retryMs      ... which: an actor, kOnWorld, or a brush (onMover)
    //   swingHit     kNew: just stuck; kPulling: the pull is heard
    //   pumpMs       since the last bite
    //   idleMs       the hand's clip, played again when it runs out
    inline constexpr std::uint8_t kOff = 0, kCharge = 1, kFlying = 2, kStuck = 3;
    inline constexpr std::uint8_t kNone = 0, kSmall = 1, kMedium = 2, kLarge = 3, kFixed = 4;
    inline constexpr std::uint8_t kNew = 1, kPulling = 2;
    inline constexpr int kOnWorld = -1;
    inline constexpr int onMover(int mover) { return -2 - mover; }
    inline constexpr int kShootMs = 350;
    /// (The game's tip flies until it meets something: past this, it has
    /// met nothing and is let go, as one that met what it cannot hold.)
    inline constexpr int kFlyMostMs = 3000;
    inline constexpr int kTopSpeed = 1600, kPullMost = 450, kBiteMs = 500, kBiteReach = 16;
    inline constexpr int kWaitingMs = 567, kTravelMs = 689; // (their clips' lengths)
    inline constexpr int kPitch = 125, kVolume = 124;
    inline constexpr char kGrippyTexture[] = "xeno_grapple";

    /// How big a thing is to it (the game's lists, by what the port has).
    /// Boot Camp's recruits and drill sergeant are on none: the tip that
    /// meets one lets go.
    inline std::uint8_t sizeOf(std::uint8_t kind)
    {
        switch (static_cast<ActorKind>(kind))
        {
        case ActorKind::Headcrab: case ActorKind::BabyCrab: case ActorKind::Cockroach: case ActorKind::Rat:
        case ActorKind::Leech: case ActorKind::Snark: case ActorKind::ShockRoach: case ActorKind::BabyVoltigore:
            return kSmall;
        case ActorKind::Controller: case ActorKind::Slave: case ActorKind::Guard: case ActorKind::Bullsquid:
        case ActorKind::Scientist: case ActorKind::Houndeye: case ActorKind::Assassin: case ActorKind::Grunt:
        case ActorKind::GruntAlly: case ActorKind::MedicAlly: case ActorKind::TorchAlly:
        case ActorKind::MaleAssassin: case ActorKind::Otis: case ActorKind::PitDrone: case ActorKind::Zombie:
            return kMedium;
        case ActorKind::AlienGrunt: case ActorKind::Voltigore: case ActorKind::BigMomma: case ActorKind::Gargantua:
        case ActorKind::Gonome: case ActorKind::Ichthyosaur: case ActorKind::Nihilanth:
        case ActorKind::ShockTrooper: case ActorKind::PitWorm: case ActorKind::GeneWorm:
            return kLarge;
        case ActorKind::Barnacle: case ActorKind::Sitter: case ActorKind::Tentacle: case ActorKind::SporePlant:
            return kFixed;
        default:
            return kNone;
        }
    }

    /// ... and in a match, another player too: one it pulls the player to
    /// and bites, as the game's tip holds a player.
    inline std::uint8_t sizeIn(const ActorWorld &a, const ActorState &actor)
    {
        return a.shared && actor.kind == static_cast<std::uint8_t>(ActorKind::Player) ? kMedium : sizeOf(actor.kind);
    }

    /// Whether the wall the tip met at `at`, facing `normal` (Q12), is one
    /// made to be held: drawn with one of the xeno_grapple textures (of
    /// the world, or of brush `mover`).
    inline bool grippy(const LogicWorld &w, const fx *at, const fx *normal, int mover)
    {
        if (w.level == nullptr)
            return false;
        const LevelView &view = *w.level;
        int surface = -1;
        if (mover >= 0 && w.world != nullptr && mover < w.world->moverCount)
        {
            // (Its surfaces are where it was built: the point and the way
            // it faces go there, as surfaceMaterial has it.)
            const MoverHull &hull = w.world->movers[mover];
            const fx out[3] = {at[0] + normal[0], at[1] + normal[1], at[2] + normal[2]};
            fx local[3], ahead[3], facing[3];
            hldata::detail::toMoverSpace(hull, at, local);
            hldata::detail::toMoverSpace(hull, out, ahead);
            for (int k = 0; k < 3; ++k)
                facing[k] = ahead[k] - local[k];
            surface = brushSurface(view, mover, local, facing);
        }
        if (surface < 0)
            surface = wallSurface(view, at, normal);
        if (surface < 0)
            return false;
        const char *name = view.textures[view.surfaces[surface].texture].name;
        for (int i = 0; kGrippyTexture[i] != 0; ++i)
        {
            if (name[i] != kGrippyTexture[i])
                return false;
        }
        return true;
    }

    /// The middle of actor `index`'s box (the game's Center).
    inline void centreOf(const ActorState &actor, fx *out)
    {
        fx mins[3], maxs[3];
        targetBox(actor, mins, maxs);
        for (int k = 0; k < 3; ++k)
            out[k] = mins[k] + ((maxs[k] - mins[k]) >> 1);
    }

    /// `v` no faster than kPullMost: whether it was.
    inline bool capped(fx *v)
    {
        constexpr std::int64_t most = static_cast<std::int64_t>(fxFromInt(kPullMost));
        const std::int64_t length = fxLength(v);
        if (length <= most)
            return false;
        for (int k = 0; k < 3; ++k)
            v[k] = static_cast<fx>(static_cast<std::int64_t>(v[k]) * most / length);
        return true;
    }

    /// The tongue (kEffectTongue): kept up while it is out, from `eye` to
    /// the tip; let go (`out` false), gone.
    inline void tongue(ActorWorld &a, const fx *tip, const fx *eye, bool out)
    {
        for (Effect &effect : a.effects)
        {
            if (effect.kind != kEffectTongue)
                continue;
            if (!out)
            {
                effect.kind = 0;
                return;
            }
            for (int k = 0; k < 3; ++k)
            {
                effect.a[k] = tip[k];
                effect.b[k] = eye[k];
            }
            effect.leftMs = effect.wholeMs = static_cast<std::int16_t>(kEgonLingerMs);
            return;
        }
        if (out)
            effectAdd(a, kEffectTongue, tip, eye, 0, kEgonLingerMs);
    }

    inline void heard(LogicWorld &w, CommonSound sound, int volume = kVolume, int pitch = kPitch)
    {
        if (w.heard != nullptr)
            w.heard->add(sound, nullptr, volume, kRadiusLarge, pitch);
    }

    /// EndAttack: let go; the hand reaches back, and a second before it is
    /// shot again.
    inline void letGo(LogicWorld &w, WeaponState &state)
    {
        state.loading = kOff;
        state.anim = "firereached";
        heard(w, CommonSound::GrappleRelease);
        state.cooldownMs = 1000;
        state.idleMs = 900;
        if (w.actors != nullptr)
            tongue(*w.actors, state.dentAt, state.dentAt, false);
    }

    /// The tip, a frame on: what it meets, it holds or is let go at.
    inline void fly(LogicWorld &w, WeaponState &state, int ms)
    {
        ActorWorld &a = *w.actors;
        // (400 units a second faster each fiftieth, from 400, to the most.)
        const int flown = state.loadMs;
        state.loadMs += ms;
        const int speed = flown < 20 ? 400 : (flown < 40 ? 800 : (flown < 60 ? 1200 : kTopSpeed));
        fx to[3];
        for (int k = 0; k < 3; ++k)
            to[k] = state.dentAt[k] + fxTimesMs(state.dentNormal[k] * speed, ms);
        const Trace line = tracePoint(*w.world, state.dentAt, to);
        std::int64_t reach = line.startSolid ? 0 : line.fraction;
        int met = -1;
        for (int i = 0; i < a.count; ++i)
        {
            const ActorState &actor = a.states[i];
            if (!actor.active || actor.ai >= kAiDying || (!(actor.flags & kActorSolid) && sizeIn(a, actor) == kNone))
                continue;
            fx mins[3], maxs[3];
            targetBox(actor, mins, maxs);
            std::int64_t enter;
            if (!lineEntersBox(state.dentAt, to, mins, maxs, enter) || enter >= reach)
                continue;
            // (A great beast's box is the room it moves in: the tip sticks
            // to its body, its hit boxes as it is posed -- the game's
            // STUDIO_TRACE_HITBOX.)
            int group;
            if (isOpForIn(actor.kind, kOpForBeasts) &&
                (!lineHitsHitbox(a, actor, state.dentAt, to, enter, group) || enter >= reach))
                continue;
            reach = enter;
            met = i;
        }
        for (int k = 0; k < 3; ++k)
            state.dentAt[k] += static_cast<fx>((static_cast<std::int64_t>(to[k] - state.dentAt[k]) * reach) >> kFractionShift);
        if (met < 0 && reach >= kFractionOne)
        {
            if (state.loadMs >= kFlyMostMs)
                letGo(w, state);
            return;
        }
        std::uint8_t size = kNone;
        if (met >= 0)
        {
            size = sizeIn(a, a.states[met]);
            state.retryMs = met;
        }
        else
        {
            const fx normal[3] = {line.normal[0] >> (kNormalShift - kFxShift), line.normal[1] >> (kNormalShift - kFxShift),
                                  line.normal[2] >> (kNormalShift - kFxShift)};
            if (grippy(w, state.dentAt, normal, line.mover))
            {
                size = kFixed;
                state.retryMs = line.mover >= 0 ? onMover(line.mover) : kOnWorld;
            }
        }
        if (size == kNone)
        {
            letGo(w, state);
            return;
        }
        state.swingMiss = size;
        state.swingHit = kNew;
        state.loading = kStuck;
        state.idleMs = 0;
    }

    /// Held fast: what it holds is pulled in, or pulls the player; and
    /// bitten, if it is not fixed and the player is up against it.
    inline void hold(LogicWorld &w, PlayerState &player, WeaponState &state, const fx *eye, const fx *forward,
                     bool attack, int ms)
    {
        ActorWorld &a = *w.actors;
        const int target = state.retryMs;
        if (target >= 0 && (target >= a.count || !a.states[target].active))
        {
            letGo(w, state);
            return;
        }
        if (state.swingHit & kNew)
        {
            state.swingHit &= static_cast<std::uint8_t>(~kNew);
            state.anim = "firetravel";
            state.idleMs = kTravelMs;
            heard(w, CommonSound::GrappleImpact);
        }
        // (The other trigger alone: it holds on, and neither pulls nor
        // bites -- the player hangs on it, as they weigh. Held to another
        // player, it lets go: the game's.)
        if (!attack)
        {
            if (target >= 0 && a.shared && a.states[target].kind == static_cast<std::uint8_t>(ActorKind::Player))
                letGo(w, state);
            return;
        }
        if (target >= 0)
        {
            ActorState &held = a.states[target];
            if (state.swingMiss != kFixed)
                centreOf(held, state.dentAt);
            if (state.swingMiss == kSmall)
            {
                for (int k = 0; k < 3; ++k)
                    held.velocity[k] += player.origin[k] - held.pos[k];
                capped(held.velocity);
                if (AiMonster *m = aiFind(a, target); m != nullptr && held.kind != static_cast<std::uint8_t>(ActorKind::Leech))
                    m->inAir = true;
            }
        }
        if (state.swingMiss != kSmall)
        {
            player.grappled.value = 1;
            for (int k = 0; k < 3; ++k)
                player.velocity[k] += state.dentAt[k] - player.origin[k];
            // (Pulled at its fastest, and not steeply up or down -- within
            // 55 degrees of level -- the pull is heard, once.)
            if (capped(player.velocity))
            {
                const std::int64_t length = fxLength(player.velocity);
                const std::int64_t up = player.velocity[2] < 0 ? -player.velocity[2] : player.velocity[2];
                if (up * kFxOne > length * 3355) // (sin 55 degrees, Q12)
                {
                    state.swingHit &= static_cast<std::uint8_t>(~kPulling);
                }
                else if (!(state.swingHit & kPulling))
                {
                    state.swingHit |= kPulling;
                    heard(w, CommonSound::GrapplePull);
                }
            }
            else
            {
                state.swingHit &= static_cast<std::uint8_t>(~kPulling);
            }
        }
        // The bite: what can be held, there in front of the player's face
        // (a line, then the head's box), every half a second.
        state.pumpMs += ms;
        if (state.swingMiss == kFixed || state.pumpMs < kBiteMs)
            return;
        const fx end[3] = {eye[0] + forward[0] * kBiteReach, eye[1] + forward[1] * kBiteReach,
                           eye[2] + forward[2] * kBiteReach};
        const Trace wall = tracePoint(*w.world, eye, end);
        std::int64_t nearest = wall.startSolid ? 0 : wall.fraction;
        int bit = -1;
        for (int i = 0; i < a.count; ++i)
        {
            const ActorState &actor = a.states[i];
            if (!actor.active || sizeIn(a, actor) == kNone)
                continue;
            std::int64_t enter;
            if (isOpForIn(actor.kind, kOpForBeasts))
            {
                // (A great beast is bitten where its body is, as it is
                // posed, within the reach and the player's half again.)
                const fx far[3] = {eye[0] + forward[0] * (kBiteReach + 16), eye[1] + forward[1] * (kBiteReach + 16),
                                   eye[2] + forward[2] * (kBiteReach + 16)};
                int group;
                if (bit < 0 && lineHitsHitbox(a, actor, eye, far, enter, group))
                    bit = i;
                continue;
            }
            fx mins[3], maxs[3];
            targetBox(actor, mins, maxs);
            // (Or the box the player is stopped by, where that is bigger --
            // the port's, from its model: they are up against it there.)
            const SolidBox *solid = a.boxes != nullptr && a.boxes[i].active ? &a.boxes[i] : nullptr;
            for (int k = 0; k < 3; ++k)
            {
                if (solid != nullptr)
                {
                    mins[k] = solid->mins[k] < mins[k] ? solid->mins[k] : mins[k];
                    maxs[k] = solid->maxs[k] > maxs[k] ? solid->maxs[k] : maxs[k];
                }
                mins[k] -= fxFromInt(k == 2 ? 18 : 16);
                maxs[k] += fxFromInt(k == 2 ? 18 : 16);
            }
            if (lineEntersBox(eye, end, mins, maxs, enter) && enter <= nearest)
            {
                nearest = enter;
                bit = i;
            }
        }
        if (bit < 0)
            return;
        state.pumpMs = 0;
        const int damage = skillOpfor(skillLevelOf(w)).plrGrapple;
        fx at[3];
        centreOf(a.states[bit], at);
        monsterHurt(w, bit, damage, false, kHitBody, kDmgClub | kDmgAlwaysGib, kAiPlayer, eye);
        bleed(w, bit, at, forward, damage);
        state.seed = state.seed * 1664525u + 1013904223u;
        const std::uint32_t r = (state.seed >> 8) % 3;
        heard(w, r == 0 ? CommonSound::BarnacleChew : (r == 1 ? CommonSound::BarnacleChew2 : CommonSound::BarnacleChew3),
              127);
    }

    inline std::uint32_t tick(LogicWorld &w, PlayerState &player, WeaponState &state, const fx *eye, const fx *forward,
                              const fx *right, const fx *up, bool attack, bool second, int ms)
    {
        if (w.actors == nullptr || w.world == nullptr)
            return 0;
        std::uint32_t did = 0;
        if (state.loading != kOff)
        {
            // Let go of both triggers, it is let go.
            if (!attack && !second)
            {
                letGo(w, state);
                return 0;
            }
            aiWeaponVolume(w, 450);
            if (state.loading == kCharge && attack && (state.loadMs -= ms) <= 0)
            {
                // Out it goes, from beside the gun, along the view (unless
                // the eyes are in a wall: then it waits to be let go).
                state.loadMs = 1 << 30;
                if (tracePoint(*w.world, eye, eye).startSolid)
                    return 0;
                for (int k = 0; k < 3; ++k)
                {
                    state.dentAt[k] = eye[k] + forward[k] * 16 + right[k] * 8 - up[k] * 8;
                    state.dentNormal[k] = forward[k];
                }
                state.loading = kFlying;
                state.loadMs = 0;
                state.pumpMs = 0;
                state.dentMs = 0;
                state.anim = "firewaiting";
                state.idleMs = kWaitingMs;
                heard(w, CommonSound::GrapplePull);
                did = kWeaponFired;
            }
            if (state.loading == kFlying && attack)
                fly(w, state, ms);
            if (state.loading == kStuck)
                hold(w, player, state, eye, forward, attack, ms);
            if (state.loading == kFlying || state.loading == kStuck)
            {
                tongue(*w.actors, state.dentAt, eye, true);
                // (Its clip kept up: waiting while the tip flies, the pull
                // once stuck.)
                if ((state.idleMs -= ms) <= 0)
                {
                    state.anim = state.loading == kFlying ? "firewaiting" : "firetravel";
                    state.idleMs = state.loading == kFlying ? kWaitingMs : kTravelMs;
                }
            }
            return did;
        }
        if (attack && state.cooldownMs <= 0)
        {
            state.loading = kCharge;
            state.loadMs = kShootMs;
            state.swingHit = 0;
            state.anim = "fire";
            state.idleMs = 0;
            heard(w, CommonSound::GrappleFire);
            aiWeaponVolume(w, 450);
            return 0;
        }
        // Nothing doing: one of its idles, now and then the cough.
        if (!attack && !second && (state.idleMs -= ms) <= 0)
        {
            state.seed = state.seed * 1664525u + 1013904223u;
            const std::uint32_t r = (state.seed >> 8) % 100;
            if (r < 50)
            {
                state.anim = "longidle";
                state.idleMs = 10000;
            }
            else if (r >= 95)
            {
                state.anim = "cough";
                state.idleMs = 4600;
                heard(w, CommonSound::GrappleCough, 127, 100);
            }
            else
            {
                state.anim = "breathe";
                state.idleMs = 2566;
            }
        }
        return 0;
    }
} // namespace hldata::opfor::grapple

namespace hldata::opfor::sniper
{
    // The sniper rifle (the game's CSniperRifle, the M40A1): five 7.62
    // rounds, one each two seconds, true where it is aimed; its sight on the
    // other trigger. Its state:
    //   Arsenal::of[kOfSniperClip]  what is in it; of[kOf762] the rest
    //   Arsenal::zoomed             its sight is up (as the crossbow's)
    //   loading 2, loadMs           a reload: the rounds in 2.324 s on
    //   loading 3                   ... from empty: the bolt worked once the
    //                               triggers are let go (the game's
    //                               WeaponIdle, m_bReloading)
    inline constexpr int kHolds = 5;

    inline std::uint32_t tick(LogicWorld &w, PlayerState &player, WeaponState &state, const fx *eye, const fx *forward,
                              const fx *right, const fx *up, bool attack, bool second, bool reload, int ms)
    {
        Arsenal *ars = player.arsenal;
        if (ars == nullptr || w.world == nullptr)
            return 0;
        std::int16_t &clip = ars->of[kOfSniperClip];
        std::int16_t &spare = ars->of[kOf762];
        std::uint32_t did = 0;
        auto chance = [&]() -> std::uint32_t
        {
            state.seed = state.seed * 1664525u + 1013904223u;
            return state.seed >> 8;
        };
        if (!attack)
            state.clicked = false;
        // A reload under way: nothing else till the rounds are in.
        if (state.loading == 2)
        {
            if ((state.loadMs -= ms) > 0)
                return did;
            const int take = kHolds - clip < spare ? kHolds - clip : spare;
            const bool empty = clip == 0;
            clip = static_cast<std::int16_t>(clip + take);
            spare = static_cast<std::int16_t>(spare - take);
            state.loading = empty ? 3 : 0;
        }
        // ... from empty, the bolt worked, the triggers let go.
        if (state.loading == 3 && !attack && !second)
        {
            state.loading = 0;
            state.anim = "reload2";
        }
        // The other trigger: the sight up, or down, heard; half a second
        // between.
        if (second && state.secondMs <= 0)
        {
            ars->zoomed = ars->zoomed ? 0 : 1;
            eagle::say(w, CommonSound::SniperZoom);
            state.secondMs = 500;
        }
        // A reload takes the sight down: from empty its first half, the
        // rounds in, and the bolt; else the other, the rounds in and done.
        auto startReload = [&]() -> bool
        {
            if (clip >= kHolds || spare <= 0)
                return false;
            ars->zoomed = 0;
            state.anim = clip > 0 ? "reload3" : "reload1";
            state.loading = 2;
            state.loadMs = 2324;
            state.cooldownMs = clip > 0 ? 2324 : 4102;
            state.secondMs = 2324;
            state.idleMs = 4102;
            return true;
        };
        if (reload && state.loading == 0 && startReload())
            return did | kWeaponReload;
        if (attack && state.cooldownMs <= 0)
        {
            // Under water: a click, and a second's wait. Empty: a click.
            if (player.waterLevel == 3 || clip <= 0)
            {
                if (!state.clicked)
                    eagle::say(w, CommonSound::Click);
                state.clicked = true;
                if (player.waterLevel == 3)
                    state.cooldownMs = 1000;
                return did;
            }
            --clip;
            if (w.heard != nullptr)
                w.heard->add(CommonSound::SniperFire, nullptr, 115 + static_cast<int>(chance() % 13), 0,
                             98 + static_cast<int>(chance() % 4));
            if (w.actors != nullptr)
            {
                for (int i = 0; i < 3; ++i)
                    w.actors->noise[i] = eye[i];
                w.actors->noiseMs = 400;
                fx at[3];
                for (int i = 0; i < 3; ++i)
                    at[i] = eye[i] + forward[i] * 30 + right[i] * 6 - up[i] * 5;
                effectAdd(*w.actors, kEffectMuzzle, at, nullptr, 0, 50);
            }
            // (No spread: where the autoaim's two degrees put it.)
            fx aimed[3];
            autoaim(w, player, eye, forward, right, up, 143, aimed); // (AUTOAIM_2DEGREES)
            const bool hit = fireLine(w, player, eye, aimed, 8192, skillOpfor(skillLevelOf(w)).plr762Bullet, true, true,
                                      nullptr, -1, nullptr, kDmgGeneric, false, true);
            aiWeaponVolume(w, kQuietGunVolume);
            state.cooldownMs = 2000;
            state.idleMs = 2000;
            state.anim = clip > 0 ? "fire" : "firelastround";
            return did | kWeaponFired | (hit ? kWeaponHit : 0u);
        }
        // Empty, the triggers let go and the bolt done: it reloads by itself.
        if (!attack && !second && clip == 0 && state.loading == 0 && state.cooldownMs <= 0 && startReload())
            return did | kWeaponReload;
        // Nothing doing: its slow idle, the other with none in it.
        if (!attack && !second && state.loading == 0 && (state.idleMs -= ms) <= 0)
        {
            state.anim = clip != 0 ? "slowidle" : "slowidle2";
            state.idleMs = 4348;
        }
        return did;
    }
} // namespace hldata::opfor::sniper

namespace hldata::opfor::penguin
{
    // The penguin (the game's CPenguin): let go a little way ahead, it hunts
    // and bites as a snark (HlMonsters.hpp, kShotPenguin) and after 15 s
    // goes off as a hand grenade, harder for each bite. Three to a nest,
    // nine at most (Arsenal::of[kOfPenguins]); the last let go, the hand
    // is empty. Slower than the snark: the next 1.9 s after a throw, the
    // hand's next (another taken out, or none left) 0.8 s after it, if
    // the trigger is let go.
    inline constexpr int kThrowMs = 1900, kAfterMs = 800, kLifeMs = 15000;

    inline std::uint32_t tick(LogicWorld &w, PlayerState &player, WeaponState &state, const fx *forward, bool attack,
                              int ms)
    {
        Arsenal *ars = player.arsenal;
        if (ars == nullptr || w.world == nullptr || w.actors == nullptr)
            return 0;
        std::int16_t &left = ars->of[kOfPenguins];
        auto chance = [&]() -> std::uint32_t
        {
            state.seed = state.seed * 1664525u + 1013904223u;
            return state.seed >> 8;
        };
        // None left, and no throw to finish: nothing left to hold.
        if (left <= 0 && state.loading == 0)
        {
            takeWeapon(player, kWeaponPenguin);
            player.inv.current = weaponBest(player, kWeaponPenguin);
            return kWeaponDrawn;
        }
        if (attack && state.cooldownMs <= 0 && left > 0)
        {
            // Where the game lets it go: along a line from 20 ahead of where
            // the player stands (crouched, 18 higher) to 64 ahead, as they
            // look; a quarter of the way along at least.
            fx from[3], to[3];
            for (int i = 0; i < 3; ++i)
            {
                const fx origin = player.origin[i] + (i == 2 && player.ducked ? fxFromInt(18) : 0);
                from[i] = origin + forward[i] * 20;
                to[i] = origin + forward[i] * 64;
            }
            const Trace line = tracePoint(*w.world, from, to);
            if (line.startSolid || line.fraction <= kFractionOne / 4)
                return 0;
            // (It moves as a crouched person's box, as the snark: its middle
            // that high over where it is let go, if there is room there.)
            const fx at[3] = {line.endPos[0], line.endPos[1], line.endPos[2] + kCrouchedFeet};
            if (traceAll(*w.world, true, at, at).startSolid)
                return 0;
            fx velocity[3];
            for (int i = 0; i < 3; ++i)
                velocity[i] = forward[i] * 200 + player.velocity[i];
            Projectile *shot = projectileAdd(*w.actors, kShotPenguin, at, velocity, kLifeMs);
            if (shot == nullptr)
                return 0;
            shot->sprite = 0;
            --left;
            if (w.heard != nullptr)
                w.heard->add((chance() & 1) ? CommonSound::SnarkHunt2 : CommonSound::SnarkHunt3, nullptr, 127, 0, 105);
            aiWeaponVolume(w, kQuietGunVolume);
            state.cooldownMs = kThrowMs;
            state.idleMs = kAfterMs;
            state.loading = 1; // (thrown: "up" next, as another is taken out)
            state.anim = "throw";
            return kWeaponFired;
        }
        // (Its idle's time runs on while the next throw waits and while the
        // trigger is held, as the game's m_flTimeWeaponIdle, a time: only
        // what it does waits for the trigger to be let go.)
        if (state.idleMs > 0)
            state.idleMs -= ms;
        if (attack || state.idleMs > 0)
            return 0;
        if (state.loading != 0)
        {
            // The throw done: the last gone, the hand is empty; else
            // another taken out.
            state.loading = 0;
            if (left <= 0)
            {
                takeWeapon(player, kWeaponPenguin);
                player.inv.current = weaponBest(player, kWeaponPenguin);
                return kWeaponDrawn;
            }
            state.anim = "up";
            state.idleMs = 10000 + static_cast<int>(chance() % 5000);
            return 0;
        }
        // Held: its idle, now and then one of its two fidgets.
        const int r = static_cast<int>(chance() % 8);
        state.anim = r < 6 ? "idle1" : (r == 6 ? "fidgetfit" : "fidgetnip");
        state.idleMs = r < 6 ? 3750 : (r == 6 ? 4375 : 5000);
        return 0;
    }
} // namespace hldata::opfor::penguin

namespace hldata::opfor::weapons
{
    /// familyHooks.weaponTick: the one of them in hand.
    inline std::uint32_t tick(LogicWorld &w, PlayerState &player, WeaponState &state, const fx *eye, const fx *forward,
                              const fx *right, const fx *up, bool attack, bool second, bool reload, int ms)
    {
        switch (player.inv.current)
        {
        case kWeaponPipeWrench: return wrench::tick(w, player, state, eye, forward, attack, second, ms);
        case kWeaponKnife:      return knife::tick(w, player, state, eye, forward, attack, second, ms);
        case kWeaponEagle:      return eagle::tick(w, player, state, eye, forward, right, up, attack, second, reload, ms);
        case kWeaponM249:       return m249::tick(w, player, state, eye, forward, right, up, attack, second, reload, ms);
        case kWeaponSniper:     return sniper::tick(w, player, state, eye, forward, right, up, attack, second, reload, ms);
        case kWeaponShock:      return rifle::tick(w, player, state, eye, forward, right, up, attack, ms);
        case kWeaponDisplacer:  return displacer::gunTick(w, player, state, eye, forward, right, up, attack, second, ms);
        case kWeaponSpores:     return spores::tick(w, player, state, eye, forward, right, up, attack, second, reload, ms);
        case kWeaponGrapple:    return grapple::tick(w, player, state, eye, forward, right, up, attack, second, ms);
        case kWeaponPenguin:    return penguin::tick(w, player, state, forward, attack, ms);
        default:                return 0;
        }
    }
} // namespace hldata::opfor::weapons
