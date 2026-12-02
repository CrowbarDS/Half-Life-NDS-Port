#pragma once

// Opposing Force's engineer (monster_human_torch_ally, ActorKind::TorchAlly):
// one of the soldiers of the player's side (HlOpforAlly.hpp) with a Desert
// Eagle and a blowtorch -- the game's CTorch. He talks and follows as they
// do; he fights with his Desert Eagle only while it is in his hand, and
// throws no grenades. His scripts have him cut doors and grates: his torch
// out, its blue flame lit (sparks where it meets something), put away. A
// shot into the gas tank on his back blows him up. The opfor family's:
// included by HlOpfor.hpp, after the soldiers.
//
// hgrunt_torch.mdl has one part of several: what is in his hands (his body:
// the Desert Eagle 0, the torch 1, nothing 2), which his clips' events
// change. (The Unified SDK names groups of a model that has more parts than
// the game's; the game's own code -- and this -- sets his body.)

namespace hldata::opfor::torch
{
    inline constexpr int kBodyEagle = 0, kBodyTorch = 1, kBodyNone = 2;
    /// His clips' events: the Desert Eagle shown (or the torch, if he has
    /// none), the torch shown, both put away, the flame lit, put out.
    inline constexpr int kShowGun = 17, kShowTorch = 18, kHideTorch = 19, kGasOn = 20, kGasOff = 21;
    inline constexpr int kClip = 8; ///< (TORCH_DEAGLE_CLIP_SIZE)
    /// The gas tank on his back (its hit group).
    inline constexpr std::uint8_t kHitTank = 8;
    /// The flame: blue, from his torch's tip (its attachment 3) to its
    /// nozzle (2), and what is within 5 of the nozzle sparks.
    inline constexpr std::uint16_t kFlameColour = 3 | 15 << 5 | 29 << 10; // (24, 121, 239)

    // His fields of AiMonster: a soldier's of his side; flag2 the flame lit.
    inline bool &gas(AiCtx &c) { return c.m.flag2; }

    inline bool eagle(const AiCtx &c) { return (c.me.item & kTorchEagle) != 0; }
    inline bool gunInHand(const AiCtx &c) { return eagle(c) && c.me.body == kBodyEagle; }

    /// CheckRangeAttack1: a soldier's, with his Desert Eagle in his hand, as
    /// far as 1024.
    inline bool checkRange1(AiCtx &c, fx dot, fx dist)
    {
        if (!gunInHand(c) || aiHas(c, kCondEnemyOccluded) || dot < fxDot(0.5) || dist > fxFromInt(1024))
            return false;
        AiTarget t;
        if (!aiTargetOf(c.w, c.player, c.m.enemy, t))
            return false;
        const fx from[3] = {c.me.pos[0], c.me.pos[1], c.me.pos[2] + fxFromInt(55)};
        fx at[3];
        for (int k = 0; k < 3; ++k)
            at[k] = c.m.enemyLkp[k] + (t.center[k] - t.origin[k]);
        return lineClear(*c.w.world, from, at);
    }
    inline bool checkRange2(AiCtx &, fx, fx) { return false; }
    inline void checkAmmo(AiCtx &c)
    {
        if (gunInHand(c))
            grunt::checkAmmo(c);
    }

    /// A round of his Desert Eagle: the player's eagle's .357, close about
    /// the aim, as far as 1024; heard, half the time a little off pitch.
    inline void fire(AiCtx &c)
    {
        if (c.m.enemy == kAiNone || c.me.ammo == 0 || !gunInHand(c))
            return;
        ally::shoot(c, 1, 71, 1024, skillOf(c.w).plr357Bullet, true);
        const int r = aiRandomLong(c.a, 0, 20);
        if (c.w.heard != nullptr)
            c.w.heard->add(CommonSound::EagleShot, c.me.pos, 127, kRadiusLarge, r <= 10 ? 95 + r : 100);
        aiSound(c.a, kSoundCombat, c.me.pos, 384, 300);
        --c.me.ammo;
    }

    /// His Desert Eagle where he fell (the converter's dormant record at his
    /// place), his hands empty.
    inline void dropGun(AiCtx &c)
    {
        if (!eagle(c) || c.me.body == kBodyNone)
            return;
        c.me.body = kBodyNone;
        wakeDrop(c, ItemKind::Eagle);
    }

    inline void gasOff(AiCtx &c) { gas(c) = false; }

    inline void animEvent(AiCtx &c, int event)
    {
        switch (event)
        {
        case grunt::kBurst1:
            fire(c);
            break;
        case grunt::kBurst2:
        case grunt::kBurst3:
        case grunt::kGrenToss:
        case grunt::kGrenLaunch:
        case grunt::kGrenDrop:
            break; // (one shot a clip; no grenades)
        case grunt::kReload:
            if (c.w.heard != nullptr)
                c.w.heard->add(CommonSound::EagleReload, c.me.pos, 127, kRadiusLarge);
            c.me.ammo = static_cast<std::uint8_t>(kClip);
            aiClear(c, kCondNoAmmoLoaded);
            break;
        case grunt::kDropGun:
            dropGun(c);
            break;
        case grunt::kKick:
        {
            const std::int16_t hit = aiHullAttack(c, 70, 0, 0);
            if (hit != kAiNone)
            {
                fx forward[3];
                aiForward(c.me.yaw, forward);
                hldata::detail::aiPunch(c, hit, fxFromInt(15), 0);
                const fx shove[3] = {forward[0] * 100, forward[1] * 100, fxFromInt(50)};
                hldata::detail::aiShove(c, hit, shove);
                aiDamageTarget(c, hit, skillOpfor(skillLevelOf(c.w)).torchAllyKick, kDmgClub);
            }
            break;
        }
        case kShowGun:
            c.me.body = static_cast<std::uint8_t>(eagle(c) ? kBodyEagle : kBodyTorch);
            break;
        case kShowTorch:
            c.me.body = kBodyTorch;
            break;
        case kHideTorch:
            c.me.body = kBodyNone;
            break;
        case kGasOn:
        {
            gas(c) = true;
            fx tip[3];
            if (actorAttachment(c.a, c.me, 3, tip))
                sparksAdd(c.a, tip);
            break;
        }
        case kGasOff:
            gasOff(c);
            break;
        default:
            ally::animEvent(c, event); // (his word on sighting)
            break;
        }
    }

    /// TraceAttack: a bullet, a cut, a blast or a club into his gas tank
    /// blows him up -- more than all his health, in pieces; a blast round
    /// him (as much as his health, 75 at most, to 125), and sparks.
    inline bool traceAttack(AiCtx &c, AiDamage &d)
    {
        if (d.group == kHitTank && (d.type & (kDmgBullet | kDmgSlash | kDmgBlast | kDmgClub)) && c.me.health > 0)
        {
            d.type = kDmgAlwaysGib | kDmgBlast;
            d.amount = c.me.health + 1;
            gasOff(c);
            hldata::detail::aiSay(c, aiRandomLong(c.a, 0, 1) ? CommonSound::Ricochet1 : CommonSound::Ricochet2);
            const fx at[3] = {c.me.pos[0], c.me.pos[1], c.me.pos[2] + fxFromInt(48)};
            explodeAt(c.w, c.player, at, 15, true, true, false, 0, true, nullptr, nullptr);
            const int most = c.m.maxHealth < 75 ? c.m.maxHealth : 75;
            radiusDamage(c.w, c.player, c.me.pos, most, 125, c.index, kDmgBlast, c.index);
        }
        return ally::traceAttack(c, d);
    }

    inline bool killed(AiCtx &c)
    {
        gasOff(c);
        if (c.me.health < -30)
            dropGun(c);
        return ally::killed(c);
    }

    /// PrescheduleThink: a soldier's; and, the flame lit, it burns -- seen,
    /// and sparking on what is just in front of it.
    inline void prescheduleThink(AiCtx &c)
    {
        grunt::prescheduleThink(c);
        if (!gas(c) || c.me.ai >= kAiDying)
            return;
        static constexpr int kEnds[2] = {3, 2};
        fx ends[2][3];
        if (!actorAttachments(c.a, c.me, kEnds, 2, ends))
            return;
        Effect &flame = effectAdd(c.a, kEffectBeam, ends[0], ends[1], 1, 150);
        flame.colour = kFlameColour;
        fx forward[3];
        aiForward(c.me.yaw, forward);
        const fx to[3] = {ends[1][0] + forward[0] * 5, ends[1][1] + forward[1] * 5, ends[1][2]};
        if (c.w.world != nullptr && traceShot(*c.w.world, ends[1], to).fraction < kFractionOne)
            sparksAdd(c.a, to);
    }

    /// Spawn's: his Desert Eagle loaded, if he has one; his voice.
    inline void started(AiCtx &c)
    {
        if (c.me.ammo == 0)
            c.me.ammo = static_cast<std::uint8_t>(eagle(c) ? kClip : 0);
        c.m.count1 = grunt::kSentenceNone;
        c.m.talk.voicePitch = 95;
        talk::started(c);
    }

    /// His clips' events, at their own frames.
    inline constexpr AiClipEvent kEvents[] = {
        {"standing_mp5", 0, grunt::kBurst1},  {"crouching_mp5", 0, grunt::kBurst1},
        {"reload_mp5", 47, grunt::kReload},   {"frontkick", 14, grunt::kKick},
        {"advance_signal", 1, grunt::kCaughtEnemy}, {"repel_shoot", 1, grunt::kBurst1},
        {"diesimple", 3, grunt::kDropGun},    {"dieback1", 5, grunt::kDropGun},
        {"diebackwards", 6, grunt::kDropGun}, {"dieforward", 3, grunt::kDropGun},
        {"dieheadshot", 1, grunt::kDropGun},  {"diegutshot", 0, grunt::kDropGun},
        {"cut_floor_grate", 15, kShowTorch},  {"wounded", 1, kHideTorch},
        {"get_up", 1, kHideTorch},            {"get_up", 45, kShowTorch},
        {"pull_torch_wgun", 20, kHideTorch},  {"pull_torch_wgun", 50, kShowTorch},
        {"pull_torch_wgun", 85, kGasOn},      {"store_torch", 1, kShowTorch},
        {"store_torch", 36, kGasOff},         {"store_torch", 65, kHideTorch},
        {"store_torch", 78, kShowGun},        {"pull_torch_nogun", 1, kShowTorch},
        {"pull_torch_nogun", 22, kGasOn},     {"cut_door_wgun", 170, kGasOff},
        {"cut_door_wgun", 189, kHideTorch},   {"cut_door_wgun", 193, kShowGun},
        {"cut_door_nogun", 165, kGasOff},     {nullptr, 0, 0}};

    inline const AiKind &kind()
    {
        static const AiKind k = []
        {
            AiKind k = ally::kind();
            k.kind = static_cast<std::uint8_t>(ActorKind::TorchAlly);
            k.health = skillOpfor(kSkillMedium).torchAllyHealth;
            k.checkRange1 = checkRange1;
            k.checkRange2 = checkRange2;
            k.checkAmmo = checkAmmo;
            k.traceAttack = traceAttack;
            k.killed = killed;
            k.animEvent = animEvent;
            k.prescheduleThink = prescheduleThink;
            k.started = started;
            k.clipEvents = kEvents;
            return k;
        }();
        return k;
    }
} // namespace hldata::opfor::torch
