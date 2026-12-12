// The copy probe: the library's memcpy and memset against ones in bursts of
// eight and of four words (Kuratius's register choice: r3, r12 and lr carry
// data, as the call frees them or saves them anyway), a copy of eight words
// in FIQ mode's own registers (his too: nothing pushed), at the game's sizes,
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
// store goes through the write buffer), then fill main RAM, then VRAM; the
// last moves main RAM over itself by 4 bytes, up ("u.": the library and the
// game copy from the end) and down ("d.": both copy forward), the library's
// memmove and the game's. Then the library's memcmp against compares of a
// word a turn and of four words of each, and the game's (all of equal
// bytes: the whole length read). Then the library's strlen against two of
// a word a turn (each byte tested, and (x - 0x01010101) & ~x & 0x80808080)
// and the game's, on strings that start on a word and a byte past one.
// Then the library's strcmp against one of a byte a turn in ARM, one of a
// word a turn (the end tested in the word at once) and the game's, on
// equal strings (the whole length read), then on strings of 32 bytes that
// differ first at the place each row gives.
//
// "bad" is how many answers were wrong, over every length 0..95 at every
// alignment of both ends (of the destination, for a fill; and for a move,
// at overlaps of -36..36 bytes and apart) and the timed ones (not for a
// move, whose data the timing moves; and for a compare, against equal
// bytes and against one, then two, that differ; and for a length, every
// length 0..95 at every alignment, its bytes and what follows of every
// kind; and for a string compare, every pair of lengths 0..40 at every
// alignment of both, equal, one ending first, and differing at every place
// and both ways): it must be 0.
//
// A turns the page.

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <initializer_list>

#include <nds.h>

extern "C"
{
    std::uint32_t timeCopy(const void *routine, void *to, const void *from, std::uint32_t n);
    void copyNull();
    void *copy8(void *to, const void *from, std::size_t n);
    void *copyFiq(void *to, const void *from, std::size_t n);
    void *set8(void *to, int c, std::size_t n);
    void *set4(void *to, int c, std::size_t n);
    void *__real_memcpy(void *to, const void *from, std::size_t n);
    void *__real_memset(void *to, int c, std::size_t n);
    void *__wrap_memcpy(void *to, const void *from, std::size_t n);
    void *__wrap_memset(void *to, int c, std::size_t n);
    void *__real_memmove(void *to, const void *from, std::size_t n);
    void *__wrap_memmove(void *to, const void *from, std::size_t n);
    int cmp1(const void *a, const void *b, std::size_t n);
    int cmp4(const void *a, const void *b, std::size_t n);
    int __real_memcmp(const void *a, const void *b, std::size_t n);
    int __wrap_memcmp(const void *a, const void *b, std::size_t n);
    std::size_t lenTst(const char *s);
    std::size_t lenMagic(const char *s);
    std::size_t __real_strlen(const char *s);
    std::size_t __wrap_strlen(const char *s);
    int scmpByte(const char *a, const char *b);
    int scmpMagic(const char *a, const char *b);
    int __real_strcmp(const char *a, const char *b);
    int __wrap_strcmp(const char *a, const char *b);
}

namespace
{
    using Copy = void *(*)(void *, const void *, std::size_t);
    using Fill = void *(*)(void *, int, std::size_t);

    struct Variant
    {
        const char *name;
        const void *routine;
        int shift = 0; // (a move's: where it puts the bytes, from where they were)
    };
    constexpr int kVariantCount = 4;
    const Variant kCopies[kVariantCount] = {
        {"lib", reinterpret_cast<const void *>(__real_memcpy)},
        {"8reg", reinterpret_cast<const void *>(copy8)},
        {"fiq", reinterpret_cast<const void *>(copyFiq)},
        {"game", reinterpret_cast<const void *>(__wrap_memcpy)},
    };
    const Variant kFills[kVariantCount] = {
        {"lib", reinterpret_cast<const void *>(__real_memset)},
        {"8reg", reinterpret_cast<const void *>(set8)},
        {"4reg", reinterpret_cast<const void *>(set4)},
        {"game", reinterpret_cast<const void *>(__wrap_memset)},
    };
    const Variant kMoves[kVariantCount] = {
        {"u.lib", reinterpret_cast<const void *>(__real_memmove), 4},
        {"u.gam", reinterpret_cast<const void *>(__wrap_memmove), 4},
        {"d.lib", reinterpret_cast<const void *>(__real_memmove), -4},
        {"d.gam", reinterpret_cast<const void *>(__wrap_memmove), -4},
    };
    using Compare = int (*)(const void *, const void *, std::size_t);
    const Variant kCompares[kVariantCount] = {
        {"lib", reinterpret_cast<const void *>(__real_memcmp)},
        {"1w", reinterpret_cast<const void *>(cmp1)},
        {"4w", reinterpret_cast<const void *>(cmp4)},
        {"game", reinterpret_cast<const void *>(__wrap_memcmp)},
    };
    using Length = std::size_t (*)(const char *);
    const Variant kLengths[kVariantCount] = {
        {"lib", reinterpret_cast<const void *>(__real_strlen)},
        {"tst", reinterpret_cast<const void *>(lenTst)},
        {"magic", reinterpret_cast<const void *>(lenMagic)},
        {"game", reinterpret_cast<const void *>(__wrap_strlen)},
    };
    int lengthOffset = 0; // (where the strings start: past a word boundary)
    using StringCompare = int (*)(const char *, const char *);
    const Variant kStringCompares[kVariantCount] = {
        {"lib", reinterpret_cast<const void *>(__real_strcmp)},
        {"byte", reinterpret_cast<const void *>(scmpByte)},
        {"magic", reinterpret_cast<const void *>(scmpMagic)},
        {"game", reinterpret_cast<const void *>(__wrap_strcmp)},
    };
    // (A string compare's second page: where its strings of 32 differ first.)
    const int kPlaces[] = {0, 1, 3, 7, 31};
    constexpr int kPlaceLength = 32;
    enum Kind
    {
        CopyKind,
        FillKind,
        MoveKind,
        CompareKind,
        LengthKind,
        StringEqualKind,
        StringDifferKind,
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
    alignas(32) std::uint8_t other[kMost + kGuard]; // (a string compare's second string)
    std::uint8_t *const vram = reinterpret_cast<std::uint8_t *>(VRAM_A);

    int badCopy[kVariantCount];
    int badFill[kVariantCount];
    int badMove[kVariantCount];
    int badCompare[kVariantCount];
    int badLength[kVariantCount];
    int badString[kVariantCount];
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

    // The FIQ-mode copy under interrupts (checkUnderIrq): a timer's handler,
    // every ~90 us, copies with it too while the program's copies are on.
    constexpr int kIrqCopy = 40;
    alignas(32) std::uint8_t irqTo[kIrqCopy + kGuard];
    int irqTaken = 0;
    int irqInCopy = 0; // taken while a copy was going on: a chunk let it in
    int irqBad = 0;
    bool copying = false;

    void irqCopy()
    {
        ++irqTaken;
        irqInCopy += copying;
        clear(irqTo, kIrqCopy);
        void *answer = copyFiq(irqTo, source + 64 + (irqTaken & 3) * 4, kIrqCopy);
        irqBad += answer != irqTo || !copied(irqTo, source + 64 + (irqTaken & 3) * 4, kIrqCopy);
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

    // Long FIQ-mode copies at every alignment of both ends' words, under the
    // timer's interrupt, whose handler copies the same way: both checked.
    void checkUnderIrq()
    {
        constexpr int kFiq = 2; // (kCopies' column)
        irqSet(IRQ_TIMER1, irqCopy);
        TIMER_DATA(1) = static_cast<std::uint16_t>(65536 - 3000);
        TIMER_CR(1) = TIMER_ENABLE | TIMER_DIV_1 | TIMER_IRQ_REQ;
        irqEnable(IRQ_TIMER1);
        for (int round = 0; round < 64; ++round)
        {
            const int a = (round & 3) * 4, b = ((round >> 2) & 3) * 4;
            const int n = kMost - 16 - (round % 7);
            clear(ram, n + a);
            copying = true;
            void *answer = copyFiq(ram + a, source + b, n);
            copying = false;
            badCopy[kFiq] += answer != ram + a || !copied(ram + a, source + b, n);
        }
        irqDisable(IRQ_TIMER1);
        TIMER_CR(1) = 0;
        badCopy[kFiq] += irqBad;
    }

    // Moves over every overlap and alignment, against one a byte at a time.
    void checkMoves()
    {
        constexpr int kSpan = 400, kBase = 128;
        static std::uint8_t want[kSpan], held[96];
        const int shifts[] = {-36, -33, -8, -5, -4, -3, -1, 0, 1, 3, 4, 5, 8, 33, 36, 160};
        for (int v = 0; v < kVariantCount; ++v)
            for (int n = 0; n < 96; ++n)
                for (int a = 0; a < 4; ++a)
                    for (int d : shifts)
                    {
                        std::memcpy(ram, source, kSpan);
                        std::memcpy(want, source, kSpan);
                        const int from = kBase + a, to = from + d;
                        for (int i = 0; i < n; ++i)
                            held[i] = want[from + i];
                        for (int i = 0; i < n; ++i)
                            want[to + i] = held[i];
                        void *answer = reinterpret_cast<Copy>(kMoves[v].routine)(ram + to, ram + from, n);
                        badMove[v] += answer != ram + to || std::memcmp(ram, want, kSpan) != 0;
                    }
    }

    // Compares of equal bytes, and of one that differs (both ways, a little
    // and a lot) at the start, through the first words and the middle and at
    // the end, with a later one that differs too; at every
    // alignment of both.
    void checkCompares()
    {
        for (int v = 0; v < kVariantCount; ++v)
        {
            const Compare compare = reinterpret_cast<Compare>(kCompares[v].routine);
            for (int n = 0; n < 96; ++n)
                for (int a = 0; a < 4; ++a)
                    for (int b = 0; b < 4; ++b)
                    {
                        std::uint8_t *const one = ram + a;
                        const std::uint8_t *const two = source + b;
                        for (int i = 0; i < n; ++i)
                            one[i] = two[i];
                        badCompare[v] += compare(one, two, n) != 0;
                        const int places[] = {0, 1, 2, 3, 4, 5, 7, 8, n / 2, n - 2, n - 1};
                        for (int k : places)
                            for (int flip : {0x80, 0x01, 0xFF})
                            {
                                if (k < 0 || k >= n)
                                    continue;
                                one[k] = static_cast<std::uint8_t>(two[k] ^ flip);
                                if (k < n - 1)
                                    one[n - 1] = static_cast<std::uint8_t>(two[n - 1] ^ 0x40);
                                const int want = static_cast<int>(one[k]) - static_cast<int>(two[k]);
                                badCompare[v] += compare(one, two, n) != want;
                                one[k] = two[k];
                                one[n - 1] = two[n - 1];
                            }
                    }
        }
    }

    // Every length 0..95 at every alignment, of bytes of every kind (1, 0x80,
    // 0xFF and the like, those the word test could be fooled by), with what
    // follows the end of every kind too.
    void checkLengths()
    {
        const std::uint8_t kinds[] = {0x01, 0x80, 0xFF, 0x7F, 0x81, 0xFE, 0x20, 0x41};
        for (int v = 0; v < kVariantCount; ++v)
        {
            const Length length = reinterpret_cast<Length>(kLengths[v].routine);
            for (int n = 0; n < 96; ++n)
                for (int a = 0; a < 4; ++a)
                    for (int k = 0; k < 8; ++k)
                    {
                        char *const text = reinterpret_cast<char *>(ram + a);
                        for (int i = 0; i < n; ++i)
                            text[i] = static_cast<char>(i % 3 == 0 ? kinds[(k + i) % 8] : (source[i] | 1));
                        text[n] = 0;
                        for (int i = 1; i < 8; ++i)
                            text[n + i] = static_cast<char>(kinds[(k + i) % 8] & (i & 1 ? 0xFF : 0x00));
                        badLength[v] += length(text) != static_cast<std::size_t>(n);
                    }
        }
    }

    // A string compare by the book, a byte at a time.
    int stringWant(const std::uint8_t *a, const std::uint8_t *b)
    {
        for (;; ++a, ++b)
            if (*a == 0 || *a != *b)
                return static_cast<int>(*a) - static_cast<int>(*b);
    }

    // Every pair of lengths 0..40 at every alignment of both: equal, one
    // ending first, and one byte different, at every place and both ways.
    void checkStrings()
    {
        for (int v = 0; v < kVariantCount; ++v)
        {
            const StringCompare compare = reinterpret_cast<StringCompare>(kStringCompares[v].routine);
            for (int a = 0; a < 4; ++a)
                for (int b = 0; b < 4; ++b)
                    for (int n = 0; n <= 40; ++n)
                        for (int m = 0; m <= 40; ++m)
                        {
                            std::uint8_t *const one = ram + a;
                            std::uint8_t *const two = other + b;
                            for (int i = 0; i < 48; ++i)
                                one[i] = two[i] = static_cast<std::uint8_t>(source[i] | 1);
                            one[n] = 0;
                            two[m] = 0;
                            for (int i = 1; i < 6; ++i) // (what follows: of every kind)
                            {
                                one[n + i] = static_cast<std::uint8_t>(i & 1 ? 0 : 0x80);
                                two[m + i] = 0xFF;
                            }
                            const auto check = [&] {
                                badString[v] += compare(reinterpret_cast<const char *>(one),
                                                        reinterpret_cast<const char *>(two)) != stringWant(one, two);
                            };
                            check();
                            if (n == m)
                                for (int k = 0; k < n; ++k)
                                    for (std::uint8_t flip : {0x80, 0x01, 0xFE})
                                    {
                                        const std::uint8_t was = two[k];
                                        two[k] = static_cast<std::uint8_t>(was ^ flip);
                                        if (two[k] == 0)
                                            two[k] = 0x7F;
                                        check();
                                        two[k] = was;
                                    }
                        }
        }
    }

    int measure(const Variant &variant, Kind kind, std::uint8_t *to, int n, Cold cold, int *wrong)
    {
        const void *routine = variant.routine;
        const void *from = kind == FillKind ? reinterpret_cast<const void *>(kFillValue) : source;
        if (kind == StringEqualKind || kind == StringDifferKind)
        {
            const int length = kind == StringEqualKind ? n : kPlaceLength;
            for (int i = 0; i < length; ++i)
                ram[i] = other[i] = static_cast<std::uint8_t>(source[i] | 1);
            ram[length] = other[length] = 0;
            if (kind == StringDifferKind)
                other[n] = static_cast<std::uint8_t>(ram[n] ^ 0x40);
            to = ram;
            from = other;
            wrong = nullptr;
        }
        if (kind == LengthKind)
        {
            to = ram + lengthOffset;
            for (int i = 0; i < n; ++i)
                to[i] = source[i] | 1;
            to[n] = 0;
            from = nullptr;
            wrong = nullptr;
        }
        if (kind == CompareKind)
        {
            for (int i = 0; i < n; ++i)
                ram[i] = source[i];
            to = ram;
            wrong = nullptr;
        }
        if (kind == MoveKind)
        {
            from = ram + 8;
            to = ram + 8 + variant.shift;
            wrong = nullptr;
        }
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
                *wrong += !(kind == FillKind ? filled(to, n) : copied(to, source, n));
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

    void page(Kind kind, const char *where, std::uint8_t *to)
    {
        const Variant *variants = kind == FillKind      ? kFills
                                  : kind == MoveKind    ? kMoves
                                  : kind == CompareKind ? kCompares
                                  : kind == LengthKind  ? kLengths
                                  : kind == StringEqualKind || kind == StringDifferKind ? kStringCompares
                                                        : kCopies;
        int *bad = kind == FillKind      ? badFill
                   : kind == MoveKind    ? badMove
                   : kind == CompareKind ? badCompare
                   : kind == LengthKind  ? badLength
                   : kind == StringEqualKind || kind == StringDifferKind ? badString
                                         : badCopy;
        const char *what = kind == FillKind      ? "Fill"
                           : kind == MoveKind    ? "Move by 4 in"
                           : kind == CompareKind ? "Compare in"
                           : kind == LengthKind  ? "strlen,"
                           : kind == StringEqualKind ? "strcmp, equal,"
                           : kind == StringDifferKind ? "strcmp of 32,"
                                                 : "Copy into";
        consoleClear();
        printf("%s %s (%s)\n", what, where, isDSiMode() ? "DSi" : "DS");
        // (A string compare's second page: a row for each place the strings
        // differ first, not for each size.)
        const int *const rows = kind == StringDifferKind ? kPlaces : kSizes;
        printf(kind == StringDifferKind ? "at  " : "size");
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
                printf("%4d", rows[s]);
                for (int v = 0; v < kVariantCount; ++v)
                {
                    if (c == Warm)
                        measure(variants[v], kind, to, rows[s], Warm, nullptr); // into the cache
                    cell(measure(variants[v], kind, to, rows[s], static_cast<Cold>(c), &bad[v]) - nullTenths);
                }
                printf("\n");
            }
        }
        REG_IME = saved;
        printf("bad ");
        for (int v = 0; v < kVariantCount; ++v)
            printf("%6d", bad[v]);
        printf("\n");
        if (kind == CopyKind && to == ram)
            printf("fiq under irq: %d taken, %d in a copy, %d bad\n", irqTaken, irqInCopy, irqBad);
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
    checkUnderIrq();
    checkMoves();
    checkCompares();
    checkLengths();
    checkStrings();

    // What measuring takes, with no routine in it.
    {
        const int saved = REG_IME;
        REG_IME = 0;
        const Variant none = {"", reinterpret_cast<const void *>(copyNull)};
        measure(none, CopyKind, ram, 0, Warm, nullptr);
        nullTenths = measure(none, CopyKind, ram, 0, Warm, nullptr);
        REG_IME = saved;
    }

    for (;;)
    {
        page(CopyKind, "main RAM", ram);
        waitForA();
        page(CopyKind, "VRAM", vram);
        waitForA();
        page(FillKind, "main RAM", ram);
        waitForA();
        page(FillKind, "VRAM", vram);
        waitForA();
        page(MoveKind, "main RAM", ram);
        waitForA();
        page(CompareKind, "main RAM", ram);
        waitForA();
        lengthOffset = 0;
        page(LengthKind, "on a word", ram);
        waitForA();
        lengthOffset = 1;
        page(LengthKind, "a byte past", ram);
        waitForA();
        page(StringEqualKind, "on a word", ram);
        waitForA();
        page(StringDifferKind, "on a word", ram);
        waitForA();
    }
}
