// (ARM: the copy's LDM/STM of eight registers, and a call into ARM code.)
#include "kernels.hpp"

void copy32(void *to, const void *from, std::uint32_t bytes)
{
    // One LDM and one STM of eight registers a block, as the compiler is
    // told: the 32 bytes read and the 32 written, and nothing else. The
    // loop is the compiler's.
    using Block = std::uint32_t[8];
    Block *out = static_cast<Block *>(to);
    const Block *in = static_cast<const Block *>(from);
    for (std::uint32_t n = bytes / 32; n != 0; --n, ++out, ++in)
        asm("ldm %[in], {r3-r10}\n\t"
            "stm %[out], {r3-r10}"
            : "=m"(*out)
            : [out] "r"(out), [in] "r"(in), "m"(*in)
            : "r3", "r4", "r5", "r6", "r7", "r8", "r9", "r10");
}

void runChain(const void *code)
{
    reinterpret_cast<void (*)()>(const_cast<void *>(code))();
}
