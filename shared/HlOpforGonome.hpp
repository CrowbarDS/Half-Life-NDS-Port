#pragma once

// The gonome (monster_gonome, ActorKind::Gonome: the game's COFGonome, a
// zombie grown worse): a zombie's ways (HlAiMonsters.hpp), with its own
// sounds, a fifteenth less hurt by bullets, a slash at a time, guts thrown
// from further off, and up close a bite that holds the player where they
// stand for as long as it lasts. Over what it has killed it eats. The opfor
// family's: included by HlOpfor.hpp.
//
// Its guts (kShotGuts: COFGonomeGuts) fly as a bullsquid's spit does --
// straight, at 900 units a second, the same picture -- and what they meet
// takes the gonome's guts damage; the world, a stain of red blood.

namespace hldata::opfor::gonome
{
    inline constexpr int kSlashRight = 1, kSlashLeft = 2, kGutsGrab = 3, kGutsThrow = 4;
    inline constexpr int kBiteFirst = 19, kBiteSecond = 20, kBiteThird = 21, kBiteFinish = 22;

    inline constexpr int kGutsFlyMs = 5000;

    // Its fields of AiMonster: m_flNextFlinch in time1 (a zombie's),
    // m_flNextThrowTime in time2, m_PlayerLocked in flag1.
    inline std::int32_t &nextThrow(AiCtx &c) { return c.m.time2; }
    inline bool &holdsPlayer(AiCtx &c) { return c.m.flag1; }

    // SCHED_VICTORY_DANCE: to what it has killed, and eats.
    inline constexpr AiTask tlVictoryDance[] = {
        {kTaskStopMoving, 0},
        {kTaskSetFailSchedule, kSchedIdleStand},
        {kTaskWait, 200},
        {kTaskGetPathToEnemyCorpse, 0},
        {kTaskWalkPath, 0},
        {kTaskWaitForMovement, 0},
        {kTaskFaceEnemy, 0},
        {kTaskPlaySequence, kActVictoryDance},
        {kTaskPlaySequence, kActVictoryDance},
        {kTaskPlaySequence, kActVictoryDance},
        {kTaskPlaySequence, kActVictoryDance},
        {kTaskPlaySequence, kActVictoryDance},
        {kTaskPlaySequence, kActVictoryDance},
        {kTaskPlaySequence, kActVictoryDance},
    };
    // (The game's name for it is the baby voltigore's: it is a copy.)
    inline constexpr AiSchedule slVictoryDance = {tlVictoryDance, 14, kCondNewEnemy | kCondLightDamage | kCondHeavyDamage,
                                                  0, "BabyVoltigoreVictoryDance"};

    /// Its pains (two times in six) and idles; its alert a zombie's.
    inline void sound(AiCtx &c, int which)
    {
        if (which == kAiSoundPain)
        {
            if (aiRandomLong(c.a, 0, 5) < 2)
            {
                const auto pain =
                    static_cast<CommonSound>(static_cast<int>(CommonSound::GonomePain1) + aiRandomLong(c.a, 0, 3));
                hldata::detail::aiSay(c, pain, 95 + aiRandomLong(c.a, 0, 9));
            }
        }
        else if (which == kAiSoundIdle)
        {
            const auto idle =
                static_cast<CommonSound>(static_cast<int>(CommonSound::GonomeIdle1) + aiRandomLong(c.a, 0, 2));
            hldata::detail::aiSay(c, idle, aiRandomLong(c.a, 95, 105));
        }
        else
        {
            zombie::sound(c, which);
        }
    }

    /// The player's controls given back, if it has them.
    inline void letGo(AiCtx &c) { holdsPlayer(c) = false; }

    /// A slash or a bite: what is in front of it hurt, the view jolted and
    /// shoved (the bite: forwards), and a claw's strike or miss heard.
    inline void blow(AiCtx &c, int damage, fx pitch, fx roll, const fx *shove)
    {
        const std::int16_t hit = aiHullAttack(c, 70, damage, kDmgSlash);
        if (hit != kAiNone)
        {
            hldata::detail::aiPunch(c, hit, pitch, roll);
            hldata::detail::aiShove(c, hit, shove);
            hldata::detail::aiSay(c, CommonSound::ClawStrike, aiRandomLong(c.a, 95, 105));
        }
        else
        {
            hldata::detail::aiSay(c, CommonSound::ClawMiss, aiRandomLong(c.a, 95, 105));
        }
    }

    /// Where its guts are let go from: its right hand (its first
    /// attachment).
    inline void hand(AiCtx &c, fx *at)
    {
        if (actorAttachment(c.a, c.me, 0, at))
            return;
        for (int k = 0; k < 3; ++k)
            at[k] = c.me.pos[k];
        at[2] += fxFromInt(64);
    }

    /// Its way from `from` to its enemy's eyes: up to a twentieth off either
    /// way, and only ever down (Q12, about unit).
    inline bool gutsAim(AiCtx &c, const fx *from, fx *dir)
    {
        AiTarget t;
        if (!aiTargetOf(c.w, c.player, c.m.enemy, t))
            return false;
        for (int k = 0; k < 3; ++k)
            dir[k] = t.eye[k] - from[k];
        const fx length = fxLength(dir);
        for (int k = 0; k < 3; ++k)
            dir[k] = length > 0 ? static_cast<fx>((static_cast<std::int64_t>(dir[k]) << kFxShift) / length) : 0;
        dir[0] += aiRandomLong(c.a, -205, 205);
        dir[1] += aiRandomLong(c.a, -205, 205);
        dir[2] += aiRandomLong(c.a, -205, 0);
        return true;
    }

    inline void animEvent(AiCtx &c, int event)
    {
        const SkillOpfor &skill = skillOpfor(skillLevelOf(c.w));
        fx forward[3], right[3];
        aiForward(c.me.yaw, forward);
        aiRight(c.me.yaw, right);
        switch (event)
        {
        case kSlashRight:
        {
            const fx shove[3] = {-right[0] * 25, -right[1] * 25, 0};
            blow(c, skill.gonomeDmgOneSlash, fxFromInt(5), -fxFromInt(9), shove);
            break;
        }
        case kSlashLeft:
        {
            const fx shove[3] = {right[0] * 25, right[1] * 25, 0};
            blow(c, skill.gonomeDmgOneSlash, fxFromInt(5), fxFromInt(9), shove);
            break;
        }
        case kGutsGrab:
        case kGutsThrow:
        {
            // In its hand, bleeding; then away, at its enemy (none left:
            // nothing thrown).
            fx from[3], dir[3];
            hand(c, from);
            if (!gutsAim(c, from, dir))
                break;
            effectAdd(c.a, kEffectBlood, from, nullptr, 0, 300);
            if (event == kGutsThrow)
            {
                const fx velocity[3] = {dir[0] * 900, dir[1] * 900, dir[2] * 900};
                if (Projectile *guts = projectileAdd(c.a, kShotGuts, from, velocity, kGutsFlyMs))
                    guts->sprite = static_cast<std::uint16_t>(c.index);
            }
            break;
        }
        case kBiteFirst:
        case kBiteSecond:
        case kBiteThird:
        {
            // Close enough (or with no one to bite): the player, if it is
            // them, held where they stand.
            AiTarget t;
            const bool has = aiTargetOf(c.w, c.player, c.m.enemy, t);
            if (!has || aiDist(c.me.pos, t.origin) < fxFromInt(48))
                holdsPlayer(c) = has && t.isPlayer && t.alive;
            const fx shove[3] = {forward[0] * 25, forward[1] * 25, 0};
            blow(c, skill.gonomeDmgOneBite, fxFromInt(9), 0, shove);
            break;
        }
        case kBiteFinish:
        {
            letGo(c);
            const fx shove[3] = {forward[0] * 25, forward[1] * 25, 0};
            blow(c, skill.gonomeDmgOneBite, fxFromInt(9), 0, shove);
            break;
        }
        default:
            break;
        }
    }

    /// Each frame: the player it holds can't walk (the game's FL_FROZEN) --
    /// for as long as it bites, and lives, and they do.
    inline void frame(AiCtx &c, int)
    {
        if (!holdsPlayer(c))
            return;
        if (c.m.activity != kActMeleeAttack1 || c.me.ai >= kAiDying || c.player.health <= 0)
        {
            letGo(c);
            return;
        }
        c.ai.playerHeld = true;
    }

    /// Its claws (attack1) from 48 off and further, its bite (attack2)
    /// closer; its long run (runlong) from over 512 off, its short one
    /// nearer. Leaving its bite lets the player go.
    inline void setActivity(AiCtx &c, std::uint8_t activity)
    {
        if (activity != kActMeleeAttack1)
            letGo(c);
        const char *name = nullptr;
        AiTarget t;
        if ((activity == kActMeleeAttack1 || activity == kActRun) && aiTargetOf(c.w, c.player, c.m.enemy, t))
        {
            const fx dist = aiDist(c.me.pos, t.origin);
            if (activity == kActMeleeAttack1)
                name = dist >= fxFromInt(48) ? "attack1" : "attack2";
            else
                name = dist <= fxFromInt(512) ? "runshort" : "runlong";
        }
        const ModelView *model = actorModel(c.a, c.me);
        const int clip = name != nullptr && model != nullptr ? model->findClip(nameHash(name)) : -1;
        if (clip < 0)
        {
            aiSetActivityBase(c, activity);
            return;
        }
        const std::uint8_t old = c.m.activity;
        c.m.activity = activity;
        c.m.idealActivity = activity;
        const bool loops = c.me.clip >= 0 && (model->clips[c.me.clip].flags & kClipLoops) != 0;
        const bool moving = (old == kActWalk || old == kActRun) && activity == kActRun;
        aiPlayClip(c, clip, (c.me.clip != clip || !loops) && !moving);
        aiSetYawSpeed(c);
    }

    /// Its guts: not from close by, nor on the run from far off, nor at what
    /// is far above or below; a throw every half second standing, every five
    /// on the move.
    inline bool checkRange1(AiCtx &c, fx dot, fx dist)
    {
        if (dist < fxFromInt(256) || (aiIsMoving(c) && dist >= fxFromInt(512)))
            return false;
        if (dist <= fxFromInt(784) && dot >= fxDot(0.5) && c.ai.now >= nextThrow(c))
        {
            AiTarget t;
            if (aiTargetOf(c.w, c.player, c.m.enemy, t))
            {
                const fx dz = c.me.pos[2] - t.origin[2];
                if (dz > fxFromInt(256) || dz < -fxFromInt(256))
                    return false;
            }
            nextThrow(c) = c.ai.now + (aiIsMoving(c) ? 5000 : 500);
            return true;
        }
        return false;
    }

    /// Its claws and its bite: close, in front, at what is on the ground.
    inline bool checkMelee1(AiCtx &c, fx dot, fx dist)
    {
        if (dist > fxFromInt(64) || dot < fxDot(0.7))
            return false;
        AiTarget t;
        return aiTargetOf(c.w, c.player, c.m.enemy, t) && t.onGround;
    }

    /// A zombie's, and in its throw nothing felt, nor its enemy lost.
    inline std::uint32_t ignoreConditions(AiCtx &c)
    {
        std::uint32_t ignore = zombie::ignoreConditions(c);
        if (c.m.activity == kActRangeAttack1)
            ignore |= kCondLightDamage | kCondHeavyDamage | kCondEnemyTooFar | kCondEnemyOccluded;
        return ignore;
    }

    /// Bullets do 15% of their harm.
    inline bool takeDamage(AiCtx &c, AiDamage &d)
    {
        if (d.type == kDmgBullet)
            d.amount = (d.amount * 15) / 100;
        if (aiAlive(c.a, c.index))
            sound(c, kAiSoundPain);
        return true;
    }

    inline const AiSchedule *scheduleOfType(AiCtx &c, int type)
    {
        return type == kSchedVictoryDance ? &slVictoryDance : aiBaseScheduleOfType(c, type);
    }

    inline bool killed(AiCtx &c)
    {
        letGo(c);
        return false;
    }

    inline void started(AiCtx &c)
    {
        c.me.health = static_cast<std::int16_t>(skillOpfor(skillLevelOf(c.w)).gonomeHealth);
        c.m.maxHealth = c.me.health;
        nextThrow(c) = c.ai.now;
    }

    inline constexpr AiClipName kClips[] = {
        {kActIdle, "idle1"},         {kActWalk, "walk"},          {kActRun, "runlong"},
        {kActMeleeAttack1, "attack1"}, {kActRangeAttack1, "attack3"}, {kActSmallFlinch, "small_flinch"},
        {kActBigFlinch, "big_flinch"}, {kActDieSimple, "diesimple"}, {kActVictoryDance, "victoryeat1"},
        {kActReset, nullptr},
    };
    inline constexpr AiClipEvent kEvents[] = {
        {"attack1", 19, kSlashRight}, {"attack1", 35, kSlashLeft},  {"attack2", 31, kBiteFirst},
        {"attack2", 41, kBiteSecond}, {"attack2", 51, kBiteThird},  {"attack2", 59, kBiteFinish},
        {"attack3", 40, kGutsGrab},   {"attack3", 62, kGutsThrow},  {nullptr, 0, 0}};

    inline const AiKind &kind()
    {
        static const AiKind k = []
        {
            AiKind k = zombie::kind();
            k.kind = static_cast<std::uint8_t>(ActorKind::Gonome);
            k.health = skillOpfor(kSkillMedium).gonomeHealth;
            k.sound = sound;
            k.animEvent = animEvent;
            k.frame = frame;
            k.setActivity = setActivity;
            k.checkRange1 = checkRange1;
            k.checkMelee1 = checkMelee1;
            k.ignoreConditions = ignoreConditions;
            k.takeDamage = takeDamage;
            k.scheduleOfType = scheduleOfType;
            k.killed = killed;
            k.started = started;
            k.clipNames = kClips;
            k.clipEvents = kEvents;
            return k;
        }();
        return k;
    }

    // ------------------------------------------------------- its guts

    /// Each frame: on its way, into the first thing it meets (not the gonome
    /// that threw it) -- hurt, or, the world, stained with blood.
    inline void gutsTick(LogicWorld &w, PlayerState &player, Projectile &shot, int ms)
    {
        ActorWorld &a = *w.actors;
        if ((shot.leftMs -= ms) <= 0 || w.world == nullptr)
        {
            shot.active = false;
            return;
        }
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
        shot.active = false;
        if (w.heard != nullptr)
            w.heard->add(CommonSound::SpitHit, shot.pos, 127, kRadiusLarge,
                         90 + static_cast<int>(hldata::detail::effectChance(w) % 21));
        const int damage = skillOpfor(skillLevelOf(w)).gonomeDmgGuts;
        if (struck == a.count)
        {
            playerHurt(player, damage, shot.pos, kDmgGeneric);
            a.got |= kGotHurt;
        }
        else if (struck >= 0)
        {
            monsterHurt(w, struck, damage, false, kHitBody, kDmgGeneric,
                        owner < a.count ? static_cast<std::int16_t>(owner) : kAiNone, shot.pos);
        }
        else
        {
            // (Red blood where it lands, and some of it thrown up.)
            const fx past[3] = {was[0] + (to[0] - was[0]) * 2, was[1] + (to[1] - was[1]) * 2,
                                was[2] + (to[2] - was[2]) * 2};
            markBloodLine(a, *w.world, was, past, false);
            effectAdd(a, kEffectBlood, shot.pos, nullptr, 0, 300);
        }
    }
} // namespace hldata::opfor::gonome
