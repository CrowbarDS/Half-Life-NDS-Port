#include "kernels.hpp"

#include <nds.h>

namespace
{
    // (A line at a time, in an order no prefetch or cache way guesses: an
    // odd multiplier walks every line of a power-of-two span once.)
    inline std::uint32_t nextLine(std::uint32_t line, std::uint32_t lines)
    {
        return (line * 2654435761u + 12345u) & (lines - 1);
    }
} // namespace

std::uint32_t readsWhileBusy(const std::uint8_t *base, std::uint32_t bytes, const volatile std::uint32_t *busy,
                             std::uint32_t bit, std::uint32_t &sum)
{
    const std::uint32_t lines = bytes / 32;
    std::uint32_t total = 0, line = 0, n = 0;
    while ((*busy & bit) != 0)
    {
        for (int i = 0; i < 8; ++i)
        {
            line = nextLine(line, lines);
            total += *reinterpret_cast<const volatile std::uint32_t *>(base + line * 32);
        }
        n += 8;
    }
    sum += total;
    return n;
}

std::uint32_t readsCounted(const std::uint8_t *base, std::uint32_t bytes, const volatile std::uint32_t *busy,
                           std::uint32_t count)
{
    const std::uint32_t lines = bytes / 32;
    std::uint32_t total = 0, line = 0, seen = 0;
    for (std::uint32_t n = 0; n < count; n += 8)
    {
        seen |= *busy;
        for (int i = 0; i < 8; ++i)
        {
            line = nextLine(line, lines);
            total += *reinterpret_cast<const volatile std::uint32_t *>(base + line * 32);
        }
    }
    return total + (seen & 1);
}

void copyWords8(std::uint32_t *to, const std::uint32_t *from, std::uint32_t words)
{
    // One LDM and one STM of eight registers a block, as the compiler is
    // told: the eight words read and the eight written, and nothing else.
    // The loop is the compiler's.
    using Block = std::uint32_t[8];
    for (std::uint32_t i = 0; i < words; i += 8)
    {
        Block *out = reinterpret_cast<Block *>(to + i);
        const Block *in = reinterpret_cast<const Block *>(from + i);
        asm("ldm %[in], {r3-r10}\n\t"
            "stm %[out], {r3-r10}"
            : "=m"(*out)
            : [out] "r"(out), [in] "r"(in), "m"(*in)
            : "r3", "r4", "r5", "r6", "r7", "r8", "r9", "r10");
    }
}

void cpuFeed(const std::uint32_t *list, std::uint32_t words)
{
    for (std::uint32_t i = 0; i < words; ++i)
        GFX_FIFO = list[i];
}
