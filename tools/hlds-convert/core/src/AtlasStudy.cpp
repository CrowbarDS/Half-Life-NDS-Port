#include "hlds/AtlasStudy.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>

#include "hlds/ModelCook.hpp"
#include "hlds/ModelMesh.hpp"

namespace hlds
{
    namespace
    {
        constexpr int kSizes[][2] = {{32, 32}, {64, 32}, {64, 64}, {128, 64}, {128, 128}, {256, 128}, {256, 256}};
        constexpr int kSizeCount = static_cast<int>(sizeof(kSizes) / sizeof(kSizes[0]));
        constexpr double kScales[] = {1.0, 0.75, 0.625, 0.5, 0.375, 0.3125, 0.25, 0.1875, 0.125};
        /// A texture scaled for how much it is seen goes to a quarter of the
        /// most seen one's scale at least.
        constexpr double kLeastShare = 0.25;

        std::string lower(std::string text)
        {
            for (char &c : text)
                c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            return text;
        }

        using Vec = std::array<double, 3>;

        Vec placed(const std::array<double, 12> &m, const std::array<float, 3> &v)
        {
            Vec out;
            for (int a = 0; a < 3; ++a)
                out[a] = m[a * 4] * v[0] + m[a * 4 + 1] * v[1] + m[a * 4 + 2] * v[2] + m[a * 4 + 3];
            return out;
        }

        double cross2(double ax, double ay, double bx, double by) { return ax * by - ay * bx; }

        bool inside(const double (*p)[2], double x, double y)
        {
            const double d0 = cross2(p[1][0] - p[0][0], p[1][1] - p[0][1], x - p[0][0], y - p[0][1]);
            const double d1 = cross2(p[2][0] - p[1][0], p[2][1] - p[1][1], x - p[1][0], y - p[1][1]);
            const double d2 = cross2(p[0][0] - p[2][0], p[0][1] - p[2][1], x - p[2][0], y - p[2][1]);
            const bool negative = d0 < 0 || d1 < 0 || d2 < 0;
            const bool positive = d0 > 0 || d1 > 0 || d2 > 0;
            return !(negative && positive);
        }

        bool samePicture(const AtlasStudyTexture &a, const AtlasStudyTexture &b, int flip)
        {
            if (a.width != b.width || a.height != b.height)
                return false;
            for (int y = 0; y < a.height; ++y)
                for (int x = 0; x < a.width; ++x)
                {
                    const int bx = (flip & 1) ? a.width - 1 - x : x;
                    const int by = (flip & 2) ? a.height - 1 - y : y;
                    const std::uint8_t *p = a.picture.at(x, y), *q = b.picture.at(bx, by);
                    if (p[0] != q[0] || p[1] != q[1] || p[2] != q[2])
                        return false;
                }
            return true;
        }

        // ------------------------------------------------------------ packers

        struct Box
        {
            int w = 0, h = 0;
        };
        struct Spot
        {
            int x = 0, y = 0;
            bool rotated = false;
        };

        std::vector<int> tallestFirst(const std::vector<Box> &boxes)
        {
            std::vector<int> order(boxes.size());
            for (std::size_t i = 0; i < order.size(); ++i)
                order[i] = static_cast<int>(i);
            std::stable_sort(order.begin(), order.end(), [&](int a, int b) { return boxes[a].h > boxes[b].h; });
            return order;
        }

        std::vector<int> largestFirst(const std::vector<Box> &boxes)
        {
            std::vector<int> order(boxes.size());
            for (std::size_t i = 0; i < order.size(); ++i)
                order[i] = static_cast<int>(i);
            std::stable_sort(order.begin(), order.end(),
                             [&](int a, int b)
                             {
                                 const int sa = std::max(boxes[a].w, boxes[a].h), sb = std::max(boxes[b].w, boxes[b].h);
                                 if (sa != sb)
                                     return sa > sb;
                                 return boxes[a].w * boxes[a].h > boxes[b].w * boxes[b].h;
                             });
            return order;
        }

        /// The cook's until the study (shelves, tallest first).
        bool shelf(const std::vector<Box> &boxes, int width, int height, std::vector<Spot> &at)
        {
            at.assign(boxes.size(), Spot());
            int x = 0, y = 0, row = 0;
            for (int i : tallestFirst(boxes))
            {
                if (boxes[i].w > width)
                    return false;
                if (x + boxes[i].w > width)
                {
                    x = 0;
                    y += row;
                    row = 0;
                }
                if (y + boxes[i].h > height)
                    return false;
                at[i] = {x, y, false};
                x += boxes[i].w;
                row = std::max(row, boxes[i].h);
            }
            return true;
        }

        struct Rect
        {
            int x, y, w, h;
        };

        bool maxRects(const std::vector<Box> &boxes, int width, int height, bool rotate, std::vector<Spot> &at)
        {
            at.assign(boxes.size(), Spot());
            std::vector<Rect> free = {{0, 0, width, height}};
            for (int i : largestFirst(boxes))
            {
                int bestShort = 1 << 30, bestLong = 1 << 30;
                Rect best = {0, 0, 0, 0};
                bool found = false, bestRotated = false;
                for (const Rect &f : free)
                {
                    for (int turn = 0; turn < (rotate ? 2 : 1); ++turn)
                    {
                        const int w = turn ? boxes[i].h : boxes[i].w, h = turn ? boxes[i].w : boxes[i].h;
                        if (w > f.w || h > f.h)
                            continue;
                        const int leftW = f.w - w, leftH = f.h - h;
                        const int shortSide = std::min(leftW, leftH), longSide = std::max(leftW, leftH);
                        if (shortSide < bestShort || (shortSide == bestShort && longSide < bestLong))
                        {
                            bestShort = shortSide;
                            bestLong = longSide;
                            best = {f.x, f.y, w, h};
                            bestRotated = turn != 0;
                            found = true;
                        }
                    }
                }
                if (!found)
                    return false;
                at[i] = {best.x, best.y, bestRotated};
                // Every free rectangle the new one overlaps is split in up
                // to four round it; then those inside another go.
                std::vector<Rect> next;
                for (const Rect &f : free)
                {
                    if (best.x >= f.x + f.w || best.x + best.w <= f.x || best.y >= f.y + f.h || best.y + best.h <= f.y)
                    {
                        next.push_back(f);
                        continue;
                    }
                    if (best.x > f.x)
                        next.push_back({f.x, f.y, best.x - f.x, f.h});
                    if (best.x + best.w < f.x + f.w)
                        next.push_back({best.x + best.w, f.y, f.x + f.w - best.x - best.w, f.h});
                    if (best.y > f.y)
                        next.push_back({f.x, f.y, f.w, best.y - f.y});
                    if (best.y + best.h < f.y + f.h)
                        next.push_back({f.x, best.y + best.h, f.w, f.y + f.h - best.y - best.h});
                }
                free.clear();
                for (std::size_t a = 0; a < next.size(); ++a)
                {
                    bool within = false;
                    for (std::size_t b = 0; b < next.size() && !within; ++b)
                    {
                        if (a == b)
                            continue;
                        const Rect &p = next[a], &q = next[b];
                        const bool in = p.x >= q.x && p.y >= q.y && p.x + p.w <= q.x + q.w && p.y + p.h <= q.y + q.h;
                        // (Of two the same, the later one goes.)
                        const bool same = p.x == q.x && p.y == q.y && p.w == q.w && p.h == q.h;
                        within = in && (!same || b < a);
                    }
                    if (!within)
                        free.push_back(next[a]);
                }
            }
            return true;
        }

        bool skyline(const std::vector<Box> &boxes, int width, int height, bool rotate, std::vector<Spot> &at)
        {
            at.assign(boxes.size(), Spot());
            struct Step
            {
                int x, y, w;
            };
            std::vector<Step> line = {{0, 0, width}};
            for (int i : largestFirst(boxes))
            {
                int bestTop = 1 << 30, bestX = 0, bestY = 0, bestW = 0, bestH = 0;
                bool found = false, bestRotated = false;
                for (std::size_t s = 0; s < line.size(); ++s)
                {
                    for (int turn = 0; turn < (rotate ? 2 : 1); ++turn)
                    {
                        const int w = turn ? boxes[i].h : boxes[i].w, h = turn ? boxes[i].w : boxes[i].h;
                        const int x = line[s].x;
                        if (x + w > width)
                            continue;
                        int y = 0, covered = 0;
                        for (std::size_t k = s; k < line.size() && covered < w; ++k)
                        {
                            y = std::max(y, line[k].y);
                            covered += line[k].w;
                        }
                        if (y + h > height)
                            continue;
                        if (y + h < bestTop || (y + h == bestTop && x < bestX))
                        {
                            bestTop = y + h;
                            bestX = x;
                            bestY = y;
                            bestW = w;
                            bestH = h;
                            bestRotated = turn != 0;
                            found = true;
                        }
                    }
                }
                if (!found)
                    return false;
                at[i] = {bestX, bestY, bestRotated};
                // The new step, and what it covers of the old ones taken off.
                std::vector<Step> next;
                bool put = false;
                for (const Step &step : line)
                {
                    const int end = step.x + step.w;
                    if (end <= bestX || step.x >= bestX + bestW)
                    {
                        if (!put && step.x >= bestX + bestW)
                        {
                            next.push_back({bestX, bestY + bestH, bestW});
                            put = true;
                        }
                        next.push_back(step);
                        continue;
                    }
                    if (step.x < bestX)
                        next.push_back({step.x, step.y, bestX - step.x});
                    if (!put)
                    {
                        next.push_back({bestX, bestY + bestH, bestW});
                        put = true;
                    }
                    if (end > bestX + bestW)
                        next.push_back({bestX + bestW, step.y, end - bestX - bestW});
                }
                if (!put)
                    next.push_back({bestX, bestY + bestH, bestW});
                line.clear();
                for (const Step &step : next)
                {
                    if (!line.empty() && line.back().y == step.y)
                        line.back().w += step.w;
                    else
                        line.push_back(step);
                }
            }
            return true;
        }

        // ------------------------------------------------------------ layout

        /// Each texture's share of the scale when scaled for how much it is
        /// seen: as many of the atlas's texels for a square unit of the model
        /// as the one that has fewest, a quarter of the scale at least.
        std::vector<double> shares(const AtlasStudyModel &model, const AtlasWay &way)
        {
            std::vector<double> share(model.textures.size(), 1.0);
            if (!way.importance)
                return share;
            double least = -1;
            std::vector<double> density(model.textures.size(), -1);
            for (std::size_t t = 0; t < model.textures.size(); ++t)
            {
                const AtlasStudyTexture &texture = model.textures[t];
                if (texture.flat || texture.seenTexels == 0 || texture.importance <= 0)
                    continue;
                density[t] = texture.seenTexels / texture.importance;
                if (least < 0 || density[t] < least)
                    least = density[t];
            }
            for (std::size_t t = 0; t < model.textures.size(); ++t)
            {
                if (density[t] > 0)
                    share[t] = std::max(kLeastShare, std::sqrt(least / density[t]));
                else if (!model.textures[t].flat)
                    share[t] = kLeastShare; // seen by nothing
            }
            return share;
        }

        bool fit(const AtlasStudyModel &model, const AtlasWay &way, const std::vector<double> &share, int width,
                 int height, double scale, AtlasLayout &out)
        {
            out = AtlasLayout();
            out.places.assign(model.textures.size(), AtlasPlace());
            std::vector<Box> boxes;
            std::vector<int> whose;
            for (std::size_t t = 0; t < model.textures.size(); ++t)
            {
                const AtlasStudyTexture &texture = model.textures[t];
                AtlasPlace &place = out.places[t];
                if (way.merge && texture.sameAs >= 0)
                    continue;
                place.sx = 0;
                place.sy = 0;
                place.sw = texture.width;
                place.sh = texture.height;
                if (way.crop && !texture.flat)
                {
                    if (texture.seenTexels == 0)
                        continue;
                    place.sx = texture.seenX0;
                    place.sy = texture.seenY0;
                    place.sw = texture.seenX1 - texture.seenX0;
                    place.sh = texture.seenY1 - texture.seenY0;
                }
                // (By importance, the scale is the least seen one's, and no
                // texture is made larger than the game's.)
                const double mine = way.importance ? std::min(1.0, scale * share[t]) : scale;
                place.w = texture.flat ? 4 : std::max(4, static_cast<int>(std::lround(place.sw * mine)));
                place.h = texture.flat ? 4 : std::max(4, static_cast<int>(std::lround(place.sh * mine)));
                const int mask = way.align - 1;
                boxes.push_back({(place.w + 2 * way.border + mask) & ~mask, (place.h + 2 * way.border + mask) & ~mask});
                whose.push_back(static_cast<int>(t));
            }
            std::vector<Spot> at;
            bool ok = false;
            switch (way.packer)
            {
            case AtlasPacker::Shelf:
                ok = shelf(boxes, width, height, at);
                break;
            case AtlasPacker::MaxRects:
                ok = maxRects(boxes, width, height, way.rotate, at);
                break;
            case AtlasPacker::Skyline:
                ok = skyline(boxes, width, height, way.rotate, at);
                break;
            }
            if (!ok)
                return false;
            for (std::size_t i = 0; i < whose.size(); ++i)
            {
                AtlasPlace &place = out.places[static_cast<std::size_t>(whose[i])];
                place.placed = true;
                place.x = at[i].x + way.border;
                place.y = at[i].y + way.border;
                place.rotated = at[i].rotated;
                if (place.rotated)
                    std::swap(place.w, place.h);
            }
            out.width = width;
            out.height = height;
            out.scale = scale;
            return true;
        }

        /// The largest scale at `width` x `height`, `least` at least; or 0.
        double largestScale(const AtlasStudyModel &model, const AtlasWay &way, const std::vector<double> &share,
                            int width, int height, double least, AtlasLayout &out)
        {
            // By importance the scale is the least seen texture's: it may go
            // over one (up to where every texture is the game's size).
            double top = 1.0;
            if (way.importance)
                for (double one : share)
                    top = std::max(top, 1.0 / one);
            if (!way.fineScale)
            {
                for (double over : {4.0, 3.0, 2.5, 2.0, 1.5, 1.25})
                {
                    if (over <= top && fit(model, way, share, width, height, over, out))
                        return over;
                }
                for (double scale : kScales)
                {
                    if (scale < least)
                        break;
                    if (fit(model, way, share, width, height, scale, out))
                        return scale;
                }
                return 0;
            }
            if (fit(model, way, share, width, height, top, out))
                return top;
            const double bottom = std::max(least, kScales[sizeof(kScales) / sizeof(kScales[0]) - 1]);
            AtlasLayout low;
            if (!fit(model, way, share, width, height, bottom, low))
                return 0;
            double lo = bottom, hi = top;
            for (int step = 0; step < 14; ++step)
            {
                const double mid = (lo + hi) / 2;
                AtlasLayout trial;
                if (fit(model, way, share, width, height, mid, trial))
                {
                    lo = mid;
                    low = std::move(trial);
                }
                else
                    hi = mid;
            }
            out = std::move(low);
            return lo;
        }

        void markSeen(AtlasStudyTexture &texture, int x, int y, double weight)
        {
            x = std::clamp(x, 0, texture.width - 1);
            y = std::clamp(y, 0, texture.height - 1);
            const std::size_t at = static_cast<std::size_t>(y) * texture.width + x;
            texture.seen[at] = 1;
            texture.weight[at] += static_cast<float>(weight);
        }
    } // namespace

    AtlasWay atlasShelves() { return AtlasWay(); }

    AtlasWay atlasBase()
    {
        AtlasWay way;
        way.name = "base";
        way.border = 2;
        way.align = 8;
        return way;
    }

    AtlasStudyModel atlasStudyModel(const MdlFile &mdl)
    {
        AtlasStudyModel out;
        out.name = mdl.name;
        out.textures.resize(mdl.textures.size());
        for (std::size_t t = 0; t < mdl.textures.size(); ++t)
        {
            const MdlTexture &from = mdl.textures[t];
            AtlasStudyTexture &texture = out.textures[t];
            texture.width = from.width;
            texture.height = from.height;
            texture.picture.width = from.width;
            texture.picture.height = from.height;
            texture.picture.rgba.resize(from.pixels.size() * 4);
            for (std::size_t i = 0; i < from.pixels.size(); ++i)
            {
                for (int c = 0; c < 3; ++c)
                    texture.picture.rgba[i * 4 + c] = brightened(from.palette[from.pixels[i] * 3 + c]);
                texture.picture.rgba[i * 4 + 3] = 255;
            }
            texture.seen.assign(from.pixels.size(), 0);
            texture.weight.assign(from.pixels.size(), 0.0f);
        }

        // How it stands, and which bones are the head's: a bone named for
        // the head (or the jaw, the mouth), the mouth's own, and every bone
        // under one.
        std::vector<std::array<double, 12>> standing(mdl.bones.size(), {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0});
        if (!mdl.sequences.empty())
        {
            std::vector<MdlPose> poses;
            std::string ignored;
            if (mdl.decode(0, poses, ignored))
                mdlBoneMatrices(mdl, poses.data(), standing);
        }
        std::vector<bool> head(mdl.bones.size(), false);
        for (const MdlController &controller : mdl.controllers)
        {
            if (controller.index == 4 && controller.bone >= 0 && controller.bone < static_cast<int>(head.size()))
                head[static_cast<std::size_t>(controller.bone)] = true;
        }
        for (std::size_t b = 0; b < mdl.bones.size(); ++b)
        {
            const std::string name = lower(mdl.bones[b].name);
            if (name.find("head") != std::string::npos || name.find("jaw") != std::string::npos ||
                name.find("mouth") != std::string::npos)
                head[b] = true;
            const int parent = mdl.bones[b].parent;
            if (parent >= 0 && head[static_cast<std::size_t>(parent)])
                head[b] = true;
        }

        // Every family's texture for each mesh.
        const std::size_t families = std::max<std::size_t>(1, mdl.skins.size());
        auto textureOf = [&](std::size_t family, int skinRef)
        {
            if (mdl.skins.empty())
                return skinRef;
            const std::vector<int> &skin = mdl.skins[family];
            return skinRef >= 0 && skinRef < static_cast<int>(skin.size()) ? skin[static_cast<std::size_t>(skinRef)] : -1;
        };

        for (const MdlBodyPart &part : mdl.bodyParts)
        {
            for (const MdlSubModel &sub : part.models)
            {
                for (const MeshTriangle &tri : meshTriangles(sub))
                {
                    if (tri.mesh < 0 || tri.mesh >= static_cast<int>(sub.meshes.size()))
                        continue;
                    Vec p[3];
                    int onHead = 0;
                    bool broken = false;
                    for (int k = 0; k < 3 && !broken; ++k)
                    {
                        const int vertex = tri.c[k].vertex;
                        broken = vertex < 0 || vertex >= static_cast<int>(sub.vertices.size());
                        if (broken)
                            break;
                        const std::size_t bone = sub.vertexBone[static_cast<std::size_t>(vertex)];
                        p[k] = placed(bone < standing.size() ? standing[bone] : standing[0],
                                      sub.vertices[static_cast<std::size_t>(vertex)]);
                        onHead += bone < head.size() && head[bone] ? 1 : 0;
                    }
                    if (broken)
                        continue;
                    const Vec a = {p[1][0] - p[0][0], p[1][1] - p[0][1], p[1][2] - p[0][2]};
                    const Vec b = {p[2][0] - p[0][0], p[2][1] - p[0][1], p[2][2] - p[0][2]};
                    const Vec n = {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
                    const double length = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
                    if (length <= 0)
                        continue;
                    const double area = length / 2;
                    // (A model faces along its x.)
                    const double facing = 1.0 + 0.5 * std::max(0.0, n[0] / length);
                    const double weighed = area * facing * (onHead >= 2 ? 4.0 : 1.0);

                    std::vector<int> done;
                    for (std::size_t family = 0; family < families; ++family)
                    {
                        const int t = textureOf(family, sub.meshes[static_cast<std::size_t>(tri.mesh)].skinRef);
                        if (t < 0 || t >= static_cast<int>(out.textures.size()) ||
                            std::find(done.begin(), done.end(), t) != done.end())
                            continue;
                        done.push_back(t);
                        AtlasStudyTexture &texture = out.textures[static_cast<std::size_t>(t)];
                        if (texture.width <= 0 || texture.height <= 0)
                            continue;
                        texture.importance += weighed;
                        texture.area += area;
                        if (onHead >= 2)
                            texture.headArea += area;
                        // The texels the triangle reaches, as the cook
                        // places a corner: half a texel in.
                        double uv[3][2];
                        for (int k = 0; k < 3; ++k)
                        {
                            uv[k][0] = tri.c[k].s + 0.5;
                            uv[k][1] = tri.c[k].t + 0.5;
                        }
                        const double uvArea = std::fabs(cross2(uv[1][0] - uv[0][0], uv[1][1] - uv[0][1],
                                                               uv[2][0] - uv[0][0], uv[2][1] - uv[0][1])) /
                                              2;
                        const double perTexel = weighed / std::max(uvArea, 1.0);
                        const int x0 = static_cast<int>(std::floor(std::min({uv[0][0], uv[1][0], uv[2][0]})));
                        const int x1 = static_cast<int>(std::floor(std::max({uv[0][0], uv[1][0], uv[2][0]})));
                        const int y0 = static_cast<int>(std::floor(std::min({uv[0][1], uv[1][1], uv[2][1]})));
                        const int y1 = static_cast<int>(std::floor(std::max({uv[0][1], uv[1][1], uv[2][1]})));
                        for (int y = y0; y <= y1; ++y)
                            for (int x = x0; x <= x1; ++x)
                            {
                                bool hit = false;
                                for (int sy = 0; sy < 3 && !hit; ++sy)
                                    for (int sx = 0; sx < 3 && !hit; ++sx)
                                        hit = inside(uv, x + (1 + 2 * sx) / 6.0, y + (1 + 2 * sy) / 6.0);
                                if (hit)
                                    markSeen(texture, x, y, perTexel);
                            }
                        // (A sliver between sample points: along its edges.)
                        for (int k = 0; k < 3; ++k)
                        {
                            const double *from = uv[k], *to = uv[(k + 1) % 3];
                            const double run = std::max(std::fabs(to[0] - from[0]), std::fabs(to[1] - from[1]));
                            const int steps = std::max(1, static_cast<int>(std::ceil(run * 2)));
                            for (int s = 0; s <= steps; ++s)
                            {
                                const double f = static_cast<double>(s) / steps;
                                const int x = static_cast<int>(std::floor(from[0] + (to[0] - from[0]) * f));
                                const int y = static_cast<int>(std::floor(from[1] + (to[1] - from[1]) * f));
                                const std::size_t at = static_cast<std::size_t>(std::clamp(y, 0, texture.height - 1)) *
                                                           texture.width +
                                                       std::clamp(x, 0, texture.width - 1);
                                if (texture.seen[at] == 0)
                                    markSeen(texture, x, y, perTexel);
                            }
                        }
                    }
                }
            }
        }

        for (std::size_t t = 0; t < out.textures.size(); ++t)
        {
            AtlasStudyTexture &texture = out.textures[t];
            texture.seenX0 = texture.width;
            texture.seenY0 = texture.height;
            for (int y = 0; y < texture.height; ++y)
                for (int x = 0; x < texture.width; ++x)
                {
                    if (texture.seen[static_cast<std::size_t>(y) * texture.width + x] == 0)
                        continue;
                    ++texture.seenTexels;
                    texture.seenX0 = std::min(texture.seenX0, x);
                    texture.seenY0 = std::min(texture.seenY0, y);
                    texture.seenX1 = std::max(texture.seenX1, x + 1);
                    texture.seenY1 = std::max(texture.seenY1, y + 1);
                }
            if (texture.seenTexels == 0)
                texture.seenX0 = texture.seenY0 = 0;
            if (texture.flat)
                continue;
            for (std::size_t u = 0; u < t && texture.sameAs < 0; ++u)
            {
                if (out.textures[u].sameAs >= 0 || out.textures[u].flat)
                    continue;
                for (int flip = 0; flip < 4; ++flip)
                {
                    if (samePicture(texture, out.textures[u], flip))
                    {
                        texture.sameAs = static_cast<int>(u);
                        texture.flip = flip;
                        break;
                    }
                }
            }
        }
        return out;
    }

    AtlasLayout atlasLayoutAt(const AtlasStudyModel &model, const AtlasWay &way, int width, int height)
    {
        AtlasLayout out;
        if (largestScale(model, way, shares(model, way), width, height, 0, out) <= 0)
            return AtlasLayout();
        return out;
    }

    AtlasLayout atlasLayout(const AtlasStudyModel &model, const AtlasWay &way, int mostTexels)
    {
        if (model.textures.empty())
            return AtlasLayout();
        const std::vector<double> share = shares(model, way);
        AtlasLayout out;
        // As buildAtlas: from the smallest up, at kAtlasMinScale or better;
        // then from the largest allowed down, at whatever scale fits.
        for (int pass = 0; pass < 2; ++pass)
        {
            for (int n = 0; n < kSizeCount; ++n)
            {
                const int *size = kSizes[pass == 0 ? n : kSizeCount - 1 - n];
                if (size[0] * size[1] > mostTexels && size[0] * size[1] > 32 * 32)
                {
                    if (pass == 0)
                        break;
                    continue;
                }
                if (largestScale(model, way, share, size[0], size[1], pass == 0 ? kAtlasMinScale : 0, out) > 0)
                    return out;
            }
        }
        return AtlasLayout();
    }

    RgbaImage atlasPicture(const AtlasStudyModel &model, const AtlasWay &way, const AtlasLayout &layout)
    {
        RgbaImage atlas;
        atlas.width = layout.width;
        atlas.height = layout.height;
        atlas.rgba.assign(static_cast<std::size_t>(layout.width) * layout.height * 4, 0);
        for (std::size_t t = 0; t < model.textures.size(); ++t)
        {
            const AtlasStudyTexture &texture = model.textures[t];
            const AtlasPlace &place = layout.places[t];
            if (!place.placed)
                continue;
            // Unturned, what it holds at its size.
            const int across = place.rotated ? place.h : place.w, down = place.rotated ? place.w : place.h;
            RgbaImage scaled;
            std::uint64_t sum[3] = {0, 0, 0};
            if (texture.flat)
            {
                for (std::size_t i = 0; i < texture.picture.rgba.size() / 4; ++i)
                    for (int c = 0; c < 3; ++c)
                        sum[c] += texture.picture.rgba[i * 4 + c];
            }
            else
            {
                RgbaImage part;
                part.width = place.sw;
                part.height = place.sh;
                part.rgba.resize(static_cast<std::size_t>(place.sw) * place.sh * 4);
                for (int y = 0; y < place.sh; ++y)
                    std::copy_n(texture.picture.at(place.sx, place.sy + y), place.sw * 4,
                                part.rgba.begin() + static_cast<std::ptrdiff_t>(y) * place.sw * 4);
                scaled = resample(part, across, down);
            }
            const std::size_t pixels = std::max<std::size_t>(1, texture.picture.rgba.size() / 4);
            for (int y = -way.border; y < place.h + way.border; ++y)
                for (int x = -way.border; x < place.w + way.border; ++x)
                {
                    std::uint8_t *to = atlas.at(place.x + x, place.y + y);
                    if (texture.flat)
                    {
                        for (int c = 0; c < 3; ++c)
                            to[c] = static_cast<std::uint8_t>(sum[c] / pixels);
                    }
                    else
                    {
                        const int cx = std::clamp(x, 0, place.w - 1), cy = std::clamp(y, 0, place.h - 1);
                        const std::uint8_t *from = place.rotated ? scaled.at(cy, cx) : scaled.at(cx, cy);
                        to[0] = from[0], to[1] = from[1], to[2] = from[2];
                    }
                    to[3] = 255;
                }
        }
        return atlas;
    }

    RgbaImage halveImage(const RgbaImage &image)
    {
        RgbaImage out;
        out.width = image.width / 2;
        out.height = image.height / 2;
        out.rgba.resize(static_cast<std::size_t>(out.width) * out.height * 4);
        for (int y = 0; y < out.height; ++y)
            for (int x = 0; x < out.width; ++x)
                for (int c = 0; c < 4; ++c)
                {
                    const int sum = image.at(2 * x, 2 * y)[c] + image.at(2 * x + 1, 2 * y)[c] +
                                    image.at(2 * x, 2 * y + 1)[c] + image.at(2 * x + 1, 2 * y + 1)[c];
                    out.at(x, y)[c] = static_cast<std::uint8_t>((sum + 2) / 4);
                }
        return out;
    }

    double AtlasScore::psnr() const
    {
        if (samples <= 0)
            return 0;
        if (error <= 0)
            return 99.0;
        return 10.0 * std::log10(255.0 * 255.0 / (error / samples));
    }

    double AtlasScore::weightedPsnr() const
    {
        if (weightedSamples <= 0)
            return 0;
        if (weightedError <= 0)
            return 99.0;
        return 10.0 * std::log10(255.0 * 255.0 / (weightedError / weightedSamples));
    }

    void AtlasScore::add(const AtlasScore &other)
    {
        error += other.error;
        samples += other.samples;
        weightedError += other.weightedError;
        weightedSamples += other.weightedSamples;
    }

    AtlasScore atlasScore(const AtlasStudyModel &model, const AtlasLayout &layout, const RgbaImage &shown,
                          int shrink)
    {
        AtlasScore score;
        for (std::size_t t = 0; t < model.textures.size(); ++t)
        {
            const AtlasStudyTexture &texture = model.textures[t];
            if (texture.flat || texture.seenTexels == 0)
                continue;
            const bool merged = !layout.places[t].placed && texture.sameAs >= 0;
            const AtlasPlace &place = layout.places[merged ? static_cast<std::size_t>(texture.sameAs) : t];
            const int flip = merged ? texture.flip : 0;
            for (int y = 0; y < texture.height; ++y)
                for (int x = 0; x < texture.width; ++x)
                {
                    const std::size_t at = static_cast<std::size_t>(y) * texture.width + x;
                    if (texture.seen[at] == 0)
                        continue;
                    double error = 3 * 255.0 * 255.0; // not in the atlas at all
                    if (place.placed)
                    {
                        const int fx = (flip & 1) ? texture.width - 1 - x : x;
                        const int fy = (flip & 2) ? texture.height - 1 - y : y;
                        const double u = std::clamp((fx + 0.5 - place.sx) / place.sw, 0.0, 0.999999);
                        const double v = std::clamp((fy + 0.5 - place.sy) / place.sh, 0.0, 0.999999);
                        const double ax = place.x + (place.rotated ? v : u) * place.w;
                        const double ay = place.y + (place.rotated ? u : v) * place.h;
                        const int tx = std::clamp(static_cast<int>(std::floor(ax / shrink)), 0, shown.width - 1);
                        const int ty = std::clamp(static_cast<int>(std::floor(ay / shrink)), 0, shown.height - 1);
                        const std::uint8_t *p = shown.at(tx, ty), *q = texture.picture.at(x, y);
                        error = 0;
                        for (int c = 0; c < 3; ++c)
                        {
                            const double d = static_cast<double>(p[c]) - q[c];
                            error += d * d;
                        }
                    }
                    score.error += error;
                    score.samples += 3;
                    score.weightedError += error * texture.weight[at];
                    score.weightedSamples += 3 * texture.weight[at];
                }
        }
        return score;
    }

    double atlasKept(const AtlasStudyModel &model, const AtlasLayout &layout)
    {
        double kept = 0;
        for (std::size_t t = 0; t < model.textures.size(); ++t)
        {
            const AtlasStudyTexture &texture = model.textures[t];
            if (texture.flat || texture.seenTexels == 0)
                continue;
            const bool merged = !layout.places[t].placed && texture.sameAs >= 0;
            const AtlasPlace &place = layout.places[merged ? static_cast<std::size_t>(texture.sameAs) : t];
            if (!place.placed || place.sw <= 0 || place.sh <= 0)
                continue;
            const double share = static_cast<double>(place.w) * place.h / (static_cast<double>(place.sw) * place.sh);
            kept += texture.seenTexels * std::min(1.0, share);
        }
        return kept;
    }

    double atlasUsed(const AtlasLayout &layout)
    {
        double used = 0;
        for (const AtlasPlace &place : layout.places)
        {
            if (place.placed)
                used += static_cast<double>(place.w) * place.h;
        }
        return used;
    }

    double atlasUnseen(const AtlasStudyModel &model, const AtlasLayout &layout)
    {
        double unseen = 0;
        for (std::size_t t = 0; t < model.textures.size(); ++t)
        {
            const AtlasStudyTexture &texture = model.textures[t];
            const AtlasPlace &place = layout.places[t];
            if (!place.placed || texture.flat || place.sw <= 0 || place.sh <= 0)
                continue;
            // (Seen through a texture merged with this one counts as seen.)
            std::vector<std::uint8_t> seen = texture.seen;
            for (const AtlasStudyTexture &other : model.textures)
            {
                if (&other == &texture || other.sameAs != static_cast<int>(t))
                    continue;
                for (int y = 0; y < texture.height; ++y)
                    for (int x = 0; x < texture.width; ++x)
                    {
                        const int fx = (other.flip & 1) ? texture.width - 1 - x : x;
                        const int fy = (other.flip & 2) ? texture.height - 1 - y : y;
                        if (other.seen[static_cast<std::size_t>(y) * texture.width + x] != 0)
                            seen[static_cast<std::size_t>(fy) * texture.width + fx] = 1;
                    }
            }
            int count = 0;
            for (int y = place.sy; y < place.sy + place.sh; ++y)
                for (int x = place.sx; x < place.sx + place.sw; ++x)
                    count += seen[static_cast<std::size_t>(y) * texture.width + x] == 0 ? 1 : 0;
            unseen += count * static_cast<double>(place.w) * place.h / (static_cast<double>(place.sw) * place.sh);
        }
        return unseen;
    }
} // namespace hlds
