#pragma once

// The DSi's NWRAM B and C: sixteen slots of 32 KB, set out once at boot and
// never moved again (MBK registers):
//
//   B0 the DSP's code      B1-B7 the ARM9's (code, later)
//   C0 the DSP's data      C1-C7 the ARM9's (the world's list, later)
//
// The DSP program fits B0 and C0 (teak.ld: its stack at data words
// 0-0x4ff, its memory up to byte 0x7fb8), so starting it takes those two
// alone, and what the ARM9 keeps in the others survives a start, a stop and
// the room effects set off and on again. (libnds's loader clears and takes
// all sixteen: DspAudio.cpp loads the program itself.)
//
// A loader may have lent B and C to the ARM7 (nds-bootstrap keeps its card
// cache there) or locked them: then the ARM9 takes none of them, nor B0 and
// C0 for the DSP, and everything runs as it would without them.
//
// Until something uses the ARM9's slots, they hold a marker the debug
// overlay checks (intact()): that a DSP start leaves them alone.

#include <cstdint>

namespace hlrt::nw
{
#ifndef HLDS_CHILD
    /// Once, early in main(), in DSi mode: the windows and slots set.
    void setUp();
    /// Whether B1-B7 and C1-C7 are the ARM9's.
    bool taken();
    /// Slot `i` (1-7) of B or C, as the ARM9 sees it: nullptr if not taken.
    std::uint32_t *slotB(int i);
    std::uint32_t *slotC(int i);

    /// For the DSP's loader: B0 and C0 to the ARM9 (where to write the
    /// program), or nullptr each if a loader lent them elsewhere.
    bool dspSlotsToArm9(std::uint32_t *&code, std::uint32_t *&data);
    /// ... and to the DSP, as its code and data from address 0 (after the
    /// write buffer has drained).
    bool dspSlotsToDsp();

    /// How many of the ARM9's fourteen slots still hold their marker
    /// (-1: none taken). DSi mode only.
    int intact();
#else
    inline void setUp() {}
    inline bool taken() { return false; }
    inline int intact() { return -1; }
#endif
} // namespace hlrt::nw
