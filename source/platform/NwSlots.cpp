#include "platform/NwSlots.hpp"

#include <nds.h>

#include "Global.hpp"
#include "HlFullGuest.hpp"

namespace hlrt::nw
{
    namespace
    {
        // The windows the ROM's header gives (MBK7 07C03740, MBK8
        // 07403700): C at 0x03700000, B after it, each 256 KB with its
        // eight slots in order.
        constexpr std::uint32_t kWindowC = 0x03700000;
        constexpr std::uint32_t kWindowB = 0x03740000;
        constexpr std::uint32_t kWindowSize = 256 * 1024;
        constexpr std::uint32_t kSlotSize = NWRAM_BC_SLOT_SIZE;

        // (In the card's game a DS reads this too, through taken(): in its
        // own memory. In the child only a DSi does.)
        HL_FULL_BSS bool taken_;
        HL_FULL_BSS std::uint8_t usedB_, usedC_; // bit i: slot i has a use (no marker)

        // The marker: one word every kilobyte, each its own address.
        constexpr std::uint32_t kStride = 1024 / 4;
        constexpr std::uint32_t kMarker = 0x4e570000u;

        /// Whether slot `i` of B (MBK2-3) or C (MBK4-5) may be the ARM9's:
        /// not locked (MBK9), and off or the ARM9's already -- or the DSP's,
        /// where `dsp` says so (B0 and C0, from an earlier start).
        HL_TWL_CODE bool mayTake(volatile std::uint8_t *mbk, int lockShift, int i, bool dsp)
        {
            if ((REG_MBK9 & (1u << (lockShift + i))) != 0)
                return false;
            const std::uint8_t at = mbk[i];
            const unsigned master = at & 3;
            return (at & NWRAM_BC_SLOT_ENABLE) == 0 || master == 0 || (dsp && master >= 2);
        }

        HL_TWL_CODE void setWindows()
        {
            nwramSetBlockMapping(NWRAM_BLOCK_C, kWindowC, kWindowSize, NWRAM_BLOCK_IMAGE_SIZE_256K);
            nwramSetBlockMapping(NWRAM_BLOCK_B, kWindowB, kWindowSize, NWRAM_BLOCK_IMAGE_SIZE_256K);
        }

        /// MPU region 3's write buffer on. (ARM: the coprocessor is not to
        /// be reached from Thumb.)
        HL_TWL_CODE __attribute__((target("arm"))) void bufferRegion3()
        {
            std::uint32_t buffered;
            asm volatile("mrc p15, 0, %0, c3, c0, 0" : "=r"(buffered));
            asm volatile("mcr p15, 0, %0, c3, c0, 0" : : "r"(buffered | (1u << 3)));
        }

        HL_TWL_CODE void mark(std::uint32_t *slot)
        {
            for (std::uint32_t w = 0; w < kSlotSize / 4; w += kStride)
                slot[w] = kMarker ^ reinterpret_cast<std::uint32_t>(slot + w);
        }

        HL_TWL_CODE bool marked(const std::uint32_t *slot)
        {
            for (std::uint32_t w = 0; w < kSlotSize / 4; w += kStride)
                if (slot[w] != (kMarker ^ reinterpret_cast<std::uint32_t>(slot + w)))
                    return false;
            return true;
        }
    } // namespace

    HL_TWL_CODE void setUp()
    {
        if (!nwramIsAvailable())
            return;
        // (All or none: what uses them is given whole slots, by number.)
        for (int i = 1; i < NWRAM_BC_SLOT_COUNT; ++i)
            if (!mayTake(REG_MBK2, 8, i, false) || !mayTake(REG_MBK4, 16, i, false))
                return;
        setWindows();
        for (int i = 1; i < NWRAM_BC_SLOT_COUNT; ++i)
        {
            if (nwramMapWramBSlot(i, NWRAM_B_SLOT_MASTER_ARM9, i, true) < 0 ||
                nwramMapWramCSlot(i, NWRAM_C_SLOT_MASTER_ARM9, i, true) < 0)
                return;
        }
        // (Read back: a console that ignored the writes has none.)
        if (nwramGetBlockAddress(NWRAM_BLOCK_B) != kWindowB || nwramGetBlockAddress(NWRAM_BLOCK_C) != kWindowC)
            return;
        taken_ = true;
        // Region 3's write buffer on (it is uncached, and stays so: code
        // run from here later reads its literals faster uncached,
        // tools/hwtest/nwcode). Nothing in the region is the ARM9's but
        // NWRAM: the shared WRAM below it is the ARM7's.
        bufferRegion3();
        for (int i = 1; i < NWRAM_BC_SLOT_COUNT; ++i)
        {
            mark(slotB(i));
            mark(slotC(i));
        }
        CP15_DrainWriteBuffer();
        if (intact() != 14)
            taken_ = false;
    }

    bool taken() { return taken_; }

    HL_TWL_CODE std::uint32_t *slotB(int i)
    {
        return taken_ && i > 0 && i < NWRAM_BC_SLOT_COUNT
                   ? reinterpret_cast<std::uint32_t *>(kWindowB + static_cast<std::uint32_t>(i) * kSlotSize)
                   : nullptr;
    }

    HL_TWL_CODE std::uint32_t *slotC(int i)
    {
        return taken_ && i > 0 && i < NWRAM_BC_SLOT_COUNT
                   ? reinterpret_cast<std::uint32_t *>(kWindowC + static_cast<std::uint32_t>(i) * kSlotSize)
                   : nullptr;
    }

    HL_TWL_CODE std::uint32_t *useC(int first, int count)
    {
        if (!taken_ || first < 1 || count < 1 || first + count > NWRAM_BC_SLOT_COUNT)
            return nullptr;
        usedC_ |= static_cast<std::uint8_t>(((1u << count) - 1) << first);
        return slotC(first);
    }

    HL_TWL_CODE std::uint32_t *useB(int first, int count)
    {
        if (!taken_ || first < 1 || count < 1 || first + count > NWRAM_BC_SLOT_COUNT)
            return nullptr;
        usedB_ |= static_cast<std::uint8_t>(((1u << count) - 1) << first);
        return slotB(first);
    }

    HL_TWL_CODE bool dspSlotsToArm9(std::uint32_t *&code, std::uint32_t *&data)
    {
        code = data = nullptr;
        if (!nwramIsAvailable() || !mayTake(REG_MBK2, 8, 0, true) || !mayTake(REG_MBK4, 16, 0, true))
            return false;
        // (Where setUp took nothing the windows are still to be set: the
        // header's may not have been applied.)
        if (!taken_)
            setWindows();
        if (nwramMapWramBSlot(0, NWRAM_B_SLOT_MASTER_ARM9, 0, true) < 0 ||
            nwramMapWramCSlot(0, NWRAM_C_SLOT_MASTER_ARM9, 0, true) < 0)
            return false;
        code = reinterpret_cast<std::uint32_t *>(kWindowB);
        data = reinterpret_cast<std::uint32_t *>(kWindowC);
        return true;
    }

    HL_TWL_CODE bool dspSlotsToDsp()
    {
        return nwramMapWramBSlot(0, NWRAM_B_SLOT_MASTER_DSP_CODE, 0, true) >= 0 &&
               nwramMapWramCSlot(0, NWRAM_C_SLOT_MASTER_DSP_DATA, 0, true) >= 0;
    }

    HL_TWL_CODE int intact()
    {
        if (!taken_)
            return -1;
        int n = 0;
        for (int i = 1; i < NWRAM_BC_SLOT_COUNT; ++i)
            n += ((usedB_ >> i & 1) == 0 && marked(slotB(i)) ? 1 : 0) +
                 ((usedC_ >> i & 1) == 0 && marked(slotC(i)) ? 1 : 0);
        return n;
    }
} // namespace hlrt::nw
