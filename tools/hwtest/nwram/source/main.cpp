// The NWRAM probe, second version: what the DSi's new WRAM (blocks B and C,
// 32 KB slots) could do as data memory for the ARM9, under each setting of
// the MPU region that covers it. On the console, in DSi mode; the emulator's
// timings are not the console's.
//
// libnds sets region 3 (0x03000000, 8 MB: all of NWRAM) up neither cached
// nor buffered, so each store waits for the bus. The first version measured
// only that. This one tries four settings:
//   U   uncached, unbuffered (libnds's)
//   UB  uncached, write buffer on: no flush before a DMA, and stores don't
//       wait (a drain of the buffer before the DMA instead)
//   CT  cached, write-through
//   CB  cached, write-back: a flush before a DMA, as main RAM
//
//  0. As started: clock, MPU bits, SCFG_EXT, MBK registers against the ROM's
//     header, the loader's path. B1-B7 and C1-C7 taken (B0 and C0 are the
//     DSP program's), written and read back.
//  1. Cost of each kind of access, in CPU cycles per word: dependent loads
//     (each a line apart), single loads, 8-word loads, single stores, 8-word
//     stores. In DTCM, main RAM (cached warm, cached cold, uncached) and
//     NWRAM under each setting (warm and cold where it is cached).
//  2. A 1500-triangle list (47 KB) built with the game's memcpy (HwCopy),
//     made ready (flush or drain) and sent to the geometry engine by NDMA,
//     into main RAM and into NWRAM U, UB and CB; its source warm (a 2 KB
//     piece, copied over and over) or cold (a 47 KB list, cache emptied).
//     The engine's polygon count checks that what it got was whole. Then a
//     cold source at 0, 4, 16 and 28 bytes from a cache line (Kuratius).
//  3. The CPU's reads during a send: main RAM a line at a time, then NWRAM
//     loads, alone and while a list goes from main RAM or from NWRAM.
//  4. One map's clip hulls (nwram_hull.bin at the card's root, made by
//     host/dumphull) in main RAM and in NWRAM U and CB: point contents and
//     traces, the same points and moves each time.
//
// Microseconds come from the 33.5 MHz timer. Results go to the screen and are
// added to nwram_probe.txt at the card's root after each part, so a halt keeps
// what came before.

#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <malloc.h>

#include <fat.h>
#include <nds.h>

#include "kernels.hpp"

namespace
{
    // ------------------------------------------------------------- the log
    char logText[16384];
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
        if (FILE *f = openOnCard("nwram_probe.txt", "a"))
        {
            std::fwrite(logText + logSaved, 1, logLength - logSaved, f);
            std::fclose(f);
            logSaved = logLength;
        }
    }

    // ------------------------------------------------------------ timing
    // (Bus ticks, 33.513982 MHz: microseconds are ticks * 1000 / 33514.)
    std::uint32_t micro(std::uint64_t ticks) { return static_cast<std::uint32_t>(ticks * 1000 / 33514); }

    /// CPU cycles per bus tick: 4 at 133 MHz, 2 at 67.
    std::uint32_t cpuPerTick = 4;
    /// What cpuStartTiming and cpuEndTiming take with nothing between.
    std::uint32_t timingCost = 0;

    void measureTimingCost()
    {
        std::uint32_t best = ~0u;
        for (int i = 0; i < 16; ++i)
        {
            cpuStartTiming(0);
            const std::uint32_t t = cpuEndTiming();
            best = t < best ? t : best;
        }
        timingCost = best;
    }

    /// A count of cycles in tenths, in five characters.
    const char *tenths(std::uint32_t t10, char (&out)[12])
    {
        if (t10 < 1000)
            std::snprintf(out, sizeof(out), "%2lu.%lu", static_cast<unsigned long>(t10 / 10),
                          static_cast<unsigned long>(t10 % 10));
        else
            std::snprintf(out, sizeof(out), "%4lu", static_cast<unsigned long>(t10 / 10));
        return out;
    }

    // ------------------------------------------------------------- NWRAM
    constexpr std::uint32_t kBBase = 0x03740000, kCBase = 0x03700000;
    constexpr std::uint32_t kSlot = 0x8000;
    // (B1-B2: the list. B4-B7: the access tests. C1-C7: the hull.)
    constexpr std::uintptr_t kNwList = kBBase + 1 * kSlot;
    constexpr std::uintptr_t kNwBench = kBBase + 4 * kSlot;
    constexpr std::uintptr_t kNwHull = kCBase + 1 * kSlot;

    enum NwMode
    {
        kU,
        kUB,
        kCT,
        kCB
    };
    const char *const nwModeName[] = {"U", "UB", "CT", "CB"};
    NwMode nwMode = kU;

    /// Region 3 set to `mode`, the data cache cleaned and emptied on both
    /// sides of the change, so no line of NWRAM is held across it.
    void setNwMode(NwMode mode)
    {
        const std::uint32_t ime = REG_IME;
        REG_IME = 0;
        DC_FlushAll();
        hlSetRegion3(mode == kCT || mode == kCB, mode == kUB || mode == kCB);
        DC_FlushAll();
        REG_IME = ime;
        nwMode = mode;
    }

    void sayBytes(const char *name, const volatile std::uint8_t *reg, int count, const std::uint8_t *header)
    {
        char line[80];
        int at = std::snprintf(line, sizeof(line), "%s", name);
        bool same = true;
        for (int i = 0; i < count; ++i)
        {
            at += std::snprintf(line + at, sizeof(line) - at, " %02X", reg[i]);
            same = same && reg[i] == header[i];
        }
        say("%s%s", line, same ? "" : " *");
    }

    void sayStart(int argc, char **argv)
    {
        say("NWRAM probe v2 -- %s mode", isDSiMode() ? "DSi" : "DS");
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
        say("region3 %08lX", static_cast<unsigned long>(CP15_GetRegion3()));
        say("SCFG_EXT %08lX MBK %s", static_cast<unsigned long>(REG_SCFG_EXT),
            nwramIsAvailable() ? "open" : "LOCKED");
        // (The header's own settings: what the ROM asked the loader for. *
        // after a line: the loader left something else.)
        const auto &h = *__DSiHeader;
        std::uint8_t b[8], c[8];
        std::memcpy(b, h.global_mbk_setting[1], 4);
        std::memcpy(b + 4, h.global_mbk_setting[2], 4);
        std::memcpy(c, h.global_mbk_setting[3], 4);
        std::memcpy(c + 4, h.global_mbk_setting[4], 4);
        sayBytes("A", REG_MBK1, 4, h.global_mbk_setting[0]);
        sayBytes("B", REG_MBK2, 8, b);
        sayBytes("C", REG_MBK4, 8, c);
        say("MBK678 %08lX %08lX %08lX%s", static_cast<unsigned long>(REG_MBK6), static_cast<unsigned long>(REG_MBK7),
            static_cast<unsigned long>(REG_MBK8),
            REG_MBK6 == h.arm9_mbk_setting[0] && REG_MBK7 == h.arm9_mbk_setting[1] &&
                    REG_MBK8 == h.arm9_mbk_setting[2]
                ? ""
                : " *");
        say("hdr    %08lX %08lX %08lX", static_cast<unsigned long>(h.arm9_mbk_setting[0]),
            static_cast<unsigned long>(h.arm9_mbk_setting[1]), static_cast<unsigned long>(h.arm9_mbk_setting[2]));
        say("MBK9 %08lX hdr %08lX", static_cast<unsigned long>(REG_MBK9),
            static_cast<unsigned long>(h.mbk9_wramcnt_setting));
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
        say("now B1 %02X C1 %02X\n MBK7 %08lX MBK8 %08lX", REG_MBK2[1], REG_MBK4[1],
            static_cast<unsigned long>(REG_MBK7), static_cast<unsigned long>(REG_MBK8));
        return all;
    }

    // ------------------------------------------- 1. the cost of an access
    constexpr std::uint32_t kWarmBytes = 2048; // (half the data cache)
    constexpr std::uint32_t kColdBytes = 65536;
    // (1 KB only: the stacks share DTCM.)
    constexpr std::uint32_t kDtcmBytes = 1024;
    alignas(32) DTCM_BSS std::uint32_t dtcmBench[kDtcmBytes / 4];
    std::uint8_t *mainBench = nullptr;

    /// A chain over `bytes` (a power of two) from `base`: the first word of
    /// each line holds the address of the next, in a scattered order that
    /// visits every line once before it comes round again.
    void makeChain(std::uintptr_t base, std::uint32_t bytes)
    {
        const std::uint32_t lines = bytes / 32;
        std::uint32_t line = 0;
        for (std::uint32_t i = 0; i < lines; ++i)
        {
            const std::uint32_t next = (line * 2654435761u + 12345u) & (lines - 1);
            *reinterpret_cast<std::uint32_t *>(base + line * 32) = base + next * 32;
            line = next;
        }
    }

    struct Place
    {
        const char *name;
        std::uintptr_t base;
        bool warm;          // run once before it is timed; else the cache emptied first
        int mode;           // an NwMode for NWRAM, else -1
        std::uint32_t bytes = 0; // 0: 2 KB warm, 64 KB cold
    };

    enum Kind
    {
        kChase,
        kLoad,
        kLoadBurst,
        kStore,
        kStoreBurst
    };

    /// One kind of access over a place, the least of four runs, in tenths of
    /// a cycle per word (or per load).
    std::uint32_t accessCost(const Place &p, Kind kind)
    {
        const std::uint32_t bytes = p.bytes ? p.bytes : p.warm ? kWarmBytes : kColdBytes;
        // (Warm: 2 KB gone over 8 times, the same words in all. Cold: 64 KB once.)
        const int rounds = p.warm ? static_cast<int>(kWarmBytes * 8 / bytes) : 1;
        const std::uint32_t words = bytes / 4;
        const std::uint32_t loads = kind == kChase ? (p.warm ? kWarmBytes / 32 * 16 : bytes / 32) : 0;
        const std::uint32_t count = kind == kChase ? loads : words * rounds;
        if (kind == kChase)
        {
            makeChain(p.base, bytes);
            DC_FlushAll();
        }
        std::uint32_t best = ~0u;
        for (int run = 0; run < 4; ++run)
        {
            if (p.warm)
                hlLoads(p.base, words); // (stores don't fill lines: loads do)
            else
                DC_FlushAll();
            const std::uint32_t ime = REG_IME;
            REG_IME = 0;
            cpuStartTiming(0);
            switch (kind)
            {
            case kChase:
                hlChase(p.base, loads);
                break;
            case kLoad:
                for (int r = 0; r < rounds; ++r)
                    hlLoads(p.base, words);
                break;
            case kLoadBurst:
                for (int r = 0; r < rounds; ++r)
                    hlLoadBursts(p.base, words);
                break;
            case kStore:
                for (int r = 0; r < rounds; ++r)
                    hlStores(p.base, words);
                break;
            case kStoreBurst:
                for (int r = 0; r < rounds; ++r)
                    hlStoreBursts(p.base, words);
                break;
            }
            // (Stores still in the write buffer count: they are owed.)
            hlDrainWriteBuffer();
            const std::uint32_t t = cpuEndTiming();
            REG_IME = ime;
            best = t < best ? t : best;
        }
        best = best > timingCost ? best - timingCost : 0;
        return static_cast<std::uint32_t>(static_cast<std::uint64_t>(best) * cpuPerTick * 10 / count);
    }

    void timeAccesses()
    {
        const std::uintptr_t mainCached = reinterpret_cast<std::uintptr_t>(mainBench);
        const std::uintptr_t mainUncached = reinterpret_cast<std::uintptr_t>(memUncached(mainBench));
        const Place places[] = {
            {"DTCM", reinterpret_cast<std::uintptr_t>(dtcmBench), true, -1, kDtcmBytes},
            {"RAM$w", mainCached, true, -1},
            {"RAM$c", mainCached, false, -1},
            {"RAMun", mainUncached, false, -1},
            {"NW U", kNwBench, false, kU},
            {"NW UB", kNwBench, false, kUB},
            {"NWCTw", kNwBench, true, kCT},
            {"NWCTc", kNwBench, false, kCT},
            {"NWCBw", kNwBench, true, kCB},
            {"NWCBc", kNwBench, false, kCB},
        };
        say("-- 1. cycles per word (chase:");
        say("   per load, a line apart)");
        say("%-6s%5s%5s%5s%5s%5s", "", "chase", "ldr", "ldm8", "str", "stm8");
        for (const Place &p : places)
        {
            setNwMode(p.mode < 0 ? kU : static_cast<NwMode>(p.mode));
            char v[5][12];
            for (int k = 0; k < 5; ++k)
                tenths(accessCost(p, static_cast<Kind>(k)), v[k]);
            say("%-6s%5s%5s%5s%5s%5s", p.name, v[0], v[1], v[2], v[3], v[4]);
        }
        setNwMode(kU);
        say("(w: warm 2 KB x8, c: cold 64 KB)");
    }

    // -------------------------------------------------- 2. geometry lists
    constexpr int kTris = 1500;
    constexpr std::uint32_t kWords = kTris * 8;
    constexpr std::uint32_t kPieceWords = 512; // 2 KB, 64 triangles
    // (Room for a source up to 28 bytes past a line.)
    alignas(32) std::uint32_t coldSource[kWords + 8];
    alignas(32) std::uint32_t warmPiece[kPieceWords];
    alignas(32) std::uint32_t mainList[kWords];
    // (The CPU's reads during a DMA: a span of main RAM well over the cache.)
    constexpr std::uint32_t kReadSpan = 512 * 1024;
    std::uint8_t *readSpan = nullptr;

    void makeList(std::uint32_t *w, std::uint32_t tris)
    {
        std::uint32_t seed = 1;
        for (std::uint32_t t = 0; t < tris; ++t)
        {
            seed = seed * 1103515245u + 12345u;
            const int x = static_cast<int>((seed >> 8) & 0x7FF) - 0x400; // v16: 1.3.12, within -0.25..0.25
            const int y = static_cast<int>((seed >> 19) & 0x7FF) - 0x400;
            *w++ = FIFO_COMMAND_PACK(FIFO_BEGIN, FIFO_VERTEX16, FIFO_VERTEX16, FIFO_VERTEX16);
            *w++ = GL_TRIANGLES;
            *w++ = VERTEX_PACK(x, y);
            *w++ = 0;
            *w++ = VERTEX_PACK(x + 0x80, y);
            *w++ = 0;
            *w++ = VERTEX_PACK(x, y + 0x80);
            *w++ = 0;
        }
    }

    void startList(const std::uint32_t *from, std::uint32_t words)
    {
        REG_NDMA_SRC(0) = reinterpret_cast<std::uint32_t>(from);
        REG_NDMA_DEST(0) = reinterpret_cast<std::uint32_t>(&GFX_FIFO);
        REG_NDMA_LENGTH(0) = words;
        REG_NDMA_BLENGTH(0) = 16; // (as the game: WorldDrawEmit.arm.cpp)
        REG_NDMA_CR(0) = NDMA_ENABLE | NDMA_START_FIFO | NDMA_SRC_INC | NDMA_DST_FIX;
    }

    void waitList()
    {
        while (ndmaBusy(0))
        {
        }
        while (GFX_STATUS & BIT(27))
        {
        }
    }

    /// Where a list is built: main RAM, or NWRAM under a setting.
    struct Target
    {
        const char *name;
        std::uint32_t *list;
        int mode; // an NwMode, or -1 for main RAM
    };

    /// What a list needs before a DMA reads it: a flush where the cache may
    /// hold it, a drain where the write buffer may.
    void makeReady(const Target &t)
    {
        if (t.mode < 0 || t.mode == kCT || t.mode == kCB)
            DC_FlushRange(t.list, kWords * 4);
        else if (t.mode == kUB)
            hlDrainWriteBuffer();
    }

    struct ListTimes
    {
        std::uint64_t build = 0, ready = 0, send = 0;
        std::uint32_t polys = ~0u;
    };

    /// One frame's list built from `from` (null: the warm piece, over and
    /// over), made ready, sent and waited for.
    void oneList(const Target &t, const std::uint32_t *from, ListTimes &times)
    {
        if (from)
            DC_FlushAll(); // (a cold source)
        cpuStartTiming(0);
        if (from)
            std::memcpy(t.list, from, kWords * 4);
        else
        {
            std::uint32_t done = 0;
            while (done < kWords)
            {
                const std::uint32_t n = kWords - done < kPieceWords ? kWords - done : kPieceWords;
                std::memcpy(t.list + done, warmPiece, n * 4);
                done += n;
            }
        }
        const std::uint32_t built = cpuGetTiming();
        makeReady(t);
        const std::uint32_t ready = cpuGetTiming();
        startList(t.list, kWords);
        waitList();
        const std::uint32_t sent = cpuEndTiming();
        times.build += built;
        times.ready += ready - built;
        times.send += sent - ready;
        const std::uint32_t polys = GFX_POLYGON_RAM_USAGE;
        times.polys = polys < times.polys ? polys : times.polys;
        glFlush(0);
        swiWaitForVBlank();
    }

    void setUp3D()
    {
        videoSetMode(MODE_0_3D);
        glInit();
        glClearColor(0, 0, 0, 31);
        glClearPolyID(63);
        glClearDepth(0x7FFF);
        glViewport(0, 0, 255, 191);
        glMatrixMode(GL_PROJECTION);
        glLoadIdentity();
        glMatrixMode(GL_MODELVIEW);
        glLoadIdentity();
        glPolyFmt(POLY_ALPHA(31) | POLY_CULL_NONE);
        glColor3b(255, 255, 255);
    }

    constexpr int kFrames = 60;

    void timeLists()
    {
        makeList(coldSource, kTris);
        makeList(warmPiece, kPieceWords / 8);
        auto *nwList = reinterpret_cast<std::uint32_t *>(kNwList);
        const Target targets[] = {
            {"RAM", mainList, -1},
            {"NW U", nwList, kU},
            {"NW UB", nwList, kUB},
            {"NW CB", nwList, kCB},
        };
        say("-- 2. list %d tris %lu KB, us/frame", kTris, static_cast<unsigned long>(kWords * 4 / 1024));
        say("   (%d frames; src w 2 KB, c cold)", kFrames);
        say("%-8s%6s%6s%6s%5s", "", "build", "ready", "sent", "poly");
        for (const Target &t : targets)
            for (int cold = 0; cold < 2; ++cold)
            {
                setNwMode(t.mode < 0 ? kU : static_cast<NwMode>(t.mode));
                ListTimes times;
                for (int f = 0; f < kFrames; ++f)
                    oneList(t, cold ? coldSource : nullptr, times);
                char name[12];
                std::snprintf(name, sizeof(name), "%s %c", t.name, cold ? 'c' : 'w');
                say("%-8s%6lu%6lu%6lu%5lu", name, static_cast<unsigned long>(micro(times.build) / kFrames),
                    static_cast<unsigned long>(micro(times.ready) / kFrames),
                    static_cast<unsigned long>(micro(times.send) / kFrames),
                    static_cast<unsigned long>(times.polys));
            }
        setNwMode(kU);

        // (Kuratius: a source that starts on a cache line copies faster. The
        // list itself stays word-aligned, as the GX needs.)
        say("-- cold source off a line: build");
        say("%-6s%8s%8s", "off", "RAM", "NW UB");
        const std::uint32_t offsets[] = {0, 4, 16, 28};
        for (const std::uint32_t off : offsets)
        {
            std::uint32_t *from = coldSource + off / 4;
            makeList(from, kTris);
            std::uint32_t us[2];
            for (int nw = 0; nw < 2; ++nw)
            {
                const Target &t = nw ? targets[2] : targets[0];
                setNwMode(nw ? kUB : kU);
                ListTimes times;
                for (int f = 0; f < kFrames; ++f)
                    oneList(t, from, times);
                us[nw] = micro(times.build) / kFrames;
                if (times.polys != kTris)
                    say("(+%lu %s: %lu polys)", static_cast<unsigned long>(off), t.name,
                        static_cast<unsigned long>(times.polys));
            }
            say("+%-5lu%8lu%8lu", static_cast<unsigned long>(off), static_cast<unsigned long>(us[0]),
                static_cast<unsigned long>(us[1]));
        }
        setNwMode(kU);
        makeList(coldSource, kTris);
    }

    // ----------------------------------- 3. the CPU's reads during a send
    void timeContention()
    {
        if (!readSpan)
            return;
        auto *nwList = reinterpret_cast<std::uint32_t *>(kNwList);
        setNwMode(kUB);
        std::memcpy(mainList, coldSource, kWords * 4);
        DC_FlushRange(mainList, kWords * 4);
        std::memcpy(nwList, coldSource, kWords * 4);
        hlDrainWriteBuffer();
        // (NWRAM's chain away from the list: B4-B5.)
        makeChain(kNwBench, kColdBytes);
        constexpr std::uint32_t kMainReads = 4096, kNwLoads = 16384;

        say("-- 3. CPU work during a send");
        say("   us/frame (list us)");
        for (int work = 0; work < 2; ++work)
        {
            std::uint32_t us[3], sent[3] = {};
            for (int from = 0; from < 3; ++from) // (none, main RAM, NWRAM)
            {
                std::uint64_t ticks = 0, send = 0;
                for (int f = 0; f < kFrames; ++f)
                {
                    DC_FlushAll();
                    cpuStartTiming(0);
                    if (from)
                        startList(from == 1 ? mainList : nwList, kWords);
                    if (work == 0)
                        scatteredReads(readSpan, kReadSpan, kMainReads);
                    else
                        hlChase(kNwBench, kNwLoads);
                    const std::uint32_t worked = cpuGetTiming();
                    if (from)
                        waitList();
                    const std::uint32_t done = cpuEndTiming();
                    ticks += worked;
                    send += done;
                    glFlush(0);
                    swiWaitForVBlank();
                }
                us[from] = micro(ticks) / kFrames;
                sent[from] = micro(send) / kFrames;
            }
            say("%s alone %lu", work == 0 ? "RAM reads" : "NW loads", static_cast<unsigned long>(us[0]));
            say(" list RAM %lu (%lu)", static_cast<unsigned long>(us[1]), static_cast<unsigned long>(sent[1]));
            say(" list NW  %lu (%lu)", static_cast<unsigned long>(us[2]), static_cast<unsigned long>(sent[2]));
        }
        setNwMode(kU);
    }

    // ----------------------------------------------------------- 4. hulls
    struct HullFile
    {
        char magic[4];
        std::uint32_t planes, clipNodes;
        std::int32_t standing, crouched, large;
        std::int32_t mins[3], maxs[3];
    };

    constexpr int kPoints = 4096, kMoves = 1024;
    hldata::fx points[kPoints][3];
    hldata::fx moveFrom[kMoves][3], moveTo[kMoves][3];

    hldata::Hull hullAt(const std::uint8_t *blob, const HullFile &h, std::int32_t root)
    {
        const std::uint8_t *planes = blob + sizeof(HullFile);
        const std::uint8_t *types = planes + h.planes * sizeof(hldata::Plane);
        const std::uint8_t *nodes = types + ((h.planes + 3) & ~3u);
        hldata::Hull hull;
        hull.planes = reinterpret_cast<const hldata::Plane *>(planes);
        hull.planeTypes = types;
        hull.nodes = reinterpret_cast<const hldata::ClipNode *>(nodes);
        hull.root = root;
        return hull;
    }

    void timeHulls()
    {
        FILE *f = openOnCard("nwram_hull.bin", "rb");
        if (!f)
        {
            say("-- 4. no nwram_hull.bin: no hulls");
            return;
        }
        std::fseek(f, 0, SEEK_END);
        const long size = std::ftell(f);
        std::fseek(f, 0, SEEK_SET);
        auto *blob = static_cast<std::uint8_t *>(memalign(32, (size + 31) & ~31L));
        const bool read = blob && std::fread(blob, 1, size, f) == static_cast<std::size_t>(size);
        std::fclose(f);
        HullFile h;
        if (!read || size < static_cast<long>(sizeof(h)))
        {
            say("-- 4. nwram_hull.bin unreadable");
            std::free(blob);
            return;
        }
        std::memcpy(&h, blob, sizeof(h));
        if (std::memcmp(h.magic, "NWHL", 4) != 0)
        {
            say("-- 4. nwram_hull.bin is not the probe's");
            std::free(blob);
            return;
        }
        say("-- 4. hulls %lu pl %lu nd %ldK", static_cast<unsigned long>(h.planes),
            static_cast<unsigned long>(h.clipNodes), size / 1024);
        // (C1-C7: 224 KB.)
        const bool fits = static_cast<std::uint32_t>(size) <= 7 * kSlot;
        auto *nwBlob = reinterpret_cast<std::uint8_t *>(kNwHull);
        setNwMode(kU);
        if (fits)
            std::memcpy(nwBlob, blob, size);
        else
            say("(over 224 KB: main RAM only)");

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

        struct Arm
        {
            const char *name;
            bool nw, warm;
            NwMode mode;
        };
        const Arm arms[] = {{"RAM warm", false, true, kU}, {"RAM cold", false, false, kU},
                            {"NW U", true, false, kU},     {"NW CB warm", true, true, kCB},
                            {"NW CB cold", true, false, kCB}};
        say("%-11s%8s%8s", "us", "points", "moves");
        say("(%d points %d moves)", kPoints, kMoves);
        std::uint32_t first[2] = {};
        bool same = true;
        for (int a = 0; a < 5; ++a)
        {
            const Arm &arm = arms[a];
            if (arm.nw && !fits)
                break;
            setNwMode(arm.mode);
            const hldata::Hull hull = hullAt(arm.nw ? nwBlob : blob, h, h.standing);
            std::uint64_t ticks[2];
            for (int kind = 0; kind < 2; ++kind)
            {
                // (Warm: the same run once before. Cold: the cache emptied.)
                if (!arm.warm)
                    DC_FlushAll();
                else if (kind == 0)
                    pointContentsAll(hull, points, kPoints);
                else
                    traceAll(hull, moveFrom, moveTo, kMoves);
                cpuStartTiming(0);
                const std::uint32_t sum =
                    kind == 0 ? pointContentsAll(hull, points, kPoints) : traceAll(hull, moveFrom, moveTo, kMoves);
                ticks[kind] = cpuEndTiming();
                if (a == 0)
                    first[kind] = sum;
                else
                    same = same && sum == first[kind];
            }
            say("%-11s%8lu%8lu", arm.name, static_cast<unsigned long>(micro(ticks[0])),
                static_cast<unsigned long>(micro(ticks[1])));
        }
        setNwMode(kU);
        say("same results: %s", same ? "yes" : "NO");
        std::free(blob);
    }
} // namespace

int main(int argc, char **argv)
{
    consoleDemoInit();
    haveCard = fatInitDefault();
    sayStart(argc, argv);
    if (isDSiMode())
    {
        if (takeSlots())
        {
            measureTimingCost();
            mainBench = static_cast<std::uint8_t *>(memalign(32, kColdBytes));
            readSpan = static_cast<std::uint8_t *>(std::malloc(kReadSpan));
            if (readSpan)
                std::memset(readSpan, 1, kReadSpan);
            saveLog();
            if (mainBench)
                timeAccesses();
            saveLog();
            setUp3D();
            timeLists();
            saveLog();
            timeContention();
            saveLog();
            if (haveCard)
                timeHulls();
            setNwMode(kU);
        }
        else
            say("B1-7/C1-7 not ours: no timings");
    }
    say("");
    saveLog();
    if (haveCard)
        say(logSaved == logLength ? "wrote %snwram_probe.txt" : "could not write %snwram_probe.txt",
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
