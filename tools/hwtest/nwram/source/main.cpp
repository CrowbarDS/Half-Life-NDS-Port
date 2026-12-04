// The NWRAM probe: whether the DSi's new WRAM (blocks B and C, 32 KB slots,
// uncached on the ARM9) is ours when the game starts, and what it would gain
// as data memory over main RAM. On the console, in DSi mode; the emulator's
// timings are not the console's.
//
//  1. As started: SCFG_EXT, the MBK registers against what the ROM's header
//     asked for, and the path the loader gave. (Which loader leaves what.)
//  2. Slots B1-B7 and C1-C7 taken for the ARM9 (B0 and C0 left alone: the
//     game's DSP program needs those two), written and read back.
//  3. A geometry list of 1500 triangles (48 KB) built and sent to the
//     geometry engine by the DSi's DMA, as the game sends its world: from
//     main RAM (copied in, flushed) and from NWRAM (copied in, no flush).
//     Then the same lists sent while the CPU reads main RAM a line at a
//     time, the cache missing each: what a DMA on main RAM costs the CPU.
//  4. One map's clip hulls (nwram_hull.bin at the card's root, made by
//     host/dumphull from a cooked level) in main RAM and in NWRAM: point
//     contents and hull traces, the same points and moves each time.
//
// In microseconds over all the frames or calls of a test, from the 33.5 MHz
// timer. Shown on the screen and written to nwram_probe.txt beside
// nwram_hull.bin.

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
    char logText[8192];
    std::size_t logLength = 0;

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

    // ------------------------------------------------------------ timing
    // (Bus ticks, 33.513982 MHz: microseconds are ticks * 1000 / 33514.)
    std::uint32_t micro(std::uint64_t ticks) { return static_cast<std::uint32_t>(ticks * 1000 / 33514); }

    // An eviction of the data cache that loses nothing: reads of more than it
    // holds (dirty lines are written back as they go).
    alignas(32) std::uint8_t evictor[32 * 1024];
    void evictCache()
    {
        volatile std::uint32_t sum = 0;
        for (std::uint32_t i = 0; i < sizeof(evictor); i += 32)
            sum = sum + evictor[i];
    }

    // ------------------------------------------------------------- NWRAM
    constexpr std::uint32_t kBBase = 0x03740000, kCBase = 0x03700000;
    constexpr std::uint32_t kSlot = 0x8000;
    bool bOk[8] = {}, cOk[8] = {};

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
        say("NWRAM probe -- %s mode", isDSiMode() ? "DSi" : "DS");
        say("path %s", argc > 0 && argv[0] ? argv[0] : "(none)");
        if (!isDSiMode())
        {
            say("(no NWRAM on a DS: the rest is DSi only)");
            return;
        }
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
            bool *ok = pass == 0 ? bOk : cOk;
            for (int i = 1; i < 8; ++i)
            {
                volatile std::uint32_t *w = reinterpret_cast<volatile std::uint32_t *>(base + i * kSlot);
                for (std::uint32_t k = 0; k < kSlot / 4; k += 97)
                    w[k] = 0x5A000000u ^ (base + i * kSlot + k * 4);
                ok[i] = true;
                for (std::uint32_t k = 0; k < kSlot / 4; k += 97)
                    ok[i] = ok[i] && w[k] == (0x5A000000u ^ (base + i * kSlot + k * 4));
                all = all && ok[i];
                mask[i - 1] = ok[i] ? '1' + i - 1 : '-';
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

    // -------------------------------------------------- geometry lists
    constexpr int kTris = 1500;
    constexpr std::uint32_t kWords = kTris * 8;
    alignas(32) std::uint32_t listTemplate[kWords];
    alignas(32) std::uint32_t mainList[kWords];
    std::uint32_t *nwList = reinterpret_cast<std::uint32_t *>(kBBase + kSlot); // B1..
    // (The CPU's reads during a DMA: a span of main RAM well over the cache.)
    constexpr std::uint32_t kReadSpan = 512 * 1024;
    std::uint8_t *readSpan = nullptr;

    void makeTemplate()
    {
        std::uint32_t seed = 1;
        std::uint32_t *w = listTemplate;
        for (int t = 0; t < kTris; ++t)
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

    struct ListTimes
    {
        std::uint64_t build = 0, flush = 0, send = 0, reads = 0;
    };

    /// One frame's list: built into `to` (memcpy, or word by word), flushed
    /// if it is main RAM, sent and waited for; with `reads`, the CPU reads
    /// main RAM while it goes.
    void oneList(std::uint32_t *to, bool cached, bool wordByWord, std::uint32_t reads, ListTimes &t)
    {
        cpuStartTiming(0);
        if (wordByWord)
            storeWords(to, listTemplate, kWords);
        else
            std::memcpy(to, listTemplate, kWords * 4);
        const std::uint32_t built = cpuGetTiming();
        if (cached)
            DC_FlushRange(to, kWords * 4);
        const std::uint32_t flushed = cpuGetTiming();
        startList(to, kWords);
        if (reads)
            scatteredReads(readSpan, kReadSpan, reads);
        const std::uint32_t read = cpuGetTiming();
        waitList();
        const std::uint32_t done = cpuEndTiming();
        t.build += built;
        t.flush += flushed - built;
        t.reads += read - flushed;
        t.send += done - flushed;
        glFlush(0);
        swiWaitForVBlank();
    }

    void timeLists()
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
        makeTemplate();
        readSpan = static_cast<std::uint8_t *>(std::malloc(kReadSpan));
        if (readSpan)
            std::memset(readSpan, 1, kReadSpan);

        constexpr int kFrames = 60;
        constexpr std::uint32_t kReads = 4096;
        say("-- list %d tris %lu KB, %d frames", kTris, static_cast<unsigned long>(kWords * 4 / 1024),
            kFrames);
        say("%-8s %7s %5s %7s", "us", "build", "flush", "sent");
        struct Arm
        {
            const char *name;
            bool nw, words;
        };
        const Arm arms[] = {{"main cpy", false, false},
                            {"NW cpy", true, false},
                            {"main str", false, true},
                            {"NW str", true, true}};
        for (const Arm &arm : arms)
        {
            ListTimes t;
            for (int f = 0; f < kFrames; ++f)
                oneList(arm.nw ? nwList : mainList, !arm.nw, arm.words, 0, t);
            say("%-8s %7lu %5lu %7lu", arm.name, static_cast<unsigned long>(micro(t.build)),
                static_cast<unsigned long>(micro(t.flush)), static_cast<unsigned long>(micro(t.send)));
        }
        if (!readSpan)
            return;
        // (The CPU's reads alone, then while each list goes.)
        std::uint64_t alone = 0;
        for (int f = 0; f < kFrames; ++f)
        {
            evictCache();
            cpuStartTiming(0);
            scatteredReads(readSpan, kReadSpan, kReads);
            alone += cpuEndTiming();
            swiWaitForVBlank();
        }
        say("-- %lu cold reads, %d frames", static_cast<unsigned long>(kReads), kFrames);
        say("us alone %lu", static_cast<unsigned long>(micro(alone)));
        for (int nw = 0; nw < 2; ++nw)
        {
            ListTimes t;
            for (int f = 0; f < kFrames; ++f)
            {
                evictCache();
                oneList(nw ? nwList : mainList, !nw, false, kReads, t);
            }
            say("list from %-5s %lu (list %lu)", nw ? "NWRAM" : "main", static_cast<unsigned long>(micro(t.reads)),
                static_cast<unsigned long>(micro(t.send)));
        }
    }

    // ------------------------------------------------------------ hulls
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
            say("-- no nwram_hull.bin: no hulls");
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
            say("-- nwram_hull.bin unreadable");
            return;
        }
        std::memcpy(&h, blob, sizeof(h));
        if (std::memcmp(h.magic, "NWHL", 4) != 0)
        {
            say("-- nwram_hull.bin is not the probe's");
            return;
        }
        say("-- hulls %lu pl %lu nodes %ldK", static_cast<unsigned long>(h.planes),
            static_cast<unsigned long>(h.clipNodes), size / 1024);
        // (C1-C7: 224 KB.)
        const bool fits = static_cast<std::uint32_t>(size) <= 7 * kSlot;
        std::uint8_t *nwBlob = reinterpret_cast<std::uint8_t *>(kCBase + kSlot);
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

        say("%-10s %8s %8s", "us", "points", "moves");
        say("(%d points %d moves)", kPoints, kMoves);
        std::uint32_t sums[3][2] = {};
        for (int arm = 0; arm < 3; ++arm)
        {
            if (arm == 2 && !fits)
                break;
            const hldata::Hull hull = hullAt(arm == 2 ? nwBlob : blob, h, h.standing);
            std::uint64_t ticks[2];
            for (int kind = 0; kind < 2; ++kind)
            {
                // (Warm: the same run once before. Cold: the cache emptied
                // first. NWRAM is never cached: run as warm.)
                if (arm == 1)
                    evictCache();
                else if (kind == 0)
                    pointContentsAll(hull, points, kPoints);
                else
                    traceAll(hull, moveFrom, moveTo, kMoves);
                cpuStartTiming(0);
                sums[arm][kind] =
                    kind == 0 ? pointContentsAll(hull, points, kPoints) : traceAll(hull, moveFrom, moveTo, kMoves);
                ticks[kind] = cpuEndTiming();
            }
            say("%-10s %8lu %8lu", arm == 0 ? "main warm" : arm == 1 ? "main cold" : "NWRAM",
                static_cast<unsigned long>(micro(ticks[0])), static_cast<unsigned long>(micro(ticks[1])));
        }
        say("same results: %s", sums[0][0] == sums[1][0] && sums[0][1] == sums[1][1] &&
                                        (!fits || (sums[0][0] == sums[2][0] && sums[0][1] == sums[2][1]))
                                    ? "yes"
                                    : "NO");
        std::free(blob);
    }
} // namespace

int main(int argc, char **argv)
{
    consoleDemoInit();
    const bool card = fatInitDefault();
    sayStart(argc, argv);
    if (isDSiMode())
    {
        if (takeSlots())
        {
            timeLists();
            if (card)
                timeHulls();
        }
        else
            say("B1-7/C1-7 not ours: no timings");
    }
    if (card)
    {
        if (FILE *f = openOnCard("nwram_probe.txt", "a"))
        {
            std::fputs(logText, f);
            std::fputs("\n", f);
            std::fclose(f);
            say("wrote %snwram_probe.txt", cardRoot);
        }
        else
            say("could not write nwram_probe.txt");
    }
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
