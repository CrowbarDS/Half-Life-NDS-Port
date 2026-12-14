#include "platform/NwCode.hpp"

#ifndef HLDS_CHILD

#include <cstdio>
#include <cstdlib>
#include <cstring>

#include <nds.h>

#include "Global.hpp"
#include "platform/NwSlots.hpp"

extern "C" const unsigned char hlProgramId[8];
// (The linker's: the program's code, ITCM's, the DSi's own.)
extern "C" char __text_start[], __text_end[], __itcm_start[], __itcm_end[], __arm9i_start__[], __arm9i_end__[];

namespace hlrt::nwcode
{
    namespace
    {
        // nwcode.bin, as tools/nwcode.py writes it.
        struct Head
        {
            char magic[4];
            std::uint32_t version;
            unsigned char program[8];
            std::uint32_t base, imageBytes, functions, patches;
        };
        struct Function
        {
            std::uint32_t main, offset, size;
        };
        struct Patch
        {
            std::uint32_t at, was, now;
        };
        static_assert(sizeof(Head) == 32 && sizeof(Function) == 12 && sizeof(Patch) == 12);
        constexpr std::uint32_t kBase = 0x03748000; // NWRAM B1 (NwSlots.hpp)
        constexpr std::uint32_t kSlot = 32 * 1024;

        // (Read by toMain on a DS too, which finds nothing: in its own memory.)
        const Function *table = nullptr;
        int count = 0;
        std::uint32_t imageBytes = 0;
        const char *offWhy = nullptr;

        /// MPU region 3's instruction cache on. (ARM: the coprocessor is
        /// not to be reached from Thumb.)
        HL_TWL_CODE __attribute__((target("arm"))) void cacheRegion3Code()
        {
            std::uint32_t bits;
            asm volatile("mrc p15, 0, %0, c2, c0, 1" : "=r"(bits));
            asm volatile("mcr p15, 0, %0, c2, c0, 1" : : "r"(bits | (1u << 3)));
        }

        /// Whether `at` is a word the image may change: the program's code
        /// in main memory, ITCM, or the DSi's own.
        HL_TWL_CODE bool patchable(std::uint32_t at)
        {
            auto in = [at](const char *lo, const char *hi) {
                return at >= reinterpret_cast<std::uint32_t>(lo) && at + 4 <= reinterpret_cast<std::uint32_t>(hi);
            };
            return (at & 3) == 0 &&
                   (in(__text_start, __text_end) || in(__itcm_start, __itcm_end) || in(__arm9i_start__, __arm9i_end__));
        }

        HL_TWL_CODE bool startDsi(const char **why)
        {
            if (!nw::taken())
            {
                *why = "NWRAM is not the ARM9's";
                return false;
            }
            std::FILE *f = std::fopen("nitro:/nwcode.bin", "rb");
            if (f == nullptr)
            {
                *why = "no nwcode.bin in the ROM";
                return false;
            }
            std::fseek(f, 0, SEEK_END);
            const long fileBytes = std::ftell(f);
            std::fseek(f, 0, SEEK_SET);
            // (Read into main memory: on a DSi the card's data comes by the
            // ARM7, which has no way into the ARM9's NWRAM.)
            auto *file = static_cast<std::uint8_t *>(fileBytes > 0 ? std::malloc(static_cast<std::size_t>(fileBytes)) : nullptr);
            const bool read = file != nullptr && std::fread(file, 1, static_cast<std::size_t>(fileBytes), f) ==
                                                     static_cast<std::size_t>(fileBytes);
            std::fclose(f);
            auto fail = [&](const char *what) {
                std::free(file);
                *why = what;
                return false;
            };
            if (!read || static_cast<std::size_t>(fileBytes) < sizeof(Head))
                return fail("nwcode.bin could not be read");
            Head head;
            std::memcpy(&head, file, sizeof(head));
            const std::uint32_t image = (head.imageBytes + 3) & ~3u;
            if (std::memcmp(head.magic, "NWC1", 4) != 0 || head.version != 1 || head.base != kBase ||
                head.functions == 0 || head.functions > 4096 || head.patches > 65536 ||
                sizeof(Head) + image + (head.functions + head.patches) * 12u != static_cast<std::uint32_t>(fileBytes))
                return fail("nwcode.bin is not of this kind");
            if (std::memcmp(head.program, hlProgramId, sizeof(head.program)) != 0)
                return fail("nwcode.bin is another program's");
            const int slots = static_cast<int>((head.imageBytes + kSlot - 1) / kSlot);
            std::uint32_t *copies = nw::useB(1, slots);
            if (copies == nullptr || reinterpret_cast<std::uint32_t>(copies) != kBase)
                return fail("not enough of NWRAM B");
            const std::uint8_t *at = file + sizeof(Head);
            const std::uint8_t *code = at;
            at += image;
            auto *functionsIn = reinterpret_cast<const Function *>(at);
            at += head.functions * sizeof(Function);
            auto *patches = reinterpret_cast<const Patch *>(at);
            // The program must be as the image was made for: every word to
            // change still what it was, in a place it may change. Nothing is
            // written otherwise.
            for (std::uint32_t i = 0; i < head.patches; ++i)
                if (!patchable(patches[i].at) || *reinterpret_cast<const std::uint32_t *>(patches[i].at) != patches[i].was)
                    return fail("the program is not as nwcode.bin expects");
            auto *kept = static_cast<Function *>(std::malloc(head.functions * sizeof(Function)));
            if (kept == nullptr)
                return fail("no memory for nwcode's table");
            std::memcpy(kept, functionsIn, head.functions * sizeof(Function));
            // The copies, in NWRAM (uncached: only the write buffer to empty).
            std::memcpy(copies, code, head.imageBytes);
            CP15_DrainWriteBuffer();
            // Then, with nothing else running, the program aimed at them. A
            // function caught half way still runs: its old code is all there
            // but its first two words, and those are only reached by a call.
            const int ime = enterCriticalSection();
            IC_InvalidateAll();
            cacheRegion3Code();
            for (std::uint32_t i = 0; i < head.patches; ++i)
                *reinterpret_cast<std::uint32_t *>(patches[i].at) = patches[i].now;
            DC_FlushAll();
            CP15_DrainWriteBuffer();
            IC_InvalidateAll();
            table = kept;
            count = static_cast<int>(head.functions);
            imageBytes = head.imageBytes;
            leaveCriticalSection(ime);
            std::free(file);
            return true;
        }
    } // namespace

    bool start(const char **why)
    {
        static const char *none = nullptr;
        if (why == nullptr)
            why = &none;
        if (!isDSiMode())
        {
            *why = "not a DSi";
            return false;
        }
        const bool done = startDsi(why);
        offWhy = done ? nullptr : *why;
        return done;
    }

    int functions() { return count; }
    const char *notWhy() { return offWhy; }
    std::uint32_t bytes() { return imageBytes; }

    bool inCopies(std::uint32_t at) { return at - kBase < imageBytes; }

    std::uint32_t toMain(std::uint32_t at)
    {
        const std::uint32_t offset = at - kBase;
        if (offset >= imageBytes || count == 0)
            return at;
        int lo = 0, hi = count;
        while (hi - lo > 1)
        {
            const int mid = (lo + hi) >> 1;
            if (table[mid].offset <= offset)
                lo = mid;
            else
                hi = mid;
        }
        return table[lo].main + (offset - table[lo].offset);
    }
} // namespace hlrt::nwcode

#endif
