#pragma once

// How an ambient_generic's pitch and volume move while it plays, as the game
// moves them (its AmbientRamp, cooked from "preset" or its own keys): one
// step a fifth of a second from a tenth after it is switched on, each ramp
// and fade a fixed amount a step in 1/256ths, the wobble a 0..255 sweep that
// turns back at each end. Measured against the game (tools/ref/ramps.sh):
// a spin from 50 to 200 at "spinup" 50 goes 50, 62, 75 ... 190, 200, a step
// each fifth of a second.
//
// Sound only: what the sim does is not changed by any of it. Whole numbers
// only; the random wobble has its own numbers, not the game's.

#include <cstdint>

#include "HlLevel.hpp"
#include "HlFullGuest.hpp"

namespace hldata
{
    struct AmbientRampState
    {
        std::int32_t pitchFrac = 0, volFrac = 0; ///< 1/256ths
        std::int32_t lfoFrac = 0, lfoRate = 0;   ///< 1/256ths; the rate turns back at each end
        std::int16_t spinUp = 0, spinDown = 0, fadeIn = 0, fadeOut = 0; ///< a step's, 1/256ths; 0: not now
        std::int16_t dueMs = 0; ///< until the next step
        std::uint8_t pitch = 100, vol = 0; ///< the ramps' own, before the wobble
        std::uint8_t pitchRun = 100;       ///< where the spin goes (further each use, with cspinup)
        std::uint8_t lfoMult = 0;
        std::uint8_t spinCount = 0;
        bool stepping = false; ///< still moving
        std::uint32_t seed = 0x2545F491u;
        /// What is heard: the pitch (percent) and the volume (0..100).
        std::uint8_t outPitch = 100, outVol = 0;
    };

    enum class RampStep : std::uint8_t
    {
        Same,    ///< nothing to tell the voice
        Changed, ///< outPitch / outVol are new
        Stop,    ///< a ramp down is over: it is no longer heard
    };

    namespace detail
    {
        /// A ramp's or fade's key (1..100; 0 none) as its step.
        constexpr std::int16_t rampStepOf(std::uint8_t key)
        {
            return key == 0 ? std::int16_t(0) : static_cast<std::int16_t>((101 - key) * 64);
        }
        constexpr int rampClamp(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }

        /// Where a spin that each use takes further goes after `count` uses.
        inline std::uint8_t rampSpinTo(const AmbientRamp &ramp, int count)
        {
            const int steps = static_cast<int>(lfoSpinSteps(ramp.lfo));
            // (Once per use, never in play: the one divide.)
            const int up = (255 - ramp.pitchStart) / steps;
            return static_cast<std::uint8_t>(rampClamp(ramp.pitchStart + up * count, 0, 255));
        }

        /// One of the game's steps.
        inline RampStep rampThink(const AmbientRamp &ramp, AmbientRampState &s)
        {
            const std::uint32_t shape = lfoShape(ramp.lfo);
            if (s.spinUp == 0 && s.spinDown == 0 && s.fadeIn == 0 && s.fadeOut == 0 && shape == kLfoNone)
            {
                s.stepping = false; // (nothing left that moves)
                return RampStep::Same;
            }
            int pitch = s.pitch, vol = s.vol;
            bool changed = false, told = false;
            if (s.spinUp != 0 || s.spinDown != 0)
            {
                const int before = s.pitchFrac >> 8;
                if (s.spinUp > 0)
                    s.pitchFrac += s.spinUp;
                else if (s.spinDown > 0)
                    s.pitchFrac -= s.spinDown;
                pitch = s.pitchFrac >> 8;
                if (pitch > s.pitchRun)
                {
                    pitch = s.pitchRun;
                    s.spinUp = 0;
                }
                if (pitch < ramp.pitchStart)
                {
                    s.spinDown = 0;
                    s.stepping = false;
                    return RampStep::Stop;
                }
                pitch = rampClamp(pitch, 1, 255);
                s.pitch = static_cast<std::uint8_t>(pitch);
                changed |= before != pitch;
                told = true;
            }
            if (s.fadeIn != 0 || s.fadeOut != 0)
            {
                const int before = s.volFrac >> 8;
                if (s.fadeIn > 0)
                    s.volFrac += s.fadeIn;
                else if (s.fadeOut > 0)
                    s.volFrac -= s.fadeOut;
                vol = s.volFrac >> 8;
                if (vol > ramp.volRun)
                {
                    vol = ramp.volRun;
                    s.fadeIn = 0;
                }
                if (vol < ramp.volStart)
                {
                    s.fadeOut = 0;
                    s.stepping = false;
                    return RampStep::Stop;
                }
                vol = rampClamp(vol, 1, 100);
                s.vol = static_cast<std::uint8_t>(vol);
                changed |= before != vol;
                told = true;
            }
            if (shape != kLfoNone)
            {
                if (s.lfoFrac > 0x6FFFFFFF)
                    s.lfoFrac = 0;
                s.lfoFrac += s.lfoRate;
                int at = s.lfoFrac >> 8;
                if (s.lfoFrac < 0)
                {
                    s.lfoFrac = 0;
                    s.lfoRate = s.lfoRate < 0 ? -s.lfoRate : s.lfoRate;
                    at = 0;
                }
                else if (at > 255)
                {
                    at = 255;
                    s.lfoFrac = 255 << 8;
                    s.lfoRate = s.lfoRate > 0 ? -s.lfoRate : s.lfoRate;
                }
                if (shape == kLfoSquare)
                {
                    s.lfoMult = at < 128 ? 255 : 0;
                }
                else if (shape == kLfoRandom)
                {
                    if (at == 255)
                    {
                        s.seed = s.seed * 1664525u + 1013904223u;
                        s.lfoMult = static_cast<std::uint8_t>(s.seed >> 24);
                    }
                }
                else
                {
                    s.lfoMult = static_cast<std::uint8_t>(at);
                }
                const int swing = static_cast<int>(s.lfoMult) - 128;
                if (lfoPitch(ramp.lfo) != 0)
                {
                    const int before = pitch;
                    // (A constant divide, which is a multiply; toward 0, as C's.)
                    pitch = rampClamp(pitch + swing * static_cast<int>(lfoPitch(ramp.lfo)) / 100, 1, 255);
                    changed |= before != pitch;
                    told = true;
                }
                if (lfoVolume(ramp.lfo) != 0)
                {
                    const int before = vol;
                    vol = rampClamp(vol + swing * static_cast<int>(lfoVolume(ramp.lfo)) / 100, 0, 100);
                    changed |= before != vol;
                    told = true;
                }
            }
            if (!told || !changed)
                return RampStep::Same;
            s.outPitch = static_cast<std::uint8_t>(pitch == 100 ? 101 : pitch); // (never "as recorded", the game's)
            s.outVol = static_cast<std::uint8_t>(vol);
            return RampStep::Changed;
        }
    } // namespace detail

    /// Switched on (or played, for one that plays once): everything from
    /// the start, as the game's InitModulationParms. outPitch and outVol
    /// are what it starts at.
    inline void ambientRampOn(const AmbientRamp &ramp, AmbientRampState &s)
    {
        const std::uint32_t seed = s.seed;
        s = AmbientRampState();
        s.seed = seed;
        s.pitchRun = ramp.pitchRun;
        s.spinCount = 1;
        if (lfoSpinSteps(ramp.lfo) != 0)
            s.pitchRun = detail::rampSpinTo(ramp, 1);
        s.fadeIn = detail::rampStepOf(ramp.fadeIn);
        s.spinUp = detail::rampStepOf(ramp.spinUp);
        int vol = s.fadeIn != 0 ? ramp.volStart : ramp.volRun;
        int pitch = s.spinUp != 0 ? ramp.pitchStart : ramp.pitchRun;
        if (pitch == 0)
            pitch = 100;
        s.pitchFrac = pitch << 8;
        s.volFrac = vol << 8;
        s.lfoRate = static_cast<std::int32_t>(lfoSpeed(ramp.lfo)) << 8;
        // (Never "as recorded" if it will change: the game's.)
        if ((ramp.spinUp != 0 || ramp.spinDown != 0 || (lfoShape(ramp.lfo) != kLfoNone && lfoPitch(ramp.lfo) != 0)) &&
            pitch == 100)
            pitch = 101;
        s.pitch = static_cast<std::uint8_t>(pitch);
        s.vol = static_cast<std::uint8_t>(vol);
        s.outPitch = s.pitch;
        s.outVol = s.vol;
        s.stepping = true;
        s.dueMs = 100;
    }

    /// Switched off while it plays. False: it goes on -- winding down or
    /// fading out first, or (cspinup) only spun up a step further; true: it
    /// stops now.
    inline bool ambientRampOff(const AmbientRamp &ramp, AmbientRampState &s)
    {
        if (lfoSpinSteps(ramp.lfo) != 0)
        {
            if (s.spinCount <= lfoSpinSteps(ramp.lfo))
            {
                ++s.spinCount;
                s.spinUp = detail::rampStepOf(ramp.spinUp);
                s.spinDown = 0;
                s.pitchRun = detail::rampSpinTo(ramp, s.spinCount);
                s.stepping = true;
                s.dueMs = 100;
            }
            return false;
        }
        if (ramp.spinDown == 0 && ramp.fadeOut == 0)
            return true;
        s.spinDown = detail::rampStepOf(ramp.spinDown);
        s.spinUp = 0;
        s.fadeOut = detail::rampStepOf(ramp.fadeOut);
        s.fadeIn = 0;
        s.stepping = true;
        s.dueMs = 100;
        return false;
    }

    /// `ms` on: the steps due in them, the last that told the voice
    /// something (a Stop over all).
    // (A DS sent the game has none: fullGuest().)
    HL_FULL_INLINE inline RampStep ambientRampTick(const AmbientRamp &ramp, AmbientRampState &s, int ms)
    {
        RampStep said = RampStep::Same;
        while (s.stepping && ms > 0)
        {
            if (ms < s.dueMs)
            {
                s.dueMs = static_cast<std::int16_t>(s.dueMs - ms);
                break;
            }
            ms -= s.dueMs;
            s.dueMs = 200;
            const RampStep step = detail::rampThink(ramp, s);
            if (step == RampStep::Stop)
                return RampStep::Stop;
            if (step == RampStep::Changed)
                said = step;
        }
        return said;
    }

    /// A func_rotating's hum while it winds up or down (the game's
    /// RampPitchVol): 30% of its pitch at a standstill to all of it at full
    /// speed, and as loud as it is fast. `speed` and `full` as the sim keeps
    /// them; `volume` 0..127. Full speed is as recorded; on the way, never
    /// quite (the game's 100 is "as recorded").
    HL_FULL_INLINE inline void fanPitchVolume(std::int32_t speed, std::int32_t full, int volume, int &pitch, int &loud)
    {
        std::uint32_t at = static_cast<std::uint32_t>(speed < 0 ? -speed : speed);
        std::uint32_t top = static_cast<std::uint32_t>(full < 0 ? -full : full);
        if (top == 0 || at >= top)
        {
            pitch = 100;
            loud = volume;
            return;
        }
        // (Its divides: the sim's speed changes ten times a second at most
        // while it winds. Kept to 24 bits, so that 127 times it fits.)
        while (top > 0xFFFFFFu)
        {
            at >>= 1;
            top >>= 1;
        }
        pitch = 30 + static_cast<int>(70u * at / top);
        if (pitch == 100)
            pitch = 99;
        loud = static_cast<int>(static_cast<std::uint32_t>(volume) * at / top);
    }
} // namespace hldata
