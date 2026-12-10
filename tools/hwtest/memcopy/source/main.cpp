// The copy probe: the library's memcpy against copies in bursts of eight and
// of four words (Kuratius's register choice: r3, r12 and lr carry data, as
// the call frees them or saves them anyway), at the game's sizes of copy.
//
// Every figure is bus-clock ticks per call (33.5 MHz on a DS and a DSi
// alike), the cost of the measuring taken off.
//  - "warm": code and data in the caches.
//  - "cold code": the instruction cache emptied before each call (the copy
//    runs from main RAM, as the library's does).
//  - "cold all": both caches emptied, the source read from main RAM.
// The first page copies into main RAM, the second into VRAM (bank A, not
// cached: every store goes through the write buffer).
//
// "bad" is how many copies were wrong, over every length 0..95 at every
// alignment of both ends and the timed ones: it must be 0.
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
    void *copy4x2(void *to, const void *from, std::size_t n);
}

namespace
{
    using Copy = void *(*)(void *, const void *, std::size_t);

    struct Variant
    {
        const char *name;
        Copy copy;
    };
    const Variant kVariants[] = {
        {"lib", memcpy},
        {"8reg", copy8},
        {"4reg", copy4},
        {"4x2", copy4x2},
    };
    constexpr int kVariantCount = sizeof kVariants / sizeof kVariants[0];

    const int kSizes[] = {16, 32, 90, 256, 4096};
    constexpr int kSizeCount = sizeof kSizes / sizeof kSizes[0];
    constexpr int kRuns = 32;
    constexpr int kMost = 4096;
    constexpr int kGuard = 64;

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

    int bad[kVariantCount];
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

    // A copy's end and what lies past it, in halfwords where VRAM takes no
    // byte stores.
    void clear(std::uint8_t *to, int n)
    {
        for (int i = 0; i < n + kGuard; i += 2)
            *reinterpret_cast<std::uint16_t *>(to + i) = 0xA5A5;
    }
    bool right(const std::uint8_t *to, const std::uint8_t *from, int n)
    {
        for (int i = 0; i < n; ++i)
            if (to[i] != from[i])
                return false;
        for (int i = n; i < (n + kGuard) / 2 * 2; ++i)
            if (to[i] != 0xA5)
                return false;
        return true;
    }

    // Every length 0..95 at every alignment of both ends, into main RAM.
    void checkAll()
    {
        for (int v = 0; v < kVariantCount; ++v)
            for (int n = 0; n < 96; ++n)
                for (int a = 0; a < 4; ++a)
                    for (int b = 0; b < 4; ++b)
                    {
                        clear(ram, n + 4);
                        void *answer = kVariants[v].copy(ram + a, source + b, n);
                        bad[v] += answer != ram + a || !right(ram + a, source + b, n);
                        for (int i = 0; i < a; ++i)
                            bad[v] += ram[i] != 0xA5;
                    }
    }

    int measure(Copy copy, std::uint8_t *to, int n, Cold cold, int *wrong)
    {
        std::uint32_t total = 0;
        for (int r = 0; r < kRuns; ++r)
        {
            if (wrong != nullptr)
                clear(to, n);
            if (cold == ColdAll)
                DC_FlushAll();
            if (cold != Warm)
                IC_InvalidateAll();
            total += timeCopy(reinterpret_cast<const void *>(copy), to, source, n);
            if (wrong != nullptr)
            {
                DC_FlushRange(to, n + kGuard);
                *wrong += !right(to, source, n);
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

    void page(const char *where, std::uint8_t *to)
    {
        consoleClear();
        printf("Copy into %s (%s)\n", where, isDSiMode() ? "DSi" : "DS");
        printf("size");
        for (const Variant &v : kVariants)
            printf("%6s", v.name);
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
                        measure(kVariants[v].copy, to, kSizes[s], Warm, nullptr); // into the cache
                    cell(measure(kVariants[v].copy, to, kSizes[s], static_cast<Cold>(c), &bad[v]) - nullTenths);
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

    // What measuring takes, with no copy in it.
    {
        const int saved = REG_IME;
        REG_IME = 0;
        measure(reinterpret_cast<Copy>(copyNull), ram, 0, Warm, nullptr);
        nullTenths = measure(reinterpret_cast<Copy>(copyNull), ram, 0, Warm, nullptr);
        REG_IME = saved;
    }

    for (;;)
    {
        page("main RAM", ram);
        waitForA();
        page("VRAM", vram);
        waitForA();
    }
}
