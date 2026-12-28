#pragma once

// A ball of Xen's light where something comes through (LogicKind::WarpBall):
// Blue Shift's env_warpball, and that of Decay and of Half-Life's PlayStation 2
// maps, which plays wherever their warps let a monster in. Each game's own code
// sends it here (HlShift.hpp, HlDecay.hpp, HlPs2.hpp).
//
// Included by those, at the end of HlMonsters.hpp.

#include "HlGameBuild.hpp"

#if HLDS_WITH(SHIFT) || HLDS_WITH(UNITS)

namespace hldata::warpball
{
    /// A strike from `from` at random (CLightning::RandomArea): the
    /// world within `reach` units, and not nearer than a tenth of it, in
    /// `out`. False if none was found in ten tries. (As an env_beam's
    /// that strikes at random: beamAim.)
    inline bool strike(LogicWorld &w, const fx *from, int reach, fx *out)
    {
        for (int attempt = 0; attempt < 10; ++attempt)
        {
            w.effectSeed = w.effectSeed * 1664525u + 1013904223u;
            fx sine, cosine, rise, flat;
            fxSinCos(static_cast<std::uint16_t>(w.effectSeed >> 8), sine, cosine);
            w.effectSeed = w.effectSeed * 1664525u + 1013904223u;
            fxSinCos(static_cast<std::uint16_t>((w.effectSeed >> 8) % 32768 - 16384), rise, flat);
            const fx to[3] = {from[0] + fxMulShort(cosine, flat) * reach, from[1] + fxMulShort(sine, flat) * reach,
                              from[2] + rise * reach};
            const Shot shot = traceShot(*w.world, from, to);
            if (shot.fraction >= kFractionOne || shot.fraction < kFractionOne / 10)
                continue;
            for (int k = 0; k < 3; ++k)
                out[k] = from[k] + static_cast<fx>((static_cast<std::int64_t>(to[k] - from[k]) * shot.fraction) >>
                                                   kFractionShift);
            return true;
        }
        return false;
    }

    /// The green of a WarpBall's flare (77, 210, 130) and of its
    /// lightning (0, 255, 0).
    inline constexpr std::uint16_t kFlare = 9 | 26 << 5 | 16 << 10;
    inline constexpr std::uint16_t kBolt = 31 << 5;

    /// A WarpBall's blast: the game's 300 at its very middle, gone by
    /// 48 units out.
    inline void hurts(LogicWorld &w, PlayerState &player, int index)
    {
        LogicState &state = w.states[index];
        if (w.actors != nullptr && w.world != nullptr)
            radiusDamage(w, player, state.base, 300, 48, -1, kDmgShock);
        state.bits |= 1;
    }

    /// Used: where it is to be, and all of it at once there.
    inline void use(LogicWorld &w, PlayerState &player, int index)
    {
        const LogicRecord &record = w.records[index];
        LogicState &state = w.states[index];
        if (state.running)
            return;
        if (!placeOfName(w, record.netName, state.base))
        {
            for (int k = 0; k < 3; ++k)
                state.base[k] = record.move[k];
        }
        state.running = true;
        state.phase = 0;
        state.timer = 0;
        state.bits = 0;
        if (w.actors != nullptr)
        {
            Effect &flare = effectAdd(*w.actors, kEffectSprite, state.base, nullptr, -19, kWarpBallMs);
            flare.sprite = static_cast<std::uint16_t>(record.extra[0] & 0xFFFF);
            flare.colour = kFlare;
            Effect &glow = effectAdd(*w.actors, kEffectSprite, state.base, nullptr, -16, kWarpBallMs);
            glow.sprite = static_cast<std::uint16_t>(record.extra[0] >> 16);
            glow.colour = kFlare;
        }
        // (Decay's has two sounds, one on the other.)
        if (w.heard != nullptr && w.sounds != nullptr)
        {
            for (const std::uint16_t sound : {w.sounds[index].move, w.sounds[index].stop})
            {
                if (sound != kNoSound)
                    w.heard->add(sound, state.base, 127, kRadiusMedium);
            }
        }
        // (UTIL_ScreenShake: 4 units, felt within 1000.)
        const fx d[3] = {player.origin[0] - state.base[0], player.origin[1] - state.base[1],
                         player.origin[2] - state.base[2]};
        const int far = fxToInt(fxLength(d));
        if (far < 1000)
            shakeStart(w, fxFromInt(4) * (1000 - far) / 1000, 2000);
        if (record.extra[1] == 0 && !(record.extra[2] & 4))
            hurts(w, player, index);
    }

    /// Each tick it plays: a strike now and then, the blast if it was
    /// to wait, and out at its end.
    inline void tick(LogicWorld &w, PlayerState &player, int index, int ms)
    {
        const LogicRecord &record = w.records[index];
        LogicState &state = w.states[index];
        if (!state.running)
            return;
        state.phase += ms;
        // (Each strike half a second; the last well before the end.)
        if ((state.timer -= ms) <= 0 && state.phase < kWarpBallMs - 400 && w.actors != nullptr &&
            w.world != nullptr)
        {
            fx to[3];
            if (strike(w, state.base, record.maxs[0], to))
            {
                Effect &bolt = effectAdd(*w.actors, kEffectBeam, state.base, to, 3, 500);
                bolt.colour = kBolt;
            }
            state.timer = 150 + static_cast<std::int32_t>(hldata::detail::effectChance(w) % 250u);
        }
        if ((record.extra[2] & 2) && !(state.bits & 1) && state.phase >= static_cast<std::int32_t>(record.extra[1]))
            hurts(w, player, index);
        if (state.phase >= kWarpBallMs)
        {
            state.running = false;
            if (record.extra[2] & 1)
                state.dead = true;
        }
    }
} // namespace hldata::warpball

#endif
