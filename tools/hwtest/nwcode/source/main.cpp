// The NWRAM code probe: could the DSi's new WRAM (blocks B and C, 32 KB
// slots) hold the ARM9's hot code that ITCM has no room for? ITCM is full;
// what is left runs from main RAM through the 8 KB instruction cache, and
// each miss there costs a line from main RAM. NWRAM is executable (libnds
// gives region 3 code access) but neither cached nor buffered.
//
// On the console, in DSi mode; the emulator's timings are not the console's.
// In CPU cycles: the timer counts the 33.5 MHz bus, four CPU cycles a tick.
//
//  0. As started: clock, MPU bits (both caches, write buffer, access), the
//     control register, MBK registers, B1-B7 and C1-C7 taken.
//  1. Code made at run time, so it runs wherever it is copied (its branches
//     are relative), each cold (both caches emptied) and warm (just run):
//       line chain 2 KB    a branch at the start of each 32-byte line, to the
//                          next: fits the cache; cold minus warm is a miss
//       ARM, Thumb 4 KB    straight code: a cost per instruction
//       scatter 64 KB      a branch on each line to another, in a scattered
//                          order, over 8 times the cache: each line a miss
//       literal 64 KB      the same with a load from its own line (a literal
//                          pool's): a code miss and a data miss
//       stream 64 KB       straight ARM code: lines one after the other
//     in ITCM, main RAM cached and through its uncached mirror, and NWRAM
//     three ways: as libnds leaves it (no cache); with the instruction cache
//     on; with both caches on (data write-back). Then the cost of copying
//     code into NWRAM.
//  2. Game code: the hull's point contents and traces (shared/HlHullTrace.hpp)
//     in three copies of one source -- in ITCM, in main RAM, and one moved
//     into NWRAM (check_nwk.py holds the build to it running on its own) --
//     over one map's hull (nwram_hull.bin at the card's root, made by
//     ../nwram/host/dumphull) in cached main RAM, as the game has it. Warm,
//     cold, and thrashed: 16 KB of other code run from main RAM before each
//     call, as the rest of a frame does to the cache.
//  3. The same while an NDMA feeds the geometry engine from main RAM, as the
//     world's draw does: do misses from NWRAM keep clear of the main bus?
//  4. With the game's DSP program running (it holds B0 and C0; the loader
//     takes all of B and C, and the probe takes B1-B7 and C1-C7 back): parts
//     1 and 2's chains and thrashed traces again, and the DSP still answers.
//
// Results go to the screen and are added to nwcode_probe.txt at the card's
// root after each part, so a halt keeps what came before.

#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <malloc.h>

#include <fat.h>
#include <nds.h>
#include <nds/arm9/tcm_alloc.h>

#include "kernels.hpp"

extern "C"
{
#include "dsp/hl_dsp_proto.h"
}

// The game's DSP program, as the game embeds it (make.sh makes the file);
// without it, part 4 is left out.
#if __has_include("../../../../source/audio/DspProgram.gen.cpp")
#include "../../../../source/audio/DspProgram.gen.cpp"
#else
extern const std::uint32_t hlDspProgramBytes = 0;
alignas(4) extern const std::uint8_t hlDspProgram[4] = {};
#endif

namespace
{
    // ------------------------------------------------------------- the log
    char logText[24576];
    std::size_t logLength = 0, logSaved = 0;
    bool haveCard = false;

    void say(const char *format, ...)
    {
        char line[160];
        va_list args;
        va_start(args, format);
        std::vsnprintf(line, sizeof(line), format, args);
        va_end(args);
        std::printf("%s\n", line);
        const std::size_t n = std::strlen(line);
        if (logLength + n + 2 < sizeof(logText))
        {
            std::memcpy(logText + logLength, line, n);
            logLength += n;
            logText[logLength++] = '\n';
            logText[logLength] = 0;
        }
    }

    const char *cardRoots[] = {"sd:/", "fat:/", "/"};
    const char *cardRoot = nullptr;

    FILE *openOnCard(const char *name, const char *mode)
    {
        for (const char *root : cardRoots)
        {
            char path[64];
            std::snprintf(path, sizeof(path), "%s%s", root, name);
            if (FILE *f = std::fopen(path, mode))
            {
                cardRoot = root;
                return f;
            }
        }
        return nullptr;
    }

    /// What the log holds since the last save, added to the card's file.
    void saveLog()
    {
        if (!haveCard || logSaved == logLength)
            return;
        if (FILE *f = openOnCard("nwcode_probe.txt", "a"))
        {
            std::fwrite(logText + logSaved, 1, logLength - logSaved, f);
            std::fclose(f);
            logSaved = logLength;
        }
    }

    // ------------------------------------------------------------ timing
    std::uint32_t micro(std::uint64_t ticks) { return static_cast<std::uint32_t>(ticks * 1000 / 33514); }

    /// CPU cycles per bus tick: 4 at 133 MHz, 2 at 67.
    std::uint32_t cpuPerTick = 4;
    /// What timedCall counts around nothing.
    std::uint32_t timingCost = 0;

    void measureTimingCost()
    {
        std::uint32_t best = ~0u;
        for (int i = 0; i < 16; ++i)
        {
            const std::uint32_t t = timedCall(emptyCode);
            best = t < best ? t : best;
        }
        timingCost = best;
    }

    /// Ticks as tenths of a CPU cycle for each of `units`.
    std::uint32_t tenthsPer(std::uint32_t ticks, std::uint32_t units)
    {
        ticks = ticks > timingCost ? ticks - timingCost : 0;
        return static_cast<std::uint32_t>(static_cast<std::uint64_t>(ticks) * cpuPerTick * 10 / units);
    }

    /// A count of cycles in tenths, in six characters.
    const char *tenths(std::uint32_t t10, char (&out)[12])
    {
        if (t10 < 10000)
            std::snprintf(out, sizeof(out), "%lu.%lu", static_cast<unsigned long>(t10 / 10),
                          static_cast<unsigned long>(t10 % 10));
        else
            std::snprintf(out, sizeof(out), "%lu", static_cast<unsigned long>(t10 / 10));
        return out;
    }

    // ------------------------------------------------------------- NWRAM
    constexpr std::uint32_t kBBase = 0x03740000, kCBase = 0x03700000;
    constexpr std::uint32_t kSlot = 0x8000;
    // (C1-C2: the code made at run time. C4: the kernels' copy. C5: copies
    // timed.)
    constexpr std::uintptr_t kNwCode = kCBase + 1 * kSlot;
    constexpr std::uintptr_t kNwKernels = kCBase + 4 * kSlot;
    constexpr std::uintptr_t kNwCopy = kCBase + 5 * kSlot;

    /// Region 3 as a setting of its three bits.
    struct Setting
    {
        const char *name;
        bool dataCached, buffered, codeCached;
    };
    constexpr Setting kLibnds{"", false, false, false};
    constexpr Setting kCodeCached{"", false, false, true};
    constexpr Setting kBothCached{"", true, true, true};

    /// Region 3 set so, both caches cleaned and emptied on both sides of the
    /// change, so no line of NWRAM is held across it.
    void setRegion3(const Setting &s)
    {
        const std::uint32_t ime = REG_IME;
        REG_IME = 0;
        DC_FlushAll();
        hlSetRegion3(s.dataCached, s.buffered, s.codeCached);
        DC_FlushAll();
        IC_InvalidateAll();
        REG_IME = ime;
    }

    /// Code just written made ready to run: out of the data cache and the
    /// write buffer, and no stale line of it left in the instruction cache.
    void readyCode()
    {
        DC_FlushAll();
        hlDrainWriteBuffer();
        IC_InvalidateAll();
    }

    void sayStart(int argc, char **argv)
    {
        say("NWRAM code probe -- %s mode", isDSiMode() ? "DSi" : "DS");
        say("path %s", argc > 0 && argv[0] ? argv[0] : "(none)");
        if (!isDSiMode())
        {
            say("(no NWRAM on a DS: the rest is DSi only)");
            return;
        }
        cpuPerTick = (REG_SCFG_CLK & 1) ? 4 : 2;
        const std::uint32_t bits = hlRegionBits();
        say("ARM9 %s MHz, SCFG_CLK %04X", cpuPerTick == 4 ? "133" : "67", REG_SCFG_CLK);
        say("MPU D$ %02lX WB %02lX I$ %02lX", static_cast<unsigned long>(bits & 0xFF),
            static_cast<unsigned long>((bits >> 8) & 0xFF), static_cast<unsigned long>(bits >> 16));
        say("access code %08lX data %08lX", static_cast<unsigned long>(hlCodeAccess()),
            static_cast<unsigned long>(hlDataAccess()));
        const std::uint32_t control = hlControl();
        say("control %08lX (%s replacement)", static_cast<unsigned long>(control),
            (control & BIT(14)) ? "round-robin" : "random");
        say("region3 %08lX", static_cast<unsigned long>(CP15_GetRegion3()));
        say("SCFG_EXT %08lX MBK %s", static_cast<unsigned long>(REG_SCFG_EXT),
            nwramIsAvailable() ? "open" : "LOCKED");
        say("MBK678 %08lX %08lX %08lX", static_cast<unsigned long>(REG_MBK6), static_cast<unsigned long>(REG_MBK7),
            static_cast<unsigned long>(REG_MBK8));
        say("DSP program %lu bytes", static_cast<unsigned long>(hlDspProgramBytes));
    }

    /// B1-B7 and C1-C7 to the ARM9, each at its own 32 KB of a 256 KB window,
    /// and tried. True if all fourteen hold what is written.
    bool takeSlots()
    {
        if (!nwramIsAvailable())
            return false;
        char refused[40] = "";
        for (int i = 1; i < 8; ++i)
        {
            if (nwramMapWramBSlot(i, NWRAM_B_SLOT_MASTER_ARM9, i, true) < 0)
                std::snprintf(refused + std::strlen(refused), sizeof(refused) - std::strlen(refused), " B%d", i);
            if (nwramMapWramCSlot(i, NWRAM_C_SLOT_MASTER_ARM9, i, true) < 0)
                std::snprintf(refused + std::strlen(refused), sizeof(refused) - std::strlen(refused), " C%d", i);
        }
        nwramSetBlockMapping(NWRAM_BLOCK_B, kBBase, 0x40000, NWRAM_BLOCK_IMAGE_SIZE_256K);
        nwramSetBlockMapping(NWRAM_BLOCK_C, kCBase, 0x40000, NWRAM_BLOCK_IMAGE_SIZE_256K);
        bool all = true;
        char mask[24];
        for (int pass = 0; pass < 2; ++pass)
        {
            const std::uint32_t base = pass == 0 ? kBBase : kCBase;
            for (int i = 1; i < 8; ++i)
            {
                volatile std::uint32_t *w = reinterpret_cast<volatile std::uint32_t *>(base + i * kSlot);
                for (std::uint32_t k = 0; k < kSlot / 4; k += 97)
                    w[k] = 0x5A000000u ^ (base + i * kSlot + k * 4);
                bool ok = true;
                for (std::uint32_t k = 0; k < kSlot / 4; k += 97)
                    ok = ok && w[k] == (0x5A000000u ^ (base + i * kSlot + k * 4));
                all = all && ok;
                mask[i - 1] = ok ? '1' + i - 1 : '-';
            }
            mask[7] = 0;
            say("%s slots back: %s", pass == 0 ? "B" : "C", mask);
        }
        if (refused[0])
            say("refused:%s", refused);
        return all;
    }

    // ------------------------------------------- 1. code made at run time
    constexpr std::uint32_t kArmNop = 0xE1A00000;    // mov r0, r0
    constexpr std::uint32_t kArmReturn = 0xE12FFF1E; // bx lr
    constexpr std::uint32_t kArmLiteral = 0xE59F1010; // ldr r1, [pc, #16]: the line's word 6
    constexpr std::uint16_t kThumbNop = 0x46C0;      // mov r8, r8
    constexpr std::uint16_t kThumbReturn = 0x4770;   // bx lr

    /// B from byte `from` to byte `to` of the same body.
    std::uint32_t armBranch(std::uint32_t from, std::uint32_t to)
    {
        const std::int32_t words = (static_cast<std::int32_t>(to) - static_cast<std::int32_t>(from + 8)) / 4;
        return 0xEA000000u | (static_cast<std::uint32_t>(words) & 0xFFFFFF);
    }

    enum Body
    {
        kLines,
        kArm,
        kThumb,
        kScatter,
        kLiteral,
        kStream,
        kBodies
    };

    struct BodyInfo
    {
        const char *name;
        const char *unit;
        std::uint32_t bytes, units;
        bool thumb;
    };
    const BodyInfo bodies[kBodies] = {
        {"line chain 2 KB", "line", 2048, 64, false},     {"ARM straight 4 KB", "instr", 4096, 1024, false},
        {"Thumb straight 4 KB", "instr", 4096, 2048, true}, {"scatter 64 KB", "line", 65536, 2048, false},
        {"literal 64 KB", "line", 65536, 2048, false},     {"stream 64 KB", "line", 65536, 2048, false},
    };

    /// The next line of a scattered walk over `lines` (a power of two): an
    /// odd multiplier, 1 more than a multiple of 4, and an odd step visit
    /// every line once before coming back to 0.
    std::uint32_t scatterNext(std::uint32_t line, std::uint32_t lines)
    {
        return (line * 2654435761u + 12345u) & (lines - 1);
    }

    /// A body written at `w`; it runs from wherever it is copied.
    void makeBody(Body b, std::uint32_t *w)
    {
        const BodyInfo &info = bodies[b];
        const std::uint32_t words = info.bytes / 4, lines = info.bytes / 32;
        if (b == kThumb)
        {
            auto *h = reinterpret_cast<std::uint16_t *>(w);
            for (std::uint32_t i = 0; i < info.bytes / 2; ++i)
                h[i] = kThumbNop;
            h[info.bytes / 2 - 1] = kThumbReturn;
            return;
        }
        for (std::uint32_t i = 0; i < words; ++i)
            w[i] = kArmNop;
        if (b == kArm || b == kStream)
        {
            w[words - 1] = kArmReturn;
            return;
        }
        // A chain: line 0 first, each line's branch to the next, the last
        // line's a return.
        const bool literal = b == kLiteral;
        const std::uint32_t at = literal ? 1 : 0; // (the branch's word in its line)
        std::uint32_t line = 0;
        for (std::uint32_t i = 0; i < lines; ++i)
        {
            const std::uint32_t next = b == kLines ? line + 1 : scatterNext(line, lines);
            std::uint32_t *l = w + line * 8;
            if (literal)
            {
                l[0] = kArmLiteral;
                l[6] = line;
            }
            l[at] = i + 1 < lines ? armBranch(line * 32 + at * 4, next * 32) : kArmReturn;
            line = next;
        }
    }

    /// Where code runs: written through `write`, run at `run` (the same
    /// memory, maybe through a mirror), at most `room` bytes.
    struct Place
    {
        const char *name;
        std::uintptr_t write, run;
        std::uint32_t room;
        Setting region3;
    };

    std::uint32_t *staging = nullptr;   // (64 KB of main RAM: bodies made here)
    std::uint32_t *mainCode = nullptr;  // (64 KB of main RAM: code run there)
    std::uint32_t *thrashCode = nullptr; // (16 KB of main RAM: the other code)
    void *itcmCode = nullptr;
    std::uint32_t itcmRoom = 0;
    constexpr std::uint32_t kThrashBytes = 16384;

    /// A body copied into a place and made ready, region 3 set first.
    void putBody(const Place &p, Body b)
    {
        setRegion3(p.region3);
        makeBody(b, staging);
        std::memcpy(reinterpret_cast<void *>(p.write), staging, bodies[b].bytes);
        readyCode();
    }

    /// A body's run, the least of four, in tenths of a cycle a unit. Cold:
    /// both caches emptied first. Interrupts off throughout.
    std::uint32_t timeBody(const Place &p, Body b, bool warm)
    {
        const CodeEntry code = reinterpret_cast<CodeEntry>(p.run | (bodies[b].thumb ? 1 : 0));
        std::uint32_t best = ~0u;
        for (int run = 0; run < 4; ++run)
        {
            const std::uint32_t ime = REG_IME;
            REG_IME = 0;
            if (warm)
                code();
            else
            {
                DC_FlushAll();
                IC_InvalidateAll();
            }
            const std::uint32_t t = timedCall(code);
            REG_IME = ime;
            best = t < best ? t : best;
        }
        return tenthsPer(best, bodies[b].units);
    }

    Place places[6];
    int placeCount = 0;

    void makePlaces()
    {
        placeCount = 0;
        if (itcmCode)
            places[placeCount++] = {"ITCM", reinterpret_cast<std::uintptr_t>(itcmCode),
                                    reinterpret_cast<std::uintptr_t>(itcmCode), itcmRoom, kLibnds};
        const auto main = reinterpret_cast<std::uintptr_t>(mainCode);
        places[placeCount++] = {"RAM$", main, main, 65536, kLibnds};
        places[placeCount++] = {"RAMun", main, reinterpret_cast<std::uintptr_t>(memUncached(mainCode)), 65536,
                                kLibnds};
        places[placeCount++] = {"NW", kNwCode, kNwCode, 65536, kLibnds};
        places[placeCount++] = {"NW I$", kNwCode, kNwCode, 65536, kCodeCached};
        places[placeCount++] = {"NW ID$", kNwCode, kNwCode, 65536, kBothCached};
    }

    void timeBodies(const Body *which, int count)
    {
        for (int k = 0; k < count; ++k)
        {
            const Body b = which[k];
            say("-- %s, cycles/%s", bodies[b].name, bodies[b].unit);
            say(b == kLines ? "%-7s%7s%7s%7s" : "%-7s%7s%7s", "", "cold", "warm", "miss");
            for (int i = 0; i < placeCount; ++i)
            {
                const Place &p = places[i];
                if (bodies[b].bytes > p.room)
                {
                    say("%-7s%7s%7s", p.name, "-", "-");
                    continue;
                }
                putBody(p, b);
                const std::uint32_t cold = timeBody(p, b, false), warm = timeBody(p, b, true);
                char c[12], w[12], m[12];
                if (b == kLines)
                    say("%-7s%7s%7s%7s", p.name, tenths(cold, c), tenths(warm, w),
                        tenths(cold > warm ? cold - warm : 0, m));
                else
                    say("%-7s%7s%7s", p.name, tenths(cold, c), tenths(warm, w));
            }
            setRegion3(kLibnds);
            saveLog();
        }
    }

    /// What copying code into NWRAM costs, a byte: a 16 KB body from main
    /// RAM (cold), copied and made ready to run.
    void timeCopies()
    {
        struct Copy
        {
            const char *name;
            std::uintptr_t to;
            Setting region3;
        };
        const Copy copies[] = {
            {"to RAM$", reinterpret_cast<std::uintptr_t>(mainCode), kLibnds},
            {"to NW", kNwCopy, kLibnds},
            {"to NW WB", kNwCopy, {"", false, true, false}},
            {"to NW ID$", kNwCopy, kBothCached},
        };
        constexpr std::uint32_t kBytes = 16384;
        makeBody(kScatter, staging); // (anything)
        say("-- copy 16 KB of code, cycles/byte");
        say("%-10s%7s%7s", "", "copy", "ready");
        for (const Copy &c : copies)
        {
            setRegion3(c.region3);
            std::uint32_t bestCopy = ~0u, bestReady = ~0u;
            for (int run = 0; run < 4; ++run)
            {
                DC_FlushAll();
                const std::uint32_t ime = REG_IME;
                REG_IME = 0;
                cpuStartTiming(0);
                std::memcpy(reinterpret_cast<void *>(c.to), staging, kBytes);
                const std::uint32_t copied = cpuGetTiming();
                // (What running it would want: no line of it held in the data
                // cache or write buffer, none stale in the instruction cache.)
                if (c.region3.dataCached || c.to == reinterpret_cast<std::uintptr_t>(mainCode))
                    DC_FlushRange(reinterpret_cast<void *>(c.to), kBytes);
                hlDrainWriteBuffer();
                IC_InvalidateRange(reinterpret_cast<void *>(c.to), kBytes);
                const std::uint32_t ready = cpuEndTiming();
                REG_IME = ime;
                bestCopy = copied < bestCopy ? copied : bestCopy;
                bestReady = ready - copied < bestReady ? ready - copied : bestReady;
            }
            char a[12], b[12];
            say("%-10s%7s%7s", c.name, tenths(tenthsPer(bestCopy, kBytes), a), tenths(tenthsPer(bestReady, kBytes), b));
        }
        setRegion3(kLibnds);
        const bool same = std::memcmp(reinterpret_cast<const void *>(kNwCopy), staging, kBytes) == 0;
        say("copies whole: %s", same ? "yes" : "NO");
    }

    // ------------------------------------------------- 2. the game's code
    struct HullFile
    {
        char magic[4];
        std::uint32_t planes, clipNodes;
        std::int32_t standing, crouched, large;
        std::int32_t mins[3], maxs[3];
    };

    constexpr int kPoints = 4096, kMoves = 1024;
    constexpr int kThrashedPoints = 512, kThrashedMoves = 256;
    hldata::fx points[kPoints][3];
    hldata::fx moveFrom[kMoves][3], moveTo[kMoves][3];
    std::uint8_t *hullBlob = nullptr;
    hldata::Hull hull;

    bool loadHull()
    {
        FILE *f = openOnCard("nwram_hull.bin", "rb");
        if (!f)
        {
            say("-- no nwram_hull.bin: no game code timed");
            return false;
        }
        std::fseek(f, 0, SEEK_END);
        const long size = std::ftell(f);
        std::fseek(f, 0, SEEK_SET);
        hullBlob = static_cast<std::uint8_t *>(memalign(32, (size + 31) & ~31L));
        const bool read = hullBlob && std::fread(hullBlob, 1, size, f) == static_cast<std::size_t>(size);
        std::fclose(f);
        HullFile h;
        if (!read || size < static_cast<long>(sizeof(h)))
        {
            say("-- nwram_hull.bin unreadable");
            return false;
        }
        std::memcpy(&h, hullBlob, sizeof(h));
        if (std::memcmp(h.magic, "NWHL", 4) != 0)
        {
            say("-- nwram_hull.bin is not the probe's");
            return false;
        }
        const std::uint8_t *planes = hullBlob + sizeof(HullFile);
        const std::uint8_t *types = planes + h.planes * sizeof(hldata::Plane);
        const std::uint8_t *nodes = types + ((h.planes + 3) & ~3u);
        hull.planes = reinterpret_cast<const hldata::Plane *>(planes);
        hull.planeTypes = types;
        hull.nodes = reinterpret_cast<const hldata::ClipNode *>(nodes);
        hull.root = h.standing;

        std::uint32_t seed = 7;
        auto next = [&seed](std::int32_t lo, std::int32_t hi) {
            seed = seed * 1103515245u + 12345u;
            return lo + static_cast<std::int32_t>((seed >> 8) % static_cast<std::uint32_t>(hi - lo + 1));
        };
        for (int i = 0; i < kPoints; ++i)
            for (int a = 0; a < 3; ++a)
                points[i][a] = next(h.mins[a], h.maxs[a]) << 12;
        for (int i = 0; i < kMoves; ++i)
            for (int a = 0; a < 3; ++a)
            {
                const std::int32_t from = next(h.mins[a], h.maxs[a]);
                moveFrom[i][a] = from << 12;
                moveTo[i][a] = (from + next(-256, 256)) << 12;
            }
        say("hull %lu planes %lu nodes", static_cast<unsigned long>(h.planes),
            static_cast<unsigned long>(h.clipNodes));
        return true;
    }

    using PointsFn = std::uint32_t (*)(const hldata::Hull &, const hldata::fx (*)[3], int);
    using TraceFn = std::uint32_t (*)(const hldata::Hull &, const hldata::fx (*)[3], const hldata::fx (*)[3], int);

    /// Where a function of the kernels' NWRAM copy is, once moved there.
    template <class F> F moved(F f)
    {
        const auto offset = reinterpret_cast<std::uintptr_t>(f) - reinterpret_cast<std::uintptr_t>(__start_nwk);
        return reinterpret_cast<F>(kNwKernels + offset);
    }

    struct Kernels
    {
        const char *name;
        PointsFn points;
        TraceFn trace;
        Setting region3;
    };
    Kernels kernelSets[5];
    int kernelCount = 0;

    void makeKernels()
    {
        const std::uint32_t bytes = static_cast<std::uint32_t>(__stop_nwk - __start_nwk);
        setRegion3(kLibnds);
        std::memcpy(reinterpret_cast<void *>(kNwKernels), __start_nwk, bytes);
        readyCode();
        kernelCount = 0;
        kernelSets[kernelCount++] = {"ITCM", kitcm::pointContentsAll, kitcm::traceAll, kLibnds};
        kernelSets[kernelCount++] = {"RAM", kmain::pointContentsAll, kmain::traceAll, kLibnds};
        kernelSets[kernelCount++] = {"NW", moved(knw::pointContentsAll), moved(knw::traceAll), kLibnds};
        kernelSets[kernelCount++] = {"NW I$", moved(knw::pointContentsAll), moved(knw::traceAll), kCodeCached};
        kernelSets[kernelCount++] = {"NW ID$", moved(knw::pointContentsAll), moved(knw::traceAll), kBothCached};
    }

    // (The list for part 3, kept going while thrashed kernels run.)
    void keepListGoing();
    bool listKept = false;

    /// `count` calls of one kernel, `thrashed`: the other code run before
    /// each. Ticks, the baseline (the other code alone) taken off.
    std::uint32_t timeThrashed(const Kernels &k, bool trace, int count, std::uint32_t &sum)
    {
        const CodeEntry thrash = reinterpret_cast<CodeEntry>(thrashCode);
        const std::uint32_t ime = REG_IME;
        REG_IME = 0;
        cpuStartTiming(0);
        for (int i = 0; i < count; ++i)
        {
            if (listKept)
                keepListGoing();
            thrash();
        }
        const std::uint32_t alone = cpuEndTiming();
        cpuStartTiming(0);
        for (int i = 0; i < count; ++i)
        {
            if (listKept)
                keepListGoing();
            thrash();
            sum += trace ? k.trace(hull, moveFrom + i, moveTo + i, 1) : k.points(hull, points + i, 1);
        }
        const std::uint32_t both = cpuEndTiming();
        REG_IME = ime;
        return both > alone ? both - alone : 0;
    }

    /// A whole batch: warm (run once before) or cold (both caches emptied).
    std::uint32_t timeBatch(const Kernels &k, bool trace, bool warm, std::uint32_t &sum)
    {
        const std::uint32_t ime = REG_IME;
        REG_IME = 0;
        if (warm)
            trace ? k.trace(hull, moveFrom, moveTo, kMoves) : k.points(hull, points, kPoints);
        else
        {
            DC_FlushAll();
            IC_InvalidateAll();
        }
        cpuStartTiming(0);
        sum = trace ? k.trace(hull, moveFrom, moveTo, kMoves) : k.points(hull, points, kPoints);
        const std::uint32_t t = cpuEndTiming();
        REG_IME = ime;
        return t;
    }

    /// Cycles a call, in tenths.
    std::uint32_t perCall(std::uint32_t ticks, int calls)
    {
        return static_cast<std::uint32_t>(static_cast<std::uint64_t>(ticks) * cpuPerTick * 10 / calls);
    }

    void timeKernels()
    {
        say("-- 2. hull code, cycles/call");
        say("   (%d points, %d moves; thrashed:", kPoints, kMoves);
        say("   %d / %d, 16 KB of code between)", kThrashedPoints, kThrashedMoves);
        bool same = true;
        std::uint32_t first[6] = {};
        for (int trace = 0; trace < 2; ++trace)
        {
            say("%s%7s%7s%7s", trace ? "moves " : "points", "warm", "cold", "thrash");
            for (int i = 0; i < kernelCount; ++i)
            {
                const Kernels &k = kernelSets[i];
                setRegion3(k.region3);
                std::uint32_t sums[3] = {};
                const std::uint32_t warm = timeBatch(k, trace, true, sums[0]);
                const std::uint32_t cold = timeBatch(k, trace, false, sums[1]);
                const std::uint32_t thrashed =
                    timeThrashed(k, trace, trace ? kThrashedMoves : kThrashedPoints, sums[2]);
                for (int s = 0; s < 3; ++s)
                {
                    if (i == 0)
                        first[trace * 3 + s] = sums[s];
                    else
                        same = same && sums[s] == first[trace * 3 + s];
                }
                const int n = trace ? kMoves : kPoints, m = trace ? kThrashedMoves : kThrashedPoints;
                char a[12], b[12], c[12];
                say("%-6s%7s%7s%7s", k.name, tenths(perCall(warm, n), a), tenths(perCall(cold, n), b),
                    tenths(perCall(thrashed, m), c));
            }
            setRegion3(kLibnds);
            saveLog();
        }
        say("same results: %s", same ? "yes" : "NO");
    }

    // ------------------------------------------- 3. beside a DMA from RAM
    // A long display list that keeps the geometry engine busy and makes no
    // polygons: identity 4x4 matrix multiplies, four to a packed command
    // (the dsp_bus probe's). In main RAM, sent by an NDMA in blocks of 112
    // words, as the world's draw is.
    constexpr int kListWords = 65 * 1008;
    alignas(32) std::uint32_t displayList[kListWords];
    int listWords = 0;

    void buildList()
    {
        int n = 0;
        while (n + 65 <= kListWords)
        {
            displayList[n++] = 0x18181818;
            for (int m = 0; m < 4; ++m)
                for (int i = 0; i < 16; ++i)
                    displayList[n++] = (i % 5 == 0) ? (1u << 12) : 0u;
        }
        listWords = n;
        DC_FlushRange(displayList, sizeof(displayList));
    }

    void startList()
    {
        REG_NDMA_SRC(0) = reinterpret_cast<std::uint32_t>(displayList);
        REG_NDMA_DEST(0) = reinterpret_cast<std::uint32_t>(&GFX_FIFO);
        REG_NDMA_LENGTH(0) = static_cast<std::uint32_t>(listWords);
        REG_NDMA_BLENGTH(0) = 112;
        REG_NDMA_BDELAY(0) = 0;
        REG_NDMA_CR(0) = NDMA_ENABLE | NDMA_START_FIFO | NDMA_SRC_INC | NDMA_DST_FIX;
    }

    bool listBusy() { return REG_NDMA_CR(0) & NDMA_BUSY; }

    void keepListGoing()
    {
        if (!listBusy())
            startList();
    }

    /// Waits for the list (20 ms at most): false if it never ended.
    bool waitList()
    {
        cpuStartTiming(2);
        while (cpuGetTiming() < BUS_CLOCK / 50)
            if (!listBusy())
                return true;
        REG_NDMA_CR(0) = 0;
        return false;
    }

    void setUp3D()
    {
        videoSetMode(MODE_0_3D);
        glInit();
        glViewport(0, 0, 255, 191);
        glClearColor(0, 0, 8, 31);
        glClearPolyID(63);
        glClearDepth(0x7FFF);
        glMatrixMode(GL_PROJECTION);
        glLoadIdentity();
        glMatrixMode(GL_MODELVIEW);
        glLoadIdentity();
    }

    void timeBesideDma()
    {
        setUp3D();
        buildList();
        cpuStartTiming(0);
        startList();
        const bool ended = waitList();
        const std::uint32_t listTicks = cpuEndTiming();
        say("-- 3. beside a list from RAM");
        say("   (%lu KB list: %lu us%s)", static_cast<unsigned long>(listWords * 4 / 1024),
            static_cast<unsigned long>(micro(listTicks)), ended ? "" : ", STUCK");
        if (!ended)
            return;
        say("scatter 64 KB, cycles/line");
        say("%-7s%7s%7s", "", "alone", "dma");
        bool outlasted = true;
        for (int i = 0; i < placeCount; ++i)
        {
            const Place &p = places[i];
            if (p.room < bodies[kScatter].bytes || p.run != p.write)
                continue; // (ITCM: no room; the uncached mirror: not a way to run code)
            putBody(p, kScatter);
            const std::uint32_t alone = timeBody(p, kScatter, false);
            const CodeEntry code = reinterpret_cast<CodeEntry>(p.run);
            std::uint32_t best = ~0u;
            for (int run = 0; run < 4; ++run)
            {
                const std::uint32_t ime = REG_IME;
                REG_IME = 0;
                DC_FlushAll();
                IC_InvalidateAll();
                startList();
                const std::uint32_t t = timedCall(code);
                outlasted = outlasted && listBusy();
                REG_IME = ime;
                waitList();
                best = t < best ? t : best;
            }
            char a[12], b[12];
            say("%-7s%7s%7s", p.name, tenths(alone, a), tenths(tenthsPer(best, bodies[kScatter].units), b));
        }
        setRegion3(kLibnds);
        say("list ran past each: %s", outlasted ? "yes" : "NO");
        saveLog();
        if (!hullBlob)
            return;
        say("thrashed moves, cycles/call");
        say("%-7s%7s%7s", "", "alone", "dma");
        for (int i = 0; i < kernelCount; ++i)
        {
            const Kernels &k = kernelSets[i];
            setRegion3(k.region3);
            std::uint32_t sum = 0;
            const std::uint32_t alone = timeThrashed(k, true, kThrashedMoves, sum);
            listKept = true;
            const std::uint32_t dma = timeThrashed(k, true, kThrashedMoves, sum);
            listKept = false;
            waitList();
            char a[12], b[12];
            say("%-7s%7s%7s", k.name, tenths(perCall(alone, kThrashedMoves), a),
                tenths(perCall(dma, kThrashedMoves), b));
        }
        setRegion3(kLibnds);
        saveLog();
    }

    // -------------------------------------------------- 4. with the DSP
    bool command(std::uint16_t cmd, std::uint16_t a1, std::uint16_t a2, std::uint16_t &answer)
    {
        auto wait = [](bool (*ready)(int), int id) {
            for (int spin = 0; spin < 200000; ++spin)
                if (ready(id))
                    return true;
            return false;
        };
        if (!wait(dspSendDataReady, 1))
            return false;
        dspSendData(1, a1);
        if (!wait(dspSendDataReady, 2))
            return false;
        dspSendData(2, a2);
        if (!wait(dspSendDataReady, 0))
            return false;
        dspSendData(0, cmd);
        if (!wait(dspReceiveDataReady, 1))
            return false;
        dspReceiveData(1);
        if (!wait(dspReceiveDataReady, 0))
            return false;
        answer = dspReceiveData(0);
        return true;
    }

    bool dspAnswers()
    {
        std::uint16_t answer = 0;
        return command(HL_DSP_CMD_PING, 0, 0, answer) && answer == HL_DSP_MAGIC;
    }

    void timeWithDsp()
    {
        if (hlDspProgramBytes == 0)
        {
            say("-- 4. no DSP program in this build");
            return;
        }
        if (dspExecuteDefaultTLF(hlDspProgram) != DSP_EXEC_OK)
        {
            say("-- 4. the DSP program did not start");
            return;
        }
        say("-- 4. with the DSP running");
        say("DSP answers: %s", dspAnswers() ? "yes" : "NO");
        say("MBK B %02X %02X C %02X %02X", REG_MBK2[0], REG_MBK2[1], REG_MBK4[0], REG_MBK4[1]);
        // (The loader took all of B and C; B0 and C0 are the program's.)
        if (!takeSlots())
        {
            say("B1-7/C1-7 not ours again: no timings");
            return;
        }
        say("DSP answers: %s", dspAnswers() ? "yes" : "NO");
        saveLog();
        const Body which[] = {kScatter, kLiteral};
        timeBodies(which, 2);
        if (hullBlob)
        {
            makeKernels();
            say("thrashed moves, cycles/call");
            for (int i = 1; i < kernelCount; ++i) // (ITCM: nothing to see)
            {
                const Kernels &k = kernelSets[i];
                setRegion3(k.region3);
                std::uint32_t sum = 0;
                char a[12];
                say("%-7s%7s", k.name, tenths(perCall(timeThrashed(k, true, kThrashedMoves, sum), kThrashedMoves), a));
            }
            setRegion3(kLibnds);
        }
        say("DSP answers: %s", dspAnswers() ? "yes" : "NO");
        saveLog();
        dspPowerOff();
    }
} // namespace

int main(int argc, char **argv)
{
    consoleDemoInit();
    haveCard = fatInitDefault();
    sayStart(argc, argv);
    if (isDSiMode())
    {
        staging = static_cast<std::uint32_t *>(memalign(32, 65536));
        mainCode = static_cast<std::uint32_t *>(memalign(32, 65536));
        thrashCode = static_cast<std::uint32_t *>(memalign(32, kThrashBytes));
        for (std::uint32_t room = 4096; room >= 1024 && !itcmCode; room /= 2)
            if ((itcmCode = itcm_memalign(32, room)) != nullptr)
                itcmRoom = room;
        say("ITCM for code: %lu bytes", static_cast<unsigned long>(itcmRoom));
        if (staging && mainCode && thrashCode && takeSlots())
        {
            measureTimingCost();
            say("timed call alone: %lu ticks", static_cast<unsigned long>(timingCost));
            // (The other code: a 16 KB chain in main RAM, twice the cache.)
            {
                std::uint32_t *w = thrashCode;
                const std::uint32_t lines = kThrashBytes / 32;
                for (std::uint32_t i = 0; i < kThrashBytes / 4; ++i)
                    w[i] = kArmNop;
                std::uint32_t line = 0;
                for (std::uint32_t i = 0; i < lines; ++i)
                {
                    const std::uint32_t next = scatterNext(line, lines);
                    w[line * 8] = i + 1 < lines ? armBranch(line * 32, next * 32) : kArmReturn;
                    line = next;
                }
                readyCode();
            }
            saveLog();
            makePlaces();
            say("-- 1. code made at run time");
            const Body all[] = {kLines, kArm, kThumb, kScatter, kLiteral, kStream};
            timeBodies(all, kBodies);
            timeCopies();
            saveLog();
            if (haveCard && loadHull())
            {
                makeKernels();
                say("nwk %lu bytes, at %08lX", static_cast<unsigned long>(__stop_nwk - __start_nwk),
                    static_cast<unsigned long>(kNwKernels));
                timeKernels();
            }
            saveLog();
            timeBesideDma();
            saveLog();
            timeWithDsp();
            setRegion3(kLibnds);
        }
        else
            say("no memory, or B1-7/C1-7 not ours: no timings");
    }
    say("");
    saveLog();
    if (haveCard)
        say(logSaved == logLength ? "wrote %snwcode_probe.txt" : "could not write %snwcode_probe.txt",
            cardRoot ? cardRoot : "");
    else
        say("no card: nothing written");
    say("done -- START to leave");
    while (true)
    {
        swiWaitForVBlank();
        scanKeys();
        if (keysDown() & KEY_START)
            break;
    }
    return 0;
}
