#pragma once

// Decay's own weapons in the player's hands (kWeaponDisplacer, kWeaponVorti):
// a tick at a time, handed them by the core's weaponsTick in its game only.
// Its displacer is not Opposing Force's (HlOpforDisplacer.hpp): the ball
// takes nobody away, and the other trigger takes each of the two players to
// a place of their own. Their state is the weapon's own (WeaponState), in
// the fields set afresh whenever another weapon is taken in hand
// (weaponsTickBody's `minded`). Included by HlMonsters.hpp, in its game's
// program (and the host's) only.

namespace hldata::decay
{
    /// How long a place's green fade takes to lift: by this the host knows
    /// it for its own player's, and not one to tell the partner of
    /// (HlCoopGame.hpp).
    inline constexpr int kOwnFadeMs = 501;

    namespace displacer
    {
        inline constexpr int kFlyMs = 10000;
        /// Its ball: this fast; from when it meets something to its going
        /// off; what that hurts for, at its middle, none at its edge.
        inline constexpr fx kSpeed = fxFromInt(500);
        inline constexpr int kLandedMs = 200, kDamage = 250, kReach = 300;
        /// Its lightning, to the walls about it, this often.
        inline constexpr int kArcs = 4, kArcMs = 100, kArcReach = 500;
        inline constexpr std::uint16_t kArcColour = 26 | 31 << 5 | 10 << 10;
        inline constexpr std::uint16_t kRingColour = 23 | 27 << 5 | 31 << 10;
        inline constexpr std::uint16_t kGreen = 31 << 5;
        // The gun's state:
        //   loading 1, loadMs  the trigger was pulled: a tenth of a second
        //   loading 2, loadMs  it winds up, a second, to its ball
        inline constexpr int kBallUranium = 20, kAwayUranium = 60;
        inline constexpr int kPullMs = 100, kWindMs = 1000;
        inline constexpr int kAgainMs = 1500, kAwayAgainMs = 4000, kRefusedMs = 500;

        /// Lightning from `from` to `count` places on the walls about it, by
        /// chance (those that find none within reach are not seen).
        inline void arcs(LogicWorld &w, const fx *from, int count, std::uint16_t colour, int ms)
        {
            for (int n = 0; n < count; ++n)
            {
                fx way[3];
                for (fx &k : way)
                    k = static_cast<fx>(hldata::detail::effectChance(w) % (2 * kFxOne + 1)) - kFxOne;
                const fx length = fxLength(way);
                if (length <= 0)
                    continue;
                fx to[3];
                for (int k = 0; k < 3; ++k)
                    to[k] = from[k] + static_cast<fx>(static_cast<std::int64_t>(way[k]) * fxFromInt(kArcReach) / length);
                const Shot line = traceShot(*w.world, from, to);
                if (line.fraction >= kFractionOne)
                    continue;
                for (int k = 0; k < 3; ++k)
                    to[k] = from[k] + static_cast<fx>((static_cast<std::int64_t>(to[k] - from[k]) * line.fraction) >> kFractionShift);
                effectAdd(*w.actors, kEffectBolt, from, to, 0, ms).colour = colour;
            }
        }

        inline void heard(LogicWorld &w, CommonSound sound, const fx *at)
        {
            if (w.heard != nullptr)
                w.heard->add(sound, at, 127, at != nullptr ? kRadiusMedium : 0);
        }

        /// The ball let go, on its way (not yet landed).
        inline void ball(LogicWorld &w, const fx *from, const fx *velocity)
        {
            if (w.actors == nullptr)
                return;
            if (Projectile *shot = projectileAdd(*w.actors, kShotDisplacer, from, velocity, kFlyMs))
                shot->sprite = 0;
        }

        /// The ball, each frame: on its way, into what it meets; met, it
        /// stands a moment, then goes off all round.
        inline void tick(LogicWorld &w, PlayerState &player, Projectile &shot, int ms)
        {
            ActorWorld &a = *w.actors;
            if (w.world == nullptr)
            {
                shot.active = false;
                return;
            }
            const int was = shot.leftMs;
            shot.leftMs -= ms;
            if (shot.leftMs / kArcMs != was / kArcMs)
                arcs(w, shot.pos, kArcs, kArcColour, kArcMs);
            if (shot.sprite & kDisplacerLanded)
            {
                if (shot.leftMs > 0)
                    return;
                shot.active = false;
                effectAdd(a, kEffectRing, shot.pos, nullptr, kReach, 400).colour = kRingColour;
                radiusDamage(w, player, shot.pos, kDamage, kReach, -1, kDmgSonic | kDmgAlwaysGib);
                return;
            }
            if (shot.leftMs <= 0)
            {
                shot.active = false;
                return;
            }
            fx to[3];
            for (int k = 0; k < 3; ++k)
                to[k] = shot.pos[k] + fxTimesMs(shot.velocity[k], ms);
            const Shot line = traceShot(*w.world, shot.pos, to);
            std::int64_t reach = line.fraction;
            for (int i = 0; i < a.count; ++i)
            {
                const ActorState &actor = a.states[i];
                if (!actor.active || !(actor.flags & kActorSolid) || !canBeHurt(actor.kind) || actor.ai >= kAiDying ||
                    actor.kind == static_cast<std::uint8_t>(ActorKind::Player))
                    continue;
                fx mins[3], maxs[3];
                targetBox(actor, mins, maxs);
                std::int64_t enter;
                if (lineEntersBox(shot.pos, to, mins, maxs, enter) && enter < reach)
                    reach = enter;
            }
            for (int k = 0; k < 3; ++k)
                shot.pos[k] += static_cast<fx>((static_cast<std::int64_t>(to[k] - shot.pos[k]) * reach) >> kFractionShift);
            if (reach >= kFractionOne)
                return;
            for (fx &v : shot.velocity)
                v = 0;
            shot.sprite = kDisplacerLanded;
            shot.leftMs = kLandedMs;
            heard(w, CommonSound::DisplacerTeleport, shot.pos);
        }

        /// The map's place in Xen for the player here (EntityRecord::flags:
        /// which of the two it is for, 0 either); null, none.
        inline const EntityRecord *placeFor(const LogicWorld &w)
        {
            const unsigned mine = w.coop.value.guest != w.coop.value.swapped ? 2 : 1;
            for (std::uint32_t i = 0; w.level != nullptr && i < w.level->entityCount; ++i)
            {
                const EntityRecord &entity = w.level->entities[i];
                if (entity.classId == static_cast<std::uint16_t>(EntityClass::DisplacerXenTarget) &&
                    (entity.flags == 0 || entity.flags == mine))
                    return &entity;
            }
            return nullptr;
        }

        /// The player there: a ball left falling where they were, and green
        /// lightning about where they come out.
        inline bool away(LogicWorld &w, PlayerState &player)
        {
            const EntityRecord *to = placeFor(w);
            if (to == nullptr || w.actors == nullptr)
                return false;
            const fx down[3] = {0, 0, -fxFromInt(150)};
            ball(w, player.origin, down);
            for (int k = 0; k < 3; ++k)
            {
                player.origin[k] = to->origin[k];
                player.velocity[k] = 0;
            }
            player.origin[2] += (player.ducked ? kCrouchedFeet : kStandingFeet) + kFxOne;
            player.onGround = false;
            player.groundMover = -1;
            // (They look the way they did.)
            arcs(w, player.origin, 14, kGreen, 1000);
            heard(w, CommonSound::BeamStart, nullptr);
            heard(w, CommonSound::VoltigoreCharge, nullptr); // (debris/beamstart2)
            w.fadeFrom = true;
            w.fadeMs = 0;
            w.fadeWholeMs = kOwnFadeMs;
            w.fadeHoldMs = 0;
            w.fadeDark = w.fadeLevel = 255;
            w.fadeColour = kGreen;
            w.fading = true;
            return true;
        }

        inline std::uint32_t gunTick(LogicWorld &w, PlayerState &player, WeaponState &state, const fx *eye,
                                     const fx *forward, bool attack, bool second, int ms)
        {
            std::int16_t &uranium = player.arsenal->uranium;
            // (The game's empty click, once a pull.)
            auto refused = [&]()
            {
                if (!state.clicked && w.heard != nullptr)
                    w.heard->add(CommonSound::Click, nullptr, 100, 0);
                state.clicked = true;
            };
            if (!attack && !second)
                state.clicked = false;
            if (state.loading == 1 && (state.loadMs -= ms) <= 0)
            {
                state.loading = 0;
                state.anim = "spinup";
                heard(w, CommonSound::DisplacerSpin, nullptr);
                // (Under water it winds up to nothing.)
                if (player.waterLevel != 3)
                {
                    state.loading = 2;
                    state.loadMs = kWindMs;
                }
            }
            else if (state.loading == 2 && (state.loadMs -= ms) <= 0)
            {
                state.loading = 0;
                if (uranium < kBallUranium)
                {
                    refused();
                    state.anim = "idle1";
                    return 0;
                }
                uranium = static_cast<std::int16_t>(uranium - kBallUranium);
                state.anim = "fire";
                state.idleMs = 1000;
                heard(w, CommonSound::DisplacerFire, nullptr);
                const fx velocity[3] = {fxMul(forward[0], kSpeed), fxMul(forward[1], kSpeed), fxMul(forward[2], kSpeed)};
                ball(w, eye, velocity);
                return kWeaponFired;
            }
            if (state.cooldownMs <= 0 && attack)
            {
                state.loading = 1;
                state.loadMs = kPullMs;
                state.cooldownMs = kAgainMs;
                state.idleMs = kAgainMs;
                return 0;
            }
            if (state.cooldownMs <= 0 && second)
            {
                if (uranium < kAwayUranium)
                {
                    refused();
                    state.cooldownMs = kRefusedMs;
                    return 0;
                }
                state.cooldownMs = kAwayAgainMs;
                if (!away(w, player))
                {
                    refused();
                    return 0;
                }
                uranium = static_cast<std::int16_t>(uranium - kAwayUranium);
                return kWeaponFired | kWeaponSecondary;
            }
            if (state.loading == 0 && state.cooldownMs <= 0 && (state.idleMs -= ms) <= 0)
            {
                state.seed = state.seed * 1664525u + 1013904223u;
                const bool other = ((state.seed >> 8) & 1) != 0;
                state.anim = other ? "idle2" : "idle1";
                state.idleMs = other ? 3000 : 2000;
            }
            return 0;
        }
    } // namespace displacer

    /// An alien slave's own arms (the players of the last mission): its claws
    /// at the trigger, which take from who they tear what they give the one
    /// who strikes; and held on the other, a charge between its hands, let
    /// go as its beam. Its state:
    ///   loading 1, loadMs  charging, for that long
    ///   pumpMs             a swing that met nothing is tried again when
    ///                      this runs out
    ///   swingMiss          which of its swings is next
    namespace vorti
    {
        inline constexpr int kHitMs = 250, kMissMs = 500;
        inline constexpr int kFullMs = 3000, kLeastMs = 1000, kFizzleMs = 10000;
        inline constexpr int kDamage = 60, kGive = 10, kThrough = 10;
        inline constexpr std::uint16_t kColour = 16 | 31 << 5;
        inline constexpr int kChargeVolume = 256, kFireVolume = 450;
        inline constexpr hldata::detail::MeleeSounds kClaws = {
            {CommonSound::ClawStrike, CommonSound::ClawStrike2, CommonSound::ClawStrike3}, 3,
            {CommonSound::ClawMiss, CommonSound::ClawMiss}, true};

        inline void give(PlayerState &player, int health)
        {
            if (player.health > 0 && player.health < 100)
                player.health = player.health + health > 100 ? 100 : player.health + health;
        }

        /// Its two beams, from its hands to `to`: `eye` and `forward` who has them.
        inline void beams(ActorWorld &a, const fx *eye, const fx *right, const fx *up, const fx *to)
        {
            for (int side = -1; side <= 1; side += 2)
            {
                fx from[3];
                for (int k = 0; k < 3; ++k)
                    from[k] = eye[k] + right[k] * 8 * side - up[k] * 10;
                effectAdd(a, kEffectBolt, from, to, 0, 300).colour = kColour;
            }
        }

        /// Whether `at` is within anyone a shot can meet.
        inline bool within(const ActorWorld &a, const fx *at)
        {
            for (int i = 0; i < a.count; ++i)
            {
                if (!roundMeets(a.states[i]))
                    continue;
                fx mins[3], maxs[3];
                targetBox(a.states[i], mins, maxs);
                if (at[0] >= mins[0] && at[0] <= maxs[0] && at[1] >= mins[1] && at[1] <= maxs[1] && at[2] >= mins[2] &&
                    at[2] <= maxs[2])
                    return true;
            }
            return false;
        }

        /// The beam let go: `damage` to each it goes through, to the wall.
        inline void zap(LogicWorld &w, PlayerState &player, const fx *eye, const fx *forward, const fx *right,
                        const fx *up, int damage)
        {
            if (w.world == nullptr || w.actors == nullptr)
                return;
            fx from[3] = {eye[0], eye[1], eye[2]};
            for (int n = 0; n < kThrough; ++n)
            {
                fx reached[3];
                int met = kMetNothing;
                fireLine(w, player, from, forward, 8192, damage, false, true, &met, -1, reached, kDmgBullet);
                if (n == 0)
                    beams(*w.actors, eye, right, up, reached);
                if (met != kMetFlesh && met != kMetKilled)
                    break;
                give(player, kGive);
                // On, from the far side of who it met.
                for (int k = 0; k < 3; ++k)
                    from[k] = reached[k];
                for (int step = 0; step < 32; ++step)
                {
                    for (int k = 0; k < 3; ++k)
                        from[k] += forward[k] * 8;
                    if (!within(*w.actors, from))
                        break;
                }
                if (pointContents(*w.world, from) == kContentsSolid)
                    break;
            }
        }

        inline std::uint32_t tick(LogicWorld &w, PlayerState &player, WeaponState &state, const fx *eye,
                                  const fx *forward, const fx *right, const fx *up, bool attack, bool second, int ms)
        {
            std::uint32_t did = 0;
            auto say = [&](CommonSound sound, int pitch = 100, int volume = 127)
            {
                if (w.heard != nullptr)
                    w.heard->add(sound, nullptr, volume, 0, pitch);
            };
            state.seed = state.seed * 1664525u + 1013904223u;
            const std::uint32_t chance = state.seed >> 8;
            // A blow that lands: its second swing and its third in turn.
            auto landed = [&](int met)
            {
                state.anim = state.swingMiss++ % 2 == 0 ? "attack2hit" : "attack3hit";
                state.cooldownMs = kHitMs;
                state.pumpMs = 0;
                aiWeaponVolume(w, met == kMetFlesh || met == kMetKilled ? kCrowbarBodyHitVolume : kCrowbarWallHitVolume);
                if (met == kMetFlesh || met == kMetKilled)
                    give(player, kCrowbarBlow);
                did |= kWeaponHit;
            };
            if (state.pumpMs > 0 && (state.pumpMs -= ms) <= 0)
            {
                const int met = hldata::detail::crowbarBlow(w, player, state, eye, forward, kCrowbarBlow, kClaws);
                if (met != kMetNothing)
                    landed(met);
            }
            if (attack && state.cooldownMs <= 0)
            {
                static const char *const kMisses[] = {"attack1miss", "attack2", "attack3"};
                state.loading = 0;
                did |= kWeaponFired;
                aiWeaponVolume(w, kFireVolume);
                say(CommonSound::ClawMiss);
                const int met = hldata::detail::crowbarBlow(w, player, state, eye, forward, kCrowbarBlow, kClaws);
                if (met != kMetNothing)
                {
                    landed(met);
                    return did;
                }
                state.anim = kMisses[state.swingMiss++ % 3];
                state.cooldownMs = kMissMs;
                state.pumpMs = 100;
                return did;
            }
            if (state.loading == 1)
            {
                const int before = state.loadMs;
                state.loadMs += ms;
                const bool under = player.waterLevel == 3;
                if (under || state.loadMs >= kFizzleMs)
                {
                    // Lost: under water, or held too long.
                    state.loading = 0;
                    state.anim = "idle1";
                    state.cooldownMs = under ? 500 : 1000;
                    if (!under)
                    {
                        say(CommonSound::Electro4, 80 + static_cast<int>(chance & 63));
                        say(CommonSound::Electro6, 75 + static_cast<int>((chance >> 6) & 63));
                    }
                    return did;
                }
                if (second || state.loadMs < kLeastMs)
                {
                    if (before < kLeastMs && state.loadMs >= kLeastMs)
                        state.anim = "charge_loop";
                    // (It whines higher as it grows, till it is full.)
                    if (state.loadMs / 400 != before / 400)
                        say(CommonSound::VortiCharge, state.loadMs >= kFullMs ? 250 : 100 + state.loadMs * 150 / kFullMs);
                    aiWeaponVolume(w, kChargeVolume);
                    return did;
                }
                state.loading = 0;
                const int damage = state.loadMs >= kFullMs ? kDamage : kDamage * state.loadMs / kFullMs;
                state.anim = "zap";
                state.idleMs = 2000;
                state.cooldownMs = ms;
                aiWeaponVolume(w, kFireVolume);
                say(CommonSound::Electro4, 85 + static_cast<int>(chance & 31), 64 + damage * 127 / 400);
                zap(w, player, eye, forward, right, up, damage);
                return did | kWeaponFired | kWeaponSecondary;
            }
            if (second && state.cooldownMs <= 0)
            {
                if (player.waterLevel == 3)
                {
                    if (!state.clicked)
                        say(CommonSound::Click, 100, 100);
                    state.clicked = true;
                    state.cooldownMs = 500;
                    return did;
                }
                state.loading = 1;
                state.loadMs = 0;
                state.pumpMs = 0;
                state.anim = "charge";
                aiWeaponVolume(w, kChargeVolume);
                say(CommonSound::VortiCharge, 110);
                return did;
            }
            if (!attack && !second)
                state.clicked = false;
            if (state.cooldownMs <= 0 && (state.idleMs -= ms) <= 0)
            {
                state.anim = (chance & 1) != 0 ? "idle1" : "idle2";
                state.idleMs = (chance & 1) != 0 ? 2400 : 4060;
            }
            return did;
        }
    } // namespace vorti

    /// One of them in hand, a tick: what weaponsTick says it did.
    inline std::uint32_t weaponTick(LogicWorld &w, PlayerState &player, WeaponState &state, const fx *eye,
                                    const fx *forward, const fx *right, const fx *up, bool attack, bool second, int ms)
    {
        if (player.arsenal == nullptr || w.world == nullptr)
            return 0;
        if (player.inv.current == kWeaponDisplacer)
            return displacer::gunTick(w, player, state, eye, forward, attack, second, ms);
        if (player.inv.current == kWeaponVorti)
            return vorti::tick(w, player, state, eye, forward, right, up, attack, second, ms);
        return 0;
    }
} // namespace hldata::decay
