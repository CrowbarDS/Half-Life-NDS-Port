#pragma once

// Race X's voltigore (monster_alien_voltigore, ActorKind::Voltigore: the
// game's COFVoltigore, made from the alien grunt): an alien grunt's squad,
// standoff and chase, its fists from further off, and in place of hornets a
// charged bolt -- once in twenty to thirty seconds at most -- that it holds
// in front of it, lightning running to it from its three horns, and lets go
// at its enemy. The human grunts are its nemesis; shocks do it nothing. The
// opfor family's: included by HlOpfor.hpp.
//
// Its bolt (kShotVoltigoreBolt: COFChargedBolt) flies straight at 1,000
// units a second, throwing arcs about it, into what it meets: that takes
// the voltigore's beam damage, and everything about it, out to 128, that
// much again less with distance (a shock that tears apart what it kills);
// the world keeps a scorch.
//
// Killed, it discharges as it falls -- arcs about it and that same jolt out
// to 160 every tenth of a second -- and when its fall is over it bursts
// into its own pieces (vgibs).

namespace hldata::opfor::voltigore
{
    inline constexpr int kBolt1 = 1, kBolt5 = 5, kLeftPunch = 12, kRightPunch = 13;
    inline constexpr int kMeleeDist = 128; ///< VOLTIGORE_MELEE_DIST

    /// Its bolt: as fast as the game's, flying as long as the shock bolt's
    /// at most (the game's flies till it meets something); held, at most
    /// this long (its attack lets it go within a second); seen where it met
    /// something for half a second.
    inline constexpr int kBoltSpeed = 1000;
    inline constexpr int kBoltFlyMs = 5000;
    inline constexpr int kBoltHeldMs = 3000;
    inline constexpr int kBoltLandedMs = 500;
    inline constexpr int kBoltRadius = 128;
    /// Its arcs in flight: a pair every twentieth of a second, each seen
    /// for as long as the game's eight are kept round.
    inline constexpr int kArcsEveryMs = 50;
    inline constexpr int kArcMs = 200;
    /// Its bolt's `sprite`: held before it; met something; the voltigore's
    /// index.
    inline constexpr std::uint16_t kBoltHeld = 0x8000, kBoltLanded = 0x4000, kBoltOwner = 0x0FFF;
    /// Its discharge dying: out to 160, its arcs seen for 0.6 s.
    inline constexpr int kDeathRadius = 160;
    inline constexpr int kDeathArcMs = 600;
    /// Its lightning's colour (the game's 180 16 255, at its brightest).
    /// (Its arcs look for the world alone, as the alien slave's do: none is
    /// drawn to what can be hurt, which the game's are, a little redder.)
    inline constexpr std::uint16_t kBeamColour = 22 | 2 << 5 | 31 << 10;

    // Its fields of AiMonster: m_flNextBeamAttackCheck in time1,
    // m_flNextPainTime in value2 (ms). (Its speaking times are read by
    // nothing: it says nothing of its own accord.)
    inline std::int32_t &nextBeamCheck(AiCtx &c) { return c.m.time1; }

    enum : std::uint8_t
    {
        kSchedThreatDisplay = kSchedLastCommon + 1,
    };

    inline constexpr AiTask tlFail[] = {
        {kTaskStopMoving, 0}, {kTaskSetActivity, kActIdle}, {kTaskWait, 2000}, {kTaskWaitPvs, 0}};
    inline constexpr AiSchedule slFail = {tlFail, 4, kCondCanRangeAttack1 | kCondCanMeleeAttack1, 0,
                                          "Voltigore Fail"};
    inline constexpr AiTask tlCombatFail[] = {
        {kTaskStopMoving, 0}, {kTaskSetActivity, kActIdle}, {kTaskWaitFaceEnemy, 2000}, {kTaskWaitPvs, 0}};
    inline constexpr AiSchedule slCombatFail = {tlCombatFail, 4, kCondCanRangeAttack1 | kCondCanMeleeAttack1, 0,
                                                "Voltigore Combat Fail"};
    inline constexpr AiTask tlStandoff[] = {
        {kTaskStopMoving, 0}, {kTaskSetActivity, kActIdle}, {kTaskWaitFaceEnemy, 2000}};
    inline constexpr AiSchedule slStandoff = {
        tlStandoff, 3, kCondCanRangeAttack1 | kCondCanMeleeAttack1 | kCondSeeEnemy | kCondNewEnemy | kCondHearSound,
        kSoundDanger, "Voltigore Standoff"};
    inline constexpr AiTask tlRangeAttack1[] = {
        {kTaskStopMoving, 0}, {kTaskFaceEnemy, 0}, {kTaskRangeAttack1NoTurn, 0}, {kTaskWait, 500}};
    inline constexpr AiSchedule slRangeAttack1 = {
        tlRangeAttack1, 4, kCondNewEnemy | kCondEnemyDead | kCondEnemyOccluded | kCondHearSound, 0,
        "Voltigore Range Attack1"};
    inline constexpr AiTask tlTakeCoverFromEnemy[] = {
        {kTaskStopMoving, 0},     {kTaskWait, 200},
        {kTaskFindCoverFromEnemy, 0}, {kTaskRunPath, 0},
        {kTaskWaitForMovement, 0}, {kTaskRemember, static_cast<std::int32_t>(kMemoryInCover)},
        {kTaskFaceEnemy, 0}};
    inline constexpr AiSchedule slTakeCoverFromEnemy = {tlTakeCoverFromEnemy, 7, kCondNewEnemy, 0,
                                                        "VoltigoreTakeCoverFromEnemy"};
    // (Its model has no crouch, nor threat display: those play its first
    // clip, as the game falls back to -- setActivity.)
    inline constexpr AiTask tlVictoryDance[] = {
        {kTaskStopMoving, 0},
        {kTaskSetFailSchedule, kSchedThreatDisplay},
        {kTaskWait, 200},
        {kTaskGetPathToEnemyCorpse, 0},
        {kTaskWalkPath, 0},
        {kTaskWaitForMovement, 0},
        {kTaskFaceEnemy, 0},
        {kTaskPlaySequence, kActCrouch},
        {kTaskPlaySequence, kActVictoryDance},
        {kTaskPlaySequence, kActVictoryDance},
        {kTaskPlaySequence, kActStand},
        {kTaskPlaySequence, kActThreatDisplay},
        {kTaskPlaySequence, kActCrouch},
        {kTaskPlaySequence, kActVictoryDance},
        {kTaskPlaySequence, kActVictoryDance},
        {kTaskPlaySequence, kActVictoryDance},
        {kTaskPlaySequence, kActVictoryDance},
        {kTaskPlaySequence, kActVictoryDance},
        {kTaskPlaySequence, kActStand}};
    inline constexpr AiSchedule slVictoryDance = {tlVictoryDance, 19, kCondNewEnemy | kCondLightDamage | kCondHeavyDamage,
                                                  0, "VoltigoreVictoryDance"};
    inline constexpr AiTask tlThreatDisplay[] = {
        {kTaskStopMoving, 0}, {kTaskFaceEnemy, 0}, {kTaskPlaySequence, kActThreatDisplay}};
    inline constexpr AiSchedule slThreatDisplay = {tlThreatDisplay, 3,
                                                   kCondNewEnemy | kCondLightDamage | kCondHeavyDamage,
                                                   kSoundPlayer | kSoundCombat | kSoundWorld, "VoltigoreThreatDisplay"};

    /// Its alerts, and its pains (one in 0.6 s at most); nothing else of its
    /// own (its steps, attacks, meal and death are its model's).
    inline void sound(AiCtx &c, int which)
    {
        if (which == kAiSoundAlert)
        {
            const auto alert =
                static_cast<CommonSound>(static_cast<int>(CommonSound::VoltigoreAlert1) + aiRandomLong(c.a, 0, 2));
            hldata::detail::aiSay(c, alert);
        }
        else if (which == kAiSoundPain)
        {
            if (c.m.value2 > c.ai.now)
                return;
            c.m.value2 = c.ai.now + 600;
            const auto pain =
                static_cast<CommonSound>(static_cast<int>(CommonSound::VoltigorePain1) + aiRandomLong(c.a, 0, 3));
            hldata::detail::aiSay(c, pain);
        }
    }

    inline int yawSpeed(AiCtx &c)
    {
        return c.m.activity == kActTurnLeft || c.m.activity == kActTurnRight ? 80 : 70;
    }

    /// Its bolt, if it holds one (none: null).
    inline Projectile *heldBolt(AiCtx &c)
    {
        for (Projectile &shot : c.a.shots)
        {
            if (shot.active && shot.kind == kShotVoltigoreBolt && (shot.sprite & kBoltHeld) &&
                (shot.sprite & kBoltOwner) == static_cast<std::uint16_t>(c.index))
                return &shot;
        }
        return nullptr;
    }

    /// ClearBeams: the lightning to its horns gone (it is drawn for as long
    /// as it holds a bolt), and the bolt it holds with it.
    inline void clearBeams(AiCtx &c)
    {
        if (Projectile *bolt = heldBolt(c))
            bolt->active = false;
    }

    /// Where its bolt gathers: 50 before it and 32 up.
    inline void converge(const AiCtx &c, fx *at)
    {
        fx forward[3];
        aiForward(c.me.yaw, forward);
        for (int k = 0; k < 3; ++k)
            at[k] = c.me.pos[k] + forward[k] * 50;
        at[2] = c.me.pos[2] + fxFromInt(32);
    }

    /// A fist (12 its left, 13 its right): what is `reach` ahead takes
    /// `damage`, the view jolted and the player thrown across -- by the left
    /// to its right, by the right to its left; its hand bloodied with what
    /// it struck. Its claw heard at `pitch` (0: 95 to 105).
    inline void punch(AiCtx &c, int side, int reach, int damage, int pitch)
    {
        const std::int16_t hit = aiHullAttack(c, reach, damage, kDmgClub);
        if (pitch == 0)
            pitch = aiRandomLong(c.a, 95, 105);
        if (hit == kAiNone)
        {
            hldata::detail::aiSay(c, CommonSound::ClawMiss, pitch);
            return;
        }
        hldata::detail::aiPunch(c, hit, fxFromInt(8), fxFromInt(25) * side);
        fx right[3];
        aiRight(c.me.yaw, right);
        const fx shove[3] = {-right[0] * 250 * side, -right[1] * 250 * side, 0};
        hldata::detail::aiShove(c, hit, shove);
        hldata::detail::aiSay(c, CommonSound::ClawStrike, pitch);
        const int blood = hit == kAiPlayer ? kBloodRed : bloodOf(c.a.states[hit].kind);
        fx hand[3];
        if (blood != kBloodNone && actorAttachment(c.a, c.me, 0, hand))
            effectAdd(c.a, kEffectBlood, hand, nullptr, blood == kBloodYellow ? 1 : 0, 300);
    }

    inline void animEvent(AiCtx &c, int event)
    {
        if (event >= kBolt1 && event <= kBolt5)
        {
            // Its bolt let go, at its enemy's middle where it was last seen.
            Projectile *bolt = heldBolt(c);
            if (bolt == nullptr)
                return;
            fx from[3], aim[3];
            converge(c, from);
            aiShootAtEnemy(c, from, aim);
            for (int k = 0; k < 3; ++k)
                bolt->velocity[k] = aim[k] * kBoltSpeed;
            bolt->sprite = static_cast<std::uint16_t>(c.index);
            bolt->leftMs = kBoltFlyMs;
        }
        else if (event == kLeftPunch || event == kRightPunch)
        {
            punch(c, event == kLeftPunch ? -1 : 1, kMeleeDist, skillOpfor(skillLevelOf(c.w)).voltigoreDmgPunch, 0);
        }
    }

    /// Shocks do it nothing (its own attack is one).
    inline bool traceAttack(AiCtx &, AiDamage &d)
    {
        return !(d.type & kDmgShock);
    }

    inline bool canCheckAttacks(AiCtx &c)
    {
        return !aiHas(c, kCondEnemyTooFar);
    }

    inline bool checkMelee1(AiCtx &c, fx dot, fx dist)
    {
        return aiHas(c, kCondSeeEnemy) && dist <= fxFromInt(kMeleeDist) && dot >= fxDot(0.6) && c.m.enemy != kAiNone;
    }

    /// Its bolt: not on the run from far off; 128 to 1024 off, more or
    /// less ahead, and a clear line to its enemy from its first attachment
    /// -- then not again for twenty to thirty seconds; looked at again in a
    /// fifth of one if not.
    inline bool checkRange1(AiCtx &c, fx dot, fx dist)
    {
        if (aiIsMoving(c) && dist >= fxFromInt(512))
            return false;
        if (dist < fxFromInt(kMeleeDist) || dist > fxFromInt(1024) || dot < fxDot(0.5) || c.ai.now < nextBeamCheck(c))
            return false;
        AiTarget t;
        if (aiTargetOf(c.w, c.player, c.m.enemy, t))
        {
            fx arm[3];
            if (!actorAttachment(c.a, c.me, 0, arm))
                converge(c, arm);
            const fx d[3] = {t.center[0] - arm[0], t.center[1] - arm[1], t.center[2] - arm[2]};
            const fx far = fxLength(d);
            fx dir[3] = {0, 0, 0};
            for (int k = 0; far > 0 && k < 3; ++k)
                dir[k] = static_cast<fx>((static_cast<std::int64_t>(d[k]) << kFxShift) / far);
            fx end[3];
            const std::int16_t hit = aiTraceLine(c, arm, dir, fxToInt(far) + 8, end);
            if (hit == c.m.enemy || aiDist(end, arm) + fxFromInt(8) >= far)
            {
                nextBeamCheck(c) = c.ai.now + aiRandomMs(c.a, 20000, 30000);
                return true;
            }
        }
        nextBeamCheck(c) = c.ai.now + 200;
        return false;
    }

    inline const AiSchedule *getSchedule(AiCtx &c)
    {
        if (aiHas(c, kCondHearSound))
        {
            const AiSound *heard = aiBestSound(c);
            if (heard != nullptr && (heard->type & kSoundDanger))
                return aiScheduleOfType(c, kSchedTakeCoverFromBestSound);
        }
        if (c.m.state == kStateCombat)
        {
            if (aiHas(c, kCondEnemyDead))
                return aiBaseGetSchedule(c);
            if (aiHas(c, kCondNewEnemy))
                return aiScheduleOfType(c, kSchedWakeAngry);
            if (aiHas(c, kCondCanMeleeAttack1))
                return aiScheduleOfType(c, kSchedMeleeAttack1);
            if (aiHas(c, kCondHeavyDamage))
                return aiScheduleOfType(c, kSchedSmallFlinch);
            if (aiHas(c, kCondCanRangeAttack1))
                return aiScheduleOfType(c, kSchedRangeAttack1);
            if (aiOccupySlot(c, kSlotAgruntChase))
                return aiScheduleOfType(c, kSchedChaseEnemy);
            return aiScheduleOfType(c, kSchedStandoff);
        }
        return aiBaseGetSchedule(c);
    }

    inline const AiSchedule *scheduleOfType(AiCtx &c, int type)
    {
        switch (type)
        {
        case kSchedTakeCoverFromEnemy: return &slTakeCoverFromEnemy;
        // (An enemy it cannot see: it waits, facing it.)
        case kSchedRangeAttack1:       return aiHas(c, kCondSeeEnemy) ? &slRangeAttack1 : &slCombatFail;
        case kSchedChaseEnemyFailed:   return &slRangeAttack1;
        case kSchedThreatDisplay:      return &slThreatDisplay;
        case kSchedStandoff:           return &slStandoff;
        case kSchedVictoryDance:       return &slVictoryDance;
        case kSchedFail:               return c.m.enemy != kAiNone ? &slCombatFail : &slFail;
        default:                       break;
        }
        return aiSquadScheduleOfType(c, type);
    }

    /// Every task lets go of its lightning and what it holds; its bolt's
    /// gathers them: a bolt held where they meet, and its charge heard.
    inline bool startTask(AiCtx &c, const AiTask &task)
    {
        clearBeams(c);
        if (task.task == kTaskRangeAttack1NoTurn)
        {
            fx at[3];
            converge(c, at);
            const fx still[3] = {0, 0, 0};
            if (Projectile *bolt = projectileAdd(c.a, kShotVoltigoreBolt, at, still, kBoltHeldMs))
                bolt->sprite = static_cast<std::uint16_t>(kBoltHeld | c.index);
            if (c.w.heard != nullptr)
                c.w.heard->add(CommonSound::VoltigoreCharge, c.me.pos, 64, kRadiusLarge, aiRandomLong(c.a, 140, 160));
        }
        return false;
    }

    /// The nearest of three tries from `src`, out to the side `side` and up
    /// or down, up to 512 off (the world's: false if none of them meets
    /// it). (Its draws are the effects', the monsters' chances untouched.)
    inline bool nearestArc(LogicWorld &w, const fx *src, const fx *right, int side, fx *best)
    {
        std::int32_t nearest = kFractionOne;
        for (int i = 0; i < 3; ++i)
        {
            // (How far across, 0 to 1, and up or down, -1 to 1: Q12.)
            const auto across = static_cast<int>(hldata::detail::effectChance(w) % (kFxOne + 1));
            const int up = static_cast<int>(hldata::detail::effectChance(w) % (2 * kFxOne + 1)) - kFxOne;
            fx to[3];
            for (int k = 0; k < 3; ++k)
                to[k] = src[k] + fxMul(right[k], across) * side * 512;
            to[2] += up * 512;
            const Shot shot = traceShot(*w.world, src, to);
            if (shot.fraction < nearest)
            {
                nearest = shot.fraction;
                for (int k = 0; k < 3; ++k)
                    best[k] = src[k] + static_cast<fx>((static_cast<std::int64_t>(to[k] - src[k]) * shot.fraction) >>
                                                       kFractionShift);
            }
        }
        return nearest < kFractionOne;
    }

    /// DeathGibThink, a tenth of a second of it: arcs from either side of
    /// it to the nearest of the world, and its jolt about it -- none, if one
    /// side finds nothing near (as the game's gives up there).
    inline void discharge(AiCtx &c)
    {
        fx forward[3], right[3];
        aiForward(c.me.yaw, forward);
        aiRight(c.me.yaw, right);
        const fx top[3] = {c.me.pos[0], c.me.pos[1], c.me.pos[2] + fxFromInt(32)};
        for (int side = -1; side <= 1; side += 2)
        {
            fx src[3];
            for (int k = 0; k < 3; ++k)
                src[k] = c.me.pos[k] + forward[k] * 32 + right[k] * 16 * side;
            src[2] = c.me.pos[2] + fxFromInt(36);
            fx best[3];
            if (!nearestArc(c.w, src, right, side, best))
                return;
            effectAdd(c.a, kEffectBolt, best, top, 0, kDeathArcMs).colour = kBeamColour;
        }
        radiusDamage(c.w, c.player, c.me.pos, skillOpfor(skillLevelOf(c.w)).voltigoreDmgBeam, kDeathRadius, c.index,
                     kDmgShock | kDmgAlwaysGib, static_cast<std::int16_t>(c.index));
    }

    inline bool runTask(AiCtx &c, const AiTask &task)
    {
        if (task.task == kTaskRangeAttack1NoTurn)
        {
            // Its lightning, from where its bolt gathers to its three horns
            // (its second to fourth attachments).
            const Projectile *bolt = heldBolt(c);
            static constexpr int kHorns[3] = {1, 2, 3};
            fx horns[3][3];
            if (bolt != nullptr && actorAttachments(c.a, c.me, kHorns, 3, horns))
            {
                for (const fx *horn : horns)
                    effectAdd(c.a, kEffectBolt, bolt->pos, horn, 0, kAiThinkMs + 50).colour = kBeamColour;
            }
            return false;
        }
        if (task.task == kTaskDie)
        {
            // Its fall over: it bursts (if the map has nothing for it to
            // burst into, its body is left, as any other's). Till then, it
            // discharges.
            if (c.m.seqFinished && c.me.finished)
            {
                if (!gibBurst(c.w, c.index))
                    aiDied(c);
            }
            else
            {
                discharge(c);
            }
            return true;
        }
        return false;
    }

    /// (It has no crouch, nor threat display: the game plays its first clip
    /// for an activity it has none for.)
    inline void setActivity(AiCtx &c, std::uint8_t activity)
    {
        if ((activity == kActCrouch || activity == kActThreatDisplay) && aiLookupActivity(c, activity) < 0)
        {
            c.m.activity = activity;
            c.m.idealActivity = activity;
            aiPlayClip(c, 0, true);
            aiSetYawSpeed(c);
            return;
        }
        aiSetActivityBase(c, activity);
    }

    inline bool killed(AiCtx &c)
    {
        clearBeams(c);
        return false;
    }

    inline void started(AiCtx &c)
    {
        c.me.health = static_cast<std::int16_t>(skillOpfor(skillLevelOf(c.w)).voltigoreHealth);
        c.m.maxHealth = c.me.health;
        nextBeamCheck(c) = c.ai.now;
    }

    inline const AiKind &kind()
    {
        static const AiKind k = []
        {
            AiKind k;
            k.kind = static_cast<std::uint8_t>(ActorKind::Voltigore);
            k.health = skillOpfor(kSkillMedium).voltigoreHealth;
            k.eye = fxFromInt(95); // (its model's)
            k.fov = fxDot(0.2);
            k.capability = kCapSquad;
            k.soundMask = kSoundWorld | kSoundCombat | kSoundPlayer | kSoundDanger;
            k.blood = kBloodYellow;
            k.squadMonster = true;
            k.relationship = agrunt::relationship; // (the human grunts its nemesis, as the alien grunt's)
            k.traceAttack = traceAttack;
            k.sound = sound;
            k.yawSpeed = yawSpeed;
            k.canCheckAttacks = canCheckAttacks;
            k.checkMelee1 = checkMelee1;
            k.checkRange1 = checkRange1;
            k.animEvent = animEvent;
            k.getSchedule = getSchedule;
            k.scheduleOfType = scheduleOfType;
            k.startTask = startTask;
            k.runTask = runTask;
            k.setActivity = setActivity;
            k.killed = killed;
            k.started = started;
            return k;
        }();
        return k;
    }

    // ------------------------------------------------------- its bolt

    /// Each frame: held, it waits on its voltigore (gone with it, if it
    /// falls); in flight, it throws its arcs and goes on into the first
    /// thing it meets (not its voltigore); met, it is seen there a moment.
    inline void boltTick(LogicWorld &w, PlayerState &player, Projectile &shot, int ms)
    {
        ActorWorld &a = *w.actors;
        const int before = shot.leftMs;
        if ((shot.leftMs -= ms) <= 0 || w.world == nullptr)
        {
            shot.active = false;
            return;
        }
        const auto owner = static_cast<int>(shot.sprite & kBoltOwner);
        if (shot.sprite & kBoltHeld)
        {
            if (owner >= a.count || !a.states[owner].active || a.states[owner].ai >= kAiDying)
                shot.active = false;
            return;
        }
        if (shot.sprite & kBoltLanded)
            return;
        // (Its arcs: from over it, the game's way -- it turns its arcs by
        // its flight's way taken for angles, which is as good as unturned:
        // 32 east of it, 16 to either side, 36 up.)
        if (before / kArcsEveryMs != shot.leftMs / kArcsEveryMs)
        {
            static constexpr fx kSouth[3] = {0, -kFxOne, 0};
            for (int side = -1; side <= 1; side += 2)
            {
                const fx src[3] = {shot.pos[0] + fxFromInt(32), shot.pos[1] - fxFromInt(16) * side,
                                   shot.pos[2] + fxFromInt(36)};
                fx best[3];
                if (nearestArc(w, src, kSouth, side, best))
                    effectAdd(a, kEffectBolt, best, shot.pos, 0, kArcMs).colour = kBeamColour;
            }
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
            if (i == owner || !actor.active || !(actor.flags & kActorSolid) || !canBeHurt(actor.kind) ||
                actor.ai >= kAiDying)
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
        if (player.health > 0)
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
        const fx was[3] = {shot.pos[0], shot.pos[1], shot.pos[2]};
        for (int k = 0; k < 3; ++k)
            shot.pos[k] += static_cast<fx>((static_cast<std::int64_t>(to[k] - shot.pos[k]) * reach) >> kFractionShift);
        if (struck < 0 && line.fraction >= kFractionOne)
            return;
        const int damage = skillOpfor(skillLevelOf(w)).voltigoreDmgBeam;
        const std::uint32_t type = kDmgShock | kDmgAlwaysGib;
        const auto by = owner < a.count ? static_cast<std::int16_t>(owner) : kAiNone;
        if (struck == a.count)
        {
            playerHurt(player, damage, shot.pos, type);
            a.got |= kGotHurt;
        }
        else if (struck >= 0)
        {
            monsterHurt(w, struck, damage, false, kHitBody, type, by, shot.pos);
        }
        else
        {
            // (A scorch, on the world along its way.)
            const fx past[3] = {was[0] + (to[0] - was[0]) * 2, was[1] + (to[1] - was[1]) * 2,
                                was[2] + (to[2] - was[2]) * 2};
            fx on[3], normal[3];
            int mover = -1;
            if (traceShotWall(*w.world, was, past, on, normal, &mover, true, true))
            {
                const std::uint8_t picture = markPick(a, on, kDecalScorch, kDecalScorches, 5);
                markOn(a, *w.world, mover, picture, on, normal, decalHalf(picture), kMarkSoot);
            }
        }
        // (And about it, what it met again among them.)
        radiusDamage(w, player, shot.pos, damage, kBoltRadius, owner < a.count ? owner : -1, type, by);
        for (fx &v : shot.velocity)
            v = 0;
        shot.sprite |= kBoltLanded;
        shot.leftMs = kBoltLandedMs;
    }
} // namespace hldata::opfor::voltigore

// A voltigore's young (monster_alien_babyvoltigore, ActorKind::BabyVoltigore:
// the game's COFBabyVoltigore). Its parent's ways and squad, but no bolt:
// it runs at its enemy and strikes from 64 off, calling as it does; its
// voice is its parent's, higher. Dying, it neither discharges nor bursts
// into its parent's pieces: it falls, or comes apart, as any alien.
namespace hldata::opfor::babyvoltigore
{
    inline constexpr int kRun = 14; ///< its run's grunt
    inline constexpr int kMeleeDist = 64;
    inline constexpr int kPitch = 180; ///< its voice's (its parent's at 100)
    inline constexpr int kClawPitch = 130;

    /// Its alerts, and its pains (one in 0.6 s at most), its parent's high.
    inline void sound(AiCtx &c, int which)
    {
        if (which == kAiSoundAlert)
        {
            const auto alert =
                static_cast<CommonSound>(static_cast<int>(CommonSound::VoltigoreAlert1) + aiRandomLong(c.a, 0, 2));
            hldata::detail::aiSay(c, alert, kPitch);
        }
        else if (which == kAiSoundPain)
        {
            if (c.m.value2 > c.ai.now)
                return;
            c.m.value2 = c.ai.now + 600;
            const auto pain =
                static_cast<CommonSound>(static_cast<int>(CommonSound::VoltigorePain1) + aiRandomLong(c.a, 0, 3));
            hldata::detail::aiSay(c, pain, kPitch);
        }
    }

    inline void animEvent(AiCtx &c, int event)
    {
        if (event == voltigore::kLeftPunch || event == voltigore::kRightPunch)
        {
            voltigore::punch(c, event == voltigore::kLeftPunch ? -1 : 1, kMeleeDist,
                             skillOpfor(skillLevelOf(c.w)).babyvoltigoreDmgPunch, kClawPitch);
        }
        else if (event == kRun)
        {
            const auto grunt =
                static_cast<CommonSound>(static_cast<int>(CommonSound::VoltigoreRun1) + aiRandomLong(c.a, 0, 1));
            hldata::detail::aiSay(c, grunt, kPitch);
        }
    }

    inline bool checkMelee1(AiCtx &c, fx dot, fx dist)
    {
        return aiHas(c, kCondSeeEnemy) && dist <= fxFromInt(kMeleeDist) && dot >= fxDot(0.6) && c.m.enemy != kAiNone;
    }

    /// (No bolt: none to throw.)
    inline bool checkRange1(AiCtx &, fx, fx)
    {
        return false;
    }

    /// Its parent's choice; going to strike, it calls (the game's
    /// AttackSound, as it chooses).
    inline const AiSchedule *getSchedule(AiCtx &c)
    {
        const AiSchedule *chosen = voltigore::getSchedule(c);
        if (c.m.state == kStateCombat && chosen == aiScheduleOfType(c, kSchedMeleeAttack1))
        {
            const auto call =
                static_cast<CommonSound>(static_cast<int>(CommonSound::VoltigoreAttack1) + aiRandomLong(c.a, 0, 1));
            hldata::detail::aiSay(c, call, kPitch);
        }
        return chosen;
    }

    /// Its parent's, but where that would charge a bolt -- its chase lost
    /// -- it waits, facing its enemy, and chooses again.
    inline const AiSchedule *scheduleOfType(AiCtx &c, int type)
    {
        if (type == kSchedRangeAttack1 || type == kSchedChaseEnemyFailed)
            return &voltigore::slCombatFail;
        return voltigore::scheduleOfType(c, type);
    }

    inline void started(AiCtx &c)
    {
        c.me.health = static_cast<std::int16_t>(skillOpfor(skillLevelOf(c.w)).babyvoltigoreHealth);
        c.m.maxHealth = c.me.health;
    }

    inline const AiKind &kind()
    {
        static const AiKind k = []
        {
            AiKind k;
            k.kind = static_cast<std::uint8_t>(ActorKind::BabyVoltigore);
            k.health = skillOpfor(kSkillMedium).babyvoltigoreHealth;
            // (At its top, 32: its model's is its parent's, 95, three times
            // its height.)
            k.eye = fxFromInt(32);
            k.fov = fxDot(0.2);
            k.capability = kCapSquad;
            k.soundMask = kSoundWorld | kSoundCombat | kSoundPlayer | kSoundDanger;
            k.blood = kBloodYellow;
            k.squadMonster = true;
            k.relationship = agrunt::relationship;
            k.traceAttack = voltigore::traceAttack; // (shocks do it nothing either)
            k.sound = sound;
            k.yawSpeed = voltigore::yawSpeed;
            k.canCheckAttacks = voltigore::canCheckAttacks;
            k.checkMelee1 = checkMelee1;
            k.checkRange1 = checkRange1;
            k.animEvent = animEvent;
            k.getSchedule = getSchedule;
            k.scheduleOfType = scheduleOfType;
            k.setActivity = voltigore::setActivity;
            k.started = started;
            return k;
        }();
        return k;
    }
} // namespace hldata::opfor::babyvoltigore
