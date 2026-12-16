#include "hlds/WaterGrid.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <tuple>

namespace hlds
{
    namespace
    {
        constexpr double kOnPlane = 1e-6;

        /// The point of edge p-q where coordinate `axis` is `at`, worked out
        /// from the edge's ends in one order whichever way round it is given
        /// (by position, then texture coordinates, then colour), so that the
        /// two faces of an edge have it exactly alike.
        FacePoint cutPoint(const FacePoint &p, const FacePoint &q, int axis, double at)
        {
            auto key = [](const FacePoint &f)
            { return std::make_tuple(f.pos[0], f.pos[1], f.pos[2], f.s, f.t, f.colour); };
            const FacePoint &a = key(p) < key(q) ? p : q;
            const FacePoint &b = &a == &p ? q : p;
            const double f = (at - a.pos[axis]) / (b.pos[axis] - a.pos[axis]);
            FacePoint out{};
            for (int k = 0; k < 3; ++k)
                out.pos[k] = a.pos[k] + f * (b.pos[k] - a.pos[k]);
            out.pos[axis] = at;
            out.s = a.s + f * (b.s - a.s);
            out.t = a.t + f * (b.t - a.t);
            std::uint16_t colour = 0;
            for (int shift = 0; shift < 15; shift += 5)
            {
                const int ca = (a.colour >> shift) & 31, cb = (b.colour >> shift) & 31;
                const int c = static_cast<int>(std::lround(ca + f * (cb - ca)));
                colour = static_cast<std::uint16_t>(colour | (std::clamp(c, 0, 31) << shift));
            }
            out.colour = colour;
            return out;
        }

        /// `polygon` split by the plane where coordinate `axis` is `at`: the
        /// part below and the part above (points on the plane in both).
        void split(const std::vector<FacePoint> &polygon, int axis, double at, std::vector<FacePoint> &below,
                   std::vector<FacePoint> &above)
        {
            below.clear();
            above.clear();
            const std::size_t n = polygon.size();
            for (std::size_t i = 0; i < n; ++i)
            {
                const FacePoint &p = polygon[i], &q = polygon[(i + 1) % n];
                const double dp = p.pos[axis] - at, dq = q.pos[axis] - at;
                if (dp < -kOnPlane)
                    below.push_back(p);
                else if (dp > kOnPlane)
                    above.push_back(p);
                else
                {
                    below.push_back(p);
                    above.push_back(p);
                }
                if ((dp < -kOnPlane && dq > kOnPlane) || (dp > kOnPlane && dq < -kOnPlane))
                {
                    const FacePoint c = cutPoint(p, q, axis, at);
                    below.push_back(c);
                    above.push_back(c);
                }
            }
        }

        double area(const std::vector<FacePoint> &polygon)
        {
            double sum[3] = {0, 0, 0};
            for (std::size_t k = 1; k + 1 < polygon.size(); ++k)
            {
                double e1[3], e2[3];
                for (int a = 0; a < 3; ++a)
                {
                    e1[a] = polygon[k].pos[a] - polygon[0].pos[a];
                    e2[a] = polygon[k + 1].pos[a] - polygon[0].pos[a];
                }
                sum[0] += e1[1] * e2[2] - e1[2] * e2[1];
                sum[1] += e1[2] * e2[0] - e1[0] * e2[2];
                sum[2] += e1[0] * e2[1] - e1[1] * e2[0];
            }
            return 0.5 * std::sqrt(sum[0] * sum[0] + sum[1] * sum[1] + sum[2] * sum[2]);
        }
    } // namespace

    std::vector<MeshFace> cutOnGrid(const std::vector<const MeshFace *> &faces, double cell)
    {
        std::vector<MeshFace> out;
        std::vector<FacePoint> below, above;
        for (const MeshFace *face : faces)
        {
            if (face->points.size() < 3)
                continue;
            std::vector<std::vector<FacePoint>> pieces{face->points};
            for (int axis = 0; axis < 3; ++axis)
            {
                std::vector<std::vector<FacePoint>> next;
                for (std::vector<FacePoint> &piece : pieces)
                {
                    double lo = piece[0].pos[axis], hi = lo;
                    for (const FacePoint &p : piece)
                    {
                        lo = std::min(lo, p.pos[axis]);
                        hi = std::max(hi, p.pos[axis]);
                    }
                    // Each line of the grid strictly inside, lowest first:
                    // what is below it is done with, what is above goes on.
                    for (double at = (std::floor(lo / cell) + 1) * cell; at < hi - kOnPlane; at += cell)
                    {
                        if (at <= lo + kOnPlane)
                            continue;
                        split(piece, axis, at, below, above);
                        if (below.size() >= 3)
                            next.push_back(below);
                        piece = above;
                        if (piece.size() < 3)
                            break;
                    }
                    if (piece.size() >= 3)
                        next.push_back(std::move(piece));
                }
                pieces = std::move(next);
            }
            for (std::vector<FacePoint> &piece : pieces)
            {
                if (area(piece) < 1e-3)
                    continue;
                MeshFace m;
                m.points = std::move(piece);
                m.key = face->key;
                for (int a = 0; a < 3; ++a)
                    m.normal[a] = face->normal[a];
                m.sources = face->sources;
                out.push_back(std::move(m));
            }
        }
        return out;
    }

    std::uint16_t waterPhase(double c)
    {
        const double turns = c / 8.0 / (2.0 * std::numbers::pi);
        return static_cast<std::uint16_t>(static_cast<std::int64_t>(std::llround(turns * 65536.0)) & 0xFFFF);
    }

    bool buildWaterSurface(const std::vector<const MeshFace *> &faces, TextureSize cooked, WaterSurface &out)
    {
        const std::vector<MeshFace> pieces = cutOnGrid(faces, hldata::kWaterGridUnits);
        std::vector<const MeshFace *> group;
        group.reserve(pieces.size());
        for (const MeshFace &piece : pieces)
            group.push_back(&piece);
        // (The texture's coordinates 64 to a repeat, as the game's liquids:
        // the level's own run is built so too.)
        const BuiltSurface built = buildGroupSurface(group, cooked, hldata::kWaterRepeat, hldata::kWaterRepeat);
        if (built.outOfRange || built.texCoordsClamped || built.polygons <= 0 || built.words.empty() ||
            built.words.size() > 0xFFFF || built.polygons > 0xFFFF || built.vertices > 0xFFFF ||
            built.corners.size() > 0xFFFF)
            return false;
        // 8 of the 64 to a repeat, at the cooked size, in sixteenths.
        const int ampS = cooked.width * 16 * 8 / hldata::kWaterRepeat;
        const int ampT = cooked.height * 16 * 8 / hldata::kWaterRepeat;
        WaterSurface water;
        water.words = built.words;
        water.polygons = built.polygons;
        water.vertices = built.vertices;
        water.ampS = static_cast<std::uint16_t>(ampS);
        water.ampT = static_cast<std::uint16_t>(ampT);
        water.points.reserve(built.corners.size());
        // (A corner's angle from its coordinate as it is drawn -- to the
        // sixteenth of a cooked texel -- not as the face has it: two
        // corners drawn at one place with one picture, of two faces whose
        // points differ by less than that, then move alike too.)
        const double stepS = 16.0 * cooked.width / hldata::kWaterRepeat;
        const double stepT = 16.0 * cooked.height / hldata::kWaterRepeat;
        for (const BuiltSurface::Corner &c : built.corners)
        {
            // (A corner moved must still fit its 12.4.)
            const std::uint32_t word = built.words[c.word];
            const int s = static_cast<std::int16_t>(word & 0xFFFF);
            const int t = static_cast<std::int16_t>(word >> 16);
            if (std::abs(s) + ampS > 32767 || std::abs(t) + ampT > 32767)
                return false;
            water.points.push_back({static_cast<std::uint16_t>(c.word), waterPhase(std::round(c.s * stepS) / stepS),
                                    waterPhase(std::round(c.t * stepT) / stepT)});
        }
        water.surface = out.surface;
        out = std::move(water);
        return true;
    }
} // namespace hlds
