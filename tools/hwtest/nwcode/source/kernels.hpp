#pragma once

#include <cstdint>

#include "HlHullTrace.hpp"

// The game code timed, in three copies of one source (kernels.inc): in ITCM
// (kitcm), in main RAM (kmain), and one built to be moved into NWRAM (knw,
// in section nwk). And the region switches (access.s) and the timed call
// (timing.itcm.arm.cpp).

#define HL_KERNELS(ns)                                                                                                 \
    namespace ns                                                                                                       \
    {                                                                                                                  \
        std::uint32_t pointContentsAll(const hldata::Hull &hull, const hldata::fx (*points)[3], int count);            \
        std::uint32_t traceAll(const hldata::Hull &hull, const hldata::fx (*from)[3], const hldata::fx (*to)[3],      \
                               int count);                                                                             \
    }
HL_KERNELS(kitcm)
HL_KERNELS(kmain)
HL_KERNELS(knw)
#undef HL_KERNELS

using CodeEntry = void (*)();

/// Calls `code`, the timer running only around it: bus ticks (33.5 MHz).
/// In ITCM, so nothing else is fetched from memory while it counts.
std::uint32_t timedCall(CodeEntry code);
/// What timedCall counts around nothing.
void emptyCode();

extern "C"
{
    /// The kernels' copy for NWRAM, where the linker put it (main RAM).
    extern const char __start_nwk[], __stop_nwk[];

    void hlDrainWriteBuffer();
    /// Data cache bits in 0-7, write buffer bits in 8-15, instruction cache
    /// bits in 16-23: one bit per MPU region.
    std::uint32_t hlRegionBits();
    /// The instruction and data access permissions, four bits a region.
    std::uint32_t hlCodeAccess();
    std::uint32_t hlDataAccess();
    /// The CP15 control register.
    std::uint32_t hlControl();
    /// MPU region 3's data cache, write buffer and instruction cache bits.
    void hlSetRegion3(std::uint32_t dataCached, std::uint32_t buffered, std::uint32_t codeCached);
}
