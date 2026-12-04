#pragma once

// Race X's soldier (monster_shocktrooper, ActorKind::ShockTrooper): a grunt
// in all he chooses to do (HlGrunt.hpp's schedules, tasks and grenade check,
// in his own voice: ST_, the talk table's kVoiceTrooper) -- the game's
// CShockTrooper, a copy of CHGrunt. The opfor family's: included by
// HlOpfor.hpp, after the soldiers.
//
// What is his own: the shock roach on his arm, which fires a bolt
// (HlOpforShock.hpp) at most every 0.11 s, from 8 charges that come back
// one a second; spores for grenades (below), thrown from above his head;
// his kick; his eyes, which blink every 3 to 7 seconds (his skins 1..3 a
// tenth of a second each); his pain; his green blood and an alien's pieces;
// and that he hates the alien grunts and the gargantuas above all.
//
// A spore (kShotSpore: CSpore, a grenade's): thrown at half the world's
// pull, it bounces off what cannot be hurt (and loses half its speed each
// time it touches the floor), bursts at once against what can, or after 4
// s: what it touched takes the spore's damage, and all within 200 units
// a blast of it.

namespace hldata::opfor::spore
{
    /// A soldier's spore flies this long before it bursts.
    inline constexpr int kFuseMs = 4000;
    inline constexpr int kRadius = 200;
    /// CSpore's MOVETYPE_BOUNCE at the AI's friction 0.7 (2 - 0.7 of what
    /// goes into a wall taken off), and half its speed lost each touch of
    /// the floor (a hundred a second: 0.5 to the tenth a millisecond, Q30).
    inline constexpr hldata::detail::Toss kToss = {5325, 1001836546};
    /// The spore launcher's grenade (kShotSporeThrown): its fuse; it comes
    /// back off a wall as fast as it went in (no friction: 2 of it taken
    /// off), and loses half its speed on the floor as the soldier's.
    inline constexpr int kThrownFuseMs = 2000;
    inline constexpr hldata::detail::Toss kTossThrown = {8192, 1001836546};
    /// Its rocket (kShotSporeRocket): how long it may fly before it is let go.
    inline constexpr int kRocketMs = 6000;

    inline Projectile *toss(ActorWorld &a, const fx *from, const fx *velocity)
    {
        return projectileAdd(a, kShotSpore, from, velocity, kFuseMs);
    }

    /// Whose it is, to those it hurts: the player's (the launcher's), or no
    /// one's (a soldier's, a spore plant's) -- which may strike the player.
    inline bool noOnes(const Projectile &shot)
    {
        return shot.kind == kShotSpore || shot.kind == kShotSporePlant;
    }
    inline std::int16_t by(const Projectile &shot)
    {
        return noOnes(shot) ? kAiNone : kAiPlayer;
    }

    /// It bursts: heard, a green splash and glow, and its blast.
    inline void burst(LogicWorld &w, PlayerState &player, Projectile &shot)
    {
        shot.active = false;
        if (w.heard != nullptr)
            w.heard->add(CommonSound::SporeImpact, shot.pos, 127, kRadiusLarge);
        if (w.actors != nullptr)
        {
            effectAdd(*w.actors, kEffectSplat, shot.pos, nullptr, 64, 500);
            Effect &glow = effectAdd(*w.actors, kEffectSprite, shot.pos, nullptr, 48, 300);
            glow.sprite = static_cast<std::uint16_t>(CommonSprite::Glow);
            glow.colour = 0x1388; // (green: 8, 28, 4)
        }
        radiusDamage(w, player, shot.pos, skillOpfor(skillLevelOf(w)).plrSpore, kRadius, -1, kDmgBlast, by(shot));
    }

    /// The first thing a spore going from its place to `to` meets that can
    /// be hurt: an actor's index, a.count for the player (not the player's
    /// own spores: the game's never touch who let them go), or -1; and how
    /// far along (Q30) in `reach`.
    inline int struckOn(LogicWorld &w, const PlayerState &player, const Projectile &shot, const fx *to,
                        std::int64_t &reach)
    {
        ActorWorld &a = *w.actors;
        reach = kFractionOne;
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
        if (player.health > 0 && noOnes(shot))
        {
            const fx tall = player.ducked ? kCrouchedFeet : kStandingFeet;
            const fx lo[3] = {player.origin[0] - fxFromInt(16), player.origin[1] - fxFromInt(16), player.origin[2] - tall};
            const fx hi[3] = {player.origin[0] + fxFromInt(16), player.origin[1] + fxFromInt(16), player.origin[2] + tall};
            std::int64_t enter;
            if (lineEntersBox(shot.pos, to, lo, hi, enter) && enter < reach)
            {
                reach = enter;
                struck = a.count;
            }
        }
        return struck;
    }

    /// What it met, `reach` along: taken there, its damage to that, and it
    /// bursts.
    inline void strike(LogicWorld &w, PlayerState &player, Projectile &shot, const fx *to, int struck,
                       std::int64_t reach)
    {
        ActorWorld &a = *w.actors;
        const int damage = skillOpfor(skillLevelOf(w)).plrSpore;
        for (int k = 0; k < 3; ++k)
            shot.pos[k] += static_cast<fx>((static_cast<std::int64_t>(to[k] - shot.pos[k]) * reach) >> kFractionShift);
        if (struck == a.count)
        {
            playerHurt(player, damage, shot.pos, kDmgGeneric);
            a.got |= kGotHurt;
        }
        else if (struck >= 0)
        {
            monsterHurt(w, struck, damage, false, kHitGeneric, kDmgGeneric, by(shot), shot.pos);
        }
        burst(w, player, shot);
    }

    /// The launcher's rocket: straight on, and it bursts at the first thing
    /// it meets, the world too.
    inline void rocketTick(LogicWorld &w, PlayerState &player, Projectile &shot, int ms)
    {
        if ((shot.leftMs -= ms) <= 0 || w.world == nullptr)
        {
            shot.active = false;
            return;
        }
        fx to[3];
        for (int k = 0; k < 3; ++k)
            to[k] = shot.pos[k] + fxTimesMs(shot.velocity[k], ms);
        std::int64_t reach;
        const int struck = struckOn(w, player, shot, to, reach);
        const Trace t = tracePoint(*w.world, shot.pos, to);
        if (struck >= 0 && (t.startSolid || reach <= t.fraction))
        {
            strike(w, player, shot, to, struck, reach);
            return;
        }
        if (t.startSolid || t.fraction < kFractionOne)
        {
            for (int k = 0; k < 3; ++k)
                shot.pos[k] = t.startSolid ? shot.pos[k] : t.endPos[k];
            burst(w, player, shot);
            return;
        }
        for (int k = 0; k < 3; ++k)
            shot.pos[k] = to[k];
    }

    inline void tick(LogicWorld &w, PlayerState &player, Projectile &shot, int ms)
    {
        ActorWorld &a = *w.actors;
        if ((shot.leftMs -= ms) <= 0 || w.world == nullptr)
        {
            burst(w, player, shot);
            return;
        }
        // (The soldier's at half the world's pull; the launcher's and a
        // spore plant's at all of it.)
        const bool thrown = shot.kind != kShotSpore;
        shot.velocity[2] -= fxTimesMs(thrown ? gravityOf(player) : gravityOf(player) / 2, ms);
        fx to[3];
        for (int k = 0; k < 3; ++k)
            to[k] = shot.pos[k] + fxTimesMs(shot.velocity[k], ms);
        // Against what can be hurt: it takes the spore's damage, and the
        // spore bursts.
        const int damage = skillOpfor(skillLevelOf(w)).plrSpore;
        std::int64_t reach;
        const int struck = struckOn(w, player, shot, to, reach);
        const Trace t = tracePoint(*w.world, shot.pos, to);
        if (struck >= 0 && (t.startSolid || reach <= t.fraction))
        {
            strike(w, player, shot, to, struck, reach);
            return;
        }
        // Off the world: it bounces (heard faintly while in the air), and
        // what is about hears the danger, at most once a second.
        if (!t.startSolid && t.fraction < kFractionOne)
        {
            const int met = hldata::detail::tossBounce(shot.velocity, t, thrown ? kTossThrown : kToss, ms,
                                                       gravityOf(player));
            hldata::detail::tossOn(*w.world, t, shot.velocity, ms, to, true);
            if (met == hldata::detail::kTossBounced && w.heard != nullptr &&
                !fxLengthAtMost(shot.velocity, fxFromInt(60)))
                w.heard->add(CommonSound::SporeBounce, shot.pos, 32, kRadiusLarge);
            // (`sprite`: its fuse, in sixteenths of a second, when it was
            // last heard; 0xFFFF never.)
            if (shot.sprite == 0xFFFF || shot.sprite * 16 - shot.leftMs >= 1000)
            {
                aiSound(a, kSoundDanger, shot.pos, damage * 10 / 4, 300);
                shot.sprite = static_cast<std::uint16_t>(shot.leftMs / 16);
            }
        }
        for (int k = 0; k < 3; ++k)
            shot.pos[k] = t.startSolid ? shot.pos[k] : to[k];
    }
} // namespace hldata::opfor::spore

namespace hldata::opfor::roach
{
    // The roach off a shock trooper's arm (monster_shockroach,
    // ActorKind::ShockRoach: COFShockRoach, a copy of the headcrab): it
    // hops at what it hates as a crab does (HlAiMonsters.hpp's), silent but
    // for its model's own sounds and its bite; nothing hurts it for its
    // first two seconds, nothing tears it apart, and it dies of itself
    // after its lifespan (sk_shockroach_lifespan: 10 s). A map with shock
    // troopers keeps a few of them asleep (the converter's), and a trooper
    // that falls wakes one where he falls (release). One that jumps at a
    // player with no shock rifle becomes theirs (touch).

    // Its fields of AiMonster: a crab's, and -- as it is no talker --
    // talk.fearTime when it was born.
    inline std::int32_t &born(AiCtx &c) { return c.m.talk.fearTime; }

    inline int yawSpeed(AiCtx &c)
    {
        switch (c.m.activity)
        {
        case kActIdle:
        case kActLeap:
        case kActFall:
        case kActTurnLeft:
        case kActTurnRight: return 90;
        default: return 30;
        }
    }

    inline void animEvent(AiCtx &c, int event)
    {
        if (event == headcrab::kJumpAttack)
            headcrab::jumpAt(c, false);
    }

    /// LeapTouch: what it lands on, if not of its kind, is bitten while it
    /// is in the air -- but a player who has no shock rifle has one now:
    /// the roach itself (GiveNamedItem), gone into their hands.
    inline void touch(AiCtx &c, std::int16_t other)
    {
        AiTarget t;
        if (!aiTargetOf(c.w, c.player, other, t) || t.cls == aiClassify(c))
            return;
        // On a player with no shock rifle: it is theirs, and gone into it.
        if (t.isPlayer && !hasWeapon(c.player, kWeaponShock) &&
            hldata::detail::itemTake(c.player, static_cast<std::uint8_t>(ItemKind::ShockRifle), c.a.got))
        {
            c.a.got |= kGotItem;
            c.m.touchArmed = false;
            c.me.active = false;
            actorPlaceBox(c.a, c.index);
            return;
        }
        if (c.m.inAir)
        {
            hldata::detail::aiSayNear(c, CommonSound::RoachBite);
            aiDamageTarget(c, other, skillOpfor(skillLevelOf(c.w)).shockroachDmgBite, kDmgSlash);
        }
        c.m.touchArmed = false;
    }

    inline bool startTask(AiCtx &c, const AiTask &task)
    {
        if (task.task != kTaskRangeAttack1)
            return false;
        c.m.idealActivity = kActRangeAttack1;
        c.m.touchArmed = true;
        return true;
    }

    /// Its lifespan up: it dies, whole.
    inline void prescheduleThink(AiCtx &c)
    {
        if (c.ai.now - born(c) >= skillOpfor(skillLevelOf(c.w)).shockroachLifespan * 1000 && c.me.health > 0)
            aiDamageTarget(c, c.index, c.me.health, kDmgNeverGib);
    }

    /// Nothing of acid, nothing for its first two seconds; never in pieces.
    inline bool takeDamage(AiCtx &c, AiDamage &d)
    {
        if ((d.type & kDmgAcid) || c.ai.now - born(c) < 2000)
            d.amount = 0;
        d.type = (d.type & ~kDmgAlwaysGib) | kDmgNeverGib;
        return true;
    }

    inline void started(AiCtx &c)
    {
        c.me.health = static_cast<std::int16_t>(skillOpfor(skillLevelOf(c.w)).shockroachHealth);
        c.m.maxHealth = c.me.health;
        born(c) = c.ai.now;
    }

    inline constexpr AiClipEvent kEvents[] = {{"jump", 0, headcrab::kJumpAttack},
                                              {"jump_variation1", 0, headcrab::kJumpAttack},
                                              {"jump_variation2", 0, headcrab::kJumpAttack},
                                              {nullptr, 0, 0}};

    inline const AiKind &kind()
    {
        static const AiKind k = []
        {
            AiKind k = headcrab::kind();
            k.kind = static_cast<std::uint8_t>(ActorKind::ShockRoach);
            k.health = skillOpfor(kSkillMedium).shockroachHealth;
            k.yawSpeed = yawSpeed;
            k.sound = nullptr; // (its model's clips are its voice)
            k.animEvent = animEvent;
            k.touch = touch;
            k.startTask = startTask;
            k.prescheduleThink = prescheduleThink;
            k.takeDamage = takeDamage;
            k.started = started;
            k.clipEvents = kEvents;
            return k;
        }();
        return k;
    }

    /// A sleeping roach woken at `at` (a fallen trooper's feet), facing
    /// `yaw`: false if the map has none left asleep.
    inline bool release(LogicWorld &w, const fx *at, std::uint16_t yaw)
    {
        ActorWorld &a = *w.actors;
        if (a.records == nullptr || w.world == nullptr)
            return false;
        for (int slot = 0; slot < a.recordCount && slot < a.count; ++slot)
        {
            const ActorRecord &record = a.records[slot];
            if (record.kind != static_cast<std::uint8_t>(ActorKind::ShockRoach) || !(record.flags & kActorDormant) ||
                a.states[slot].active)
                continue;
            ActorRecord born = record;
            for (int k = 0; k < 3; ++k)
                born.origin[k] = at[k];
            born.yaw = yaw;
            actorSetup(a, slot, born, *w.world);
            a.states[slot].flags &= static_cast<std::uint8_t>(~kActorDormant);
            aiForget(a, slot);
            actorPlaceBox(a, slot);
            return true;
        }
        return false;
    }
} // namespace hldata::opfor::roach

namespace hldata::opfor::trooper
{
    // strooper.mdl's weapons group: the roach on his arm (0), or none (1).
    inline constexpr int kRoachGone = 1;

    // His fields of AiMonster: time1 his next grenade check, time2 his next
    // pain, flag1 that he means to throw, count1 his line to say, vec1 the
    // throw (a grunt's); time3 his last shot; and, as he is no talker,
    // talk.fearTime his last charge back, talk.healTime when his eyes next
    // close.
    inline std::int32_t &lastShot(AiCtx &c) { return c.m.time3; }
    inline std::int32_t &lastCharge(AiCtx &c) { return c.m.talk.fearTime; }
    inline std::int32_t &blinkAt(AiCtx &c) { return c.m.talk.healTime; }

    // His question, and the answer (g_fShockTrooperQuestion: not the
    // grunts'). Not a save's.
    inline int asked = 0;

    /// FOkToSpeak: nobody has just spoken (the talkers' wait); gagged, only
    /// in a fight.
    inline bool okToSpeak(const AiCtx &c)
    {
        if (c.ai.now <= c.ai.talkWait)
            return false;
        return !((c.me.flags & kActorGag) && c.m.state != kStateCombat);
    }

    /// A line of his `group` (ST_GREN ... ST_MONST), at the grunts' 0.35 of
    /// full; nobody speaks for a second and a half or two (JustSpoke).
    inline void say(AiCtx &c, int group)
    {
        c.ai.talkWait = c.ai.now + 1500 + aiRandomLong(c.a, 0, 500);
        c.m.count1 = grunt::kSentenceNone;
        talk::say(c, talk::lineOfVoice(c, kVoiceTrooper, group), grunt::kGruntLineVolume, kRadiusLarge);
    }

    /// Where his bolts leave from (GetGunPosition: the roach's mouth, 32 on
    /// along the way he faces -- about 73 ahead and 16 to his right, 56
    /// up, or 40 crouched).
    inline void gunPosition(const AiCtx &c, fx *at)
    {
        fx forward[3], right[3];
        aiForward(c.me.yaw, forward);
        aiRight(c.me.yaw, right);
        for (int k = 0; k < 2; ++k)
            at[k] = c.me.pos[k] + forward[k] * 73 + right[k] * 16;
        at[2] = c.me.pos[2] + fxFromInt(grunt::standing(c) ? 56 : 40);
    }

    /// CheckRangeAttack1: a grunt's, and not within 0.175 s of his last.
    inline bool checkRange1(AiCtx &c, fx dot, fx dist)
    {
        return c.ai.now - lastShot(c) > 175 && grunt::checkRange1(c, dot, dist);
    }

    /// Shoot: a bolt at his enemy's middle, a charge spent.
    inline void shoot(AiCtx &c)
    {
        if (c.m.enemy == kAiNone || c.ai.now - lastShot(c) <= 110)
            return;
        AiTarget t;
        if (!aiTargetOf(c.w, c.player, c.m.enemy, t))
            return;
        fx gun[3];
        gunPosition(c, gun);
        const fx way[3] = {t.center[0] - gun[0], t.center[1] - gun[1], t.center[2] - gun[2]};
        shock::fire(c.a, gun, way);
        if (c.me.ammo > 0)
            --c.me.ammo;
        lastShot(c) = c.ai.now;
    }

    inline constexpr int kShoot = grunt::kBurst1;

    /// His roach off his arm (his death's event, or torn apart: GibMonster),
    /// alive, where he falls -- if a sleeping one is left for it.
    inline void dropRoach(AiCtx &c)
    {
        if (c.me.body == kRoachGone)
            return;
        c.me.body = kRoachGone;
        roach::release(c.w, c.me.pos, c.me.yaw);
    }

    inline void animEvent(AiCtx &c, int event)
    {
        switch (event)
        {
        case kShoot:
        {
            fx gun[3];
            gunPosition(c, gun);
            Effect &flash = effectAdd(c.a, kEffectSprite, gun, nullptr, 12, 100);
            flash.sprite = static_cast<std::uint16_t>(CommonSprite::Glow);
            flash.colour = 0x7BC4; // (cyan: 4, 30, 30)
            shoot(c);
            if (c.w.heard != nullptr)
                c.w.heard->add(CommonSound::ShockFire, c.me.pos, 127, kRadiusLarge);
            aiSound(c.a, kSoundCombat, c.me.pos, 384, 300);
            break;
        }
        case grunt::kGrenToss:
        {
            // (From above his head, as the game's: 98 up.)
            const fx from[3] = {c.me.pos[0], c.me.pos[1], c.me.pos[2] + fxFromInt(98)};
            spore::toss(c.a, from, c.m.vec1);
            c.m.flag1 = false;
            c.m.time1 = c.ai.now + 6000;
            break;
        }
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
                aiDamageTarget(c, hit, skillOpfor(skillLevelOf(c.w)).shocktrooperKick, kDmgClub);
            }
            break;
        }
        case grunt::kCaughtEnemy:
            if (okToSpeak(c))
                say(c, kSpeakAlert);
            break;
        case grunt::kDropGun:
            dropRoach(c);
            break;
        default:
            // (His reload's event is the game's and does nothing: his
            // charges come back by themselves.)
            break;
        }
    }

    inline void sound(AiCtx &c, int which)
    {
        switch (which)
        {
        case kAiSoundIdle:
            // A grunt's idle talk, with his own question.
            if (okToSpeak(c) && (asked != 0 || aiRandomLong(c.a, 0, 1)))
            {
                if (asked == 0)
                {
                    switch (aiRandomLong(c.a, 0, 2))
                    {
                    case 0: say(c, kSpeakCheck); asked = 1; break;
                    case 1: say(c, kSpeakQuestion); asked = 2; break;
                    default: say(c, kSpeakIdle); break;
                    }
                }
                else
                {
                    say(c, asked == 1 ? kSpeakClear : kSpeakAnswer);
                    asked = 0;
                }
            }
            break;
        case kAiSoundPain:
            // A grunt's: five times in seven, at most once a second -- his
            // own five.
            if (c.ai.now > c.m.time2)
            {
                const int pick = aiRandomLong(c.a, 0, 6);
                if (pick <= 4)
                    hldata::detail::aiSay(c, static_cast<CommonSound>(static_cast<int>(CommonSound::TrooperPain1) + pick));
                c.m.time2 = c.ai.now + 1000;
            }
            break;
        default:
            // (He dies as his model's clips say: their own sounds.)
            break;
        }
    }

    /// IRelationship: the alien grunts and the gargantuas above all.
    inline int relationship(AiCtx &c, std::int16_t target, int base)
    {
        if (target >= 0 && target < c.a.count &&
            (c.a.states[target].kind == static_cast<std::uint8_t>(ActorKind::AlienGrunt) ||
             c.a.states[target].kind == static_cast<std::uint8_t>(ActorKind::Gargantua)))
            return kRelNemesis;
        return base;
    }

    /// MonsterThink's own: a charge back each second, and his blink.
    inline void prescheduleThink(AiCtx &c)
    {
        grunt::prescheduleThink(c);
        const SkillOpfor &s = skillOpfor(skillLevelOf(c.w));
        if (c.ai.now - lastCharge(c) >= s.shocktrooperRchgspeed * 1000 && c.me.ammo < s.shocktrooperMaxcharge)
        {
            ++c.me.ammo;
            lastCharge(c) = c.ai.now;
        }
        const std::int32_t into = c.ai.now - blinkAt(c);
        if (into < 0)
            c.me.skin = 0;
        else if (into < 300)
            c.me.skin = static_cast<std::uint8_t>(into < 100 ? 1 : (into < 200 ? 2 : 3));
        else
        {
            c.me.skin = 0;
            blinkAt(c) = c.ai.now + aiRandomLong(c.a, 3000, 7000);
        }
    }

    /// Spawn's: his charges full, his health by how hard the game is, his
    /// voice (half of them higher: a grunt's), his eyes open.
    inline void started(AiCtx &c)
    {
        const SkillOpfor &s = skillOpfor(skillLevelOf(c.w));
        c.me.ammo = static_cast<std::uint8_t>(s.shocktrooperMaxcharge);
        c.me.health = static_cast<std::int16_t>(s.shocktrooperHealth);
        c.m.maxHealth = s.shocktrooperHealth;
        c.m.time1 = c.ai.now + 1000;
        c.m.count1 = grunt::kSentenceNone;
        lastShot(c) = lastCharge(c) = c.ai.now;
        blinkAt(c) = c.ai.now + 3000;
        const std::uint32_t who = static_cast<std::uint32_t>(c.index + 1) * 2654435761u;
        c.m.talk.voicePitch = static_cast<std::uint8_t>((who >> 31) ? 109 + ((who >> 20) & 7) : 100);
    }

    inline bool killed(AiCtx &c)
    {
        // (Torn apart, his roach still gets away: GibMonster.)
        if (c.me.health < -30)
            dropRoach(c);
        return false;
    }

    /// strooper.mdl's events, at its own frames.
    inline constexpr AiClipEvent kEvents[] = {
        {"standing_mp5", 3, kShoot},          {"crouching_mp5", 2, kShoot},
        {"throwgrenade", 40, grunt::kGrenToss}, {"frontkick", 14, grunt::kKick},
        {"frontkick", 25, grunt::kKick},      {"advance_signal", 11, grunt::kCaughtEnemy},
        {"diesimple", 3, grunt::kDropGun},    {"dieback1", 5, grunt::kDropGun},
        {"diebackwards", 6, grunt::kDropGun}, {"dieforward", 13, grunt::kDropGun},
        {"dieheadshot", 1, grunt::kDropGun},  {"diegutshot", 10, grunt::kDropGun},
        {nullptr, 0, 0}};

    inline const AiKind &kind()
    {
        static const AiKind k = []
        {
            AiKind k = grunt::kind();
            k.kind = static_cast<std::uint8_t>(ActorKind::ShockTrooper);
            k.health = skillOpfor(kSkillMedium).shocktrooperHealth;
            k.relationship = relationship;
            k.sound = sound;
            k.checkRange1 = checkRange1;
            k.traceAttack = nullptr; // (no helmet)
            k.killed = killed;
            k.animEvent = animEvent;
            k.prescheduleThink = prescheduleThink;
            k.started = started;
            k.clipEvents = kEvents;
            return k;
        }();
        return k;
    }
} // namespace hldata::opfor::trooper
