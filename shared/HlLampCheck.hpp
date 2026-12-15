#pragma once

// The lamp check (a DSi build with HLDS_LAMPCHECK: render/LampCheck.cpp):
// what the hardware drew, read back from captures of the 3D picture, sorted
// pixel by pixel.
//
// A box test or a position test cannot say whether the lamp's light won the
// depth test on its wall: neither sees the depth buffer. A capture can, if
// what is drawn says whose each pixel is. So the frame is drawn again with
// every surface in a flat colour of its own -- its ID, 15 bits -- and no
// texture, and captured:
//
//   P0  the world, its brushes, the sky, the see-through brushes last (as
//       solid): a pixel left the clear colour is a hole in the world.
//   P1  the same without the see-through brushes: the surface in front at
//       each pixel, as the lamp's depth test meets it in play.
//   P2  the lamp's light alone, each piece in its surface's ID: where each
//       surface's light falls.
//   P3  the world as P1 but all of it in one colour, then the lamp's light in
//       its surfaces' IDs, as in play (its format, its pull): where the
//       light really landed.
//
// Then, S a surface the lamp lights:
//   depth hole   P2 = S, P1 = S, P3 != S: S's light lost to S itself;
//   grid hole    P2 has no light where S has it on both sides, P1 = S: the
//                light's pieces leave a gap;
//   seam hole    P2 has no light between S's light on one side and another
//                surface's on the other, P1 one of the two: the two lights'
//                pieces leave a gap where the surfaces meet;
//   paint-over   P3 = S, P1 = T, T not S: S's light landed on what stands
//                in front of S;
//   fight        the same, T on S's own plane: two lights (or a light and a
//                wall) at one depth, which of them shows decided by the
//                hardware's order.
// A pixel on S's outline ("edge") is counted apart from one inside it:
// one pixel either way there is the rasteriser's, not the depth's.
//
// Holes in P0: runs of the clear colour. One at most two pixels across
// (everywhere along it) is a crack -- two polygons that do not meet; a wider
// one is the far plane or a cut surface.
//
// The colours: a vertex colour is 5 bits a channel, made 6 for the drawing
// and 5 again in the capture, so a flat polygon with no texture comes back
// as the very number it was given (the self-test checks it on the console).
// No channel is ever 31: a console whose geometry engine is not mended turns
// a clipped vertex's colour with a channel at 31 into another (the DSi's
// mended circuits, Global::Init). So an ID is three digits of 0..30, red the
// lowest, and a captured colour with a channel at 31 is no ID (kIdInvalid).
//
// std-only and inline: the host tests run it (test_ui).

#include <cstdint>

#include "HlFixed.hpp"

namespace hldata
{
namespace lampcheck
{
    constexpr int kWidth = 256;
    constexpr int kHeight = 192;
    constexpr int kPixels = kWidth * kHeight;

    /// The IDs no surface has.
    constexpr std::uint16_t kIdBackdrop = 0;  ///< the clear colour: nothing drawn
    constexpr std::uint16_t kIdWorldFlat = 1; ///< P3's world, all of it
    constexpr std::uint16_t kIdSky = 2;
    constexpr std::uint16_t kIdFirst = 3; ///< the first surface's
    constexpr int kIdEnd = 31 * 31 * 31;
    constexpr std::uint16_t kIdInvalid = 0x7FFF; ///< a colour no ID is drawn in

    /// The colour an ID is drawn in (RGB15).
    inline constexpr std::uint16_t colourOf(int id)
    {
        return static_cast<std::uint16_t>(id % 31 | (id / 31 % 31) << 5 | (id / 961) << 10);
    }

    /// A captured picture's colours made IDs, in place.
    inline void decodeCapture(std::uint16_t *pixels)
    {
        for (int i = 0; i < kPixels; ++i)
        {
            const int r = pixels[i] & 31, g = (pixels[i] >> 5) & 31, b = (pixels[i] >> 10) & 31;
            pixels[i] = r == 31 || g == 31 || b == 31 ? kIdInvalid : static_cast<std::uint16_t>(r + g * 31 + b * 961);
        }
    }

    enum IdKind : std::uint8_t
    {
        kKindNone = 0,
        kKindWorld = 1, ///< `surface`: the world's surface
        kKindBrush = 2, ///< `entity`: the brush's slot, `surface`: the level's surface
        kKindSky = 3,
    };

    enum IdFlag : std::uint8_t
    {
        kFlagLiquid = 1,
        kFlagMasked = 2,     ///< see-through texels: solid in a capture with no texture
        kFlagSeeThrough = 4, ///< drawn after the lamp in play (P0 only)
    };

    /// What an ID stands for.
    struct IdEntry
    {
        std::uint8_t kind;
        std::uint8_t flags;
        std::uint16_t entity;
        std::uint16_t surface; ///< (IDs end before 31 * 31 * 31)
        /// Its surface's planeRef + 1 where that is the world's plane -- a
        /// world surface, or one of a brush that stands where it was built;
        /// 0: not known. Two equal: the same plane, facing the same way.
        std::uint16_t plane;
    };

    /// A decoded picture's ID at a pixel.
    inline constexpr std::uint16_t idOf(std::uint16_t pixel)
    {
        return static_cast<std::uint16_t>(pixel & 0x7FFF);
    }

    /// What each pixel was found to be.
    enum Class : std::uint8_t
    {
        kClassNone = 0,
        kClassLit,           ///< the light is where it should be
        kClassDepthHole,     ///< inside S, S's light lost to S
        kClassDepthHoleEdge, ///< the same on S's outline
        kClassGridHole,      ///< inside S's light, none of it drawn
        kClassOver,          ///< S's light on what stands in front, inside it
        kClassOverEdge,      ///< the same along S's outline
        kClassSeamHole,      ///< between S's light and another's, none drawn
        kClassFight,         ///< S's light over another surface on S's plane
        kClassCrack,         ///< a hole at most two pixels across
        kClassOtherHole,     ///< a wider hole
        kClassSkipped,       ///< on a see-through-texel surface: not judged
        kClassCount
    };

    /// One lit surface's pixels.
    struct SurfaceTally
    {
        std::uint16_t id;
        std::uint16_t onto;   ///< what its light landed on, first seen (inside before outline)
        std::uint16_t overX, overY;
        std::uint32_t footprint; ///< P2 = S and P1 = S: where its light should show
        std::uint32_t count[kClassCount];
    };

    constexpr int kTallyMost = 128;

    struct LampResult
    {
        SurfaceTally surfaces[kTallyMost];
        int surfaceCount;
        bool full; ///< more lit surfaces than kTallyMost (the rest not tallied)
        std::uint32_t totals[kClassCount];
    };

    /// How far a grid hole's light is looked for either side (pixels): a
    /// gap between pieces is a pixel or two; the light's own stepped edge
    /// has notches wider than that, which are not holes.
    constexpr int kGridReach = 2;

    namespace detail
    {
        inline bool masked(const IdEntry *table, int tableCount, std::uint16_t id)
        {
            return id < tableCount && (table[id].flags & kFlagMasked) != 0;
        }

        inline SurfaceTally *tallyOf(LampResult &result, std::uint16_t id, int &last)
        {
            if (last >= 0 && result.surfaces[last].id == id)
                return &result.surfaces[last];
            for (int i = 0; i < result.surfaceCount; ++i)
                if (result.surfaces[i].id == id)
                {
                    last = i;
                    return &result.surfaces[i];
                }
            if (result.surfaceCount >= kTallyMost)
            {
                result.full = true;
                return nullptr;
            }
            SurfaceTally &t = result.surfaces[result.surfaceCount];
            t = SurfaceTally{};
            t.id = id;
            last = result.surfaceCount++;
            return &t;
        }

        /// Whether p2 has `id` within kGridReach of (x, y) on both sides,
        /// across or down.
        inline bool enclosed(const std::uint16_t *p2, int x, int y, std::uint16_t id)
        {
            auto has = [&](int dx, int dy) {
                for (int k = 1; k <= kGridReach; ++k)
                {
                    const int u = x + dx * k, v = y + dy * k;
                    if (u < 0 || v < 0 || u >= kWidth || v >= kHeight)
                        return false;
                    if (idOf(p2[v * kWidth + u]) == id)
                        return true;
                }
                return false;
            };
            return (has(-1, 0) && has(1, 0)) || (has(0, -1) && has(0, 1));
        }

        /// The other surface whose light, with `id`'s, closes in on (x, y)
        /// within kGridReach either side, across or down -- the first lit
        /// pixel each way, one of them `id`'s and the other another's; 0 if
        /// none does.
        inline std::uint16_t seamed(const std::uint16_t *p2, int x, int y, std::uint16_t id)
        {
            auto first = [&](int dx, int dy) -> std::uint16_t {
                for (int k = 1; k <= kGridReach; ++k)
                {
                    const int u = x + dx * k, v = y + dy * k;
                    if (u < 0 || v < 0 || u >= kWidth || v >= kHeight)
                        return 0;
                    const std::uint16_t got = idOf(p2[v * kWidth + u]);
                    if (got >= kIdFirst && got != kIdInvalid)
                        return got;
                }
                return 0;
            };
            for (int axis = 0; axis < 2; ++axis)
            {
                const std::uint16_t a = first(axis == 0 ? -1 : 0, axis == 0 ? 0 : -1);
                const std::uint16_t b = first(axis == 0 ? 1 : 0, axis == 0 ? 0 : 1);
                if (a != 0 && b != 0 && a != b && (a == id || b == id))
                    return a == id ? b : a;
            }
            return 0;
        }

        inline bool samePlane(const IdEntry *table, int tableCount, std::uint16_t a, std::uint16_t b)
        {
            return a < tableCount && b < tableCount && table[a].plane != 0 && table[a].plane == table[b].plane;
        }

        /// Whether a 4-neighbour of (x, y) in `p` is `id` (`same`), or is
        /// not (`!same`).
        inline bool neighbour(const std::uint16_t *p, int x, int y, std::uint16_t id, bool same)
        {
            const int dx[4] = {-1, 1, 0, 0}, dy[4] = {0, 0, -1, 1};
            for (int k = 0; k < 4; ++k)
            {
                const int u = x + dx[k], v = y + dy[k];
                if (u < 0 || v < 0 || u >= kWidth || v >= kHeight)
                    continue;
                if ((idOf(p[v * kWidth + u]) == id) == same)
                    return true;
            }
            return false;
        }
    } // namespace detail

    /// The lamp's pixels sorted (classes: kPixels bytes; a pixel with
    /// nothing found is left as it was -- cleared, or findHoles'), each lit
    /// surface's tallied. `table` says which IDs are of see-through-texel
    /// surfaces (IDs past `tableCount` are taken as solid).
    inline void classifyLamp(const std::uint16_t *p1, const std::uint16_t *p2, const std::uint16_t *p3,
                             const IdEntry *table, int tableCount, std::uint8_t *classes, LampResult &result)
    {
        result.surfaceCount = 0;
        result.full = false;
        for (std::uint32_t &t : result.totals)
            t = 0;
        int last = -1;
        for (int y = 0; y < kHeight; ++y)
            for (int x = 0; x < kWidth; ++x)
            {
                const int i = y * kWidth + x;
                const std::uint16_t front = idOf(p1[i]);
                const std::uint16_t meant = idOf(p2[i]);
                const std::uint16_t landed = idOf(p3[i]);
                Class c = kClassNone;
                std::uint16_t whose = 0;

                if (front == kIdInvalid || meant == kIdInvalid || landed == kIdInvalid)
                {
                    // (Not a colour any ID is drawn in: counted, not judged.)
                    ++result.totals[kClassSkipped];
                    continue;
                }
                if (landed >= kIdFirst && landed != front)
                {
                    whose = landed;
                    if (detail::masked(table, tableCount, front) || detail::masked(table, tableCount, landed))
                        c = kClassSkipped;
                    else if (detail::samePlane(table, tableCount, landed, front))
                        c = kClassFight;
                    else
                        c = detail::neighbour(p1, x, y, landed, true) ? kClassOverEdge : kClassOver;
                }
                else if (meant >= kIdFirst && meant == front)
                {
                    whose = meant;
                    if (detail::masked(table, tableCount, meant))
                        c = kClassSkipped;
                    else if (landed == meant)
                        c = kClassLit;
                    else
                        c = detail::neighbour(p1, x, y, meant, false) ? kClassDepthHoleEdge : kClassDepthHole;
                }
                else if (meant == kIdBackdrop && front >= kIdFirst && detail::enclosed(p2, x, y, front) &&
                         !detail::masked(table, tableCount, front))
                {
                    whose = front;
                    c = kClassGridHole;
                }
                else if (meant == kIdBackdrop && front >= kIdFirst && !detail::masked(table, tableCount, front) &&
                         detail::seamed(p2, x, y, front) != 0)
                {
                    whose = front;
                    c = kClassSeamHole;
                }
                if (c == kClassNone)
                    continue;
                classes[i] = c;
                ++result.totals[c];
                SurfaceTally *t = detail::tallyOf(result, whose, last);
                if (t == nullptr)
                    continue;
                ++t->count[c];
                if (c == kClassLit || c == kClassDepthHole || c == kClassDepthHoleEdge)
                    ++t->footprint;
                if ((c == kClassOver && (t->onto == 0 || t->count[kClassOver] == 1)) ||
                    (c == kClassOverEdge && t->onto == 0))
                {
                    t->onto = front;
                    t->overX = static_cast<std::uint16_t>(x);
                    t->overY = static_cast<std::uint16_t>(y);
                }
            }
    }

    /// How much is wrong with a surface's light: what the tallies are sorted by.
    inline std::uint32_t tallyWrong(const SurfaceTally &t)
    {
        return t.count[kClassDepthHole] * 4 + t.count[kClassGridHole] * 4 + t.count[kClassOver] * 4 +
               t.count[kClassSeamHole] * 4 + t.count[kClassFight] * 4 + t.count[kClassDepthHoleEdge] +
               t.count[kClassOverEdge];
    }

    /// A hole in P0: pixels of the clear colour, 4-connected.
    struct HoleRun
    {
        std::uint16_t x, y; ///< one of its pixels: the last reached at a power of two, well along a long run
        std::uint16_t minX, minY, maxX, maxY;
        std::uint32_t pixels;
        bool crack;            ///< at most two pixels across everywhere
        std::uint8_t nearCount;
        std::uint16_t near[8]; ///< IDs round it
    };

    namespace detail
    {
        /// Whether the clear colour at (x, y) is at most two pixels across,
        /// or down.
        inline bool thin(const std::uint16_t *p0, int x, int y)
        {
            auto run = [&](int dx, int dy) {
                int n = 1;
                for (int s = -1; s <= 1; s += 2)
                    for (int k = 1; k <= 2; ++k)
                    {
                        const int u = x + dx * s * k, v = y + dy * s * k;
                        if (u < 0 || v < 0 || u >= kWidth || v >= kHeight || idOf(p0[v * kWidth + u]) != kIdBackdrop)
                            break;
                        ++n;
                    }
                return n;
            };
            return run(1, 0) <= 2 || run(0, 1) <= 2;
        }
    } // namespace detail

    /// P0's holes: each run of the clear colour found, marked in `classes`
    /// (cleared before; kClassCrack or kClassOtherHole, other pixels left
    /// as they are: classifyLamp's go on top), the
    /// first `most` of them listed, cracks before wide holes. `stack`: room
    /// for kPixels indices. Returns how many there were in all.
    inline int findHoles(const std::uint16_t *p0, std::uint8_t *classes, std::uint16_t *stack, HoleRun *runs, int most,
                         int &listed)
    {
        constexpr std::uint8_t kSeen = 0xFF;
        listed = 0;
        int found = 0;
        // Cracks first: two sweeps, the second keeping the wide holes.
        HoleRun wide[16];
        int wideCount = 0;
        for (int start = 0; start < kPixels; ++start)
        {
            if (idOf(p0[start]) != kIdBackdrop || classes[start] == kSeen || classes[start] == kClassCrack ||
                classes[start] == kClassOtherHole)
                continue;
            HoleRun run{};
            run.minX = run.minY = 0xFFFF;
            run.crack = true;
            int top = 0;
            stack[top++] = static_cast<std::uint16_t>(start);
            classes[start] = kSeen;
            int filled = 0;
            while (top > 0)
            {
                const int i = stack[--top];
                ++filled;
                const int x = i % kWidth, y = i / kWidth;
                run.minX = static_cast<std::uint16_t>(x < run.minX ? x : run.minX);
                run.minY = static_cast<std::uint16_t>(y < run.minY ? y : run.minY);
                run.maxX = static_cast<std::uint16_t>(x > run.maxX ? x : run.maxX);
                run.maxY = static_cast<std::uint16_t>(y > run.maxY ? y : run.maxY);
                if (run.crack && !detail::thin(p0, x, y))
                    run.crack = false;
                if (filled == 1 || (filled & (filled - 1)) == 0)
                    run.x = static_cast<std::uint16_t>(x), run.y = static_cast<std::uint16_t>(y);
                const int dx[4] = {-1, 1, 0, 0}, dy[4] = {0, 0, -1, 1};
                for (int k = 0; k < 4; ++k)
                {
                    const int u = x + dx[k], v = y + dy[k];
                    if (u < 0 || v < 0 || u >= kWidth || v >= kHeight)
                        continue;
                    const int j = v * kWidth + u;
                    const std::uint16_t id = idOf(p0[j]);
                    if (id == kIdBackdrop)
                    {
                        if (classes[j] != kSeen)
                        {
                            classes[j] = kSeen;
                            stack[top++] = static_cast<std::uint16_t>(j);
                        }
                        continue;
                    }
                    bool known = false;
                    for (int n = 0; n < run.nearCount; ++n)
                        known = known || run.near[n] == id;
                    if (!known && run.nearCount < 8)
                        run.near[run.nearCount++] = id;
                }
            }
            run.pixels = static_cast<std::uint32_t>(filled);
            ++found;
            // Marked by what it is (the pixels still "seen" are this run's).
            const std::uint8_t mark = run.crack ? kClassCrack : kClassOtherHole;
            for (int y = run.minY; y <= run.maxY; ++y)
                for (int x = run.minX; x <= run.maxX; ++x)
                    if (classes[y * kWidth + x] == kSeen)
                        classes[y * kWidth + x] = mark;
            if (run.crack && listed < most)
                runs[listed++] = run;
            else if (!run.crack && wideCount < 16)
                wide[wideCount++] = run;
        }
        for (int n = 0; n < wideCount && listed < most; ++n)
            runs[listed++] = wide[n];
        return found;
    }

    /// Where a ray meets a plane: the distance along `dir` (Q12, of `dir`'s
    /// length), the plane `normal` (Q12, unit) . p = `dist` (Q12). False if
    /// it runs along the plane.
    inline bool rayHit(const fx origin[3], const fx dir[3], const fx normal[3], fx dist, fx &along)
    {
        const std::int64_t towards = static_cast<std::int64_t>(normal[0]) * dir[0] +
                                     static_cast<std::int64_t>(normal[1]) * dir[1] +
                                     static_cast<std::int64_t>(normal[2]) * dir[2];
        if (towards == 0)
            return false;
        const std::int64_t at = static_cast<std::int64_t>(normal[0]) * origin[0] +
                                static_cast<std::int64_t>(normal[1]) * origin[1] +
                                static_cast<std::int64_t>(normal[2]) * origin[2];
        const std::int64_t off = static_cast<std::int64_t>(dist) * 4096 - at;
        along = static_cast<fx>(off * 4096 / towards);
        return true;
    }

    /// The self-test's pattern: 32 x 32 cells of 8 x 6 pixels, each its own
    /// ID, spread over all of them (every value of each channel among them).
    /// (A thousand quads: the hardware holds about 1536 a picture.)
    constexpr int kSelfColumns = 32;
    constexpr int kSelfRows = 32;
    constexpr int kSelfCellWidth = kWidth / kSelfColumns;
    constexpr int kSelfCellHeight = kHeight / kSelfRows;

    inline constexpr std::uint16_t selfTestId(int cell)
    {
        return static_cast<std::uint16_t>(kIdFirst + (static_cast<std::uint32_t>(cell) * 7919u) % (kIdEnd - kIdFirst));
    }

    /// The cells whose middle pixel did not come back as its ID (the
    /// capture decoded).
    inline int selfTestWrong(const std::uint16_t *capture)
    {
        int wrong = 0;
        for (int row = 0; row < kSelfRows; ++row)
            for (int column = 0; column < kSelfColumns; ++column)
            {
                const int x = column * kSelfCellWidth + kSelfCellWidth / 2;
                const int y = row * kSelfCellHeight + kSelfCellHeight / 2;
                if (idOf(capture[y * kWidth + x]) != selfTestId(row * kSelfColumns + column))
                    ++wrong;
            }
        return wrong;
    }

    /// The picture's colour (0xRRGGBB) for a pixel: P1's surface in grey,
    /// what was found over it.
    inline std::uint32_t pictureColour(std::uint8_t c, std::uint16_t front)
    {
        switch (c)
        {
        case kClassLit: return 0x40A040;
        case kClassDepthHole: return 0xFFE000;
        case kClassDepthHoleEdge: return 0x806C00;
        case kClassGridHole: return 0xFF00FF;
        case kClassOver: return 0xFF2020;
        case kClassOverEdge: return 0x901010;
        case kClassCrack: return 0x00FFFF;
        case kClassOtherHole: return 0x2040FF;
        case kClassSeamHole: return 0xFF8000;
        case kClassFight: return 0xFFFFFF;
        default: break;
        }
        if (front == kIdBackdrop)
            return 0;
        const std::uint32_t grey = 48 + ((front * 2654435761u) >> 25) % 96;
        return grey << 16 | grey << 8 | grey;
    }

    /// A 24-bit BMP's header for the picture (bottom-up rows of 768 bytes
    /// follow, blue first).
    inline void pictureHeader(std::uint8_t out[54])
    {
        auto put = [&](int at, std::uint32_t v, int bytes) {
            for (int k = 0; k < bytes; ++k)
                out[at + k] = static_cast<std::uint8_t>(v >> (8 * k));
        };
        for (int k = 0; k < 54; ++k)
            out[k] = 0;
        out[0] = 'B';
        out[1] = 'M';
        put(2, 54 + kPixels * 3, 4);
        put(10, 54, 4);
        put(14, 40, 4);
        put(18, kWidth, 4);
        put(22, kHeight, 4);
        put(26, 1, 2);
        put(28, 24, 2);
        put(34, kPixels * 3, 4);
    }
} // namespace lampcheck
} // namespace hldata
