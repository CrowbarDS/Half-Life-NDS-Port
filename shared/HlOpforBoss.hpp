#pragma once

// Opposing Force's great beasts (the family kFamilyOpforBoss: loaded only
// with the maps that have one of them; a DSi's only): the pit worm, the gene
// worm and what goes with them. As the family kFamilyOpfor (HlOpfor.hpp), it
// sets what the core reaches of it as it comes and clears it as it goes.
//
// Included at the end of HlMonsters.hpp.

#include "HlGame.hpp"

namespace hldata::opforboss
{
    // ------------------------------------------------------------- the pit worm
    //
    // monster_pitworm_up: in a pit, rising and sinking to the level of the
    // platform its enemy is on (the map's info_targets pw_tleveldead and
    // pw_tlevel1 to 3), its body and head turned to them; from there it
    // swipes at the platform, or blasts a beam from its eye across it. It
    // thinks for itself (no schedules), ten times a second. Shots hurt it
    // only in the eye, and what that takes from it it has back at once, with
    // a flinch: it dies only when the map uses it (and then sinks away), and
    // a map's steam (info_pitworm_steam_lock) keeps it from its top level.
    namespace pitworm
    {
        /// pit_worm_up.mdl's sequences, in its order (PITWORM_ANIM_*).
        enum : int
        {
            kIdleLong, kIdleShort, kLevel2AttackCenter, kScream, kLevel1AttackCenter, kLevel2AttackLeft,
            kLevel1AttackRight, kLevel1AttackLeft, kRangeAttack, kLevel3Attack1, kLevel3Attack2, kFlinch1,
            kFlinch2, kDeath, kSeqCount
        };
        inline constexpr const char *kSeqNames[kSeqCount] = {
            "idle", "idle2", "attack", "scream", "attacklow", "doorclaw1", "doorclaw2",
            "doorclaw3", "eyeblast", "platclaw1", "platclaw2", "flinch1", "flinch2", "death"};
        // Its events.
        inline constexpr int kEventHitGround = 1, kEventShootBeam = 2, kEventLockYaw = 4;

        /// Degrees, as 65536 to the circle.
        constexpr int deg(int d) { return d * 65536 / 360; }
        /// How fast it rises and sinks (10 units a think; 5 dying), and how
        /// fast its body and head turn (5 degrees a think): a second's worth.
        inline constexpr int kRisePerSecond = 100, kSinkPerSecond = 50;
        inline constexpr int kTurnPerSecond = deg(50);
        /// Its eye's height above where it is, by level (the top one's more).
        inline constexpr int kEyeHeight = 300, kTopEyeHeight = 350;
        inline constexpr int kLevels = 4;
        /// Its voice is heard almost anywhere (ATTN 0.1).
        inline constexpr int kVoiceRadius = 10000;

        // Its own fields. ActorState: aimYaw its body's turn, wantYaw its
        // head's, aimPitch its head's tip (65536 to the circle: actorControls
        // draws them); foeAt where its beam is aimed, reach the beam's offset
        // across it (units); painMs when it may next cry out, lookMs when it
        // last blinked (AiWorld::now). AiMonster: count1 the bits below,
        // value1 and value2 where its body and head would turn to, `other`
        // where its head would tip to; moveGoal[2] the height it makes for;
        // vec1 where its enemy was last seen (plus 24 up); squadMember[0..3]
        // the records of its levels (-1: none); time1 until its beam is out,
        // time2 until its eye may be hurt again, time3 until it may swipe
        // again, waitFinished until it may strike again by touch, hungryTime
        // when it began dying, lastEnemySightTime when it last saw its enemy;
        // flag3 that it has started.
        inline constexpr int kAttacking = 1 << 0;
        inline constexpr int kLockHeight = 1 << 1;
        inline constexpr int kLockYaw = 1 << 2;
        inline constexpr int kWasHit = 1 << 3;
        inline constexpr int kFirstSighting = 1 << 4;
        inline constexpr int kTopLocked = 1 << 5;
        inline constexpr int kBeamOn = 1 << 6;
        inline constexpr int kBeamLeft = 1 << 7; ///< its beam sweeps the other way (m_flBeamDir -1)
        inline constexpr int kLevelShift = 8;     ///< m_iLevel, two bits
        inline constexpr int kBlinkShift = 10;    ///< which of its blink's steps it is at (0: none), three bits

        inline bool has(const AiCtx &c, int bit) { return (c.m.count1 & bit) != 0; }
        inline void set(AiCtx &c, int bit, bool on) { c.m.count1 = on ? c.m.count1 | bit : c.m.count1 & ~bit; }
        inline int level(const AiCtx &c) { return (c.m.count1 >> kLevelShift) & 3; }
        inline void setLevel(AiCtx &c, int n) { c.m.count1 = (c.m.count1 & ~(3 << kLevelShift)) | (n << kLevelShift); }

        /// m_flTargetLevels[n]: its level's target's height, or (none) where
        /// it was put.
        inline fx targetLevel(const AiCtx &c, int n)
        {
            const int r = c.m.squadMember[n];
            if (r >= 0 && r < c.w.recordCount && !c.w.states[r].dead)
                return c.w.records[r].move[2];
            return c.index < c.a.recordCount ? c.a.records[c.index].origin[2] : c.me.pos[2];
        }
        /// m_flLevels[n]: where it is when its eye is at that level.
        inline fx levelHeight(const AiCtx &c, int n)
        {
            return targetLevel(c, n) - fxFromInt(n == 3 ? kTopEyeHeight : kEyeHeight);
        }

        inline int clipOf(const AiCtx &c, int seq)
        {
            const ModelView *model = actorModel(c.a, c.me);
            return model != nullptr && seq >= 0 && seq < kSeqCount ? model->findClip(nameHash(kSeqNames[seq])) : -1;
        }
        inline int seqOf(const AiCtx &c)
        {
            for (int s = 0; s < kSeqCount; ++s)
            {
                if (c.me.clip >= 0 && clipOf(c, s) == c.me.clip)
                    return s;
            }
            return -1;
        }
        inline bool loops(const AiCtx &c)
        {
            const ModelView *model = actorModel(c.a, c.me);
            return model != nullptr && c.me.clip >= 0 && (model->clips[c.me.clip].flags & kClipLoops) != 0;
        }
        /// Into `seq` from its start (ResetSequenceInfo) -- or, if that is
        /// what it plays already and it goes round, on with it.
        inline void play(AiCtx &c, int seq, bool again = false)
        {
            const int clip = clipOf(c, seq);
            if (clip < 0 || (!again && clip == c.me.clip && loops(c)))
                return;
            c.me.clip = static_cast<std::int16_t>(clip);
            c.me.frame = 0;
            c.me.lastFrame = 0;
            c.me.frozen = false;
            c.me.finished = false;
            c.me.once = !loops(c);
        }
        /// DispatchAnimEvents' m_fSequenceFinished: within a think of the
        /// end of its clip (or at the end of one that does not go round).
        inline bool seqFinished(const AiCtx &c)
        {
            const ModelView *model = actorModel(c.a, c.me);
            if (model == nullptr || c.me.clip < 0)
                return true;
            const ModelClip &clip = model->clips[c.me.clip];
            const std::int32_t last = clip.frameCount > 1 ? (clip.frameCount - 1) << 8 : 0;
            const std::int32_t ahead = static_cast<std::int32_t>(c.me.frame) + kAiThinkMs * clip.fps / 1000;
            return last == 0 || (c.me.once && c.me.finished) || ahead >= last;
        }

        inline void eyeOf(AiCtx &c, fx *eye)
        {
            if (!actorAttachment(c.a, c.me, 0, eye))
            {
                eye[0] = c.me.pos[0];
                eye[1] = c.me.pos[1];
                eye[2] = c.me.pos[2] + fxFromInt(kEyeHeight);
            }
        }

        /// What it says (CHAN_VOICE: one at a time, the last cut off), from
        /// its head.
        inline void voice(AiCtx &c, CommonSound sound)
        {
            if (c.w.heard == nullptr || static_cast<std::uint16_t>(sound) >= c.w.heard->commons)
                return;
            const fx at[3] = {c.me.pos[0], c.me.pos[1], c.me.pos[2] + fxFromInt(kEyeHeight)};
            c.w.heard->add(static_cast<std::uint16_t>(sound), at, 127, kVoiceRadius, kSoundLoopOn, 100,
                           static_cast<std::uint16_t>(kSoundTagActor | c.index));
        }
        /// ... and what its blows sound (CHAN_WEAPON, ATTN_NORM), 95 to 105.
        inline void strike(AiCtx &c, CommonSound sound, const fx *at)
        {
            if (c.w.heard != nullptr)
                c.w.heard->add(sound, at, 127, kRadiusLarge, aiRandomLong(c.a, 95, 105));
        }
        inline CommonSound pick(AiCtx &c, CommonSound first, int count)
        {
            return static_cast<CommonSound>(static_cast<int>(first) + aiRandomLong(c.a, 0, count - 1));
        }
        /// IdleSound, and PainSound (no more than every two to five seconds).
        inline void idleSound(AiCtx &c) { voice(c, pick(c, CommonSound::PitWormFlinch1, 2)); }
        inline void painSound(AiCtx &c)
        {
            if (c.me.painMs > c.ai.now)
                return;
            c.me.painMs = c.ai.now + aiRandomMs(c.a, 2000, 5000);
            voice(c, pick(c, CommonSound::PitWormFlinch1, 2));
        }

        /// Its skin, by its blink's step: the model's last two are its
        /// second and third again (which the converter keeps no copies of).
        inline void blinkTo(AiCtx &c, int step)
        {
            c.m.count1 = (c.m.count1 & ~(7 << kBlinkShift)) | (step << kBlinkShift);
            c.me.skin = static_cast<std::uint8_t>(step == 4 ? 2 : (step == 5 ? 1 : step));
        }
        inline int blinkStep(const AiCtx &c) { return (c.m.count1 >> kBlinkShift) & 7; }

        /// Whether it sees `to` from its eye (FVisible: the world alone).
        inline bool sees(AiCtx &c, const fx *eye, const fx *to) { return lineClear(*c.w.world, eye, to); }
        inline void playerEye(const AiCtx &c, fx *out)
        {
            out[0] = c.player.origin[0];
            out[1] = c.player.origin[1];
            out[2] = c.player.origin[2] + c.player.viewHeight;
        }
        inline bool seesPlayer(AiCtx &c, const fx *eye)
        {
            if (c.player.health <= 0 || unseen(c.player))
                return false;
            fx at[3];
            playerEye(c, at);
            return sees(c, eye, at);
        }
        /// UTIL_AngleDiff(yaw of where `to` is from `from`, its own).
        inline int yawTo(const AiCtx &c, const fx *from, const fx *to)
        {
            return static_cast<std::int16_t>(fxAtan2Turns(to[1] - from[1], to[0] - from[0]) - c.me.yaw);
        }
        inline int clampTo(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }
        inline bool flatWithin(const fx *a, const fx *b, int units)
        {
            const fx d[3] = {a[0] - b[0], a[1] - b[1], 0};
            return fxLengthBelow(d, fxFromInt(units));
        }

        /// The beam from its eye along its aim, `offset` units across it
        /// (ShootBeam, StrafeBeam): what it meets is burnt; a wall is marked,
        /// and sparks.
        inline void beam(AiCtx &c, const fx *eye)
        {
            fx d[3] = {c.me.foeAt[0] - eye[0], c.me.foeAt[1] - eye[1], c.me.foeAt[2] - eye[2]};
            const fx length = fxLength(d);
            const fx flat = [&] { const fx f[3] = {d[0], d[1], 0}; return fxLength(f); }();
            fx to[3];
            for (int k = 0; k < 3; ++k)
            {
                // (Its right, level: across the way it looks.)
                const fx unit = length > 0 ? static_cast<fx>((static_cast<std::int64_t>(d[k]) << kFxShift) / length) : 0;
                const fx right = flat <= 0 ? 0
                                 : k == 0  ? static_cast<fx>((static_cast<std::int64_t>(d[1]) << kFxShift) / flat)
                                 : k == 1  ? static_cast<fx>((static_cast<std::int64_t>(-d[0]) << kFxShift) / flat)
                                           : 0;
                to[k] = eye[k] + unit * 1280 + fxMul(right, c.me.reach);
            }
            fx way[3] = {to[0] - eye[0], to[1] - eye[1], to[2] - eye[2]};
            const fx reach = fxLength(way);
            for (int k = 0; k < 3; ++k)
                way[k] = reach > 0 ? static_cast<fx>((static_cast<std::int64_t>(way[k]) << kFxShift) / reach) : 0;
            fx end[3];
            const std::int16_t hit = aiTraceLine(c, eye, way, fxToInt(reach), end);
            if (hit != kAiNone)
            {
                aiDamageTarget(c, hit, skillOpfor(skillLevelOf(c.w)).pitwormDmgBeam, kDmgEnergyBeam);
            }
            else
            {
                fx at[3], normal[3];
                int on = -1;
                const fx past[3] = {end[0] + way[0] * 2, end[1] + way[1] * 2, end[2] + way[2] * 2};
                if (markShot(c.a, *c.w.world, eye, past, false, at, normal, &on))
                    sparksAdd(c.a, at);
            }
            sparksAdd(c.a, eye);
            // (Its laserbeam, green (0, 255, 32), 32 wide: a think's worth.)
            Effect &e = effectAdd(c.a, kEffectBeam, eye, end, 32, kAiThinkMs + 30);
            e.colour = static_cast<std::uint16_t>(0 | 31 << 5 | 4 << 10);
        }

        inline void beamOff(AiCtx &c) { set(c, kBeamOn, false); }

        /// ShootBeam: at its enemy, swept from one side of it to the other
        /// for most of a second; its head thrown the way it sweeps.
        inline void shootBeam(AiCtx &c, const fx *eye)
        {
            if (c.m.enemy != kAiPlayer)
                return;
            const bool left = c.me.wantYaw > 0;
            set(c, kBeamLeft, left);
            const int dir = left ? -1 : 1;
            c.me.reach = fxFromInt(-dir * 80);
            set(c, kBeamOn, true);
            beam(c, eye);
            c.m.time1 = c.ai.now + 900;
            const int yaw = c.me.wantYaw - dir * deg(25);
            if (yaw >= -deg(45) && yaw <= deg(45))
                c.me.wantYaw = yaw;
            c.m.value2 += dir * deg(50);
            strike(c, aiRandomLong(c.a, 0, 1) ? CommonSound::BeamStart8 : CommonSound::BeamStart3, c.me.pos);
        }
        inline void strafeBeam(AiCtx &c, const fx *eye)
        {
            c.me.reach += fxFromInt(has(c, kBeamLeft) ? -20 : 20);
            beam(c, eye);
        }

        /// TrackEnemy: where to turn to, to look at its enemy; and the level
        /// it is on to make for.
        inline void trackEnemy(AiCtx &c, const fx *eye)
        {
            fx at[3];
            playerEye(c, at);
            const fx from[3] = {c.me.pos[0], c.me.pos[1], eye[2]};
            const fx d[3] = {at[0] - from[0], at[1] - from[1], 0};
            c.m.other = static_cast<std::int16_t>(
                clampTo(static_cast<std::int16_t>(fxAtan2Turns(at[2] - from[2], fxLength(d))), -deg(45), deg(45)));
            const int yaw = yawTo(c, from, at);
            if (!has(c, kLockYaw))
            {
                if (yaw < 0)
                    c.m.value1 = yaw > (level(c) == 1 ? -deg(30) : -deg(50)) ? yaw : (level(c) == 1 ? -deg(30) : -deg(50));
                if (yaw > 0)
                    c.m.value1 = yaw < (level(c) == 2 ? deg(30) : deg(50)) ? yaw : (level(c) == 2 ? deg(30) : deg(50));
            }
            const int head = clampTo(c.me.aimYaw - yaw, -deg(45), deg(45));
            if (!has(c, kAttacking) || has(c, kBeamOn))
                c.m.value2 = head;
            if (!has(c, kLockHeight))
            {
                int n = 0;
                for (int i = has(c, kTopLocked) ? 2 : 3; i > 0; --i)
                {
                    if (c.player.origin[2] > targetLevel(c, i))
                    {
                        n = i;
                        break;
                    }
                }
                setLevel(c, n);
                c.m.moveGoal[2] = levelHeight(c, n);
            }
        }

        /// ClawAttack: a swipe at its enemy's platform, or its beam -- by its
        /// level, which way they are and how far; false if none will do.
        inline bool clawAttack(AiCtx &c, const fx *eye)
        {
            if (c.m.enemy != kAiPlayer || c.me.pos[2] != c.m.moveGoal[2] || c.m.time3 > c.ai.now)
                return false;
            const bool near = flatWithin(c.me.pos, c.player.origin, 425);
            int seq = seqOf(c);
            const int yaw = yawTo(c, c.me.pos, c.m.vec1);
            const int lvl = level(c);
            if (!sees(c, eye, c.m.vec1))
            {
                if (!flatWithin(c.me.pos, c.player.origin, 600))
                    return false;
                if (lvl == 2)
                {
                    if (yaw < deg(30))
                        return false;
                    seq = kLevel2AttackLeft;
                    c.m.value2 = 0;
                }
                else if (lvl == 1)
                {
                    if (yaw <= -deg(30))
                        seq = kLevel1AttackRight;
                    else if (yaw >= deg(30))
                        seq = kLevel1AttackLeft;
                    else
                        return false;
                    c.m.value2 = 0;
                }
                // (At the bottom or the top it plays on what it played: the
                // game's.)
                play(c, seq);
                voice(c, pick(c, CommonSound::PitWormSwipe1, 3));
                set(c, kLockHeight | kLockYaw | kAttacking, true);
                return true;
            }
            set(c, kLockYaw, false);
            bool beam = false;
            if (lvl == 2)
            {
                if (yaw < deg(30))
                {
                    beam = !near || yaw <= -deg(50);
                    seq = beam ? kRangeAttack : kLevel2AttackCenter;
                }
                else
                {
                    seq = kLevel2AttackLeft;
                    c.m.value2 = 0;
                    set(c, kLockYaw, true);
                }
            }
            else if (lvl == 3)
            {
                beam = !near;
                seq = beam ? kRangeAttack : (aiRandomLong(c.a, 0, 1) ? kLevel3Attack2 : kLevel3Attack1);
            }
            else if (lvl == 1)
            {
                if (yaw < deg(50))
                {
                    if (yaw > -deg(30))
                    {
                        beam = !near;
                        seq = beam ? kRangeAttack : kLevel1AttackCenter;
                    }
                    else
                    {
                        seq = kLevel1AttackRight;
                    }
                }
                else
                {
                    seq = kLevel1AttackLeft;
                    c.m.value2 = 0;
                    set(c, kLockYaw, true);
                }
            }
            else
            {
                return false;
            }
            if (beam)
            {
                for (int k = 0; k < 3; ++k)
                    c.me.foeAt[k] = c.m.vec1[k];
            }
            play(c, seq);
            voice(c, beam ? CommonSound::PitWormEyeblast : pick(c, CommonSound::PitWormSwipe1, 3));
            set(c, kAttacking | kLockHeight, true);
            return true;
        }

        /// NextActivity: done with what it played, what next.
        inline void nextActivity(AiCtx &c, const fx *eye)
        {
            if (c.m.enemy == kAiPlayer && c.player.health <= 0)
            {
                c.m.enemy = kAiNone;
                c.m.value2 = 0;
            }
            if (c.ai.now > c.m.lastEnemySightTime + 15000 && c.m.enemy == kAiPlayer &&
                !flatWithin(c.me.pos, c.player.origin, 700))
                c.m.enemy = kAiNone;
            if (c.m.enemy == kAiNone)
            {
                // Look(4096): the player, in its sight (within 60 degrees of
                // the way it faces) and not too far.
                fx forward[3];
                aiForward(c.me.yaw, forward);
                const fx d[3] = {c.player.origin[0] - c.me.pos[0], c.player.origin[1] - c.me.pos[1], 0};
                const fx length = fxLength(d);
                const bool inCone =
                    length > 0 && (static_cast<std::int64_t>(d[0]) * forward[0] + static_cast<std::int64_t>(d[1]) * forward[1]) >
                                      static_cast<std::int64_t>(length) * fxDot(0.5);
                const fx far[3] = {d[0], d[1], c.player.origin[2] - c.me.pos[2]};
                if (inCone && fxLengthBelow(far, fxFromInt(4096)) && seesPlayer(c, eye))
                {
                    c.m.enemy = kAiPlayer;
                    voice(c, CommonSound::PitWormAlert);
                }
            }
            if (c.m.enemy == kAiNone || has(c, kFirstSighting))
            {
                if (has(c, kWasHit))
                {
                    play(c, aiRandomLong(c.a, 0, 1) ? kFlinch2 : kFlinch1);
                    set(c, kWasHit, false);
                    painSound(c);
                    set(c, kLockHeight | kLockYaw | kAttacking, false);
                }
                else if (c.me.pos[2] == c.m.moveGoal[2])
                {
                    const int off = c.m.value1 - c.me.aimYaw;
                    if (off > deg(10) || off < -deg(10) || !clawAttack(c, eye))
                    {
                        if (aiRandomLong(c.a, 0, 2) == 0)
                            idleSound(c);
                        play(c, kIdleShort);
                        set(c, kLockHeight | kLockYaw | kAttacking, false);
                    }
                }
                else
                {
                    if (aiRandomLong(c.a, 0, 2) == 0)
                        idleSound(c);
                    play(c, kIdleLong);
                    set(c, kLockHeight | kLockYaw | kAttacking, false);
                }
            }
            else
            {
                play(c, kScream);
                set(c, kFirstSighting, true);
            }
        }

        /// Spawn and StartupThink: its levels found, as high as it was put
        /// (or at the level its target names), at its full health.
        inline void start(AiCtx &c)
        {
            c.m.flag3 = true;
            static const char *const kNames[kLevels] = {"pw_tleveldead", "pw_tlevel1", "pw_tlevel2", "pw_tlevel3"};
            for (int n = 0; n < kLevels; ++n)
            {
                c.m.squadMember[n] = -1;
                const std::uint32_t hash = nameHash(kNames[n]);
                for (int r = 0; r < c.w.recordCount && c.w.nameHashes != nullptr; ++r)
                {
                    const std::uint16_t name = c.w.records[r].name;
                    if (c.w.records[r].kind == static_cast<std::uint8_t>(LogicKind::Target) && name != 0 &&
                        name < c.w.nameCount && c.w.nameHashes[name] == hash)
                    {
                        c.m.squadMember[n] = static_cast<std::int16_t>(r);
                        break;
                    }
                }
            }
            c.me.health = static_cast<std::int16_t>(skillOpfor(skillLevelOf(c.w)).pitwormHealth);
            c.m.maxHealth = c.me.health;
            c.m.count1 = 0;
            c.m.moveGoal[2] = c.me.pos[2];
            // (Its target: the level it starts at, plus one -- ActorRecord::
            // item's low 8.)
            const int named = c.index < c.a.recordCount ? static_cast<int>(c.a.records[c.index].item & 0xFF) : 0;
            if (named > 0 && named <= kLevels)
            {
                setLevel(c, named - 1);
                c.m.moveGoal[2] = levelHeight(c, named - 1);
            }
            c.m.enemy = kAiNone;
            c.m.deadflag = 0;
            c.me.aimYaw = c.me.wantYaw = c.me.aimPitch = 0;
            c.m.value1 = c.m.value2 = 0;
            c.m.other = 0;
            c.m.time1 = c.m.time2 = c.m.time3 = c.m.waitFinished = 0;
            c.me.lookMs = c.ai.now;
            c.me.painMs = 0;
            blinkTo(c, 0);
            play(c, kIdleLong, true);
        }

        /// HitTouch: the player in one of its hit boxes as it is posed now,
        /// at most once a second: 20 (and 10 more from a claw's tip, group
        /// 2), thrown up and their view rolled.
        inline void touchTest(AiCtx &c)
        {
            if (c.ai.now < c.m.waitFinished || c.player.health <= 0)
                return;
            fx lo[3], hi[3];
            targetBox(c.me, lo, hi);
            for (int k = 0; k < 3; ++k)
            {
                if (c.player.origin[k] < lo[k] || c.player.origin[k] > hi[k])
                    return;
            }
            const ModelView *model = actorModel(c.a, c.me);
            if (model == nullptr || model->header->hitboxCount == 0 || c.me.clip < 0)
                return;
            BoneMatrix *bones = attachmentBones();
            std::int32_t controls[kModelControls];
            const bool controlled = actorControls(c.me, controls);
            poseModel(*model, c.me.clip, c.me.frame, bones, controlled ? controls : nullptr, c.me.blend.value);
            fx sine, cosine;
            fxSinCos(c.me.yaw, sine, cosine);
            const fx rel[3] = {c.player.origin[0] - c.me.pos[0], c.player.origin[1] - c.me.pos[1],
                               c.player.origin[2] - c.me.pos[2]};
            const fx at[3] = {fxMul(rel[0], cosine) + fxMul(rel[1], sine), fxMul(rel[1], cosine) - fxMul(rel[0], sine),
                              rel[2]};
            int group = -1;
            for (int n = 0; n < model->header->hitboxCount; ++n)
            {
                const ModelHitbox &box = model->hitboxes[n];
                const BoneMatrix &bone = bones[box.bone];
                const fx o[3] = {at[0] - bone.t[0], at[1] - bone.t[1], at[2] - bone.t[2]};
                bool inside = true;
                for (int k = 0; k < 3 && inside; ++k)
                {
                    const fx local = static_cast<fx>((static_cast<std::int64_t>(bone.r[k]) * o[0] +
                                                      static_cast<std::int64_t>(bone.r[3 + k]) * o[1] +
                                                      static_cast<std::int64_t>(bone.r[6 + k]) * o[2]) >>
                                                     kBoneRotShift);
                    // (The player's box about their middle, 32 across and
                    // 72 high: as far as 24 from it, whichever way.)
                    const fx boxLo = (static_cast<fx>(box.mins[k]) << (kFxShift - kHitboxShift)) - fxFromInt(24);
                    const fx boxHi = (static_cast<fx>(box.maxs[k]) << (kFxShift - kHitboxShift)) + fxFromInt(24);
                    inside = local >= boxLo && local <= boxHi;
                }
                if (inside && box.group > group)
                    group = box.group;
            }
            if (group < 0)
                return;
            aiDamageTarget(c, kAiPlayer, group == 2 ? 30 : 20, kDmgCrush | kDmgSlash);
            c.ai.punch[2] = fxFromInt(15);
            const fx up[3] = {0, 0, fxFromInt(200)};
            detail::aiShove(c, kAiPlayer, up);
            const int which = aiRandomLong(c.a, 0, 2);
            strike(c, which == 0 ? CommonSound::ClawStrike : (which == 1 ? CommonSound::ClawStrike2 : CommonSound::ClawStrike3),
                   c.me.pos);
            c.m.waitFinished = c.ai.now + 1000;
        }

        /// DyingThink: its death played, it sinks (after three seconds) to
        /// the bottom, and is gone.
        inline void dyingThink(AiCtx &c)
        {
            if (c.m.deadflag == 0)
            {
                c.m.deadflag = 1;
                c.m.moveGoal[2] = levelHeight(c, 0);
                play(c, kDeath, true);
                voice(c, CommonSound::PitWormDeath);
                c.m.hungryTime = c.ai.now;
                beamOff(c);
                return;
            }
            const fx d = c.me.pos[2] - levelHeight(c, 0);
            if (d < fxFromInt(16) && d > -fxFromInt(16))
            {
                c.m.deadflag = 2;
                c.me.active = false;
                actorPlaceBox(c.a, c.index);
            }
        }

        inline void think(AiCtx &c)
        {
            if (!c.m.flag3)
                start(c);
            if (c.me.script >= 0)
                return;
            if (c.m.deadflag != 0)
            {
                dyingThink(c);
                return;
            }
            // Used by name: on, a noise where whoever it is; toggled or off,
            // it dies (CommandUse: DyingThink from then on).
            if (c.me.switched != 0)
            {
                const int use = c.me.switched - 1;
                c.me.switched = 0;
                if (use == kUseOn)
                {
                    aiSound(c.a, kSoundWorld, c.player.origin, 1024, 1000);
                }
                else if (use == kUseToggle || use == kUseOff)
                {
                    dyingThink(c);
                    return;
                }
            }
            fx eye[3];
            eyeOf(c, eye);
            if (has(c, kBeamOn))
            {
                if (c.m.enemy == kAiPlayer && c.m.time1 > c.ai.now)
                    strafeBeam(c, eye);
                else
                    beamOff(c);
            }
            // Its blink, every six to nine seconds: through its skins and
            // back, a step a think (the first taken at once, as the game's).
            if (c.ai.now - c.me.lookMs >= 6000 && !has(c, kBeamOn) && c.ai.now - c.me.lookMs >= aiRandomMs(c.a, 6000, 9000))
            {
                blinkTo(c, 1);
                c.me.lookMs = c.ai.now;
            }
            if (blinkStep(c) > 0)
                blinkTo(c, blinkStep(c) == 5 ? 0 : blinkStep(c) + 1);
            if (has(c, kWasHit))
            {
                play(c, aiRandomLong(c.a, 0, 1) ? kFlinch2 : kFlinch1, true);
                set(c, kWasHit, false);
                painSound(c);
            }
            else if (seqFinished(c))
            {
                if (has(c, kAttacking))
                {
                    set(c, kLockHeight | kLockYaw | kAttacking, false);
                    c.m.time3 = c.ai.now + 250;
                }
                nextActivity(c, eye);
            }
            if (c.m.enemy == kAiPlayer && seesPlayer(c, eye))
            {
                c.m.lastEnemySightTime = c.ai.now;
                for (int k = 0; k < 3; ++k)
                    c.m.vec1[k] = c.player.origin[k];
                c.m.vec1[2] += fxFromInt(24);
            }
            const fx lowest = levelHeight(c, 0), highest = levelHeight(c, 3);
            c.m.moveGoal[2] = c.m.moveGoal[2] > highest ? highest : (c.m.moveGoal[2] < lowest ? lowest : c.m.moveGoal[2]);
            if (c.m.enemy == kAiPlayer && !has(c, kBeamOn))
                trackEnemy(c, eye);
            touchTest(c);
        }

        /// Each frame: ChangeLevel -- up or down to the height it makes for,
        /// its body and head turned and tipped towards where they would be
        /// -- at a think's pace spread over the frames. (Dying, it waits
        /// three seconds, and sinks at half the pace.)
        inline void frame(AiCtx &c, int ms)
        {
            if (!c.me.active || c.me.script >= 0 || !c.m.flag3)
                return;
            const bool dying = c.m.deadflag != 0;
            if (dying && c.ai.now - c.m.hungryTime <= 3000)
                return;
            const fx step = fxFromInt(dying ? kSinkPerSecond : kRisePerSecond) * ms / 1000;
            const fx goal = c.m.moveGoal[2];
            if (c.me.pos[2] != goal)
            {
                c.me.pos[2] = goal > c.me.pos[2] ? (goal - c.me.pos[2] > step ? c.me.pos[2] + step : goal)
                                                 : (c.me.pos[2] - goal > step ? c.me.pos[2] - step : goal);
                actorPlaceBox(c.a, c.index);
            }
            const int turn = kTurnPerSecond * ms / 1000;
            auto toward = [turn](std::int32_t &value, int want)
            {
                value = want > value ? (want - value > turn ? value + turn : want)
                                     : (value - want > turn ? value - turn : want);
            };
            toward(c.me.aimYaw, c.m.value1);
            toward(c.me.wantYaw, c.m.value2);
            toward(c.me.aimPitch, c.m.other);
        }

        inline void animEvent(AiCtx &c, int event)
        {
            switch (event)
            {
            case kEventHitGround:
            {
                strike(c, aiRandomLong(c.a, 0, 1) ? CommonSound::TentacleStrike2 : CommonSound::TentacleStrike, c.me.pos);
                const bool big = seqOf(c) == kLevel2AttackCenter;
                const fx d[3] = {c.player.origin[0] - c.me.pos[0], c.player.origin[1] - c.me.pos[1],
                                 c.player.origin[2] - c.me.pos[2]};
                if (fxLengthBelow(d, fxFromInt(big ? 1000 : 750)))
                    shakeStart(c.w, fxFromInt(big ? 12 : 4), big ? 2000 : 1000);
                break;
            }
            case kEventShootBeam:
            {
                if (c.m.enemy != kAiPlayer)
                    break;
                for (int k = 0; k < 3; ++k)
                    c.me.foeAt[k] = c.player.origin[k];
                c.me.foeAt[2] += fxFromInt(24);
                fx eye[3];
                eyeOf(c, eye);
                shootBeam(c, eye);
                set(c, kLockYaw, true);
                break;
            }
            case kEventLockYaw:
                set(c, kLockYaw, true);
                break;
            default:
                break;
            }
        }

        /// TraceAttack: only its eye (hit group 1) is hurt, and not again
        /// for two to four seconds once what it has is gone -- which it then
        /// has back, flinching. Its first enemy may be whoever shot it. Every
        /// blow is a cry of pain (TakeDamage), and nothing more.
        inline bool traceAttack(AiCtx &c, AiDamage &d)
        {
            if (c.m.deadflag != 0)
                return false;
            if (d.group == kHitHead && c.ai.now > c.m.time2)
            {
                c.me.health = static_cast<std::int16_t>(c.me.health - d.amount);
                if (c.me.health <= 0)
                {
                    c.me.health = static_cast<std::int16_t>(c.m.maxHealth);
                    set(c, kWasHit, true);
                    c.m.time2 = c.ai.now + 1000 * aiRandomLong(c.a, 2, 4);
                }
                fx eye[3];
                eyeOf(c, eye);
                effectAdd(c.a, kEffectBlood, eye, nullptr, 1, 250);
                if (d.attacker == kAiPlayer && c.m.enemy == kAiNone)
                {
                    c.m.enemy = kAiPlayer;
                    voice(c, CommonSound::PitWormAlert);
                    if (!has(c, kFirstSighting))
                    {
                        play(c, kScream, true);
                        set(c, kFirstSighting, true);
                        return false;
                    }
                }
                if (blinkStep(c) == 0)
                {
                    blinkTo(c, 1);
                    c.me.lookMs = c.ai.now;
                }
            }
            painSound(c);
            return false;
        }

        /// (Never killed by a blow: health it has back.)
        inline bool killed(AiCtx &) { return true; }

        inline const AiKind &kind()
        {
            static const AiKind k = []
            {
                AiKind k;
                k.kind = static_cast<std::uint8_t>(ActorKind::PitWorm);
                k.health = skillOpfor(kSkillMedium).pitwormHealth;
                k.eye = fxFromInt(kEyeHeight);
                k.fov = fxDot(0.5);
                k.think = think;
                k.frame = frame;
                k.animEvent = animEvent;
                k.traceAttack = traceAttack;
                k.killed = killed;
                return k;
            }();
            return k;
        }

        /// info_pitworm_steam_lock used: the worm kept from its top level --
        /// and, up there, back down to the next, its health whole, with a
        /// flinch.
        inline void lockUse(LogicWorld &w, PlayerState &player, int)
        {
            if (w.actors == nullptr)
                return;
            ActorWorld &a = *w.actors;
            for (int i = 0; i < a.count; ++i)
            {
                if (!a.states[i].active || a.states[i].kind != static_cast<std::uint8_t>(ActorKind::PitWorm))
                    continue;
                AiMonster *m = aiOf(a, i);
                if (m == nullptr)
                    return;
                AiCtx c = aiCtx(w, player, i, *m, kind());
                if (!c.m.flag3)
                    start(c);
                if (level(c) == 3)
                {
                    c.me.health = static_cast<std::int16_t>(c.m.maxHealth);
                    set(c, kWasHit, true);
                    setLevel(c, 2);
                    c.m.time2 = c.ai.now + 1000 * aiRandomLong(c.a, 2, 4);
                    c.m.moveGoal[2] = levelHeight(c, 2);
                }
                set(c, kTopLocked, true);
                return; // (the first: the game's)
            }
        }
    } // namespace pitworm

    /// The family's tables and hooks set (or, gone, cleared).
    inline void familyRegister(bool on)
    {
        aiFamilyKind[static_cast<int>(ActorKind::PitWorm)] = on ? &pitworm::kind : nullptr;
        familyHooks.lockUse = on ? &pitworm::lockUse : nullptr;
    }
} // namespace hldata::opforboss
