#pragma once

// Opposing Force's medic (monster_human_medic_ally, ActorKind::MedicAlly):
// one of the soldiers of the player's side (HlOpforAlly.hpp) with a pistol
// and a needle -- the game's CMedicAlly. A soldier hurt to 20 calls the
// nearest medic out of a fight, who walks to him and heals him five at a
// time from what he carries; the player is healed while he holds USE on
// him (a tap is the follow of every soldier). The opfor family's: included
// by HlOpfor.hpp, after the soldiers.
//
// Three of the game's slips are not kept: a medic who was following the
// player when a soldier called him came and did not heal; the needle's
// sound was heard at his first heal only; and what he carries went below
// nothing, and he healed on.

namespace hldata::opfor::medic
{
    // hgrunt_medic.mdl's body groups: two heads a step of 1, and one group
    // of what is in his hand, 2 a step: his Desert Eagle, his Glock, the
    // needle, nothing. What he came with is his record's (the map's), what
    // he holds now his own body's.
    inline constexpr int kGunStep = 2;
    inline constexpr int kHandEagle = 0, kHandGlock = 1, kHandNeedle = 2, kHandNone = 3;

    // His own, in a monster's spare fields: what he has left to heal with
    // (vec1[0]); when the player's USE next counts (vec1[1], ms); a press
    // of USE not yet a follow (vec1[2]: when it came; -1 held into a heal);
    // when he last said he has nothing to heal with (time1); healing
    // (flag1); his needle heard this heal (flag2); healing the player
    // (flag3). A soldier waits `value2` (ms) before he calls again.
    inline fx &charge(AiCtx &c) { return c.m.vec1[0]; }
    inline fx &nextUse(AiCtx &c) { return c.m.vec1[1]; }
    inline fx &pressed(AiCtx &c) { return c.m.vec1[2]; }

    inline int handOf(const AiCtx &c) { return c.me.body / kGunStep; }
    inline int headOf(const AiCtx &c) { return c.me.body % kGunStep; }
    inline void hand(AiCtx &c, int what) { c.me.body = static_cast<std::uint8_t>(headOf(c) + what * kGunStep); }
    /// What he came with (his record's body: the map's "weapons").
    inline int gunOf(const AiCtx &c)
    {
        return c.index < c.a.recordCount && c.a.records != nullptr ? c.a.records[c.index].body / kGunStep : kHandGlock;
    }
    inline bool armed(const AiCtx &c) { return gunOf(c) != kHandNone; }
    inline int clipSize(const AiCtx &c)
    {
        const int gun = gunOf(c);
        return gun == kHandNone ? 0 : gun == kHandNeedle ? 1 : 9;
    }

    inline bool isMedic(const ActorState &actor) { return actor.kind == static_cast<std::uint8_t>(ActorKind::MedicAlly); }

    // ------------------------------------------------------------ schedules

    inline constexpr AiTask tlDrawNeedle[] = {
        {kTaskStopMoving, 0},        {kTaskSetFailSchedule, kSchedTargetChase},
        {kTaskPlaySequenceFaceTarget, kActArm}, {kTaskMoveToTargetRange, 50},
        {kTaskFaceTarget, 0}};
    inline constexpr AiSchedule slDrawNeedle = {tlDrawNeedle, 5, 0, 0, "Draw Needle"};
    inline constexpr AiTask tlNewHealTarget[] = {
        {kTaskSetFailSchedule, kSchedTargetChase}, {kTaskMoveToTargetRange, 50}, {kTaskFaceTarget, 0}};
    inline constexpr AiSchedule slNewHealTarget = {tlNewHealTarget, 3, 0, 0, "New Heal Target"};
    inline constexpr AiTask tlDrawGun[] = {{kTaskPlaySequence, kActDisarm}, {kTaskWaitForMovement, 0}};
    inline constexpr AiSchedule slDrawGun = {tlDrawGun, 2, 0, 0, "Draw Gun"};
    inline constexpr AiTask tlHealTarget[] = {{kTaskMeleeAttack2, 0}, {kTaskWait, 200}, {kTaskTlkHeadReset, 0}};
    inline constexpr AiSchedule slHealTarget = {tlHealTarget, 3, 0, 0, "Medic Ally Heal Target"};

    // -------------------------------------------------------------- healing

    /// Done healing: his needle put away in the schedule that follows, no
    /// one his to heal or follow.
    inline void stopHealing(AiCtx &c)
    {
        c.m.flag1 = false;
        c.m.flag3 = false;
        c.m.flag2 = false;
        c.m.targetEnt = kAiNone;
        aiRouteClear(c);
    }

    /// The soldier he is on his way to heal: `patient`'s medic.
    inline std::int16_t comingFor(AiCtx &c, std::int16_t patient)
    {
        for (int i = 0; i < c.a.count; ++i)
        {
            if (!c.a.states[i].active || !isMedic(c.a.states[i]) || !aiAlive(c.a, i))
                continue;
            const AiMonster *m = aiFind(c.a, i);
            if (m != nullptr && m->flag1 && !m->flag3 && m->targetEnt == patient)
                return static_cast<std::int16_t>(i);
        }
        return kAiNone;
    }

    inline bool sameLeader(AiCtx &c, std::int16_t other)
    {
        const AiMonster *m = aiFind(c.a, other);
        return m != nullptr && m->squadLeader == c.m.squadLeader;
    }

    /// HealerActivate: off to heal `patient` -- from another soldier, with
    /// the needle out already; else if there is something to heal, needle
    /// drawn. (One following the player leaves him for it.)
    inline void activate(AiCtx &c, std::int16_t patient)
    {
        if (talk::isFollowing(c))
            c.m.targetEnt = kAiNone;
        if (c.m.targetEnt != kAiNone)
        {
            c.m.targetEnt = patient;
            c.m.flag1 = true;
            c.m.flag2 = false;
            aiChangeSchedule(c, &slNewHealTarget);
            return;
        }
        if (charge(c) <= 0 || c.m.flag1 || patient < 0 || !aiAlive(c.a, patient))
            return;
        const AiMonster *them = aiFind(c.a, patient);
        if (them == nullptr || c.a.states[patient].health >= them->maxHealth)
            return;
        c.m.targetEnt = patient;
        c.m.flag1 = true;
        c.m.flag2 = false;
        hldata::detail::aiSay(c, CommonSound::MedicComing);
        aiChangeSchedule(c, &slDrawNeedle);
    }

    /// HealMe: a soldier asks (`patient`), or lets go of him (kAiNone). Not
    /// while he fights, nor with nothing left; one of his own squad is not
    /// left for another, one of another squad's not for his.
    inline bool healMe(AiCtx &c, std::int16_t patient)
    {
        if (patient == kAiNone)
        {
            stopHealing(c);
            aiChangeSchedule(c, &slDrawGun);
            return true;
        }
        const std::int16_t now = c.m.targetEnt;
        if (now >= 0 && c.m.flag1 && !c.m.flag3 && (sameLeader(c, now) || !sameLeader(c, patient)))
            return false;
        if (c.m.state == kStateCombat || charge(c) <= 0)
            return false;
        activate(c, patient);
        return true;
    }

    /// A soldier's call (the game's CBaseHGruntAlly, IDLE or ALERT): hurt
    /// to 20, nobody coming, not called in the last five seconds -- the
    /// first medic of his squad, else the nearest within 1024 who is not
    /// in a script.
    inline void call(AiCtx &c)
    {
        if (c.me.health > 20 || c.ai.now <= c.m.value2 || comingFor(c, static_cast<std::int16_t>(c.index)) != kAiNone)
            return;
        std::int16_t best = kAiNone;
        if (aiInSquad(c))
        {
            for (int i = 0; i < kMaxSquadMembers && best == kAiNone; ++i)
            {
                const std::int16_t id = aiSquadMember(c, i);
                if (id != kAiNone && id != c.index && isMedic(c.a.states[id]) && aiAlive(c.a, id))
                    best = id;
            }
        }
        std::int64_t nearest = static_cast<std::int64_t>(fxFromInt(1024)) * fxFromInt(1024);
        for (int i = 0; i < c.a.count && best == kAiNone; ++i)
        {
            const ActorState &other = c.a.states[i];
            if (i == c.index || !other.active || !isMedic(other) || other.script >= 0 || !aiAlive(c.a, i))
                continue;
            const fx d[3] = {other.pos[0] - c.me.pos[0], other.pos[1] - c.me.pos[1], other.pos[2] - c.me.pos[2]};
            const std::int64_t far = static_cast<std::int64_t>(d[0]) * d[0] + static_cast<std::int64_t>(d[1]) * d[1] +
                                     static_cast<std::int64_t>(d[2]) * d[2];
            if (far <= nearest)
                best = static_cast<std::int16_t>(i);
        }
        AiMonster *m = nullptr;
        const AiKind *kind = nullptr;
        if (best == kAiNone || !talk::friendCtx(c, best, m, kind))
            return;
        AiCtx medic{c.w, c.player, c.a, c.ai, best, c.a.states[best], *m, *kind};
        if (!healMe(medic, static_cast<std::int16_t>(c.index)))
            return;
        hldata::detail::aiSay(c, CommonSound::MedicCall);
        c.ai.talkWait = c.ai.now + 1500 + aiRandomLong(c.a, 0, 500);
        c.m.value2 = c.ai.now + 5000;
    }

    /// ... and in a fight, or dead: whoever was coming for him goes back.
    inline bool release(AiCtx &c)
    {
        const std::int16_t id = comingFor(c, static_cast<std::int16_t>(c.index));
        AiMonster *m = nullptr;
        const AiKind *kind = nullptr;
        if (id == kAiNone || !talk::friendCtx(c, id, m, kind))
            return false;
        AiCtx medic{c.w, c.player, c.a, c.ai, id, c.a.states[id], *m, *kind};
        healMe(medic, kAiNone);
        return true;
    }

    inline bool inReach(const AiCtx &c, std::int16_t who);

    /// GetHealSchedule: healing, and the one healed within reach (flat:
    /// the player 50, a soldier reachOf),
    /// alive, not yet whole, something left to heal with -- and the player
    /// still holding USE, if it is him -- the needle; else it goes away.
    inline const AiSchedule *healSchedule(AiCtx &c)
    {
        if (!c.m.flag1)
            return nullptr;
        const std::int16_t who = c.m.targetEnt;
        bool ok = charge(c) > 0;
        if (who == kAiPlayer)
        {
            ok = ok && c.player.health > 0 && c.player.health < 100 && c.ai.now <= nextUse(c) + 250 &&
                 aiDist2D(c.player.origin, c.me.pos) <= fxFromInt(50);
        }
        else
        {
            const AiMonster *them = who >= 0 ? aiFind(c.a, who) : nullptr;
            ok = ok && them != nullptr && aiAlive(c.a, who) && c.a.states[who].health < them->maxHealth &&
                 inReach(c, who);
        }
        if (ok)
            return &slHealTarget;
        stopHealing(c);
        return &slDrawGun;
    }

    inline const AiSchedule *getSchedule(AiCtx &c)
    {
        // (On a rope, a soldier's; else his patient first, fight or none.)
        if (!(c.ai.held[c.index] & (kHeldRope | kHeldLanded)))
        {
            if (const AiSchedule *s = healSchedule(c))
                return s;
        }
        return ally::getSchedule(c);
    }

    /// How near a soldier he must be to heal him: the game's 50 between
    /// their middles is inside the soldier's body as the walk has it (his
    /// model's box, wider than the game's hull: actorPlaceBox) -- so as far
    /// out as the walk lets him stand: the box's half, his own half and a
    /// hand's breadth past it, along either axis (the box's way of
    /// measuring), and a little more.
    inline fx reachOf(const AiCtx &c, std::int16_t who)
    {
        const MoveWorld *world = c.w.world;
        fx half = fxFromInt(16);
        if (world != nullptr && who >= 0 && who < world->boxCount && world->boxes[who].active)
            half = (world->boxes[who].maxs[0] - world->boxes[who].mins[0]) / 2;
        return half + fxFromInt(16 + 12 + 8);
    }
    /// ... measured as the box does: the farther of the two flat axes.
    inline fx boxDistance(const fx *a, const fx *b)
    {
        const fx dx = a[0] > b[0] ? a[0] - b[0] : b[0] - a[0];
        const fx dy = a[1] > b[1] ? a[1] - b[1] : b[1] - a[1];
        return dx > dy ? dx : dy;
    }
    inline bool inReach(const AiCtx &c, std::int16_t who)
    {
        return boxDistance(c.a.states[who].pos, c.me.pos) < reachOf(c, who);
    }

    /// Where to walk to a soldier he is to heal: beside him, on his own
    /// side, just inside reach (reachOf) along his way there -- not into his
    /// body, which the walk would go round as it would anyone in the way.
    inline bool besidePatient(AiCtx &c, fx *at)
    {
        const std::int16_t who = c.m.targetEnt;
        if (who < 0 || who >= c.a.count)
            return false;
        const fx *them = c.a.states[who].pos;
        const fx d[3] = {c.me.pos[0] - them[0], c.me.pos[1] - them[1], 0};
        const fx most = boxDistance(c.me.pos, them);
        if (most <= 0)
            return false;
        // (Along the way to him, scaled so that the farther axis is just
        // inside reach.)
        const fx out = reachOf(c, who) - fxFromInt(6);
        for (int k = 0; k < 2; ++k)
            at[k] = them[k] + static_cast<fx>((static_cast<std::int64_t>(d[k]) * out) / most);
        at[2] = them[2];
        return true;
    }

    /// The needle in: five a second of the shot (the clip's length) to a
    /// soldier, from what he carries, till he is whole; the player's are
    /// his USE's.
    inline bool startTask(AiCtx &c, const AiTask &task)
    {
        if (task.task == kTaskMoveToTargetRange && c.m.flag1 && c.m.targetEnt >= 0)
        {
            c.m.taskStatus = kTaskStatusRunning;
            fx at[3];
            if (inReach(c, c.m.targetEnt))
                aiTaskComplete(c);
            else if (!besidePatient(c, at) || !aiBuildRoute(c, kMoveGoalLocation, at))
                aiTaskFail(c);
            else
                c.m.movementActivity = kActWalk;
            return true;
        }
        if (task.task != kTaskMeleeAttack2 || !c.m.flag1)
            return ally::startTask(c, task);
        c.m.taskStatus = kTaskStatusRunning;
        c.m.idealActivity = kActMeleeAttack2;
        c.m.waitFinished = c.ai.now + 1000;
        if (!c.m.flag2)
        {
            if (c.w.heard != nullptr)
                c.w.heard->add(CommonSound::MedicShot, c.me.pos, 127, kRadiusLarge);
            c.m.flag2 = true;
        }
        return true;
    }

    inline bool runTask(AiCtx &c, const AiTask &task)
    {
        if (task.task == kTaskMoveToTargetRange && c.m.flag1 && c.m.targetEnt >= 0)
        {
            // (There once within range of him; a walk over short of it,
            // after him again from where he now is.)
            if (inReach(c, c.m.targetEnt))
            {
                aiTaskComplete(c);
                aiRouteClear(c);
            }
            else if (!aiIsMoving(c))
            {
                fx at[3];
                if (!besidePatient(c, at) || !aiBuildRoute(c, kMoveGoalLocation, at))
                    aiTaskFail(c);
            }
            return true;
        }
        if (task.task != kTaskMeleeAttack2 || !c.m.flag1)
            return ally::runTask(c, task);
        if (c.ai.now < c.m.waitFinished)
            return true;
        c.m.waitFinished = c.ai.now + 1000;
        if (c.m.flag3)
        {
            if (c.ai.now > nextUse(c) + 300)
                aiTaskComplete(c);
            return true;
        }
        const std::int16_t who = c.m.targetEnt;
        const AiMonster *them = who >= 0 ? aiFind(c.a, who) : nullptr;
        int amount = them != nullptr ? them->maxHealth - c.a.states[who].health : 0;
        amount = std::min(amount, std::min(5, static_cast<int>(charge(c))));
        if (amount <= 0)
        {
            aiTaskComplete(c);
            return true;
        }
        c.a.states[who].health = static_cast<std::int16_t>(c.a.states[who].health + amount);
        charge(c) -= amount;
        return true;
    }

    // -------------------------------------------------------------- his gun

    /// Shoot: on the first of a clip's moments only -- his Glock's 9 mm or
    /// his Desert Eagle's .357, as far as 1024, close about the aim; the
    /// needle alone fires nothing.
    inline void fire(AiCtx &c)
    {
        if (c.m.enemy == kAiNone || c.me.ammo == 0)
            return;
        const int gun = handOf(c);
        if (gun == kHandEagle || gun == kHandGlock)
        {
            const bool eagle = gun == kHandEagle;
            ally::shoot(c, 1, 71, 1024, eagle ? skillOf(c.w).plr357Bullet : skillOf(c.w).monster9mmBullet, true);
            const int r = aiRandomLong(c.a, 0, 20);
            if (c.w.heard != nullptr)
                c.w.heard->add(eagle ? CommonSound::EagleShot : CommonSound::Pistol, c.me.pos, 127, kRadiusLarge,
                               r <= 10 ? 95 + r : 100);
        }
        --c.me.ammo;
    }

    /// His Glock where he fell (the converter's dormant record at his
    /// place; none for the Desert Eagle, the player's later), his hand
    /// empty.
    inline void dropGun(AiCtx &c)
    {
        if (handOf(c) == kHandNone)
            return;
        const bool glock = handOf(c) == kHandGlock;
        hand(c, kHandNone);
        if (!glock || c.index >= c.a.recordCount || c.a.records == nullptr)
            return;
        const ActorRecord &mine = c.a.records[c.index];
        for (int slot = 0; slot < c.a.recordCount && slot < c.a.count; ++slot)
        {
            const ActorRecord &record = c.a.records[slot];
            if (record.kind != static_cast<std::uint8_t>(ActorKind::Item) || !(record.flags & kActorDormant) ||
                c.a.states[slot].active || record.origin[0] != mine.origin[0] || record.origin[1] != mine.origin[1] ||
                record.origin[2] != mine.origin[2])
                continue;
            actorSetup(c.a, slot, record, *c.w.world);
            ActorState &item = c.a.states[slot];
            item.flags &= static_cast<std::uint8_t>(~kActorDormant);
            item.pos[2] = c.me.pos[2] + fxFromInt(36);
            pointToFloor(*c.w.world, item.pos, fxFromInt(128));
            actorPlaceBox(c.a, slot);
            break;
        }
    }

    inline constexpr int kHolsterGun = 15, kEquipNeedle = 16, kHolsterNeedle = 17, kEquipGun = 18;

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
                c.w.heard->add(gunOf(c) == kHandEagle ? CommonSound::EagleReload : CommonSound::GruntReload, c.me.pos,
                               127, kRadiusLarge);
            c.me.ammo = static_cast<std::uint8_t>(clipSize(c));
            aiClear(c, kCondNoAmmoLoaded);
            break;
        case grunt::kDropGun:
            dropGun(c);
            break;
        case kHolsterGun:
        case kHolsterNeedle:
            hand(c, kHandNone);
            break;
        case kEquipNeedle:
            hand(c, kHandNeedle);
            break;
        case kEquipGun:
            hand(c, gunOf(c));
            break;
        default:
            ally::animEvent(c, event); // (his kick; his word on sighting)
            break;
        }
    }

    /// CheckRangeAttack1: a soldier's, his with whatever he came with (the
    /// needle alone too, as the game has it), as far as 1024.
    inline bool checkRange1(AiCtx &c, fx dot, fx dist)
    {
        if (!armed(c) || aiHas(c, kCondEnemyOccluded) || dot < fxDot(0.5) || dist > fxFromInt(1024))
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
        if (armed(c))
            grunt::checkAmmo(c);
    }

    inline bool killed(AiCtx &c)
    {
        if (aiHasMemory(c, kMemorySuspicious) || talk::playerLooksAt(c, c.me.pos) > fxDot(0.96))
        {
            aiRemember(c, kMemoryProvoked);
            talk::stopFollowing(c, false);
        }
        if (c.me.health < -30)
            dropGun(c);
        stopHealing(c);
        release(c);
        talk::killed(c);
        return false;
    }

    /// The player's USE on him: a press is a follow, half a second later
    /// (as every soldier's), unless it is held -- three tenths of a second
    /// of it, and he heals the player instead, one a fifth of a second,
    /// from what he carries. With nothing left, he says so (not more than
    /// once in four seconds).
    inline bool personUse(LogicWorld &w, PlayerState &player, int actor, bool held)
    {
        ActorWorld &a = *w.actors;
        if (!isMedic(a.states[actor]))
            return false;
        AiMonster *m = aiOf(a, actor);
        const AiKind *kind = aiKindOf(a.states[actor].kind);
        if (m == nullptr || kind == nullptr || a.ai == nullptr)
            return true;
        AiCtx c = aiCtx(w, player, actor, *m, *kind);
        if (m->maxHealth == 0)
            aiInit(c);
        if (c.m.talk.useTime > c.ai.now || c.m.enemy == kAiPlayer)
            return true;
        if (!held)
        {
            if (pressed(c) == 0)
                pressed(c) = c.ai.now;
            return true;
        }
        if (pressed(c) > 0 && c.ai.now - pressed(c) >= 300)
            pressed(c) = -1;
        if (pressed(c) != -1 || c.ai.now < nextUse(c))
            return true;
        nextUse(c) = c.ai.now + 200;
        if (c.m.flag1 && !c.m.flag3)
        {
            if (player.health >= 100)
                return true;
            c.m.flag1 = false; // (the soldier he was healing waits)
        }
        if (charge(c) > 0 && player.health > 0 && player.health < 100)
        {
            if (!c.m.flag1)
            {
                if (talk::isFollowing(c))
                    talk::stopFollowing(c, false);
                const bool needleOut = c.m.targetEnt != kAiNone;
                c.m.targetEnt = kAiPlayer;
                c.m.flag1 = true;
                c.m.flag3 = true;
                c.m.flag2 = false;
                if (needleOut)
                    aiChangeSchedule(c, &slNewHealTarget);
                else
                {
                    talk::say(c, talk::lineOfVoice(c, kVoiceAllyCalls, kTalkMedicHeal), grunt::kGruntLineVolume,
                              kAttnNorm);
                    aiChangeSchedule(c, &slDrawNeedle);
                }
            }
            player.health = static_cast<std::int16_t>(player.health + 1);
            charge(c) -= 1;
        }
        else if (charge(c) <= 0 && !c.m.flag1 && c.ai.now - c.m.time1 > 4000)
        {
            talk::say(c, talk::lineOfVoice(c, kVoiceAllyCalls, kTalkMedicNotHeal), grunt::kGruntLineVolume,
                      kAttnNorm);
            c.m.time1 = c.ai.now;
        }
        return true;
    }

    /// PrescheduleThink: a soldier's; and a press of USE that was not held
    /// into a heal is, half a second on, the follow it would have been.
    inline void prescheduleThink(AiCtx &c)
    {
        grunt::prescheduleThink(c);
        if (pressed(c) > 0 && c.ai.now - pressed(c) > 500)
        {
            pressed(c) = 0;
            talk::followerUse(c);
        }
        else if (pressed(c) == -1 && c.ai.now > nextUse(c) + 300)
            pressed(c) = 0; // (let go: the next press is a press)
    }

    inline void started(AiCtx &c)
    {
        if (c.me.ammo == 0)
            c.me.ammo = static_cast<std::uint8_t>(clipSize(c));
        c.m.count1 = grunt::kSentenceNone;
        c.m.talk.voicePitch = static_cast<std::uint8_t>(headOf(c) == 1 ? 95 : 105);
        // (What he heals with, once: a save keeps what is left.)
        if (!c.m.flag1 && charge(c) == 0 && c.m.time1 == 0)
        {
            charge(c) = skillOpfor(skillLevelOf(c.w)).medicAllyHeal;
            c.m.time1 = -4000;
        }
        talk::started(c);
    }

    inline constexpr AiClipName kClips[] = {
        {kActIdle, "idle1"},         {kActIdleAngry, "combatidle"}, {kActRun, "run"},
        {kActRunHurt, "limpingrun"}, {kActSmallFlinch, "smflinch"}, {kActMeleeAttack1, "frontkick"},
        {kActDieSimple, "diesimple"}, {kActDieBackward, "dieback1"}, {kActDieForward, "dieforward"},
        {kActDieHeadshot, "dieheadshot"}, {kActDieGutshot, "diegutshot"}, {kActCower, "cower"},
        {kActVictoryDance, "victorydance"}, {kActSignal1, "advance_signal"}, {kActSignal2, "flank_signal"},
        {kActReload, "reload_mp5"},  {kActCrouch, "crouching_idle"}, {kActArm, "pull_needle"},
        {kActDisarm, "store_needle"}, {kActMeleeAttack2, "give_shot"}, {kActReset, nullptr},
    };
    inline constexpr AiClipEvent kEvents[] = {
        {"standing_mp5", 0, grunt::kBurst1},   {"crouching_mp5", 0, grunt::kBurst1},
        {"reload_mp5", 47, grunt::kReload},    {"frontkick", 14, grunt::kKick},
        {"advance_signal", 1, grunt::kCaughtEnemy}, {"pull_needle", 20, kHolsterGun},
        {"pull_needle", 50, kEquipNeedle},     {"store_needle", 15, kHolsterNeedle},
        {"store_needle", 36, kEquipGun},       {"repel_shoot", 1, grunt::kBurst1},
        {"diesimple", 3, grunt::kDropGun},     {"dieback1", 5, grunt::kDropGun},
        {"diebackwards", 6, grunt::kDropGun},  {"dieforward", 3, grunt::kDropGun},
        {"dieheadshot", 1, grunt::kDropGun},   {"diegutshot", 0, grunt::kDropGun},
        {nullptr, 0, 0}};

    inline const AiKind &kind()
    {
        static const AiKind k = []
        {
            AiKind k = ally::kind();
            k.kind = static_cast<std::uint8_t>(ActorKind::MedicAlly);
            k.health = skillOpfor(kSkillMedium).medicAllyHealth;
            k.getSchedule = getSchedule;
            k.startTask = startTask;
            k.runTask = runTask;
            k.animEvent = animEvent;
            k.checkRange1 = checkRange1;
            k.checkRange2 = checkRange2;
            k.checkAmmo = checkAmmo;
            k.killed = killed;
            k.prescheduleThink = prescheduleThink;
            k.started = started;
            k.clipNames = kClips;
            k.clipEvents = kEvents;
            return k;
        }();
        return k;
    }
} // namespace hldata::opfor::medic
