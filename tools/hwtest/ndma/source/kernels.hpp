#pragma once

#include <cstdint>

// The timed work, built as ARM code (kernels.arm.cpp), as the game's is.

/// Reads of main RAM, each from another cache line of `base` (`bytes` long,
/// a power of two, well over the data cache), eight at a time, for as long
/// as `(*busy & bit) != 0`: the work the CPU gets done while a DMA feeds the
/// geometry engine. Returns how many; their sum goes to `sum`, so that none
/// is left out.
std::uint32_t readsWhileBusy(const std::uint8_t *base, std::uint32_t bytes, const volatile std::uint32_t *busy,
                             std::uint32_t bit, std::uint32_t &sum);

/// The same reads, `count` of them (a multiple of eight), with the same
/// register read every eight as readsWhileBusy: the rate with nothing else
/// on the bus.
std::uint32_t readsCounted(const std::uint8_t *base, std::uint32_t bytes, const volatile std::uint32_t *busy,
                           std::uint32_t count);

/// `words` (a multiple of eight) copied eight registers at a time, as NEA's
/// NEA_VramWrite copies a texture into video memory.
void copyWords8(std::uint32_t *to, const std::uint32_t *from, std::uint32_t words);

/// Every word of `list` written to the geometry FIFO by the CPU, as the
/// game sends its world on a DS.
void cpuFeed(const std::uint32_t *list, std::uint32_t words);
