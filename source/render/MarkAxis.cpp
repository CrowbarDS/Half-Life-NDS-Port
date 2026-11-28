// Which way a mark lies on its wall: as the engine lays a decal, along the
// wall's own texture (R_DecalComputeBasis: its picture's right the texture's
// s, its down the texture's t). The level keeps no texture axes, but each
// surface's stream keeps its corners' texture coordinates: the way s grows
// across the surface is found from those, once, when the mark's shape is
// made (EffectDraw's shapeMake). Thumb: a mark's shape is made once.

#include "global_header.hpp"
#include "render/EffectDraw.hpp"

#include "HlFixed.hpp"
#include "HlLampGrid.hpp"
#include "HlPlaneMath.hpp"
#include "data/LevelFile.hpp"

namespace hlrt
{
    using namespace hldata;

    namespace
    {
        /// The way `of` grows across the triangle `c` (corners' positions
        /// Q12), unnormalised, in `g` (a few bits short of overflowing):
        /// the gradient of a value given at three corners of a plane.
        bool gradient(const LampGridCorner *c, bool ofS, std::int64_t *g)
        {
            std::int64_t e1[3], e2[3];
            for (int k = 0; k < 3; ++k)
            {
                // (Sixty-fourths of a unit: a world's width in 20 bits.)
                e1[k] = (c[1].pos[k] - c[0].pos[k]) >> 6;
                e2[k] = (c[2].pos[k] - c[0].pos[k]) >> 6;
            }
            const std::int64_t e11 = e1[0] * e1[0] + e1[1] * e1[1] + e1[2] * e1[2];
            const std::int64_t e12 = e1[0] * e2[0] + e1[1] * e2[1] + e1[2] * e2[2];
            const std::int64_t e22 = e2[0] * e2[0] + e2[1] * e2[1] + e2[2] * e2[2];
            const std::int64_t d1 = ofS ? c[1].s - c[0].s : c[1].t - c[0].t;
            const std::int64_t d2 = ofS ? c[2].s - c[0].s : c[2].t - c[0].t;
            std::int64_t a = d1 * e22 - d2 * e12;
            std::int64_t b = d2 * e11 - d1 * e12;
            while (a > (1 << 20) || a < -(1 << 20) || b > (1 << 20) || b < -(1 << 20))
            {
                a >>= 1;
                b >>= 1;
            }
            if (a == 0 && b == 0)
                return false;
            std::int64_t most = 0;
            for (int k = 0; k < 3; ++k)
            {
                g[k] = a * e1[k] + b * e2[k];
                const std::int64_t m = g[k] < 0 ? -g[k] : g[k];
                most = m > most ? m : most;
            }
            while (most > (1 << 24))
            {
                most >>= 1;
                for (int k = 0; k < 3; ++k)
                    g[k] >>= 1;
            }
            return most != 0;
        }

        /// The first triangle of surface `index` whose texture runs across
        /// it: the way s grows (Q12, unit) in `u`, and whether its t runs
        /// the other way round from the picture's down (n x u).
        bool surfaceAxis(std::uint32_t index, const fx *n, fx *u, bool &mirror)
        {
            const Surface &surface = level.view.surfaces[index];
            LampPolygonReader reader(level.gxAt(surface), surface.gxWords);
            LampGridCorner corners[4];
            for (int got = reader.next(corners); got != 0; got = reader.next(corners))
            {
                std::int64_t gs[3], gt[3];
                if (!gradient(corners, true, gs) || !gradient(corners, false, gt))
                    continue;
                const std::uint64_t square =
                    static_cast<std::uint64_t>(gs[0] * gs[0] + gs[1] * gs[1] + gs[2] * gs[2]);
                const std::int64_t length = isqrt64(square);
                if (length == 0)
                    continue;
                for (int k = 0; k < 3; ++k)
                    u[k] = static_cast<fx>((gs[k] << 12) / length);
                // (The picture's down is -v, v = n x u: its rows the other
                // way when t grows along v.)
                const std::int64_t v[3] = {(n[1] * u[2] - n[2] * u[1]) >> 12, (n[2] * u[0] - n[0] * u[2]) >> 12,
                                           (n[0] * u[1] - n[1] * u[0]) >> 12};
                mirror = v[0] * gt[0] + v[1] * gt[1] + v[2] * gt[2] > 0;
                return true;
            }
            return false;
        }

        /// Whether surface `index` is the wall a mark facing `n` lies on:
        /// it faces the same way (to within 8 degrees), and -- given `at`,
        /// in the world -- its plane is within two units of it.
        bool surfaceUnder(std::uint32_t index, const fx *n, const fx *at)
        {
            const Surface &surface = level.view.surfaces[index];
            const std::uint32_t p = surface.planeRef & kSurfacePlaneMask;
            const Plane &plane = level.view.planes[p];
            const int sign = (surface.planeRef & kSurfacePlaneBack) ? -1 : 1;
            const std::int64_t facing = sign * ((static_cast<std::int64_t>(plane.normal[0] >> 18) * n[0] +
                                                 static_cast<std::int64_t>(plane.normal[1] >> 18) * n[1] +
                                                 static_cast<std::int64_t>(plane.normal[2] >> 18) * n[2]) >>
                                                12);
            if (facing < 4056)
                return false;
            if (at == nullptr)
                return true;
            const fx off = planeDistance(plane, level.view.planeTypes[p], at);
            return off <= fxFromInt(2) && off >= -fxFromInt(2);
        }
    } // namespace

    bool markTextureAxis(const Decal &decal, int leaf, fx *u, bool &mirror)
    {
        if (!level.loaded())
            return false;
        const LevelView &view = level.view;
        mirror = false;
        if (decal.brush >= 0)
        {
            // On a brush entity: one of its own faces that faces the same way.
            if (static_cast<std::uint32_t>(decal.brush) >= view.brushCount)
                return false;
            const Model &model = view.models[view.brushes[decal.brush].model];
            for (std::uint32_t s = model.firstSurface; s < static_cast<std::uint32_t>(model.firstSurface) + model.surfaceCount; ++s)
            {
                if (surfaceUnder(s, decal.normal, nullptr) && surfaceAxis(s, decal.normal, u, mirror))
                    return true;
            }
            return false;
        }
        if (leaf < 0 || static_cast<std::uint32_t>(leaf) >= view.leafCount)
            return false;
        const Leaf &where = view.leaves[leaf];
        for (int m = 0; m < where.markCount; ++m)
        {
            const std::uint32_t s = view.marks[where.firstMark + m];
            if (surfaceUnder(s, decal.normal, decal.at) && surfaceAxis(s, decal.normal, u, mirror))
                return true;
        }
        return false;
    }
} // namespace hlrt
