// The copy probe: the library's memcpy and memset against ones in bursts of
// eight and of four words (Kuratius's register choice: r3, r12 and lr carry
// data, as the call frees them or saves them anyway), at the game's sizes,
// and the game's own (source/HwCopy.s, linked here as the game links it:
// "lib" is the library's, called by its __real_ name).
//
// Every figure is bus-clock ticks per call (33.5 MHz on a DS and a DSi
// alike), the cost of the measuring taken off.
//  - "warm": code and data in the caches.
//  - "cold code": the instruction cache emptied before each call (the
//    routine runs from main RAM, as the library's does).
//  - "cold all": both caches emptied, the source read from main RAM.
// The pages copy into main RAM, then into VRAM (bank A, not cached: every
// store goes through the write buffer), then fill main RAM, then VRAM.
//
// "bad" is how many answers were wrong, over every length 0..95 at every
// alignment of both ends (of the destination, for a fill) and the timed
// ones: it must be 0.
//
// A turns the page.

#include <cstdint>
#include <cstdio>
#include <cstring>

#include <nds.h>

extern "C"
{
    std::uint32_t timeCopy(const void *routine, void *to, const void *from, std::uint32_t n);
    void copyNull();
    void *copy8(void *to, const void *from, std::size_t n);
    void *copy4(void *to, const void *from, std::size_t n);
    void *set8(void *to, int c, std::size_t n);
    void *set4(void *to, int c, std::size_t n);
    void *__real_memcpy(void *to, const void *from, std::size_t n);
    void *__real_memset(void *to, int c, std::size_t n);
    void *__wrap_memcpy(void *to, const void *from, std::size_t n);
    void *__wrap_memset(void *to, int c, std::size_t n);
}

namespace
{
    using Copy = void *(*)(void *, const void *, std::size_t);
    using Fill = void *(*)(void *, int, std::size_t);

    struct Variant
    {
        const char *name;
        const void *routine;
    };
    constexpr int kVariantCount = 4;
    const Variant kCopies[kVariantCount] = {
        {"lib", reinterpret_cast<const void *>(__real_memcpy)},
        {"8reg", reinterpret_cast<const void *>(copy8)},
        {"4reg", reinterpret_cast<const void *>(copy4)},
        {"game", reinterpret_cast<const void *>(__wrap_memcpy)},
    };
    const Variant kFills[kVariantCount] = {
        {"lib", reinterpret_cast<const void *>(__real_memset)},
        {"8reg", reinterpret_cast<const void *>(set8)},
        {"4reg", reinterpret_cast<const void *>(set4)},
        {"game", reinterpret_cast<const void *>(__wrap_memset)},
    };

    const int kSizes[] = {16, 32, 90, 256, 4096};
    constexpr int kSizeCount = sizeof kSizes / sizeof kSizes[0];
    constexpr int kRuns = 32;
    constexpr int kMost = 4096;
    constexpr int kGuard = 64;
    // A fill's byte, with bits above it the routine must leave out.
    constexpr int kFillValue = 0x35A;
    constexpr std::uint8_t kFillByte = 0x5A;

    enum Cold
    {
        Warm,
        ColdCode,
        ColdAll,
    };
    const char *const kColdNames[] = {"warm", "cold code", "cold all"};

    alignas(32) std::uint8_t source[kMost + kGuard];
    alignas(32) std::uint8_t ram[kMost + kGuard];
    std::uint8_t *const vram = reinterpret_cast<std::uint8_t *>(VRAM_A);

    int badCopy[kVariantCount];
    int badFill[kVariantCount];
    int nullTenths = 0;

    void fillSource()
    {
        std::uint32_t v = 0x12345678;
        for (std::uint8_t &b : source)
        {
            v = v * 1664525u + 1013904223u;
            b = static_cast<std::uint8_t>(v >> 24);
        }
    }

    // A destination's bytes and what lies past them, in halfwords where VRAM
    // takes no byte stores.
    void clear(std::uint8_t *to, int n)
    {
        for (int i = 0; i < n + kGuard; i += 2)
            *reinterpret_cast<std::uint16_t *>(to + i) = 0xA5A5;
    }
    bool guardKept(const std::uint8_t *to, int n)
    {
        for (int i = n; i < (n + kGuard) / 2 * 2; ++i)
            if (to[i] != 0xA5)
                return false;
        return true;
    }
    bool copied(const std::uint8_t *to, const std::uint8_t *from, int n)
    {
        for (int i = 0; i < n; ++i)
            if (to[i] != from[i])
                return false;
        return guardKept(to, n);
    }
    bool filled(const std::uint8_t *to, int n)
    {
        for (int i = 0; i < n; ++i)
            if (to[i] != kFillByte)
                return false;
        return guardKept(to, n);
    }

    // Every length 0..95 at every alignment, into main RAM.
    void checkAll()
    {
        for (int v = 0; v < kVariantCount; ++v)
            for (int n = 0; n < 96; ++n)
                for (int a = 0; a < 4; ++a)
                {
                    for (int b = 0; b < 4; ++b)
                    {
                        clear(ram, n + 4);
                        void *answer = reinterpret_cast<Copy>(kCopies[v].routine)(ram + a, source + b, n);
                        badCopy[v] += answer != ram + a || !copied(ram + a, source + b, n);
                        for (int i = 0; i < a; ++i)
                            badCopy[v] += ram[i] != 0xA5;
                    }
                    clear(ram, n + 4);
                    void *answer = reinterpret_cast<Fill>(kFills[v].routine)(ram + a, kFillValue, n);
                    badFill[v] += answer != ram + a || !filled(ram + a, n);
                    for (int i = 0; i < a; ++i)
                        badFill[v] += ram[i] != 0xA5;
                }
    }

    int measure(const void *routine, bool fill, std::uint8_t *to, int n, Cold cold, int *wrong)
    {
        const void *from = fill ? reinterpret_cast<const void *>(kFillValue) : source;
        std::uint32_t total = 0;
        for (int r = 0; r < kRuns; ++r)
        {
            if (wrong != nullptr)
                clear(to, n);
            if (cold == ColdAll)
                DC_FlushAll();
            if (cold != Warm)
                IC_InvalidateAll();
            total += timeCopy(routine, to, from, n);
            if (wrong != nullptr)
            {
                DC_FlushRange(to, n + kGuard);
                *wrong += !(fill ? filled(to, n) : copied(to, source, n));
            }
        }
        return static_cast<int>(total * 10 / kRuns);
    }

    void cell(int tenths)
    {
        if (tenths < 0)
            tenths = 0;
        if (tenths >= 10000)
            printf("%6d", tenths / 10);
        else
            printf("%4d.%d", tenths / 10, tenths % 10);
    }

    void page(bool fill, const char *where, std::uint8_t *to)
    {
        const Variant *variants = fill ? kFills : kCopies;
        int *bad = fill ? badFill : badCopy;
        consoleClear();
        printf("%s %s (%s)\n", fill ? "Fill" : "Copy into", where, isDSiMode() ? "DSi" : "DS");
        printf("size");
        for (int v = 0; v < kVariantCount; ++v)
            printf("%6s", variants[v].name);
        printf("\n");
        const int saved = REG_IME;
        REG_IME = 0;
        for (int c = Warm; c <= ColdAll; ++c)
        {
            printf("%s\n", kColdNames[c]);
            for (int s = 0; s < kSizeCount; ++s)
            {
                printf("%4d", kSizes[s]);
                for (int v = 0; v < kVariantCount; ++v)
                {
                    if (c == Warm)
                        measure(variants[v].routine, fill, to, kSizes[s], Warm, nullptr); // into the cache
                    cell(measure(variants[v].routine, fill, to, kSizes[s], static_cast<Cold>(c), &bad[v]) -
                         nullTenths);
                }
                printf("\n");
            }
        }
        REG_IME = saved;
        printf("bad ");
        for (int v = 0; v < kVariantCount; ++v)
            printf("%6d", bad[v]);
        printf("\n");
    }

    void waitForA()
    {
        printf("A: next page");
        for (;;)
        {
            swiWaitForVBlank();
            scanKeys();
            if (keysDown() & KEY_A)
                return;
        }
    }
} // namespace

int main()
{
    consoleDemoInit();
    if (isDSiMode())
        setCpuClock(true); // as the game runs
    vramSetBankA(VRAM_A_LCD);

    TIMER_DATA(0) = 0;
    TIMER_CR(0) = TIMER_ENABLE | TIMER_DIV_1;

    fillSource();
    DC_FlushAll();
    checkAll();

    // What measuring takes, with no routine in it.
    {
        const int saved = REG_IME;
        REG_IME = 0;
        const void *none = reinterpret_cast<const void *>(copyNull);
        measure(none, false, ram, 0, Warm, nullptr);
        nullTenths = measure(none, false, ram, 0, Warm, nullptr);
        REG_IME = saved;
    }

    for (;;)
    {
        page(false, "main RAM", ram);
        waitForA();
        page(false, "VRAM", vram);
        waitForA();
        page(true, "main RAM", ram);
        waitForA();
        page(true, "VRAM", vram);
        waitForA();
    }
}
