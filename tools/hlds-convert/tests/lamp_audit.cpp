// lamp_audit: where the lamp's light (shared/HlLampGrid.hpp) can crack or
// fight, on a map as the converter cooks it. Not a suite: a tool that counts,
// to say which of the light's faults a map has and where.
//
// The lamp lights each surface on its own, on its texture's grid. Two lit
// surfaces that share a side on one plane each cut their light along that
// side, at the crossings of their own grid. Where the two sets of points
// differ, one surface's light has a corner in the middle of the other's side:
// the hardware, which puts each corner on a whole pixel, can leave a line of
// the unlit wall between them (a T-junction). For every such side, both
// surfaces' light is built here as the console builds it -- a light 16 units
// over the side's middle, the grid 16 and 32 texels -- and the points each
// puts on the side (rounded to the quarter units they are sent in) are held
// against the other's, where both have light. Counted apart:
//
//   same     the two surfaces wear the same texture
//   other    different textures (so most likely different grids)
//   brush    a brush entity's surface against the world's or another's
//
// Then what can fight: a lit surface with another lying on it, parallel and
// facing the same way, overlapping it --
//
//   overlap  less than a unit apart: the two lights meet at one depth
//   cover    1 to 16 units apart: the lower one's light, pulled toward the
//            eye, may land on the upper one's edges
//
// With --cost: what the light costs to build instead -- lights where a view
// would meet the map's walls, and each surface near built as the console
// builds it: time on this machine, and what is sent.
//
// usage: lamp_audit <game folder> <map>... [--list N] [--cost [every]]

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <vector>

#include "HlLampGrid.hpp"
#include "HlLevel.hpp"
#include "hlds/BspFile.hpp"
#include "hlds/Cooker.hpp"
#include "hlds/LevelWriter.hpp"

using namespace hlds;
using namespace hldata;

namespace
{
    struct Vec
    {
        double x = 0, y = 0, z = 0;
    };
    Vec operator-(const Vec &a, const Vec &b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
    Vec operator+(const Vec &a, const Vec &b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
    Vec operator*(const Vec &a, double k) { return {a.x * k, a.y * k, a.z * k}; }
    double dot(const Vec &a, const Vec &b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
    Vec cross(const Vec &a, const Vec &b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
    double length(const Vec &a) { return std::sqrt(dot(a, a)); }

    /// One surface the lamp lights, in the world's space.
    struct Lit
    {
        int surface = 0;
        int brush = -1;         ///< into the level's brushes; -1: the world's
        Vec normal;             ///< facing the eye
        double dist = 0;        ///< dot(normal, point) on it
        Vec origin;             ///< what is added to its stream's points (a brush's)
        std::vector<std::vector<Vec>> polygons;
        double area = 0;
        Vec lo, hi;             ///< its box
        bool cutout = false;    ///< a brush with holes: not lit today
        /// Its texture's place in the game's texels: s = dot(sWay, p) + s0
        /// (the first polygon's frame; the others' differ by whole repeats).
        Vec sWay, tWay;
        double s0 = 0, t0 = 0;
        LampPlane plane{}; ///< as the level has it (its own space)
    };

    /// Solve the 3x3 system m x = r (Cramer's rule); false if singular.
    bool solve3(const Vec m[3], const double r[3], Vec &x)
    {
        const double det = dot(m[0], cross(m[1], m[2]));
        if (std::fabs(det) < 1e-9)
            return false;
        // x = (r0 (m1 x m2) + r1 (m2 x m0) + r2 (m0 x m1)) / det
        x = (cross(m[1], m[2]) * r[0] + cross(m[2], m[0]) * r[1] + cross(m[0], m[1]) * r[2]) * (1 / det);
        return true;
    }

    /// What the builder sent, its points as the console sends them: quarter
    /// units, in the surface's own space.
    struct Collect
    {
        std::vector<std::array<std::int32_t, 3>> points;
        void add(const LampVertex &v)
        {
            points.push_back({(v.pos[0] + 512) >> 10, (v.pos[1] + 512) >> 10, (v.pos[2] + 512) >> 10});
        }
        bool strip(const LampVertex *const *v, int n, std::int32_t, std::int32_t)
        {
            for (int i = 0; i < n; ++i)
                add(*v[i]);
            return true;
        }
        bool polygon(const LampVertex *const *v, int n, std::int32_t, std::int32_t)
        {
            for (int i = 0; i < n; ++i)
                add(*v[i]);
            return true;
        }
    };

    struct Tally
    {
        int sides = 0;       ///< shared sides where both have light
        int sidesBad = 0;    ///< of those, with a point one has and the other has not
        int points = 0;      ///< such points
        int near = 0;        ///< of them, a quarter unit from one of the other's
    };

    struct Spot
    {
        double weight;
        std::string text;
    };

    int g_list = 12;
    int g_cost = 0; ///< --cost: every how many of the world's polygons a light is put
    int g_debugA = -1, g_debugB = -1; ///< --debug A B: the points of that pair's sides

    std::string textureName(const CookedLevel &level, int texture)
    {
        if (texture == kNoTexture || texture >= static_cast<int>(level.textures.size()))
            return "-";
        return std::string(level.textures[texture].name, strnlen(level.textures[texture].name, sizeof level.textures[texture].name));
    }

    bool insidePolygon(const std::vector<Vec> &poly, const Vec &normal, const Vec &p)
    {
        // (Convex; its corners in order round it, either way.)
        int sign = 0;
        for (std::size_t i = 0; i < poly.size(); ++i)
        {
            const Vec &a = poly[i], &b = poly[(i + 1) % poly.size()];
            const double s = dot(cross(b - a, p - a), normal);
            if (std::fabs(s) < 1e-6)
                continue;
            const int now = s > 0 ? 1 : -1;
            if (sign == 0)
                sign = now;
            else if (now != sign)
                return false;
        }
        return true;
    }

    /// What the builder sent, counted as the console counts it.
    struct Count
    {
        long polygons = 0, vertices = 0;
        bool strip(const LampVertex *const *, int n, std::int32_t, std::int32_t)
        {
            polygons += n / 2 - 1;
            vertices += n;
            return true;
        }
        bool polygon(const LampVertex *const *, int n, std::int32_t, std::int32_t)
        {
            ++polygons;
            vertices += n;
            return true;
        }
    };

    /// --cost: a light on every g_cost-th of the world's lit polygons (its
    /// middle, as a view meets a wall), the eye 96 units off it and 64 aside;
    /// each lit surface near built (the nearest the console takes, all of
    /// them here).
    void costMap(const CookedLevel &level, const std::vector<Lit> &lit, const char *map)
    {
        static LampGrid grid;
        long spots = 0, surfaces = 0;
        LampGridCounts made;
        Count sent;
        double seconds = 0, worst = 0;
        Vec worstAt;
        int worstSurface = -1;
        int polygonIndex = 0;
        for (const Lit &L : lit)
        {
            if (L.brush >= 0 || L.cutout)
                continue;
            for (const auto &poly : L.polygons)
            {
                if (polygonIndex++ % g_cost != 0)
                    continue;
                Vec middle;
                for (const Vec &v : poly)
                    middle = middle + v;
                middle = middle * (1.0 / static_cast<double>(poly.size()));
                // (Aside: along whichever world axis is most in the plane.)
                Vec aside = std::fabs(L.normal.z) > 0.7 ? Vec{1, 0, 0} : Vec{0, 0, 1};
                aside = aside - L.normal * dot(aside, L.normal);
                aside = aside * (1 / length(aside));
                const Vec eye = middle + L.normal * 96 + aside * 64;
                ++spots;
                const auto start = std::chrono::steady_clock::now();
                // (LAMP_REPEAT: each light built that many times, for a profiler.)
                static const int repeat = std::getenv("LAMP_REPEAT") != nullptr ? std::atoi(std::getenv("LAMP_REPEAT")) : 1;
                for (int r = 0; r < repeat; ++r)
                for (const Lit &O : lit)
                {
                    if (O.cutout)
                        continue;
                    const Surface &s = level.surfaces[O.surface];
                    const Vec centre = Vec{double(s.center[0]), double(s.center[1]), double(s.center[2])} + O.origin;
                    if (length(centre - middle) >= s.radius + kLampPatchRadius)
                        continue;
                    if (dot(O.normal, eye) - O.dist <= 0)
                        continue;
                    const double off = dot(O.normal, middle) - O.dist;
                    if (std::fabs(off) >= kLampPatchRadius)
                        continue;
                    const TextureRef &ref = level.textures[s.texture];
                    const LampGridTexture tex{ref.width, ref.height, ref.sourceWidth, ref.sourceHeight};
                    const Vec local = middle - O.origin;
                    const LampLight light{{static_cast<fx>(std::lround(local.x * 4096)), static_cast<fx>(std::lround(local.y * 4096)),
                                           static_cast<fx>(std::lround(local.z * 4096))},
                                          256};
                    const fx normal[3] = {static_cast<fx>(std::lround(O.normal.x * 4096)), static_cast<fx>(std::lround(O.normal.y * 4096)),
                                          static_cast<fx>(std::lround(O.normal.z * 4096))};
                    ++surfaces;
                    grid.build(level.gxStream.data() + s.gxOfs, s.gxWords, normal, O.plane, light, tex, 16, sent, &made);
                }
                const double took = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
                seconds += took;
                if (took > worst)
                {
                    worst = took;
                    worstAt = middle;
                    worstSurface = L.surface;
                }
            }
        }
        if (spots == 0)
            return;
        const double n = static_cast<double>(spots);
        std::printf("%s: %ld lights; a light: %.1f surfaces, %.0f polygons read, %.0f lit, %.0f squares whole, %.0f pieces, "
                    "%.0f sent (%.0f vertices), %d cut short; %.1f us (worst %.0f)\n",
                    map, spots, surfaces / n, made.polygons / n, made.lit / n, made.cells / n, made.pieces / n, sent.polygons / n,
                    sent.vertices / n, made.clamped, seconds * 1e6 / n, worst * 1e6);
        std::printf("  the worst: on s%d at %.0f %.0f %.0f\n", worstSurface, worstAt.x, worstAt.y, worstAt.z);
    }

    /// The cooked mesh's own T-junctions: a lit polygon's corner in the
    /// middle of another's side, on one plane (the same surface's or
    /// another's). A light cut on a grid that shares the plane's lines
    /// needs nothing more where there are none.
    void tJunctions(const std::vector<Lit> &lit, const char *map)
    {
        struct Q
        {
            long long x, y, z;
        };
        struct Poly
        {
            int lit;
            std::vector<Q> c;
        };
        std::map<std::array<long long, 4>, std::vector<Poly>> planes;
        for (std::size_t k = 0; k < lit.size(); ++k)
        {
            const Lit &l = lit[k];
            if (l.cutout)
                continue;
            const std::array<long long, 4> key = {std::llround(l.normal.x * 1000), std::llround(l.normal.y * 1000),
                                                  std::llround(l.normal.z * 1000), std::llround(l.dist * 4)};
            for (const auto &poly : l.polygons)
            {
                Poly p{static_cast<int>(k), {}};
                for (const Vec &v : poly)
                    p.c.push_back({std::llround(v.x * 4), std::llround(v.y * 4), std::llround(v.z * 4)});
                planes[key].push_back(std::move(p));
            }
        }
        long same = 0, other = 0;
        for (const auto &entry : planes)
        {
            const auto &ps = entry.second;
            for (std::size_t a = 0; a < ps.size(); ++a)
            {
                for (std::size_t b = 0; b < ps.size(); ++b)
                {
                    if (a == b)
                        continue;
                    const auto &P = ps[a].c;
                    for (const Q &q : ps[b].c)
                    {
                        for (std::size_t i = 0; i < P.size(); ++i)
                        {
                            const Q &x = P[i], &y = P[(i + 1) % P.size()];
                            const long long dx = y.x - x.x, dy = y.y - x.y, dz = y.z - x.z;
                            const long long ex = q.x - x.x, ey = q.y - x.y, ez = q.z - x.z;
                            // In line (within the quarter units' rounding) and strictly between.
                            const long long cx = dy * ez - dz * ey, cy = dz * ex - dx * ez, cz = dx * ey - dy * ex;
                            const long long len2 = dx * dx + dy * dy + dz * dz;
                            if ((cx * cx + cy * cy + cz * cz) * 4 > len2)
                                continue; // farther than half a quarter from the line
                            const long long t = dx * ex + dy * ey + dz * ez;
                            if (t <= 0 || t >= len2)
                                continue;
                            if ((q.x == x.x && q.y == x.y && q.z == x.z) || (q.x == y.x && q.y == y.y && q.z == y.z))
                                continue;
                            (ps[a].lit == ps[b].lit ? same : other)++;
                        }
                    }
                }
            }
        }
        std::printf("%s: corners in the middle of another lit polygon's side on its plane: %ld in one surface, %ld between surfaces\n",
                    map, same, other);
    }

    void auditMap(const std::string &dir, const char *map)
    {
        BspFile bsp;
        std::string error;
        if (!bsp.load(dir + "/maps/" + map + ".bsp", error))
        {
            std::printf("%s: %s\n", map, error.c_str());
            return;
        }
        CookOptions options;
        CookedLevel level;
        CookReport report;
        if (!cookLevel(bsp, options, {}, level, report, error))
        {
            std::printf("%s: cook failed: %s\n", map, error.c_str());
            return;
        }

        // The surfaces the lamp lights (WorldDraw::lampPass): the world's,
        // and the solid brushes'; not scrolling, sky or liquid textures.
        // A brush with holes is kept apart (Cutout: not lit today).
        std::vector<Lit> lit;
        auto add = [&](int index, int brush, const Vec &origin, bool cutout)
        {
            const Surface &s = level.surfaces[index];
            if (s.texture == kNoTexture || (level.textures[s.texture].flags & (kTextureScroll | kTextureSky | kTextureLiquid)))
                return;
            const Plane &plane = level.planes[s.planeRef & kSurfacePlaneMask];
            const double sign = (s.planeRef & kSurfacePlaneBack) ? -1.0 : 1.0;
            Lit l;
            l.surface = index;
            l.brush = brush;
            l.cutout = cutout;
            l.origin = origin;
            l.normal = {sign * plane.normal[0] / 1073741824.0, sign * plane.normal[1] / 1073741824.0,
                        sign * plane.normal[2] / 1073741824.0};
            l.dist = sign * plane.dist / 4096.0 + dot(l.normal, origin);
            l.plane = LampPlane{{plane.normal[0], plane.normal[1], plane.normal[2]}, plane.dist};
            LampPolygonReader reader(level.gxStream.data() + s.gxOfs, s.gxWords);
            LampGridCorner c[4];
            bool mapped = false;
            const TextureRef &ref = level.textures[s.texture];
            const double perS = (ref.sourceWidth != 0 ? static_cast<double>(ref.sourceWidth) / ref.width : 1.0) / 16;
            const double perT = (ref.sourceHeight != 0 ? static_cast<double>(ref.sourceHeight) / ref.height : 1.0) / 16;
            l.lo = {1e9, 1e9, 1e9};
            l.hi = {-1e9, -1e9, -1e9};
            while (const int n = reader.next(c))
            {
                std::vector<Vec> poly;
                for (int i = 0; i < n; ++i)
                {
                    const Vec p = Vec{c[i].pos[0] / 4096.0, c[i].pos[1] / 4096.0, c[i].pos[2] / 4096.0} + origin;
                    poly.push_back(p);
                    l.lo = {std::min(l.lo.x, p.x), std::min(l.lo.y, p.y), std::min(l.lo.z, p.z)};
                    l.hi = {std::max(l.hi.x, p.x), std::max(l.hi.y, p.y), std::max(l.hi.z, p.z)};
                }
                if (!mapped)
                {
                    const Vec rows[3] = {poly[1] - poly[0], poly[2] - poly[0], l.normal};
                    const double rs[3] = {(c[1].s - c[0].s) * perS, (c[2].s - c[0].s) * perS, 0};
                    const double rt[3] = {(c[1].t - c[0].t) * perT, (c[2].t - c[0].t) * perT, 0};
                    if (solve3(rows, rs, l.sWay) && solve3(rows, rt, l.tWay))
                    {
                        l.s0 = c[0].s * perS - dot(l.sWay, poly[0]);
                        l.t0 = c[0].t * perT - dot(l.tWay, poly[0]);
                        mapped = true;
                    }
                }
                for (int i = 1; i + 1 < n; ++i)
                    l.area += length(cross(poly[i] - poly[0], poly[i + 1] - poly[0])) / 2;
                l.polygons.push_back(std::move(poly));
            }
            if (!l.polygons.empty())
                lit.push_back(std::move(l));
        };
        const Model &world = level.models[0];
        for (int i = world.firstSurface; i < world.firstSurface + world.surfaceCount; ++i)
            add(i, -1, {}, false);
        int cutoutBrushes = 0;
        for (std::size_t b = 0; b < level.brushes.size(); ++b)
        {
            const Brush &brush = level.brushes[b];
            const auto rc = static_cast<RenderClass>(brush.renderClass);
            if (rc != RenderClass::Opaque && rc != RenderClass::Cutout)
                continue;
            if (brush.flags & kBrushStartsOff)
                continue;
            cutoutBrushes += rc == RenderClass::Cutout;
            const Vec origin{brush.origin[0] / 4096.0, brush.origin[1] / 4096.0, brush.origin[2] / 4096.0};
            const Model &model = level.models[brush.model];
            for (int i = model.firstSurface; i < model.firstSurface + model.surfaceCount; ++i)
                add(i, static_cast<int>(b), origin, rc == RenderClass::Cutout);
        }

        if (g_cost > 0)
        {
            costMap(level, lit, map);
            tJunctions(lit, map);
            return;
        }

        // ---- shared sides --------------------------------------------------
        // Sides by the line they lie on: its way (both ends' order made one)
        // and where it crosses the plane through the origin square to it.
        struct Side
        {
            int lit;
            Vec a, b;
        };
        std::map<std::array<long long, 7>, std::vector<Side>> lines;
        for (std::size_t k = 0; k < lit.size(); ++k)
        {
            const Lit &l = lit[k];
            if (l.cutout)
                continue;
            for (const auto &poly : l.polygons)
            {
                for (std::size_t i = 0; i < poly.size(); ++i)
                {
                    Vec a = poly[i], b = poly[(i + 1) % poly.size()];
                    Vec d = b - a;
                    const double len = length(d);
                    if (len < 0.5)
                        continue;
                    d = d * (1 / len);
                    if (d.x < -1e-9 || (std::fabs(d.x) < 1e-9 && (d.y < -1e-9 || (std::fabs(d.y) < 1e-9 && d.z < 0))))
                        d = d * -1;
                    const Vec foot = a - d * dot(a, d);
                    // (The plane too: two walls at a corner share the line.)
                    const std::array<long long, 7> key = {std::llround(d.x * 200), std::llround(d.y * 200), std::llround(d.z * 200),
                                                          std::llround(foot.x * 2), std::llround(foot.y * 2), std::llround(foot.z * 2),
                                                          std::llround(l.dist * 2) * 64 + std::llround(l.normal.x * 4) * 16 +
                                                              std::llround(l.normal.y * 4) * 4 + std::llround(l.normal.z * 4)};
                    lines[key].push_back({static_cast<int>(k), a, b});
                }
            }
        }

        static LampGrid grid;
        Tally tally[3]; // grids in line, grids apart, a brush's
        // Whether two surfaces' grids of `step` game texels have the same
        // lines at `at`: the same ways, and places a whole step apart.
        auto inLine = [](const Lit &a, const Lit &b, const Vec &at, int step)
        {
            if (length(a.sWay - b.sWay) > 1e-4 || length(a.tWay - b.tWay) > 1e-4)
                return false;
            auto whole = [step](double x) {
                const double r = std::fmod(std::fabs(x), static_cast<double>(step));
                return r < 0.01 || r > step - 0.01;
            };
            return whole(dot(a.sWay, at) + a.s0 - dot(b.sWay, at) - b.s0) &&
                   whole(dot(a.tWay, at) + a.t0 - dot(b.tWay, at) - b.t0);
        };
        std::vector<Spot> spots;
        for (const auto &entry : lines)
        {
            const std::vector<Side> &sides = entry.second;
            for (std::size_t i = 0; i < sides.size(); ++i)
            {
                for (std::size_t j = i + 1; j < sides.size(); ++j)
                {
                    const Side &p = sides[i], &q = sides[j];
                    if (p.lit == q.lit)
                        continue;
                    const Lit &A = lit[static_cast<std::size_t>(p.lit)], &B = lit[static_cast<std::size_t>(q.lit)];
                    // Facing the same way on the same plane (the other face of
                    // a thin wall is not a neighbour).
                    if (dot(A.normal, B.normal) < 0.999 || std::fabs(A.dist - B.dist) > 0.3)
                        continue;
                    Vec d = p.b - p.a;
                    const double len = length(d);
                    d = d * (1 / len);
                    double a0 = 0, a1 = len;
                    double b0 = dot(q.a - p.a, d), b1 = dot(q.b - p.a, d);
                    if (b0 > b1)
                        std::swap(b0, b1);
                    const double lo = std::max(a0, b0), hi = std::min(a1, b1);
                    if (hi - lo < 1)
                        continue;
                    // Lights along it, 64 units apart, 16 over the plane.
                    for (double at = lo + std::fmod(hi - lo, 64.0) / 2; at <= hi; at += 64)
                    {
                        const Vec point = p.a + d * at + A.normal * 16;
                        for (int step : {16, 32})
                        {
                            const int kind = (A.brush >= 0 || B.brush >= 0) ? 2 : inLine(A, B, point, step) ? 0 : 1;
                            Collect got[2];
                            const Lit *two[2] = {&A, &B};
                            for (int w = 0; w < 2; ++w)
                            {
                                const Lit &L = *two[w];
                                const Surface &s = level.surfaces[L.surface];
                                const TextureRef &ref = level.textures[s.texture];
                                const LampGridTexture tex{ref.width, ref.height, ref.sourceWidth, ref.sourceHeight};
                                const Vec local = point - L.origin;
                                const LampLight light{{static_cast<fx>(std::lround(local.x * 4096)),
                                                       static_cast<fx>(std::lround(local.y * 4096)),
                                                       static_cast<fx>(std::lround(local.z * 4096))},
                                                      256};
                                const fx normal[3] = {static_cast<fx>(std::lround(L.normal.x * 4096)),
                                                      static_cast<fx>(std::lround(L.normal.y * 4096)),
                                                      static_cast<fx>(std::lround(L.normal.z * 4096))};
                                grid.build(level.gxStream.data() + s.gxOfs, s.gxWords, normal, L.plane, light, tex, step, got[w]);
                            }
                            // Each one's points on the shared stretch, along it
                            // (quarter units, in the world's space).
                            std::vector<std::array<std::int32_t, 3>> on[2];
                            double first[2] = {1e9, 1e9}, last[2] = {-1e9, -1e9};
                            for (int w = 0; w < 2; ++w)
                            {
                                const Vec o = two[w]->origin;
                                for (const auto &pt : got[w].points)
                                {
                                    const Vec v = Vec{pt[0] / 4.0, pt[1] / 4.0, pt[2] / 4.0} + o;
                                    const Vec off = v - p.a;
                                    const double along = dot(off, d);
                                    const double away = length(off - d * along);
                                    if (away > 0.3 || along < lo - 0.1 || along > hi + 0.1)
                                        continue;
                                    on[w].push_back({static_cast<std::int32_t>(std::lround(v.x * 4)), static_cast<std::int32_t>(std::lround(v.y * 4)),
                                                     static_cast<std::int32_t>(std::lround(v.z * 4))});
                                    first[w] = std::min(first[w], along);
                                    last[w] = std::max(last[w], along);
                                }
                            }
                            const double from = std::max(first[0], first[1]), to = std::min(last[0], last[1]);
                            if (on[0].empty() || on[1].empty() || to - from < 1)
                                continue;
                            Tally &t = tally[kind];
                            ++t.sides;
                            int bad = 0, nearMiss = 0;
                            for (int w = 0; w < 2; ++w)
                            {
                                for (const auto &v : on[w])
                                {
                                    const Vec pos{v[0] / 4.0, v[1] / 4.0, v[2] / 4.0};
                                    const double along = dot(pos - p.a, d);
                                    if (along <= from + 0.3 || along >= to - 0.3)
                                        continue;
                                    bool found = false, close = false;
                                    for (const auto &u : on[1 - w])
                                    {
                                        if (u == v)
                                            found = true;
                                        else if (std::abs(u[0] - v[0]) <= 1 && std::abs(u[1] - v[1]) <= 1 && std::abs(u[2] - v[2]) <= 1)
                                            close = true;
                                    }
                                    if (!found)
                                    {
                                        ++bad;
                                        nearMiss += close;
                                    }
                                }
                            }
                            if (bad > 0 && g_debugA == A.surface && g_debugB == B.surface)
                            {
                                std::printf("debug s%d s%d grid %d, line from %.2f %.2f %.2f way %.3f %.3f %.3f, common %.2f..%.2f\n",
                                            A.surface, B.surface, step, p.a.x, p.a.y, p.a.z, d.x, d.y, d.z, from, to);
                                for (int w = 0; w < 2; ++w)
                                {
                                    std::vector<double> alongs;
                                    for (const auto &v : on[w])
                                        alongs.push_back(dot(Vec{v[0] / 4.0, v[1] / 4.0, v[2] / 4.0} - p.a, d));
                                    std::sort(alongs.begin(), alongs.end());
                                    std::printf("  %c:", w == 0 ? 'A' : 'B');
                                    for (double a : alongs)
                                        std::printf(" %.2f", a);
                                    std::printf("\n");
                                }
                                for (int w = 0; w < 2; ++w)
                                {
                                    const Lit &L = *two[w];
                                    std::printf("  %c polygons:\n", w == 0 ? 'A' : 'B');
                                    for (const auto &poly : L.polygons)
                                    {
                                        std::printf("   ");
                                        for (const Vec &v : poly)
                                            std::printf(" (%.2f %.2f %.2f)", v.x, v.y, v.z);
                                        std::printf("\n");
                                    }
                                }
                            }
                            if (bad > 0)
                            {
                                ++t.sidesBad;
                                t.points += bad;
                                t.near += nearMiss;
                                char text[320];
                                const Vec mid = p.a + d * ((from + to) / 2);
                                std::snprintf(text, sizeof text,
                                              "%-6s grid %2d  s%-5d %-14s %s  s%-5d %-14s %s  at %.0f %.0f %.0f  %d points (%d a quarter off)",
                                              kind == 0 ? "inline" : kind == 1 ? "apart" : "brush", step, A.surface,
                                              textureName(level, level.surfaces[A.surface].texture).c_str(),
                                              A.brush >= 0 ? ("*" + std::to_string(level.brushes[A.brush].model)).c_str() : "world",
                                              B.surface, textureName(level, level.surfaces[B.surface].texture).c_str(),
                                              B.brush >= 0 ? ("*" + std::to_string(level.brushes[B.brush].model)).c_str() : "world",
                                              mid.x, mid.y, mid.z, bad, nearMiss);
                                spots.push_back({static_cast<double>(bad), text});
                            }
                        }
                    }
                }
            }
        }

        // ---- what lies on a lit surface -------------------------------------
        struct Lie
        {
            int under, over;
            double gap, area;
        };
        std::vector<Lie> lies;
        for (std::size_t u = 0; u < lit.size(); ++u)
        {
            const Lit &U = lit[u];
            if (U.cutout)
                continue;
            for (std::size_t o = 0; o < lit.size(); ++o)
            {
                if (o == u)
                    continue;
                const Lit &O = lit[o];
                if (dot(U.normal, O.normal) < 0.999)
                    continue;
                const double gap = O.dist - U.dist;
                if (gap < -0.3 || gap > 16)
                    continue;
                if (std::fabs(gap) <= 0.3 && O.brush < 0 && U.brush < 0)
                    continue; // (the world's faces on one plane: tiled, not stacked)
                if (O.lo.x > U.hi.x + 1 || O.hi.x < U.lo.x - 1 || O.lo.y > U.hi.y + 1 || O.hi.y < U.lo.y - 1 ||
                    O.lo.z > U.hi.z + 1 || O.hi.z < U.lo.z - 1)
                    continue;
                // Overlapping: some of O's polygons' middles (and points a
                // little in from its corners), brought down onto U's plane,
                // inside one of U's.
                int inside = 0, tried = 0;
                for (const auto &poly : O.polygons)
                {
                    Vec middle;
                    for (const Vec &v : poly)
                        middle = middle + v;
                    middle = middle * (1.0 / static_cast<double>(poly.size()));
                    std::vector<Vec> probes = {middle};
                    for (const Vec &v : poly)
                        probes.push_back(v + (middle - v) * 0.1);
                    for (const Vec &pr : probes)
                    {
                        const Vec down = pr - U.normal * gap;
                        ++tried;
                        for (const auto &upoly : U.polygons)
                        {
                            if (insidePolygon(upoly, U.normal, down))
                            {
                                ++inside;
                                break;
                            }
                        }
                    }
                }
                if (inside > 0)
                    lies.push_back({static_cast<int>(u), static_cast<int>(o), gap, O.area * inside / tried});
            }
        }

        int overlaps = 0, covers = 0;
        for (const Lie &l : lies)
            (std::fabs(l.gap) < 1 ? overlaps : covers)++;
        std::printf("%s: %zu lit surfaces (%d brushes with holes, not lit today)\n", map, lit.size(), cutoutBrushes);
        const char *names[3] = {"grids in line", "grids apart", "a brush's"};
        for (int k = 0; k < 3; ++k)
            std::printf("  shared sides, %-13s: %5d lit both sides, %4d with points apart (%d points, %d a quarter off)\n",
                        names[k], tally[k].sides, tally[k].sidesBad, tally[k].points, tally[k].near);
        std::printf("  lying on a lit surface: %d overlapping (under a unit), %d covering (1..16 units)\n", overlaps, covers);

        std::sort(spots.begin(), spots.end(), [](const Spot &a, const Spot &b) { return a.weight > b.weight; });
        for (std::size_t i = 0; i < spots.size() && static_cast<int>(i) < g_list; ++i)
            std::printf("    %s\n", spots[i].text.c_str());
        std::sort(lies.begin(), lies.end(), [](const Lie &a, const Lie &b) { return a.area > b.area; });
        for (std::size_t i = 0; i < lies.size() && static_cast<int>(i) < g_list; ++i)
        {
            const Lit &U = lit[static_cast<std::size_t>(lies[i].under)], &O = lit[static_cast<std::size_t>(lies[i].over)];
            const Vec mid = (O.lo + O.hi) * 0.5;
            std::printf("    %-7s gap %5.2f  s%-5d %-14s %-6s under s%-5d %-14s %-6s%s  area %.0f  at %.0f %.0f %.0f\n",
                        std::fabs(lies[i].gap) < 1 ? "overlap" : "cover", lies[i].gap, U.surface,
                        textureName(level, level.surfaces[U.surface].texture).c_str(),
                        U.brush >= 0 ? ("*" + std::to_string(level.brushes[U.brush].model)).c_str() : "world", O.surface,
                        textureName(level, level.surfaces[O.surface].texture).c_str(),
                        O.brush >= 0 ? ("*" + std::to_string(level.brushes[O.brush].model)).c_str() : "world",
                        O.cutout ? " (holes)" : "", lies[i].area, mid.x, mid.y, mid.z);
        }
    }
} // namespace

int main(int argc, char **argv)
{
    if (argc < 3)
    {
        std::fprintf(stderr, "usage: lamp_audit <game folder> <map>... [--list N] [--cost [every]]\n");
        return 2;
    }
    std::vector<const char *> maps;
    for (int i = 2; i < argc; ++i)
    {
        if (std::strcmp(argv[i], "--list") == 0 && i + 1 < argc)
            g_list = std::atoi(argv[++i]);
        else if (std::strcmp(argv[i], "--cost") == 0)
            g_cost = i + 1 < argc && std::atoi(argv[i + 1]) > 0 ? std::atoi(argv[++i]) : 7;
        else if (std::strcmp(argv[i], "--debug") == 0 && i + 2 < argc)
        {
            g_debugA = std::atoi(argv[++i]);
            g_debugB = std::atoi(argv[++i]);
        }
        else
            maps.push_back(argv[i]);
    }
    for (const char *map : maps)
        auditMap(argv[1], map);
    return 0;
}
