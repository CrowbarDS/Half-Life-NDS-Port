#pragma once

// Opposing Force's mortar (op4mortar: LogicKind::Mortar, its model the actor
// of its name, ActorKind::Mortar), the wheels that turn its gun
// (func_op4mortarcontroller: LogicKind::MortarWheel) and its shells
// (kShotMortar). The opfor family's: included by HlOpfor.hpp.
//
// The gun points from 10 to 90 degrees up, and turns as far each way from
// the way the mortar's model faces as its map says; its shells go out the
// other way, the way the barrel points. A wheel held turns the gun three
// degrees at a time, at most every 0.06 s; let go of for over half a
// second, it turns the other way when it is next held. Used by a player
// while it does not aim by itself, the mortar fires: a thump heard
// everywhere, the ground shaking within 1,000 units, and a shell at its
// own speed. Set to aim by itself, it turns three degrees a tenth of a
// second towards the player, while they are alive and as near and as far
// as it aims at (and seen, if its map says so), and fires its own every so
// often, as hard as it takes to reach them.
//
// A shell flies at the world's full pull, whistles (heard everywhere) once
// it is no longer going up, and goes off at the first thing it meets: a
// blast of twice the rocket's damage, out to two and a half times that.
//
// In a match (LogicWorld::mortarMatch) every console fires the shell when
// the mortar is used, but only the console of the player who used what
// fired it has one that hurts: what it does to the others is told them as
// that player's hits. The gun a player turns is told the others
// (HlNetGame.hpp); no mortar aims by itself.

namespace hldata::opfor::mortar
{
    inline constexpr std::int32_t kDegree = 65536 / 360;
    /// One step of the gun: by a wheel, or aiming by itself.
    inline constexpr std::int32_t kStep = 3 * kDegree;
    inline constexpr std::int32_t kLowest = 10 * kDegree, kHighest = 90 * kDegree;
    /// A wheel turns the gun at most this often; one let go of this long
    /// turns it the other way next.
    inline constexpr int kWheelMs = 60, kWheelBackMs = 500;
    /// The gun's turning heard at most this often (the game's 0.12 s, which
    /// it counts from 0.12 s on).
    inline constexpr int kTurnSoundMs = 240;
    /// Aiming by itself: a step this often; where the player is, this often.
    inline constexpr int kThinkMs = 100, kTrackMs = 500;
    inline constexpr int kShellMs = 20000;
    /// A shell's `sprite`: its mortar's record, whether a player fired it
    /// (it never meets them), and whether its whistle has been heard.
    inline constexpr std::uint16_t kMortarShellRecord = 0x1FFF;
    inline constexpr std::uint16_t kShellPlayers = 0x2000, kShellWhistled = 0x4000;
    /// ... and, in a match, whether it is another console's: seen and heard
    /// here, but its blast hurts nothing.
    inline constexpr std::uint16_t kShellSeen = 0x8000;
    /// The ground shakes this hard, this long, this near, as it fires.
    inline constexpr int kShakeUnits = 12, kShakeMs = 2000, kShakeRadius = 1000;

    // Its state: bits 0 its aiming by itself the other way from its map's
    // flag; 1 the player taken for its target; 16..31 its actor plus one (0:
    // not looked for yet). `phase` ms since it last fired; `hurt` since it
    // last looked where the player is; `speed` since its gun last turned;
    // travel[0] since that was heard; travel[1] its think's time; base[0],
    // base[1] the gun's pitch and the world's yaw it would have, base[2]
    // how hard it would fire (0: it cannot reach).
    inline constexpr std::uint32_t kStateToggled = 1, kStateTarget = 2;
    inline constexpr int kStateActorShift = 16;
    inline constexpr std::int32_t kLong = 1 << 30;

    inline bool aimsItself(const LogicWorld &w, int index)
    {
        return !w.mortarMatch.value.on &&
               (((w.records[index].extra[0] & kMortarActive) != 0) ^ ((w.states[index].bits & kStateToggled) != 0));
    }

    /// Its model, the actor of its name, or null.
    inline ActorState *actorOf(LogicWorld &w, int index)
    {
        if (w.actors == nullptr)
            return nullptr;
        ActorWorld &a = *w.actors;
        LogicState &state = w.states[index];
        const std::uint16_t name = w.records[index].name;
        const auto kind = static_cast<std::uint8_t>(ActorKind::Mortar);
        const int known = static_cast<int>(state.bits >> kStateActorShift) - 1;
        if (known >= 0 && known < a.count && a.states[known].kind == kind && a.states[known].name == name)
            return &a.states[known];
        for (int i = 0; name != 0 && i < a.count; ++i)
        {
            if (a.states[i].kind != kind || a.states[i].name != name)
                continue;
            state.bits = (state.bits & 0xFFFFu) | (static_cast<std::uint32_t>(i + 1) << kStateActorShift);
            return &a.states[i];
        }
        return nullptr;
    }

    inline void counts(std::int32_t &since, int ms) { since = since > kLong - ms ? kLong : since + ms; }

    /// The gun moved by `pitch` and `yaw`, kept to where it goes; heard if
    /// it moved.
    inline void turn(LogicWorld &w, int index, ActorState &actor, std::int32_t pitch, std::int32_t yaw)
    {
        const LogicRecord &record = w.records[index];
        LogicState &state = w.states[index];
        const auto least = static_cast<std::int16_t>(record.extra[3] & 0xFFFF);
        const auto most = static_cast<std::int16_t>(record.extra[3] >> 16);
        std::int32_t p = actor.aimPitch + pitch, y = actor.aimYaw + yaw;
        if (y < least)
            y = least, yaw = 0;
        if (y > most)
            y = most, yaw = 0;
        if (p < kLowest)
            p = kLowest, pitch = 0;
        else if (p > kHighest)
            p = kHighest, pitch = 0;
        actor.aimPitch = p;
        actor.aimYaw = y;
        // (In a match, turned here: the others are told.)
        if (w.mortarMatch.value.on && w.sharing)
            w.mortarMatch.value.turned = static_cast<std::int16_t>(index);
        if ((pitch != 0 || yaw != 0) && state.travel[0] >= kTurnSoundMs)
        {
            state.travel[0] = 0;
            if (w.heard != nullptr && w.sounds != nullptr && w.sounds[index].locked != kNoSound)
                w.heard->add(w.sounds[index].locked, actor.pos, 127, kRadiusLarge);
        }
    }

    /// A shell out of the barrel, `speed` units a second the way it points;
    /// the thump, the shaking, the smoke and the barrel's kick.
    inline void fire(LogicWorld &w, PlayerState &player, int index, int speed, bool players)
    {
        ActorState *actor = actorOf(w, index);
        if (actor == nullptr)
            return;
        ActorWorld &a = *w.actors;
        const LogicRecord &record = w.records[index];
        if (w.heard != nullptr && w.sounds != nullptr && w.sounds[index].move != kNoSound)
            w.heard->add(w.sounds[index].move, players ? nullptr : actor->pos, 127,
                         players ? kRadiusEverywhere : kRadiusLarge);
        const fx d[3] = {player.origin[0] - record.move[0], player.origin[1] - record.move[1],
                         player.origin[2] - record.move[2]};
        if (fxLengthAtMost(d, fxFromInt(kShakeRadius)))
            shakeStart(w, fxFromInt(kShakeUnits), kShakeMs);
        fx muzzle[3];
        if (!actorAttachment(a, *actor, 0, muzzle))
        {
            for (int k = 0; k < 3; ++k)
                muzzle[k] = actor->pos[k];
        }
        // (Out the way the barrel points: away from where the model faces.)
        fx sp, cp, sy, cy;
        fxSinCos(static_cast<std::uint16_t>(actor->aimPitch), sp, cp);
        fxSinCos(static_cast<std::uint16_t>(actor->yaw + 0x8000 + actor->aimYaw), sy, cy);
        const fx way[3] = {fxMulShort(cp, cy), fxMulShort(cp, sy), sp};
        fx velocity[3];
        for (int k = 0; k < 3; ++k)
            velocity[k] = way[k] * speed;
        // (In a match: this console's to hurt with only if its player used
        // what fired it, a moment ago.)
        LogicWorld::MortarMatch &match = w.mortarMatch.value;
        bool seen = false;
        if (match.on)
        {
            seen = match.usedHere < 0 || match.usedHere >= w.recordCount ||
                   w.records[match.usedHere].target != record.name;
            if (!seen)
                match.usedHere = -1;
        }
        Projectile *shot = projectileAdd(a, kShotMortar, muzzle, velocity, kShellMs);
        if (shot == nullptr)
            return;
        shot->sprite = static_cast<std::uint16_t>((index & kMortarShellRecord) | (players ? kShellPlayers : 0) |
                                                  (seen ? kShellSeen : 0));
        smokeAt(w, muzzle, 10, 15, 0);
        actorPlay(a, *actor, nameHash("fire"), true);
    }

    /// The way to throw from `from` so as to come down on `to`, at about
    /// `speed` (the game's VecCheckThrow): false where the arc is blocked.
    inline bool throwWay(const LogicWorld &w, const PlayerState &player, const fx *from, const fx *to, int speed,
                         fx *velocity)
    {
        const fx d[3] = {to[0] - from[0], to[1] - from[1], to[2] - from[2]};
        const fx distance = fxLength(d);
        if (speed <= 0 || distance <= 0)
            return false;
        const int ms = static_cast<int>((static_cast<std::int64_t>(distance) * 1000) / fxFromInt(speed));
        if (ms <= 0)
            return false;
        for (int k = 0; k < 3; ++k)
            velocity[k] = static_cast<fx>((static_cast<std::int64_t>(d[k]) * 1000) / ms);
        const fx gravity = gravityOf(player);
        velocity[2] += static_cast<fx>((static_cast<std::int64_t>(gravity) * ms) / 2000);
        // (Its highest, half way: half the pull times the half time squared.)
        fx apex[3] = {from[0] + d[0] / 2, from[1] + d[1] / 2, from[2] + d[2] / 2};
        apex[2] += static_cast<fx>((static_cast<std::int64_t>(gravity) * ms * ms) / 8000000);
        return lineClear(*w.world, from, apex) && lineClear(*w.world, to, apex);
    }

    /// Aiming by itself, a tenth of a second on: at the player while they
    /// are alive and in its reach; a step towards where it would hit them;
    /// a shell when its time has come.
    inline void think(LogicWorld &w, PlayerState &player, int index, ActorState &actor)
    {
        const LogicRecord &record = w.records[index];
        LogicState &state = w.states[index];
        const fx d[3] = {player.origin[0] - record.move[0], player.origin[1] - record.move[1],
                         player.origin[2] - record.move[2]};
        const int nearest = static_cast<int>(record.extra[2] & 0xFFFF), farthest = static_cast<int>(record.extra[2] >> 16);
        const bool reach = player.health > 0 && !fxLengthBelow(d, fxFromInt(nearest)) &&
                           fxLengthAtMost(d, fxFromInt(farthest));
        fx muzzle[3];
        if (!actorAttachment(*w.actors, actor, 0, muzzle))
        {
            for (int k = 0; k < 3; ++k)
                muzzle[k] = actor.pos[k];
        }
        if (!reach)
        {
            state.bits &= ~kStateTarget;
            return;
        }
        if (!(state.bits & kStateTarget))
        {
            // (Taken only where it sees them, if its map says so.)
            const fx eye[3] = {player.origin[0], player.origin[1], player.origin[2] + player.viewHeight};
            if ((record.extra[0] & kMortarSight) && !lineClear(*w.world, muzzle, eye))
                return;
            state.bits |= kStateTarget;
        }
        if (state.hurt > kTrackMs)
        {
            state.hurt = 0;
            fx way[3];
            if (throwWay(w, player, muzzle, player.origin, static_cast<int>(record.extra[1]) / 2, way))
            {
                const fx flat[3] = {way[0], way[1], 0};
                state.base[0] = static_cast<std::int16_t>(fxAtan2Turns(way[2], fxLength(flat)));
                state.base[1] = fxAtan2Turns(way[1], way[0]);
                state.base[2] = fxToInt(fxLength(way));
            }
            else
            {
                state.base[2] = 0;
            }
        }
        // A step each way towards it, if it is a step off or more.
        std::int32_t pitch = 0, yaw = 0;
        const std::int32_t up = state.base[0] - actor.aimPitch;
        if (up >= kStep || up <= -kStep)
            pitch = up > 0 ? kStep : -kStep;
        const auto round = static_cast<std::int16_t>(
            static_cast<std::uint32_t>(state.base[1] - (actor.yaw + 0x8000 + actor.aimYaw)));
        if (round >= kStep || round <= -kStep)
            yaw = round > 0 ? kStep : -kStep;
        turn(w, index, actor, pitch, yaw);
        if (state.base[2] <= 1)
        {
            state.phase = 0;
            return;
        }
        if (state.phase > static_cast<std::int32_t>(record.waitMs))
        {
            fire(w, player, index, state.base[2], false);
            state.phase = 0;
        }
    }

    inline void tick(LogicWorld &w, PlayerState &player, int index, int ms)
    {
        LogicState &state = w.states[index];
        counts(state.phase, ms);
        counts(state.hurt, ms);
        counts(state.speed, ms);
        counts(state.travel[0], ms);
        ActorState *actor = actorOf(w, index);
        if (actor == nullptr || w.world == nullptr)
            return;
        // (Its kick played, it stands again.)
        if (actor->once && actor->finished)
            actorPlay(*w.actors, *actor, nameHash("idle"), false);
        if (!aimsItself(w, index))
            return;
        state.travel[1] += ms;
        while (state.travel[1] >= kThinkMs)
        {
            state.travel[1] -= kThinkMs;
            think(w, player, index, *actor);
        }
    }

    /// Used: by a player, while it does not aim by itself, it fires (if a
    /// player may); otherwise it starts or stops aiming by itself.
    inline void use(LogicWorld &w, PlayerState &player, int index, int useType)
    {
        LogicState &state = w.states[index];
        const bool on = aimsItself(w, index);
        if (useType == kUseToggle && !on && (w.records[index].extra[0] & kMortarControlled))
        {
            fire(w, player, index, static_cast<int>(w.records[index].extra[1]), true);
            return;
        }
        if ((useType == kUseOn && on) || (useType == kUseOff && !on))
            return;
        state.bits ^= kStateToggled;
        state.bits &= ~kStateTarget;
        state.phase = kLong;
    }

    // A wheel's state: bit 0 of `bits` its way (set: up, or to the left);
    // `phase` ms since it was last held.

    inline void wheelTick(LogicWorld &w, int index, int ms) { counts(w.states[index].phase, ms); }

    /// Held: its mortar's gun a step its way, if its time has come.
    inline void wheelUse(LogicWorld &w, int index)
    {
        // (Another console's player at it, in a match: its gun comes as
        // they tell it.)
        if (w.mortarMatch.value.on && !w.sharing)
            return;
        LogicState &state = w.states[index];
        if (state.phase > kWheelBackMs)
            state.bits ^= 1;
        state.phase = 0;
        const LogicRecord &record = w.records[index];
        for (int i = 0; record.target != 0 && i < w.recordCount; ++i)
        {
            if (w.records[i].name != record.target ||
                w.records[i].kind != static_cast<std::uint8_t>(LogicKind::Mortar))
                continue;
            ActorState *actor = actorOf(w, i);
            if (actor == nullptr || w.states[i].speed < kWheelMs)
                return;
            w.states[i].speed = 0;
            const std::int32_t step = (state.bits & 1) ? kStep : -kStep;
            turn(w, i, *actor, record.extra[0] == 0 ? step : 0, record.extra[0] == 0 ? 0 : step);
            return;
        }
    }

    // ------------------------------------------------------- the shell

    /// It goes off: the blast where it met what it met, heard and seen.
    inline void burst(LogicWorld &w, PlayerState &player, Projectile &shot)
    {
        shot.active = false;
        const int damage = 2 * skillOf(w).plrRpg;
        const fx met[3] = {shot.pos[0], shot.pos[1], shot.pos[2]};
        fx line[6];
        hldata::detail::blastSpot(*w.world, shot.pos, shot.velocity, damage, line);
        explodeAt(w, player, shot.pos, damage, true, true, false, grenadeSmoke(damage), true, met, line);
        if (!(shot.sprite & kShellSeen))
            radiusDamage(w, player, shot.pos, damage, damage * 5 / 2, -1, kDmgBlast,
                         (shot.sprite & kShellPlayers) ? kAiPlayer : kAiNone, met);
        grenadeDebris(w, shot.pos);
    }

    inline void shellTick(LogicWorld &w, PlayerState &player, Projectile &shot, int ms)
    {
        if ((shot.leftMs -= ms) <= 0 || w.world == nullptr || w.actors == nullptr)
        {
            shot.active = false;
            return;
        }
        ActorWorld &a = *w.actors;
        shot.velocity[2] -= fxTimesMs(gravityOf(player), ms);
        // Its whistle, from its height on.
        const int index = shot.sprite & kMortarShellRecord;
        if (!(shot.sprite & kShellWhistled) && shot.velocity[2] < fxFromInt(20))
        {
            shot.sprite |= kShellWhistled;
            if (w.heard != nullptr && w.sounds != nullptr && index < w.recordCount && w.sounds[index].stop != kNoSound)
                w.heard->add(w.sounds[index].stop, nullptr, 107 + static_cast<int>(hldata::detail::chance(a) % 8), kRadiusEverywhere);
        }
        fx to[3];
        for (int k = 0; k < 3; ++k)
            to[k] = shot.pos[k] + fxTimesMs(shot.velocity[k], ms);
        // The first it meets: what can be hurt, the player (not their own
        // shell's), the world.
        std::int64_t reach = kFractionOne;
        for (int i = 0; i < a.count; ++i)
        {
            const ActorState &actor = a.states[i];
            if (!actor.active || !canBeHurt(actor.kind) || actor.ai >= kAiDying)
                continue;
            fx mins[3], maxs[3];
            targetBox(actor, mins, maxs);
            std::int64_t enter;
            if (lineEntersBox(shot.pos, to, mins, maxs, enter) && enter < reach)
                reach = enter;
        }
        if (player.health > 0 && !(shot.sprite & kShellPlayers))
        {
            const fx tall = player.ducked ? kCrouchedFeet : kStandingFeet;
            const fx lo[3] = {player.origin[0] - fxFromInt(16), player.origin[1] - fxFromInt(16), player.origin[2] - tall};
            const fx hi[3] = {player.origin[0] + fxFromInt(16), player.origin[1] + fxFromInt(16), player.origin[2] + tall};
            std::int64_t enter;
            if (lineEntersBox(shot.pos, to, lo, hi, enter) && enter < reach)
                reach = enter;
        }
        const Trace t = tracePoint(*w.world, shot.pos, to);
        if (t.startSolid || t.fraction < reach)
        {
            if (!t.startSolid)
            {
                for (int k = 0; k < 3; ++k)
                    shot.pos[k] = t.endPos[k];
            }
            burst(w, player, shot);
            return;
        }
        for (int k = 0; k < 3; ++k)
            shot.pos[k] += static_cast<fx>((static_cast<std::int64_t>(to[k] - shot.pos[k]) * reach) >> kFractionShift);
        if (reach < kFractionOne)
            burst(w, player, shot);
    }
} // namespace hldata::opfor::mortar
