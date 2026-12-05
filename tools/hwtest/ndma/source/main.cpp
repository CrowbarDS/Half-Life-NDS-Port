// The NDMA probe: how the DSi's own DMA should feed the geometry engine and
// write video memory, on the console (the emulator's bus is not the
// console's).
//
//  1. FEED. A list like the world's -- 1200 quads, each vertex a colour, a
//     texture coordinate and a position, 19 words a quad, 89 KB -- sent to
//     the geometry FIFO every frame for 60 frames, each of these ways:
//       cpu      written by the CPU (the game's way on a DS)
//       dma0     DMA 0 in its FIFO mode (112 words a request)
//       nN bB    NDMA 0 in its FIFO mode, N words a request (the game: 16),
//                the bus held B words at a time (the game: 1)
//       ... rr C round robin, C cycles of the bus for the CPU in each round
//     While it goes the CPU reads main RAM a cache line at a time (what the
//     game's own work does to memory) and counts; DMA 1, started by each
//     horizontal blank, writes the 3D layer's scroll from a table (the
//     underwater wobble's way), and one frame is captured to see which
//     lines moved by their own amount. Each line says: microseconds a frame
//     until the DMA was done, and until the geometry engine was; the CPU's
//     reads in that time against the same reads with nothing else on the
//     bus; the scroll's lines right, late, other; the frames whose polygon
//     count was not the list's.
//  2. REVISION. The DSi's mended DMA circuit (SCFG_EXT bit 0) is on for the
//     tests above, as the game sets it. DMA 0 feeding the FIFO while DMA 1
//     is started by the horizontal blank is a pair the DS's DMA cannot run
//     together; again with the bit off, and back on.
//  3. VRAM. 32 KB written into video memory 256 bytes at a time, as the
//     game's VramWriter writes a texture in the vertical blank: by the CPU,
//     eight registers at a time (NEA_VramWrite's way); by NDMA 1 a piece at
//     a time, each flushed from the data cache first; and in one go.
//
// Shown on the screen and added to ndma_probe.txt at the card's root after
// each part (if the console stops in one, what came before is kept).

#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include <fat.h>
#include <nds.h>

#include "kernels.hpp"

namespace
{
    // ------------------------------------------------------------- the log
    char logText[8192];
    std::size_t logLength = 0, logWritten = 0;
    bool card = false;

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

    /// What was said since the last time, added to the card's file.
    void keepLog()
    {
        if (!card || logWritten == logLength)
            return;
        for (const char *root : cardRoots)
        {
            char path[64];
            std::snprintf(path, sizeof(path), "%sndma_probe.txt", root);
            if (FILE *f = std::fopen(path, "a"))
            {
                std::fwrite(logText + logWritten, 1, logLength - logWritten, f);
                std::fclose(f);
                logWritten = logLength;
                return;
            }
        }
    }

    // ------------------------------------------------------------ timing
    // (Bus ticks, 33.513982 MHz.)
    std::uint32_t micro(std::uint64_t ticks) { return static_cast<std::uint32_t>(ticks * 1000 / 33514); }

    // ------------------------------------------------------------- SCFG
    constexpr std::uint32_t kRevisions =
        SCFG_EXT_DMA | SCFG_EXT_GEOMETRY | SCFG_EXT_RENDERER | SCFG_EXT_2D | SCFG_EXT_DIVIDER | SCFG_EXT_CARD;
    bool scfgOpen = false;

    void dmaRevision(bool on)
    {
        if (scfgOpen)
            REG_SCFG_EXT = on ? (REG_SCFG_EXT | SCFG_EXT_DMA) : (REG_SCFG_EXT & ~SCFG_EXT_DMA);
    }

    // ------------------------------------------------------------ the list
    constexpr int kQuads = 1200;
    constexpr int kPolygons = kQuads + 1; // and the bar
    constexpr std::uint32_t kWords = 4 + 9 + kQuads * 19; // header, bar, quads
    alignas(32) std::uint32_t list[kWords];

    /// One unit is 32 pixels: a pixel is 128 in a v16.
    std::uint32_t px(int p) { return static_cast<std::uint32_t>(p * 128) & 0xFFFF; }
    std::uint32_t xy(int x, int y) { return px(x) | px(y) << 16; }

    void makeList()
    {
        std::uint32_t *w = list;
        *w++ = FIFO_COMMAND_PACK(FIFO_POLY_FORMAT, FIFO_BEGIN, FIFO_COLOR, FIFO_NOP);
        *w++ = POLY_ALPHA(31) | POLY_CULL_NONE | POLY_ID(0);
        *w++ = GL_QUADS;
        *w++ = RGB15(31, 31, 31);
        // The white bar the scroll is read by: x 60..64, the whole height.
        *w++ = FIFO_COMMAND_PACK(FIFO_VERTEX16, FIFO_VERTEX16, FIFO_VERTEX16, FIFO_VERTEX16);
        const int bar[4][2] = {{60, 0}, {60, 191}, {64, 191}, {64, 0}};
        for (const auto &c : bar)
        {
            *w++ = xy(c[0], c[1]);
            *w++ = 0;
        }
        // The quads: dark blue (never read as the bar), six pixels square,
        // right of x 100.
        std::uint32_t seed = 1;
        const std::uint32_t blue = RGB15(0, 0, 12);
        for (int q = 0; q < kQuads; ++q)
        {
            seed = seed * 1103515245u + 12345u;
            const int x = 100 + static_cast<int>((seed >> 8) % 136);
            const int y = static_cast<int>((seed >> 20) % 186);
            const int corner[4][2] = {{x, y}, {x, y + 6}, {x + 6, y + 6}, {x + 6, y}};
            *w++ = FIFO_COMMAND_PACK(FIFO_COLOR, FIFO_TEX_COORD, FIFO_VERTEX16, FIFO_COLOR);
            *w++ = blue;
            *w++ = 0;
            *w++ = xy(corner[0][0], corner[0][1]);
            *w++ = 0;
            *w++ = blue;
            *w++ = FIFO_COMMAND_PACK(FIFO_TEX_COORD, FIFO_VERTEX16, FIFO_COLOR, FIFO_TEX_COORD);
            *w++ = 0;
            *w++ = xy(corner[1][0], corner[1][1]);
            *w++ = 0;
            *w++ = blue;
            *w++ = 0;
            *w++ = FIFO_COMMAND_PACK(FIFO_VERTEX16, FIFO_COLOR, FIFO_TEX_COORD, FIFO_VERTEX16);
            *w++ = xy(corner[2][0], corner[2][1]);
            *w++ = 0;
            *w++ = blue;
            *w++ = 0;
            *w++ = xy(corner[3][0], corner[3][1]);
            *w++ = 0;
        }
        // (A word short and the last vertex waits for it: the engine stays
        // busy and takes the next command's word as its own.)
        if (static_cast<std::uint32_t>(w - list) != kWords)
        {
            say("LIST IS %ld WORDS, NOT %lu", static_cast<long>(w - list), static_cast<unsigned long>(kWords));
            while (true)
                swiWaitForVBlank();
        }
        DC_FlushRange(list, sizeof(list));
    }

    void flat2D()
    {
        glMatrixMode(GL_PROJECTION);
        glLoadIdentity();
        glOrthof32(0, inttof32(8), inttof32(6), 0, -inttof32(1), inttof32(1));
        glMatrixMode(GL_MODELVIEW);
        glLoadIdentity();
    }

    // ------------------------------------------------- the scroll (DMA 1)
    u16 scroll[193];
    bool scrolling = false;

    void armScroll()
    {
        DMA_CR(1) = 0;
        REG_BG0HOFS = scroll[0];
        DMA_SRC(1) = reinterpret_cast<u32>(&scroll[1]);
        DMA_DEST(1) = reinterpret_cast<u32>(&REG_BG0HOFS);
        DMA_CR(1) = DMA_ENABLE | DMA_REPEAT | DMA_START_HBL | DMA_16_BIT | DMA_SRC_INC | DMA_DST_FIX | 1;
    }

    void onVBlank()
    {
        if (scrolling)
            armScroll();
    }

    u16 *const kCapture = VRAM_D;
    int red(int x, int y) { return kCapture[y * 256 + x] & 31; }
    int green(int x, int y) { return (kCapture[y * 256 + x] >> 5) & 31; }

    /// Of the lines captured: moved by their own amount (y % 16), by the
    /// line before's (late), or neither.
    void countScroll(int &right, int &late, int &other)
    {
        right = late = other = 0;
        for (int y = 0; y < 192; ++y)
        {
            int at = -1;
            for (int x = 0; x < 100 && at < 0; ++x)
                at = (red(x, y) > 20 && green(x, y) > 20) ? x : -1;
            const int moved = 60 - at;
            if (at >= 0 && moved == y % 16)
                ++right;
            else if (at >= 0 && y > 0 && moved == (y - 1) % 16)
                ++late;
            else
                ++other;
        }
    }

    // ------------------------------------------------------------- feeds
    enum class Feed
    {
        Cpu,
        Dma0,
        Ndma
    };
    struct Way
    {
        const char *name;
        Feed feed;
        int words = 0;      ///< NDMA: words a request
        int block = 0;      ///< NDMA: the bus held 2^block words at a time
        std::uint32_t gcr = 0; ///< NDMA: arbitration
    };

    constexpr std::uint32_t rr(int code) { return NDMA_GCR_ROUND_ROBIN | NDMA_GCR_DELAY_SCALER(code); }

    std::uint8_t *readSpan = nullptr;
    constexpr std::uint32_t kReadSpan = 512 * 1024;
    std::uint32_t readSum = 0;
    double readsPerTick = 0; ///< with nothing else on the bus

    /// Start feeding the list; where to watch for its end.
    const volatile std::uint32_t *startFeed(const Way &way)
    {
        if (way.feed == Feed::Dma0)
        {
            DMA_SRC(0) = reinterpret_cast<u32>(list);
            DMA_DEST(0) = reinterpret_cast<u32>(&GFX_FIFO);
            DMA_CR(0) = DMA_FIFO | kWords;
            return &DMA_CR(0);
        }
        REG_NDMA_GCR = way.gcr;
        REG_NDMA_SRC(0) = reinterpret_cast<u32>(list);
        REG_NDMA_DEST(0) = reinterpret_cast<u32>(&GFX_FIFO);
        REG_NDMA_LENGTH(0) = kWords;
        REG_NDMA_BLENGTH(0) = static_cast<u32>(way.words);
        REG_NDMA_BDELAY(0) = 0;
        REG_NDMA_CR(0) = NDMA_ENABLE | NDMA_START_FIFO | NDMA_SRC_INC | NDMA_DST_FIX | NDMA_BLOCK_SCALER(way.block);
        return &REG_NDMA_CR(0);
    }

    void stopFeed(const Way &way)
    {
        if (way.feed == Feed::Dma0)
            DMA_CR(0) = 0;
        else if (way.feed == Feed::Ndma)
            REG_NDMA_CR(0) = 0;
    }

    /// The list sent each of 60 frames this way, the scroll on, frame 30
    /// captured; one line of results.
    void timeWay(const Way &way)
    {
        constexpr int kFrames = 60, kCaught = 30;
        std::uint64_t dmaTicks = 0, geoTicks = 0, reads = 0;
        int wrongCount = 0, stuck = 0;
        bool caught = false;
        for (int f = 0; f < kFrames; ++f)
        {
            swiWaitForVBlank();
            if (f == kCaught)
            {
                vramSetBankD(VRAM_D_LCD);
                REG_DISPCAPCNT = DCAP_BANK(DCAP_BANK_VRAM_D) | DCAP_SIZE(DCAP_SIZE_256x192) |
                                 DCAP_MODE(DCAP_MODE_A) | DCAP_SRC_A(DCAP_SRC_A_COMPOSITED) | DCAP_ENABLE;
            }
            cpuStartTiming(0);
            if (way.feed == Feed::Cpu)
                cpuFeed(list, kWords);
            else
            {
                const volatile std::uint32_t *busy = startFeed(way);
                reads += readsWhileBusy(readSpan, kReadSpan, busy, 1u << 31, readSum);
            }
            const std::uint32_t dmaDone = cpuGetTiming();
            // (Two frames at most: a feed that never ends is said, not
            // waited for.)
            while ((GFX_STATUS & BIT(27)) != 0 && cpuGetTiming() < 2 * 560190)
            {
            }
            const std::uint32_t geoDone = cpuEndTiming();
            if ((GFX_STATUS & BIT(27)) != 0)
            {
                ++stuck;
                stopFeed(way);
            }
            dmaTicks += dmaDone;
            geoTicks += geoDone;
            wrongCount += GFX_POLYGON_RAM_USAGE != kPolygons ? 1 : 0;
            glFlush(0);
            if (f == kCaught + 1)
                caught = (REG_DISPCAPCNT & DCAP_ENABLE) == 0;
        }
        swiWaitForVBlank();
        caught = caught || (REG_DISPCAPCNT & DCAP_ENABLE) == 0;
        int right = 0, late = 0, other = 0;
        if (caught)
            countScroll(right, late, other);
        char cpu[16] = "  -";
        if (way.feed != Feed::Cpu && dmaTicks != 0 && readsPerTick > 0)
            std::snprintf(cpu, sizeof(cpu), "%3d",
                          static_cast<int>(100.0 * (static_cast<double>(reads) / dmaTicks) / readsPerTick + 0.5));
        say("%-11s %4lu %4lu %s%% %3d/%2d/%3d %d%s", way.name, static_cast<unsigned long>(micro(dmaTicks) / kFrames),
            static_cast<unsigned long>(micro(geoTicks) / kFrames), cpu, right, late, other, wrongCount,
            stuck ? " STUCK" : "");
    }

    /// The reads' rate with nothing else on the bus.
    void timeReadsAlone()
    {
        constexpr std::uint32_t kReads = 65536;
        std::uint64_t ticks = 0;
        for (int f = 0; f < 4; ++f)
        {
            swiWaitForVBlank();
            cpuStartTiming(0);
            readSum += readsCounted(readSpan, kReadSpan, &REG_NDMA_CR(3), kReads);
            ticks += cpuEndTiming();
        }
        readsPerTick = 4.0 * kReads / static_cast<double>(ticks);
        say("reads alone: %lu ns each", static_cast<unsigned long>(1e9 / (readsPerTick * 33513982.0)));
    }

    void feedTests()
    {
        flat2D();
        makeList();
        for (int y = 0; y < 193; ++y)
            scroll[y] = static_cast<u16>(y % 16);
        DC_FlushRange(scroll, sizeof(scroll));
        BG_PALETTE[0] = RGB15(0, 0, 20);
        scrolling = true;
        timeReadsAlone();
        say("-- 1 FEED %d quads %lu KB", kQuads, static_cast<unsigned long>(kWords * 4 / 1024));
        say("way          dma  geo cpu  scroll r/l/o bad");
        static const Way ds[] = {{"cpu", Feed::Cpu}, {"dma0", Feed::Dma0}};
        static const Way dsi[] = {
            {"n112 b1", Feed::Ndma, 112, 0, 0},
            {"n16 b1", Feed::Ndma, 16, 0, 0}, // the game's
            {"n32 b1", Feed::Ndma, 32, 0, 0},
            {"n64 b1", Feed::Ndma, 64, 0, 0},
            {"n16 b16", Feed::Ndma, 16, 4, 0},
            {"n112 b16", Feed::Ndma, 112, 4, 0},
            {"n16 rr0", Feed::Ndma, 16, 0, rr(0)},
            {"n16 rr16", Feed::Ndma, 16, 0, rr(5)},
            {"n16 rr64", Feed::Ndma, 16, 0, rr(7)},
            {"n16 rr256", Feed::Ndma, 16, 0, rr(9)},
            {"n16 rr1k", Feed::Ndma, 16, 0, rr(11)},
            {"n112 rr256", Feed::Ndma, 112, 0, rr(9)},
            {"n112 b16r", Feed::Ndma, 112, 4, rr(9)},
        };
        for (const Way &way : ds)
            timeWay(way);
        keepLog();
        if (!isDSiMode())
        {
            say("(NDMA: a DSi's only)");
            scrolling = false;
            return;
        }
        for (const Way &way : dsi)
        {
            timeWay(way);
            keepLog();
        }
        REG_NDMA_GCR = 0;

        // 2. The mended DMA circuit off, then on again.
        if (!scfgOpen)
            say("-- 2 REVISION: SCFG locked, not tried");
        else
        {
            say("-- 2 REVISION off (SCFG_EXT bit 0)");
            keepLog();
            dmaRevision(false);
            timeWay(ds[1]);
            timeWay(dsi[0]);
            timeWay(dsi[1]);
            dmaRevision(true);
            say("   ... and on again");
            timeWay(ds[1]);
            keepLog();
        }
        scrolling = false;
        swiWaitForVBlank();
        DMA_CR(1) = 0;
        REG_BG0HOFS = 0;
    }

    // ------------------------------------------------------------- VRAM
    constexpr std::uint32_t kCopyBytes = 32 * 1024, kPiece = 256;
    alignas(32) std::uint32_t source[kCopyBytes / 4];

    void startCopy(std::uint32_t *to, const std::uint32_t *from, std::uint32_t words, int block)
    {
        REG_NDMA_SRC(1) = reinterpret_cast<u32>(from);
        REG_NDMA_DEST(1) = reinterpret_cast<u32>(to);
        REG_NDMA_LENGTH(1) = words;
        REG_NDMA_BLENGTH(1) = words;
        REG_NDMA_BDELAY(1) = 0;
        REG_NDMA_CR(1) = NDMA_ENABLE | NDMA_START_NOW | NDMA_SRC_INC | NDMA_DST_INC | NDMA_BLOCK_SCALER(block);
    }

    void waitCopy()
    {
        while (REG_NDMA_CR(1) & NDMA_BUSY)
        {
        }
    }

    enum class Copy
    {
        Cpu,
        PieceNdma,
        PieceNdmaBlock,
        Whole,
        WholeFlushAll,
        FlushOnly
    };

    void timeCopy(const char *name, Copy how)
    {
        constexpr int kRounds = 16;
        std::uint32_t *const vram = reinterpret_cast<std::uint32_t *>(VRAM_A);
        std::uint64_t ticks = 0;
        int wrong = 0;
        for (int r = 0; r < kRounds; ++r)
        {
            // (Written by the CPU just before, as a texture read off the
            // card is: in the data cache, not yet in memory.)
            for (std::uint32_t i = 0; i < kCopyBytes / 4; ++i)
                source[i] = i * 2654435761u + static_cast<std::uint32_t>(r);
            swiWaitForVBlank();
            cpuStartTiming(0);
            switch (how)
            {
            case Copy::Cpu:
                for (std::uint32_t at = 0; at < kCopyBytes; at += kPiece)
                    copyWords8(vram + at / 4, source + at / 4, kPiece / 4);
                break;
            case Copy::PieceNdma:
            case Copy::PieceNdmaBlock:
                for (std::uint32_t at = 0; at < kCopyBytes; at += kPiece)
                {
                    DC_FlushRange(source + at / 4, kPiece);
                    startCopy(vram + at / 4, source + at / 4, kPiece / 4, how == Copy::PieceNdma ? 0 : 6);
                    waitCopy();
                }
                break;
            case Copy::Whole:
                DC_FlushRange(source, kCopyBytes);
                startCopy(vram, source, kCopyBytes / 4, 0);
                waitCopy();
                break;
            case Copy::WholeFlushAll:
                DC_FlushAll();
                startCopy(vram, source, kCopyBytes / 4, 0);
                waitCopy();
                break;
            case Copy::FlushOnly:
                DC_FlushRange(source, kCopyBytes);
                break;
            }
            ticks += cpuEndTiming();
            if (how != Copy::FlushOnly)
            {
                for (std::uint32_t i = 0; i < kCopyBytes / 4; ++i)
                    wrong += vram[i] != source[i] ? 1 : 0;
            }
        }
        say("%-12s %5lu us/32KB%s", name, static_cast<unsigned long>(micro(ticks) / kRounds),
            how == Copy::FlushOnly ? "" : (wrong ? " WRONG" : " ok"));
    }

    void vramTests()
    {
        vramSetBankA(VRAM_A_LCD);
        say("-- 3 VRAM 32 KB in 256 B pieces");
        timeCopy("cpu ldm/stm", Copy::Cpu);
        if (isDSiMode())
        {
            timeCopy("flush only", Copy::FlushOnly);
            timeCopy("ndma piece", Copy::PieceNdma);
            timeCopy("ndma pc b64", Copy::PieceNdmaBlock);
            timeCopy("ndma whole", Copy::Whole);
            timeCopy("flushall+nd", Copy::WholeFlushAll);
        }
        keepLog();
    }
} // namespace

int main(int argc, char **argv)
{
    consoleDemoInit();
    card = fatInitDefault();
    say("NDMA probe -- %s mode", isDSiMode() ? "DSi" : "DS");
    if (isDSiMode())
    {
        const std::uint32_t before = REG_SCFG_EXT;
        scfgOpen = (before & SCFG_EXT_SCFG_MBK_REG) != 0;
        if (scfgOpen)
            REG_SCFG_EXT = before | kRevisions;
        say("SCFG_EXT %08lX>%08lX", static_cast<unsigned long>(before), static_cast<unsigned long>(REG_SCFG_EXT));
        setCpuClock(true);
    }
    keepLog();

    videoSetMode(MODE_0_3D);
    glInit();
    glViewport(0, 0, 255, 191);
    glClearColor(0, 0, 0, 31);
    glClearPolyID(63);
    glClearDepth(0x7FFF);
    irqSet(IRQ_VBLANK, onVBlank);
    irqEnable(IRQ_VBLANK);

    readSpan = static_cast<std::uint8_t *>(std::malloc(kReadSpan));
    if (readSpan == nullptr)
        say("no room for the reads");
    else
    {
        std::memset(readSpan, 1, kReadSpan);
        feedTests();
    }
    vramTests();
    say(card ? "done: ndma_probe.txt -- START" : "done (no card) -- START");
    keepLog();
    (void)argc;
    (void)argv;
    while (true)
    {
        swiWaitForVBlank();
        scanKeys();
        if (keysDown() & KEY_START)
            break;
    }
    return 0;
}
