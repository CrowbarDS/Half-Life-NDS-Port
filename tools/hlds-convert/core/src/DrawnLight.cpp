#include "hlds/DrawnLight.hpp"

#include <algorithm>
#include <cmath>

namespace hlds
{
    namespace
    {
        constexpr double kSpacing = 16.0; ///< texels between lightmap samples
        constexpr int kDirections = 8;    ///< ways the lines run, over half a turn
        constexpr double kPi = 3.14159265358979323846;

        double luma(double r, double g, double b) { return (r * 77 + g * 150 + b * 29) / 256.0; }
        double expand5(int v) { return v * 255.0 / 31.0; }

        bool insideOutline(const std::vector<std::array<double, 2>> &o, double s, double t)
        {
            int sign = 0;
            for (std::size_t i = 0; i < o.size(); ++i)
            {
                const auto &a = o[i], &b = o[(i + 1) % o.size()];
                const double cross = (b[0] - a[0]) * (t - a[1]) - (b[1] - a[1]) * (s - a[0]);
                if (std::fabs(cross) < 1e-6)
                    continue;
                const int now = cross > 0 ? 1 : -1;
                if (sign != 0 && now != sign)
                    return false;
                sign = now;
            }
            return true;
        }

        /// (x, y) in or on the convex polygon `p` (either winding), within `slack`.
        bool insideConvex(const std::vector<std::array<double, 2>> &p, double x, double y, double slack)
        {
            int sign = 0;
            for (std::size_t i = 0; i < p.size(); ++i)
            {
                const auto &a = p[i], &b = p[(i + 1) % p.size()];
                const double ex = b[0] - a[0], ey = b[1] - a[1];
                const double len = std::sqrt(ex * ex + ey * ey);
                if (len < 1e-9)
                    continue;
                const double side = (ex * (y - a[1]) - ey * (x - a[0])) / len;
                if (std::fabs(side) <= slack)
                    continue;
                const int now = side > 0 ? 1 : -1;
                if (sign != 0 && now != sign)
                    return false;
                sign = now;
            }
            return true;
        }
    } // namespace

    double drawnLuma(std::uint16_t c)
    {
        return luma(expand5(c & 31), expand5((c >> 5) & 31), expand5((c >> 10) & 31));
    }

    bool scanlineFill(const std::vector<std::array<double, 2>> &xy, const std::vector<double> &value, double angle,
                      double x, double y, double &out)
    {
        // Turned so that the lines run along x': y' is the line, x' along it.
        const double c = std::cos(angle), s = std::sin(angle);
        const double lineAt = -s * x + c * y;
        const double alongAt = c * x + s * y;
        bool any = false;
        double leftX = 0, leftV = 0, rightX = 0, rightV = 0;
        auto take = [&](double ax, double av)
        {
            if (!any || ax < leftX)
            {
                if (!any)
                {
                    rightX = ax;
                    rightV = av;
                }
                leftX = ax;
                leftV = av;
            }
            if (ax > rightX)
            {
                rightX = ax;
                rightV = av;
            }
            any = true;
        };
        const std::size_t n = xy.size();
        for (std::size_t i = 0; i < n; ++i)
        {
            const std::size_t j = (i + 1) % n;
            const double ya = -s * xy[i][0] + c * xy[i][1], yb = -s * xy[j][0] + c * xy[j][1];
            const double xa = c * xy[i][0] + s * xy[i][1], xb = c * xy[j][0] + s * xy[j][1];
            const double lo = std::min(ya, yb), hi = std::max(ya, yb);
            if (lineAt < lo - 1e-9 || lineAt > hi + 1e-9)
                continue;
            if (hi - lo < 1e-9)
            {
                // A side along the line: both its ends are on it.
                take(xa, value[i]);
                take(xb, value[j]);
                continue;
            }
            const double w = std::clamp((lineAt - ya) / (yb - ya), 0.0, 1.0);
            take(xa + (xb - xa) * w, value[i] + (value[j] - value[i]) * w);
        }
        if (!any)
            return false;
        if (rightX - leftX < 1e-9)
        {
            out = (leftV + rightV) / 2;
            return true;
        }
        const double w = std::clamp((alongAt - leftX) / (rightX - leftX), 0.0, 1.0);
        out = leftV + (rightV - leftV) * w;
        return true;
    }

    DrawnMeasure::DrawnMeasure(const std::vector<const MeshFace *> &members, const BspFile &bsp,
                               const LightBake &light, const double *origin)
    {
        if (members.empty())
            return;
        // The plane's own axes.
        const double *n = members[0]->normal;
        double other[3] = {0, 0, 0};
        other[std::fabs(n[2]) < 0.9 ? 2 : 0] = 1;
        double u[3] = {n[1] * other[2] - n[2] * other[1], n[2] * other[0] - n[0] * other[2],
                       n[0] * other[1] - n[1] * other[0]};
        const double ul = std::sqrt(u[0] * u[0] + u[1] * u[1] + u[2] * u[2]);
        if (ul < 1e-9)
            return;
        for (int a = 0; a < 3; ++a)
            axisU_[a] = u[a] / ul;
        axisV_[0] = n[1] * axisU_[2] - n[2] * axisU_[1];
        axisV_[1] = n[2] * axisU_[0] - n[0] * axisU_[2];
        axisV_[2] = n[0] * axisU_[1] - n[1] * axisU_[0];

        // (s, t) -> (u, v), from the three corners of the members that span
        // the most texels.
        double bestArea = 0;
        const FacePoint *tri[3] = {nullptr, nullptr, nullptr};
        for (const MeshFace *face : members)
        {
            const std::vector<FacePoint> &p = face->points;
            for (std::size_t k = 1; k + 1 < p.size(); ++k)
            {
                const double area = std::fabs((p[k].s - p[0].s) * (p[k + 1].t - p[0].t) -
                                              (p[k + 1].s - p[0].s) * (p[k].t - p[0].t));
                if (area > bestArea)
                {
                    bestArea = area;
                    tri[0] = &p[0];
                    tri[1] = &p[k];
                    tri[2] = &p[k + 1];
                }
            }
        }
        if (bestArea < 1e-6)
            return;
        {
            const double m00 = tri[1]->s - tri[0]->s, m01 = tri[1]->t - tri[0]->t;
            const double m10 = tri[2]->s - tri[0]->s, m11 = tri[2]->t - tri[0]->t;
            const double det = m00 * m11 - m01 * m10;
            double uv[3][2];
            for (int i = 0; i < 3; ++i)
            {
                uv[i][0] = tri[i]->pos[0] * axisU_[0] + tri[i]->pos[1] * axisU_[1] + tri[i]->pos[2] * axisU_[2];
                uv[i][1] = tri[i]->pos[0] * axisV_[0] + tri[i]->pos[1] * axisV_[1] + tri[i]->pos[2] * axisV_[2];
            }
            for (int k = 0; k < 2; ++k)
            {
                double *to = k == 0 ? toU_ : toV_;
                const double d1 = uv[1][k] - uv[0][k], d2 = uv[2][k] - uv[0][k];
                to[1] = (d1 * m11 - d2 * m01) / det;
                to[2] = (m00 * d2 - m10 * d1) / det;
                to[0] = uv[0][k] - to[1] * tri[0]->s - to[2] * tri[0]->t;
            }
            mapped_ = true;
        }

        // (Pieces of one face each name all of its sources: each once.)
        std::vector<int> seen;
        for (const MeshFace *face : members)
        {
            for (const int f : face->sources)
            {
                if (std::find(seen.begin(), seen.end(), f) != seen.end())
                    continue;
                seen.push_back(f);
                const BspFace &src = bsp.faces[static_cast<std::size_t>(f)];
                if (src.lightOfs < 0 || (bsp.texInfos[static_cast<std::size_t>(src.texInfo)].flags & kTexSpecial))
                    continue;
                std::vector<std::array<double, 2>> o(static_cast<std::size_t>(src.edgeCount));
                for (int i = 0; i < src.edgeCount; ++i)
                    light.texCoords(src, i, o[static_cast<std::size_t>(i)][0], o[static_cast<std::size_t>(i)][1]);
                const LightExtents e = light.extents(src);
                for (int j = 0; j < e.height; ++j)
                    for (int i = 0; i < e.width; ++i)
                    {
                        const double ps = (e.minS + i) * kSpacing, pt = (e.minT + j) * kSpacing;
                        if (!insideOutline(o, ps, pt) || light.sampleInSolid(src, ps, pt, origin))
                            continue;
                        // (With every light on: a room is cut for how it looks lit.)
                        const Rgb c = light.sampleAll(src, ps, pt);
                        Sample sample;
                        sample.s = ps;
                        sample.t = pt;
                        sample.u = toU_[0] + toU_[1] * ps + toU_[2] * pt;
                        sample.v = toV_[0] + toV_[1] * ps + toV_[2] * pt;
                        sample.value = luma(c.r, c.g, c.b);
                        samples_.push_back(sample);
                    }
            }
        }
    }

    void DrawnMeasure::uvOf(const FacePoint &p, double &u, double &v) const
    {
        u = p.pos[0] * axisU_[0] + p.pos[1] * axisU_[1] + p.pos[2] * axisU_[2];
        v = p.pos[0] * axisV_[0] + p.pos[1] * axisV_[1] + p.pos[2] * axisV_[2];
    }

    void DrawnMeasure::cellError(const std::vector<std::vector<FacePoint>> &pieces, const double *cell, double &sum,
                                 double &worst, int &samples) const
    {
        sum = 0;
        worst = 0;
        samples = 0;
        if (!mapped_)
            return;
        std::vector<std::vector<std::array<double, 2>>> uv(pieces.size());
        std::vector<std::vector<double>> value(pieces.size());
        std::vector<std::array<double, 4>> box(pieces.size(), {1e30, 1e30, -1e30, -1e30});
        for (std::size_t i = 0; i < pieces.size(); ++i)
            for (const FacePoint &p : pieces[i])
            {
                double u, v;
                uvOf(p, u, v);
                uv[i].push_back({u, v});
                value[i].push_back(drawnLuma(p.lit()));
                box[i] = {std::min(box[i][0], u), std::min(box[i][1], v), std::max(box[i][2], u), std::max(box[i][3], v)};
            }
        constexpr double kSlack = 0.05;
        for (const Sample &sample : samples_)
        {
            if (cell != nullptr && (sample.s < cell[0] - 1e-6 || sample.s > cell[2] + 1e-6 ||
                                    sample.t < cell[1] - 1e-6 || sample.t > cell[3] + 1e-6))
                continue;
            for (std::size_t i = 0; i < pieces.size(); ++i)
            {
                if (uv[i].size() < 3 || sample.u < box[i][0] - kSlack || sample.u > box[i][2] + kSlack ||
                    sample.v < box[i][1] - kSlack || sample.v > box[i][3] + kSlack ||
                    !insideConvex(uv[i], sample.u, sample.v, kSlack))
                    continue;
                double most = 0;
                for (int d = 0; d < kDirections; ++d)
                {
                    double drawn;
                    if (scanlineFill(uv[i], value[i], d * kPi / kDirections, sample.u, sample.v, drawn))
                        most = std::max(most, std::fabs(drawn - sample.value));
                }
                ++samples;
                sum += most;
                worst = std::max(worst, most);
                break;
            }
        }
    }

} // namespace hlds
