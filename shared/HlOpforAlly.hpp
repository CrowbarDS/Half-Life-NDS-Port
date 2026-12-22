#pragma once

// Opposing Force's soldiers of the player's side (monster_human_grunt_ally,
// ActorKind::GruntAlly): a grunt (HlGrunt.hpp's schedules, his grenades and
// his kick) who talks, and follows the player when used, as a guard does
// (HlAiTalk.hpp) -- the game's CHGruntAlly on COFSquadTalkMonster. The
// opfor family's: included by HlOpfor.hpp.
//
// What is his own: how he chooses what to do (fighting, following,
// standing), his three guns (an MP5, a shotgun, a SAW), how far he shoots
// and that he does not wait for a squadmate to be out of the way, his vest,
// his voice (FG_, the talk table's kVoiceAlly and kVoiceAllyCombat), his
// heads, and how much the player must shoot him before he turns.

namespace hldata::opfor::medic
{
    // (Their medic's, HlOpforMedic.hpp: a soldier hurt calls him, and in a
    // fight or dead lets him go.)
    inline void call(AiCtx &c);
    inline bool release(AiCtx &c);
}

namespace hldata::opfor::ally
{
    // hgrunt_opfor.mdl's body groups: eight heads a step of 1, four torsos
    // of 8, four guns of 32 (MP5, shotgun, SAW, none). Which gun he has is
    // the body's: his record's item has a grunt's grenade bits, but its
    // lowest is one of the people's (kPersonPreDisaster), not the MP5, and
    // the map's SAW bit has no room there. (A map cooked before format 144
    // has none first: ActorWorld::oldAllyGuns.)
    inline constexpr int kTorsoStep = 8, kGunStep = 32;
    inline constexpr int kGunMp5 = 0, kGunShotgun = 1, kGunSaw = 2, kGunNone = 3;
    /// The heads whose voice is lower (Spawn: pitch 90).
    inline constexpr int kHeadOpsMask = 2, kHeadBandanaBlack = 4;

    inline int gunOf(const AiCtx &c)
    {
        const int gun = c.me.body / kGunStep;
        return c.a.oldAllyGuns.value ? (gun + 3) & 3 : gun;
    }
    /// The body's number for `gun`, on the map he is on.
    inline int gunInBody(const AiCtx &c, int gun) { return c.a.oldAllyGuns.value ? (gun + 1) & 3 : gun; }
    inline bool armed(const AiCtx &c) { return gunOf(c) != kGunNone; }
    inline bool saw(const AiCtx &c) { return gunOf(c) == kGunSaw; }
    inline bool shotgun(const AiCtx &c) { return gunOf(c) == kGunShotgun; }
    inline int clipSize(const AiCtx &c) { return shotgun(c) ? 8 : 36; }

    // A grunt's schedules and tasks are numbered after the shared ones, and
    // so are a talker's: the first three of each are the same numbers
    // (talk's MoveAway, MoveAwayFollow, MoveAwayFail; the grunt's Suppress,
    // EstablishLineOfFire, CoverAndReload -- and likewise their tasks). The
    // game numbers his apart. Here, those three of the grunt's he asks for
    // by numbers of his own, past both; and a task among the three is the
    // grunt's only in one of the grunt's schedules.
    enum : std::uint8_t
    {
        kSchedAllySuppress = grunt::kSchedElofFail + 1,
        kSchedAllyLineOfFire,
        kSchedAllyCoverAndReload
    };
    static_assert(grunt::kSchedElofFail + 1 > kSchedTlkLast, "his own numbers past both");
    inline bool sharedNumber(int task) { return task > kTaskLastCommon && task <= kTaskLastCommon + 3; }
    inline bool inGruntSchedule(const AiCtx &c);

    // His and his kind's question, and its answer (g_fGruntAllyQuestion:
    // not the other soldiers'). Not a save's: a question lost is not missed.
    inline int asked = 0;

    /// FOkToSpeak: nobody has just spoken (the talkers' wait, which his
    /// lines keep too); gagged, only in a fight.
    inline bool okToSpeak(const AiCtx &c)
    {
        if (c.ai.now <= c.ai.talkWait)
            return false;
        return !((c.me.flags & kActorGag) && c.m.state != kStateCombat);
    }

    /// A line of his fighting `group` (FG_GREN ... FG_MONSTER), at the
    /// soldiers' 0.35 of full; nobody speaks for a second and a half or two.
    inline void say(AiCtx &c, int group)
    {
        c.ai.talkWait = c.ai.now + 1500 + aiRandomLong(c.a, 0, 500);
        c.m.count1 = grunt::kSentenceNone;
        talk::say(c, talk::lineOfVoice(c, kVoiceAllyCombat, group), grunt::kGruntLineVolume, kRadiusLarge);
    }

    inline void speakSentence(AiCtx &c)
    {
        if (c.m.count1 != grunt::kSentenceNone && okToSpeak(c))
            say(c, c.m.count1);
    }

    inline void sound(AiCtx &c, int which)
    {
        switch (which)
        {
        case kAiSoundIdle:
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
        case kAiSoundAlert:
            // AlertSound: FG_ATTACK.
            if (c.m.enemy != kAiNone && talk::okToSpeak(c))
                talk::playSentence(c, kTalkAttack, aiRandomMs(c.a, 2800, 3200), kAttnIdle);
            break;
        case kAiSoundPain:
            // Six times in eight, and not more than once a second.
            if (c.ai.now > c.m.time2)
            {
                const int which = aiRandomLong(c.a, 0, 7);
                if (which <= 5)
                    hldata::detail::aiSay(c, static_cast<CommonSound>(static_cast<int>(CommonSound::AllyPain1) + which));
                c.m.time2 = c.ai.now + 1000;
            }
            break;
        case kAiSoundDeath:
            hldata::detail::aiSayNear(c, static_cast<CommonSound>(static_cast<int>(CommonSound::AllyDie1) + aiRandomLong(c.a, 0, 5)));
            break;
        default:
            break;
        }
    }

    /// CheckRangeAttack1: as far as 1024 (640 with a shotgun), in sight
    /// from his chest -- and, unlike the game's other soldiers, never held
    /// back by a squadmate in the way ("friendly fire is allowed"), nor up
    /// close to what is not the player.
    inline bool checkRange1(AiCtx &c, fx dot, fx dist)
    {
        if (!armed(c) || aiHas(c, kCondEnemyOccluded) || dot < fxDot(0.5) ||
            dist > fxFromInt(shotgun(c) ? 640 : 1024))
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

    inline void checkAmmo(AiCtx &c)
    {
        if (armed(c))
            grunt::checkAmmo(c);
    }

    /// TraceAttack: his helmet turns twenty of a bullet, a cut or a club
    /// whatever his head -- all of it, with a ricochet -- and is his head;
    /// his vest takes half of a blast, a bullet or a cut to the chest.
    inline bool traceAttack(AiCtx &c, AiDamage &d)
    {
        switch (d.group)
        {
        case kHitHelmet:
            if (d.type & (kDmgBullet | kDmgSlash | kDmgClub))
            {
                d.amount -= 20;
                if (d.amount <= 0)
                {
                    hldata::detail::aiSay(c, aiRandomLong(c.a, 0, 1) ? CommonSound::Ricochet1 : CommonSound::Ricochet2);
                    d.amount = 0;
                    d.graze = true;
                }
            }
            d.group = kHitHead;
            break;
        case 2: // HITGROUP_CHEST
        case kHitStomach:
            if (d.type & (kDmgBlast | kDmgBullet | kDmgSlash))
                d.amount /= 2;
            break;
        default:
            break;
        }
        return true;
    }

    /// TakeDamage's first part, his squad's (COFSquadTalkMonster): a blow
    /// of all his health or more, while he lives and is in no scene, tells
    /// those of his squad who have no enemy. The player's (unless a
    /// barnacle has him) provokes them. Anyone else's: each looks from his
    /// eyes through the other's, as far again as he can see, and whoever
    /// stands first on that line is his enemy, last seen where the other
    /// stands. (The game takes whatever the line meets first: a wall, the
    /// one who was hit, a friend in between. The first two are no enemy a
    /// moment later, and the friend would be shot at; here only one he
    /// would fight is taken.) A blow with nobody behind it tells nobody.
    inline void alertSquad(AiCtx &c, const AiDamage &d)
    {
        if (c.m.state == kStateScript || d.attacker == kAiNone || d.amount < c.m.maxHealth || !aiAlive(c.a, c.index))
            return;
        const bool provoke = d.attacker == kAiPlayer && c.m.state != kStateProne;
        AiTarget from;
        if (!provoke && !aiTargetOf(c.w, c.player, d.attacker, from))
            return;
        for (int i = 0; i < kMaxSquadMembers; ++i)
        {
            const std::int16_t id = aiSquadMember(c, i);
            AiMonster *member = aiFind(c.a, id);
            const AiKind *kind = member != nullptr ? aiKindOf(c.a.states[id].kind) : nullptr;
            // (He himself is one of them, in the game: he dies of it.)
            if (id == c.index || kind == nullptr || member->enemy != kAiNone || !aiAlive(c.a, id))
                continue;
            if (provoke)
            {
                member->memory |= kMemoryProvoked;
                continue;
            }
            AiCtx them{c.w, c.player, c.a, c.ai, id, c.a.states[id], *member, *kind};
            fx eye[3];
            aiEye(them, eye);
            fx dir[3] = {from.eye[0] - eye[0], from.eye[1] - eye[1], from.eye[2] - eye[2]};
            const fx length = fxLength(dir);
            if (length <= 0)
                continue;
            for (fx &v : dir)
                v = static_cast<fx>((static_cast<std::int64_t>(v) << kFxShift) / length);
            fx end[3];
            const std::int16_t hit = aiTraceLine(them, eye, dir, fxToInt(length) + 2048, end);
            AiTarget seen;
            if (hit == kAiNone || hit == c.index || !aiTargetOf(c.w, c.player, hit, seen) ||
                aiRelationship(them, seen) < kRelDislike)
                continue;
            member->enemy = hit;
            for (int k = 0; k < 3; ++k)
                member->enemyLkp[k] = from.origin[k];
            member->conditions |= kCondNewEnemy;
        }
    }

    /// TakeDamage: shot by the player with nothing else to fight, he says
    /// so -- and only after a few quick shots, when he was already wary or
    /// plainly aimed at, is he provoked (`time3` his last such hit, `value1`
    /// how many came quickly).
    inline bool takeDamage(AiCtx &c, AiDamage &d)
    {
        alertSquad(c, d);
        talk::takeDamage(c, d);
        aiForgetMemory(c, kMemoryInCover);
        if (!aiAlive(c.a, c.index) || c.m.state == kStateProne || d.attacker != kAiPlayer)
            return true;
        if (c.m.enemy == kAiNone)
        {
            const bool quick = c.ai.now - c.m.time3 < 4000;
            const bool facing = talk::playerLooksAt(c, c.me.pos) > fxDot(0.96);
            if (quick && c.m.value1 > 2 && (aiHasMemory(c, kMemorySuspicious) || facing))
            {
                talk::playSentence(c, kTalkMad, 4000, kAttnNorm);
                aiRemember(c, kMemoryProvoked);
                talk::stopFollowing(c, true);
            }
            else
            {
                talk::playSentence(c, kTalkShot, 4000, kAttnNorm);
                aiRemember(c, kMemorySuspicious);
                c.m.value1 = quick ? c.m.value1 + 1 : 0;
            }
            c.m.time3 = c.ai.now;
        }
        else if (c.m.enemy != kAiPlayer)
        {
            talk::playSentence(c, kTalkShot, 4000, kAttnNorm);
        }
        return true;
    }

    /// His gun and a launcher's grenades where he fell (the converter's
    /// dormant records at his place, as a grunt's, his SAW's too); his gun
    /// gone from his hands.
    inline void dropGun(AiCtx &c)
    {
        if (!armed(c) || c.index >= c.a.recordCount || c.a.records == nullptr)
            return;
        c.me.body = static_cast<std::uint8_t>(c.me.body % kGunStep + gunInBody(c, kGunNone) * kGunStep);
        const ActorRecord &mine = c.a.records[c.index];
        fx forward[3];
        aiForward(c.me.yaw, forward);
        int n = 0;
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
            ++n;
            item.pos[0] = c.me.pos[0] + forward[0] * (16 + 12 * n);
            item.pos[1] = c.me.pos[1] + forward[1] * (16 + 12 * n);
            item.pos[2] = c.me.pos[2] + fxFromInt(36);
            itemToFloor(*c.w.world, item, fxFromInt(128));
            actorPlaceBox(c.a, slot);
        }
    }

    /// Killed: wary of the player, or looked at by him, he is provoked and
    /// follows no more; the talkers' rule (the player killed him: his
    /// friends turn); torn apart, his gun drops all the same.
    inline bool killed(AiCtx &c)
    {
        if (aiHasMemory(c, kMemorySuspicious) || talk::playerLooksAt(c, c.me.pos) > fxDot(0.96))
        {
            aiRemember(c, kMemoryProvoked);
            talk::stopFollowing(c, false);
        }
        if (c.me.health < -30)
            dropGun(c);
        medic::release(c);
        talk::killed(c);
        return false;
    }

    /// A shot of his gun: `shots` of them at once (the shotgun's pellets),
    /// in a cone of `cone` (its sine, Q12), as far as `range`, each `damage`.
    inline void shoot(AiCtx &c, int shots, fx cone, int range, int damage, bool tracer)
    {
        fx gun[3], dir[3];
        grunt::gunPosition(c, gun);
        aiShootAtEnemy(c, gun, dir);
        fx right[3], up[3];
        const fx flat[3] = {dir[0], dir[1], 0};
        const fx across = fxLength(flat);
        right[0] = across > 0 ? static_cast<fx>((static_cast<std::int64_t>(dir[1]) << kFxShift) / across) : kFxOne;
        right[1] = across > 0 ? static_cast<fx>((static_cast<std::int64_t>(-dir[0]) << kFxShift) / across) : 0;
        right[2] = 0;
        up[0] = fxMulShort(right[1], dir[2]);
        up[1] = -fxMulShort(right[0], dir[2]);
        up[2] = fxMulShort(right[0], dir[1]) - fxMulShort(right[1], dir[0]);
        for (int n = 0; n < shots; ++n)
        {
            const int x = aiRandomLong(c.a, -2048, 2048) + aiRandomLong(c.a, -2048, 2048);
            const int y = aiRandomLong(c.a, -2048, 2048) + aiRandomLong(c.a, -2048, 2048);
            fx aim[3];
            for (int k = 0; k < 3; ++k)
                aim[k] = dir[k] + static_cast<fx>((static_cast<std::int64_t>(right[k]) * x * cone +
                                                   static_cast<std::int64_t>(up[k]) * y * cone) >>
                                                  (2 * kFxShift));
            fx end[3];
            int group = kHitBody;
            const std::int16_t hit = aiTraceLine(c, gun, aim, range, end, &group);
            if (n == 0 && tracer)
                tracerAdd(c.a, gun, end);
            if (hit == kAiNone)
            {
                const fx far[3] = {gun[0] + aim[0] * range, gun[1] + aim[1] * range, gun[2] + aim[2] * range};
                hldata::detail::bulletLands(c.w, gun, far);
                continue;
            }
            if (hit >= 0)
                bleed(c.w, hit, end, aim, group == kHitHead ? damage * 3 : damage);
            aiDamageTarget(c, hit, damage, kDmgBullet | kDmgNeverGib, static_cast<std::uint8_t>(group));
        }
        aiSetBlending(c, dir);
        fx flash[3] = {gun[0] + dir[0] * 24, gun[1] + dir[1] * 24, gun[2] + dir[2] * 24};
        actorAttachment(c.a, c.me, 0, flash);
        effectAdd(c.a, kEffectMuzzle, flash, nullptr, 0, 50);
        if (saw(c))
        {
            // (The SAW's: a link or a case, either, just behind the muzzle,
            // flung right and up -- a link the further up, a case aside.)
            const bool link = aiRandomLong(c.a, 0, 1) != 0;
            const fx from[3] = {gun[0] - dir[0] * 6, gun[1] - dir[1] * 6, gun[2] - dir[2] * 6};
            fx forward[3];
            aiForward(c.me.yaw, forward);
            const int out = link ? aiRandomLong(c.a, 75, 200) : aiRandomLong(c.a, 100, 250);
            const int up = link ? aiRandomLong(c.a, 150, 200) : aiRandomLong(c.a, 100, 150);
            const fx velocity[3] = {forward[1] * out + forward[0] * 25, -forward[0] * out + forward[1] * 25,
                                    fxFromInt(up)};
            shellEject(c.a, link ? kPieceSawLink : kPieceSawShell, from, velocity);
            return;
        }
        const fx breech[3] = {gun[0] - dir[0] * 24, gun[1] - dir[1] * 24, gun[2] - dir[2] * 24};
        aiEjectBrass(c, shotgun(c) ? kPieceShotShell : kPieceShell, breech);
    }

    /// Shoot: on each of a burst's moments. The MP5 a round each (its
    /// sound on the first), the shotgun all its pellets on the first only,
    /// the SAW a round each with its own sound, a tracer every other.
    inline void fire(AiCtx &c, bool first)
    {
        if (c.m.enemy == kAiNone || !armed(c))
            return;
        if (saw(c))
        {
            c.m.flag3 = !c.m.flag3;
            shoot(c, 1, 179, 8192, skillOpfor(skillLevelOf(c.w)).plr556Bullet, c.m.flag3);
            if (c.w.heard != nullptr)
                c.w.heard->add(static_cast<CommonSound>(static_cast<int>(CommonSound::SawFire1) + aiRandomLong(c.a, 0, 2)),
                               c.me.pos, 127, kRadiusLarge, 94 + aiRandomLong(c.a, 0, 15));
        }
        else if (shotgun(c))
        {
            if (!first)
                return;
            shoot(c, skillOpfor(skillLevelOf(c.w)).hgruntAllyPellets, 535, 2048, skillOf(c.w).plrBuckshot, true);
            if (c.w.heard != nullptr)
                c.w.heard->add(CommonSound::Shotgun, c.me.pos, 127, kRadiusLarge);
        }
        else
        {
            shoot(c, 1, 357, 2048, skillOf(c.w).monster9mmARBullet, true);
            if (first && c.w.heard != nullptr)
                c.w.heard->add(aiRandomLong(c.a, 0, 1) ? CommonSound::GruntFire1 : CommonSound::GruntFire2, c.me.pos,
                               127, kRadiusLarge);
        }
        if (first)
            aiSound(c.a, kSoundCombat, c.me.pos, 384, 300);
        if (c.me.ammo > 0)
            --c.me.ammo;
    }

    inline void animEvent(AiCtx &c, int event)
    {
        switch (event)
        {
        case grunt::kDropGun:
            dropGun(c);
            break;
        case grunt::kReload:
            if (c.w.heard != nullptr)
                c.w.heard->add(saw(c) ? CommonSound::SawReload : CommonSound::GruntReload, c.me.pos, 127, kRadiusLarge);
            c.me.ammo = static_cast<std::uint8_t>(clipSize(c));
            aiClear(c, kCondNoAmmoLoaded);
            break;
        case grunt::kBurst1:
            fire(c, true);
            break;
        case grunt::kBurst2:
        case grunt::kBurst3:
            fire(c, false);
            break;
        case grunt::kCaughtEnemy:
            if (okToSpeak(c))
                say(c, kSpeakAlert);
            break;
        default:
            // (His grenades and his kick: a grunt's.)
            grunt::animEvent(c, event);
            break;
        }
    }

    /// SetActivity: a grunt's, but his own gun's clips to fire and reload
    /// (the SAW's from where he stands: he always stands to fire it).
    inline void setActivity(AiCtx &c, std::uint8_t activity)
    {
        const char *name = nullptr;
        if (activity == kActRangeAttack1)
            name = saw(c) ? (grunt::standing(c) ? "standing_saw" : "crouching_saw")
                   : shotgun(c) ? (grunt::standing(c) ? "standing_shotgun" : "crouching_shotgun")
                                : (grunt::standing(c) ? "standing_mp5" : "crouching_mp5");
        else if (activity == kActReload)
            name = saw(c) ? "reload_saw" : shotgun(c) ? "reload_shotgun" : "reload_mp5";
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

    inline bool startTask(AiCtx &c, const AiTask &task)
    {
        if (sharedNumber(task.task))
        {
            if (!inGruntSchedule(c))
                return talk::startTask(c, task);
            if (task.task == grunt::kTaskSpeakSentence)
            {
                c.m.taskStatus = kTaskStatusRunning;
                speakSentence(c);
                aiTaskComplete(c);
                return true;
            }
            return grunt::startTask(c, task);
        }
        return grunt::startTask(c, task) || talk::startTask(c, task);
    }

    inline bool runTask(AiCtx &c, const AiTask &task)
    {
        if (sharedNumber(task.task))
            return inGruntSchedule(c) ? grunt::runTask(c, task) : talk::runTask(c, task);
        return talk::runTask(c, task);
    }

    inline const AiSchedule *scheduleOfType(AiCtx &c, int type)
    {
        switch (type)
        {
        // Following, and standing about: a guard's (the game's own schedules
        // are the same).
        case kSchedTargetChase:
            return &barney::slBaFollow;
        case kSchedCantFollow:
            return &grunt::slFail;
        case kSchedTargetFace:
        {
            const AiSchedule *s = talk::scheduleOfType(c, type);
            return s == &slIdleStand ? &barney::slBaFaceTarget : s;
        }
        case kSchedIdleStand:
        {
            const AiSchedule *s = talk::scheduleOfType(c, type);
            return s == &slIdleStand ? &barney::slIdleBaStand : s;
        }
        case kSchedMoveAway:
        case kSchedMoveAwayFollow:
        case kSchedMoveAwayFail:
            return talk::scheduleOfType(c, type);
        case kSchedTakeCoverFromEnemy:
            // (Out of a squad, always the plain cover; in one, the grunt's,
            // with his own word on a grenade as he goes.)
            if (!aiInSquad(c))
                return &grunt::slTakeCover;
            if (skillLevelOf(c.w) == kSkillHard && aiHas(c, kCondCanRangeAttack2) &&
                aiOccupySlot(c, kSlotsGruntGrenade))
            {
                if (okToSpeak(c))
                    say(c, kSpeakThrow);
                return &grunt::slTossGrenadeCover;
            }
            return &grunt::slTakeCover;
        case kSchedAllySuppress:
            return grunt::scheduleOfType(c, grunt::kSchedSuppress);
        case kSchedAllyLineOfFire:
            return grunt::scheduleOfType(c, grunt::kSchedEstablishLineOfFire);
        case kSchedAllyCoverAndReload:
            return grunt::scheduleOfType(c, grunt::kSchedCoverAndReload);
        case kSchedRangeAttack1:
            // (The SAW from where he stands.)
            if (saw(c))
                c.me.mood |= kMoodStanding;
            if (!saw(c) && aiRandomLong(c.a, 0, 9) == 0)
                c.me.mood = static_cast<std::uint8_t>((c.me.mood & ~kMoodStanding) |
                                                      (aiRandomLong(c.a, 0, 1) ? kMoodStanding : 0));
            return grunt::standing(c) ? &grunt::slRangeAttack1B : &grunt::slRangeAttack1A;
        default:
            return grunt::scheduleOfType(c, type);
        }
    }

    inline bool alien(std::uint8_t cls)
    {
        return cls == kClassAlienMilitary || cls == kClassAlienMonster || cls == kClassAlienPrey ||
               cls == kClassAlienPredator;
    }

    /// GetSchedule: a grunt's way of fighting, but only once fired upon,
    /// and to cover when badly hurt; a guard's way of following and of
    /// standing about.
    inline const AiSchedule *getSchedule(AiCtx &c)
    {
        c.m.count1 = grunt::kSentenceNone;
        if (c.ai.held[c.index] & kHeldLanded)
        {
            c.ai.held[c.index] &= static_cast<std::uint8_t>(~kHeldLanded);
            return ally::scheduleOfType(c, grunt::kSchedRepelLand);
        }
        if (c.ai.held[c.index] & kHeldRope)
            return ally::scheduleOfType(c, c.m.state == kStateCombat ? grunt::kSchedRepelAttack : grunt::kSchedRepel);
        if (aiHas(c, kCondHearSound))
        {
            const AiSound *heard = aiBestSound(c);
            if (heard != nullptr && (heard->type & kSoundDanger))
            {
                if (okToSpeak(c))
                    say(c, kSpeakGrenade);
                return scheduleOfType(c, kSchedTakeCoverFromBestSound);
            }
        }
        switch (c.m.state)
        {
        case kStateCombat:
            if (aiHas(c, kCondEnemyDead))
            {
                if (okToSpeak(c))
                    talk::playSentence(c, kTalkKill, 4000, kAttnNorm);
                return aiBaseGetSchedule(c);
            }
            // (A medic on his way goes back: no healing in a fight.)
            if (medic::release(c))
                c.m.value2 = c.ai.now + 5000;
            // (A new enemy is fought once he is hurt: "do not fire until
            // fired upon".)
            if (aiHas(c, kCondNewEnemy) && aiHas(c, kCondLightDamage))
            {
                if (!aiInSquad(c))
                    return scheduleOfType(c, kSchedSmallFlinch);
                aiSquadLeader(c)->enemyEluded = false;
                if (!aiIsLeader(c))
                    return scheduleOfType(c, kSchedTakeCoverFromEnemy);
                if (okToSpeak(c))
                {
                    AiTarget t;
                    if (aiTargetOf(c.w, c.player, c.m.enemy, t))
                    {
                        if (t.isPlayer)
                            say(c, kSpeakAlert);
                        else if (alien(t.cls))
                            say(c, kSpeakMonster);
                    }
                }
                if (aiHas(c, kCondCanRangeAttack1))
                    return scheduleOfType(c, kSchedAllySuppress);
                return scheduleOfType(c, kSchedAllyLineOfFire);
            }
            if (aiHas(c, kCondHeavyDamage))
                return scheduleOfType(c, kSchedTakeCoverFromEnemy);
            if (aiHas(c, kCondNoAmmoLoaded) && armed(c))
                return scheduleOfType(c, kSchedAllyCoverAndReload);
            if (aiHas(c, kCondLightDamage))
            {
                if (aiRandomLong(c.a, 0, 99) <= 90 && c.m.enemy != kAiNone)
                {
                    if (okToSpeak(c))
                        c.m.count1 = kSpeakCover;
                    return scheduleOfType(c, kSchedTakeCoverFromEnemy);
                }
                return scheduleOfType(c, kSchedSmallFlinch);
            }
            if (aiHas(c, kCondCanMeleeAttack1))
                return scheduleOfType(c, kSchedMeleeAttack1);
            if (grunt::has(c, kGruntLauncher) && aiHas(c, kCondCanRangeAttack2) &&
                aiOccupySlot(c, kSlotsGruntGrenade))
                return scheduleOfType(c, kSchedRangeAttack2);
            if (aiHas(c, kCondCanRangeAttack1))
            {
                if (aiInSquad(c))
                {
                    AiMonster *leader = aiSquadLeader(c);
                    if (leader->enemyEluded && !aiHas(c, kCondEnemyFacingMe))
                    {
                        leader->enemyEluded = false;
                        return ally::scheduleOfType(c, grunt::kSchedFoundEnemy);
                    }
                }
                if (aiOccupySlot(c, kSlotsGruntEngage))
                    return scheduleOfType(c, kSchedRangeAttack1);
                if (aiHas(c, kCondCanRangeAttack2) && aiOccupySlot(c, kSlotsGruntGrenade))
                    return scheduleOfType(c, kSchedRangeAttack2);
                return scheduleOfType(c, kSchedTakeCoverFromEnemy);
            }
            if (aiHas(c, kCondEnemyOccluded))
            {
                if (aiHas(c, kCondCanRangeAttack2) && aiOccupySlot(c, kSlotsGruntGrenade))
                {
                    if (okToSpeak(c))
                        say(c, kSpeakThrow);
                    return scheduleOfType(c, kSchedRangeAttack2);
                }
                if (aiOccupySlot(c, kSlotsGruntEngage))
                {
                    if (okToSpeak(c))
                        c.m.count1 = kSpeakCharge;
                    return scheduleOfType(c, kSchedAllyLineOfFire);
                }
                if (okToSpeak(c) && aiRandomLong(c.a, 0, 1))
                    say(c, kSpeakTaunt);
                return scheduleOfType(c, kSchedStandoff);
            }
            // (One who follows the player stays with him rather than go
            // looking for a line of fire.)
            if (aiHas(c, kCondSeeEnemy) && !aiHas(c, kCondCanRangeAttack1) && !talk::isFollowing(c))
                return scheduleOfType(c, kSchedAllyLineOfFire);
            break;
        case kStateAlert:
        case kStateIdle:
            if (aiHas(c, kCondLightDamage | kCondHeavyDamage))
                return scheduleOfType(c, kSchedSmallFlinch);
            // Hurt to 20 out of a fight: a medic called.
            medic::call(c);
            if (c.m.enemy == kAiNone && talk::isFollowing(c))
            {
                if (c.player.health <= 0)
                {
                    talk::stopFollowing(c, false);
                    break;
                }
                if (aiHas(c, kCondClientPush))
                    return scheduleOfType(c, kSchedMoveAwayFollow);
                return scheduleOfType(c, kSchedTargetFace);
            }
            if (aiHas(c, kCondClientPush))
                return scheduleOfType(c, kSchedMoveAway);
            talk::trySmellTalk(c);
            break;
        default:
            break;
        }
        return aiBaseGetSchedule(c);
    }

    /// StartMonster's last word: his clip full, his voice by his head, and
    /// whether he followed the player (a save's, or the map before's).
    inline void started(AiCtx &c)
    {
        if (c.me.ammo == 0)
            c.me.ammo = static_cast<std::uint8_t>(clipSize(c));
        c.m.time1 = c.ai.now + 1000; // m_flNextGrenadeCheck
        c.m.count1 = grunt::kSentenceNone;
        const int head = c.me.body % kTorsoStep;
        c.m.talk.voicePitch = static_cast<std::uint8_t>(head == kHeadOpsMask || head == kHeadBandanaBlack ? 90 : 100);
        talk::started(c);
    }

    /// A grunt's events, and the SAW's seven shots (its clips' own frames).
    inline constexpr AiClipEvent kEvents[] = {
        {"standing_mp5", 0, grunt::kBurst1},      {"standing_mp5", 2, grunt::kBurst2},
        {"standing_mp5", 4, grunt::kBurst3},      {"crouching_mp5", 0, grunt::kBurst1},
        {"crouching_mp5", 2, grunt::kBurst2},     {"crouching_mp5", 4, grunt::kBurst3},
        {"standing_shotgun", 0, grunt::kBurst1},  {"crouching_shotgun", 0, grunt::kBurst1},
        {"standing_saw", 3, grunt::kBurst1},      {"standing_saw", 6, grunt::kBurst2},
        {"standing_saw", 9, grunt::kBurst2},      {"standing_saw", 12, grunt::kBurst2},
        {"standing_saw", 13, grunt::kBurst2},     {"standing_saw", 16, grunt::kBurst2},
        {"standing_saw", 19, grunt::kBurst3},     {"crouching_saw", 3, grunt::kBurst1},
        {"crouching_saw", 6, grunt::kBurst2},     {"crouching_saw", 9, grunt::kBurst2},
        {"crouching_saw", 12, grunt::kBurst2},    {"crouching_saw", 13, grunt::kBurst2},
        {"crouching_saw", 16, grunt::kBurst2},    {"crouching_saw", 19, grunt::kBurst3},
        {"reload_mp5", 47, grunt::kReload},       {"reload_shotgun", 47, grunt::kReload},
        {"reload_saw", 47, grunt::kReload},       {"throwgrenade", 36, grunt::kGrenToss},
        {"launchgrenade", 16, grunt::kGrenLaunch}, {"drop_grenade", 22, grunt::kGrenDrop},
        {"frontkick", 14, grunt::kKick},          {"advance_signal", 1, grunt::kCaughtEnemy},
        {"repel_shoot", 1, grunt::kBurst1},       {"repel_shoot", 3, grunt::kBurst2},
        {"repel_shoot", 5, grunt::kBurst3},       {"diesimple", 3, grunt::kDropGun},
        {"dieback1", 5, grunt::kDropGun},         {"diebackwards", 6, grunt::kDropGun},
        {"dieforward", 3, grunt::kDropGun},       {"dieheadshot", 1, grunt::kDropGun},
        {"diegutshot", 0, grunt::kDropGun},       {nullptr, 0, 0}};

    inline const AiKind &kind()
    {
        static const AiKind k = []
        {
            AiKind k = grunt::kind();
            k.kind = static_cast<std::uint8_t>(ActorKind::GruntAlly);
            k.followers = 6;
            k.health = skillOpfor(kSkillMedium).hgruntAllyHealth;
            k.capability |= kCapHear;
            k.soundMask |= kSoundCarcass | kSoundMeat | kSoundGarbage;
            k.relationship = talk::relationship;
            k.sound = sound;
            k.checkRange1 = checkRange1;
            k.checkAmmo = checkAmmo;
            k.traceAttack = traceAttack;
            k.takeDamage = takeDamage;
            k.killed = killed;
            k.animEvent = animEvent;
            k.setActivity = setActivity;
            k.startTask = startTask;
            k.runTask = runTask;
            k.getSchedule = getSchedule;
            k.scheduleOfType = scheduleOfType;
            k.started = started;
            k.frame = talk::frame;
            k.clipEvents = kEvents;
            return k;
        }();
        return k;
    }

    /// Which of the grunt's schedules he runs: the family's own copies (the
    /// military family has its own), in its save block.
    inline const AiSchedule *const kSchedules[] = {
        &grunt::slFail,          &grunt::slCombatFail,     &grunt::slVictoryDance,      &grunt::slEstablishLineOfFire,
        &grunt::slFoundEnemy,    &grunt::slCombatFace,     &grunt::slSignalSuppress,    &grunt::slSuppress,
        &grunt::slWaitInCover,   &grunt::slTakeCover,      &grunt::slGrenadeCover,      &grunt::slTossGrenadeCover,
        &grunt::slTakeCoverFromBestSound, &grunt::slHideReload, &grunt::slSweep,        &grunt::slRangeAttack1A,
        &grunt::slRangeAttack1B, &grunt::slRangeAttack2,   &grunt::slRepel,             &grunt::slRepelAttack,
        &grunt::slRepelLand,
    };
    inline bool inGruntSchedule(const AiCtx &c)
    {
        for (const AiSchedule *s : kSchedules)
        {
            if (c.m.schedule == s)
                return true;
        }
        return false;
    }
} // namespace hldata::opfor::ally
