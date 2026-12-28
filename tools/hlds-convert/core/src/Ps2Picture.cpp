#include "hlds/Ps2Picture.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <unordered_map>

namespace hlds
{
    namespace
    {
        constexpr std::size_t kHead = 32, kClut = 1024;

        int le16(const std::uint8_t *p)
        {
            return p[0] | p[1] << 8;
        }
        std::uint32_t le32(const std::uint8_t *p)
        {
            return static_cast<std::uint32_t>(p[0]) | static_cast<std::uint32_t>(p[1]) << 8 |
                   static_cast<std::uint32_t>(p[2]) << 16 | static_cast<std::uint32_t>(p[3]) << 24;
        }
        void put16(std::vector<std::uint8_t> &out, int v)
        {
            out.push_back(static_cast<std::uint8_t>(v));
            out.push_back(static_cast<std::uint8_t>(v >> 8));
        }
        void put32(std::vector<std::uint8_t> &out, std::uint32_t v)
        {
            for (int b = 0; b < 4; ++b)
                out.push_back(static_cast<std::uint8_t>(v >> (8 * b)));
        }
        void set32(std::vector<std::uint8_t> &out, std::size_t at, std::uint32_t v)
        {
            for (int b = 0; b < 4; ++b)
                out[at + b] = static_cast<std::uint8_t>(v >> (8 * b));
        }
        std::string text(const std::uint8_t *p, std::size_t most)
        {
            std::size_t n = 0;
            while (n < most && p[n] != 0)
                ++n;
            return std::string(reinterpret_cast<const char *>(p), n);
        }
        bool sizeOk(int w, int h)
        {
            return w > 0 && h > 0 && w <= 1024 && h <= 1024;
        }

        /// The entry of `palette` nearest to a colour, of the first `count`.
        int nearest(const std::array<std::uint8_t, 768> &palette, int count, int r, int g, int b)
        {
            int best = 0, bestFar = 1 << 30;
            for (int i = 0; i < count; ++i)
            {
                const int dr = palette[3 * i] - r, dg = palette[3 * i + 1] - g, db = palette[3 * i + 2] - b;
                const int far = dr * dr + dg * dg + db * db;
                if (far < bestFar)
                {
                    bestFar = far;
                    best = i;
                }
            }
            return best;
        }
    } // namespace

    void ps2Palette(const std::uint8_t *clut, Ps2Picture &out, bool whole)
    {
        for (int i = 0; i < 256; ++i)
        {
            const std::uint8_t *entry = clut + 4 * ps2PaletteEntry(i);
            for (int c = 0; c < 3; ++c)
                out.palette[3 * i + c] = whole ? entry[c] : ps2Strength(entry[c]);
            out.alpha[i] = ps2Strength(entry[3]);
        }
    }

    std::vector<std::uint8_t> ps2Shown(const Ps2Picture &picture, bool wraps, bool masked)
    {
        const int w = picture.width, h = picture.height, W = picture.shownWidth, H = picture.shownHeight;
        if (w == W && h == H)
            return picture.pixels;
        std::vector<std::uint8_t> out(static_cast<std::size_t>(W) * H);
        const auto texel = [&](int x, int y)
        {
            x = wraps ? (x + w) % w : std::clamp(x, 0, w - 1);
            y = wraps ? (y + h) % h : std::clamp(y, 0, h - 1);
            return picture.pixels[static_cast<std::size_t>(y) * w + x];
        };
        const int colours = masked ? 255 : 256;
        std::unordered_map<std::uint32_t, std::uint8_t> known;
        for (int y = 0; y < H; ++y)
        {
            // (Whole numbers, so that every system makes the same file: how
            // far into the kept picture, in 2H ths, from its texels' middles.)
            const int fy = (2 * y + 1) * h - H, y0 = fy < 0 ? -1 : fy / (2 * H), ty = fy - y0 * 2 * H;
            for (int x = 0; x < W; ++x)
            {
                const int fx = (2 * x + 1) * w - W, x0 = fx < 0 ? -1 : fx / (2 * W), tx = fx - x0 * 2 * W;
                const std::uint8_t four[4] = {texel(x0, y0), texel(x0 + 1, y0), texel(x0, y0 + 1), texel(x0 + 1, y0 + 1)};
                const std::int64_t part[4] = {static_cast<std::int64_t>(2 * W - tx) * (2 * H - ty),
                                              static_cast<std::int64_t>(tx) * (2 * H - ty),
                                              static_cast<std::int64_t>(2 * W - tx) * ty, static_cast<std::int64_t>(tx) * ty};
                const std::int64_t whole = static_cast<std::int64_t>(4) * W * H;
                std::int64_t sum[3] = {0, 0, 0}, solid = 0;
                for (int k = 0; k < 4; ++k)
                {
                    if (masked && four[k] == 255)
                        continue;
                    solid += part[k];
                    for (int c = 0; c < 3; ++c)
                        sum[c] += part[k] * picture.palette[3 * four[k] + c];
                }
                std::uint8_t &to = out[static_cast<std::size_t>(y) * W + x];
                if (solid * 2 < whole)
                {
                    to = 255;
                    continue;
                }
                const int r = static_cast<int>((sum[0] + solid / 2) / solid), g = static_cast<int>((sum[1] + solid / 2) / solid),
                          b = static_cast<int>((sum[2] + solid / 2) / solid);
                const auto [at, fresh] = known.try_emplace(static_cast<std::uint32_t>(r << 16 | g << 8 | b), std::uint8_t{0});
                if (fresh)
                    at->second = static_cast<std::uint8_t>(nearest(picture.palette, colours, r, g, b));
                to = at->second;
            }
        }
        return out;
    }

    std::vector<std::uint8_t> mipTexture(const std::string &name, int width, int height,
                                         const std::vector<std::uint8_t> &pixels,
                                         const std::array<std::uint8_t, 768> &palette)
    {
        std::vector<std::uint8_t> out(40, 0);
        std::memcpy(out.data(), name.data(), std::min<std::size_t>(name.size(), 15));
        set32(out, 16, static_cast<std::uint32_t>(width));
        set32(out, 20, static_cast<std::uint32_t>(height));
        // (The three smaller sizes are there because the file has them:
        // nothing here reads them, so they are texels taken as they come.)
        const std::size_t whole = static_cast<std::size_t>(width) * height;
        for (int m = 0; m < 4; ++m)
        {
            set32(out, 24 + 4 * m, static_cast<std::uint32_t>(out.size()));
            const std::size_t end = out.size() + (whole >> (2 * m));
            for (int y = 0; y < height; y += 1 << m)
                for (int x = 0; x < width; x += 1 << m)
                    out.push_back(pixels[static_cast<std::size_t>(y) * width + x]);
            out.resize(end, 0);
        }
        put16(out, 256);
        out.insert(out.end(), palette.begin(), palette.end());
        out.resize((out.size() + 3) & ~std::size_t{3}, 0);
        return out;
    }

    bool ps2SpriteToSpr(const std::vector<std::uint8_t> &in, std::vector<std::uint8_t> &out, std::string &why)
    {
        if (in.size() < 16 || std::memcmp(in.data(), "SPAZ", 4) != 0 || in[7] == 0)
        {
            why = "not a sprite of the disc's";
            return false;
        }
        const int frameCount = in[7];
        // (Its frames are one after another. Where the table says each is
        // cannot be gone by: in the sprites the disc's game keeps loaded, it
        // is where they were in the console's memory.)
        std::size_t at = (8 + 8 * static_cast<std::size_t>(frameCount) + 15) & ~std::size_t{15};
        std::vector<Ps2Picture> frames;
        for (int f = 0; f < frameCount; ++f)
        {
            Ps2Picture frame;
            if (at + kHead + kClut > in.size())
            {
                why = "cut short";
                return false;
            }
            const std::uint8_t *head = in.data() + at;
            frame.width = le16(head + 24);
            frame.height = le16(head + 26);
            frame.shownWidth = le16(head + 28);
            frame.shownHeight = le16(head + 30);
            const std::size_t size = static_cast<std::size_t>(frame.width) * frame.height;
            if (!sizeOk(frame.width, frame.height) || !sizeOk(frame.shownWidth, frame.shownHeight) ||
                at + kHead + kClut + size > in.size())
            {
                why = "a frame of an impossible size";
                return false;
            }
            ps2Palette(head + kHead, frame);
            frame.pixels.assign(head + kHead + kClut, head + kHead + kClut + size);
            at += kHead + kClut + ((size + 15) & ~std::size_t{15});
            frames.push_back(std::move(frame));
        }

        // How it is drawn: solid, unless its palette says otherwise. One with
        // holes has two alphas, one that fades has many.
        constexpr int kAdditive = 1, kIndexAlpha = 2, kAlphaTest = 3;
        std::array<bool, 256> used{};
        for (const std::uint8_t a : frames.front().alpha)
            used[a] = true;
        const int alphas = static_cast<int>(std::count(used.begin(), used.end(), true));
        const int format = alphas > 2 ? kIndexAlpha : used[0] ? kAlphaTest : kAdditive;
        std::array<std::uint8_t, 768> palette = frames.front().palette;
        if (format == kIndexAlpha)
        {
            // (One colour, the palette's last; an entry is how much of it.)
            for (int i = 0; i < 255; ++i)
                palette[3 * i] = palette[3 * i + 1] = palette[3 * i + 2] = static_cast<std::uint8_t>(i);
        }
        int width = 0, height = 0;
        std::vector<std::uint8_t> body;
        for (Ps2Picture &frame : frames)
        {
            if (format == kIndexAlpha)
            {
                for (std::uint8_t &p : frame.pixels)
                    p = frame.alpha[p];
                for (int i = 0; i < 256; ++i)
                    frame.palette[3 * i] = frame.palette[3 * i + 1] = frame.palette[3 * i + 2] = static_cast<std::uint8_t>(i);
            }
            else
            {
                // (A hole is the last entry, as the PC has it; and every
                // frame is drawn with the first's palette.)
                std::array<std::uint8_t, 256> as;
                for (int i = 0; i < 256; ++i)
                {
                    const std::uint8_t *c = &frame.palette[3 * i];
                    as[i] = static_cast<std::uint8_t>(
                        format == kAlphaTest && frame.alpha[i] == 0        ? 255
                        : std::memcmp(c, &palette[3 * i], 3) == 0 ? i
                                                                  : nearest(palette, format == kAlphaTest ? 255 : 256, c[0], c[1], c[2]));
                }
                for (std::uint8_t &p : frame.pixels)
                    p = as[p];
                frame.palette = palette;
            }
            const std::vector<std::uint8_t> pixels = ps2Shown(frame, false, format == kAlphaTest);
            put32(body, 0);
            put32(body, static_cast<std::uint32_t>(-(frame.shownWidth / 2)));
            put32(body, static_cast<std::uint32_t>(frame.shownHeight / 2));
            put32(body, static_cast<std::uint32_t>(frame.shownWidth));
            put32(body, static_cast<std::uint32_t>(frame.shownHeight));
            body.insert(body.end(), pixels.begin(), pixels.end());
            width = std::max(width, frame.shownWidth);
            height = std::max(height, frame.shownHeight);
        }

        // Which way it faces: 0 the viewer, 2 its own angles, 3 the viewer
        // but turned as they say -- the PC's 2, 3 and 4.
        const int type = in[4] == 2 ? 3 : in[4] == 3 ? 4 : 2;
        const float radius = static_cast<float>(std::sqrt(static_cast<double>(width * width + height * height)) / 2);
        std::uint32_t radiusBits;
        std::memcpy(&radiusBits, &radius, 4);
        out.assign({'I', 'D', 'S', 'P'});
        for (const std::uint32_t v : {std::uint32_t{2}, static_cast<std::uint32_t>(type), static_cast<std::uint32_t>(format), radiusBits,
                                      static_cast<std::uint32_t>(width), static_cast<std::uint32_t>(height),
                                      static_cast<std::uint32_t>(frameCount), std::uint32_t{0}, std::uint32_t{1}})
            put32(out, v);
        put16(out, 256);
        out.insert(out.end(), palette.begin(), palette.end());
        out.insert(out.end(), body.begin(), body.end());
        return true;
    }

    bool ps2DecalToMip(const std::vector<std::uint8_t> &in, std::string &name, std::vector<std::uint8_t> &out,
                       std::string &why)
    {
        constexpr std::size_t kName = 64, kSizes = 88, kColours = 96;
        Ps2Picture mark;
        if (in.size() < kColours + kClut)
        {
            why = "cut short";
            return false;
        }
        mark.width = le16(&in[kSizes]);
        mark.height = le16(&in[kSizes + 2]);
        mark.shownWidth = le16(&in[kSizes + 4]);
        mark.shownHeight = le16(&in[kSizes + 6]);
        const std::size_t size = static_cast<std::size_t>(mark.width) * mark.height;
        if (!sizeOk(mark.width, mark.height) || !sizeOk(mark.shownWidth, mark.shownHeight) ||
            in.size() < kColours + kClut + size)
        {
            why = "an impossible size";
            return false;
        }
        name = text(&in[kName], 16);
        ps2Palette(&in[kColours], mark);
        mark.pixels.assign(in.begin() + kColours + kClut, in.begin() + static_cast<std::ptrdiff_t>(kColours + kClut + size));
        // One colour, the palette's last, and an entry is how much of it.
        const std::array<std::uint8_t, 3> colour = {mark.palette[765], mark.palette[766], mark.palette[767]};
        for (std::uint8_t &p : mark.pixels)
            p = mark.alpha[p];
        for (int i = 0; i < 256; ++i)
            mark.palette[3 * i] = mark.palette[3 * i + 1] = mark.palette[3 * i + 2] = static_cast<std::uint8_t>(i);
        const std::vector<std::uint8_t> pixels = ps2Shown(mark, false, false);
        std::copy(colour.begin(), colour.end(), mark.palette.begin() + 765);
        out = mipTexture(name, mark.shownWidth, mark.shownHeight, pixels, mark.palette);
        return true;
    }

    std::vector<std::uint8_t> wadOf(const std::vector<std::pair<std::string, std::vector<std::uint8_t>>> &textures)
    {
        std::vector<std::uint8_t> out(12, 0), table;
        std::memcpy(out.data(), "WAD3", 4);
        for (const auto &[name, bytes] : textures)
        {
            put32(table, static_cast<std::uint32_t>(out.size()));
            put32(table, static_cast<std::uint32_t>(bytes.size()));
            put32(table, static_cast<std::uint32_t>(bytes.size()));
            put32(table, 67); // (a miptex, not packed)
            char field[16] = {};
            std::memcpy(field, name.data(), std::min<std::size_t>(name.size(), 15));
            table.insert(table.end(), field, field + sizeof field);
            out.insert(out.end(), bytes.begin(), bytes.end());
        }
        set32(out, 4, static_cast<std::uint32_t>(textures.size()));
        set32(out, 8, static_cast<std::uint32_t>(out.size()));
        out.insert(out.end(), table.begin(), table.end());
        return out;
    }

    bool ps2Image(const std::vector<std::uint8_t> &in, Ps2Image &out, std::string &why)
    {
        constexpr std::uint32_t kPalette = 2, kWhole = 5;
        if (in.size() < kHead)
        {
            why = "cut short";
            return false;
        }
        const std::uint32_t kind = le32(&in[20]);
        out.width = le16(&in[24]);
        out.height = le16(&in[26]);
        const std::size_t texels = static_cast<std::size_t>(out.width) * out.height;
        if ((kind != kPalette && kind != kWhole) || !sizeOk(out.width, out.height) ||
            in.size() < kHead + (kind == kPalette ? kClut + texels : texels * 4))
        {
            why = "not a picture of the disc's";
            return false;
        }
        out.rgba.resize(texels * 4);
        if (kind == kWhole)
        {
            std::memcpy(out.rgba.data(), &in[kHead], texels * 4);
            for (std::size_t i = 3; i < out.rgba.size(); i += 4)
                out.rgba[i] = ps2Strength(out.rgba[i]);
            return true;
        }
        Ps2Picture colours;
        ps2Palette(&in[kHead], colours);
        for (std::size_t i = 0; i < texels; ++i)
        {
            const std::uint8_t p = in[kHead + kClut + i];
            std::memcpy(&out.rgba[4 * i], &colours.palette[3 * p], 3);
            out.rgba[4 * i + 3] = colours.alpha[p];
        }
        return true;
    }

    std::vector<std::uint8_t> tgaOf(const Ps2Image &image, int x, int y, int width, int height, bool alpha)
    {
        std::vector<std::uint8_t> out(12, 0);
        out[2] = 2; // (true colour, not packed)
        put16(out, width);
        put16(out, height);
        out.push_back(alpha ? 32 : 24);
        out.push_back(alpha ? 0x28 : 0x20); // (the top row first)
        for (int row = y; row < y + height; ++row)
        {
            for (int column = x; column < x + width; ++column)
            {
                const std::uint8_t *p = &image.rgba[(static_cast<std::size_t>(row) * image.width + column) * 4];
                out.insert(out.end(), {p[2], p[1], p[0]});
                if (alpha)
                    out.push_back(p[3]);
            }
        }
        return out;
    }

    bool ps2FontLump(const std::vector<std::uint8_t> &in, int rows, bool edged, std::vector<std::uint8_t> &out,
                     std::string &why)
    {
        // The engine's font: four numbers (the second how many rows its
        // picture has, the last how many a letter has), where each letter is
        // and how wide, then the picture, 256 texels across.
        constexpr std::size_t kLetters = 16, kTexels = kLetters + 4 * 256;
        const int height = in.size() >= kTexels ? static_cast<int>(le32(&in[4])) : 0;
        const int tall = in.size() >= kTexels ? static_cast<int>(le32(&in[12])) : 0;
        if (height <= 0 || height > 1024 || tall <= 0 || tall > 64 || rows < 6 ||
            in.size() < kTexels + 256u * static_cast<std::size_t>(height) + kClut)
        {
            why = "not a font of the disc's";
            return false;
        }
        const std::uint8_t *clut = &in[kTexels + 256u * static_cast<std::size_t>(height)];
        const auto ink = [&](int letter, int x, int y) -> int
        {
            const std::size_t at = static_cast<std::size_t>(le16(&in[kLetters + 4 * letter])) + 256u * y + x;
            return at < 256u * static_cast<std::size_t>(height) ? ps2Strength(clut[4 * ps2PaletteEntry(in[kTexels + at]) + 3]) : 0;
        };
        constexpr int kFirst = 32, kEnd = 127, kFaint = 30;
        // (The rows no letter reaches are left out: what is left is the larger.)
        int top = tall, bottom = 0;
        for (int c = kFirst; c < kEnd; ++c)
        {
            for (int y = 0; y < tall; ++y)
            {
                for (int x = 0; x < le16(&in[kLetters + 4 * c + 2]) && x < 256; ++x)
                {
                    if (ink(c, x, y) > 2 * kFaint)
                    {
                        top = std::min(top, y);
                        bottom = std::max(bottom, y + 1);
                    }
                }
            }
        }
        if (top >= bottom)
        {
            why = "a font with no letters";
            return false;
        }
        const int edge = edged ? 1 : 0, body = rows - 2 * edge;
        const double scale = static_cast<double>(body) / (bottom - top);
        std::vector<std::uint8_t> letters(4 * 256, 0), texels;
        int penX = 0, penY = 0;
        for (int c = kFirst; c < kEnd; ++c)
        {
            const int from = std::min(le16(&in[kLetters + 4 * c + 2]), 256);
            if (from == 0)
                continue;
            const int across = std::max(1, static_cast<int>(std::lround(from * scale))), width = across + edge;
            if (penX + width + edge > 256)
            {
                penX = 0;
                penY += rows;
            }
            texels.resize(256u * static_cast<std::size_t>(penY + rows), 0);
            // How much of each new texel the letter covers.
            std::vector<int> cover(static_cast<std::size_t>(across) * body);
            for (int y = 0; y < body; ++y)
            {
                for (int x = 0; x < across; ++x)
                {
                    const double y0 = y / scale, y1 = (y + 1) / scale;
                    const double x0 = static_cast<double>(x) * from / across, x1 = static_cast<double>(x + 1) * from / across;
                    double sum = 0;
                    for (int v = static_cast<int>(y0); v < y1 && top + v < tall; ++v)
                    {
                        for (int u = static_cast<int>(x0); u < x1 && u < from; ++u)
                            sum += (std::min<double>(v + 1, y1) - std::max<double>(v, y0)) *
                                   (std::min<double>(u + 1, x1) - std::max<double>(u, x0)) * ink(c, u, top + v);
                    }
                    cover[static_cast<std::size_t>(y) * across + x] = static_cast<int>(sum / ((y1 - y0) * (x1 - x0)));
                }
            }
            // (Of its strokes, what covers 110 of 255: less, and the thin
            // ones run together at this size; more, and they break up.)
            constexpr int kStroke = 110, kWhite = 254;
            const auto inked = [&](int x, int y)
            { return x >= 0 && y >= 0 && x < across && y < body && cover[static_cast<std::size_t>(y) * across + x] >= kStroke; };
            for (int y = 0; y < rows; ++y)
            {
                for (int x = 0; x < width; ++x)
                {
                    std::uint8_t &to = texels[256u * static_cast<std::size_t>(penY + y) + penX + x];
                    if (!edged)
                    {
                        // (A small one is made a little stronger.)
                        const int c2 = cover[static_cast<std::size_t>(y) * across + x] * (rows < 16 ? 5 : 4) / 4;
                        to = static_cast<std::uint8_t>(c2 < kFaint ? 0 : std::min(c2, kWhite));
                        continue;
                    }
                    bool beside = false;
                    for (int d = 0; d < 9; ++d)
                        beside = beside || inked(x - 1 + d % 3 - 1, y - 1 + d / 3 - 1);
                    to = static_cast<std::uint8_t>(inked(x - 1, y - 1) ? kWhite : beside ? 1 : 0);
                }
            }
            const int start = penY * 256 + penX;
            if (start > 65535)
            {
                why = "a font too large";
                return false;
            }
            for (int b = 0; b < 2; ++b)
            {
                letters[4 * c + b] = static_cast<std::uint8_t>(start >> (8 * b));
                letters[4 * c + 2 + b] = static_cast<std::uint8_t>(width >> (8 * b));
            }
            penX += width;
        }
        // (The lines are counted as they are in the PC's: sixteen letters to one.)
        out.clear();
        put32(out, 16);
        put32(out, static_cast<std::uint32_t>(texels.size() / 256));
        put32(out, static_cast<std::uint32_t>(texels.size() / 256 / rows));
        put32(out, static_cast<std::uint32_t>(rows));
        out.insert(out.end(), letters.begin(), letters.end());
        out.insert(out.end(), texels.begin(), texels.end());
        put16(out, 256);
        for (int i = 0; i < 256; ++i)
            out.insert(out.end(), 3, static_cast<std::uint8_t>(i));
        return true;
    }

    std::vector<std::uint8_t> pictureLump(const Ps2Image &image, int width, int height)
    {
        std::vector<std::uint8_t> out;
        put32(out, static_cast<std::uint32_t>(width));
        put32(out, static_cast<std::uint32_t>(height));
        std::array<std::uint8_t, 768> palette{};
        int count = 1; // (the first is the black round it)
        std::unordered_map<std::uint32_t, int> known{{0, 0}};
        const int left = (width - image.width) / 2, top = (height - image.height) / 2;
        for (int y = 0; y < height; ++y)
        {
            for (int x = 0; x < width; ++x)
            {
                const int u = x - left, v = y - top;
                std::uint32_t rgb = 0;
                if (u >= 0 && v >= 0 && u < image.width && v < image.height)
                {
                    const std::uint8_t *p = &image.rgba[(static_cast<std::size_t>(v) * image.width + u) * 4];
                    for (int c = 0; c < 3; ++c)
                        rgb |= static_cast<std::uint32_t>(p[c] * p[3] / 255) << (8 * c);
                }
                auto found = known.find(rgb);
                if (found == known.end())
                {
                    int entry = count;
                    const int r = rgb & 255, g = rgb >> 8 & 255, b = rgb >> 16;
                    if (count < 256)
                    {
                        palette[3 * count] = static_cast<std::uint8_t>(r);
                        palette[3 * count + 1] = static_cast<std::uint8_t>(g);
                        palette[3 * count + 2] = static_cast<std::uint8_t>(b);
                        ++count;
                    }
                    else
                        entry = nearest(palette, count, r, g, b);
                    found = known.emplace(rgb, entry).first;
                }
                out.push_back(static_cast<std::uint8_t>(found->second));
            }
        }
        put16(out, 256);
        out.insert(out.end(), palette.begin(), palette.end());
        return out;
    }
} // namespace hlds
