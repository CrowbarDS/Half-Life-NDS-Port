#pragma once

#include <cstdint>

namespace dsplamp
{
    /// The lamp's whole builder over test_ui's 3000 random surfaces: the
    /// time (timer ticks, BUS_CLOCK) of each kind (ordinary, tiny, long and
    /// thin, on the grid's lines) on each grid (16 texels, the DSi's; 32,
    /// a DS's), and test_ui's hash of everything made.
    struct SurfaceTimes
    {
        std::uint32_t ticks[4][2];
        int count[4][2];
        int surfaces;
        int polygonsOut;
        std::uint32_t words;       ///< read: the surfaces' streams
        std::uint32_t packedWords; ///< made: what would be sent
        std::uint64_t hash;
    };
    void runSurfaces(SurfaceTimes &out);

    /// The DSP's kernels on the ARM9, `times` over: timer ticks.
    std::uint32_t armGrid(const std::int16_t *in, std::int16_t *out, int times);
    std::uint32_t armCross32(const std::int16_t *items, int count, std::int16_t *out, int times);
    std::uint32_t armCross64(const std::int16_t *items, int count, std::int16_t *out, int times);
} // namespace dsplamp
