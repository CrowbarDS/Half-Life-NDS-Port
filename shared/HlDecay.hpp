#pragma once

// Decay's own (its game only): the map entities no other game has. In the
// program itself, not a family's library: the game is a DSi's alone, and has
// the room.
//
// Its triggers by chance and by bits (trigger_random, trigger_bit,
// trigger_bit_counter), its eye scanners, the ends of its missions, its helicopters; its warp
// balls and the map rules, which other games have too (HlWarpBall.hpp,
// HlMapRules.hpp). What the maps call by other names is made one of the
// port's own as they are converted (EntityCook.cpp: decayEntities).
//
// Included at the end of HlMonsters.hpp.

#include "HlGame.hpp"
#include "HlMapRules.hpp"
#include "HlWarpBall.hpp"

#if HLDS_WITH(DECAY)

namespace hldata::decay
{
    /// The missions, in order. The last of the list is the bonus, which
    /// nothing leads to.
    inline constexpr const char *kMissions[] = {"dy_accident1", "dy_accident2", "dy_hazard", "dy_uplink",
                                                "dy_dampen",    "dy_dorms",     "dy_signal", "dy_focus",
                                                "dy_lasers",    "dy_fubar",     "dy_outro",  "dy_alien"};
    inline constexpr int kMissionCount = static_cast<int>(sizeof(kMissions) / sizeof(kMissions[0]));

    /// The mission after `map`; null after the last of the story, for the
    /// bonus, and for a map that is no mission.
    inline const char *missionAfter(const char *map)
    {
        for (int i = 0; i + 2 < kMissionCount; ++i)
        {
            const char *a = kMissions[i], *b = map;
            while (*a != 0 && *a == *b)
                ++a, ++b;
            if (*a == *b)
                return kMissions[i + 1];
        }
        return nullptr;
    }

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

        /// Looked into: from the start again, if it was looking already.
        inline void eyeUse(LogicWorld &w, int index, int caller)
        {
            const LogicRecord &record = w.records[index];
            LogicState &state = w.states[index];
            state.running = true;
            state.timer = kEyeScanWaitMs;
            state.phase = 0;
            state.bits = record.extra[2] == 0 || (caller >= 0 && w.records[caller].name == record.extra[2]);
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

        /// Over, won or lost: the first end counts, and no other after it.
        inline void missionEnd(LogicWorld &w, int index)
        {
            const LogicRecord &record = w.records[index];
            if (w.missionEndMs >= 0)
                return;
            w.missionEndMs = kMissionEndMs;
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

    /// A record of Decay's kinds, or of those it has with another game, used.
    inline void logicUse(LogicWorld &w, PlayerState &player, int index, int caller, int useType, int depth)
    {
        switch (static_cast<LogicKind>(w.records[index].kind))
        {
        case LogicKind::TriggerRandom: detail::randomUse(w, player, index, useType, depth); break;
        case LogicKind::TriggerBit: detail::bitUse(w, player, index, depth); break;
        case LogicKind::EyeScanner: detail::eyeUse(w, index, caller); break;
        case LogicKind::MissionEnd: detail::missionEnd(w, index); break;
        case LogicKind::ModelTrain: w.states[index].running = !w.states[index].running; break;
        case LogicKind::WarpBall:
            // (What it fires goes even while the last one plays: a warp may
            // let two in close together.)
            warpball::use(w, player, index);
            logicUseTargets(w, player, index, kUseToggle, depth);
            break;
        default: maprules::use(w, player, index, useType, depth); break;
        }
    }

    /// ... and each frame.
    inline void logicTick(LogicWorld &w, PlayerState &player, int index, int ms)
    {
        const LogicRecord &record = w.records[index];
        switch (static_cast<LogicKind>(record.kind))
        {
        case LogicKind::WarpBall: warpball::tick(w, player, index, ms); break;
        case LogicKind::EyeScanner: detail::eyeTick(w, player, index, ms); break;
        case LogicKind::ModelTrain: detail::modelTrainTick(w, player, index, ms); break;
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
