#pragma once

// Decay's own (its game only): the map entities no other game has. In the
// program itself, not a family's library: the game is a DSi's alone, and has
// the room.
//
// Its triggers by chance and by bits (trigger_random, trigger_bit,
// trigger_bit_counter), its eye scanners, the ends of its missions, its
// helicopters, the laser its mirrors turn, where its focus emitter looks; its
// warp balls and the map rules, which other games have too (HlWarpBall.hpp,
// HlMapRules.hpp). What the maps call by other names is made one of the
// port's own as they are converted (EntityCook.cpp: decayEntities).
//
// Included at the end of HlMonsters.hpp.

#include "HlDecayUnits.hpp"
#include "HlGame.hpp"
#include "HlMapRules.hpp"
#include "HlMissionGrade.hpp"
#include "HlSpriteTrain.hpp"
#include "HlWarpBall.hpp"

#if HLDS_WITH(DECAY)

namespace hldata::decay
{
    namespace detail
    {
        /// One name of its list, any as likely as another.
        inline void randomUse(LogicWorld &w, PlayerState &player, int index, int useType, int depth)
        {
            const LogicRecord &record = w.records[index];
            if (record.auxCount == 0)
                return;
            const std::uint32_t n = (hldata::detail::effectChance(w) & 0xFFFFu) * record.auxCount >> 16;
            logicFire(w, player, w.aux[record.firstAux + n].target, index, useType, depth);
        }

        /// Its bit flipped in each counter it names; one left at what it
        /// waits for fires.
        inline void bitUse(LogicWorld &w, PlayerState &player, int index, int depth)
        {
            const std::uint16_t name = logicTargetOf(w, index);
            for (int i = name != 0 ? logicFirstNamed(w, name) : -1; i >= 0; i = logicNextNamed(w, i))
            {
                const LogicRecord &counter = w.records[i];
                LogicState &state = w.states[i];
                if (counter.kind != static_cast<std::uint8_t>(LogicKind::BitCounter) || state.dead)
                    continue;
                // (Its state is what has changed since the map began.)
                state.bits ^= w.records[index].extra[0];
                if ((counter.extra[0] ^ state.bits) == counter.extra[1])
                    logicUseTargets(w, player, i, kUseOn, depth);
            }
        }

        /// Looked into: from the start again, if it was looking already --
        /// but not by a stranger while it looks at the one it knows. (In the
        /// mod it is: a player's USE just after the guard's, and dy_accident1's
        /// door stays shut for good.)
        inline void eyeUse(LogicWorld &w, int index, int caller)
        {
            const LogicRecord &record = w.records[index];
            LogicState &state = w.states[index];
            const bool known = record.extra[2] == 0 || (caller >= 0 && w.records[caller].name == record.extra[2]);
            if (state.running && state.bits != 0 && !known)
                return;
            state.running = true;
            state.timer = kEyeScanWaitMs;
            state.phase = 0;
            state.bits = known;
        }

        inline void eyeTick(LogicWorld &w, PlayerState &player, int index, int ms)
        {
            const LogicRecord &record = w.records[index];
            LogicState &state = w.states[index];
            if (!state.running || (state.timer -= ms) > 0)
                return;
            state.timer += kEyeScanBlinkMs;
            const fx at[3] = {fxFromInt((record.mins[0] + record.maxs[0]) / 2), fxFromInt((record.mins[1] + record.maxs[1]) / 2),
                              fxFromInt((record.mins[2] + record.maxs[2]) / 2)};
            auto heard = [&](std::uint16_t sound)
            {
                if (w.heard != nullptr && sound != kNoSound)
                    w.heard->add(sound, at, 108, kRadiusMedium);
            };
            const LogicSound none = {kNoSound, kNoSound, kNoSound, kNoSound, kNoSound, kNoSound};
            const LogicSound &sounds = w.sounds != nullptr ? w.sounds[index] : none;
            heard(sounds.move);
            if (++state.phase <= kEyeScanBlinks)
                return;
            // (Done before it fires: what it sets off may use it again.)
            state.running = false;
            const bool passes = state.bits != 0;
            heard(passes ? sounds.unlocked : sounds.locked);
            logicFire(w, player, static_cast<std::uint16_t>(record.extra[passes ? 0 : 1]), index, kUseToggle, 0);
        }

        /// Along its path, or back: `phase` is which way, `at` how far.
        inline void modelTrainTick(LogicWorld &w, PlayerState &player, int index, int ms)
        {
            const LogicRecord &record = w.records[index];
            LogicState &state = w.states[index];
            if (!state.running || state.dead || w.actors == nullptr || record.waitMs <= 0)
                return;
            ActorWorld &a = *w.actors;
            int who = static_cast<int>(state.bits) - 1;
            for (int i = 0; who < 0 && i < a.count; ++i)
            {
                if (a.states[i].active && a.states[i].name == record.name)
                    who = i;
            }
            if (who < 0 || !a.states[who].active)
                return;
            state.bits = static_cast<std::uint32_t>(who) + 1;
            state.timer += ms;
            const bool there = state.timer >= record.waitMs;
            if (there)
            {
                state.timer = 0;
                state.phase ^= 1;
            }
            const int gone = state.phase != 0 ? record.waitMs - state.timer : state.timer;
            const fx part = static_cast<fx>(static_cast<std::uint64_t>(gone) * record.extra[2] >> (32 - kFxShift));
            ActorState &actor = a.states[who];
            for (int i = 0; i < 3; ++i)
                actor.pos[i] = record.move[i] + fxMul(fxFromInt(record.mins[i]) - record.move[i], part);
            actorPlaceBox(a, who);
            if (there)
                logicFire(w, player, static_cast<std::uint16_t>(record.extra[state.phase != 0 ? 0 : 1]), index, kUseToggle, 0);
        }

        /// The way of a record that has one (mins, Q14) and `units` along it
        /// from `from`.
        inline void wayFrom(const LogicRecord &record, const fx *from, std::int32_t units, fx *to)
        {
            for (int k = 0; k < 3; ++k)
                to[k] = from[k] + ((units * record.mins[k]) >> (14 - kFxShift));
        }

        inline constexpr int kLaserSteps = 8;
        struct LaserPath
        {
            fx at[kLaserSteps + 1][3];
            std::int16_t mirror[kLaserSteps]; ///< at its end, in the laser's list; -1: none
            int count = 0;
        };

        /// The laser's way from mirror to mirror, by those it found there when
        /// it last looked (their bit 0): each time the nearest whose box is
        /// before a wall and in reach. What else is in its way it goes through.
        inline void laserWalk(const LogicWorld &w, int index, LaserPath &path)
        {
            const LogicRecord &laser = w.records[index];
            const LogicRecord *by = &laser;
            for (int k = 0; k < 3; ++k)
                path.at[0][k] = laser.move[k];
            path.count = 0;
            int last = -1;
            while (path.count < kLaserSteps)
            {
                const fx *from = path.at[path.count];
                fx to[3];
                wayFrom(*by, from, static_cast<std::int32_t>(by->extra[0]), to);
                std::int64_t nearest = w.world != nullptr ? hldata::detail::shotWorld(*w.world, from, to) : kFractionOne;
                int met = -1;
                for (int n = 0; n < laser.auxCount; ++n)
                {
                    const int i = w.aux[laser.firstAux + n].target;
                    const LogicRecord &mirror = w.records[i];
                    if (n == last || mirror.kind != static_cast<std::uint8_t>(LogicKind::LaserMirror) || !(w.states[i].bits & 1))
                        continue;
                    const fx mins[3] = {mirror.move[0] - fxFromInt(24), mirror.move[1] - fxFromInt(24), mirror.move[2] - fxFromInt(8)};
                    const fx maxs[3] = {mirror.move[0] + fxFromInt(8), mirror.move[1] + fxFromInt(24), mirror.move[2] + fxFromInt(24)};
                    const std::int64_t in = hldata::detail::lineIntoBox(from, to, mins, maxs);
                    if (in >= 0 && in < nearest)
                        nearest = in, met = n;
                }
                fx *stop = path.at[path.count + 1];
                path.mirror[path.count++] = static_cast<std::int16_t>(met);
                if (met < 0)
                {
                    hldata::detail::shotStop(from, to, static_cast<std::int32_t>(nearest), stop);
                    return;
                }
                by = &w.records[w.aux[laser.firstAux + met].target];
                for (int k = 0; k < 3; ++k)
                    stop[k] = by->move[k];
                if (by->extra[3] & 1)
                    return;
                last = met;
            }
        }

        /// The laser as its records say it is, on both consoles: its beams
        /// placed again when it has found another way, and its colour.
        inline void laserShow(LogicWorld &w, int index)
        {
            const LogicRecord &laser = w.records[index];
            std::uint32_t key = w.states[index].running ? 0x80000000u : 0;
            std::int32_t colour = -1;
            for (int n = 0; n < laser.auxCount; ++n)
            {
                const int i = w.aux[laser.firstAux + n].target;
                const auto kind = static_cast<LogicKind>(w.records[i].kind);
                if (kind == LogicKind::LaserMirror && (w.states[i].bits & 1))
                    key |= 1u << (n < 30 ? n : 30);
                else if (kind == LogicKind::LaserColour && w.states[i].running)
                    colour = static_cast<std::int32_t>(w.records[i].extra[0] & 0x7FFF);
            }
            w.coop.value.laserColour = colour;
            if (key == w.coop.value.laserKey)
                return;
            w.coop.value.laserKey = key;
            LaserPath path;
            if (key & 0x80000000u)
                laserWalk(w, index, path);
            int shown = 0;
            for (int n = 0; n < laser.auxCount; ++n)
            {
                const int i = w.aux[laser.firstAux + n].target;
                if (w.records[i].kind != static_cast<std::uint8_t>(LogicKind::Beam))
                    continue;
                LogicState &beam = w.states[i];
                beam.running = shown < path.count;
                for (int k = 0; k < 3 && beam.running; ++k)
                {
                    beam.base[k] = path.at[shown][k];
                    beam.travel[k] = path.at[shown + 1][k];
                }
                ++shown;
            }
        }

        /// A mirror the laser has come to (`on`), or left.
        inline void mirrorTold(LogicWorld &w, PlayerState &player, int index, bool on, int depth)
        {
            const LogicRecord &mirror = w.records[index];
            LogicState &state = w.states[index];
            const auto left = static_cast<std::uint16_t>(mirror.extra[2]);
            if (mirror.extra[1] == 0)
            {
                logicFire(w, player, on ? mirror.target : left, index, kUseToggle, depth);
                return;
            }
            const int is = w.globals != nullptr ? w.globals->get(mirror.globalState) : -1;
            if ((is < 0 ? static_cast<int>(kGlobalOff) : is) != static_cast<int>(mirror.extra[1]) - 1)
            {
                if (!on)
                    logicFire(w, player, left, index, kUseToggle, depth);
                return;
            }
            if ((mirror.flags & kLogicFireOnce) && state.phase != 0)
                return;
            state.phase = 1;
            logicFire(w, player, mirror.target, index, kUseToggle, depth);
        }

        /// Used: its way found anew, and each mirror told that it was on it
        /// (`phase`: which those are) or that it is.
        inline void laserUse(LogicWorld &w, PlayerState &player, int index, int useType, int depth)
        {
            const LogicRecord &laser = w.records[index];
            LogicState &state = w.states[index];
            const auto before = static_cast<std::uint32_t>(state.phase);
            state.running = useType != kUseOff;
            for (int n = 0; n < laser.auxCount; ++n)
            {
                const int i = w.aux[laser.firstAux + n].target;
                if (w.records[i].kind == static_cast<std::uint8_t>(LogicKind::LaserMirror))
                    w.states[i].bits = w.states[i].running && !w.states[i].dead;
            }
            LaserPath path;
            if (state.running)
                laserWalk(w, index, path);
            std::uint32_t now = 0;
            for (int n = 0; n < path.count; ++n)
                now |= path.mirror[n] >= 0 ? 1u << (path.mirror[n] & 31) : 0;
            state.phase = static_cast<std::int32_t>(now);
            laserShow(w, index);
            for (int n = 0; n < laser.auxCount && n < 32; ++n)
            {
                if (before >> n & 1)
                    mirrorTold(w, player, w.aux[laser.firstAux + n].target, false, depth);
            }
            for (int n = 0; n < path.count; ++n)
            {
                if (path.mirror[n] >= 0)
                    mirrorTold(w, player, w.aux[laser.firstAux + path.mirror[n]].target, true, depth);
            }
        }

        /// One colour of the map's for the laser: no other, then.
        inline void laserColourUse(LogicWorld &w, int index)
        {
            for (int i = 0; i < w.recordCount; ++i)
            {
                if (w.records[i].kind == static_cast<std::uint8_t>(LogicKind::LaserColour))
                    w.states[i].running = i == index;
            }
        }

        /// The collar's machine: its beams to the wall while it is on
        /// (`phase`: they are there), and what is heard and seen of a zap
        /// every five seconds.
        inline void collarTick(LogicWorld &w, int index, int ms)
        {
            const LogicRecord &record = w.records[index];
            LogicState &state = w.states[index];
            if (!state.running)
            {
                if (state.phase != 0)
                {
                    for (int n = 0; n < record.auxCount; ++n)
                        w.states[w.aux[record.firstAux + n].target].running = false;
                }
                state.phase = 0;
                state.timer = 0;
                return;
            }
            if ((state.timer -= ms) > 0)
                return;
            state.timer = 5000;
            if (state.phase == 0)
            {
                state.phase = 1;
                fx to[3];
                wayFrom(record, record.move, 2048, to);
                const std::int32_t far = w.world != nullptr ? hldata::detail::shotWorld(*w.world, record.move, to) : kFractionOne;
                hldata::detail::shotStop(record.move, to, far, state.base);
                state.base[2] += fxFromInt(50);
                for (int n = 0; n < record.auxCount && n < 2; ++n)
                {
                    LogicState &beam = w.states[w.aux[record.firstAux + n].target];
                    beam.running = true;
                    for (int k = 0; k < 3; ++k)
                    {
                        const int at = n * 3 + k;
                        beam.base[k] = fxFromInt(static_cast<std::int16_t>(record.extra[at / 2] >> (at % 2 * 16)));
                        beam.travel[k] = state.base[k];
                    }
                }
            }
            if (w.actors != nullptr)
                sparksAdd(*w.actors, state.base);
            if (w.heard != nullptr && w.sounds != nullptr && !w.coop.value.guest)
            {
                for (const std::uint16_t sound : {w.sounds[index].move, w.sounds[index].stop})
                {
                    if (sound != kNoSound)
                        w.heard->add(sound, state.base, 64, kRadiusMedium, 0, 150);
                }
            }
        }

        /// The map's focus emitter, or null.
        inline ActorState *emitterOf(const LogicWorld &w)
        {
            for (int i = 0; w.actors != nullptr && i < w.actors->count; ++i)
            {
                if (w.actors->states[i].active &&
                    w.actors->states[i].kind == static_cast<std::uint8_t>(ActorKind::FocusEmitter))
                    return &w.actors->states[i];
            }
            return nullptr;
        }

        /// A place its lens is turned to: the only one, then.
        inline void emitterTargetUse(LogicWorld &w, PlayerState &player, int index, int depth)
        {
            for (int i = 0; i < w.recordCount; ++i)
            {
                if (w.records[i].kind != static_cast<std::uint8_t>(LogicKind::EmitterTarget))
                    continue;
                w.states[i].running = i == index;
                w.states[i].phase = 0;
            }
            logicFire(w, player, w.records[index].target, index, kUseToggle, depth);
        }

        /// ... and the lens turned to it, on both consoles: as it looks from
        /// where it is when it stands open, turned nowhere (`travel`: how far
        /// round, and down; `phase`: they are known).
        inline void emitterTargetTick(LogicWorld &w, int index)
        {
            LogicState &state = w.states[index];
            if (!state.running)
            {
                state.phase = 0;
                return;
            }
            ActorState *emitter = emitterOf(w);
            if (emitter == nullptr)
                return;
            if (state.phase == 0)
            {
                state.phase = 1;
                ActorState open = *emitter;
                open.aimYaw = open.aimPitch = 0;
                actorPlay(*w.actors, open, nameHash("idle_open"), false);
                fx lens[3];
                if (!actorAttachment(*w.actors, open, 2, lens))
                {
                    for (int k = 0; k < 3; ++k)
                        lens[k] = emitter->pos[k] + (k == 2 ? fxFromInt(160) : 0);
                }
                const fx *to = w.records[index].move;
                const fx flat[3] = {to[0] - lens[0], to[1] - lens[1], 0};
                state.travel[0] = static_cast<std::uint16_t>(fxAtan2Turns(flat[1], flat[0]) - emitter->yaw);
                state.travel[1] = -static_cast<std::int16_t>(fxAtan2Turns(to[2] - lens[2], fxLength(flat)));
            }
            emitter->aimYaw = static_cast<decltype(emitter->aimYaw)>(state.travel[0]);
            emitter->aimPitch = static_cast<decltype(emitter->aimPitch)>(state.travel[1]);
        }

        /// Over, won or lost: the first end counts, and no other after it.
        inline void missionEnd(LogicWorld &w, int index)
        {
            const LogicRecord &record = w.records[index];
            if (w.missionEndMs >= 0)
                return;
            w.missionEndMs = kMissionEndMs;
            w.coop.value.endBy = static_cast<std::int16_t>(index);
            w.missionWon = (record.extra[2] & kMissionWon) != 0;
            w.missionStays = (record.extra[2] & kMissionStays) != 0;
            logicSetFrozen(w, true);
            w.fadeFrom = false;
            w.fadeMs = 0;
            w.fadeWholeMs = static_cast<std::int32_t>(record.extra[0]);
            w.fadeHoldMs = kMissionEndMs + 1000;
            w.fadeDark = 255;
            w.fadeColour = 0;
            w.fading = true;
            if (record.extra[1] != 0xFFFFFFFFu)
            {
                if (w.shownCount == 4)
                    --w.shownCount;
                w.shown[w.shownCount++] = static_cast<std::uint16_t>(record.extra[1]);
            }
        }
    } // namespace detail

    /// The marks of the end `index`; false: it has none.
    inline bool missionMarks(const LogicWorld &w, int index, MissionMarks &marks)
    {
        if (index < 0 || index >= w.recordCount || w.records[index].kind != static_cast<std::uint8_t>(LogicKind::MissionEnd) ||
            w.records[index].auxCount < 3)
            return false;
        const LogicAux *list = w.aux + w.records[index].firstAux;
        marks = MissionMarks{list[0].delayMs, list[1].delayMs, list[2].delayMs};
        return true;
    }

    /// A record of Decay's kinds, or of those it has with another game, used.
    inline void logicUse(LogicWorld &w, PlayerState &player, int index, int caller, int useType, int depth)
    {
        switch (static_cast<LogicKind>(w.records[index].kind))
        {
        case LogicKind::TriggerRandom: detail::randomUse(w, player, index, useType, depth); break;
        case LogicKind::TriggerBit: detail::bitUse(w, player, index, depth); break;
        case LogicKind::EyeScanner: detail::eyeUse(w, index, caller); break;
        case LogicKind::MissionEnd: detail::missionEnd(w, index); break;
        case LogicKind::ModelTrain:
        case LogicKind::LaserMirror: w.states[index].running = !w.states[index].running; break;
        case LogicKind::SpriteTrain: hldata::detail::spriteTrainUse(w, player, index); break;
        case LogicKind::MirroredLaser: detail::laserUse(w, player, index, useType, depth); break;
        case LogicKind::LaserColour: detail::laserColourUse(w, index); break;
        case LogicKind::EmitterTarget: detail::emitterTargetUse(w, player, index, depth); break;
        case LogicKind::SlaveCollar:
            w.states[index].running = useType == kUseToggle ? !w.states[index].running : useType != kUseOff;
            break;
        case LogicKind::WarpBall:
            // (What it fires goes even while the last one plays: a warp may
            // let two in close together.)
            warpball::use(w, player, index);
            logicUseTargets(w, player, index, kUseToggle, depth);
            break;
        default: maprules::use(w, player, index, useType, depth); break;
        }
    }

    /// The ends of a beam that an actor carries (kBeamCarried), as that is
    /// posed now; without its model, at where it is.
    inline void beamCarried(const LogicWorld &w, const LogicRecord &record, fx *from, fx *to)
    {
        for (int k = 0; k < 3; ++k)
            from[k] = to[k] = record.move[k];
        for (int i = 0; w.actors != nullptr && i < w.actors->count; ++i)
        {
            const ActorState &actor = w.actors->states[i];
            if (!actor.active || actor.name != record.target)
                continue;
            for (int end = 0; end < 2; ++end)
            {
                const int which = (static_cast<std::uint16_t>(record.maxs[2]) >> (end * 8)) & 0xFF;
                fx *at = end == 0 ? from : to;
                for (int k = 0; which != 0 && k < 3; ++k)
                    at[k] = actor.pos[k];
                if (which != 0)
                    actorAttachment(*w.actors, actor, which - 1, at);
            }
            return;
        }
    }

    /// ... and each frame.
    inline void logicTick(LogicWorld &w, PlayerState &player, int index, int ms)
    {
        const LogicRecord &record = w.records[index];
        switch (static_cast<LogicKind>(record.kind))
        {
        case LogicKind::WarpBall: warpball::tick(w, player, index, ms); break;
        case LogicKind::EyeScanner:
            detail::eyeTick(w, player, index, ms);
            units::eyeShow(w, index);
            break;
        case LogicKind::ModelTrain: detail::modelTrainTick(w, player, index, ms); break;
        case LogicKind::MirroredLaser: detail::laserShow(w, index); break;
        case LogicKind::SpriteTrain:
            if (LogicState &state = w.states[index]; w.coop.value.guest && state.hurt != 0)
            {
                // (Told it is off: off along its route here too, and on to
                // the next corner though the host's is there already.)
                if (state.move == MoveState::GoingUp)
                    state.running = true;
                else if (state.running && state.timer < 0)
                    hldata::detail::spriteTrainNext(w, player, index);
            }
            hldata::detail::spriteTrainTick(w, player, index, ms);
            break;
        case LogicKind::SlaveCollar: detail::collarTick(w, index, ms); break;
        case LogicKind::EmitterTarget: detail::emitterTargetTick(w, index); break;
        case LogicKind::MissionEnd:
            if (w.missionEndMs < 0 && (record.flags & kLogicTouch) && !w.states[index].dead &&
                hldata::detail::playerInVolume(w, player, record) && logicMasterAllows(w, index))
                detail::missionEnd(w, index);
            break;
        default: break;
        }
    }
} // namespace hldata::decay

#endif
