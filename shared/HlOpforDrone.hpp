#pragma once

// Race X's pit drone (monster_pitdrone, ActorKind::PitDrone: the game's
// CPitdrone, a copy of the bullsquid): it hunts, eats and hops as the
// bullsquid does (HlAiMonsters.hpp's schedules), but bites and whips from
// closer, never swerves when shot, and spits spikes in place of acid. The
// opfor family's: included by HlOpfor.hpp.
//
// Its spikes are the six on its head (pit_drone.mdl's group 1: 1 all six,
// each one more a spike fewer, 6 the last, 0 none), and it fires only those
// it has. As the Unified SDK has it, the map's "initammo" is how many it
// starts with (none set: none); with none it runs for cover from what it
// fights, faces it and grows six more -- or grows them where it stands, if
// it finds no cover. ("noshoot", which some of the maps give, is read by
// nothing.)
//
// A spike (kShotPitSpike: CPitdroneSpike) flies straight at 900 units a
// second, aimed at its enemy's eyes and up to a twentieth off (only ever
// low); what it meets takes the drone's spit damage, and the world keeps
// it, stuck in, for a minute and a half.

namespace hldata::opfor::pitdrone
{
    inline constexpr int kSpit = 1, kBite = 2, kTailWhip = 4, kHop = 5, kThrow = 6, kReload = 7;

    // Its group of spikes (the body: the model's first group has one part).
    inline constexpr std::uint8_t kSpikesNone = 0;
    inline constexpr std::uint8_t kSpikesAll = 1;
    inline constexpr std::uint8_t kSpikesLast = 6;

    // A spike's flight: as long as the shock bolt's at most (the game's flies
    // till it meets something); its box 4 units each way.
    inline constexpr fx kSpikeSpeed = fxFromInt(900);
    inline constexpr int kSpikeFlyMs = 5000;
    inline constexpr fx kSpikeHalf = fxFromInt(4);
    /// How long one stays in the wall (SUB_FadeOut after 90 s) ...
    inline constexpr int kSpikeStuckMs = 90000;
    /// ... and how many may: the projectiles are few (kMaxProjectiles), and
    /// the oldest goes for a new one past these.
    inline constexpr int kSpikesStuckMost = 4;

    // Its fields of AiMonster: m_flNextSpikeTime in time2 (a bullsquid's next
    // spit), m_flNextEatTime in time3.
    inline std::int32_t &nextSpike(AiCtx &c) { return c.m.time2; }
    inline std::int32_t &nextEat(AiCtx &c) { return c.m.time3; }

    enum : std::uint8_t
    {
        kSchedCoverAndReload = bullsquid::kSchedWallow + 1,
    };

    // SCHED_PITDRONE_COVER_AND_RELOAD. (Its fail schedule is the game's
    // ACT_MELEE_ATTACK1, 30 -- which as a schedule is SCHED_RELOAD: it grows
    // its spikes where it stands.)
    inline constexpr AiTask tlHideReload[] = {
        {kTaskStopMoving, 0},
        {kTaskSetFailSchedule, kSchedReload},
        {kTaskFindCoverFromEnemy, 0},
        {kTaskRunPath, 0},
        {kTaskWaitForMovement, 0},
        {kTaskRemember, static_cast<std::int32_t>(kMemoryInCover)},
        {kTaskFaceEnemy, 0},
        {kTaskPlaySequence, kActReload},
    };
    inline constexpr AiSchedule slHideReload = {tlHideReload, 8, kCondHeavyDamage | kCondHearSound, kSoundDanger,
                                                "PitdroneHideReload"};

    /// Its kind's own (the game's always marks them its allies).
    inline int relationship(AiCtx &c, std::int16_t target, int base)
    {
        return hldata::detail::aiIsKind(c, target, ActorKind::PitDrone) ? kRelAlly : base;
    }

    /// The spikes: only with one on its head, never on the run from far
    /// off, and not at what is close, far above or far below.
    inline bool checkRange1(AiCtx &c, fx dot, fx dist)
    {
        if (c.me.body == kSpikesNone || (aiIsMoving(c) && dist >= fxFromInt(512)))
            return false;
        if (dist > fxFromInt(128) && dist <= fxFromInt(784) && dot >= fxDot(0.5) && c.ai.now >= nextSpike(c))
        {
            AiTarget t;
            if (aiTargetOf(c.w, c.player, c.m.enemy, t))
            {
                const fx dz = c.me.pos[2] - t.origin[2];
                if (dz > fxFromInt(256) || dz < -fxFromInt(256))
                    return false;
            }
            nextSpike(c) = c.ai.now + (aiIsMoving(c) ? 5000 : 500);
            return true;
        }
        return false;
    }

    /// The bite (its first close attack), one time in four up close ...
    inline bool checkMelee1(AiCtx &c, fx dot, fx dist)
    {
        return dist <= fxFromInt(64) && dot >= fxDot(0.7) && aiRandomLong(c.a, 0, 3) == 0;
    }
    /// ... and the whip otherwise.
    inline bool checkMelee2(AiCtx &c, fx dot, fx dist)
    {
        return dist <= fxFromInt(64) && dot >= fxDot(0.7) && !aiHas(c, kCondCanMeleeAttack1);
    }

    /// No spike left: NO_AMMO_LOADED.
    inline void checkAmmo(AiCtx &c)
    {
        if (c.me.body == kSpikesNone)
            aiSet(c, kCondNoAmmoLoaded);
    }

    /// Its alerts and pains, one of each picked at random (no idle sound;
    /// its deaths are its model's).
    inline void sound(AiCtx &c, int which)
    {
        if (which == kAiSoundAlert)
        {
            const auto alert = static_cast<CommonSound>(static_cast<int>(CommonSound::DroneAlert1) + aiRandomLong(c.a, 0, 2));
            hldata::detail::aiSay(c, alert, aiRandomLong(c.a, 140, 160));
        }
        else if (which == kAiSoundPain)
        {
            const auto pain = static_cast<CommonSound>(static_cast<int>(CommonSound::DronePain1) + aiRandomLong(c.a, 0, 3));
            hldata::detail::aiSay(c, pain, aiRandomLong(c.a, 85, 120));
        }
    }

    /// A spike from `from`, at `velocity`, of drone `owner`.
    inline Projectile *spike(ActorWorld &a, const fx *from, const fx *velocity, std::int16_t owner)
    {
        Projectile *shot = projectileAdd(a, kShotPitSpike, from, velocity, kSpikeFlyMs);
        if (shot != nullptr)
            shot->sprite = static_cast<std::uint16_t>(owner);
        return shot;
    }

    inline void animEvent(AiCtx &c, int event)
    {
        fx forward[3], right[3];
        aiForward(c.me.yaw, forward);
        aiRight(c.me.yaw, right);
        switch (event)
        {
        case kSpit:
        {
            AiTarget t;
            if (c.me.body == kSpikesNone || !aiTargetOf(c.w, c.player, c.m.enemy, t))
                return;
            // (In front of its mouth: 15 ahead, 36 up.)
            fx from[3];
            for (int k = 0; k < 3; ++k)
                from[k] = c.me.pos[k] + forward[k] * 15;
            from[2] = c.me.pos[2] + fxFromInt(36);
            fx dir[3] = {t.eye[0] - from[0], t.eye[1] - from[1], t.eye[2] - from[2]};
            const fx length = fxLength(dir);
            for (fx &v : dir)
                v = length > 0 ? static_cast<fx>((static_cast<std::int64_t>(v) << kFxShift) / length) : 0;
            // (Up to a twentieth off either way, and only ever down.)
            dir[0] += aiRandomLong(c.a, -205, 205);
            dir[1] += aiRandomLong(c.a, -205, 205);
            dir[2] += aiRandomLong(c.a, -205, 0);
            const fx velocity[3] = {dir[0] * 900, dir[1] * 900, dir[2] * 900};
            spike(c.a, from, velocity, static_cast<std::int16_t>(c.index));
            // (One spike fewer on its head: after the last, none.)
            c.me.body = c.me.body == kSpikesLast ? kSpikesNone : static_cast<std::uint8_t>(c.me.body + 1);
            break;
        }
        case kBite:
        {
            const std::int16_t hit = aiHullAttack(c, 70, skillOpfor(skillLevelOf(c.w)).pitdroneDmgBite, kDmgSlash);
            const fx shove[3] = {-forward[0] * 100, -forward[1] * 100, fxFromInt(100)};
            if (hit != kAiNone)
                hldata::detail::aiShove(c, hit, shove);
            break;
        }
        case kTailWhip:
        {
            const std::int16_t hit = aiHullAttack(c, 70, skillOpfor(skillLevelOf(c.w)).pitdroneDmgWhip,
                                                  kDmgClub | kDmgAlwaysGib);
            if (hit != kAiNone)
            {
                hldata::detail::aiPunch(c, hit, fxFromInt(20), -fxFromInt(20));
                const fx shove[3] = {right[0] * 200, right[1] * 200, fxFromInt(100)};
                hldata::detail::aiShove(c, hit, shove);
            }
            break;
        }
        case kHop:
        {
            // (Up by 0.625 of the world's pull, halved: the bullsquid's.)
            const fx up = static_cast<fx>((static_cast<std::int64_t>(gravityOf(c.player)) * 625) / 2000);
            const fx hop[3] = {c.me.velocity[0], c.me.velocity[1], c.me.velocity[2] + up};
            aiLeap(c, hop);
            break;
        }
        case kThrow:
        {
            // What it has in its jaws, shaken -- and the player thrown.
            // (The game's crunch is bc_bite2 or 3: the bullsquid's bite here.)
            const std::int16_t hit = aiHullAttack(c, 70, 0, 0);
            if (hit != kAiNone)
            {
                hldata::detail::aiSay(c, CommonSound::SquidBite, aiRandomLong(c.a, 90, 110));
                shakeStart(c.w, fxFromInt(25), 1500);
                if (hit == kAiPlayer)
                {
                    const fx shove[3] = {forward[0] * 300, forward[1] * 300, fxFromInt(300)};
                    hldata::detail::aiShove(c, hit, shove);
                }
            }
            break;
        }
        case kReload:
            c.me.body = kSpikesAll;
            aiClear(c, kCondNoAmmoLoaded);
            break;
        default:
            break;
        }
    }

    inline const AiSchedule *scheduleOfType(AiCtx &c, int type)
    {
        if (type == kSchedCoverAndReload)
            return &slHideReload;
        // (The rest a bullsquid's -- not its dance for a headcrab.)
        return type == bullsquid::kSchedSeeCrab ? aiBaseScheduleOfType(c, type) : bullsquid::scheduleOfType(c, type);
    }

    inline const AiSchedule *getSchedule(AiCtx &c)
    {
        switch (c.m.state)
        {
        case kStateAlert:
            if (aiHas(c, kCondLightDamage | kCondHeavyDamage))
                return aiScheduleOfType(c, bullsquid::kSchedHurtHop);
            // (A meal at most every minute and a half.)
            if (nextEat(c) <= c.ai.now)
            {
                if (aiHas(c, kCondSmellFood))
                {
                    nextEat(c) = c.ai.now + 90000;
                    return bullsquid::eatSchedule(c);
                }
                if (aiHas(c, kCondSmell) && aiBestScent(c) != nullptr)
                {
                    nextEat(c) = c.ai.now + 90000;
                    return aiScheduleOfType(c, bullsquid::kSchedWallow);
                }
            }
            break;
        case kStateCombat:
            if (aiHas(c, kCondEnemyDead))
                return aiBaseGetSchedule(c);
            if (aiHas(c, kCondNewEnemy))
                return aiScheduleOfType(c, kSchedWakeAngry);
            if (aiHas(c, kCondNoAmmoLoaded))
                return aiScheduleOfType(c, kSchedCoverAndReload);
            if (aiHas(c, kCondCanRangeAttack1))
                return aiScheduleOfType(c, kSchedRangeAttack1);
            if (aiHas(c, kCondCanMeleeAttack1))
                return aiScheduleOfType(c, kSchedMeleeAttack1);
            if (aiHas(c, kCondCanMeleeAttack2))
                return aiScheduleOfType(c, kSchedMeleeAttack2);
            return aiScheduleOfType(c, kSchedChaseEnemy);
        default:
            break;
        }
        return aiBaseGetSchedule(c);
    }

    /// A bullsquid's tasks, but no growl before the whip.
    inline bool startTask(AiCtx &c, const AiTask &task)
    {
        return task.task != kTaskMeleeAttack2 && bullsquid::startTask(c, task);
    }

    inline void started(AiCtx &c)
    {
        c.me.health = static_cast<std::int16_t>(skillOpfor(skillLevelOf(c.w)).pitdroneHealth);
        c.m.maxHealth = c.me.health;
    }

    inline constexpr AiClipName kClips[] = {
        {kActIdle, "idle"},        {kActWalk, "walk"},          {kActRun, "run"},         {kActHop, "jump"},
        {kActRangeAttack1, "range"}, {kActMeleeAttack1, "bite"}, {kActMeleeAttack2, "whip"}, {kActReload, "reload"},
        {kActEat, "eat"},          {kActSmallFlinch, "flinchs"}, {kActDieSimple, "die2"},  {kActReset, nullptr},
    };
    inline constexpr AiClipEvent kEvents[] = {
        {"range", 11, kSpit},     {"bite", 12, kBite},      {"bite", 12, kThrow}, {"bite", 14, kBite},
        {"whip", 13, kTailWhip},  {"whip", 24, kTailWhip},  {"jump", 11, kHop},   {"reload", 14, kReload},
        {nullptr, 0, 0}};

    inline const AiKind &kind()
    {
        static const AiKind k = []
        {
            AiKind k = bullsquid::kind();
            k.kind = static_cast<std::uint8_t>(ActorKind::PitDrone);
            k.health = skillOpfor(kSkillMedium).pitdroneHealth;
            k.eye = fxFromInt(36);
            k.fov = fxDot(-0.7); // (VIEW_FIELD_WIDE)
            // (None of the bullsquid's: no nose shut by its hurts, no
            // swerve, no blink, no forgetting a headcrab.)
            k.ignoreConditions = nullptr;
            k.takeDamage = nullptr;
            k.runAI = nullptr;
            k.idealState = nullptr;
            k.relationship = relationship;
            k.checkRange1 = checkRange1;
            k.checkMelee1 = checkMelee1;
            k.checkMelee2 = checkMelee2;
            k.checkAmmo = checkAmmo;
            k.sound = sound;
            k.animEvent = animEvent;
            k.getSchedule = getSchedule;
            k.scheduleOfType = scheduleOfType;
            k.startTask = startTask;
            k.started = started;
            k.clipNames = kClips;
            k.clipEvents = kEvents;
            return k;
        }();
        return k;
    }

    // ------------------------------------------------------- its spikes

    /// Stuck in the world: back 6 along its way, and kept a while -- the
    /// oldest of those already there let go past kSpikesStuckMost.
    inline void stick(ActorWorld &a, Projectile &shot)
    {
        const fx speed = fxLength(shot.velocity);
        for (int k = 0; k < 3 && speed > 0; ++k)
            shot.pos[k] -= static_cast<fx>((static_cast<std::int64_t>(shot.velocity[k]) * fxFromInt(6)) / speed);
        int stuck = 0;
        Projectile *oldest = nullptr;
        for (Projectile &other : a.shots)
        {
            if (!other.active || other.kind != kShotPitSpike || !(other.sprite & kSpikeStuck))
                continue;
            ++stuck;
            if (oldest == nullptr || other.leftMs < oldest->leftMs)
                oldest = &other;
        }
        if (stuck >= kSpikesStuckMost && oldest != nullptr)
            oldest->active = false;
        shot.sprite |= kSpikeStuck;
        shot.leftMs = kSpikeStuckMs;
    }

    /// Each frame: on its way, into what it meets (not the drone that let it
    /// go); or, in the wall, its time there.
    inline void spikeTick(LogicWorld &w, PlayerState &player, Projectile &shot, int ms)
    {
        ActorWorld &a = *w.actors;
        if ((shot.leftMs -= ms) <= 0 || w.world == nullptr)
        {
            shot.active = false;
            return;
        }
        if (shot.sprite & kSpikeStuck)
            return;
        const auto owner = static_cast<int>(shot.sprite);
        fx to[3];
        for (int k = 0; k < 3; ++k)
            to[k] = shot.pos[k] + fxTimesMs(shot.velocity[k], ms);
        const Shot line = traceShot(*w.world, shot.pos, to);
        std::int64_t reach = line.fraction;
        int struck = -1;
        for (int i = 0; i < a.count; ++i)
        {
            const ActorState &actor = a.states[i];
            if (i == owner || !actor.active || !canBeHurt(actor.kind) || actor.ai >= kAiDying)
                continue;
            fx mins[3], maxs[3];
            targetBox(actor, mins, maxs);
            for (int k = 0; k < 3; ++k)
            {
                mins[k] -= kSpikeHalf;
                maxs[k] += kSpikeHalf;
            }
            std::int64_t enter;
            if (lineEntersBox(shot.pos, to, mins, maxs, enter) && enter < reach)
            {
                reach = enter;
                struck = i;
            }
        }
        if (player.health > 0)
        {
            const fx tall = (player.ducked ? kCrouchedFeet : kStandingFeet) + kSpikeHalf;
            const fx wide = fxFromInt(16) + kSpikeHalf;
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
        if (struck < 0 && line.fraction >= kFractionOne)
            return;
        // (A splat, 120 to 140: into flesh, or the wall.)
        const int pitch = 120 + static_cast<int>(hldata::detail::effectChance(w) % 21);
        const int damage = skillOpfor(skillLevelOf(w)).pitdroneDmgSpit;
        if (struck >= 0 && w.heard != nullptr)
            w.heard->add(CommonSound::XbowHitBody, shot.pos, 127, kRadiusLarge, pitch);
        else if (w.heard != nullptr)
            w.heard->add(CommonSound::XbowHit, shot.pos, 127, kRadiusLarge, pitch);
        if (struck == a.count)
        {
            playerHurt(player, damage, shot.pos, kDmgGeneric);
            a.got |= kGotHurt;
            shot.active = false;
        }
        else if (struck >= 0)
        {
            monsterHurt(w, struck, damage, false, kHitBody, kDmgGeneric,
                        owner < a.count ? static_cast<std::int16_t>(owner) : kAiNone, shot.pos);
            shot.active = false;
        }
        else if (line.mover < 0)
            stick(a, shot);
        else
            shot.active = false; // (a brush that moves: gone)
    }
} // namespace hldata::opfor::pitdrone
