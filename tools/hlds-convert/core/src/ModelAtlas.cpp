#include "hlds/ModelAtlas.hpp"

#include <algorithm>
#include <cstdint>

namespace hlds
{
    namespace
    {
        constexpr int kSizes[][2] = {{32, 32}, {64, 32}, {64, 64}, {128, 64}, {128, 128}, {256, 128}, {256, 256}};
        constexpr int kSizeCount = static_cast<int>(sizeof(kSizes) / sizeof(kSizes[0]));

        struct Box
        {
            int w = 0, h = 0; ///< border and rounding included
        };
        struct Spot
        {
            int x = 0, y = 0;
            bool rotated = false;
        };
        struct Free
        {
            int x, y, w, h;
        };

        /// `n / d` to the nearest, a half away from nought (d > 0).
        std::int64_t nearest(std::int64_t n, std::int64_t d)
        {
            return n >= 0 ? (2 * n + d) / (2 * d) : -((-2 * n + d) / (2 * d));
        }

        int scaled(int size, int scale)
        {
            return std::max(4, static_cast<int>(nearest(static_cast<std::int64_t>(size) * scale, kAtlasScaleOne)));
        }

        /// Free rectangles, the best short side fit. Every choice is by a
        /// full order: boxes the longest side first, then the largest, the
        /// widest, the first; a place by what it leaves on its short side,
        /// then its long side, then the highest, the leftmost, upright before
        /// on its side.
        bool pack(const std::vector<Box> &boxes, int width, int height, std::vector<Spot> &at)
        {
            at.assign(boxes.size(), Spot());
            std::vector<int> order(boxes.size());
            for (std::size_t i = 0; i < order.size(); ++i)
                order[i] = static_cast<int>(i);
            std::sort(order.begin(), order.end(),
                      [&](int a, int b)
                      {
                          const Box &p = boxes[static_cast<std::size_t>(a)], &q = boxes[static_cast<std::size_t>(b)];
                          const int sp = std::max(p.w, p.h), sq = std::max(q.w, q.h);
                          if (sp != sq)
                              return sp > sq;
                          if (p.w * p.h != q.w * q.h)
                              return p.w * p.h > q.w * q.h;
                          if (p.w != q.w)
                              return p.w > q.w;
                          return a < b;
                      });
            std::vector<Free> free = {{0, 0, width, height}};
            std::vector<Free> next;
            for (int i : order)
            {
                const Box &box = boxes[static_cast<std::size_t>(i)];
                bool found = false;
                int bestShort = 0, bestLong = 0;
                Free best = {0, 0, 0, 0};
                bool bestRotated = false;
                for (const Free &f : free)
                {
                    for (int turn = 0; turn < (box.w == box.h ? 1 : 2); ++turn)
                    {
                        const int w = turn ? box.h : box.w, h = turn ? box.w : box.h;
                        if (w > f.w || h > f.h)
                            continue;
                        const int shortSide = std::min(f.w - w, f.h - h), longSide = std::max(f.w - w, f.h - h);
                        const bool better =
                            !found || shortSide < bestShort ||
                            (shortSide == bestShort &&
                             (longSide < bestLong ||
                              (longSide == bestLong &&
                               (f.y < best.y || (f.y == best.y && (f.x < best.x || (f.x == best.x && turn == 0 &&
                                                                                       bestRotated)))))));
                        if (better)
                        {
                            found = true;
                            bestShort = shortSide;
                            bestLong = longSide;
                            best = {f.x, f.y, w, h};
                            bestRotated = turn != 0;
                        }
                    }
                }
                if (!found)
                    return false;
                at[static_cast<std::size_t>(i)] = {best.x, best.y, bestRotated};
                // Each free rectangle it overlaps is split in up to four round
                // it; then any inside another goes (of two the same, the
                // later).
                next.clear();
                for (const Free &f : free)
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
                        const Free &p = next[a], &q = next[b];
                        const bool in = p.x >= q.x && p.y >= q.y && p.x + p.w <= q.x + q.w && p.y + p.h <= q.y + q.h;
                        const bool same = p.x == q.x && p.y == q.y && p.w == q.w && p.h == q.h;
                        within = in && (!same || b < a);
                    }
                    if (!within)
                        free.push_back(next[a]);
                }
            }
            return true;
        }

        /// The textures each at its own scale (`scales`, 1024ths; 0: not
        /// placed) in `width` x `height`, or false.
        bool fitScales(const std::vector<MdlTexture> &textures, int width, int height, const std::vector<int> &scales,
                       std::vector<AtlasRect> &rects)
        {
            std::vector<Box> boxes;
            std::vector<std::size_t> which;
            rects.assign(textures.size(), AtlasRect());
            constexpr int mask = kAtlasAlign - 1;
            for (std::size_t t = 0; t < textures.size(); ++t)
            {
                if (scales[t] <= 0)
                    continue;
                AtlasRect &rect = rects[t];
                rect.w = scaled(textures[t].width, scales[t]);
                rect.h = scaled(textures[t].height, scales[t]);
                boxes.push_back({(rect.w + 2 * kAtlasBorder + mask) & ~mask, (rect.h + 2 * kAtlasBorder + mask) & ~mask});
                which.push_back(t);
            }
            std::vector<Spot> at;
            if (!pack(boxes, width, height, at))
                return false;
            for (std::size_t i = 0; i < which.size(); ++i)
            {
                AtlasRect &rect = rects[which[i]];
                rect.x = at[i].x + kAtlasBorder;
                rect.y = at[i].y + kAtlasBorder;
                rect.rotated = at[i].rotated;
                if (rect.rotated)
                    std::swap(rect.w, rect.h);
            }
            return true;
        }

        /// The one scale's: `scale` for each texture `used` holds (all, if
        /// null), twice it (up to their own size) for those `onHead` marks.
        std::vector<int> oneScale(std::size_t count, int scale, const std::vector<bool> *onHead,
                                  const std::vector<bool> *used)
        {
            std::vector<int> scales(count, 0);
            for (std::size_t t = 0; t < count; ++t)
            {
                if (used != nullptr && (t >= used->size() || !(*used)[t]))
                    continue;
                scales[t] = onHead != nullptr && t < onHead->size() && (*onHead)[t] ? std::min(kAtlasScaleOne, 2 * scale)
                                                                                     : scale;
            }
            return scales;
        }

        /// The textures at `scale` in `width` x `height`, or false; those
        /// `onHead` marks at twice it, up to their own size.
        bool fit(const std::vector<MdlTexture> &textures, int width, int height, int scale,
                 std::vector<AtlasRect> &rects, const std::vector<bool> *onHead, const std::vector<bool> *used = nullptr)
        {
            return fitScales(textures, width, height, oneScale(textures.size(), scale, onHead, used), rects);
        }

        /// The largest scale from `least` up that fits `width` x `height`,
        /// found by halving the gap; 0 if `least` does not.
        int largestScale(const std::vector<MdlTexture> &textures, int width, int height, int least,
                         std::vector<AtlasRect> &rects, const std::vector<bool> *onHead,
                         const std::vector<bool> *used = nullptr)
        {
            if (fit(textures, width, height, kAtlasScaleOne, rects, onHead, used))
                return kAtlasScaleOne;
            std::vector<AtlasRect> low;
            if (!fit(textures, width, height, least, low, onHead, used))
                return 0;
            int fits = least, fails = kAtlasScaleOne;
            std::vector<AtlasRect> trial;
            while (fails - fits > 1)
            {
                const int middle = (fits + fails) / 2;
                if (fit(textures, width, height, middle, trial, onHead, used))
                {
                    fits = middle;
                    low.swap(trial);
                }
                else
                    fails = middle;
            }
            rects.swap(low);
            return fits;
        }

        // ---- the density share

        /// Each texture's scale at `level` (texels a unit, in 1024ths): its
        /// own `q` (atlasRoot((area2 << 13) / seen): 2048 times the units a
        /// texel of the game's covers, one way) times the level, twice for
        /// one on the head; an eighth of its size at least, its own at most.
        std::vector<int> densityScales(const std::vector<std::uint64_t> &q, int level, const std::vector<bool> *onHead,
                                       const std::vector<bool> *used)
        {
            std::vector<int> scales(q.size(), 0);
            for (std::size_t t = 0; t < q.size(); ++t)
            {
                if (used != nullptr && (t >= used->size() || !(*used)[t]))
                    continue;
                const std::int64_t twice = onHead != nullptr && t < onHead->size() && (*onHead)[t] ? 2 : 1;
                const std::int64_t s = nearest(static_cast<std::int64_t>(level) * twice * static_cast<std::int64_t>(q[t]),
                                               2048);
                scales[t] = static_cast<int>(std::clamp<std::int64_t>(s, kAtlasScaleLeast / 4, kAtlasScaleOne));
            }
            return scales;
        }

        /// The texels a unit of the body (what is not on the head) the
        /// scales give, weighed by area: what the one scale and the density
        /// share are held against each other by (both with the same
        /// textures, so the sum alone).
        std::uint64_t bodyScore(const std::vector<int> &scales, const std::vector<std::uint64_t> &weight,
                                const std::vector<bool> *onHead)
        {
            std::uint64_t sum = 0;
            for (std::size_t t = 0; t < scales.size(); ++t)
            {
                if (scales[t] <= 0 || (onHead != nullptr && t < onHead->size() && (*onHead)[t]))
                    continue;
                sum += weight[t] * static_cast<std::uint64_t>(scales[t]);
            }
            return sum;
        }
    } // namespace

    RgbaImage resampleExact(const RgbaImage &image, int width, int height)
    {
        RgbaImage out;
        out.width = width;
        out.height = height;
        out.rgba.assign(static_cast<std::size_t>(width) * height * 4, 0);
        if (image.width <= 0 || image.height <= 0 || width <= 0 || height <= 0)
            return out;
        // In units where a source pixel is `width` across (and `height`
        // down) and a pixel made is the source's width (height): every edge
        // is a whole number.
        const std::int64_t sw = image.width, sh = image.height;
        for (int y = 0; y < height; ++y)
        {
            const std::int64_t y0 = y * sh, y1 = (y + 1) * sh;
            for (int x = 0; x < width; ++x)
            {
                const std::int64_t x0 = x * sw, x1 = (x + 1) * sw;
                std::int64_t sum[3] = {0, 0, 0}, opaque = 0, total = 0;
                for (std::int64_t v = y0 / height; v * height < y1 && v < sh; ++v)
                {
                    const std::int64_t wy = std::min(y1, (v + 1) * height) - std::max(y0, v * height);
                    for (std::int64_t u = x0 / width; u * width < x1 && u < sw; ++u)
                    {
                        const std::int64_t wx = std::min(x1, (u + 1) * width) - std::max(x0, u * width);
                        const std::int64_t weight = wx * wy;
                        if (weight <= 0)
                            continue;
                        const std::uint8_t *p = image.at(static_cast<int>(u), static_cast<int>(v));
                        total += weight;
                        if (p[3] == 0)
                            continue;
                        opaque += weight;
                        for (int c = 0; c < 3; ++c)
                            sum[c] += p[c] * weight;
                    }
                }
                std::uint8_t *to = out.at(x, y);
                if (opaque > 0 && 2 * opaque >= total)
                {
                    for (int c = 0; c < 3; ++c)
                        to[c] = static_cast<std::uint8_t>(nearest(sum[c], opaque));
                    to[3] = 255;
                }
            }
        }
        return out;
    }

    void atlasTexCoord(const AtlasRect &rect, int width, int height, int s, int t, std::int16_t &s16,
                       std::int16_t &t16)
    {
        std::int64_t u = 16 * rect.x + 8 * rect.w, v = 16 * rect.y + 8 * rect.h;
        if (width > 0 && height > 0)
        {
            // (s + 1/2) / width of the way across, times 16 a texel.
            const std::int64_t across = 2 * static_cast<std::int64_t>(s) + 1, down = 2 * static_cast<std::int64_t>(t) + 1;
            if (rect.rotated)
            {
                u = 16 * rect.x + nearest(down * rect.w * 8, height);
                v = 16 * rect.y + nearest(across * rect.h * 8, width);
            }
            else
            {
                u = 16 * rect.x + nearest(across * rect.w * 8, width);
                v = 16 * rect.y + nearest(down * rect.h * 8, height);
            }
        }
        s16 = static_cast<std::int16_t>(std::clamp<std::int64_t>(u, -32768, 32767));
        t16 = static_cast<std::int16_t>(std::clamp<std::int64_t>(v, -32768, 32767));
    }

    namespace
    {
        /// The atlas drawn: each texture `used` holds (all, if null) at its
        /// rect, its border its own edge again.
        void paint(const std::vector<MdlTexture> &textures, const std::vector<AtlasRect> &rects,
                   const std::vector<bool> *used, int width, int height, RgbaImage &atlas)
        {
            atlas.width = width;
            atlas.height = height;
            atlas.rgba.assign(static_cast<std::size_t>(width) * height * 4, 0);
            for (std::size_t t = 0; t < textures.size(); ++t)
            {
                if (used != nullptr && (t >= used->size() || !(*used)[t]))
                    continue;
                const MdlTexture &texture = textures[t];
                const AtlasRect &rect = rects[t];
                RgbaImage source;
                source.width = texture.width;
                source.height = texture.height;
                source.rgba.resize(texture.pixels.size() * 4);
                for (std::size_t i = 0; i < texture.pixels.size(); ++i)
                {
                    for (int c = 0; c < 3; ++c)
                        source.rgba[i * 4 + c] = brightened(texture.palette[texture.pixels[i] * 3 + c]);
                    source.rgba[i * 4 + 3] = 255;
                }
                // Upright, what it holds at its size.
                const int across = rect.rotated ? rect.h : rect.w, down = rect.rotated ? rect.w : rect.h;
                const RgbaImage made = resampleExact(source, across, down);
                for (int y = -kAtlasBorder; y < rect.h + kAtlasBorder; ++y)
                {
                    for (int x = -kAtlasBorder; x < rect.w + kAtlasBorder; ++x)
                    {
                        std::uint8_t *to = atlas.at(rect.x + x, rect.y + y);
                        const int cx = std::clamp(x, 0, rect.w - 1), cy = std::clamp(y, 0, rect.h - 1);
                        const std::uint8_t *from = rect.rotated ? made.at(cy, cx) : made.at(cx, cy);
                        to[0] = from[0], to[1] = from[1], to[2] = from[2];
                        to[3] = 255;
                    }
                }
            }
        }
    } // namespace

    void buildModelAtlas(const std::vector<MdlTexture> &textures, RgbaImage &atlas, std::vector<AtlasRect> &rects,
                         int mostTexels, int *scale, const std::vector<bool> *onHead)
    {
        atlas = RgbaImage();
        rects.assign(textures.size(), AtlasRect());
        if (scale != nullptr)
            *scale = 0;
        if (textures.empty())
            return;
        // The smallest atlas that holds them at kAtlasScaleEnough or more;
        // none, the largest allowed at whatever scale fits; none even at an
        // eighth, the smallest past the allowance that holds them at an
        // eighth (w_desert_eagle's one texture, 504 wide, in a w_ model's
        // 64 x 64) rather than no skin.
        int width = 0, height = 0, chosen = 0;
        for (int pass = 0; pass < 3 && chosen == 0; ++pass)
        {
            for (int n = 0; n < kSizeCount && chosen == 0; ++n)
            {
                const int *size = kSizes[pass == 1 ? kSizeCount - 1 - n : n];
                // (The smallest is always allowed.)
                if (pass < 2 && size[0] * size[1] > mostTexels && size[0] * size[1] > 32 * 32)
                {
                    if (pass == 0)
                        break;
                    continue;
                }
                chosen = largestScale(textures, size[0], size[1], pass == 0 ? kAtlasScaleEnough : kAtlasScaleLeast,
                                      rects, onHead);
                width = size[0];
                height = size[1];
            }
        }
        if (chosen == 0)
        {
            rects.assign(textures.size(), AtlasRect());
            return; // more textures than fit at an eighth in 256 x 256: the model goes untextured
        }
        if (scale != nullptr)
            *scale = chosen;

        paint(textures, rects, nullptr, width, height, atlas);
    }

    std::uint64_t atlasRoot(std::uint64_t v)
    {
        std::uint64_t r = 0;
        for (std::uint64_t bit = std::uint64_t{1} << 31; bit != 0; bit >>= 1)
        {
            const std::uint64_t t = r | bit;
            if (t * t <= v)
                r = t;
        }
        return r;
    }

    std::vector<std::pair<int, int>> modelAtlasSizes(bool between)
    {
        std::vector<std::pair<int, int>> sizes;
        for (const auto &size : kSizes)
            sizes.emplace_back(size[0], size[1]);
        if (between)
        {
            sizes.emplace_back(128, 96);
            sizes.emplace_back(256, 96);
            sizes.emplace_back(256, 192);
        }
        std::sort(sizes.begin(), sizes.end(),
                  [](const std::pair<int, int> &a, const std::pair<int, int> &b)
                  {
                      const int ta = a.first * a.second, tb = b.first * b.second;
                      return ta != tb ? ta < tb : a.first < b.first;
                  });
        return sizes;
    }

    void buildModelAtlas(const std::vector<MdlTexture> &textures, RgbaImage &atlas, std::vector<AtlasRect> &rects,
                         int mostTexels, int *scale, const std::vector<bool> *onHead, const AtlasChoice &choice)
    {
        if (choice.used == nullptr && choice.density == nullptr && !choice.between && choice.width == 0)
        {
            buildModelAtlas(textures, atlas, rects, mostTexels, scale, onHead);
            return;
        }
        atlas = RgbaImage();
        rects.assign(textures.size(), AtlasRect());
        if (scale != nullptr)
            *scale = 0;
        const std::vector<bool> *used = choice.used;
        bool any = false;
        for (std::size_t t = 0; t < textures.size(); ++t)
            any = any || used == nullptr || (t < used->size() && (*used)[t]);
        if (!any)
            return;
        // Its size: the one asked for, where the textures fit it at an
        // eighth; otherwise chosen as for all (the smallest of the powers of
        // two that holds them at three quarters), but where none does, the
        // largest allowed of all the sizes `between` gives.
        int width = 0, height = 0, chosen = 0;
        if (choice.width != 0)
        {
            width = choice.width;
            height = choice.height;
            chosen = largestScale(textures, width, height, kAtlasScaleLeast, rects, onHead, used);
        }
        if (chosen == 0)
        {
            const std::vector<std::pair<int, int>> powers = modelAtlasSizes(false), all = modelAtlasSizes(choice.between);
            for (int pass = 0; pass < 3 && chosen == 0; ++pass)
            {
                const std::vector<std::pair<int, int>> &sizes = pass == 0 ? powers : all;
                const int count = static_cast<int>(sizes.size());
                for (int n = 0; n < count && chosen == 0; ++n)
                {
                    const std::pair<int, int> &size = sizes[static_cast<std::size_t>(pass == 1 ? count - 1 - n : n)];
                    if (pass < 2 && size.first * size.second > mostTexels && size.first * size.second > 32 * 32)
                    {
                        if (pass == 0)
                            break;
                        continue;
                    }
                    chosen = largestScale(textures, size.first, size.second,
                                          pass == 0 ? kAtlasScaleEnough : kAtlasScaleLeast, rects, onHead, used);
                    width = size.first;
                    height = size.second;
                }
            }
        }
        if (chosen == 0)
        {
            rects.assign(textures.size(), AtlasRect());
            return;
        }
        int result = chosen;
        // The density share, at that size, where it gives the body more.
        // (Each texture's q from what it covers; one that covers nothing a
        // pose keeps -- all its triangles across a joint -- the middle q of
        // the rest.)
        if (choice.density != nullptr && choice.density->size() == textures.size())
        {
            const std::vector<AtlasDensity> &d = *choice.density;
            std::vector<std::uint64_t> q(textures.size(), 0), weight(textures.size(), 0), known;
            for (std::size_t t = 0; t < textures.size(); ++t)
            {
                if ((used != nullptr && !(*used)[t]) || d[t].seen == 0 || d[t].area2 == 0)
                    continue;
                q[t] = std::max<std::uint64_t>(1, atlasRoot((d[t].area2 << 13) / d[t].seen));
                weight[t] = atlasRoot(d[t].seen * d[t].area2);
                known.push_back(q[t]);
            }
            if (!known.empty())
            {
                std::sort(known.begin(), known.end());
                const std::uint64_t middle = known[(known.size() - 1) / 2];
                for (std::size_t t = 0; t < textures.size(); ++t)
                {
                    if ((used == nullptr || (*used)[t]) && q[t] == 0)
                        q[t] = middle;
                }
                // The largest level that fits, found by halving the gap.
                constexpr int kLeastLevel = 16, kMostLevel = 1 << 20;
                std::vector<AtlasRect> best, trial;
                int fits = 0;
                if (fitScales(textures, width, height, densityScales(q, kLeastLevel, onHead, used), best))
                {
                    fits = kLeastLevel;
                    int fails = kMostLevel;
                    if (fitScales(textures, width, height, densityScales(q, kMostLevel, onHead, used), trial))
                    {
                        fits = kMostLevel;
                        best.swap(trial);
                    }
                    while (fails - fits > 1)
                    {
                        const int middleLevel = fits + (fails - fits) / 2;
                        if (fitScales(textures, width, height, densityScales(q, middleLevel, onHead, used), trial))
                        {
                            fits = middleLevel;
                            best.swap(trial);
                        }
                        else
                            fails = middleLevel;
                    }
                }
                if (fits != 0 && bodyScore(densityScales(q, fits, onHead, used), weight, onHead) >
                                     bodyScore(oneScale(textures.size(), chosen, onHead, used), weight, onHead))
                {
                    rects.swap(best);
                    result = -fits;
                }
            }
        }
        if (scale != nullptr)
            *scale = result;
        paint(textures, rects, used, width, height, atlas);
    }
} // namespace hlds
