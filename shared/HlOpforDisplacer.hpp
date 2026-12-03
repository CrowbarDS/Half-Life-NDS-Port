#pragma once

// The displacer's ball (kShotDisplacer: the game's CDisplacerBall), which
// the displacer and Opposing Force's gun with no one at it
// (env_blowercannon, weaptype 4) fire. The opfor family's: included by
// HlOpfor.hpp.
//
// It flies straight at 500 units a second until it meets something. On its
// way, from a fifth of a second after it is let go, it throws an arc each
// side of it twenty times a second, as an alien slave's charge runs over
// its arms: to the nearest of what is about, up to 512 units off; what can
// be hurt that one meets is jolted.
//
// Where it meets something it stops and a ring goes out from it. The player
// it meets (only one it was not fired by) is taken to where the map starts
// them; a monster of the kinds it takes, killed where it stands and gone
// half a second later. Then it goes off, all round: the displacer's damage,
// as far as its radius.

namespace hldata::opfor::displacer
{
    inline constexpr fx kSpeed = fxFromInt(500);
    /// The longest it flies (the game's flies till it meets something).
    inline constexpr int kFlyMs = 10000;
    /// Its arcs: from this long after it is let go, this often.
    inline constexpr int kArmsFromMs = 200, kArmsEveryMs = 50;
    /// Met: this long till it goes off, and this long before that what it
    /// took is gone (the game's 0.5 and 0.2).
    inline constexpr int kLandedMs = 700, kTakenGoneMs = 200;
    /// Its `sprite`: met (its `leftMs` is then its time to go off);
    /// fired by the player; and one more than the monster it took.
    inline constexpr std::uint16_t kLanded = 0x8000, kThePlayers = 0x4000, kTaken = 0x0FFF;
    /// The arcs' colour where they meet nothing that can be hurt (the
    /// game's 96 128 16, at its brightest).
    inline constexpr std::uint16_t kArcColour = 23 | 31 << 5 | 4 << 10;
    /// The ring's (disp_ring's, white).
    inline constexpr std::uint16_t kRingColour = 24 | 31 << 5 | 24 << 10;

    /// What it takes away (the game's list): the living things of the
    /// three games but the great ones.
    inline bool takes(std::uint8_t kind)
    {
        switch (static_cast<ActorKind>(kind))
        {
        case ActorKind::Rat:
        case ActorKind::BabyCrab:
        case ActorKind::Cockroach:
        case ActorKind::Headcrab:
        case ActorKind::Leech:
        case ActorKind::Controller:
        case ActorKind::Slave:
        case ActorKind::Guard:
        case ActorKind::Bullsquid:
        case ActorKind::Scientist:
        case ActorKind::Houndeye:
        case ActorKind::Assassin:
        case ActorKind::MaleAssassin:
        case ActorKind::Grunt:
        case ActorKind::GruntAlly:
        case ActorKind::MedicAlly:
        case ActorKind::TorchAlly:
        case ActorKind::Otis:
        case ActorKind::PitDrone:
        case ActorKind::Zombie:
        case ActorKind::AlienGrunt:
        case ActorKind::Gonome:
        case ActorKind::Ichthyosaur:
        case ActorKind::ShockTrooper:
        case ActorKind::ShockRoach:
        case ActorKind::Snark:
            return true;
        default:
            return false;
        }
    }

    /// A ball from `from`, along `way` (any length, not 0).
    inline Projectile *fire(ActorWorld &a, const fx *from, const fx *way, bool players)
    {
        const fx length = fxLength(way);
        if (length <= 0)
            return nullptr;
        fx velocity[3];
        for (int k = 0; k < 3; ++k)
            velocity[k] = static_cast<fx>((static_cast<std::int64_t>(way[k]) * kSpeed) / length);
        Projectile *shot = projectileAdd(a, kShotDisplacer, from, velocity, kFlyMs);
        if (shot != nullptr)
            shot->sprite = players ? kThePlayers : 0;
        return shot;
    }

    namespace detail
    {
        inline std::int16_t attackerOf(const Projectile &shot)
        {
            return (shot.sprite & kThePlayers) ? kAiPlayer : kAiNone;
        }

        /// UTIL_MakeAimVectors of the way it goes (it has no roll).
        inline void aim(const fx *velocity, fx *forward, fx *right, fx *up)
        {
            const fx length = fxLength(velocity);
            for (int k = 0; k < 3; ++k)
                forward[k] = length > 0 ? static_cast<fx>((static_cast<std::int64_t>(velocity[k]) << kFxShift) / length)
                                        : (k == 0 ? kFxOne : 0);
            const fx flat[3] = {forward[1], -forward[0], 0};
            const fx across = fxLength(flat);
            right[0] = across > 0 ? static_cast<fx>((static_cast<std::int64_t>(flat[0]) << kFxShift) / across) : 0;
            right[1] = across > 0 ? static_cast<fx>((static_cast<std::int64_t>(flat[1]) << kFxShift) / across) : -kFxOne;
            right[2] = 0;
            up[0] = fxMul(right[1], forward[2]) - fxMul(right[2], forward[1]);
            up[1] = fxMul(right[2], forward[0]) - fxMul(right[0], forward[2]);
            up[2] = fxMul(right[0], forward[1]) - fxMul(right[1], forward[0]);
        }

        /// ArmBeam: from beside it, to the nearest of three tries up to 512
        /// off; a white arc to what it meets that can be hurt (jolted, 25
        /// within 15 units of where it was met), a green one to the world.
        inline void arm(LogicWorld &w, PlayerState &player, const Projectile &shot, int side)
        {
            ActorWorld &a = *w.actors;
            fx forward[3], right[3], up[3];
            aim(shot.velocity, forward, right, up);
            fx src[3];
            for (int k = 0; k < 3; ++k)
                src[k] = shot.pos[k] + forward[k] * 32 + right[k] * 16 * side + up[k] * 36;
            fx best[3] = {0, 0, 0};
            std::int64_t reach = kFractionOne;
            int struck = -1;
            for (int i = 0; i < 3; ++i)
            {
                const auto across = static_cast<int>(hldata::detail::effectChance(w) % 1001);
                const int high = static_cast<int>(hldata::detail::effectChance(w) % 2001) - 1000;
                fx to[3];
                for (int k = 0; k < 3; ++k)
                    to[k] = src[k] + static_cast<fx>((static_cast<std::int64_t>(right[k]) * side * across +
                                                      static_cast<std::int64_t>(up[k]) * high) * 512 / 1000);
                const Shot line = traceShot(*w.world, src, to);
                std::int64_t near = line.fraction;
                int who = -1;
                for (int n = 0; n < a.count; ++n)
                {
                    const ActorState &actor = a.states[n];
                    if (!actor.active || !canBeHurt(actor.kind) || actor.ai >= kAiDying)
                        continue;
                    fx mins[3], maxs[3];
                    targetBox(actor, mins, maxs);
                    std::int64_t enter;
                    if (lineEntersBox(src, to, mins, maxs, enter) && enter < near)
                    {
                        near = enter;
                        who = n;
                    }
                }
                if (player.health > 0 && !(shot.sprite & kThePlayers))
                {
                    const fx tall = player.ducked ? kCrouchedFeet : kStandingFeet;
                    const fx wide = fxFromInt(16);
                    const fx lo[3] = {player.origin[0] - wide, player.origin[1] - wide, player.origin[2] - tall};
                    const fx hi[3] = {player.origin[0] + wide, player.origin[1] + wide, player.origin[2] + tall};
                    std::int64_t enter;
                    if (lineEntersBox(src, to, lo, hi, enter) && enter < near)
                    {
                        near = enter;
                        who = a.count; // (the player)
                    }
                }
                if (near < reach)
                {
                    reach = near;
                    struck = who;
                    for (int k = 0; k < 3; ++k)
                        best[k] = src[k] + static_cast<fx>((static_cast<std::int64_t>(to[k] - src[k]) * near) >> kFractionShift);
                }
            }
            if (reach >= kFractionOne)
                return; // nothing near enough
            Effect &arc = effectAdd(a, kEffectBolt, best, shot.pos, struck >= 0 ? 1 : 0, 200);
            if (struck < 0)
                arc.colour = kArcColour;
            else
                radiusDamage(w, player, best, 25, 15, -1, kDmgEnergyBeam, attackerOf(shot));
        }

        /// The player it met: to where the map starts them (its first
        /// info_player_start), facing as that does.
        inline void playerAway(LogicWorld &w, PlayerState &player)
        {
            const LevelView *level = w.level;
            for (std::uint32_t i = 0; level != nullptr && i < level->entityCount; ++i)
            {
                const EntityRecord &entity = level->entities[i];
                if (entity.classId != static_cast<std::uint16_t>(EntityClass::InfoPlayerStart))
                    continue;
                for (int k = 0; k < 3; ++k)
                {
                    player.origin[k] = entity.origin[k];
                    player.velocity[k] = 0;
                }
                player.origin[2] += kFxOne;
                player.onGround = false;
                player.groundMover = -1;
                w.faceSet = true;
                w.faceYaw = entity.angles[1];
                if (w.heard != nullptr)
                    w.heard->add(CommonSound::DisplacerSelf, nullptr, 127, 0);
                return;
            }
        }

        /// A monster it took, gone (as a killtarget takes it).
        inline void takenGone(LogicWorld &w, int index)
        {
            ActorWorld &a = *w.actors;
            ActorState &actor = a.states[index];
            if (!actor.active || actor.ai < kAiDying)
                return; // (it lived, or is gone already)
            if (actor.script >= 0 && actor.script < w.recordCount)
                w.states[actor.script].dead = true;
            aiSquadLeave(a, index);
            actor.active = false;
            actorPlaceBox(a, index);
        }

        /// Met `struck` (-1 the world, a.count the player): it stops, rings,
        /// and takes what it can.
        inline void land(LogicWorld &w, PlayerState &player, Projectile &shot, int struck)
        {
            ActorWorld &a = *w.actors;
            for (int k = 0; k < 3; ++k)
                shot.velocity[k] = 0;
            shot.sprite = static_cast<std::uint16_t>((shot.sprite & kThePlayers) | kLanded);
            shot.leftMs = kLandedMs;
            if (w.heard != nullptr)
                w.heard->add(CommonSound::DisplacerImpact, shot.pos, 115, kRadiusMedium);
            effectAdd(a, kEffectRing, shot.pos, nullptr, 284, 300).colour = kRingColour;
            if (struck == a.count)
            {
                playerAway(w, player);
            }
            else if (struck >= 0 && takes(a.states[struck].kind))
            {
                ActorState &actor = a.states[struck];
                monsterHurt(w, struck, 30000, false, kHitBody, kDmgEnergyBeam | kDmgNeverGib, attackerOf(shot), shot.pos);
                if (actor.active && actor.ai >= kAiDying)
                    shot.sprite = static_cast<std::uint16_t>(shot.sprite | ((struck + 1) & kTaken));
            }
        }
    } // namespace detail

    /// Each frame: on its way, its arcs, into what it meets; met, what it
    /// took gone, then off it goes.
    inline void tick(LogicWorld &w, PlayerState &player, Projectile &shot, int ms)
    {
        ActorWorld &a = *w.actors;
        if (w.world == nullptr)
        {
            shot.active = false;
            return;
        }
        if (shot.sprite & kLanded)
        {
            const int was = shot.leftMs;
            shot.leftMs -= ms;
            const int taken = (shot.sprite & kTaken) - 1;
            if (was > kTakenGoneMs && shot.leftMs <= kTakenGoneMs && taken >= 0 && taken < a.count)
                detail::takenGone(w, taken);
            if (shot.leftMs > 0)
                return;
            shot.active = false;
            if (w.heard != nullptr)
                w.heard->add(CommonSound::DisplacerTeleport, shot.pos, 127, kRadiusLarge);
            const SkillOpfor &skill = skillOpfor(skillLevelOf(w));
            radiusDamage(w, player, shot.pos, skill.plrDisplacerOther, skill.plrDisplacerRadius, -1,
                         kDmgBlast | kDmgAlwaysGib, detail::attackerOf(shot));
            return;
        }
        // Its arcs, each twentieth of a second from a fifth after it is let go.
        const int flown = kFlyMs - shot.leftMs, then = flown + ms;
        if (then >= kArmsFromMs &&
            (flown < kArmsFromMs || (then - kArmsFromMs) / kArmsEveryMs != (flown - kArmsFromMs) / kArmsEveryMs))
        {
            detail::arm(w, player, shot, -1);
            detail::arm(w, player, shot, 1);
        }
        if ((shot.leftMs -= ms) <= 0)
        {
            shot.active = false;
            return;
        }
        fx to[3];
        for (int k = 0; k < 3; ++k)
            to[k] = shot.pos[k] + fxTimesMs(shot.velocity[k], ms);
        const Shot line = traceShot(*w.world, shot.pos, to);
        std::int64_t reach = line.fraction;
        int struck = -1;
        for (int i = 0; i < a.count; ++i)
        {
            const ActorState &actor = a.states[i];
            if (!actor.active || !(actor.flags & kActorSolid) || !canBeHurt(actor.kind) || actor.ai >= kAiDying)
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
        if (player.health > 0 && !(shot.sprite & kThePlayers))
        {
            const fx tall = player.ducked ? kCrouchedFeet : kStandingFeet;
            const fx wide = fxFromInt(16);
            const fx lo[3] = {player.origin[0] - wide, player.origin[1] - wide, player.origin[2] - tall};
            const fx hi[3] = {player.origin[0] + wide, player.origin[1] + wide, player.origin[2] + tall};
            std::int64_t enter;
            if (lineEntersBox(shot.pos, to, lo, hi, enter) && enter < reach)
            {
                reach = enter;
                struck = a.count; // (the player)
            }
        }
        for (int k = 0; k < 3; ++k)
            shot.pos[k] += static_cast<fx>((static_cast<std::int64_t>(to[k] - shot.pos[k]) * reach) >> kFractionShift);
        if (struck >= 0 || line.fraction < kFractionOne)
            detail::land(w, player, shot, struck);
    }
} // namespace hldata::opfor::displacer
