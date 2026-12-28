#pragma once

// Zlib streams undone (RFC 1950 and 1951): what the PlayStation 2 disc keeps
// its maps and its smaller archives in (Ps2Disc.hpp).

#include <cstddef>
#include <cstdint>
#include <vector>

namespace hlds
{
    /// The stream at `in` undone into `out`, which must come to exactly `size`
    /// bytes, its sum right. False for anything else: cut short, damaged, or
    /// of another length.
    bool inflateZlib(const std::uint8_t *in, std::size_t bytes, std::size_t size, std::vector<std::uint8_t> &out);
} // namespace hlds
