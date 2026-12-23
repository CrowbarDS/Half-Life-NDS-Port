#pragma once

// The DSi's NWRAM B and C: sixteen slots of 32 KB, set out once at boot and
// never moved again (MBK registers):
//
//   B0 the DSP's code      B1-B2 hot code (NwCode.hpp; B3-B4 if it grows)
//                          B3-B7 spare
//   C0 the DSP's data      C1-C3 the world's display list (WorldDraw)
//                          C4-C6 a second list, if one is ever needed
//                          C7    spare
//
// To the ARM9 all of NWRAM is uncached, with the write buffer on (MPU
// region 3): what is written there for a DMA, or before a slot changes
// hands, waits for the buffer to drain (CP15_DrainWriteBuffer), not for a
// cache flush.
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
// The Download Play child does the same on a DSi in DSi mode (its loader
// leaves B and C to the ARM9), for the world's display list alone: it has
// no DSP sound, nor hot code there. All of this is DSi code, out of a DS
// guest's room (HL_TWL_CODE).
//
// The ARM9's slots nothing uses hold a marker the debug overlay checks
// (intact()): that a DSP start leaves them alone.

#include <cstdint>

namespace hlrt::nw
{
    /// Once, early in main(), in DSi mode: the windows and slots set.
    void setUp();
    /// Whether B1-B7 and C1-C7 are the ARM9's.
    bool taken();
    /// Slot `i` (1-7) of B or C, as the ARM9 sees it: nullptr if not taken.
    std::uint32_t *slotB(int i);
    std::uint32_t *slotC(int i);
    /// Slots `first` .. `first + count - 1` of C, one after the other, for
    /// a use of their own (out of the marker's check from then on):
    /// nullptr if not taken.
    std::uint32_t *useC(int first, int count);
    /// ... and of B.
    std::uint32_t *useB(int first, int count);

    /// For the DSP's loader: B0 and C0 to the ARM9 (where to write the
    /// program), or nullptr each if a loader lent them elsewhere.
    bool dspSlotsToArm9(std::uint32_t *&code, std::uint32_t *&data);
    /// ... and to the DSP, as its code and data from address 0 (after the
    /// write buffer has drained).
    bool dspSlotsToDsp();

    /// How many of the ARM9's slots that nothing uses still hold their
    /// marker (-1: none taken; all fourteen unused at first, fewer as the
    /// hot code and a map's list take theirs). DSi mode only.
    int intact();
} // namespace hlrt::nw
