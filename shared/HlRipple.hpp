#pragma once

// Water that ripples (HlWaterGx.hpp): a liquid surface's run as water.gx has
// it, with each corner's texture coordinates moved by the time.
//
// The sine is the game's, of 256 steps to the circle: the angle (a corner's,
// plus the clock) is cut to a step, not interpolated. A corner on the same
// row as the one before has the same angle for its move across: the sine
// found for it is used again.
//
// std-only (HlFixed.hpp's sine): the console draws with it and the host
// tests check what it draws.

#include <array>
#include <cstdint>
#include <cstring>

#include "HlFixed.hpp"
#include "HlFullGuest.hpp"
#include "HlWaterGx.hpp"

namespace hldata
{
    namespace detail
    {
        constexpr std::array<std::int16_t, 256> makeRippleSine()
        {
            std::array<std::int16_t, 256> table{};
            for (int i = 0; i < 256; ++i)
            {
                fx sine = 0, cosine = 0;
                fxSinCos(static_cast<std::uint16_t>(i << 8), sine, cosine);
                table[static_cast<std::size_t>(i)] = static_cast<std::int16_t>(sine);
            }
            return table;
        }
    } // namespace detail

    /// sin, Q12, 256 steps to the circle.
    /// (Read by DSi code alone in the child: HlFullGuest.hpp.)
    HL_FULL_RODATA inline constexpr std::array<std::int16_t, 256> kRippleSine = detail::makeRippleSine();

    /// The ripple's clock goes round once in 2 pi seconds (one radian a
    /// second, as the game's): in turns of 65536, 174 a vertical blank (the
    /// DS's 59.83 a second; 0.2% fast).
    inline constexpr std::uint32_t kRipplePerBlank = 174;

    /// How far one corner moves (1/16 texel): `amp` times the sine of
    /// `phase` plus the clock.
    constexpr int rippleMove(int amp, std::uint32_t phase, std::uint32_t clock)
    {
        return (amp * kRippleSine[((phase + clock) >> 8) & 255] + 2048) >> 12;
    }

    /// A TEXCOORD parameter word (t in the top half, s in the bottom, 12.4)
    /// moved by `moveS` across and `moveT` down.
    constexpr std::uint32_t rippleWord(std::uint32_t word, int moveS, int moveT)
    {
        const int s = static_cast<std::int16_t>(word & 0xFFFF) + moveS;
        const int t = static_cast<std::int16_t>(word >> 16) + moveT;
        return (static_cast<std::uint32_t>(t) << 16) | (static_cast<std::uint32_t>(s) & 0xFFFF);
    }

    /// Each word of surface `s`'s run `from`, its corners moved for
    /// `clock`, given to `put` in order.
    template <class Put>
    inline void rippleSend(const std::uint32_t *from, const WaterGxSurface &s, const WaterGxPoint *points,
                           std::uint32_t clock, Put &&put)
    {
        std::uint32_t at = 0;
        std::uint32_t rowPhase = 0x10000; // (none yet)
        int moveS = 0;
        for (std::uint32_t k = 0; k < s.count; ++k)
        {
            const WaterGxPoint &p = points[k];
            for (; at < p.word; ++at)
                put(from[at]);
            if (p.phaseT != rowPhase)
            {
                rowPhase = p.phaseT;
                moveS = rippleMove(s.ampS, p.phaseT, clock);
            }
            put(rippleWord(from[at], moveS, rippleMove(s.ampT, p.phaseS, clock)));
            ++at;
        }
        for (; at < s.words; ++at)
            put(from[at]);
    }

    /// The same into memory: `to` must hold s.words. Returns past the last.
    inline std::uint32_t *rippleCopy(std::uint32_t *to, const std::uint32_t *from, const WaterGxSurface &s,
                                     const WaterGxPoint *points, std::uint32_t clock)
    {
        std::memcpy(to, from, std::size_t(s.words) * 4);
        std::uint32_t rowPhase = 0x10000;
        int moveS = 0;
        for (std::uint32_t k = 0; k < s.count; ++k)
        {
            const WaterGxPoint &p = points[k];
            if (p.phaseT != rowPhase)
            {
                rowPhase = p.phaseT;
                moveS = rippleMove(s.ampS, p.phaseT, clock);
            }
            to[p.word] = rippleWord(from[p.word], moveS, rippleMove(s.ampT, p.phaseS, clock));
        }
        return to + s.words;
    }
} // namespace hldata
