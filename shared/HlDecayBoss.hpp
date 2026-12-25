#pragma once

// Decay's last mission: the alien flyer (monster_alienflyer: alienFlyer),
// which flies as an apache does (HlMilitary.hpp) and strikes with what is
// under it, and the focus emitter it goes for (item_focusemitter:
// ActorKind::FocusEmitter). In the soldiers' family, as the apache is.
//
// Included by HlMilitary.hpp.

#if HLDS_WITH(DECAY)

namespace hldata
{
    // The flyer. The apache's state (HlMilitary.hpp), but: how long its beams
    // are still on, and its strike: time2, time3 (ms; it has no gun to need
    // them); it has struck the emitter since its strike began: flag3.
    namespace flyer
    {
        inline constexpr int kStrikeMs = 2500;
        inline constexpr int kStrikeDamage = 150;
        inline constexpr int kFallMs = 2500;

        /// Its two beams (LogicKind::Beam, kBeamCarried) on or off.
        inline void beams(AiCtx &c, bool on)
        {
            if (c.a.records == nullptr || c.index >= c.a.recordCount)
                return;
            const auto name = static_cast<std::uint16_t>(c.a.records[c.index].item >> kActorSquadShift);
            if (name != 0)
                logicEnqueue(c.w, name, 0, on ? kUseOn : kUseOff, -1, 1);
        }

        /// At corner `corner` of its way: what is asked of it there.
        inline void arrived(AiCtx &c, int corner)
        {
            const PathCorner &at = c.w.corners[corner];
            if (at.fireTarget != 0)
                logicEnqueue(c.w, at.fireTarget, 0, kUseToggle, -1, 1);
            c.m.value2 -= fxFromInt(32);
            if (at.flags & kCornerLaser)
            {
                c.m.time2 = kStrikeMs;
                beams(c, true);
            }
            if (at.flags & kCornerAttack)
            {
                c.m.time3 = kStrikeMs;
                c.m.flag3 = false;
            }
        }

        /// Whether a box is in what it strikes: 64 across, from it to 320
        /// below.
        inline bool under(const AiCtx &c, const fx *mins, const fx *maxs)
        {
            for (int k = 0; k < 2; ++k)
            {
                if (maxs[k] < c.me.pos[k] - fxFromInt(32) || mins[k] > c.me.pos[k] + fxFromInt(32))
                    return false;
            }
            return maxs[2] >= c.me.pos[2] - fxFromInt(320) && mins[2] <= c.me.pos[2];
        }

        /// CheckAttack: whoever and whatever is under it, each think; the
        /// emitter once a strike.
        inline void strike(AiCtx &c)
        {
            constexpr std::uint32_t kHow = kDmgCrush | kDmgSlash;
            for (int i = 0; i < c.a.count; ++i)
            {
                const ActorState &other = c.a.states[i];
                if (i == c.index || !other.active || other.ai >= kAiDying || !canBeHurt(other.kind))
                    continue;
                const bool emitter = other.kind == static_cast<std::uint8_t>(ActorKind::FocusEmitter);
                if ((emitter && c.m.flag3) || other.kind == static_cast<std::uint8_t>(ActorKind::Player))
                    continue;
                fx mins[3], maxs[3];
                targetBox(other, mins, maxs);
                if (!under(c, mins, maxs))
                    continue;
                c.m.flag3 = c.m.flag3 || emitter;
                aiDamageTarget(c, static_cast<std::int16_t>(i), kStrikeDamage, kHow);
            }
            PlayerState *const players[2] = {c.ai.coop != nullptr ? c.ai.coop->players[0] : &c.player,
                                             c.ai.coop != nullptr ? c.ai.coop->players[1] : nullptr};
            for (PlayerState *player : players)
            {
                if (player == nullptr || player->health <= 0)
                    continue;
                const fx feet = player->ducked ? kCrouchedFeet : kStandingFeet;
                const fx mins[3] = {player->origin[0] - fxFromInt(16), player->origin[1] - fxFromInt(16), player->origin[2] - feet};
                const fx maxs[3] = {player->origin[0] + fxFromInt(16), player->origin[1] + fxFromInt(16), player->origin[2] + feet};
                if (under(c, mins, maxs))
                    playerHurt(*player, kStrikeDamage, c.me.pos, kHow);
            }
        }

        /// HuntThink: from corner to corner, faster and faster, facing as
        /// each says once it is near it.
        inline void hunt(AiCtx &c)
        {
            if (c.m.other < 0 && c.m.time1 == 0)
            {
                apache::goalAt(c, apache::firstCorner(c));
                c.m.time1 = 1; // (looked for, once)
            }
            AiTarget t;
            bool sees = false;
            fx to[3] = {0, 0, 0};
            if (c.player.health > 0 && !unseen(c.player) && aiTargetOf(c.w, c.player, kAiPlayer, t))
            {
                for (int k = 0; k < 3; ++k)
                    to[k] = t.center[k] - c.me.pos[k];
                sees = apache::unit(to) < fxFromInt(4092) && lineClear(*c.w.world, c.me.pos, t.center);
            }
            c.m.enemy = sees ? kAiPlayer : kAiNone;
            c.m.state = sees ? kStateCombat : kStateAlert;
            if (c.m.value2 < fxFromInt(800))
                c.m.value2 += fxFromInt(10);
            fx *const goal = apache::posDesired(c);
            if (c.m.other < 0)
            {
                for (int k = 0; k < 3; ++k)
                    goal[k] = c.me.pos[k];
            }
            else if (aiDist(c.me.pos, goal) < fxFromInt(128))
            {
                arrived(c, c.m.other);
                const std::uint16_t next = c.w.corners[c.m.other].next;
                if (next != kNoCorner && next < c.w.cornerCount)
                    apache::goalAt(c, next);
            }
            fx way[3] = {goal[0] - c.me.pos[0], goal[1] - c.me.pos[1], goal[2] - c.me.pos[2]};
            const bool near = apache::unit(way) <= fxFromInt(250);
            const bool chase = sees && apache::dot(to, way) > fxDot(0.25);
            for (int k = 0; k < 3; ++k)
                apache::vecDesired(c)[k] = near ? apache::vecGoal(c)[k] : chase ? to[k] : way[k];
            apache::flight(c);
            if (c.m.time2 > 0 && (c.m.time2 -= kAiThinkMs) <= 0)
                beams(c, false);
            if (c.m.time3 > 0)
            {
                c.m.time3 -= kAiThinkMs;
                strike(c);
            }
        }

        /// Killed: what the map has for it, at once; then down burning, for as
        /// long as it takes wherever it comes to rest, and gone.
        inline void killed(AiCtx &c)
        {
            c.m.time1 = c.ai.now + kFallMs;
            c.m.time3 = 0;
            beams(c, false);
            if (c.me.fires != 0)
                logicEnqueue(c.w, c.me.fires, 0, kUseToggle, -1, 1);
        }
        inline void falls(AiCtx &c, int ms, bool met)
        {
            if (met)
            {
                for (int k = 0; k < 3; ++k)
                    c.me.velocity[k] = 0;
            }
            c.m.time3 -= ms;
            if (c.m.time3 <= 0 && c.ai.now < c.m.time1)
            {
                c.m.time3 += 200;
                const fx spot[3] = {c.me.pos[0] + fxFromInt(aiRandomLong(c.a, -150, 150)),
                                    c.me.pos[1] + fxFromInt(aiRandomLong(c.a, -150, 150)),
                                    c.me.pos[2] + fxFromInt(aiRandomLong(c.a, -150, -50))};
                explodeAt(c.w, c.player, spot, aiRandomLong(c.a, 30, 59), true, false, false);
            }
            if (c.ai.now < c.m.time1)
                return;
            explodeAt(c.w, c.player, c.me.pos, 160, true, false, false);
            effectAdd(c.a, kEffectRing, c.me.pos, nullptr, 640, 400);
            if (c.w.heard != nullptr)
                c.w.heard->add(CommonSound::MortarHit, c.me.pos, 127, 3000);
            c.me.active = false;
            actorPlaceBox(c.a, c.index);
        }
    } // namespace flyer

    // The emitter: folded, unfolding, open (count1); broken: flag2.
    namespace emitter
    {
        inline constexpr int kHealth = 600;
        enum : int
        {
            kFolded = 0,
            kUnfolding,
            kOpen,
        };

        /// About it: `down`, `up`: how high from its foot.
        inline void spotBy(AiCtx &c, int down, int up, fx *spot)
        {
            spot[0] = c.me.pos[0] + fxFromInt(aiRandomLong(c.a, -150, 150));
            spot[1] = c.me.pos[1] + fxFromInt(aiRandomLong(c.a, -150, 150));
            spot[2] = c.me.pos[2] + fxFromInt(aiRandomLong(c.a, down, up));
        }

        inline void think(AiCtx &c)
        {
            fx spot[3];
            if (c.m.flag2)
            {
                // (Bursts as it comes down; then it smokes.)
                if (!c.me.finished)
                {
                    spotBy(c, -150, -50, spot);
                    explodeAt(c.w, c.player, spot, aiRandomLong(c.a, 30, 59), true, false, false);
                }
                else if ((c.m.time1 -= kAiThinkMs) <= 0)
                {
                    c.m.time1 = 400;
                    spotBy(c, 50, 150, spot);
                    smokeAt(c.w, spot, 50, 10, 0);
                }
                return;
            }
            if (c.me.switched != 0 && c.m.count1 == kFolded)
            {
                c.m.count1 = kUnfolding;
                actorPlay(c.a, c.me, nameHash("deploy"), true);
                return;
            }
            c.me.switched = 0;
            if (c.m.count1 == kFolded || (c.m.count1 == kUnfolding && !c.me.finished))
                return;
            const std::uint32_t clip =
                nameHash(c.me.health < kHealth / 2 ? "broken2" : c.me.health < kHealth * 3 / 4 ? "broken1" : "idle_open");
            const ModelView *model = actorModel(c.a, c.me);
            if (model != nullptr && c.me.clip != model->findClip(clip))
                actorPlay(c.a, c.me, clip, false);
            if (c.m.count1 != kUnfolding)
                return;
            c.m.count1 = kOpen;
            if (c.a.records != nullptr && c.index < c.a.recordCount)
                logicEnqueue(c.w, static_cast<std::uint16_t>(c.a.records[c.index].item >> kActorSquadShift), 0, kUseOn, -1, 1);
        }

        /// Anything hurts it, wherever it strikes; a blast twice.
        inline bool traceAttack(AiCtx &c, AiDamage &d)
        {
            if (c.m.flag2)
                return false;
            if (d.type & kDmgBlast)
                d.amount *= 2;
            d.group = kHitGeneric;
            return true;
        }

        inline bool killed(AiCtx &c)
        {
            c.me.ai = kAiDying;
            c.m.deadflag = 1;
            c.m.state = c.m.idealState = kStateDead;
            c.me.health = 0;
            c.m.flag2 = true;
            c.m.time1 = 0;
            actorPlay(c.a, c.me, nameHash("death"), true);
            if (c.me.fires != 0)
                logicEnqueue(c.w, c.me.fires, 0, kUseToggle, -1, 1);
            return true;
        }

        inline const AiKind &kind()
        {
            static const AiKind k = []
            {
                AiKind k;
                k.kind = static_cast<std::uint8_t>(ActorKind::FocusEmitter);
                k.health = kHealth;
                k.blood = kBloodNone;
                k.think = think;
                k.traceAttack = traceAttack;
                k.killed = killed;
                return k;
            }();
            return k;
        }
    } // namespace emitter
} // namespace hldata

#endif
