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
    // ------------------------------------------------------- what both share
    //
    // They think for themselves (no schedules), ten times a second, and play
    // their clips by hand.

    /// Degrees, as 65536 to the circle.
    constexpr int deg(int d) { return d * 65536 / 360; }

    inline bool loops(const AiCtx &c)
    {
        const ModelView *model = actorModel(c.a, c.me);
        return model != nullptr && c.me.clip >= 0 && (model->clips[c.me.clip].flags & kClipLoops) != 0;
    }
    /// Into `clip` from its start (ResetSequenceInfo) -- or, if that is what
    /// it plays already and it goes round, on with it.
    inline void playClip(AiCtx &c, int clip, bool again)
    {
        if (clip < 0 || (!again && clip == c.me.clip && loops(c)))
            return;
        c.me.clip = static_cast<std::int16_t>(clip);
        c.me.frame = 0;
        c.me.lastFrame = 0;
        c.me.frozen = false;
        c.me.finished = false;
        c.me.once = !loops(c);
    }
    /// DispatchAnimEvents' m_fSequenceFinished: within a think of the end
    /// of its clip (or at the end of one that does not go round).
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

    /// Whether it sees `to` from `eye` (FVisible: the world alone).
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
    inline CommonSound pick(AiCtx &c, CommonSound first, int count)
    {
        return static_cast<CommonSound>(static_cast<int>(first) + aiRandomLong(c.a, 0, count - 1));
    }
    /// What its blows sound (CHAN_WEAPON, ATTN_NORM), 95 to 105.
    inline void strike(AiCtx &c, CommonSound sound, const fx *at)
    {
        if (c.w.heard != nullptr)
            c.w.heard->add(sound, at, 127, kRadiusLarge, aiRandomLong(c.a, 95, 105));
    }
    /// Look(4096): the player, within 60 degrees of the way it faces, not
    /// too far, and seen from `eye`.
    inline bool looksAtPlayer(AiCtx &c, const fx *eye)
    {
        fx forward[3];
        aiForward(c.me.yaw, forward);
        const fx d[3] = {c.player.origin[0] - c.me.pos[0], c.player.origin[1] - c.me.pos[1], 0};
        const fx length = fxLength(d);
        const bool inCone =
            length > 0 && (static_cast<std::int64_t>(d[0]) * forward[0] + static_cast<std::int64_t>(d[1]) * forward[1]) >
                              static_cast<std::int64_t>(length) * fxDot(0.5);
        const fx far[3] = {d[0], d[1], c.player.origin[2] - c.me.pos[2]};
        return inCone && fxLengthBelow(far, fxFromInt(4096)) && seesPlayer(c, eye);
    }

    /// Which of its hit boxes, as it is posed now, the player is in -- or
    /// as far as `margin` from (their box about their middle, 32 across
    /// and 72 high): the highest group of those, or -1. Only within its own
    /// box (targetBox).
    inline int playerInHitbox(AiCtx &c, int margin)
    {
        fx lo[3], hi[3];
        targetBox(c.me, lo, hi);
        for (int k = 0; k < 3; ++k)
        {
            if (c.player.origin[k] < lo[k] || c.player.origin[k] > hi[k])
                return -1;
        }
        const ModelView *model = actorModel(c.a, c.me);
        if (model == nullptr || model->header->hitboxCount == 0 || c.me.clip < 0)
            return -1;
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
                const fx boxLo = (static_cast<fx>(box.mins[k]) << (kFxShift - kHitboxShift)) - fxFromInt(margin);
                const fx boxHi = (static_cast<fx>(box.maxs[k]) << (kFxShift - kHitboxShift)) + fxFromInt(margin);
                inside = local >= boxLo && local <= boxHi;
            }
            if (inside && box.group > group)
                group = box.group;
        }
        return group;
    }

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
        inline void play(AiCtx &c, int seq, bool again = false) { playClip(c, clipOf(c, seq), again); }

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
                if (looksAtPlayer(c, eye))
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
            // (As far as 24 from them, whichever way.)
            const int group = playerInHitbox(c, 24);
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

    // ------------------------------------------------------------ the gene worm
    //
    // monster_geneworm: the beast at Opposing Force's end, in a pool before
    // the player's platforms. Unseen until the map uses it, then it rises
    // (fading in), claws at the platforms -- the map's hit triggers
    // (trigger_geneworm_hit) are switched on and off by its clips' events --
    // and spits clouds of acid. Shots hurt it nowhere: each eye is blinded
    // by its own laser of the map's two (left_eye_laser, right_eye_laser),
    // and with both blind its middle opens for a while, and shots there
    // tear it. The fourth time that is torn it dies, and fifteen seconds on
    // it sends the player on (the map's GeneWormTeleport).
    namespace geneworm
    {
        /// geneworm.mdl's sequences, in its order.
        enum : int
        {
            kMelee1, kMelee2, kMelee3, kDattack1, kDattack2, kDattack3, kEyePain1, kEyePain2, kBigPain1, kBigPain2,
            kBigPain3, kBigPain4, kMad, kScream1, kScream2, kIdle, kIdlePain, kIdlePain2, kIdlePain3, kDeath, kEntry,
            kSeqCount
        };
        inline constexpr const char *kSeqNames[kSeqCount] = {
            "melee1",   "melee2",   "melee3", "dattack1", "dattack2", "dattack3",  "eyepain1",
            "eyepain2", "bigpain1", "bigpain2", "bigpain3", "bigpain4", "mad",      "scream1",
            "scream2",  "idle",     "idlepain", "idlepain2", "idlepain3", "death",  "entry"};
        // Its events: its claws' hit triggers on and off, left, right and
        // middle; the wall struck. (Its spit, the model's event 0, is not
        // kept: kSpitFrame.)
        inline constexpr int kEventSlashLeftOn = 3, kEventSlashLeftOff = 4, kEventSlashRightOn = 5,
                             kEventSlashRightOff = 6, kEventSlashCenterOn = 7, kEventSlashCenterOff = 8,
                             kEventHitWall = 9;
        /// The frame of its spitting clips at which it begins to spit.
        inline constexpr int kSpitFrame = 48;
        /// How long it spits, and how fast its clouds go (units a second).
        inline constexpr int kSpitMs = 2000, kCloudSpeed = 1000;
        /// How long a cloud may fly. (As many may be in flight as it spits,
        /// one a think: they have their own places, kCloudShots.)
        inline constexpr int kCloudMs = 5600;
        /// The times its middle must be torn.
        inline constexpr int kMostHits = 4;
        /// Its portal (kShotGeneWormPortal): flies two seconds, at 300 to
        /// 350 units a second the way the worm faces; stops and opens, two
        /// seconds of it tearing apart all within 128 and throwing lightning
        /// about; then a shock trooper is let through, and it closes, gone
        /// in a little under four. Its `sprite`: kPortalOpen once it has
        /// stopped, kPortalDone once the trooper is through, and the bolts
        /// thrown so far from kPortalBoltShift (eight at the most).
        inline constexpr int kPortalFlyMs = 2000, kPortalOpenMs = 2000, kPortalCloseMs = 3800;
        inline constexpr int kPortalMs = kPortalFlyMs + kPortalOpenMs + kPortalCloseMs;
        inline constexpr std::uint16_t kPortalOpen = 1, kPortalDone = 2;
        inline constexpr int kPortalBoltShift = 2, kPortalMostBolts = 8;
        /// The places for the shock troopers it lets through, after it in
        /// the map's actors (the converter's): asleep until then.
        inline constexpr int kTroopers = 4;
        /// Its voice, heard almost anywhere (ATTN 0.1).
        inline constexpr int kVoiceRadius = 10000;
        /// Its model's attachments: mouth, middle (the orifice).
        inline constexpr int kMouth = 0, kOrifice = 1;

        // Its own fields. ActorState: wantYaw its head's turn (actorControls
        // draws it), cloak 255 less its renderamt; mood kGlowOn while its
        // middle glows, foeAt where.
        // AiMonster: count1 the bits below; value2 where its head would turn
        // to; vec1 where its enemy was last seen (plus 24 up); time1 until
        // it may strike again, time2 until it may spit again, time3 until
        // its middle closes; waitFinished until it may hurt by touch again;
        // hungryTime when it began dying; lastEnemySightTime when it last saw
        // its enemy; moveWaitFinished until it may go mad by itself again;
        // moveBlockedMs when it began to spit; flag3 that it has started.
        inline constexpr int kActivated = 1 << 0;
        inline constexpr int kEntered = 1 << 1;
        inline constexpr int kRightEyeHit = 1 << 2;
        inline constexpr int kLeftEyeHit = 1 << 3;
        inline constexpr int kGetMad = 1 << 4;
        inline constexpr int kOrificeHit = 1 << 5;
        inline constexpr int kSpawningTrooper = 1 << 6;
        inline constexpr int kSpitting = 1 << 7;
        inline constexpr int kSpitDue = 1 << 8;   ///< spitting clip begun: spits at kSpitFrame
        inline constexpr int kTeleported = 1 << 9; ///< dead, and the player sent on
        inline constexpr int kWasHitShift = 10;    ///< m_iWasHit: 1 hurt, 2 killed; two bits
        inline constexpr int kHitTimesShift = 12;  ///< m_iHitTimes, three bits
        /// ActorState::mood: its middle glows (drawn by ModelDraw).
        inline constexpr std::uint8_t kGlowOn = 1;

        inline bool has(const AiCtx &c, int bit) { return (c.m.count1 & bit) != 0; }
        inline void set(AiCtx &c, int bit, bool on) { c.m.count1 = on ? c.m.count1 | bit : c.m.count1 & ~bit; }
        inline int wasHit(const AiCtx &c) { return (c.m.count1 >> kWasHitShift) & 3; }
        inline void setWasHit(AiCtx &c, int n) { c.m.count1 = (c.m.count1 & ~(3 << kWasHitShift)) | (n << kWasHitShift); }
        inline int hitTimes(const AiCtx &c) { return (c.m.count1 >> kHitTimesShift) & 7; }
        inline void setHitTimes(AiCtx &c, int n)
        {
            c.m.count1 = (c.m.count1 & ~(7 << kHitTimesShift)) | (n << kHitTimesShift);
        }

        inline int clipOf(const AiCtx &c, int seq)
        {
            const ModelView *model = actorModel(c.a, c.me);
            return model != nullptr && seq >= 0 && seq < kSeqCount ? model->findClip(nameHash(kSeqNames[seq])) : -1;
        }
        inline bool playing(const AiCtx &c, int seq) { return c.me.clip >= 0 && clipOf(c, seq) == c.me.clip; }
        inline void play(AiCtx &c, int seq, bool again = false) { playClip(c, clipOf(c, seq), again); }

        /// Where its mouth and its middle are, as it is posed now (one pose
        /// for both); without them, about where they are.
        inline void mouthAndOrifice(AiCtx &c, fx *mouth, fx *orifice)
        {
            static constexpr int kWhich[2] = {kMouth, kOrifice};
            fx at[2][3];
            if (!actorAttachments(c.a, c.me, kWhich, 2, at))
            {
                for (int k = 0; k < 3; ++k)
                    at[0][k] = at[1][k] = c.me.pos[k];
                at[0][2] += fxFromInt(300);
            }
            for (int k = 0; k < 3; ++k)
            {
                mouth[k] = at[0][k];
                orifice[k] = at[1][k];
            }
        }

        /// Its idle cry (CHAN_BODY, ATTN 0.1), 95 to 105.
        inline void idleSound(AiCtx &c)
        {
            const CommonSound sound = pick(c, CommonSound::GeneWormIdle1, 4);
            if (c.w.heard != nullptr && static_cast<std::uint16_t>(sound) < c.w.heard->commons)
                c.w.heard->add(sound, c.me.pos, 127, kVoiceRadius, aiRandomLong(c.a, 95, 105));
        }

        /// The name the map calls something by (0: none such).
        inline std::uint16_t nameOf(const LogicWorld &w, const char *text)
        {
            const std::uint32_t hash = nameHash(text);
            for (int n = 1; w.nameHashes != nullptr && n < w.nameCount; ++n)
            {
                if (w.nameHashes[n] == hash)
                    return static_cast<std::uint16_t>(n);
            }
            return 0;
        }

        /// Its claw's hit triggers and what goes with them, by name
        /// (FireHurtTargets): on, all of them but a hit trigger that is on
        /// already; off, only the hit triggers that are on -- what else has
        /// the name (a relay, a shake) goes off once a blow.
        inline void fireHurt(AiCtx &c, const char *text, bool on)
        {
            const std::uint16_t name = nameOf(c.w, text);
            if (name == 0)
                return;
            for (int r = logicFirstNamed(c.w, name); r >= 0; r = logicNextNamed(c.w, r))
            {
                const LogicRecord &record = c.w.records[r];
                const LogicState &state = c.w.states[r];
                if (state.dead)
                    continue;
                const bool hit = record.kind == static_cast<std::uint8_t>(LogicKind::TriggerHurt);
                // (A hurt place's `running` is "off".)
                if (on ? (hit && !state.running) : (!hit || state.running))
                    continue;
                logicUse(c.w, c.player, r, -1, on ? kUseOn : kUseOff, 1);
            }
        }

        /// The head turned to where its enemy was last seen (TrackHead):
        /// its controller's reach, 10 degrees either way.
        inline void trackHead(AiCtx &c, const fx *mouth)
        {
            c.m.value2 = clampTo(yawTo(c, mouth, c.m.vec1), -deg(10), deg(10));
        }

        /// ClawAttack: its spit, if it may yet; else a swipe at the platform
        /// its enemy is on -- left, right or ahead, by which way they are --
        /// if they are near enough. False if neither will do.
        inline bool clawAttack(AiCtx &c, const fx *mouth)
        {
            if (c.m.enemy != kAiPlayer || c.m.time1 > c.ai.now)
                return false;
            for (int k = 0; k < 3; ++k)
                c.m.vec1[k] = c.player.origin[k];
            if (!sees(c, mouth, c.m.vec1))
                return false;
            const int yaw = yawTo(c, c.me.pos, c.m.vec1);
            if (c.ai.now > c.m.time2)
            {
                play(c, yaw >= deg(10) ? kDattack2 : (yaw > -deg(10) ? kDattack1 : kDattack3), true);
                set(c, kSpitDue, true);
                c.m.time2 = c.ai.now + aiRandomMs(c.a, 10000, 15000);
                c.m.time1 = c.ai.now + aiRandomMs(c.a, 3000, 5000);
                return true;
            }
            if (!flatWithin(c.me.pos, c.player.origin, 1280))
                return false;
            const int seq = c.m.vec1[2] <= c.me.pos[2] ? kMelee3
                            : yaw >= deg(10)          ? kMelee1
                            : yaw > -deg(2)           ? kMelee3
                                                      : kMelee2;
            play(c, seq, true);
            c.m.time1 = c.ai.now + aiRandomMs(c.a, 3000, 5000);
            return true;
        }

        /// NextActivity: done with what it played, what next.
        inline void nextActivity(AiCtx &c, const fx *mouth)
        {
            if (c.m.enemy == kAiPlayer && c.player.health <= 0)
                c.m.enemy = kAiNone;
            if (c.ai.now > c.m.lastEnemySightTime + 15000 && c.m.enemy == kAiPlayer &&
                !flatWithin(c.me.pos, c.player.origin, 700))
                c.m.enemy = kAiNone;
            if (c.m.enemy == kAiNone && looksAtPlayer(c, mouth))
                c.m.enemy = kAiPlayer;
            if (has(c, kGetMad))
            {
                play(c, kMad, true);
                set(c, kGetMad, false);
                return;
            }
            if (has(c, kRightEyeHit) && has(c, kLeftEyeHit))
            {
                // Both eyes out: its middle open, in pain, until that is torn
                // or the time is up; then it throws out a soldier (its
                // event 2), and sees again.
                if (c.ai.now <= c.m.time3 && !has(c, kOrificeHit))
                {
                    play(c, kBigPain2);
                    return;
                }
                c.m.time3 = c.ai.now;
                if (!has(c, kSpawningTrooper))
                {
                    play(c, kBigPain4, true);
                    set(c, kSpawningTrooper, true);
                    return;
                }
                set(c, kRightEyeHit | kLeftEyeHit | kOrificeHit | kSpawningTrooper, false);
                c.me.skin = 0;
            }
            if (c.m.enemy == kAiPlayer)
            {
                if (clawAttack(c, mouth))
                    return;
                if (hitTimes(c) > 1 && c.ai.now > c.m.moveWaitFinished &&
                    aiRandomLong(c.a, 0, kMostHits - hitTimes(c)) == 0 && seesPlayer(c, mouth))
                {
                    play(c, kMad, true);
                    c.m.moveWaitFinished = c.ai.now + 15000;
                    return;
                }
            }
            // (Torn three times, it plays on what it played.)
            const int times = hitTimes(c);
            if (times < 3)
                play(c, times == 0 ? kIdlePain : (times == 1 ? kIdlePain2 : kIdlePain3));
            else
                playClip(c, c.me.clip, false);
            idleSound(c);
        }

        /// One cloud of its spit, from its mouth at its enemy's eye.
        inline void spit(AiCtx &c, const fx *mouth)
        {
            fx at[3];
            playerEye(c, at);
            fx d[3] = {at[0] - mouth[0], at[1] - mouth[1], at[2] - mouth[2]};
            const fx length = fxLength(d);
            if (length <= 0)
                return;
            fx velocity[3];
            for (int k = 0; k < 3; ++k)
                velocity[k] = static_cast<fx>((static_cast<std::int64_t>(d[k]) * kCloudSpeed << kFxShift) / length);
            // (A hundredth of a unit up or down, at its speed: the game's.)
            velocity[2] += aiRandomFloat(c.a, -fxFromInt(10), fxFromInt(10));
            projectileAdd(c.a, kShotGeneWormSpit, mouth, velocity, kCloudMs);
        }

        /// Spawn and StartupThink: at its full health, unseen, held at the
        /// start of its rising until the map uses it.
        inline void start(AiCtx &c)
        {
            c.m.flag3 = true;
            c.me.health = static_cast<std::int16_t>(skillOpfor(skillLevelOf(c.w)).genewormHealth);
            c.m.maxHealth = c.me.health;
            c.m.count1 = 0;
            c.m.enemy = kAiNone;
            c.m.deadflag = 0;
            c.m.value2 = 0;
            c.me.wantYaw = 0;
            c.me.skin = 0;
            c.me.mood = 0;
            c.m.time1 = c.m.time2 = c.ai.now;
            c.m.time3 = c.m.waitFinished = c.m.moveWaitFinished = 0;
            play(c, kEntry, true);
            c.me.frozen = true;
            c.me.light = static_cast<std::uint8_t>(c.me.light | kActorLightUnseen);
        }

        /// CommandUse: toggled, it comes -- seen, rising from nothing.
        inline void activate(AiCtx &c)
        {
            set(c, kActivated, true);
            c.me.light = static_cast<std::uint8_t>(c.me.light & ~kActorLightUnseen);
            c.me.cloak.value = 255;
            play(c, kEntry, true);
        }

        inline void endPortals(AiCtx &c);

        /// DyingThink: its death played, fading; the map told; fifteen
        /// seconds on, the player sent on; at its end, gone.
        inline void dyingThink(AiCtx &c)
        {
            if (c.m.deadflag == 0)
            {
                c.m.deadflag = 1;
                play(c, kDeath, true);
                c.me.cloak.value = 0;
                c.m.hungryTime = c.ai.now;
                c.me.mood = 0;
                set(c, kSpitting | kSpitDue, false);
                logicFire(c.w, c.player, nameOf(c.w, "GeneWormDead"), -1, kUseToggle, 0);
                endPortals(c);
                return;
            }
            if (!has(c, kTeleported) && c.ai.now - c.m.hungryTime >= 15000)
            {
                // Through the map's teleport by that name, as if touched,
                // and what it names fired.
                set(c, kTeleported, true);
                const std::uint16_t name = nameOf(c.w, "GeneWormTeleport");
                for (int r = logicFirstNamed(c.w, name); name != 0 && r >= 0; r = logicNextNamed(c.w, r))
                {
                    const LogicRecord &record = c.w.records[r];
                    if (record.kind != static_cast<std::uint8_t>(LogicKind::TriggerTeleport))
                        continue;
                    for (int k = 0; k < 3; ++k)
                    {
                        c.player.origin[k] = record.move[k];
                        c.player.velocity[k] = 0;
                    }
                    c.player.onGround = false;
                    c.player.groundMover = -1;
                    c.w.faceSet = true;
                    c.w.faceYaw = static_cast<std::uint16_t>(record.extra[0]);
                }
                logicFire(c.w, c.player, name, -1, kUseOn, 0);
            }
            if (c.me.cloak.value < 255)
                ++c.me.cloak.value;
            if (seqFinished(c))
            {
                c.m.deadflag = 2;
                c.me.active = false;
                for (Projectile &shot : c.a.shots)
                {
                    if (shot.kind == kShotGeneWormSpit)
                        shot.active = false;
                }
            }
        }

        /// LaunchSpawn: its middle's glow thrown out the way it faces, with
        /// a crack heard almost anywhere.
        inline void launchPortal(AiCtx &c)
        {
            fx mouth[3], orifice[3];
            mouthAndOrifice(c, mouth, orifice);
            fx sine, cosine;
            fxSinCos(c.me.yaw, sine, cosine);
            const int speed = aiRandomLong(c.a, 300, 350);
            const fx velocity[3] = {cosine * speed, sine * speed, 0};
            if (Projectile *portal = projectileAdd(c.a, kShotGeneWormPortal, orifice, velocity, kPortalMs))
                portal->sprite = 0;
            if (c.w.heard != nullptr)
                c.w.heard->add(CommonSound::BeamStart, orifice, 127, kVoiceRadius, aiRandomLong(c.a, 95, 105));
        }

        /// One of an open portal's bolts (CreateWarpBeams), off to one side
        /// (`side` 1 its right, -1 its left): the nearest of three tries at
        /// something within 512, for a second -- none, if none is so near.
        inline void portalBolt(AiCtx &c, const Projectile &portal, int side)
        {
            fx sine, cosine;
            fxSinCos(c.me.yaw, sine, cosine);
            const fx right[2] = {sine, -cosine};
            fx from[3];
            from[0] = portal.pos[0] + right[0] * 16 * side + cosine * 32;
            from[1] = portal.pos[1] + right[1] * 16 * side + sine * 32;
            from[2] = portal.pos[2] + fxFromInt(36);
            std::int32_t best = kFractionOne;
            fx bestTo[3] = {0, 0, 0};
            for (int n = 0; n < 3; ++n)
            {
                const fx across = aiRandomFloat(c.a, 0, kFxOne) * side;
                const fx up = aiRandomFloat(c.a, -kFxOne, kFxOne);
                const fx to[3] = {from[0] + fxMul(right[0], across) * 512, from[1] + fxMul(right[1], across) * 512,
                                  from[2] + up * 512};
                const Shot shot = traceShot(*c.w.world, from, to);
                if (shot.fraction >= best)
                    continue;
                best = shot.fraction;
                for (int k = 0; k < 3; ++k)
                    bestTo[k] = from[k] + static_cast<fx>((static_cast<std::int64_t>(to[k] - from[k]) * best) >>
                                                          kFractionShift);
            }
            if (best >= kFractionOne)
                return;
            // (The game's lightning, yellow.)
            Effect &bolt = effectAdd(c.a, kEffectBeam, portal.pos, bestTo, 4, 1000);
            bolt.colour = 31 | 31 << 5;
        }

        /// A shock trooper let through where a portal stands: into one of
        /// the places kept for them that is asleep or dead, on the floor
        /// under it, facing as the worm does.
        inline void portalTrooper(AiCtx &c, const fx *at)
        {
            for (int n = 1; n <= kTroopers && c.index + n < c.a.count; ++n)
            {
                const int i = c.index + n;
                if (c.a.records == nullptr || i >= c.a.recordCount)
                    break;
                const ActorRecord &record = c.a.records[i];
                if (record.kind != static_cast<std::uint8_t>(ActorKind::ShockTrooper))
                    break;
                const ActorState &there = c.a.states[i];
                if (there.active && there.ai != kAiDead)
                    continue;
                actorSetup(c.a, i, record, *c.w.world);
                ActorState &trooper = c.a.states[i];
                trooper.flags &= static_cast<std::uint8_t>(~kActorDormant);
                for (int k = 0; k < 3; ++k)
                    trooper.pos[k] = at[k];
                trooper.yaw = c.me.yaw;
                actorToFloor(*c.w.world, trooper, fxFromInt(64), fxFromInt(1024));
                aiForget(c.a, i);
                actorPlaceBox(c.a, i);
                return;
            }
        }

        /// Its portals, a think on (GeneWormSpawnThink): stopped when their
        /// flight is done, with a hum; while open, what is near torn apart
        /// and bolts thrown, two a think; a second before they would have
        /// done, a trooper let through, and they close.
        inline void portalsThink(AiCtx &c)
        {
            for (Projectile &portal : c.a.shots)
            {
                if (!portal.active || portal.kind != kShotGeneWormPortal || (portal.sprite & kPortalDone))
                    continue;
                const int age = kPortalMs - portal.leftMs;
                if (!(portal.sprite & kPortalOpen))
                {
                    if (age < kPortalFlyMs)
                        continue;
                    portal.sprite |= kPortalOpen;
                    for (int k = 0; k < 3; ++k)
                        portal.velocity[k] = 0;
                    if (c.w.heard != nullptr)
                        c.w.heard->add(CommonSound::VoltigoreCharge, portal.pos, 127, kRadiusLarge);
                }
                else if (age >= kPortalFlyMs + kPortalOpenMs)
                {
                    portal.sprite |= kPortalDone;
                    portalTrooper(c, portal.pos);
                }
                else
                {
                    radiusDamage(c.w, c.player, portal.pos, 1000, 128, c.index, kDmgAlwaysGib | kDmgShock,
                                 static_cast<std::int16_t>(c.index));
                    for (int side = 1; side >= -1; side -= 2)
                    {
                        const int bolts = portal.sprite >> kPortalBoltShift;
                        if (bolts >= kPortalMostBolts)
                            break;
                        portalBolt(c, portal, side);
                        portal.sprite = static_cast<std::uint16_t>((portal.sprite & ((1 << kPortalBoltShift) - 1)) |
                                                                   ((bolts + 1) << kPortalBoltShift));
                    }
                }
            }
        }

        /// Its death: its portals gone, and the troopers and roaches about
        /// fading away, alive or dead (SUB_FadeOut).
        inline void endPortals(AiCtx &c)
        {
            for (Projectile &shot : c.a.shots)
            {
                if (shot.kind == kShotGeneWormPortal)
                    shot.active = false;
            }
            for (int i = 0; i < c.a.count; ++i)
            {
                ActorState &actor = c.a.states[i];
                if (!actor.active || (actor.kind != static_cast<std::uint8_t>(ActorKind::ShockTrooper) &&
                                      actor.kind != static_cast<std::uint8_t>(ActorKind::ShockRoach)))
                    continue;
                if (actor.ai != kAiDead)
                {
                    actor.ai = kAiDead;
                    if (AiMonster *m = aiOf(c.a, i))
                        m->deadflag = 2;
                }
                corpseFadeStart(actor);
            }
        }

        /// HitTouch: the player in one of its hit boxes, at most every half
        /// second -- an arm 10, 15 or 20, the rest of it the whole of their
        /// health; thrown up, their view rolled.
        inline void touchTest(AiCtx &c)
        {
            if (c.ai.now < c.m.waitFinished || c.player.health <= 0)
                return;
            const int group = playerInHitbox(c, 8);
            if (group < 0)
                return;
            const int damage = group == 1 ? 10 : (group == 2 ? 15 : (group == 3 ? 20 : c.player.health));
            aiDamageTarget(c, kAiPlayer, damage, kDmgCrush | kDmgSlash);
            c.ai.punch[2] = fxFromInt(15);
            const fx up[3] = {0, 0, fxFromInt(200)};
            detail::aiShove(c, kAiPlayer, up);
            c.m.waitFinished = c.ai.now + 500;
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
            // Toggled by name, it comes (only the first time).
            if (c.me.switched != 0)
            {
                const int use = c.me.switched - 1;
                c.me.switched = 0;
                if (use == kUseToggle && !has(c, kActivated))
                    activate(c);
            }
            if (!has(c, kActivated))
                return;
            portalsThink(c);
            // Fading in, 3 of 255 a think.
            if (c.me.cloak.value != 0)
                c.me.cloak.value = static_cast<std::uint8_t>(c.me.cloak.value > 7 ? c.me.cloak.value - 3 : 0);
            if (wasHit(c) == 2)
            {
                dyingThink(c);
                return;
            }
            fx mouth[3], orifice[3];
            mouthAndOrifice(c, mouth, orifice);
            if (wasHit(c) == 1)
            {
                // Its pain: an eye, or its middle opened -- or torn.
                set(c, kSpitting | kSpitDue, false);
                if (!has(c, kRightEyeHit))
                    play(c, kEyePain1, true);
                else if (!has(c, kLeftEyeHit))
                    play(c, kEyePain2, true);
                else if (has(c, kOrificeHit))
                    play(c, kBigPain3, true);
                else
                {
                    play(c, kBigPain1, true);
                    c.me.mood = kGlowOn;
                }
                setWasHit(c, 0);
            }
            else if (seqFinished(c))
            {
                set(c, kEntered, true);
                nextActivity(c, mouth);
            }
            // Its spit, from its clip's frame on, for two seconds.
            if (has(c, kSpitDue) && (playing(c, kDattack1) || playing(c, kDattack2) || playing(c, kDattack3)) &&
                c.me.frame >= kSpitFrame << 8)
            {
                set(c, kSpitDue, false);
                set(c, kSpitting, true);
                c.m.moveBlockedMs = c.ai.now;
            }
            // (Its middle's glow kept where its middle is.)
            for (int k = 0; c.me.mood == kGlowOn && k < 3; ++k)
                c.me.foeAt[k] = orifice[k];
            if (c.m.enemy == kAiPlayer)
            {
                if (seesPlayer(c, mouth))
                {
                    c.m.lastEnemySightTime = c.ai.now;
                    for (int k = 0; k < 3; ++k)
                        c.m.vec1[k] = c.player.origin[k];
                    c.m.vec1[2] += fxFromInt(24);
                }
                trackHead(c, mouth);
            }
            else
            {
                c.m.value2 = 0;
            }
            if (has(c, kSpitting))
            {
                if (c.ai.now - c.m.moveBlockedMs <= kSpitMs)
                {
                    if (c.m.enemy == kAiPlayer)
                        spit(c, mouth);
                }
                else
                {
                    set(c, kSpitting, false);
                }
            }
            touchTest(c);
        }

        /// Each frame: its head turned towards where it would be, and its
        /// clouds moved -- growing, fading, gone at what they meet: whoever
        /// may be hurt, hurt by them, or the world.
        inline void frame(AiCtx &c, int ms)
        {
            if (!c.me.active || !c.m.flag3)
                return;
            const int turn = deg(60) * ms / 1000;
            const int want = static_cast<int>(c.m.value2);
            c.me.wantYaw = want > c.me.wantYaw ? (want - c.me.wantYaw > turn ? c.me.wantYaw + turn : want)
                                               : (c.me.wantYaw - want > turn ? c.me.wantYaw - turn : want);
            const int damage = skillOpfor(skillLevelOf(c.w)).genewormDmgSpit;
            const fx tall = c.player.ducked ? kCrouchedFeet : kStandingFeet;
            const fx lo[3] = {c.player.origin[0] - fxFromInt(16), c.player.origin[1] - fxFromInt(16),
                              c.player.origin[2] - tall};
            const fx hi[3] = {c.player.origin[0] + fxFromInt(16), c.player.origin[1] + fxFromInt(16),
                              c.player.origin[2] + tall};
            for (Projectile &shot : c.a.shots)
            {
                if (shot.active && shot.kind == kShotGeneWormPortal)
                {
                    // A portal: on until it stops -- or meets the world,
                    // where it stays.
                    shot.leftMs -= ms;
                    if (shot.leftMs <= 0)
                    {
                        shot.active = false;
                        continue;
                    }
                    fx to[3];
                    for (int k = 0; k < 3; ++k)
                        to[k] = shot.pos[k] + fxTimesMs(shot.velocity[k], ms);
                    if (lineClear(*c.w.world, shot.pos, to))
                    {
                        for (int k = 0; k < 3; ++k)
                            shot.pos[k] = to[k];
                    }
                    continue;
                }
                if (!shot.active || shot.kind != kShotGeneWormSpit)
                    continue;
                shot.leftMs -= ms;
                if (shot.leftMs <= 0)
                {
                    shot.active = false;
                    continue;
                }
                fx to[3];
                for (int k = 0; k < 3; ++k)
                    to[k] = shot.pos[k] + fxTimesMs(shot.velocity[k], ms);
                // (Gone at the first thing it touches -- the world, or
                // whatever may be hurt, the player or a monster, but not the
                // worm: GeneWormCloudTouch.)
                const Shot line = traceShot(*c.w.world, shot.pos, to);
                std::int64_t reach = line.fraction, enter;
                int struck = -1;
                for (int i = 0; i < c.a.count; ++i)
                {
                    const ActorState &actor = c.a.states[i];
                    if (i == c.index || !actor.active || !canBeHurt(actor.kind) || actor.ai >= kAiDying)
                        continue;
                    fx mins[3], maxs[3];
                    targetBox(actor, mins, maxs);
                    if (lineEntersBox(shot.pos, to, mins, maxs, enter) && enter < reach)
                    {
                        reach = enter;
                        struck = i;
                    }
                }
                if (c.player.health > 0 && lineEntersBox(shot.pos, to, lo, hi, enter) && enter < reach)
                    struck = kAiPlayer;
                if (struck != -1)
                {
                    aiDamageTarget(c, static_cast<std::int16_t>(struck), damage, kDmgAcid);
                    shot.active = false;
                    continue;
                }
                if (line.fraction < kFractionOne)
                {
                    shot.active = false;
                    continue;
                }
                for (int k = 0; k < 3; ++k)
                    shot.pos[k] = to[k];
            }
        }

        inline void animEvent(AiCtx &c, int event)
        {
            switch (event)
            {
            case kEventSlashLeftOn:    fireHurt(c, "GeneWormLeftSlash", true); break;
            case kEventSlashLeftOff:   fireHurt(c, "GeneWormLeftSlash", false); break;
            case kEventSlashRightOn:   fireHurt(c, "GeneWormRightSlash", true); break;
            case kEventSlashRightOff:  fireHurt(c, "GeneWormRightSlash", false); break;
            case kEventSlashCenterOn:  fireHurt(c, "GeneWormCenterSlash", true); break;
            case kEventSlashCenterOff: fireHurt(c, "GeneWormCenterSlash", false); break;
            case kEventHitWall:
            {
                logicFire(c.w, c.player, nameOf(c.w, "GeneWormWallHit"), -1, kUseToggle, 0);
                const fx d[3] = {c.player.origin[0] - c.me.pos[0], c.player.origin[1] - c.me.pos[1],
                                 c.player.origin[2] - c.me.pos[2]};
                if (fxLengthBelow(d, fxFromInt(2048)))
                    shakeStart(c.w, fxFromInt(24), 5000);
                break;
            }
            default:
                // (2: its middle's glow thrown out, the portal a soldier
                // comes through.)
                if (event == 2 && c.me.mood == kGlowOn)
                {
                    c.me.mood = 0;
                    launchPortal(c);
                }
                break;
            }
        }

        /// TraceAttack: a blast takes from its health but never all of it
        /// (TakeDamage); what is aimed hurts only where it is weak. Its
        /// eyes are each put out by their own laser of the map's (once it
        /// has risen, and not while it is in pain from both, or about to go
        /// mad); its middle, while open, by anything -- torn when its health
        /// is gone, which it then has whole again.
        inline bool traceAttack(AiCtx &c, AiDamage &d)
        {
            if (c.m.deadflag != 0 || !has(c, kActivated))
                return false;
            if (d.type & kDmgBlast)
            {
                c.me.health = static_cast<std::int16_t>(d.amount >= c.me.health ? 1 : c.me.health - d.amount);
                return false;
            }
            const int group = d.group;
            const bool laser = d.laser != 0;
            if (group == 6)
            {
                if (c.m.time3 > c.ai.now && !has(c, kOrificeHit))
                {
                    c.me.health = static_cast<std::int16_t>(c.me.health - d.amount);
                    if (c.me.health <= 0)
                    {
                        set(c, kOrificeHit, true);
                        effectAdd(c.a, kEffectBlood, c.me.foeAt, nullptr, 1, 250);
                        setHitTimes(c, hitTimes(c) + 1);
                        setWasHit(c, hitTimes(c) >= kMostHits ? 2 : 1);
                        c.me.health = static_cast<std::int16_t>(c.m.maxHealth);
                    }
                }
                return false;
            }
            // (Anything else that is aimed does nothing: it glances off.)
            const bool eye = group == 4 || group == 5;
            if (!eye || !laser || !has(c, kEntered) || (has(c, kLeftEyeHit) && has(c, kRightEyeHit)) || has(c, kGetMad))
                return false;
            // Its left eye (group 4) by the left laser, its right (5) by the
            // right: put out, it goes mad -- or, the other out already, its
            // middle opens for twenty seconds.
            const bool left = group == 4;
            const int bit = left ? kLeftEyeHit : kRightEyeHit, other = left ? kRightEyeHit : kLeftEyeHit;
            if (has(c, bit) || d.laser != nameOf(c.w, left ? "left_eye_laser" : "right_eye_laser"))
                return false;
            set(c, bit, true);
            if (has(c, other))
            {
                c.me.skin = 3;
                c.m.time3 = c.ai.now + 20000;
            }
            else
            {
                c.me.skin = left ? 1 : 2;
                set(c, kGetMad, true);
            }
            setWasHit(c, 1);
            return false;
        }

        /// (Never killed by a blow.)
        inline bool killed(AiCtx &) { return true; }

        inline const AiKind &kind()
        {
            static const AiKind k = []
            {
                AiKind k;
                k.kind = static_cast<std::uint8_t>(ActorKind::GeneWorm);
                k.health = skillOpfor(kSkillMedium).genewormHealth;
                k.eye = fxFromInt(300);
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
    } // namespace geneworm

    /// The family's tables and hooks set (or, gone, cleared).
    inline void familyRegister(bool on)
    {
        aiFamilyKind[static_cast<int>(ActorKind::PitWorm)] = on ? &pitworm::kind : nullptr;
        aiFamilyKind[static_cast<int>(ActorKind::GeneWorm)] = on ? &geneworm::kind : nullptr;
        familyHooks.lockUse = on ? &pitworm::lockUse : nullptr;
    }
} // namespace hldata::opforboss
