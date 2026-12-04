#include "kernels.hpp"

void storeWords(volatile std::uint32_t *to, const std::uint32_t *from, std::uint32_t words)
{
    for (std::uint32_t i = 0; i < words; ++i)
        to[i] = from[i];
}

std::uint32_t scatteredReads(const std::uint8_t *base, std::uint32_t bytes, std::uint32_t count)
{
    // (A line at a time, in an order no prefetch or cache way guesses: an
    // odd multiplier walks every line of a power-of-two span once.)
    const std::uint32_t lines = bytes / 32;
    std::uint32_t sum = 0, line = 0;
    for (std::uint32_t i = 0; i < count; ++i)
    {
        line = (line * 2654435761u + 12345u) & (lines - 1);
        sum += *reinterpret_cast<const volatile std::uint32_t *>(base + line * 32);
    }
    return sum;
}

std::uint32_t pointContentsAll(const hldata::Hull &hull, const hldata::fx (*points)[3], int count)
{
    std::uint32_t sum = 0;
    for (int i = 0; i < count; ++i)
        sum += static_cast<std::uint32_t>(hldata::hullPointContents(hull, hull.root, points[i]));
    return sum;
}

std::uint32_t traceAll(const hldata::Hull &hull, const hldata::fx (*from)[3], const hldata::fx (*to)[3], int count)
{
    std::uint32_t sum = 0;
    for (int i = 0; i < count; ++i)
        sum += static_cast<std::uint32_t>(hldata::traceHull(hull, from[i], to[i]).fraction >> 10);
    return sum;
}
