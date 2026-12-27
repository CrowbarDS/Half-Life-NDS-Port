#include "hlds/LightFit.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <tuple>

namespace hlds
{
    namespace
    {
        constexpr double kSpacing = 16.0; ///< texels between lightmap samples
        /// How much a corner is held to its own read: about what a corner's
        /// share of a face's samples weighs.
        constexpr double kHold = 0.3;
        /// A sample this far (of 255) from the fit counts half.
        constexpr double kOutlier = 24.0;
        constexpr int kPasses = 4;
        /// The faces of a curve: two that turn from each other by no more than
        /// this (the cosine) and read the same at a corner, to within this
        /// much (of 255), have one corner there.
        constexpr double kCurve = 0.7;
        constexpr int kCurveNear = 16;
        constexpr int kSweeps = 30;

        /// One sample of a face: the corners it lies between, its weight
        /// on each, and its light.
        struct Row
        {
            int id[3];
            double w[3];
            double v[3];
        };

        /// One light to fit: what does not change, or what one style adds.
        struct Field
        {
            /// The unknowns: one for each corner of a fitted face, shared by
            /// the faces of one model on one plane (and side) that have it.
            std::map<std::tuple<int, int, int, long, long, long>, int> ids;
            std::vector<Rgb> reads;
            std::vector<Row> rows;
            struct Face
            {
                int face, layer;
                std::vector<int> id; ///< its corners' unknowns
            };
            std::vector<Face> faces;
        };

        /// Makes one unknown of those that a curve's faces have at one place.
        void joinCurves(const BspFile &bsp, Field &field)
        {
            struct Unknown
            {
                int id;
                double normal[3];
            };
            std::map<std::tuple<int, long, long, long>, std::vector<Unknown>> places;
            for (const auto &[key, id] : field.ids)
            {
                const auto &[model, plane, side, x, y, z] = key;
                const float *n = bsp.planes[static_cast<std::size_t>(plane)].normal;
                const double sign = side != 0 ? -1 : 1;
                places[{model, x, y, z}].push_back({id, {n[0] * sign, n[1] * sign, n[2] * sign}});
            }
            std::vector<int> to(field.reads.size());
            for (std::size_t q = 0; q < to.size(); ++q)
                to[q] = static_cast<int>(q);
            for (const auto &[place, all] : places)
                for (std::size_t a = 1; a < all.size(); ++a)
                    for (std::size_t b = 0; b < a; ++b)
                    {
                        const double *n = all[a].normal, *m = all[b].normal;
                        const Rgb &p = field.reads[static_cast<std::size_t>(all[a].id)];
                        const Rgb &q = field.reads[static_cast<std::size_t>(all[b].id)];
                        if (n[0] * m[0] + n[1] * m[1] + n[2] * m[2] < kCurve ||
                            std::max({std::abs(p.r - q.r), std::abs(p.g - q.g), std::abs(p.b - q.b)}) > kCurveNear)
                            continue;
                        to[static_cast<std::size_t>(all[a].id)] = to[static_cast<std::size_t>(all[b].id)];
                        break;
                    }
            for (Row &row : field.rows)
                for (int &id : row.id)
                    id = to[static_cast<std::size_t>(id)];
            for (Field::Face &face : field.faces)
                for (int &id : face.id)
                    id = to[static_cast<std::size_t>(id)];
        }

        /// What `with` has over `under`.
        Rgb over(const Rgb &with, const Rgb &under)
        {
            return Rgb{static_cast<std::uint8_t>(std::max(0, with.r - under.r)),
                       static_cast<std::uint8_t>(std::max(0, with.g - under.g)),
                       static_cast<std::uint8_t>(std::max(0, with.b - under.b))};
        }

        /// Each colour on its own: Gauss-Seidel on the normal equations, then
        /// the samples weighed again by how far the fit is from them. Of what
        /// a style adds (`added`) only those darker than the fit: a strip in
        /// shadow is outvoted, a pool of the light itself is not.
        std::vector<Rgb> solve(const std::vector<Rgb> &reads, const std::vector<Row> &rows, bool added)
        {
            const std::size_t count = reads.size();
            std::vector<std::vector<std::size_t>> rowsOf(count);
            for (std::size_t r = 0; r < rows.size(); ++r)
                for (int u = 0; u < 3; ++u)
                    rowsOf[static_cast<std::size_t>(rows[r].id[u])].push_back(r);
            std::vector<double> x[3];
            for (int c = 0; c < 3; ++c)
            {
                x[c].resize(count);
                for (std::size_t q = 0; q < count; ++q)
                    x[c][q] = c == 0 ? reads[q].r : (c == 1 ? reads[q].g : reads[q].b);
            }
            std::vector<double> weight(rows.size(), 1.0);
            for (int pass = 0; pass < kPasses; ++pass)
            {
                for (int c = 0; c < 3; ++c)
                {
                    for (int sweep = 0; sweep < kSweeps; ++sweep)
                        for (std::size_t q = 0; q < count; ++q)
                        {
                            const double read = c == 0 ? reads[q].r : (c == 1 ? reads[q].g : reads[q].b);
                            double num = kHold * read, den = kHold;
                            for (const std::size_t r : rowsOf[q])
                            {
                                const Row &row = rows[r];
                                double wq = 0, rest = row.v[c];
                                for (int u = 0; u < 3; ++u)
                                {
                                    if (row.id[u] == static_cast<int>(q))
                                        wq += row.w[u];
                                    else
                                        rest -= row.w[u] * x[c][static_cast<std::size_t>(row.id[u])];
                                }
                                num += weight[r] * wq * rest;
                                den += weight[r] * wq * wq;
                            }
                            x[c][q] = std::clamp(num / den, 0.0, 255.0);
                        }
                }
                for (std::size_t r = 0; r < rows.size(); ++r)
                {
                    const Row &row = rows[r];
                    double off = 0;
                    for (int c = 0; c < 3; ++c)
                    {
                        double v = 0;
                        for (int u = 0; u < 3; ++u)
                            v += row.w[u] * x[c][static_cast<std::size_t>(row.id[u])];
                        off = std::max(off, added ? v - row.v[c] : std::fabs(v - row.v[c]));
                    }
                    weight[r] = 1.0 / (1.0 + off / kOutlier);
                }
            }
            std::vector<Rgb> out(count);
            for (std::size_t q = 0; q < count; ++q)
                out[q] = Rgb{static_cast<std::uint8_t>(std::lround(x[0][q])), static_cast<std::uint8_t>(std::lround(x[1][q])),
                             static_cast<std::uint8_t>(std::lround(x[2][q]))};
            return out;
        }
    } // namespace

    LightFit::LightFit(const BspFile &bsp, const LightBake &light, const std::vector<const double *> &origins)
    {
        std::map<int, Field> fields; // by style (-1: what does not change)
        for (std::size_t m = 0; m < bsp.models.size() && m < origins.size(); ++m)
        {
            const double *origin = origins[m];
            if (origin == nullptr)
                continue;
            const BspModel &model = bsp.models[m];
            for (int f = model.firstFace; f < model.firstFace + model.faceCount; ++f)
            {
                const BspFace &face = bsp.faces[static_cast<std::size_t>(f)];
                const BspTexInfo &ti = bsp.texInfos[static_cast<std::size_t>(face.texInfo)];
                if ((ti.flags & kTexSpecial) || face.lightOfs < 0 || bsp.lighting.empty() || face.edgeCount < 3)
                    continue;
                const std::size_t n = static_cast<std::size_t>(face.edgeCount);
                std::vector<double> s(n), t(n);
                std::vector<std::tuple<int, int, int, long, long, long>> keys(n);
                for (std::size_t i = 0; i < n; ++i)
                {
                    light.texCoords(face, static_cast<int>(i), s[i], t[i]);
                    const float *p = bsp.faceVertex(face, static_cast<int>(i)).point;
                    keys[i] = std::make_tuple(static_cast<int>(m), static_cast<int>(face.plane), face.side != 0 ? 1 : 0,
                                              std::lround(p[0] * 4), std::lround(p[1] * 4), std::lround(p[2] * 4));
                }
                // Each sample that is seen, by the triangle of the face's fan
                // it lies in (the corners the hardware blends there).
                struct Seen
                {
                    double s, t;
                    std::size_t corner[3];
                    double w[3];
                };
                std::vector<Seen> seen;
                const LightExtents e = light.extents(face);
                for (int j = 0; j < e.height; ++j)
                    for (int i = 0; i < e.width; ++i)
                    {
                        const double ps = (e.minS + i) * kSpacing, pt = (e.minT + j) * kSpacing;
                        for (std::size_t k = 1; k + 1 < n; ++k)
                        {
                            const std::size_t a = 0, b = k, c = k + 1;
                            const double den = (t[b] - t[c]) * (s[a] - s[c]) + (s[c] - s[b]) * (t[a] - t[c]);
                            if (std::fabs(den) < 1e-9)
                                continue;
                            const double wa = ((t[b] - t[c]) * (ps - s[c]) + (s[c] - s[b]) * (pt - t[c])) / den;
                            const double wb = ((t[c] - t[a]) * (ps - s[c]) + (s[a] - s[c]) * (pt - t[c])) / den;
                            const double wc = 1 - wa - wb;
                            if (wa < -1e-6 || wb < -1e-6 || wc < -1e-6)
                                continue;
                            if (!light.sampleInSolid(face, ps, pt, origin))
                                seen.push_back({ps, pt, {a, b, c}, {wa, wb, wc}});
                            break;
                        }
                    }
                const unsigned moving = light.changingLayers(face);
                unsigned steady = 0;
                for (unsigned layer = 0; layer < 4 && face.styles[layer] != 255; ++layer)
                    steady |= (moving >> layer & 1u) == 0 ? 1u << layer : 0u;
                // `value`: the light at a place of the face.
                auto take = [&](Field &field, int layer, auto &&value)
                {
                    Field::Face entry{f, layer, std::vector<int>(n)};
                    for (std::size_t i = 0; i < n; ++i)
                    {
                        auto found = field.ids.find(keys[i]);
                        if (found == field.ids.end())
                        {
                            found = field.ids.insert({keys[i], static_cast<int>(field.reads.size())}).first;
                            field.reads.push_back(value(s[i], t[i], origin));
                        }
                        entry.id[i] = found->second;
                    }
                    for (const Seen &at : seen)
                    {
                        const Rgb v = value(at.s, at.t, nullptr);
                        field.rows.push_back({{entry.id[at.corner[0]], entry.id[at.corner[1]], entry.id[at.corner[2]]},
                                              {at.w[0], at.w[1], at.w[2]},
                                              {double(v.r), double(v.g), double(v.b)}});
                    }
                    field.faces.push_back(std::move(entry));
                };
                auto under = [&](double ps, double pt, const double *from) { return light.sampleLayers(face, ps, pt, steady, from); };
                take(fields[-1], -1, under);
                for (unsigned layer = 0; layer < 4 && !light.isLamp(face); ++layer)
                {
                    if ((moving >> layer & 1u) != 0)
                        take(fields[face.styles[layer]], static_cast<int>(layer), [&](double ps, double pt, const double *from)
                             { return over(light.sampleLayers(face, ps, pt, steady | 1u << layer, from), under(ps, pt, from)); });
                }
            }
        }
        for (auto &[style, field] : fields)
        {
            joinCurves(bsp, field);
            const std::vector<Rgb> x = solve(field.reads, field.rows, style >= 0);
            for (const Field::Face &entry : field.faces)
            {
                std::vector<Rgb> &corners = chosen_[{entry.face, entry.layer}];
                for (const int q : entry.id)
                    corners.push_back(x[static_cast<std::size_t>(q)]);
            }
        }
    }

    bool LightFit::corner(int face, int corner, Rgb &out) const { return added(face, corner, -1, out); }

    bool LightFit::added(int face, int corner, int layer, Rgb &out) const
    {
        const auto found = chosen_.find({face, layer});
        if (found == chosen_.end() || corner < 0 || static_cast<std::size_t>(corner) >= found->second.size())
            return false;
        out = found->second[static_cast<std::size_t>(corner)];
        return true;
    }
} // namespace hlds
