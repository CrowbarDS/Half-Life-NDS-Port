#pragma once

#include <cstdint>

#include "HlHullTrace.hpp"

// The timed work, built as ARM code (kernels.arm.cpp), as the game's is.

/// Words copied one store at a time (the game writes a texture bind or a
/// matrix pull so, between the copies of baked words).
void storeWords(volatile std::uint32_t *to, const std::uint32_t *from, std::uint32_t words);

/// `count` reads, each from another cache line of `base` (`bytes` long, a
/// power of two), in a fixed scattered order: what a walk of a big tree does
/// to memory. Returns their sum, so none is left out.
std::uint32_t scatteredReads(const std::uint8_t *base, std::uint32_t bytes, std::uint32_t count);

/// Every point's contents in the hull; returns a sum of them.
std::uint32_t pointContentsAll(const hldata::Hull &hull, const hldata::fx (*points)[3], int count);

/// Every segment traced through the hull; returns a sum of the fractions.
std::uint32_t traceAll(const hldata::Hull &hull, const hldata::fx (*from)[3], const hldata::fx (*to)[3], int count);
