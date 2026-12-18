#pragma once

// The lamp's light on a wall, as the game adds it to the wall's light map
// (R_AddDynamicLights): the wall drawn again where the light reaches it, on a
// grid of points, with the game's light worked out at each and the hardware
// running one point's colour into the next across each square, as the game's
// light map is smoothed between its points.
//
// The grid is the PLANE's, not the texture's: its lines run along the two
// world axes nearest the plane (the third dropped), every 16 units (32 on a
// DS; HlYield.hpp may make them coarser), from the world's origin. Every
// surface on one plane has the same lines, so where two of them meet -- two
// textures, two faces of a floor, a brush laid in a wall -- both put the same
// points on the side between them, and nothing shows there. (On the
// texture's own grid, two neighbours whose textures lie differently put
// their points apart, and the hardware leaves a pixel's gap at each.)
//
// The game's light at a point: (rad - dist) * strength, rad = 80 - how far
// the light is off the plane, dist = max(sd, td) + min(sd, td) / 2 -- sd and
// td how far the point is from where the light falls, along the texture's two
// axes, in its texels (as the game had it). So the light keeps the game's
// shape on each surface; two textures side by side may be lit unlike each
// other along the side between them, as in the game. It is ADDED to the
// wall's own light before that is made into what is seen (HlLampPatch.hpp:
// lampLift).
//
// A square of the grid wholly on one of the surface's polygons goes as a
// square (a row of them as one strip); one a polygon's side crosses is cut to
// it. Each point is worked out once, the same whichever polygon or surface
// asks: a corner of the grid from the plane itself, a side's crossing of a
// grid line from the side's two ends taken in one order. (The converter
// welds its meshes, nearly all: a corner of the surface's own in the middle
// of a piece's side -- one on a grid line, where a whole square would pass
// it by -- is put in that side too.)
//
// Texture coordinates come from the surface's own: a map from the plane's
// two axes to them, fitted to its widest polygon. A group of faces that spans
// more than the hardware's coordinates hold is moved face by face by whole
// repeats of the texture (the converter's MeshOptimize): each polygon is
// brought back to the map's, and its own put back as it is sent.
//
// std-only and inline: the host tests run it (test_ui).

#include <cstdint>

#include "HlFixed.hpp"
#include "HlLampPatch.hpp"
#include "HlFullGuest.hpp"

namespace hldata
{
    /// A vertex of the light, as it is sent: where (Q12 units), its colour
    /// (RGB15: the wall's light and the lamp's), and its texture coordinates
    /// in sixteenths of a cooked texel (in the first polygon's frame: the
    /// draw says by how much to move them).
    struct LampVertex
    {
        fx pos[3];
        std::uint16_t colour;
        std::int32_t s, t;
    };

    /// A surface's texture, its sizes as cooked and as the game had it.
    struct LampGridTexture
    {
        int width, height;             ///< as cooked: powers of two
        int sourceWidth, sourceHeight; ///< as the game had them (0: as cooked)
    };

    /// A corner of one of a surface's polygons: where, its colour, its
    /// texture coordinates (sixteenths of a cooked texel).
    struct LampGridCorner
    {
        fx pos[3];
        std::uint16_t colour;
        std::int32_t s, t;
    };

    /// A surface's GxStream read a polygon at a time: a triangle, or a quad
    /// (its corners in order round it).
    class LampPolygonReader
    {
    public:
        LampPolygonReader(const std::uint32_t *words, int count) : words_(words), count_(count) {}
        /// The next polygon's corners into `out` (4 of room): how many, 3 or
        /// 4; 0 at the end, or at a word that is not one of the level's.
        [[gnu::noinline]] int next(LampGridCorner *out)
        {
            for (;;)
            {
                if (slot_ >= 4 || ((header_ >> (8 * slot_)) & 0xFF) == 0)
                {
                    if (at_ >= count_)
                        return 0;
                    header_ = words_[at_++];
                    slot_ = 0;
                    continue;
                }
                const std::uint32_t code = (header_ >> (8 * slot_++)) & 0xFF;
                const int params = code == 0x23 ? 2 : 1;
                if (at_ + params > count_)
                    return 0;
                const std::uint32_t p0 = words_[at_], p1 = params == 2 ? words_[at_ + 1] : 0;
                at_ += params;
                const auto lo = static_cast<std::int16_t>(p0 & 0xFFFF), hi = static_cast<std::int16_t>(p0 >> 16);
                switch (code)
                {
                case 0x40: // a run begins: triangles, quads, a strip of each
                    type_ = static_cast<int>(p0 & 3);
                    inRun_ = 0;
                    continue;
                case 0x20: pending_.colour = static_cast<std::uint16_t>(p0 & 0x7FFF); continue;
                case 0x22:
                    pending_.s = static_cast<std::int16_t>(p0 & 0xFFFF);
                    pending_.t = static_cast<std::int16_t>(p0 >> 16);
                    continue;
                case 0x23: q_[0] = lo; q_[1] = hi; q_[2] = static_cast<std::int16_t>(p1 & 0xFFFF); break;
                case 0x24: q_[0] = ten(p0) * 64; q_[1] = ten(p0 >> 10) * 64; q_[2] = ten(p0 >> 20) * 64; break;
                case 0x25: q_[0] = lo; q_[1] = hi; break;
                case 0x26: q_[0] = lo; q_[2] = hi; break;
                case 0x27: q_[1] = lo; q_[2] = hi; break;
                case 0x28: q_[0] += ten(p0); q_[1] += ten(p0 >> 10); q_[2] += ten(p0 >> 20); break;
                default: return 0;
                }
                for (int a = 0; a < 3; ++a)
                    pending_.pos[a] = static_cast<fx>(q_[a] * 1024); // (quarter units to Q12)
                if (const int n = vertex(out))
                    return n;
            }
        }

    private:
        static std::int32_t ten(std::uint32_t v) { return static_cast<std::int32_t>((v & 0x3FF) ^ 0x200) - 0x200; }

        /// The vertex just read is one of its run's: how many corners are
        /// in `out` when it makes a polygon, else 0.
        int vertex(LampGridCorner *out)
        {
            switch (type_)
            {
            case 0: // triangles
                run_[inRun_++] = pending_;
                if (inRun_ < 3)
                    return 0;
                inRun_ = 0;
                for (int i = 0; i < 3; ++i)
                    out[i] = run_[i];
                return 3;
            case 1: // quads
                run_[inRun_++] = pending_;
                if (inRun_ < 4)
                    return 0;
                inRun_ = 0;
                for (int i = 0; i < 4; ++i)
                    out[i] = run_[i];
                return 4;
            case 2: // a strip of triangles: each vertex makes one with the two before
                if (inRun_ < 2)
                {
                    run_[inRun_++] = pending_;
                    return 0;
                }
                out[0] = run_[0];
                out[1] = run_[1];
                out[2] = pending_;
                run_[0] = run_[1];
                run_[1] = pending_;
                return 3;
            default: // a strip of quads: each two vertices make one with the two before
                run_[inRun_++] = pending_;
                if (inRun_ < 4)
                    return 0;
                // (Round it: the first two, then the new two the other way.)
                out[0] = run_[0];
                out[1] = run_[1];
                out[2] = run_[3];
                out[3] = run_[2];
                run_[0] = run_[2];
                run_[1] = run_[3];
                inRun_ = 2;
                return 4;
            }
        }

        const std::uint32_t *words_;
        int count_;
        int at_ = 0;
        std::uint32_t header_ = 0;
        int slot_ = 4;
        LampGridCorner pending_{};
        LampGridCorner run_[4];
        int type_ = 0, inRun_ = 0;
        std::int32_t q_[3] = {0, 0, 0}; // (the last vertex, quarter units)
    };

    /// What one surface's light came to (for the profiler and the tests).
    struct LampGridCounts
    {
        int polygons = 0; ///< of the surface's, read
        int lit = 0;      ///< ... the light reached
        int cells = 0;    ///< whole squares sent (in strips)
        int pieces = 0;   ///< squares cut to a polygon
        int clamped = 0;  ///< axes along which the light reached farther than the grid holds (cut there)
    };

    /// The plane a surface lies on, as the level has it (either way round):
    /// its normal, Q30, and its distance from the origin, Q12.
    struct LampPlane
    {
        std::int32_t normal[3];
        fx dist;
    };

    /// The light on one surface at a time. Its working room is its own (a
    /// static one: no heap); `build` hands what it makes to `out` as it
    /// goes:
    ///
    ///   bool strip(const LampVertex *const *v, int n, std::int32_t ds, std::int32_t dt)
    ///       a strip of quads (GL_QUAD_STRIP: n even, 4 or more)
    ///   bool polygon(const LampVertex *const *v, int n, std::int32_t ds, std::int32_t dt)
    ///       a triangle or a quad (3 or 4)
    ///
    /// each with how much to move its texture coordinates by (a face moved
    /// by whole repeats); false from either stops it (no room left).
    class LampGrid
    {
    public:
        static constexpr int kLines = 13;     ///< grid lines along each axis, at most
        /// A polygon's sides' crossings of grid lines, at most: each side's
        /// of each line once.
        static constexpr int kCrossings = 4 * 2 * kLines;
        static constexpr int kCorners = 32; ///< the surface's corners on grid lines kept, at most

        /// The light on the surface whose stream is `words` (`count` words),
        /// facing `normal` (Q12 unit, toward the eye), on `plane`, its
        /// texture `texture`, the grid `step` units (16, 32 or 64:
        /// HlYield.hpp). Returns false if `out` ran out of room (what was
        /// made is made).
        template <class Out>
        bool build(const std::uint32_t *words, int count, const fx *normal, const LampPlane &plane,
                   const LampLight &light, const LampGridTexture &texture, int step, Out &out,
                   LampGridCounts *counts = nullptr)
        {
            LampGridCounts mine;
            LampGridCounts &c = counts != nullptr ? *counts : mine;
            if (!begin(words, count, normal, plane, light, texture, step, c))
                return true;
            gatherCorners(words, count);
            LampPolygonReader reader(words, count);
            LampGridCorner poly[4];
            while (const int n = reader.next(poly))
            {
                ++c.polygons;
                Polygon p;
                if (!setUp(poly, n, p))
                    continue;
                ++c.lit;
                if (!lightPolygon(p, out, c))
                    return false;
            }
            return true;
        }

        /// Whether the quad v[0..3] is one the hardware draws right from any
        /// view once its corners are rounded to the quarter units they are
        /// sent in -- not one of GBATEK's "prohibited quads" (crossed sides,
        /// a corner of more than 180 degrees). The converter's rule
        /// (MeshOptimize.cpp): each corner exactly in line with its
        /// neighbours, or turning the quad's way -- by more than 1.5 steps,
        /// unless the four are exactly in one plane. (A piece too large to
        /// judge in 64 bits is not one: it goes as triangles.)
        static bool quadSafe(const LampVertex *const *v)
        {
            std::int64_t q[4][3];
            for (int i = 0; i < 4; ++i)
                for (int k = 0; k < 3; ++k)
                {
                    q[i][k] = (v[i]->pos[k] + 512) >> 10;
                    const std::int64_t d = q[i][k] - q[0][k];
                    if (d > 4096 || d < -4096) // (1,024 units: the lamp reaches 80)
                        return false;
                }
            auto cross = [&](int a, int b, int c, std::int64_t *out)
            {
                const std::int64_t e1[3] = {q[b][0] - q[a][0], q[b][1] - q[a][1], q[b][2] - q[a][2]};
                const std::int64_t e2[3] = {q[c][0] - q[a][0], q[c][1] - q[a][1], q[c][2] - q[a][2]};
                out[0] = e1[1] * e2[2] - e1[2] * e2[1];
                out[1] = e1[2] * e2[0] - e1[0] * e2[2];
                out[2] = e1[0] * e2[1] - e1[1] * e2[0];
            };
            std::int64_t turn[4][3], facing[3] = {0, 0, 0};
            for (int i = 0; i < 4; ++i)
            {
                cross((i + 3) & 3, i, (i + 1) & 3, turn[i]);
                for (int k = 0; k < 3; ++k)
                    facing[k] += turn[i][k];
            }
            std::int64_t n0[3];
            cross(0, 1, 2, n0);
            const bool planar =
                n0[0] * (q[3][0] - q[0][0]) + n0[1] * (q[3][1] - q[0][1]) + n0[2] * (q[3][2] - q[0][2]) == 0;
            for (int i = 0; i < 4; ++i)
            {
                const std::int64_t *t = turn[i];
                if (t[0] == 0 && t[1] == 0 && t[2] == 0)
                    continue; // exactly in line
                // (Its sign as the quad faces. Corners within 2^13 of each
                // other: a turn's terms within 2^27, the facing's 2^29, every
                // product and sum here within 2^60.)
                if (t[0] * facing[0] + t[1] * facing[1] + t[2] * facing[2] <= 0)
                    return false;
                if (planar)
                    continue;
                // More than 1.5 steps off the line through its neighbours:
                // |turn|^2 > 2.25 |next - previous|^2.
                const int a = (i + 3) & 3, c = (i + 1) & 3;
                const std::int64_t e[3] = {q[c][0] - q[a][0], q[c][1] - q[a][1], q[c][2] - q[a][2]};
                const std::int64_t area2 = t[0] * t[0] + t[1] * t[1] + t[2] * t[2];
                const std::int64_t length2 = e[0] * e[0] + e[1] * e[1] + e[2] * e[2];
                if (4 * area2 <= 9 * length2)
                    return false;
            }
            return true;
        }

        // ---- What the tests look at ------------------------------------
        /// The lines of the last surface (Q12, along its first and second
        /// axis: axisU, axisV), and the light the game adds at each crossing
        /// (sixteenths of the light map's).
        int columns() const { return columns_; }
        int rows() const { return rows_; }
        int axisU() const { return uAxis_; }
        int axisV() const { return vAxis_; }
        fx lineU(int m) const { return lineU_[m]; }
        fx lineV(int n) const { return lineV_[n]; }
        int addAt(int m, int n) const { return add_[m][n]; }

        /// The game's light (sixteenths of the light map's) for a point
        /// `sd`, `td` game sixteenths of a texel from where the light falls,
        /// `rad16` sixteenths of a unit across, at `gain` (lampGain).
        static constexpr int lampAdd(std::int32_t sd, std::int32_t td, std::int32_t rad16, std::int32_t gain)
        {
            sd = sd < 0 ? -sd : sd;
            td = td < 0 ? -td : td;
            const std::int32_t over = rad16 - ((sd > td ? sd : td) + (sd > td ? td : sd) / 2);
            return over <= 0 ? 0 : static_cast<int>((over * gain) >> 16);
        }
        /// How much light (65536ths of a sixteenth of the light map's for
        /// each sixteenth of a texel inside the edge) the lamp gives at
        /// `strength` (of 256: lampFalloff): the game's 255 for each unit,
        /// in a light map that counts 264 for each 256 of a wall's own
        /// (style "m").
        static constexpr std::int32_t lampGain(int strength)
        {
            // (255 * 65536 / (264 * 16 * 16) a step of strength, in 256ths.)
            return (strength * 63302) >> 8;
        }

    private:
        /// A side's crossing of a grid line: where (u, v and the world's),
        /// and the wall's own colour there (256ths of a level).
        struct Crossed
        {
            fx u, v;
            fx pos[3];
            std::int16_t colour256[3];
        };

        /// One of the surface's polygons, ready: its corners (their texture
        /// coordinates in the map's frame), where they are on the plane, its
        /// box there, and -- once a point of the grid inside it asks -- how
        /// the wall's colour runs across it.
        struct Polygon
        {
            LampGridCorner corner[4];
            fx u[4], v[4];
            int n;
            int sign; ///< which way round it goes in u, v: 1 or -1
            fx lo[2], hi[2];
            std::int32_t ds, dt; ///< what it was moved by (stream units)
            bool shaded;
            // Colour (256ths of a level) at (u, v), from the triangle (0, 1,
            // 2) and, for a quad, (0, 2, 3): c0 + ((u - u0) * cu + (v - v0)
            // * cv) >> 26 -- per quarter unit, in 65536ths.
            std::int32_t cu[2][3], cv[2][3], c0[2][3];
        };

        // ---- Setting up --------------------------------------------------

        static std::int32_t absolute(std::int32_t v) { return v < 0 ? -v : v; }
        static std::int64_t absolute64(std::int64_t v) { return v < 0 ? -v : v; }
        /// A corner's index round a polygon of n, a in [0, 2 n): a % n
        /// without the library's divide.
        static int ring(int a, int n) { return a >= n ? a - n : a; }
        static int shiftOf(int v)
        {
            int s = 0;
            while ((1 << s) < v)
                ++s;
            return s;
        }
        /// Twice the area of a triangle's texture (s, t), signed: 0 if the
        /// texture does not run across it.
        static std::int64_t sweep(const LampGridCorner *p)
        {
            return static_cast<std::int64_t>(p[1].s - p[0].s) * (p[2].t - p[0].t) -
                   static_cast<std::int64_t>(p[2].s - p[0].s) * (p[1].t - p[0].t);
        }
        /// Twice the triangle (p0, p1, p2)'s area on the plane's axes, in
        /// square quarter units (its corners are whole quarters).
        std::int64_t areaOn(const LampGridCorner &a, const LampGridCorner &b, const LampGridCorner &c) const
        {
            const std::int64_t u1 = (b.pos[uAxis_] - a.pos[uAxis_]) >> 10, v1 = (b.pos[vAxis_] - a.pos[vAxis_]) >> 10;
            const std::int64_t u2 = (c.pos[uAxis_] - a.pos[uAxis_]) >> 10, v2 = (c.pos[vAxis_] - a.pos[vAxis_]) >> 10;
            return u1 * v2 - u2 * v1;
        }

        /// The texture's s (or t: `ofT`) at (u, v) on the plane, in
        /// sixteenths of a stream unit: the map's.
        std::int64_t mapSum(bool ofT, fx u, fx v) const
        {
            return static_cast<std::int64_t>(u - mapU_) * (ofT ? tU_ : sU_) +
                   static_cast<std::int64_t>(v - mapV_) * (ofT ? tV_ : sV_);
        }
        std::int32_t map16(bool ofT, std::int64_t sum) const
        {
            return ((ofT ? mapT_ : mapS_) << 4) + static_cast<std::int32_t>((sum + (1 << 21)) >> 22);
        }
        static std::int32_t streamOf(std::int32_t sixteenths) { return (sixteenths + 8) >> 4; }

        /// Where the light falls on the surface's plane, how big it is, the
        /// texture's map, the grid's lines over the light and the light at
        /// each crossing. False if the light does not reach the plane, or the
        /// surface says nothing.
        bool begin(const std::uint32_t *words, int count, const fx *normal, const LampPlane &plane,
                   const LampLight &light, const LampGridTexture &texture, int step, LampGridCounts &counts)
        {
            columns_ = rows_ = 0;
            if (light.strength <= 0)
                return false;
            drop_ = 0;
            for (int k = 1; k < 3; ++k)
                drop_ = absolute(normal[k]) > absolute(normal[drop_]) ? k : drop_;
            uAxis_ = drop_ == 0 ? 1 : 0;
            vAxis_ = drop_ == 2 ? 1 : 2;
            if (plane.normal[drop_] == 0)
                return false;

            // The texture's map: from the surface's widest triangle whose
            // texture runs across it (the most exact).
            LampPolygonReader reader(words, count);
            LampGridCorner poly[4], best[3];
            std::int64_t bestArea = 0;
            while (reader.next(poly) != 0)
            {
                const std::int64_t area = absolute64(areaOn(poly[0], poly[1], poly[2]));
                if (area > bestArea && sweep(poly) != 0)
                {
                    bestArea = area;
                    best[0] = poly[0];
                    best[1] = poly[1];
                    best[2] = poly[2];
                }
            }
            if (bestArea == 0)
                return false;
            {
                const std::int64_t det = areaOn(best[0], best[1], best[2]);
                const std::int64_t u1 = (best[1].pos[uAxis_] - best[0].pos[uAxis_]) >> 10;
                const std::int64_t v1 = (best[1].pos[vAxis_] - best[0].pos[vAxis_]) >> 10;
                const std::int64_t u2 = (best[2].pos[uAxis_] - best[0].pos[uAxis_]) >> 10;
                const std::int64_t v2 = (best[2].pos[vAxis_] - best[0].pos[vAxis_]) >> 10;
                const std::int64_t s1 = best[1].s - best[0].s, s2 = best[2].s - best[0].s;
                const std::int64_t t1 = best[1].t - best[0].t, t2 = best[2].t - best[0].t;
                // (Per quarter unit, in 65536ths of a stream unit.)
                const std::int64_t su = ((s1 * v2 - s2 * v1) << 16) / det, sv = ((s2 * u1 - s1 * u2) << 16) / det;
                const std::int64_t tu = ((t1 * v2 - t2 * v1) << 16) / det, tv = ((t2 * u1 - t1 * u2) << 16) / det;
                if (absolute64(su) > 0x3FFFFFFF || absolute64(sv) > 0x3FFFFFFF || absolute64(tu) > 0x3FFFFFFF ||
                    absolute64(tv) > 0x3FFFFFFF)
                    return false;
                sU_ = static_cast<std::int32_t>(su);
                sV_ = static_cast<std::int32_t>(sv);
                tU_ = static_cast<std::int32_t>(tu);
                tV_ = static_cast<std::int32_t>(tv);
                mapU_ = best[0].pos[uAxis_];
                mapV_ = best[0].pos[vAxis_];
                mapS_ = best[0].s;
                mapT_ = best[0].t;
            }

            // Where the light falls, and how far off the plane it is.
            std::int64_t off64 = 0;
            for (int k = 0; k < 3; ++k)
                off64 += static_cast<std::int64_t>(light.at[k] - best[0].pos[k]) * normal[k];
            const fx off = static_cast<fx>(off64 >> 12);
            const fx rad = fxFromInt(kLampPatchRadius) - (off < 0 ? -off : off);
            if (rad <= fxFromInt(1))
                return false;
            rad16_ = rad >> 8;
            fx impact[3];
            for (int k = 0; k < 3; ++k)
                impact[k] = light.at[k] - static_cast<fx>((static_cast<std::int64_t>(normal[k]) * off) >> 12);
            gain_ = lampGain(light.strength);

            // The texture's sizes: the game's texels are the cooked ones
            // times the game's size over the cooked.
            width_ = texture.width > 0 ? texture.width : 1;
            height_ = texture.height > 0 ? texture.height : 1;
            sourceWidth_ = texture.sourceWidth > 0 ? texture.sourceWidth : width_;
            sourceHeight_ = texture.sourceHeight > 0 ? texture.sourceHeight : height_;
            widthShift_ = shiftOf(width_);
            heightShift_ = shiftOf(height_);
            const fx impactU = impact[uAxis_], impactV = impact[vAxis_];
            impactS16_ = map16(false, mapSum(false, impactU, impactV));
            impactT16_ = map16(true, mapSum(true, impactU, impactV));

            // How far across the plane the light reaches at its strongest
            // (80 units): that many game texels each way along the
            // texture's axes, taken back through the map (quarter units).
            constexpr std::int64_t kFull16 = static_cast<std::int64_t>(kLampPatchRadius) * 16;
            const std::int64_t radS = (kFull16 << widthShift_) / sourceWidth_;
            const std::int64_t radT = (kFull16 << heightShift_) / sourceHeight_;
            const std::int64_t d = static_cast<std::int64_t>(sU_) * tV_ - static_cast<std::int64_t>(sV_) * tU_;
            if (d == 0)
                return false;
            const std::int64_t ad = absolute64(d);
            const std::int64_t fullU = ((absolute64(tV_) * radS + absolute64(sV_) * radT) << 16) / ad + 1;
            const std::int64_t fullV = ((absolute64(tU_) * radS + absolute64(sU_) * radT) << 16) / ad + 1;
            // ... and at this light's, the less the farther off the plane.
            const std::int64_t reachU = fullU * rad16_ / kFull16 + 1, reachV = fullV * rad16_ / kFull16 + 1;

            // The lines round it, on whole steps from the world's origin --
            // twice as far apart, and again, on a texture stretched more
            // than 1.125 times (2.25, 4.5...): the game's own points are
            // farther apart on it too, and at 16 units the light would reach
            // past the grid's room. (By the texture alone, not the light: the
            // same lines from pass to pass. Between the scales maps use -- 1
            // and 1.25 -- so that two neighbours of one scale do not fall
            // either side of it by their rounding.)
            int quarterShift = step >= 64 ? 8 : (step >= 32 ? 7 : 6); // (16, 32 or 64 units, in quarters)
            {
                constexpr std::int64_t kStretched = kLampPatchRadius * 4 * 9 / 8; // (quarters, at 1.125)
                const std::int64_t most = fullU > fullV ? fullU : fullV;
                for (int k = 6; k < 12 && most > (kStretched << (k - 6)); ++k)
                    quarterShift = quarterShift > k ? quarterShift : k + 1;
            }
            stepShift_ = quarterShift + 10;
            const std::int64_t uq = impactU >> 10, vq = impactV >> 10;
            auto lines = [&](std::int64_t at, std::int64_t reach, fx *line)
            {
                std::int64_t lo = (at - reach) >> quarterShift, hi = -((-(at + reach)) >> quarterShift);
                if (hi - lo + 1 > kLines)
                {
                    // (Farther than the grid holds -- a texture stretched
                    // over the wall: the light is cut where it ends.)
                    ++counts.clamped;
                    lo = (at >> quarterShift) - (kLines - 1) / 2;
                    hi = lo + kLines - 1;
                }
                for (std::int64_t k = lo; k <= hi; ++k)
                    line[k - lo] = static_cast<fx>(k << stepShift_);
                return static_cast<int>(hi - lo + 1);
            };
            columns_ = lines(uq, reachU > 0x7FFFFFF ? 0x7FFFFFF : reachU, lineU_);
            rows_ = lines(vq, reachV > 0x7FFFFFF ? 0x7FFFFFF : reachV, lineV_);
            if (columns_ < 2 || rows_ < 2)
            {
                columns_ = rows_ = 0;
                return false;
            }
            // The light at each crossing; the texture's coordinates there
            // kept by line, for the points made.
            for (int m = 0; m < columns_; ++m)
            {
                sumU_[m][0] = static_cast<std::int64_t>(lineU_[m] - mapU_) * sU_;
                sumU_[m][1] = static_cast<std::int64_t>(lineU_[m] - mapU_) * tU_;
            }
            for (int k = 0; k < rows_; ++k)
            {
                sumV_[k][0] = static_cast<std::int64_t>(lineV_[k] - mapV_) * sV_;
                sumV_[k][1] = static_cast<std::int64_t>(lineV_[k] - mapV_) * tV_;
            }
            for (int m = 0; m < columns_; ++m)
            {
                for (int k = 0; k < rows_; ++k)
                {
                    const std::int32_t s16 = map16(false, sumU_[m][0] + sumV_[k][0]);
                    const std::int32_t t16 = map16(true, sumU_[m][1] + sumV_[k][1]);
                    const std::int32_t sd = static_cast<std::int32_t>(
                        (static_cast<std::int64_t>(s16 - impactS16_) * sourceWidth_) >> (4 + widthShift_));
                    const std::int32_t td = static_cast<std::int32_t>(
                        (static_cast<std::int64_t>(t16 - impactT16_) * sourceHeight_) >> (4 + heightShift_));
                    add_[m][k] = static_cast<std::int16_t>(lampAdd(sd, td, rad16_, gain_));
                    made_[m][k] = false;
                }
            }
            // The plane: where a point of the grid is off the two axes.
            for (int k = 0; k < 3; ++k)
                planeNormal_[k] = plane.normal[k];
            planeDist_ = plane.dist;
            flat_ = plane.normal[uAxis_] == 0 && plane.normal[vAxis_] == 0;
            if (flat_)
                flatAt_ = static_cast<fx>((static_cast<std::int64_t>(plane.dist) << 30) / plane.normal[drop_]);
            return true;
        }

        /// Ready `p` from the polygon `corners` (n of them), if the light
        /// reaches it: its place on the plane, its box, brought into the
        /// map's frame. False if it is clear of the light. (A corner of it
        /// on a point of the grid is that point, as the polygon has it.)
        bool setUp(const LampGridCorner *corners, int n, Polygon &p)
        {
            p.n = n;
            for (int i = 0; i < n; ++i)
            {
                p.u[i] = corners[i].pos[uAxis_];
                p.v[i] = corners[i].pos[vAxis_];
            }
            p.lo[0] = p.hi[0] = p.u[0];
            p.lo[1] = p.hi[1] = p.v[0];
            for (int i = 1; i < n; ++i)
            {
                p.lo[0] = p.u[i] < p.lo[0] ? p.u[i] : p.lo[0];
                p.hi[0] = p.u[i] > p.hi[0] ? p.u[i] : p.hi[0];
                p.lo[1] = p.v[i] < p.lo[1] ? p.v[i] : p.lo[1];
                p.hi[1] = p.v[i] > p.hi[1] ? p.v[i] : p.hi[1];
            }
            if (p.hi[0] <= lineU_[0] || p.lo[0] >= lineU_[columns_ - 1] || p.hi[1] <= lineV_[0] ||
                p.lo[1] >= lineV_[rows_ - 1])
                return false;
            std::int64_t area = 0;
            for (int i = 0; i < n; ++i)
            {
                const int j = ring(i + 1, n);
                area += static_cast<std::int64_t>(p.u[i] >> 10) * (p.v[j] >> 10) -
                        static_cast<std::int64_t>(p.u[j] >> 10) * (p.v[i] >> 10);
            }
            if (area == 0)
                return false;
            p.sign = area > 0 ? 1 : -1;
            // Moved by whole repeats from the map's frame (a group too wide
            // for the hardware's coordinates)? Brought back.
            repeatsOf(corners[0], p.ds, p.dt);
            for (int i = 0; i < n; ++i)
            {
                p.corner[i] = corners[i];
                p.corner[i].s -= p.ds;
                p.corner[i].t -= p.dt;
            }
            p.shaded = false;
            crossedCount_ = 0;
            for (auto &edge : crossAt_)
                for (auto &axis : edge)
                    for (std::uint8_t &at : axis)
                        at = 0xFF;
            return true;
        }

        /// By how much (stream units, whole repeats of the texture) a
        /// polygon with the corner `c` was moved from the map's frame.
        void repeatsOf(const LampGridCorner &c, std::int32_t &ds, std::int32_t &dt) const
        {
            const fx u = c.pos[uAxis_], v = c.pos[vAxis_];
            const std::int32_t s = streamOf(map16(false, mapSum(false, u, v)));
            const std::int32_t t = streamOf(map16(true, mapSum(true, u, v)));
            ds = ((c.s - s + (width_ << 3)) >> (widthShift_ + 4)) << (widthShift_ + 4);
            dt = ((c.t - t + (height_ << 3)) >> (heightShift_ + 4)) << (heightShift_ + 4);
        }

        /// Whether (u, v) lies strictly inside the side a-b, all in the
        /// map's frame (whole quarter units: exact).
        static bool insideSide(fx u, fx v, fx au, fx av, fx bu, fx bv)
        {
            const std::int64_t du = (bu - au) >> 10, dv = (bv - av) >> 10;
            const std::int64_t qu = (u - au) >> 10, qv = (v - av) >> 10;
            if (du * qv != dv * qu)
                return false;
            const std::int64_t along = du * qu + dv * qv;
            return along > 0 && along < du * du + dv * dv;
        }

        /// The surface's corners on the grid's lines, inside it (in the
        /// map's frame): one on a crossing of two is that point of the grid,
        /// as the surface has it there; the rest go in the sides of the
        /// pieces they lie in the middle of -- as do those off the lines
        /// that lie in the middle of another of its polygons' sides (where
        /// its mesh meets itself in a T: the piece along that side would
        /// pass by it, and leave a crack).
        void gatherCorners(const std::uint32_t *words, int count)
        {
            cornerCount_ = 0;
            const fx mask = (static_cast<fx>(1) << stepShift_) - 1;
            LampPolygonReader reader(words, count);
            LampGridCorner poly[4];
            while (const int n = reader.next(poly))
            {
                for (int i = 0; i < n; ++i)
                {
                    const fx u = poly[i].pos[uAxis_], v = poly[i].pos[vAxis_];
                    const bool onU = (u & mask) == 0, onV = (v & mask) == 0;
                    if (u < lineU_[0] || u > lineU_[columns_ - 1] || v < lineV_[0] || v > lineV_[rows_ - 1])
                        continue;
                    if (!onU && !onV)
                        continue; // (teeCorners)
                    LampGridCorner q = poly[i];
                    std::int32_t ds, dt;
                    repeatsOf(q, ds, dt);
                    q.s -= ds;
                    q.t -= dt;
                    if (onU && onV)
                    {
                        const int m = static_cast<int>((u - lineU_[0]) >> stepShift_);
                        const int k = static_cast<int>((v - lineV_[0]) >> stepShift_);
                        if (made_[m][k])
                            continue;
                        made_[m][k] = true;
                        LampVertex &g = grid_[m][k];
                        for (int a = 0; a < 3; ++a)
                            g.pos[a] = q.pos[a];
                        g.s = q.s;
                        g.t = q.t;
                        std::int32_t colour[3];
                        for (int ch = 0; ch < 3; ++ch)
                            colour[ch] = ((q.colour >> (5 * ch)) & 31) * 256;
                        g.colour = lit(colour, add_[m][k]);
                        continue;
                    }
                    bool known = false;
                    for (int j = 0; j < cornerCount_ && !known; ++j)
                        known = corners_[j].pos[uAxis_] == u && corners_[j].pos[vAxis_] == v;
                    if (!known && cornerCount_ < kCorners)
                        corners_[cornerCount_++] = q;
                }
            }
            // (Those off the lines kept only where they make a T. Not on a
            // DS sent the game, fullGuest(), which has no room for it: a DS
            // guest's light may crack there, at a T of its surface's mesh.)
            if (fullGuest())
                teeCorners(words, count);
        }

        /// Of the surface's corners inside the grid and on none of its
        /// lines, those that lie in the middle of a side of another of its
        /// polygons: kept with the rest (gatherCorners).
        HL_FULL_INLINE void teeCorners(const std::uint32_t *words, int count)
        {
            const fx mask = (static_cast<fx>(1) << stepShift_) - 1;
            LampGridCorner off[kCorners];
            int offCount = 0;
            LampGridCorner poly[4];
            LampPolygonReader reader(words, count);
            while (const int n = reader.next(poly))
            {
                for (int i = 0; i < n; ++i)
                {
                    const fx u = poly[i].pos[uAxis_], v = poly[i].pos[vAxis_];
                    if ((u & mask) == 0 || (v & mask) == 0 || u < lineU_[0] || u > lineU_[columns_ - 1] ||
                        v < lineV_[0] || v > lineV_[rows_ - 1])
                        continue;
                    bool known = false;
                    for (int j = 0; j < offCount && !known; ++j)
                        known = off[j].pos[uAxis_] == u && off[j].pos[vAxis_] == v;
                    if (!known && offCount < kCorners)
                        off[offCount++] = poly[i];
                }
            }
            if (offCount == 0)
                return;
            bool tee[kCorners] = {};
            LampPolygonReader again(words, count);
            while (const int n = again.next(poly))
            {
                for (int i = 0; i < n; ++i)
                {
                    const LampGridCorner &a = poly[i], &b = poly[i + 1 < n ? i + 1 : 0];
                    for (int j = 0; j < offCount; ++j)
                        tee[j] = tee[j] || insideSide(off[j].pos[uAxis_], off[j].pos[vAxis_], a.pos[uAxis_],
                                                      a.pos[vAxis_], b.pos[uAxis_], b.pos[vAxis_]);
                }
            }
            for (int j = 0; j < offCount && cornerCount_ < kCorners; ++j)
            {
                if (!tee[j])
                    continue;
                LampGridCorner q = off[j];
                std::int32_t ds, dt;
                repeatsOf(q, ds, dt);
                q.s -= ds;
                q.t -= dt;
                corners_[cornerCount_++] = q;
            }
        }

        /// How the wall's colour runs across `p`, worked out.
        static void shade(Polygon &p)
        {
            p.shaded = true;
            const LampGridCorner *c = p.corner;
            for (int half = 0; half < (p.n == 4 ? 2 : 1); ++half)
            {
                const int y = half == 0 ? 1 : 2, z = half == 0 ? 2 : 3;
                const std::int64_t u1 = (p.u[y] - p.u[0]) >> 10, v1 = (p.v[y] - p.v[0]) >> 10;
                const std::int64_t u2 = (p.u[z] - p.u[0]) >> 10, v2 = (p.v[z] - p.v[0]) >> 10;
                const std::int64_t det = u1 * v2 - u2 * v1;
                for (int ch = 0; ch < 3; ++ch)
                {
                    const std::int32_t cx = ((c[0].colour >> (5 * ch)) & 31) * 256;
                    p.c0[half][ch] = cx;
                    if (det == 0)
                    {
                        p.cu[half][ch] = p.cv[half][ch] = 0;
                        continue;
                    }
                    const std::int64_t c1 = ((c[y].colour >> (5 * ch)) & 31) * 256 - cx;
                    const std::int64_t c2 = ((c[z].colour >> (5 * ch)) & 31) * 256 - cx;
                    const std::int64_t cu = ((c1 * v2 - c2 * v1) << 16) / det, cv = ((c2 * u1 - c1 * u2) << 16) / det;
                    p.cu[half][ch] = static_cast<std::int32_t>(cu > 0x7FFFFFFF ? 0x7FFFFFFF : (cu < -0x7FFFFFFF ? -0x7FFFFFFF : cu));
                    p.cv[half][ch] = static_cast<std::int32_t>(cv > 0x7FFFFFFF ? 0x7FFFFFFF : (cv < -0x7FFFFFFF ? -0x7FFFFFFF : cv));
                }
            }
        }

        // ---- Points of the light -----------------------------------------

        /// Which way round `p`'s side i -> i+1 a point (u, v) is: >= 0
        /// inside or on it.
        static std::int64_t side(const Polygon &p, int i, fx u, fx v)
        {
            const int j = ring(i + 1, p.n);
            return (static_cast<std::int64_t>(p.u[j] - p.u[i]) * (v - p.v[i]) -
                    static_cast<std::int64_t>(p.v[j] - p.v[i]) * (u - p.u[i])) *
                   p.sign;
        }
        static bool inside(const Polygon &p, fx u, fx v)
        {
            for (int i = 0; i < p.n; ++i)
            {
                if (side(p, i, u, v) < 0)
                    return false;
            }
            return true;
        }

        /// The wall's own colour at (u, v) on `p`, a channel in 256ths of a
        /// level.
        static void colourAt(Polygon &p, fx u, fx v, std::int32_t *out)
        {
            if (!p.shaded)
                shade(p);
            // (A quad: the half of it (u, v) is in, across its 0 -> 2.)
            int half = 0;
            if (p.n == 4)
            {
                const std::int64_t across = (static_cast<std::int64_t>(p.u[2] - p.u[0]) * (v - p.v[0]) -
                                             static_cast<std::int64_t>(p.v[2] - p.v[0]) * (u - p.u[0])) *
                                            p.sign;
                half = across > 0 ? 1 : 0;
            }
            const std::int64_t du = u - p.u[0], dv = v - p.v[0];
            for (int ch = 0; ch < 3; ++ch)
            {
                const std::int32_t c =
                    p.c0[half][ch] + static_cast<std::int32_t>((du * p.cu[half][ch] + dv * p.cv[half][ch]) >> 26);
                out[ch] = c < 0 ? 0 : (c > 31 * 256 ? 31 * 256 : c);
            }
        }

        static std::uint16_t lit(const std::int32_t *colour256, int add)
        {
            std::uint16_t colour = 0;
            for (int ch = 0; ch < 3; ++ch)
                colour |= static_cast<std::uint16_t>(lampLift(colour256[ch], add) << (5 * ch));
            return colour;
        }

        /// The texture's coordinates (stream units, the map's frame) at
        /// (u, v).
        void placeAt(fx u, fx v, LampVertex &out) const
        {
            out.s = streamOf(map16(false, mapSum(false, u, v)));
            out.t = streamOf(map16(true, mapSum(true, u, v)));
        }

        /// How far off the two axes the plane is at (u, v): Q12.
        fx planeAt(fx u, fx v) const
        {
            if (flat_)
                return flatAt_;
            const std::int64_t rest = (static_cast<std::int64_t>(planeDist_) << 30) -
                                      static_cast<std::int64_t>(planeNormal_[uAxis_]) * u -
                                      static_cast<std::int64_t>(planeNormal_[vAxis_]) * v;
            return static_cast<fx>(rest / planeNormal_[drop_]);
        }

        /// The crossing (m, n) of the grid, worked out on `p` (it is on it)
        /// the first time it is asked for: on the plane, the same for every
        /// surface on it.
        const LampVertex &gridPoint(Polygon &p, int m, int n)
        {
            LampVertex &v = grid_[m][n];
            if (made_[m][n])
                return v;
            made_[m][n] = true;
            v.pos[uAxis_] = lineU_[m];
            v.pos[vAxis_] = lineV_[n];
            v.pos[drop_] = planeAt(lineU_[m], lineV_[n]);
            v.s = streamOf(map16(false, sumU_[m][0] + sumV_[n][0]));
            v.t = streamOf(map16(true, sumU_[m][1] + sumV_[n][1]));
            std::int32_t colour[3];
            colourAt(p, lineU_[m], lineV_[n], colour);
            v.colour = lit(colour, add_[m][n]);
            return v;
        }

        /// The light at a point of the square (m, n) that is not one of its
        /// corners: run from theirs, as the game's light map runs from point
        /// to point.
        int addInside(int m, int n, fx u, fx v) const
        {
            const std::int64_t w = static_cast<std::int64_t>(1) << stepShift_;
            const std::int64_t x = u - lineU_[m], y = v - lineV_[n];
            const std::int64_t sum = add_[m][n] * (w - x) * (w - y) + add_[m + 1][n] * x * (w - y) +
                                     add_[m][n + 1] * (w - x) * y + add_[m + 1][n + 1] * x * y;
            return static_cast<int>(sum >> (2 * stepShift_));
        }

        // ---- Cutting -----------------------------------------------------

        /// A corner of a piece of a polygon cut to a square: which it is,
        /// and what the side after it runs along (one of the polygon's
        /// sides, 0..3, or one of the square's, 4..7: left, right, bottom,
        /// top).
        struct Cut
        {
            fx u, v;
            std::uint8_t kind;  ///< kCorner, kEdge, kGrid
            std::uint8_t which; ///< kCorner: the polygon's corner; kEdge: of the crossings kept; kGrid: 0..3 the square's
                                ///< corner; kInserted: of the surface's corners kept
            std::uint8_t along; ///< the side after it
        };
        static constexpr std::uint8_t kCorner = 0, kEdge = 1, kGrid = 2, kInserted = 3;

        /// Where `p`'s side `e` crosses the line u = lineU_[l] (`onU`) or
        /// v = lineV_[l]: worked out once, from the side's two ends taken in
        /// one order whichever polygon asks, so that its neighbour makes the
        /// same point.
        const Crossed &crossing(const Polygon &p, int e, bool onU, int l)
        {
            std::uint8_t &at = crossAt_[e][onU ? 0 : 1][l];
            if (at != 0xFF)
                return crossed_[at];
            const int f = ring(e + 1, p.n);
            int a = e, b = f;
            if (p.u[b] < p.u[a] || (p.u[b] == p.u[a] && p.v[b] < p.v[a]))
            {
                a = f;
                b = e;
            }
            const fx x = onU ? lineU_[l] : lineV_[l];
            std::int64_t along = onU ? x - p.u[a] : x - p.v[a];
            std::int64_t whole = onU ? p.u[b] - p.u[a] : p.v[b] - p.v[a];
            if (whole < 0)
            {
                along = -along;
                whole = -whole;
            }
            // (How far along, in 2^24ths: one divide for the whole point.)
            const std::int64_t part = whole != 0 ? (along << 24) / whole : 0;
            auto run = [part](std::int64_t from, std::int64_t to)
            {
                return static_cast<std::int32_t>(from + (((to - from) * part + (1 << 23)) >> 24));
            };
            at = static_cast<std::uint8_t>(crossedCount_);
            Crossed &c = crossed_[crossedCount_++];
            c.u = onU ? x : run(p.u[a], p.u[b]);
            c.v = onU ? run(p.v[a], p.v[b]) : x;
            c.pos[uAxis_] = c.u;
            c.pos[vAxis_] = c.v;
            c.pos[drop_] = run(p.corner[a].pos[drop_], p.corner[b].pos[drop_]);
            for (int ch = 0; ch < 3; ++ch)
                c.colour256[ch] = static_cast<std::int16_t>(
                    run(((p.corner[a].colour >> (5 * ch)) & 31) * 256, ((p.corner[b].colour >> (5 * ch)) & 31) * 256));
            return c;
        }

        /// The square (m, n)'s side `l` (0 left u = U[m], 1 right, 2 bottom
        /// v = V[n], 3 top): whether (u, v) is on its inner side or on it.
        bool within(int m, int n, int l, fx u, fx v) const
        {
            switch (l)
            {
            case 0: return u >= lineU_[m];
            case 1: return u <= lineU_[m + 1];
            case 2: return v >= lineV_[n];
            default: return v <= lineV_[n + 1];
            }
        }

        /// `p` cut to the square (m, n), into `out` (12 of room): how many
        /// corners.
        int cutToSquare(const Polygon &p, int m, int n, Cut *out)
        {
            Cut a[12], b[12];
            int count = p.n;
            for (int i = 0; i < p.n; ++i)
                a[i] = Cut{p.u[i], p.v[i], kCorner, static_cast<std::uint8_t>(i), static_cast<std::uint8_t>(i)};
            Cut *in = a, *made = b;
            for (int l = 0; l < 4 && count >= 3; ++l)
            {
                int k = 0;
                for (int i = 0; i < count; ++i)
                {
                    const Cut &c = in[i], &d = in[ring(i + 1, count)];
                    const bool cIn = within(m, n, l, c.u, c.v), dIn = within(m, n, l, d.u, d.v);
                    if (cIn != dIn)
                    {
                        Cut x;
                        x.along = cIn ? static_cast<std::uint8_t>(4 + l) : c.along;
                        if (c.along >= 4)
                        {
                            // (Along one of the square's sides, across
                            // another: one of its corners.)
                            const int l2 = c.along - 4;
                            x.kind = kGrid;
                            const int right = (l == 1 || l2 == 1) ? 1 : 0, top = (l == 3 || l2 == 3) ? 1 : 0;
                            x.which = static_cast<std::uint8_t>(right + 2 * top);
                            x.u = lineU_[m + right];
                            x.v = lineV_[n + top];
                        }
                        else
                        {
                            const int line = l == 0 ? m : l == 1 ? m + 1 : l == 2 ? n : n + 1;
                            const Crossed &q = crossing(p, c.along, l < 2, line);
                            x.kind = kEdge;
                            x.which = static_cast<std::uint8_t>(&q - crossed_);
                            x.u = q.u;
                            x.v = q.v;
                        }
                        made[k++] = x;
                    }
                    if (dIn)
                        made[k++] = d;
                    if (k > 10)
                        break;
                }
                count = k;
                Cut *swap = in;
                in = made;
                made = swap;
            }
            // (Worked out from the polygon's whole side, a crossing can fall
            // outside the square: a side nearly along a grid line, which an
            // earlier line's crossing put on that line by its rounding, meets
            // it again past the square's corner. On the line already, it is
            // then that corner -- the grid's own vertex, which the square
            // next to it shares: no piece reaches past its square.)
            {
                const fx uLo = lineU_[m], uHi = lineU_[m + 1], vLo = lineV_[n], vHi = lineV_[n + 1];
                for (int i = 0; i < count; ++i)
                {
                    Cut &x = in[i];
                    if (x.kind != kEdge || (x.u >= uLo && x.u <= uHi && x.v >= vLo && x.v <= vHi))
                        continue;
                    x.u = x.u < uLo ? uLo : (x.u > uHi ? uHi : x.u);
                    x.v = x.v < vLo ? vLo : (x.v > vHi ? vHi : x.v);
                    x.kind = kGrid;
                    x.which = static_cast<std::uint8_t>((x.u == uHi ? 1 : 0) + (x.v == vHi ? 2 : 0));
                }
            }
            // Points the same as the one before: one (a grid corner over a
            // crossing that falls on it).
            int k = 0;
            for (int i = 0; i < count; ++i)
            {
                const Cut &c = in[i];
                if (k > 0 && out[k - 1].u == c.u && out[k - 1].v == c.v)
                {
                    if (c.kind == kGrid)
                    {
                        out[k - 1].kind = kGrid;
                        out[k - 1].which = c.which;
                    }
                    out[k - 1].along = c.along;
                    continue;
                }
                out[k++] = c;
            }
            while (k > 1 && out[k - 1].u == out[0].u && out[k - 1].v == out[0].v)
            {
                if (out[k - 1].kind == kGrid)
                {
                    out[0].kind = kGrid;
                    out[0].which = out[k - 1].which;
                }
                --k;
            }
            // A crossing -- or a corner of the polygon -- that falls exactly on
            // a grid corner is that corner: the one vertex every piece there
            // has.
            for (int i = 0; i < k; ++i)
            {
                Cut &c = out[i];
                if (c.kind != kEdge && c.kind != kCorner)
                    continue;
                for (int q = 0; q < 4; ++q)
                {
                    if (c.u == lineU_[m + (q & 1)] && c.v == lineV_[n + (q >> 1)])
                    {
                        c.kind = kGrid;
                        c.which = static_cast<std::uint8_t>(q);
                    }
                }
            }
            return k;
        }

        /// Twice the signed area of the piece `c` (n corners), about its
        /// first corner.
        static std::int64_t areaOf(const Cut *c, int n)
        {
            std::int64_t area = 0;
            for (int i = 1; i + 1 < n; ++i)
                area += static_cast<std::int64_t>(c[i].u - c[0].u) * (c[i + 1].v - c[0].v) -
                        static_cast<std::int64_t>(c[i + 1].u - c[0].u) * (c[i].v - c[0].v);
            return area;
        }

        /// Whether one of the surface's corners lies strictly inside one of
        /// the square (m, n)'s sides: then it is cut, to have it.
        bool cornerOnSquare(int m, int n) const
        {
            for (int j = 0; j < cornerCount_; ++j)
            {
                const fx u = corners_[j].pos[uAxis_], v = corners_[j].pos[vAxis_];
                const bool onV = (u == lineU_[m] || u == lineU_[m + 1]) && v > lineV_[n] && v < lineV_[n + 1];
                const bool onH = (v == lineV_[n] || v == lineV_[n + 1]) && u > lineU_[m] && u < lineU_[m + 1];
                if (onV || onH)
                    return true;
            }
            return false;
        }

        /// The surface's corners in the middle of the piece's sides -- one
        /// that runs along a line of the plane's axes, or along one of
        /// `p`'s sides: put in, in order. Returns the new count (`c` has 12
        /// of room).
        int addCornersOnSides(const Polygon &p, Cut *c, int n) const
        {
            if (cornerCount_ == 0)
                return n;
            Cut out[12];
            int k = 0;
            for (int i = 0; i < n && k < 12; ++i)
            {
                out[k++] = c[i];
                const Cut &x = c[i], &y = c[ring(i + 1, n)];
                const bool onU = x.u == y.u, onV = x.v == y.v;
                // (A slanted side is one of the polygon's, or a square's
                // across it: none there.)
                if (!onU && !onV && x.along >= 4)
                    continue;
                const int e = x.along & 3, f = ring(e + 1, p.n);
                // (Ordered along the way it runs most.)
                const bool byU = onV || (!onU && (x.u > y.u ? x.u - y.u : y.u - x.u) >=
                                                     (x.v > y.v ? x.v - y.v : y.v - x.v));
                fx from = byU ? x.u : x.v;
                const fx to = byU ? y.u : y.v;
                const int way = to > from ? 1 : -1;
                for (;;)
                {
                    // (The next along, strictly between.)
                    int best = -1;
                    fx bestAt = 0;
                    for (int j = 0; j < cornerCount_; ++j)
                    {
                        const fx qu = corners_[j].pos[uAxis_], qv = corners_[j].pos[vAxis_];
                        const fx at = byU ? qu : qv;
                        if ((at - from) * way <= 0 || (to - at) * way <= 0)
                            continue;
                        if (onU ? qu != x.u
                                : onV ? qv != x.v : !insideSide(qu, qv, p.u[e], p.v[e], p.u[f], p.v[f]))
                            continue;
                        if (best < 0 || (at - bestAt) * way < 0)
                        {
                            best = j;
                            bestAt = at;
                        }
                    }
                    if (best < 0 || k >= 12)
                        break;
                    out[k++] = Cut{corners_[best].pos[uAxis_], corners_[best].pos[vAxis_], kInserted,
                                   static_cast<std::uint8_t>(best), x.along};
                    from = bestAt;
                }
            }
            for (int i = 0; i < k; ++i)
                c[i] = out[i];
            return k;
        }

        /// The vertex for the piece's corner `c` of the square (m, n) on `p`.
        void vertexOf(Polygon &p, int m, int n, const Cut &c, LampVertex &v, const LampVertex *&use)
        {
            if (c.kind == kGrid)
            {
                use = &gridPoint(p, m + (c.which & 1), n + (c.which >> 1));
                return;
            }
            std::int32_t colour[3];
            if (c.kind == kCorner || c.kind == kInserted)
            {
                const LampGridCorner &q = c.kind == kCorner ? p.corner[c.which] : corners_[c.which];
                for (int k = 0; k < 3; ++k)
                    v.pos[k] = q.pos[k];
                v.s = q.s;
                v.t = q.t;
                for (int ch = 0; ch < 3; ++ch)
                    colour[ch] = ((q.colour >> (5 * ch)) & 31) * 256;
            }
            else
            {
                const Crossed *q = &crossed_[c.which];
                for (int k = 0; k < 3; ++k)
                    v.pos[k] = q->pos[k];
                for (int ch = 0; ch < 3; ++ch)
                    colour[ch] = q->colour256[ch];
                placeAt(q->u, q->v, v);
            }
            v.colour = lit(colour, addInside(m, n, c.u, c.v));
            use = &v;
        }

        /// Whether the turn at corner i of `c` (n corners) is a true one --
        /// not three in a line.
        static bool turns(const Cut *c, int n, int i)
        {
            const Cut &x = c[ring(i + n - 1, n)], &y = c[i], &z = c[ring(i + 1, n)];
            return static_cast<std::int64_t>(y.u - x.u) * (z.v - x.v) - static_cast<std::int64_t>(y.v - x.v) * (z.u - x.u) != 0;
        }

        /// Send the piece `c` (n corners) of the square (m, n), cut from `p`.
        template <class Out>
        bool sendPiece(Polygon &p, int m, int n, Cut *c, int count, Out &out)
        {
            LampVertex made[13];
            const LampVertex *v[13];
            for (int i = 0; i < count; ++i)
                vertexOf(p, m, n, c[i], made[i], v[i]);
            if (count <= 4)
            {
                bool flat = false;
                for (int i = 0; i < count && !flat; ++i)
                    flat = !turns(c, count, i);
                // (A quad as it is sent, rounded to the quarter unit, must
                // not be one the hardware draws wrongly: else triangles.)
                if (count == 3 || (!flat && quadSafe(v)))
                    return out.polygon(v, count, p.ds, p.dt);
            }
            // More (or a quad with a corner in line): a fan, from a corner
            // whose own turn and both neighbours' are true ones -- then no
            // triangle of it has no area, and every point on its sides is a
            // corner of one.
            int from = -1;
            for (int i = 0; i < count && from < 0; ++i)
            {
                if (turns(c, count, i) && turns(c, count, ring(i + 1, count)) && turns(c, count, ring(i + count - 1, count)))
                    from = i;
            }
            if (from >= 0)
            {
                for (int i = 1; i + 1 < count; ++i)
                {
                    const LampVertex *tri[3] = {v[from], v[ring(from + i, count)], v[ring(from + i + 1, count)]};
                    if (!out.polygon(tri, 3, p.ds, p.dt))
                        return false;
                }
                return true;
            }
            // None: from the middle of it (the mean of its corners: on the
            // plane, as they are).
            LampVertex &middle = made[12];
            std::int64_t uu = 0, vv = 0, pos[3] = {0, 0, 0};
            for (int i = 0; i < count; ++i)
            {
                uu += c[i].u;
                vv += c[i].v;
                for (int k = 0; k < 3; ++k)
                    pos[k] += v[i]->pos[k];
            }
            const fx mu = static_cast<fx>(uu / count), mv = static_cast<fx>(vv / count);
            for (int k = 0; k < 3; ++k)
                middle.pos[k] = static_cast<fx>(pos[k] / count);
            middle.pos[uAxis_] = mu;
            middle.pos[vAxis_] = mv;
            placeAt(mu, mv, middle);
            std::int32_t colour[3];
            colourAt(p, mu, mv, colour);
            middle.colour = lit(colour, addInside(m, n, mu, mv));
            for (int i = 0; i < count; ++i)
            {
                const LampVertex *tri[3] = {&middle, v[i], v[ring(i + 1, count)]};
                if (!out.polygon(tri, 3, p.ds, p.dt))
                    return false;
            }
            return true;
        }

        /// The light on the polygon `p`: its whole squares in strips, row by
        /// row, and the squares its sides cross cut to it.
        template <class Out>
        bool lightPolygon(Polygon &p, Out &out, LampGridCounts &counts)
        {
            // The squares its box covers.
            int m0 = 0, m1 = columns_ - 2, n0 = 0, n1 = rows_ - 2;
            while (m0 <= m1 && lineU_[m0 + 1] <= p.lo[0])
                ++m0;
            while (m1 >= m0 && lineU_[m1] >= p.hi[0])
                --m1;
            while (n0 <= n1 && lineV_[n0 + 1] <= p.lo[1])
                ++n0;
            while (n1 >= n0 && lineV_[n1] >= p.hi[1])
                --n1;
            // Which crossings are on it (1) or not (0).
            std::uint8_t on[kLines][kLines];
            for (int m = m0; m <= m1 + 1; ++m)
            {
                for (int n = n0; n <= n1 + 1; ++n)
                    on[m][n] = inside(p, lineU_[m], lineV_[n]) ? 1 : 0;
            }
            for (int n = n0; n <= n1; ++n)
            {
                int run = -1; // the first square of a run of whole ones
                auto flush = [&](int end) {
                    if (run < 0)
                        return true;
                    const LampVertex *v[2 * kLines];
                    int k = 0;
                    for (int m = run; m <= end; ++m)
                    {
                        v[k++] = &gridPoint(p, m, n + 1);
                        v[k++] = &gridPoint(p, m, n);
                    }
                    counts.cells += end - run;
                    run = -1;
                    return out.strip(v, k, p.ds, p.dt);
                };
                for (int m = m0; m <= m1; ++m)
                {
                    const bool lit = add_[m][n] > 0 || add_[m + 1][n] > 0 || add_[m][n + 1] > 0 || add_[m + 1][n + 1] > 0;
                    if (!lit)
                    {
                        if (!flush(m))
                            return false;
                        continue;
                    }
                    const bool whole = on[m][n] && on[m + 1][n] && on[m][n + 1] && on[m + 1][n + 1];
                    if (whole && !cornerOnSquare(m, n))
                    {
                        if (run < 0)
                            run = m;
                        continue;
                    }
                    if (!flush(m))
                        return false;
                    Cut c[12];
                    int count = cutToSquare(p, m, n, c);
                    if (count < 3 || areaOf(c, count) == 0)
                        continue;
                    count = addCornersOnSides(p, c, count);
                    ++counts.pieces;
                    if (!sendPiece(p, m, n, c, count, out))
                        return false;
                }
                if (!flush(m1 + 1))
                    return false;
            }
            return true;
        }

        // ---- The surface's -----------------------------------------------
        int drop_ = 0, uAxis_ = 1, vAxis_ = 2;
        std::int32_t rad16_ = 0, gain_ = 0;
        int width_ = 1, height_ = 1, sourceWidth_ = 1, sourceHeight_ = 1, widthShift_ = 0, heightShift_ = 0;
        int stepShift_ = 16; ///< the grid's step, a power of two in Q12
        // The texture's map: s = mapS_ + ((u - mapU_) sU_ + (v - mapV_) sV_)
        // >> 26 (stream units; Q12 u, v), t the same.
        fx mapU_ = 0, mapV_ = 0;
        std::int32_t mapS_ = 0, mapT_ = 0, sU_ = 0, sV_ = 0, tU_ = 0, tV_ = 0;
        std::int32_t impactS16_ = 0, impactT16_ = 0; ///< where the light falls, sixteenths of a stream unit
        std::int32_t planeNormal_[3] = {0, 0, 0};
        fx planeDist_ = 0, flatAt_ = 0;
        bool flat_ = true; ///< the plane square to its dropped axis: one height for all
        int columns_ = 0, rows_ = 0;
        fx lineU_[kLines], lineV_[kLines];
        std::int64_t sumU_[kLines][2], sumV_[kLines][2]; ///< the map's sums (s, t) along each line
        std::int16_t add_[kLines][kLines];
        bool made_[kLines][kLines];
        LampVertex grid_[kLines][kLines];
        // The polygon's.
        Crossed crossed_[kCrossings];
        int crossedCount_ = 0;
        std::uint8_t crossAt_[4][2][kLines]; ///< into crossed_; 0xFF: not yet
        // The surface's.
        LampGridCorner corners_[kCorners];
        int cornerCount_ = 0;
    };
    /// How much nearer the eye (of 4096) the lamp's light is drawn over its
    /// wall, solid, by the ordinary depth test: as much as the depth changes
    /// across one pixel there, the wall seen at `cosine` (4096ths: square on
    /// is 4096), and 8/4096 of the distance more, for the rounding. So its
    /// wall is under it whichever the hardware draws first, and what stands
    /// in front of the wall farther than that is not (tools/hwtest/lamppatch,
    /// P5 "s1px": the wall whole, a panel 4 units in front untouched down
    /// to 20 degrees, on a DSi as in melonDS). The "same depth" test cannot
    /// do this: by W it passes 8 units either side of the wall (P4).
    inline int lampPull(int cosine)
    {
        const int c = cosine < 82 ? 82 : (cosine > 4096 ? 4096 : cosine);
        const int sine = static_cast<int>(isqrt64(static_cast<std::uint64_t>(4096 * 4096 - c * c)));
        const int tangent = sine * 4096 / c;
        const int pull = 8 + tangent / 128;
        return pull > 2048 ? 2048 : pull;
    }
    /// What a brush's light is pulled more than the world's (4096ths of the
    /// distance, one rounding's worth): where a door lies on a wall's
    /// plane the door's light is drawn, as the game draws the door over the
    /// wall, and the two lights do not fight by the hardware's own order.
    inline constexpr int kLampBrushPull = 8;
    /// Below this cosine (4096ths: under 1/8, within about 7 degrees of
    /// edge-on) a wall seen there gets no light from the lamp.
    inline constexpr int kLampEdgeOn = 512;
    /// ... and for a wall the light was on the pass before (about 5
    /// degrees): it goes dark a little nearer edge-on than it comes on, so
    /// one seen at the edge does not go on and off as the eye sways.
    inline constexpr int kLampEdgeOnKept = 384;
    /// Whether a wall is seen nearly edge-on even at its squarest: the eye
    /// `front` off its plane and its nearest point `along` the plane from
    /// the eye's foot (Q12 units, front > 0), against `most` (kLampEdgeOn,
    /// or kLampEdgeOnKept). Its light would cover next to nothing, and the
    /// pull it would need (lampPull) is long enough to lay that light over
    /// what stands in front of it -- a barrel's side over the barrel's top.
    inline bool lampEdgeOn(std::int64_t front, std::int64_t along, int most = kLampEdgeOn)
    {
        if (along <= 0)
            return false;
        // (In sixteenths of a unit: the squares and the 4096 squared still
        // fit 63 bits for the size of any map.)
        const std::int64_t f = front >> 8, a = along >> 8;
        return f * f * (4096 * 4096) < static_cast<std::int64_t>(most * most) * (f * f + a * a);
    }
} // namespace hldata
