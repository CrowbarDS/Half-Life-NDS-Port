#pragma once

// The probe's inputs and the ARM9's answers for the DSP's two kernels
// (teak/kernels.s): what the probe times on the ARM9 and compares the DSP's
// words with, and what the host's simulator (sim/) holds the emulated DSP
// against. Everything here is integers: the same on the host and the
// console.

#include <cstdint>

#include "HlLampGrid.hpp"

extern "C"
{
#include "../teak/proto.h"
}

namespace dsplamp
{
    inline std::uint32_t nextRandom(std::uint32_t &seed)
    {
        seed ^= seed << 13;
        seed ^= seed >> 17;
        seed ^= seed << 5;
        return seed;
    }
    inline int upTo(std::uint32_t &seed, int n) { return static_cast<int>(nextRandom(seed) % static_cast<std::uint32_t>(n)); }

    /// A grid as LampGrid::begin makes one on the DSi's grid (16 texels: a
    /// line every 256 sixteenths): a light of some size somewhere, its lines
    /// round it, at some strength.
    inline void makeGridInput(std::uint32_t &seed, std::int16_t *in)
    {
        const int rad16 = 200 + upTo(seed, 1081); // (up to 80 units: 1280)
        const int strength = 1 + upTo(seed, 256);
        const int gs = upTo(seed, 4096), gt = upTo(seed, 4096);
        const int mLo = (gs - rad16) >> 8, nLo = (gt - rad16) >> 8;
        int columns = ((gs + rad16 + 255) >> 8) - mLo + 1, rows = ((gt + rad16 + 255) >> 8) - nLo + 1;
        columns = columns > DL_LINES ? DL_LINES : (columns < 2 ? 2 : columns);
        rows = rows > DL_LINES ? DL_LINES : (rows < 2 ? 2 : rows);
        in[DL_GRID_COLUMNS] = static_cast<std::int16_t>(columns);
        in[DL_GRID_ROWS] = static_cast<std::int16_t>(rows);
        in[DL_GRID_RAD] = static_cast<std::int16_t>(rad16);
        in[DL_GRID_GAIN] = static_cast<std::int16_t>(hldata::LampGrid::lampGain(strength)); // (as a word: unsigned)
        for (int m = 0; m < DL_LINES; ++m)
        {
            in[DL_GRID_SD + m] = static_cast<std::int16_t>(((mLo + m) << 8) - gs);
            in[DL_GRID_TD + m] = static_cast<std::int16_t>(((nLo + m) << 8) - gt);
        }
    }

    /// The light at each crossing, as LampGrid::begin works it out.
    inline void gridLight(const std::int16_t *in, std::int16_t *out)
    {
        const int columns = in[DL_GRID_COLUMNS], rows = in[DL_GRID_ROWS];
        const std::int32_t rad16 = in[DL_GRID_RAD];
        const std::int32_t gain = static_cast<std::uint16_t>(in[DL_GRID_GAIN]);
        for (int m = 0; m < columns; ++m)
            for (int k = 0; k < rows; ++k)
                out[m * DL_LINES + k] = static_cast<std::int16_t>(
                    hldata::LampGrid::lampAdd(in[DL_GRID_SD + m], in[DL_GRID_TD + k], rad16, gain));
    }

    /// Sides and lines: from, to (within 16000 of nothing), along (0 to
    /// whole), whole (1 to 32767: short ones as well).
    inline void makeCrossInput(std::uint32_t &seed, std::int16_t *items, int count)
    {
        for (int i = 0; i < count; ++i)
        {
            const int whole = 1 + (i % 4 == 0 ? upTo(seed, 64) : upTo(seed, 32767));
            items[4 * i + 0] = static_cast<std::int16_t>(upTo(seed, 32001) - 16000);
            items[4 * i + 1] = static_cast<std::int16_t>(upTo(seed, 32001) - 16000);
            items[4 * i + 2] = static_cast<std::int16_t>(upTo(seed, whole + 1));
            items[4 * i + 3] = static_cast<std::int16_t>(whole);
        }
    }

    /// One crossing as SideCut::run rounds it, in `T` (32 or 64 bits).
    template <class T>
    inline std::int16_t crossing(const std::int16_t *item)
    {
        const T from = item[0], to = item[1], along = item[2], whole = item[3];
        const T d = (to - from) * along;
        return static_cast<std::int16_t>(from + (d >= 0 ? (d + whole / 2) / whole : -((-d + whole / 2) / whole)));
    }
    inline void crossings32(const std::int16_t *items, int count, std::int16_t *out)
    {
        for (int i = 0; i < count; ++i)
            out[i] = crossing<std::int32_t>(items + 4 * i);
    }
    /// ... in 64 bits, as the game divides them (its own divide, HwMath.s).
    inline void crossings64(const std::int16_t *items, int count, std::int16_t *out)
    {
        for (int i = 0; i < count; ++i)
            out[i] = crossing<std::int64_t>(items + 4 * i);
    }
} // namespace dsplamp
