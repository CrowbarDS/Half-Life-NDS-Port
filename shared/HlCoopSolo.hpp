#pragma once

// A mission of Decay's played by one: both women are on this console. One is
// the player; the other stays where she was left, until the player changes
// over to her.
//
// It is a mission as two consoles play it (HlCoopGame.hpp), whose host has
// nobody to tell: the woman left is the host's other player
// (CoopGame::partner), kept from frame to frame instead of made from what a
// console says of her. What her own console would do for her is done here:
// she falls, rides what she stands on, and is hurt, pushed and sent off by
// the places she is in. She never walks, but defends herself: whoever is after
// either of them, and in her sight, she fires at with what she has. The map's
// own tick is run once, for the player.
//
// Std-only, no heap: the host tests play it (test_solo).

#include "HlGameBuild.hpp"
#if HLDS_WITH(DECAY)

#include <utility>

#include "HlCoopGame.hpp"
#include "HlView.hpp"

#ifndef HLDS_CHILD // (a console sent the game is always the second of two)
namespace hldata
{
    namespace detail
    {
        /// She has what the map gives whoever comes in as her, and stands
        /// where it has her begin.
        inline void soloSpawn(NetMatch &match, CoopGame &coop, CoopSolo &solo, LogicWorld &w)
        {
            PlayerState &her = coop.partner;
            her = PlayerState();
            solo.arsenal = Arsenal();
            solo.weapon = WeaponState();
            solo.foe = -1;
            her.arsenal = &solo.arsenal;
            const int seat = match.seat(1);
            if (match.spawnCount > 0)
                netPutAt(match, her, seat < match.spawnCount ? seat : 0);
            coop.yaw = fxAtan2Turns(her.facingXY[1], her.facingXY[0]);
            coop.pitch = 0;
            netEquip(w, her, match.profiles[1].team);
            solo.lampOn = false;
            solo.lampCharge = 100000;
            solo.deadMs = 0;
        }

        /// Where the brushes are now, for her to be carried from. (Kept where
        /// a host with a second console keeps what it last told: here there
        /// is nobody to tell.)
        inline void soloBrushes(CoopGame &coop, LogicWorld &w)
        {
            for (std::uint32_t &bits : w.coop.value.placed)
                bits = 0;
            for (int b = 0; b < w.brushCount && b < kCoopBrushes; ++b)
            {
                for (int k = 0; k < 3; ++k)
                {
                    coop.sender.was[b][k] = w.brushStates[b].pos[k];
                    coop.sender.wasAngles[b][k] = w.brushStates[b].angles[k];
                }
            }
        }

        /// She is in the map from here on, as a second player is.
        inline void soloCome(NetMatch &match, CoopGame &coop, CoopSolo &solo, LogicWorld &w, PlayerState &player)
        {
            if (solo.resumes)
            {
                solo.resumes = false;
                coop.partner = PlayerState();
                coop.partner.arsenal = &solo.arsenal;
                solo.weapon = WeaponState();
                solo.foe = -1;
                solo.deadMs = 0;
                if (!missionPlace(solo.head, coop.partner, solo.lampOn, solo.lampCharge))
                    netEquip(w, coop.partner, match.profiles[1].team);
                coop.yaw = solo.head.yaw;
                coop.pitch = solo.head.pitch;
                solo.tally = coopCarryTally(solo.head.carry);
            }
            else
            {
                soloSpawn(match, coop, solo, w);
                solo.tally = MissionTally();
            }
            solo.owedMs = solo.hurtWaitMs = solo.painMs = 0;
            soloBrushes(coop, w);
            coopBegin(w, coop.minds, player, coop.partner, match.firstActor, match.model);
            match.pose[1] = 0;
            coop.carryHas = static_cast<std::uint8_t>((1u << CoopCarry::kGroups) - 1u);
            coop.here = true;
        }

        /// What has moved since the last frame has her with it, if she was on
        /// it, or out of its way. True: something did.
        inline bool soloCarried(CoopGame &coop, LogicWorld &w, PlayerState &her)
        {
            static_assert(sizeof(w.coop.value.placed) * 8 == kCoopBrushes);
            bool any = false;
            for (int b = 0; b < w.brushCount && b < kCoopBrushes; ++b)
            {
                std::uint32_t &placed = w.coop.value.placed[b >> 5];
                if (placed == 0)
                {
                    b |= 31; // (none of these)
                    continue;
                }
                if (!(placed >> (b & 31) & 1))
                    continue;
                placed &= ~(1u << (b & 31));
                const BrushState &is = w.brushStates[b];
                fx *const was = coop.sender.was[b];
                std::uint16_t *const turned = coop.sender.wasAngles[b];
                if (is.pos[0] == was[0] && is.pos[1] == was[1] && is.pos[2] == was[2] && is.angles[0] == turned[0] &&
                    is.angles[1] == turned[1] && is.angles[2] == turned[2])
                    continue;
                const fx from[3] = {was[0], was[1], was[2]}, to[3] = {is.pos[0], is.pos[1], is.pos[2]};
                const std::uint16_t before[3] = {turned[0], turned[1], turned[2]}, now[3] = {is.angles[0], is.angles[1], is.angles[2]};
                for (int k = 0; k < 3; ++k)
                {
                    was[k] = to[k];
                    turned[k] = now[k];
                }
                const bool rider = her.onGround && her.groundMover == b;
                if (!is.active || (!rider && !nearMover(w.movers[b], her.ducked, her.origin, her.origin)))
                    continue;
                any = true;
                if (before[0] | before[2] | now[0] | now[2])
                {
                    // (Tipped: round with it.)
                    if (rider || playerInsideBrush(w, her, b))
                    {
                        fx delta[3];
                        arcDelta(before, now, from, her.origin, delta);
                        for (int k = 0; k < 3; ++k)
                            delta[k] += to[k] - from[k];
                        pushPlayer(w, her, b, delta);
                    }
                    continue;
                }
                // (As the map moves it with the player: put back, and moved
                // again with her. Whether it is held up by her is known: the
                // map asked as it moved it, partnerCaught.)
                const auto view = w.viewTurn;
                w.viewTurn = 0;
                w.coop.value.partner = nullptr;
                logicPlaceBrushTurned(w, b, from, before);
                carryBrush(w, her, b, to, now[1]);
                w.coop.value.partner = &coop.partner;
                coop.yaw = static_cast<std::uint16_t>(coop.yaw + w.viewTurn);
                w.viewTurn = view;
            }
            return any;
        }

        /// The places that hurt, push, send off, and hold or pull less, as
        /// the map's tick has them for the player (logicTick).
        inline void soloPlaces(NetMatch &match, CoopGame &coop, CoopSolo &solo, LogicWorld &w, PlayerState &her, int ms)
        {
            her.push.value = BaseVelocity();
            her.slip.value = 0;
            solo.hurtWaitMs = solo.hurtWaitMs > ms ? solo.hurtWaitMs - ms : 0;
            const RecordList ticked = recordsOf(w, kWalkTick);
            for (int n = 0; n < ticked.count; ++n)
            {
                const int i = ticked[n];
                const LogicRecord &record = w.records[i];
                LogicState &state = w.states[i];
                const auto kind = static_cast<LogicKind>(record.kind);
                if (state.dead || (kind != LogicKind::TriggerHurt && kind != LogicKind::TriggerPush && kind != LogicKind::TriggerTeleport &&
                                   kind != LogicKind::TriggerGravity && kind != LogicKind::Friction))
                    continue;
                if (!playerInVolume(w, her, record) || !logicMasterAllows(w, i))
                    continue;
                const bool ignored = (record.flags & kLogicNoPlayer) != 0;
                if (kind == LogicKind::TriggerHurt)
                {
                    if (ignored || state.running || solo.hurtWaitMs > 0)
                        continue;
                    logicHurt(her, static_cast<std::int32_t>(record.extra[0]) / 2, hurtKindsOf(record.extra[1]), record.extra[1]);
                    solo.hurtWaitMs = 500;
                    if (record.target != 0 && !(state.bits & 1))
                    {
                        state.bits |= 1;
                        logicUseTargets(w, her, i, kUseToggle, 0);
                    }
                }
                else if (kind == LogicKind::TriggerPush)
                {
                    if (state.running)
                        continue;
                    if (!(record.flags & kLogicFireOnce))
                    {
                        for (int a = 0; a < 3; ++a)
                            her.push.value.v[a] += record.move[a];
                        continue;
                    }
                    for (int a = 0; a < 3; ++a)
                        her.velocity[a] += record.move[a];
                    if (her.velocity[2] > 0)
                    {
                        her.onGround = false;
                        her.groundMover = -1;
                    }
                    state.dead = true;
                }
                else if (kind == LogicKind::Friction)
                {
                    her.slip.value = static_cast<std::uint8_t>(100 - (record.extra[0] > 100 ? 100 : static_cast<int>(record.extra[0])));
                }
                else if (kind == LogicKind::TriggerGravity)
                {
                    const auto percent = static_cast<std::uint8_t>(record.extra[0] == 0 ? 100 : record.extra[0]);
                    her.gravityPercent.value = static_cast<std::uint8_t>(percent == 100 ? 0 : percent);
                }
                else if (!ignored && isFor(w, her, record.extra[3]))
                {
                    for (int a = 0; a < 3; ++a)
                    {
                        her.origin[a] = record.move[a];
                        her.velocity[a] = 0;
                    }
                    her.onGround = false;
                    her.groundMover = -1;
                    coop.yaw = static_cast<std::uint16_t>(record.extra[0]);
                    coop.pitch = 0;
                    ++solo.spawns; // (seen there at once, not on her way)
                }
            }
            (void)match;
        }

        // How she defends herself.
        inline constexpr int kSoloSight = 1500;     ///< how far off she fires at anyone
        inline constexpr int kSoloClose = 36;       ///< ... strikes, with what is only for striking: as far as it reaches
        inline constexpr int kSoloReach = 2000;     ///< the line she fires along
        inline constexpr std::int64_t kSoloBehind = (std::int64_t(300) << 30) / kSoloReach; ///< ... and how far behind nobody of theirs may be
        inline constexpr int kSoloLookMs = 200;     ///< how often she looks about
        inline constexpr int kSoloReactMs = 400;    ///< what she takes to fire at one she has just seen
        inline constexpr std::int32_t kSoloTurn = 65536 / 2; ///< how fast she turns: half round, a second
        inline constexpr std::int32_t kSoloOnTarget = 65536 * 3 / 360;

        /// Whether actor `i` is after either of the two, and may be fired at:
        /// never one of the people, one that has not noticed them, nor one a
        /// scene has hold of.
        inline bool soloFoe(const LogicWorld &w, int i)
        {
            const ActorWorld &a = *w.actors;
            const ActorState &actor = a.states[i];
            // (What only what blows up hurts is let be: she has no use for it.)
            if (!actor.active || actor.ai >= kAiDying || actor.script >= 0 || !canBeHurt(actor.kind) || !fights(actor.kind) ||
                actor.kind == static_cast<std::uint8_t>(ActorKind::Gargantua) || coopPlayerOf(a, i) >= 0 ||
                classRelationship(kClassPlayer, actorClass(actor)) < kRelDislike)
                return false;
            if (isTurret(actor.kind))
                return actor.ai == kTurretActive;
            const AiMonster *m = aiFind(a, i);
            return m != nullptr && aiAlive(a, i) && (m->enemy == kAiPlayer || coopPlayerOf(a, m->enemy) >= 0);
        }

        /// Whether a shot from `eye` at the middle of actor `foe` meets it
        /// with nothing before it, and nobody on their side before it or a
        /// little behind. `far` is how far off its near side is.
        inline bool soloClear(const LogicWorld &w, const fx *eye, int foe, fx &far)
        {
            const ActorWorld &a = *w.actors;
            fx mins[3], maxs[3], d[3];
            targetBox(a.states[foe], mins, maxs);
            for (int k = 0; k < 3; ++k)
                d[k] = (mins[k] + maxs[k]) / 2 - eye[k];
            far = fxLength(d);
            if (far <= 0)
                return false;
            fx end[3];
            for (int k = 0; k < 3; ++k)
            {
                end[k] = eye[k] + static_cast<fx>((static_cast<std::int64_t>(d[k]) << kFxShift) / far) * kSoloReach;
            }
            const std::int64_t wall = traceShot(*w.world, eye, end).fraction;
            std::int64_t enter = 0;
            if (!lineEntersBox(eye, end, mins, maxs, enter) || enter >= wall)
                return false;
            far = static_cast<fx>((enter * fxFromInt(kSoloReach)) >> 30); // (Q30)
            const std::int64_t reached = enter;
            for (int i = 0; i < a.count; ++i)
            {
                const ActorState &actor = a.states[i];
                if (i == foe || !roundMeets(actor))
                    continue;
                const bool theirs = coopPlayerOf(a, i) >= 0 || isPerson(actor.kind);
                if (!theirs && classRelationship(kClassPlayer, actorClass(actor)) >= kRelDislike)
                    continue;
                targetBox(actor, mins, maxs);
                if (lineEntersBox(eye, end, mins, maxs, enter) && enter < wall && enter < reached + (theirs ? kSoloBehind : 0))
                    return false;
            }
            return true;
        }

        /// What she takes in hand against one `far` off: of what she has, and
        /// has rounds for. Never what blows up. 0: nothing.
        inline int soloWeapon(PlayerState &her, fx far)
        {
            if (hasWeapon(her, kWeaponVorti))
                return kWeaponVorti;
            const Inventory &inv = her.inv;
            const bool under = her.waterLevel == 3;
            const bool shotgun = !under && hasWeapon(her, kWeaponShotgun) && inv.clipShotgun + inv.ammoBuck > 0;
            if (far < fxFromInt(kSoloClose) && hasWeapon(her, kWeaponCrowbar))
                return kWeaponCrowbar;
            if (shotgun && far < fxFromInt(400))
                return kWeaponShotgun;
            if (!under && hasWeapon(her, kWeaponMp5) && inv.clipMp5 + inv.ammo9mm > 0)
                return kWeaponMp5;
            if (!under && hasWeapon(her, kWeaponPython) && inv.clipPython + inv.ammo357 > 0)
                return kWeaponPython;
            if (hasWeapon(her, kWeaponGlock) && inv.clipGlock + inv.ammo9mm > 0)
                return kWeaponGlock;
            return shotgun ? kWeaponShotgun : 0;
        }

        /// She is "the player", for `ms`: looks about now and then for who is
        /// after either of them, turns to the nearest she has a clear shot
        /// at, and fires at them.
        inline void soloFight(NetMatch &match, CoopGame &coop, CoopSolo &solo, LogicWorld &w, PlayerState &her, int ms)
        {
            if (w.actors == nullptr || w.world == nullptr || w.actors->ai == nullptr)
                return;
            const fx eye[3] = {her.origin[0], her.origin[1], her.origin[2] + her.viewHeight};
            const bool vorti = her.inv.current == kWeaponVorti;
            fx far = 0;
            if ((solo.lookMs -= ms) <= 0)
            {
                solo.lookMs = kSoloLookMs;
                const ActorWorld &a = *w.actors;
                const std::int16_t was = solo.foe;
                solo.foe = -1;
                // (The nearest first, and no more than three looked for: a
                // look is a line through the map.)
                fx past = -1;
                for (int tries = 0; tries < 3 && solo.foe < 0; ++tries)
                {
                    int best = -1;
                    fx nearest = fxFromInt(kSoloSight);
                    for (int i = 0; i < a.count; ++i)
                    {
                        if (!a.states[i].active || !soloFoe(w, i))
                            continue;
                        const fx away = aiDist(a.states[i].pos, her.origin);
                        if (away > past && away < nearest)
                            nearest = away, best = i;
                    }
                    if (best < 0)
                        break;
                    past = nearest;
                    if (soloClear(w, eye, best, far) && soloWeapon(her, far) != 0)
                        solo.foe = static_cast<std::int16_t>(best);
                }
                if (solo.foe >= 0 && solo.foe != was)
                    solo.reactMs = kSoloReactMs;
            }
            solo.reactMs = solo.reactMs > ms ? solo.reactMs - ms : 0;
            bool aimed = false;
            if (solo.foe >= 0 && !soloFoe(w, solo.foe))
                solo.foe = -1;
            if (solo.foe >= 0)
            {
                fx mins[3], maxs[3];
                targetBox(w.actors->states[solo.foe], mins, maxs);
                fx dir[3], middle[3];
                for (int k = 0; k < 3; ++k)
                {
                    middle[k] = (mins[k] + maxs[k]) / 2;
                    dir[k] = middle[k] - eye[k];
                }
                std::int64_t enter = 0;
                lineEntersBox(eye, middle, mins, maxs, enter);
                far = static_cast<fx>((enter * fxLength(dir)) >> 30);
                std::int32_t yaw, pitch;
                autoaimAngles(dir, yaw, pitch);
                const std::int32_t most = kSoloTurn / 1000 * ms;
                const auto toward = [&](std::int32_t by) { return by > most ? most : by < -most ? -most : by; };
                const std::int32_t across = static_cast<std::int16_t>(yaw - coop.yaw), upward = pitch - coop.pitch;
                coop.yaw = static_cast<std::uint16_t>(coop.yaw + toward(across));
                coop.pitch = static_cast<std::int16_t>(coop.pitch + toward(upward));
                const std::int32_t offX = across - toward(across), offY = upward - toward(upward);
                aimed = solo.reactMs == 0 && offX < kSoloOnTarget && offX > -kSoloOnTarget && offY < kSoloOnTarget && offY > -kSoloOnTarget;
            }
            WeaponState &state = solo.weapon;
            const int wanted = solo.foe >= 0 ? soloWeapon(her, far) : 0;
            const std::int16_t *const clip = gunClip(her), *const spare = gunSpare(her);
            const bool reload = clip != nullptr && spare != nullptr && *spare > 0 && *clip < gunKind(her.inv.current).holds &&
                                (solo.foe < 0 ? soloWeapon(her, fxFromInt(kSoloSight)) == her.inv.current : *clip == 0);
            // (Nothing to do, and nothing begun: the hands are still.)
            if (solo.foe < 0 && !reload && state.reloadMs <= 0 && state.loading == 0 && state.cooldownMs <= 0 && state.pumpMs <= 0 && state.retryMs <= 0)
                return;
            bool attack = aimed && wanted == her.inv.current, second = false;
            // (Looked again as it is about to go: somebody may have come
            // between them since.)
            fx near = 0;
            if (attack && state.cooldownMs <= ms && !soloClear(w, eye, solo.foe, near))
                attack = false;
            if (vorti)
            {
                // The claws close by; else the beam, grown whole and let go
                // on them -- or held, till it is lost, with nobody there.
                const bool close = far < fxFromInt(kSoloClose);
                second = state.loading == 1 ? !(attack && state.loadMs >= decay::vorti::kFullMs) : attack && !close;
                attack = attack && close && state.loading == 0;
            }
            fx forward[3], right[3], up[3];
            viewBasis(coop.yaw, static_cast<std::uint16_t>(coop.pitch), forward, right, up);
            // What the weapon says of the player's own hands is hers: heard
            // from where she is, and the noise made there.
            const LogicWorld::LaserSpot laser = w.laser.value;
            SoundEnt &sounds = w.actors->ai->sounds;
            const auto volume = sounds.weaponVolume;
            auto *const achievements = w.achievements;
            w.achievements = nullptr;
            const int said = w.heard != nullptr ? w.heard->count : 0;
            const std::uint8_t held = her.inv.current;
            const std::uint32_t did = weaponsTick(w, her, state, eye, forward, right, up, attack, false, ms, second,
                                                  wanted != her.inv.current ? wanted : 0, reload, ++solo.shotSeed);
            w.achievements = achievements;
            w.laser.value = laser;
            sounds.weaponVolume = volume;
            for (int n = said; w.heard != nullptr && n < w.heard->count; ++n)
            {
                SoundEvent &event = w.heard->events[n];
                if (!(event.flags & kSoundHere))
                    continue;
                event.flags = static_cast<std::uint8_t>(event.flags & ~kSoundHere);
                event.radius = static_cast<std::int16_t>(kRadiusLarge);
                event.layer = SoundLayer::World;
                for (int k = 0; k < 3; ++k)
                    event.pos[k] = her.origin[k];
            }
            if (did & kWeaponFired)
            {
                coopShotHeard(match, w, held, (did & kWeaponSecondary) != 0);
                netBodyShot(match.body[1], held);
            }
        }

        /// How she is seen: what a second console would say of her.
        inline void soloSeen(NetMatch &match, const CoopGame &coop, const CoopSolo &solo)
        {
            const PlayerState &her = coop.partner;
            NetPlayer &seen = match.host().players[1];
            for (int i = 0; i < 3; ++i)
            {
                const std::int32_t quarter = her.origin[i] >> 10;
                seen.pos[i] = static_cast<std::int16_t>(quarter < -32768 ? -32768 : quarter > 32767 ? 32767 : quarter);
                const std::int32_t speed = fxToInt(her.velocity[i]) / 8;
                seen.velocity[i] = static_cast<std::int8_t>(speed < -127 ? -127 : speed > 127 ? 127 : speed);
                match.glide[1].pos[i] = her.origin[i];
            }
            seen.yaw = coop.yaw;
            seen.pitch = static_cast<std::int8_t>(coop.pitch >> 8);
            seen.weapon = her.inv.current;
            seen.health = static_cast<std::uint8_t>(her.health < 0 ? 0 : her.health > 255 ? 255 : her.health);
            seen.spawns = solo.spawns;
            seen.flags = static_cast<std::uint8_t>(kNetHere | kNetInGame | (her.health > 0 ? kNetAlive : 0) | (her.ducked ? kNetCrouched : 0) |
                                                   (her.onGround ? kNetOnGround : 0) | (solo.lampOn ? kNetLamp : 0));
        }
    } // namespace detail

    /// The map is loaded: she comes into it with its next frame, as it has
    /// her begin, or as `head` had her.
    inline void coopSoloBegin(CoopGame &coop, const MissionHead *head = nullptr)
    {
        CoopSolo &solo = *coop.solo;
        solo.resumes = head != nullptr;
        if (head != nullptr)
            solo.head = *head;
    }

    /// Each frame, after the player's own and the monsters': hers.
    inline void coopSoloStep(NetMatch &match, LogicWorld &w, PlayerState &player, int ms)
    {
        CoopGame &coop = *match.coop;
        CoopSolo &solo = *coop.solo;
        PlayerState &her = coop.partner;
        if (match.firstActor < 0)
            return;
        // (What a partner's console would be told: nobody is there to be.)
        w.coop.value.shownCount = 0;
        w.coop.value.stripped = w.coop.value.shaken = false;
        w.coop.value.music = -1;
        if (!coop.here)
            detail::soloCome(match, coop, solo, w, player);
        her.arsenal = &solo.arsenal;
        her.cheats = player.cheats;
        her.suit.silent = true;
        her.coop.value.tally = w.missionEndMs < 0 ? &solo.tally : nullptr;
        her.coop.value.hurts = nullptr; // (hurt as she is: nobody else keeps her health)

        if (her.health > 0)
        {
            coopTurn(w, 1);
            // (Standing still, with nothing under or against her on the move:
            // every fourth frame or so is enough.)
            const bool still = her.onGround && her.velocity[0] == 0 && her.velocity[1] == 0 && her.velocity[2] == 0;
            const bool carried = detail::soloCarried(coop, w, her);
            solo.owedMs += ms;
            if (!still || carried || solo.owedMs >= CoopSolo::kRestMs)
            {
                const int step = solo.owedMs > 100 ? 100 : solo.owedMs;
                solo.owedMs = 0;
                detail::soloPlaces(match, coop, solo, w, her, step);
                MoveCommand none;
                fx sine, cosine;
                fxSinCos(coop.yaw, sine, cosine);
                none.forwardXY[0] = none.viewForward[0] = cosine;
                none.forwardXY[1] = none.viewForward[1] = sine;
                none.rightXY[0] = none.viewRight[0] = sine;
                none.rightXY[1] = none.viewRight[1] = -cosine;
                // (Held where they stand, both are: not even their fall.)
                her.landed = 0;
                if (!logicFrozen(w))
                    playerMove(her, none, *w.world, static_cast<std::int32_t>((static_cast<std::int64_t>(step) << kTimeShift) / 1000));
                if (her.landed > 0)
                    if (const int cost = fallDamage(fxToInt(her.landed), w.flatFalls.value))
                        playerTakeDamage(her, cost, kDmgFall);
            }
            if (her.health > 0 && w.missionEndMs < 0 && !logicFrozen(w))
                detail::soloFight(match, coop, solo, w, her, ms);
            coopTurn(w, 0);
            logicGhostTouch(w, her);
        }
        else
        {
            detail::soloBrushes(coop, w);
        }
        // Heard when she is hurt: she may be out of sight.
        solo.painMs = solo.painMs > ms ? solo.painMs - ms : 0;
        if (her.hurt > 0 && her.health > 0 && solo.painMs == 0 && w.heard != nullptr)
        {
            w.heard->add(CommonSound::Pain, her.origin, 127, kRadiusLarge);
            solo.painMs = 1000;
        }
        her.hurt = 0;
        her.hurtKinds.value = 0;
        if (her.gib.value != 0)
            detail::playerGibs(w, her);
        for (fx &punch : coop.minds.punch[1])
            punch = 0;
        if (her.health <= 0)
        {
            if (solo.deadMs == 0)
            {
                match.body[1].death = netDeathOf(her, coop.yaw, 0);
                coopDied(match, w, player, 1);
            }
            solo.deadMs += ms;
            // (Where the mission is not lost with her, she comes back.)
            if (solo.deadMs >= kNetRespawnMs && coopLostBy(w, 1) < 0 && !match.over)
            {
                detail::soloSpawn(match, coop, solo, w);
                ++solo.spawns;
            }
        }
        detail::soloSeen(match, coop, solo);
        coopStand(*w.actors, 1, true);
    }

    /// Whether the player can change over to her now: both alive, and
    /// nothing with a hold on the player or on what is seen.
    inline bool coopSoloMay(const NetMatch &match, const LogicWorld &w, const PlayerState &player)
    {
        const CoopGame *coop = match.coop;
        return coop != nullptr && coop->solo != nullptr && coop->here && match.playing && !match.over && !coop->result.on &&
               player.health > 0 && coop->partner.health > 0 && w.missionEndMs < 0 && w.camera < 0 && !w.fading && !logicFrozen(w);
    }

    /// The player is her from here on, and the woman they were stays where
    /// she is. (Between frames. The view, the lamp and what the hands were
    /// doing are the caller's to change over.)
    inline void coopSoloSwitch(NetMatch &match, LogicWorld &w, PlayerState &player)
    {
        CoopGame &coop = *match.coop;
        CoopSolo &solo = *coop.solo;
        PlayerState &her = coop.partner;
        // (What the hands were on is let go of.)
        if (tankManned(w) >= 0)
            tankRelease(w);
        if (trainDriven(w) >= 0)
            trainRelease(w);
        egonQuiet(w, 0);
        // (Each place keeps its own pointers; what they point to changes over.)
        Arsenal *const arsenals[2] = {player.arsenal, her.arsenal};
        const Cheats *const cheats[2] = {player.cheats, her.cheats};
        const PlayerState::Coop accounts[2] = {player.coop.value, her.coop.value};
        std::swap(player, her);
        player.arsenal = arsenals[0], her.arsenal = arsenals[1];
        player.cheats = cheats[0], her.cheats = cheats[1];
        player.coop.value = accounts[0], her.coop.value = accounts[1];
        if (player.arsenal != nullptr && her.arsenal != nullptr)
            std::swap(*player.arsenal, *her.arsenal);
        for (Arsenal *one : arsenals)
            if (one != nullptr)
                one->zoomed = 0;
        solo.weapon = WeaponState();
        solo.foe = -1;
        solo.lookMs = solo.reactMs = 0;
        std::swap(coop.own, solo.tally);
        std::swap(w.coop.value.kills[0], w.coop.value.kills[1]);
        std::swap(coop.calm.health[0], coop.calm.health[1]);
        for (int k = 0; k < 3; ++k)
            std::swap(coop.calm.at[0][k], coop.calm.at[1][k]);
        // (How hard the player is pulled is kept among the map's switches.)
        if (w.globals != nullptr && (player.gravityPercent.value != 0 || w.globals->get(kGlobalPlayerGravity) >= 0))
            w.globals->set(kGlobalPlayerGravity, player.gravityPercent.value == 0 ? std::uint8_t(100) : player.gravityPercent.value);
        match.rules.flags ^= kRuleSwapped;
        w.coop.value.swapped = match.rules.has(kRuleSwapped);
        // Every monster goes on after whom it was: the woman it minds has the
        // other number now, and so has the one it does not.
        ActorWorld &a = *w.actors;
        CoopMinds &minds = coop.minds;
        for (std::uint32_t &bits : minds.second)
            bits = ~bits;
        const std::int16_t first = coopActor(minds, 0), second = coopActor(minds, 1);
        const auto turn = [&](std::int16_t &id) { id = id == first ? second : id == second ? first : id; };
        for (int i = 0; i < a.count; ++i)
        {
            AiMonster *m = aiFind(a, i);
            if (m == nullptr)
                continue;
            turn(m->enemy);
            turn(m->targetEnt);
            turn(m->other);
            turn(m->talk.target);
            for (std::int16_t &id : m->oldEnemy)
                turn(id);
            for (int n = 0; n < m->seenCount; ++n)
                turn(m->seen[n]);
        }
        std::swap(minds.leaf[0], minds.leaf[1]);
        std::swap(minds.eyeLeaf[0], minds.eyeLeaf[1]);
        a.ai->playerLeaf = minds.leaf[0];
        a.ai->playerEyeLeaf = minds.eyeLeaf[0];
        ++solo.spawns;
        match.pose[1] = 0;
        coopStand(a, 0, false);
        coopStand(a, 1, true);
        detail::soloSeen(match, coop, solo);
    }
} // namespace hldata
#endif

#endif
