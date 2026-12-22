#pragma once

// Opposing Force's Black Ops (monster_male_assassin, ActorKind::MaleAssassin):
// a grunt of the other side -- HlGrunt.hpp's schedules, tasks, grenades and
// squads -- who never says a word and is heard only dying (the game's
// CMOFAssassin, on CHGrunt). The opfor family's: included by HlOpfor.hpp,
// after the soldiers.
//
// What is his own: his heads and guns (massn.mdl: heads 1 a step -- white,
// black, night-vision goggles -- and guns 3 a step: an MP5, an M40A1 sniper
// rifle, nothing); the sniper rifle's one round, fired with its own clips;
// no helmet (a shot there is his head's); his kick; his health; what he
// drops -- the MP5 or the sniper rifle, and a launcher's grenades; and,
// where the map says so, his holding of his place in a fight.

namespace hldata::opfor::massn
{
    inline constexpr int kGunStep = 3;
    inline constexpr int kGunMp5 = 0, kGunSniper = 1, kGunNone = 2;
    inline constexpr int kSniperClip = 1; ///< (MASSN_SNIPER_CLIP_SIZE)

    inline int gunOf(const AiCtx &c) { return c.me.body / kGunStep; }
    inline bool sniper(const AiCtx &c) { return (c.me.item & kMassnSniper) != 0; }
    inline bool armed(const AiCtx &c) { return gunOf(c) != kGunNone && (sniper(c) || grunt::has(c, kGruntMp5)); }
    inline int clipSize(const AiCtx &c) { return sniper(c) ? kSniperClip : kGruntClip; }

    /// His "standgroundrange" (LogicKind::StandGround, his record's): how
    /// near his enemy must come before he leaves his place; 0 for none.
    inline fx standGroundOf(const AiCtx &c)
    {
        for (int i = 0; i < c.w.recordCount; ++i)
        {
            const LogicRecord &r = c.w.records[i];
            if (r.kind == static_cast<std::uint8_t>(LogicKind::StandGround) &&
                r.extra[0] == static_cast<std::uint32_t>(c.index))
                return static_cast<fx>(r.extra[1]);
        }
        return 0;
    }
    /// Whether he holds his place (`value1`: the range, 0 once his enemy
    /// has come within it).
    inline bool standingGround(const AiCtx &c) { return c.m.value1 != 0; }

    /// CheckRangeAttack1: an enemy within his range, he holds his place no
    /// longer.
    inline bool checkRange1(AiCtx &c, fx dot, fx dist)
    {
        if (!armed(c))
            return false;
        if (standingGround(c) && c.m.value1 >= dist)
            c.m.value1 = 0;
        return grunt::checkRange1(c, dot, dist);
    }
    inline void checkAmmo(AiCtx &c)
    {
        if (armed(c))
            grunt::checkAmmo(c);
    }

    /// No helmet: a shot there is his head's.
    inline bool traceAttack(AiCtx &, AiDamage &d)
    {
        if (d.group == kHitHelmet)
            d.group = kHitHead;
        return true;
    }

    /// A round: his MP5's, loose (10 degrees), or his sniper rifle's 5.56,
    /// all but exact (1 degree); as far as 2048. The MP5's first of a burst
    /// heard, as a grunt's; the rifle's each.
    inline void fire(AiCtx &c, bool first)
    {
        if (c.m.enemy != kAiNone && armed(c) && c.me.ammo > 0)
        {
            const bool rifle = sniper(c);
            ally::shoot(c, 1, rifle ? 36 : 357, 2048,
                        rifle ? skillOpfor(skillLevelOf(c.w)).plr556Bullet : skillOf(c.w).monster9mmARBullet, true);
            --c.me.ammo;
            if (!rifle)
            {
                fx breech[3];
                grunt::gunPosition(c, breech);
                aiEjectBrass(c, kPieceShell, breech);
            }
        }
        if (!first || c.w.heard == nullptr)
            return;
        if (sniper(c))
            c.w.heard->add(CommonSound::SniperFire, c.me.pos, 127, kRadiusLarge);
        else
            c.w.heard->add(aiRandomLong(c.a, 0, 1) ? CommonSound::GruntFire1 : CommonSound::GruntFire2, c.me.pos, 127,
                           kRadiusLarge);
        aiSound(c.a, kSoundCombat, c.me.pos, 384, 300);
    }

    /// His gun where he fell -- the MP5 or the sniper rifle, and a
    /// launcher's grenades (the converter's dormant records at his place) --
    /// his hands empty.
    inline void dropGun(AiCtx &c)
    {
        if (gunOf(c) == kGunNone)
            return;
        c.me.body = static_cast<std::uint8_t>(c.me.body % kGunStep + kGunNone * kGunStep);
        if (sniper(c))
            wakeDrop(c, ItemKind::Sniper);
        else if (grunt::has(c, kGruntMp5))
            wakeDrop(c, ItemKind::Mp5);
        if (grunt::has(c, kGruntLauncher))
            wakeDrop(c, ItemKind::ArGrenades);
    }

    inline void animEvent(AiCtx &c, int event)
    {
        switch (event)
        {
        case grunt::kBurst1:
            fire(c, true);
            break;
        case grunt::kBurst2:
        case grunt::kBurst3:
            fire(c, false);
            break;
        case grunt::kReload:
            if (c.w.heard != nullptr)
                c.w.heard->add(CommonSound::GruntReload, c.me.pos, 127, kRadiusLarge);
            c.me.ammo = static_cast<std::uint8_t>(clipSize(c));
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
                aiDamageTarget(c, hit, skillOpfor(skillLevelOf(c.w)).massassinKick, kDmgClub);
            }
            break;
        }
        case grunt::kCaughtEnemy:
            break; // (he says nothing)
        default:
            grunt::animEvent(c, event); // (his grenades)
            break;
        }
    }

    inline void sound(AiCtx &c, int which)
    {
        // (Only his death is heard: a grunt's.)
        if (which == kAiSoundDeath)
            grunt::sound(c, which);
    }

    /// SetActivity: a grunt's, but the sniper rifle's own clips to fire and
    /// reload with.
    inline void setActivity(AiCtx &c, std::uint8_t activity)
    {
        const char *name = nullptr;
        if (sniper(c) && activity == kActRangeAttack1)
            name = grunt::standing(c) ? "standing_m40a1" : "crouching_m40a1";
        else if (sniper(c) && activity == kActReload)
            name = "reload_m40a1";
        if (name == nullptr)
        {
            grunt::setActivity(c, activity);
            return;
        }
        const ModelView *model = actorModel(c.a, c.me);
        const int clip = model != nullptr ? model->findClip(nameHash(name)) : -1;
        c.m.activity = activity;
        c.m.idealActivity = activity;
        if (clip >= 0)
        {
            const bool loops = c.me.clip >= 0 && (model->clips[c.me.clip].flags & kClipLoops) != 0;
            aiPlayClip(c, clip, c.me.clip != clip || !loops);
            aiSetYawSpeed(c);
        }
    }

    /// Reload where he stands, facing his enemy: a grunt's hide and reload
    /// without the hiding.
    inline constexpr AiTask tlReloadHere[] = {
        {kTaskStopMoving, 0},
        {kTaskSetFailSchedule, kSchedReload},
        {kTaskWaitForMovement, 0},
        {kTaskRemember, static_cast<std::int32_t>(kMemoryInCover)},
        {kTaskFaceEnemy, 0},
        {kTaskPlaySequence, kActReload},
    };
    inline constexpr AiSchedule slReloadHere = {tlReloadHere, 6, kCondHeavyDamage | kCondHearSound, kSoundDanger,
                                                "MassnReload"};

    /// GetSchedule: a grunt's -- but in a fight, while he holds his place
    /// and his enemy lives, he reloads, shoots or waits facing it there,
    /// and never runs for cover. (A rope and a grenade heard come first,
    /// as they do for a grunt.)
    inline const AiSchedule *getSchedule(AiCtx &c)
    {
        if (!standingGround(c) || c.m.state != kStateCombat || aiHas(c, kCondEnemyDead) ||
            (c.ai.held[c.index] & (kHeldRope | kHeldLanded)))
            return grunt::getSchedule(c);
        if (aiHas(c, kCondHearSound))
        {
            const AiSound *heard = aiBestSound(c);
            if (heard != nullptr && (heard->type & kSoundDanger))
                return grunt::getSchedule(c);
        }
        c.m.count1 = grunt::kSentenceNone;
        if (aiHas(c, kCondNoAmmoLoaded))
            return &slReloadHere;
        if (aiHas(c, kCondCanRangeAttack1))
            return grunt::scheduleOfType(c, kSchedRangeAttack1);
        return grunt::scheduleOfType(c, grunt::kSchedWaitFaceEnemy);
    }

    inline bool killed(AiCtx &c)
    {
        // (Torn apart, he still drops it: GibMonster.)
        if (c.me.health < -30)
            dropGun(c);
        return false;
    }

    /// Spawn's: his clip full, his health by how hard the game is.
    inline void started(AiCtx &c)
    {
        const SkillOpfor &s = skillOpfor(skillLevelOf(c.w));
        if (c.me.ammo == 0)
            c.me.ammo = static_cast<std::uint8_t>(armed(c) ? clipSize(c) : 0);
        c.me.health = static_cast<std::int16_t>(s.massassinHealth);
        c.m.maxHealth = s.massassinHealth;
        c.m.time1 = c.ai.now + 1000; // m_flNextGrenadeCheck
        c.m.count1 = grunt::kSentenceNone;
        c.m.value1 = standGroundOf(c);
    }

    /// massn.mdl's events, at its own frames.
    inline constexpr AiClipEvent kEvents[] = {
        {"standing_mp5", 0, grunt::kBurst1},    {"standing_mp5", 2, grunt::kBurst2},
        {"standing_mp5", 4, grunt::kBurst3},    {"crouching_mp5", 0, grunt::kBurst1},
        {"crouching_mp5", 2, grunt::kBurst2},   {"crouching_mp5", 4, grunt::kBurst3},
        {"standing_m40a1", 1, grunt::kBurst1},  {"crouching_m40a1", 1, grunt::kBurst1},
        {"reload_mp5", 47, grunt::kReload},     {"reload_m40a1", 55, grunt::kReload},
        {"throwgrenade", 36, grunt::kGrenToss}, {"launchgrenade", 16, grunt::kGrenLaunch},
        {"drop_grenade", 22, grunt::kGrenDrop}, {"frontkick", 14, grunt::kKick},
        {"repel_shoot", 1, grunt::kBurst1},     {"repel_shoot", 3, grunt::kBurst2},
        {"repel_shoot", 5, grunt::kBurst3},     {"diesimple", 3, grunt::kDropGun},
        {"dieback1", 5, grunt::kDropGun},       {"diebackwards", 6, grunt::kDropGun},
        {"dieforward", 3, grunt::kDropGun},     {"dieheadshot", 1, grunt::kDropGun},
        {"diegutshot", 0, grunt::kDropGun},     {nullptr, 0, 0}};

    inline const AiKind &kind()
    {
        static const AiKind k = []
        {
            AiKind k = grunt::kind();
            k.kind = static_cast<std::uint8_t>(ActorKind::MaleAssassin);
            k.health = skillOpfor(kSkillMedium).massassinHealth;
            k.sound = sound;
            k.checkRange1 = checkRange1;
            k.checkAmmo = checkAmmo;
            k.traceAttack = traceAttack;
            k.killed = killed;
            k.animEvent = animEvent;
            k.setActivity = setActivity;
            k.started = started;
            k.getSchedule = getSchedule;
            k.clipEvents = kEvents;
            return k;
        }();
        return k;
    }
} // namespace hldata::opfor::massn
