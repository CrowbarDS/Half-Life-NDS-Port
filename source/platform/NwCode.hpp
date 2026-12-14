#pragma once

// Hot code run from the DSi's NWRAM, beside ITCM: a line of code missed by
// the instruction cache comes from NWRAM in 37 cycles, from main memory in 89
// (tools/hwtest/nwcode, on a DSi). ITCM is full; the next hottest functions
// (tools/nwcode.list) are copied into NWRAM B1 on at boot, and run there.
//
// The copies are made at build time (tools/nwcode.py: the ROM's nwcode.bin,
// for this program alone). At boot, in DSi mode, start() puts them in B1-B2,
// aims the program's ARM calls to them at the copies, and writes at each
// moved function's start a jump to its copy, for the rest: Thumb callers,
// the overlays, the families, calls through an address. A function's
// address stays its own, in main memory: nothing compares any differently.
// MPU region 3 (NWRAM) gets the instruction cache.
//
// A DS, a DSi whose NWRAM a loader lent elsewhere, or a ROM without the file
// (HLDS_NWCODE_OFF=1) runs all of it from main memory, as before.

#include <cstdint>

namespace hlrt::nwcode
{
#ifndef HLDS_CHILD
    /// Once, at boot, after NitroFS is up (DSi mode only). False, nothing
    /// changed, if it could not be done (`why` says).
    bool start(const char **why);
    /// How many functions run from NWRAM, and their bytes (0: none).
    int functions();
    std::uint32_t bytes();
    /// Why none do, for perf.txt (nullptr if they do, or before start).
    const char *notWhy();
    /// An address in the copies: the same place in main memory. Any other:
    /// itself. (Safe in an interrupt: no divide.)
    std::uint32_t toMain(std::uint32_t at);
    /// ... and whether `at` is in the copies.
    bool inCopies(std::uint32_t at);
#else
    inline bool start(const char **) { return false; }
    inline int functions() { return 0; }
    inline std::uint32_t bytes() { return 0; }
    inline const char *notWhy() { return nullptr; }
    inline std::uint32_t toMain(std::uint32_t at) { return at; }
    inline bool inCopies(std::uint32_t) { return false; }
#endif
} // namespace hlrt::nwcode
