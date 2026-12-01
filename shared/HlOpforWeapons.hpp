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
    // one of its two that land in place of it when it does.
    inline constexpr hldata::detail::MeleeSounds kSounds = {
        {CommonSound::KnifeFlesh1, CommonSound::KnifeFlesh2, CommonSound::KnifeFlesh1}, 2,
        {CommonSound::KnifeWall1, CommonSound::KnifeWall2}, true};
    inline constexpr const char *kSwings[] = {"attack1miss", "attack2", "attack3"};
    inline constexpr const char *kHits[] = {"attack2hit", "attack3hit"};

    inline std::uint32_t tick(LogicWorld &w, PlayerState &player, WeaponState &state, const fx *eye, const fx *forward,
                              bool attack, bool, int ms)
    {
        std::uint32_t did = 0;
        const int whole = skillOpfor(skillLevelOf(w)).plrKnife;
        // (A swing that met nothing, a tenth of a second on: it may land.)
        if (state.loadMs > 0 && (state.loadMs -= ms) <= 0)
        {
            const int met = hldata::detail::crowbarBlow(w, player, state, eye, forward, whole, kSounds);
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
        const int met = hldata::detail::crowbarBlow(w, player, state, eye, forward, whole, kSounds);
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

namespace hldata::opfor::weapons
{
    /// familyHooks.weaponTick: the one of them in hand.
    inline std::uint32_t tick(LogicWorld &w, PlayerState &player, WeaponState &state, const fx *eye, const fx *forward,
                              bool attack, bool second, int ms)
    {
        switch (player.inv.current)
        {
        case kWeaponPipeWrench: return wrench::tick(w, player, state, eye, forward, attack, second, ms);
        case kWeaponKnife:      return knife::tick(w, player, state, eye, forward, attack, second, ms);
        default:                return 0;
        }
    }
} // namespace hldata::opfor::weapons
