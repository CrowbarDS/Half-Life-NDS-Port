// The two-pass probe: can a DSi show two 3D passes as one picture, at 30
// pictures a second, with video memory banks C and D and a picture in main
// RAM -- as of0a0's Osprey would be drawn, the outside in one pass and the
// cabin in the other?
//
// The frames go in pairs:
//   OUTSIDE  The 3D layer draws the outside: a field of textured triangles
//            turning round the viewer, their textures read from bank C (a
//            texture slot). The screen shows the last whole picture, out of
//            main RAM (main-memory display, a DMA feeding it). The 3D layer
//            is captured into bank D.
//   CABIN    Bank D is a background behind the 3D layer, which draws the
//            cabin -- a frame round a window and two people -- over a clear
//            of nothing. The whole picture is captured into bank C. Between
//            this frame and the next, bank C's picture is copied to main RAM
//            and bank C is made a texture slot again: before line 214, where
//            the 3D engine starts on the next frame.
//
// The outside's triangles on the left wear a checker kept in the last 32 KB
// of bank C, those on the right one kept at its start: the capture writes
// 96 KB there every cabin frame, so the right ones show bits of the picture.
// That is what the cabin's capture leaves of bank C for textures.
//
// It goes through every way by itself, six seconds each (A and B still
// change it at once):
//   A  how the picture goes from bank C to main RAM:
//        vblank   NDMA 2, all of it at the vertical blank
//        chase    NDMA 2 started by each horizontal blank of the cabin frame,
//                 a line behind the capture; the last line at the vertical
//                 blank
//        cpu      the CPU, at the vertical blank (to compare)
//   B  what feeds the main-memory display: NDMA 1 in start mode 9 (written
//      up as probably main-memory display), or DMA 2 in its main-memory
//      display mode.
//
// Every 120 frames, on the screen and added to twopass_probe.txt at the
// card's root: the copy's mean and worst time (us), the worst line it ended
// on, how many copies ended at or after line 214 (late: the outside's
// textures were read before bank C was theirs again), and how many outside
// frames the feed had not finished by the next vertical blank.
//
// Look for: the outside turning behind the cabin, steady; the left checkers
// whole; the cabin not flickering.

#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>

#include <fat.h>
#include <nds.h>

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

    void keepLog()
    {
        if (!card || logWritten == logLength)
            return;
        for (const char *root : cardRoots)
        {
            char path[64];
            std::snprintf(path, sizeof(path), "%stwopass_probe.txt", root);
            if (FILE *f = std::fopen(path, "a"))
            {
                std::fwrite(logText + logWritten, 1, logLength - logWritten, f);
                std::fclose(f);
                logWritten = logLength;
                return;
            }
        }
    }

    // (Bus ticks, 33.513982 MHz.)
    std::uint32_t micro(std::uint32_t ticks) { return static_cast<std::uint32_t>(ticks * 1000ull / 33514); }

    // ------------------------------------------------------- the picture
    constexpr int kWords = 256 * 192 / 2;
    constexpr int kLineWords = 256 / 2;
    alignas(32) std::uint16_t picture[256 * 192];

    // ------------------------------------------------------------ choices
    enum Copy
    {
        kCopyVblank,
        kCopyChase,
        kCopyCpu,
        kCopies
    };
    const char *copyName[kCopies] = {"vblank", "chase", "cpu"};
    int copy = kCopyVblank;
    bool feedNdma = true;
    bool dsi = false;

    // ------------------------------------------------------------ textures
    // An 8x8 direct-colour checker at an offset into bank C (slot 2 of the
    // texture space starts at 0x40000).
    void checker(std::uint32_t offset, std::uint16_t a, std::uint16_t b)
    {
        auto *at = reinterpret_cast<std::uint16_t *>(reinterpret_cast<std::uint8_t *>(VRAM_C) + offset);
        for (int y = 0; y < 8; ++y)
            for (int x = 0; x < 8; ++x)
                at[y * 8 + x] = static_cast<std::uint16_t>((((x ^ y) & 4) ? a : b) | 0x8000);
    }
    constexpr std::uint32_t kKeptTexel = 0x1F000;  // the last 32 KB: the capture leaves it
    constexpr std::uint32_t kLostTexel = 0x00000;  // the first 96 KB: the capture writes it
    std::uint32_t texParam(std::uint32_t offset)
    {
        return ((0x40000 + offset) >> 3) | (1u << 16) | (1u << 17) | (7u << 26); // 8x8, repeat, direct
    }

    // ------------------------------------------------------------- scenes
    constexpr int kTriangles = 700;
    struct Tri
    {
        std::int16_t x, y, z;
    };
    Tri tris[kTriangles];

    void vertex(int x, int y, int z)
    {
        GFX_VERTEX16 = static_cast<std::uint32_t>((y & 0xFFFF) << 16 | (x & 0xFFFF));
        GFX_VERTEX16 = static_cast<std::uint32_t>(z & 0xFFFF);
    }

    void makeOutside()
    {
        std::uint32_t seed = 7;
        for (Tri &t : tris)
        {
            seed = seed * 1103515245u + 12345u;
            const int angle = static_cast<int>((seed >> 8) & 0x7FFF);
            const int radius = 2 * 4096 + static_cast<int>((seed >> 16) % (5 * 4096));
            t.x = static_cast<std::int16_t>(radius * sinLerp(static_cast<std::int16_t>(angle)) >> 12);
            t.z = static_cast<std::int16_t>(radius * cosLerp(static_cast<std::int16_t>(angle)) >> 12);
            seed = seed * 1103515245u + 12345u;
            t.y = static_cast<std::int16_t>(static_cast<int>((seed >> 16) % (4 * 4096)) - 2 * 4096);
        }
    }

    void drawOutside(int turn)
    {
        glMatrixMode(GL_MODELVIEW);
        glLoadIdentity();
        glRotateYi(turn);
        GFX_POLY_FORMAT = POLY_ALPHA(31) | POLY_CULL_NONE | POLY_ID(1);
        GFX_COLOR = RGB15(31, 31, 31);
        constexpr int s = 2400; // a triangle's size
        for (int half = 0; half < 2; ++half)
        {
            GFX_TEX_FORMAT = texParam(half == 0 ? kKeptTexel : kLostTexel);
            GFX_BEGIN = GL_TRIANGLES;
            for (int i = half; i < kTriangles; i += 2)
            {
                const Tri &t = tris[i];
                GFX_TEX_COORD = TEXTURE_PACK(inttot16(0), inttot16(0));
                vertex(t.x, t.y, t.z);
                GFX_TEX_COORD = TEXTURE_PACK(inttot16(8), inttot16(0));
                vertex(t.x + s, t.y, t.z);
                GFX_TEX_COORD = TEXTURE_PACK(inttot16(0), inttot16(8));
                vertex(t.x, t.y + s, t.z);
            }
            GFX_END = 0;
        }
    }

    void quad(int x0, int y0, int x1, int y1, int z, std::uint16_t colour)
    {
        GFX_COLOR = colour;
        GFX_BEGIN = GL_QUADS;
        vertex(x0, y0, z);
        vertex(x0, y1, z);
        vertex(x1, y1, z);
        vertex(x1, y0, z);
        GFX_END = 0;
    }

    void drawCabin(int turn)
    {
        glMatrixMode(GL_MODELVIEW);
        glLoadIdentity();
        GFX_TEX_FORMAT = 0;
        GFX_POLY_FORMAT = POLY_ALPHA(31) | POLY_CULL_NONE | POLY_ID(2);
        constexpr int z = -4096; // one unit ahead
        const std::uint16_t wall = RGB15(12, 13, 10);
        // The frame round the window (the window: x -0.5..0.5, y -0.3..0.4).
        quad(-4096, 1640, 4096, 4096, z, wall);
        quad(-4096, -4096, 4096, -1230, z, wall);
        quad(-4096, -1230, -2048, 1640, z, wall);
        quad(2048, -1230, 4096, 1640, z, wall);
        // Two people, one swaying (the cabin moves too).
        const int sway = sinLerp(static_cast<std::int16_t>(turn * 3)) >> 4;
        quad(-3600, -4096, -2600, -300, z + 400, RGB15(20, 16, 10));
        quad(2500 + sway, -4096, 3500 + sway, 0, z + 400, RGB15(8, 18, 8));
    }

    // ------------------------------------------------------- the frames
    enum Kind
    {
        kOutside,
        kCabin
    };

    // The copy's measures, over a report's frames.
    std::uint32_t copies = 0, copyTicks = 0, copyWorst = 0, lineWorst = 0, late = 0, feedLate = 0, chaseLate = 0;

    volatile bool chaseArmed = false; // (read by the line-1 interrupt)

    void startChase()
    {
        REG_NDMA_SRC(2) = reinterpret_cast<std::uint32_t>(VRAM_C);
        REG_NDMA_DEST(2) = reinterpret_cast<std::uint32_t>(picture);
        REG_NDMA_LENGTH(2) = 191 * kLineWords;
        REG_NDMA_BLENGTH(2) = kLineWords;
        REG_NDMA_BDELAY(2) = 0;
        REG_NDMA_CR(2) = NDMA_ENABLE | NDMA_SRC_INC | NDMA_DST_INC | NDMA_START_HBL | (7u << 16);
    }

    void onLine()
    {
        if (!chaseArmed)
            return;
        chaseArmed = false;
        startChase();
    }

    /// Bank C's picture to main RAM, at the vertical blank before an
    /// outside frame; then bank C a texture slot again.
    void copyPicture()
    {
        cpuStartTiming(0);
        if (copy == kCopyVblank && dsi)
        {
            REG_NDMA_SRC(2) = reinterpret_cast<std::uint32_t>(VRAM_C);
            REG_NDMA_DEST(2) = reinterpret_cast<std::uint32_t>(picture);
            REG_NDMA_LENGTH(2) = kWords;
            REG_NDMA_BLENGTH(2) = kWords;
            REG_NDMA_BDELAY(2) = 0;
            REG_NDMA_CR(2) = NDMA_ENABLE | NDMA_SRC_INC | NDMA_DST_INC | NDMA_START_NOW;
            while (REG_NDMA_CR(2) & NDMA_BUSY)
            {
            }
        }
        else if (copy == kCopyChase && dsi)
        {
            if (REG_NDMA_CR(2) & NDMA_BUSY)
            {
                ++chaseLate;
                REG_NDMA_CR(2) = 0;
            }
            // (The last line: the horizontal blanks end with the picture.)
            REG_NDMA_SRC(2) = reinterpret_cast<std::uint32_t>(VRAM_C) + 191 * 512;
            REG_NDMA_DEST(2) = reinterpret_cast<std::uint32_t>(picture) + 191 * 512;
            REG_NDMA_LENGTH(2) = kLineWords;
            REG_NDMA_BLENGTH(2) = kLineWords;
            REG_NDMA_BDELAY(2) = 0;
            REG_NDMA_CR(2) = NDMA_ENABLE | NDMA_SRC_INC | NDMA_DST_INC | NDMA_START_NOW;
            while (REG_NDMA_CR(2) & NDMA_BUSY)
            {
            }
        }
        else
        {
            std::memcpy(picture, VRAM_C, sizeof(picture));
            DC_FlushRange(picture, sizeof(picture));
        }
        const std::uint32_t ticks = cpuEndTiming();
        const std::uint32_t line = REG_VCOUNT;
        VRAM_C_CR = VRAM_ENABLE | VRAM_C_TEXTURE_SLOT2;
        ++copies;
        copyTicks += ticks;
        copyWorst = ticks > copyWorst ? ticks : copyWorst;
        // (Lines count on to 262 and round to 0.)
        const std::uint32_t after = line < 192 ? line + 263 : line;
        lineWorst = after > lineWorst ? after : lineWorst;
        late += after >= 214 ? 1 : 0;
    }

    void startFeed()
    {
        if (feedNdma && dsi)
        {
            REG_NDMA_SRC(1) = reinterpret_cast<std::uint32_t>(picture);
            REG_NDMA_DEST(1) = reinterpret_cast<std::uint32_t>(&REG_DISP_MMEM_FIFO);
            REG_NDMA_LENGTH(1) = kWords;
            REG_NDMA_BLENGTH(1) = 4;
            REG_NDMA_BDELAY(1) = 0;
            REG_NDMA_CR(1) = NDMA_ENABLE | NDMA_SRC_INC | NDMA_DST_FIX | (9u << 24) | (2u << 16);
        }
        else
        {
            DMA_SRC(2) = reinterpret_cast<std::uint32_t>(picture);
            DMA_DEST(2) = reinterpret_cast<std::uint32_t>(&REG_DISP_MMEM_FIFO);
            DMA_CR(2) = DMA_ENABLE | DMA_32_BIT | DMA_DST_FIX | DMA_DISP_FIFO | DMA_REPEAT | 4;
        }
    }

    void stopFeed()
    {
        if (dsi && (REG_NDMA_CR(1) & NDMA_BUSY))
        {
            ++feedLate;
            REG_NDMA_CR(1) = 0;
        }
        DMA_CR(2) = 0;
    }

    /// Made ready, in the vertical blank, for the frame that comes next.
    void ready(Kind next)
    {
        if (next == kOutside)
        {
            copyPicture();
            VRAM_D_CR = VRAM_ENABLE | VRAM_D_LCD;
            REG_DISPCNT = (REG_DISPCNT & ~(3u << 16)) | (3u << 16); // main-memory display
            startFeed();
            REG_DISPCAPCNT = DCAP_ENABLE | DCAP_MODE(DCAP_MODE_A) | DCAP_SRC_A(DCAP_SRC_A_3DONLY) |
                             DCAP_SIZE(DCAP_SIZE_256x192) | DCAP_BANK(DCAP_BANK_VRAM_D) | DCAP_OFFSET(0);
        }
        else
        {
            stopFeed();
            VRAM_D_CR = VRAM_ENABLE | VRAM_D_MAIN_BG_0x06000000;
            VRAM_C_CR = VRAM_ENABLE | VRAM_C_LCD;
            REG_DISPCNT = (REG_DISPCNT & ~(3u << 16)) | (1u << 16); // the layers
            REG_DISPCAPCNT = DCAP_ENABLE | DCAP_MODE(DCAP_MODE_A) | DCAP_SRC_A(DCAP_SRC_A_COMPOSITED) |
                             DCAP_SIZE(DCAP_SIZE_256x192) | DCAP_BANK(DCAP_BANK_VRAM_C) | DCAP_OFFSET(0);
            if (copy == kCopyChase && dsi)
                chaseArmed = true;
        }
    }

    void report(int frames)
    {
        say("%-6s %-4s | copy %4lu/%4lu us, line %3lu, late %lu | feed late %lu chase late %lu (%d fr)",
            copyName[copy], feedNdma && dsi ? "ndma" : "dma",
            static_cast<unsigned long>(copies ? micro(copyTicks / copies) : 0),
            static_cast<unsigned long>(micro(copyWorst)), static_cast<unsigned long>(lineWorst % 263),
            static_cast<unsigned long>(late), static_cast<unsigned long>(feedLate),
            static_cast<unsigned long>(chaseLate), frames);
        keepLog();
        copies = copyTicks = copyWorst = lineWorst = late = feedLate = chaseLate = 0;
    }
} // namespace

int main()
{
    defaultExceptionHandler();
    videoSetModeSub(MODE_0_2D);
    vramSetBankH(VRAM_H_SUB_BG);
    consoleInit(nullptr, 0, BgType_Text4bpp, BgSize_T_256x256, 15, 0, false, true);
    dsi = isDSiMode();
    card = fatInitDefault();
    say("two-pass probe (%s)", dsi ? "DSi" : "DS: no NDMA, cpu/dma only");
    say("A: copy way  B: feed way");

    // Bank C: the outside's textures (and, every cabin frame, the picture).
    vramSetBankC(VRAM_C_LCD);
    std::memset(VRAM_C, 0, 128 * 1024);
    checker(kKeptTexel, RGB15(31, 31, 0), RGB15(31, 0, 0));
    checker(kLostTexel, RGB15(0, 31, 31), RGB15(0, 0, 31));
    vramSetBankD(VRAM_D_LCD);
    std::memset(VRAM_D, 0, 128 * 1024);
    std::memset(picture, 0, sizeof(picture));
    DC_FlushRange(picture, sizeof(picture));

    videoSetMode(MODE_5_3D | DISPLAY_BG3_ACTIVE);
    REG_BG0CNT = BG_PRIORITY(0);
    REG_BG3CNT = BG_BMP16_256x256 | BG_BMP_BASE(0) | BG_PRIORITY(3);
    REG_BG3PA = 1 << 8;
    REG_BG3PB = 0;
    REG_BG3PC = 0;
    REG_BG3PD = 1 << 8;
    REG_BG3X = 0;
    REG_BG3Y = 0;

    glInit();
    glEnable(GL_TEXTURE_2D);
    glViewport(0, 0, 255, 191);
    glClearPolyID(63);
    glClearDepth(0x7FFF);
    // Cleared to nothing in both passes (not switched between them: when the
    // engine reads it is not when the game writes it). What neither pass
    // covers is the sky: the backdrop, behind bank D's picture, whose
    // nothing (alpha 0) the outside's clear left.
    GFX_CLEAR_COLOR = (0u << 16) | (63u << 24);
    BG_PALETTE[0] = RGB15(6, 10, 20);
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    gluPerspective(60, 256.0 / 192.0, 0.1, 9);
    makeOutside();

    irqSet(IRQ_VCOUNT, onLine);
    SetYtrigger(1);
    irqEnable(IRQ_VCOUNT);

    Kind showing = kCabin;
    int turn = 0, frames = 0;
    vramSetBankC(VRAM_C_TEXTURE_SLOT2);
    for (;;)
    {
        // The next frame's geometry (it is drawn, and shown, after the blank).
        const Kind next = showing == kCabin ? kOutside : kCabin;
        if (next == kOutside)
        {
            turn += 40;
            drawOutside(turn);
        }
        else
            drawCabin(turn);
        glFlush(0);
        swiWaitForVBlank();
        ready(next);
        showing = next;

        scanKeys();
        std::uint32_t down = keysDown();
        // (By itself, each way three reports long, then the next: the whole
        // log with no button pressed.)
        static int reports = 0;
        if (++frames >= 120 || (down & (KEY_A | KEY_B)))
        {
            report(frames);
            frames = 0;
            if (++reports == 3 && !(down & (KEY_A | KEY_B)))
            {
                down |= KEY_A;
                if (copy == kCopies - 1)
                    down |= KEY_B;
            }
            if (down & (KEY_A | KEY_B))
                reports = 0;
            if (down & KEY_A)
                copy = (copy + 1) % kCopies;
            if (down & KEY_B)
                feedNdma = !feedNdma;
            if (down & (KEY_A | KEY_B))
                say("-> %s, feed %s", copyName[copy], feedNdma && dsi ? "ndma" : "dma");
        }
    }
}
