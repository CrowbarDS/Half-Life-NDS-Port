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

        /// The textures at `scale` in `width` x `height`, or false; those
        /// `onHead` marks at twice it, up to their own size.
        bool fit(const std::vector<MdlTexture> &textures, int width, int height, int scale,
                 std::vector<AtlasRect> &rects, const std::vector<bool> *onHead)
        {
            std::vector<Box> boxes(textures.size());
            rects.assign(textures.size(), AtlasRect());
            constexpr int mask = kAtlasAlign - 1;
            for (std::size_t t = 0; t < textures.size(); ++t)
            {
                AtlasRect &rect = rects[t];
                rect.flat = (textures[t].flags & kMdlTextureChrome) != 0;
                const int own = onHead != nullptr && t < onHead->size() && (*onHead)[t]
                                    ? std::min(kAtlasScaleOne, 2 * scale)
                                    : scale;
                rect.w = rect.flat ? 4 : scaled(textures[t].width, own);
                rect.h = rect.flat ? 4 : scaled(textures[t].height, own);
                boxes[t] = {(rect.w + 2 * kAtlasBorder + mask) & ~mask, (rect.h + 2 * kAtlasBorder + mask) & ~mask};
            }
            std::vector<Spot> at;
            if (!pack(boxes, width, height, at))
                return false;
            for (std::size_t t = 0; t < textures.size(); ++t)
            {
                AtlasRect &rect = rects[t];
                rect.x = at[t].x + kAtlasBorder;
                rect.y = at[t].y + kAtlasBorder;
                rect.rotated = at[t].rotated;
                if (rect.rotated)
                    std::swap(rect.w, rect.h);
            }
            return true;
        }

        /// The largest scale from `least` up that fits `width` x `height`,
        /// found by halving the gap; 0 if `least` does not.
        int largestScale(const std::vector<MdlTexture> &textures, int width, int height, int least,
                         std::vector<AtlasRect> &rects, const std::vector<bool> *onHead)
        {
            if (fit(textures, width, height, kAtlasScaleOne, rects, onHead))
                return kAtlasScaleOne;
            std::vector<AtlasRect> low;
            if (!fit(textures, width, height, least, low, onHead))
                return 0;
            int fits = least, fails = kAtlasScaleOne;
            std::vector<AtlasRect> trial;
            while (fails - fits > 1)
            {
                const int middle = (fits + fails) / 2;
                if (fit(textures, width, height, middle, trial, onHead))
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
        if (!rect.flat && width > 0 && height > 0)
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

        atlas.width = width;
        atlas.height = height;
        atlas.rgba.assign(static_cast<std::size_t>(width) * height * 4, 0);
        for (std::size_t t = 0; t < textures.size(); ++t)
        {
            const MdlTexture &texture = textures[t];
            const AtlasRect &rect = rects[t];
            RgbaImage source;
            source.width = texture.width;
            source.height = texture.height;
            source.rgba.resize(texture.pixels.size() * 4);
            std::uint64_t sum[3] = {0, 0, 0};
            for (std::size_t i = 0; i < texture.pixels.size(); ++i)
            {
                for (int c = 0; c < 3; ++c)
                {
                    source.rgba[i * 4 + c] = brightened(texture.palette[texture.pixels[i] * 3 + c]);
                    sum[c] += source.rgba[i * 4 + c];
                }
                source.rgba[i * 4 + 3] = 255;
            }
            // Upright, what it holds at its size.
            const int across = rect.rotated ? rect.h : rect.w, down = rect.rotated ? rect.w : rect.h;
            const RgbaImage made = rect.flat ? RgbaImage() : resampleExact(source, across, down);
            const std::uint64_t pixels = std::max<std::uint64_t>(1, texture.pixels.size());
            for (int y = -kAtlasBorder; y < rect.h + kAtlasBorder; ++y)
            {
                for (int x = -kAtlasBorder; x < rect.w + kAtlasBorder; ++x)
                {
                    std::uint8_t *to = atlas.at(rect.x + x, rect.y + y);
                    if (rect.flat)
                    {
                        // Chrome is a reflection the DS does not do: its
                        // average colour stands in.
                        for (int c = 0; c < 3; ++c)
                            to[c] = static_cast<std::uint8_t>(sum[c] / pixels);
                    }
                    else
                    {
                        const int cx = std::clamp(x, 0, rect.w - 1), cy = std::clamp(y, 0, rect.h - 1);
                        const std::uint8_t *from = rect.rotated ? made.at(cy, cx) : made.at(cx, cy);
                        to[0] = from[0], to[1] = from[1], to[2] = from[2];
                    }
                    to[3] = 255;
                }
            }
        }
    }
} // namespace hlds
