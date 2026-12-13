#pragma once

#include <cstdint>

#include "HlHullTrace.hpp"

// The timed work, built as ARM code (kernels.arm.cpp), as the game's is,
// and the single kinds of access, in assembly (access.s).

extern "C"
{
    // (Counts in words, or loads for hlChase: a multiple of eight. Each
    // returns its pointer moved on, or the last address read.)
    std::uintptr_t hlChase(std::uintptr_t p, std::uint32_t loads);
    std::uintptr_t hlLoads(std::uintptr_t p, std::uint32_t words);
    std::uintptr_t hlLoadBursts(std::uintptr_t p, std::uint32_t words);
    std::uintptr_t hlStores(std::uintptr_t p, std::uint32_t words);
    std::uintptr_t hlStoreBursts(std::uintptr_t p, std::uint32_t words);
    void hlDrainWriteBuffer();
    /// Data cache bits in 0-7, write buffer bits in 8-15, instruction cache
    /// bits in 16-23: one bit per MPU region.
    std::uint32_t hlRegionBits();
    /// MPU region 3's data cache and write buffer bits (see setNwMode).
    void hlSetRegion3(std::uint32_t cached, std::uint32_t buffered);
}

/// `count` reads, each from another cache line of `base` (`bytes` long, a
/// power of two), in a fixed scattered order: what a walk of a big tree does
/// to memory. Returns their sum, so none is left out.
std::uint32_t scatteredReads(const std::uint8_t *base, std::uint32_t bytes, std::uint32_t count);

/// Every point's contents in the hull; returns a sum of them.
std::uint32_t pointContentsAll(const hldata::Hull &hull, const hldata::fx (*points)[3], int count);

/// Every segment traced through the hull; returns a sum of the fractions.
std::uint32_t traceAll(const hldata::Hull &hull, const hldata::fx (*from)[3], const hldata::fx (*to)[3], int count);
