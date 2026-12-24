#pragma once

// Light that changes (the level's LightPatch records): how strong each of
// the game's light "styles" is at a moment, and the colour of a vertex such
// light reaches, worked out again from that.
//
// Styles 1 to 12 are the game's own patterns -- a string of letters, one for
// each tenth of a second, 'a' dark and 'm' as bright as the map's light was
// made ('z' twice that) -- played round and round. 32 and up are the lights a
// switch turns on and off: all or nothing.
//
// std-only and inline: the host tests run it.

#include <cstdint>

#include "HlLevel.hpp"

namespace hldata
{
    /// As strong as the light was made: what 'm' is.
    inline constexpr int kStyleWhole = 256;

    /// The game's patterns (its world.cpp), by style.
    inline constexpr const char *const kStylePattern[13] = {
        "m",
        "mmnmmommommnonmmonqnmmo",                              // 1: flicker
        "abcdefghijklmnopqrstuvwxyzyxwvutsrqponmlkjihgfedcba", // 2: slow strong pulse
        "mmmmmaaaaammmmmaaaaaabcdefgabcdefg",                  // 3: candle
        "mamamamamama",                                         // 4: fast strobe
        "jklmnopqrstuvwxyzyxwvutsrqponmlkj",                    // 5: gentle pulse
        "nmonqnmomnmomomno",                                    // 6: flicker
        "mmmaaaabcdefgmmmmaaaammmaamm",                         // 7: candle
        "mmmaaammmaaammmaabcdefaaaammmmabcdefmmmaaaa",          // 8: candle
        "aaaaaaaazzzzzzzz",                                     // 9: slow strobe
        "mmamammmmammamamaaamammma",                            // 10: fluorescent flicker
        "abcdefghijklmnopqrrqponmlkjihgfedcba",                 // 11: slow pulse, not to black
        "mmnnmmnnnmmnn"};                                       // 12: underwater

    /// How strong `style` is at tenth-of-a-second `tick` (kStyleWhole: as
    /// made), with the switched ones in `off` (a bit each) dark -- and, on,
    /// each by its pattern in `patterns` (for styles 32 on; null: steady).
    inline int lightStyleValue(int style, std::uint32_t tick, std::uint64_t off,
                               const char *const *patterns = nullptr)
    {
        if (style < 0 || style >= kLightStyles)
            return kStyleWhole;
        const char *pattern = nullptr;
        if (style >= 32)
        {
            if ((off >> style) & 1)
                return 0;
            pattern = patterns != nullptr ? patterns[style - 32] : nullptr;
            if (pattern == nullptr || pattern[0] < 'a' || pattern[0] > 'z')
                return kStyleWhole;
        }
        else if (style == 0 || style > 12)
        {
            return kStyleWhole;
        }
        else
        {
            pattern = kStylePattern[style];
        }
        std::uint32_t length = 0;
        while (pattern[length] != '\0')
            ++length;
        const char letter = pattern[tick % length];
        return (((letter < 'a' ? 'a' : (letter > 'z' ? 'z' : letter)) - 'a') * kStyleWhole) / 12;
    }

    /// The styles a map's changing lights are of, a bit each.
    inline std::uint64_t lightStylesUsed(const LightPatch *patches, std::uint32_t count)
    {
        std::uint64_t used = 0;
        for (std::uint32_t i = 0; i < count; ++i)
        {
            if (patches[i].style != kPatchBase)
                used |= std::uint64_t(1) << (patches[i].style < kLightStyles ? patches[i].style : 0);
        }
        return used;
    }

    /// The strength of each style in `used`, into `values` (kLightStyles of
    /// them; the rest are left alone). Those that are not what `values` had,
    /// a bit each: a pattern no light of the map plays does not count, or a
    /// map with one switched light would have every vertex worked out again
    /// ten times a second.
    inline std::uint64_t lightStyleValues(std::uint32_t tick, std::uint64_t off, std::uint16_t *values,
                                 const char *const *patterns = nullptr, std::uint64_t used = ~std::uint64_t(0))
    {
        std::uint64_t changed = 0;
        for (int style = 0; used != 0; ++style, used >>= 1)
        {
            if ((used & 1) == 0)
                continue;
            const auto value = static_cast<std::uint16_t>(lightStyleValue(style, tick, off, patterns));
            if (value != values[style])
                changed |= std::uint64_t(1) << style;
            values[style] = value;
        }
        return changed;
    }

    /// A stretch of the light patches (whole groups: a base and what is
    /// added to it), and the styles that reach any of it. The converter puts
    /// the groups the same styles reach together.
    struct LightRun
    {
        std::uint64_t styles;
        std::uint32_t first, count;
    };
    /// Into `runs`, at most `most` of them: the last takes all that is left.
    /// How many there are.
    inline int lightRuns(const LightPatch *patches, std::uint32_t count, LightRun *runs, int most)
    {
        int made = 0;
        for (std::uint32_t i = 0; i < count;)
        {
            const std::uint32_t first = i;
            for (++i; i < count && patches[i].style != kPatchBase; ++i)
            {
            }
            const std::uint64_t styles = lightStylesUsed(patches + first, i - first);
            if (made == 0 || (made < most && runs[made - 1].styles != styles))
                runs[made++] = LightRun{styles, first, 0};
            runs[made - 1].styles |= styles;
            runs[made - 1].count = i - runs[made - 1].first;
        }
        return made;
    }

    /// The colours of the vertices that changing light reaches, written
    /// into the geometry stream for the strengths in `values`: for each,
    /// what it is with none of that light, and what each style adds, times
    /// how strong that style is now.
    inline void lightPatchApply(const LightPatch *patches, std::uint32_t count, const std::uint16_t *values,
                                std::uint32_t *stream)
    {
        std::uint32_t i = 0;
        while (i < count)
        {
            // (A base, then what is added to it.)
            const std::uint32_t word = patches[i].word;
            int r = patches[i].colour & 31, g = (patches[i].colour >> 5) & 31, b = (patches[i].colour >> 10) & 31;
            for (++i; i < count && patches[i].style != kPatchBase; ++i)
            {
                const int strength = values[patches[i].style < kLightStyles ? patches[i].style : 0];
                r += ((patches[i].colour & 31) * strength) >> 8;
                g += (((patches[i].colour >> 5) & 31) * strength) >> 8;
                b += (((patches[i].colour >> 10) & 31) * strength) >> 8;
            }
            r = r > 31 ? 31 : r;
            g = g > 31 ? 31 : g;
            b = b > 31 ? 31 : b;
            stream[word] = static_cast<std::uint32_t>(r | g << 5 | b << 10);
        }
    }

    /// The changing lights, worked out for a surface as it is drawn and not
    /// for the whole map as they change: a lamp that flickers ten times a
    /// second in a big map reaches thousands of vertices, and few of them
    /// are in sight. For each stretch of the patches (a LightRun), which
    /// surfaces it reaches, where each one's patches are, and which have not
    /// been worked out since its light last changed.
    struct LightSurfaces
    {
        static constexpr int kRunsMost = 16;
        struct Reach
        {
            std::uint32_t first, count; ///< into the patches
        };
        struct Run
        {
            std::uint64_t styles;
            std::uint32_t *has;    ///< a bit a surface: it reaches it
            std::uint32_t *stale;  ///< ... and it is yet to be worked out
            std::uint16_t *before; ///< a word: how many of `has` are before it
            Reach *reach;          ///< by that count
        };
        Run runs[kRunsMost];
        int runCount = 0; ///< 0: not in use
        int words = 0;    ///< of 32 surfaces
        bool waiting = false;

        /// How much room it takes; 0: the patches are not in an order it can
        /// use (a map cooked before: every vertex as the light changes).
        /// With `block`, that much room and on four: it is made there.
        std::uint32_t make(const LightPatch *patches, std::uint32_t patchCount, const Surface *surfaces, int surfaceCount,
                           void *block)
        {
            LightRun stretches[kRunsMost + 1];
            const int count = lightRuns(patches, patchCount, stretches, kRunsMost + 1);
            runCount = 0;
            waiting = false;
            words = (surfaceCount + 31) >> 5;
            if (count == 0 || count > kRunsMost)
                return 0;
            auto *at = static_cast<std::uint8_t *>(block);
            std::uint32_t bytes = 0;
            const auto take = [&](std::uint32_t size) {
                const std::uint32_t where = bytes;
                bytes += (size + 3) & ~3u;
                return at != nullptr ? at + where : nullptr;
            };
            for (int n = 0; n < count; ++n)
            {
                Run &run = runs[n];
                const std::uint32_t end = stretches[n].first + stretches[n].count;
                const auto bits = static_cast<std::uint32_t>(words) * 4;
                run.styles = stretches[n].styles;
                run.has = reinterpret_cast<std::uint32_t *>(take(bits));
                run.stale = reinterpret_cast<std::uint32_t *>(take(bits));
                run.before = reinterpret_cast<std::uint16_t *>(take(static_cast<std::uint32_t>(words) * 2));
                run.reach = nullptr;
                Reach *reach = at != nullptr ? reinterpret_cast<Reach *>(at + bytes) : nullptr;
                run.reach = reach;
                std::uint32_t i = stretches[n].first, reached = 0;
                for (int s = 0; s < surfaceCount; ++s)
                {
                    if (at != nullptr && (s & 31) == 0)
                    {
                        run.has[s >> 5] = run.stale[s >> 5] = 0;
                        run.before[s >> 5] = static_cast<std::uint16_t>(reached);
                    }
                    const std::uint32_t from = surfaces[s].gxOfs, to = from + surfaces[s].gxWords;
                    const std::uint32_t first = i;
                    while (i < end && patches[i].word >= from && patches[i].word < to)
                        ++i;
                    if (i == first)
                        continue;
                    if (reach != nullptr)
                    {
                        run.has[s >> 5] |= 1u << (s & 31);
                        reach[reached] = Reach{first, i - first};
                    }
                    ++reached;
                }
                if (i != end) // (they are in another order)
                    return 0;
                take(reached * static_cast<std::uint32_t>(sizeof(Reach)));
            }
            if (at != nullptr)
                runCount = count;
            return bytes;
        }

        /// The styles `changed` are not as they were: what they reach waits
        /// to be drawn.
        void change(std::uint64_t changed)
        {
            for (int n = 0; n < runCount; ++n)
            {
                if ((runs[n].styles & changed) == 0)
                    continue;
                for (int w = 0; w < words; ++w)
                    runs[n].stale[w] = runs[n].has[w];
                waiting = true;
            }
        }

        /// Those of the 32 surfaces of word `w` that are in `drawn`, about to
        /// be drawn, and wait are worked out.
        void settleWord(int w, std::uint32_t drawn, const LightPatch *patches, const std::uint16_t *values,
                        std::uint32_t *stream)
        {
            for (int n = 0; n < runCount; ++n)
            {
                const Run &run = runs[n];
                std::uint32_t now = run.stale[w] & drawn;
                if (now == 0)
                    continue;
                run.stale[w] &= ~now;
                for (; now != 0; now &= now - 1)
                {
                    const std::uint32_t below = (now & (~now + 1)) - 1;
                    const Reach &of =
                        run.reach[run.before[w] + static_cast<std::uint32_t>(__builtin_popcount(run.has[w] & below))];
                    lightPatchApply(patches + of.first, of.count, values, stream);
                }
            }
        }
    };
} // namespace hldata
