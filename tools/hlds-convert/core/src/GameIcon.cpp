#include "hlds/GameIcon.hpp"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <initializer_list>
#include <map>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

#include "hlds/AtomicWrite.hpp"

namespace hlds
{
    namespace
    {
        constexpr int kSide = hldata::kIconSide;
        constexpr int kColours = 15; // (and the see-through one)

        std::uint32_t le32(std::span<const std::uint8_t> b, std::size_t at)
        {
            return b[at] | b[at + 1] << 8 | b[at + 2] << 16 | static_cast<std::uint32_t>(b[at + 3]) << 24;
        }
        std::uint16_t le16(std::span<const std::uint8_t> b, std::size_t at)
        {
            return static_cast<std::uint16_t>(b[at] | b[at + 1] << 8);
        }

        /// A pixel: its colour in 5 bits a channel (BGR555), or -1 for see-through.
        using Picture = std::array<int, kSide * kSide>;

        int five(int c) { return (c * 31 + 127) / 255; }

        /// The icon's image at `at`, `size` bytes, if it is a 32x32 bitmap of
        /// a depth read here, into `out`; its depth, or 0.
        int readImage(std::span<const std::uint8_t> ico, std::size_t at, std::size_t size, Picture &out)
        {
            if (at > ico.size() || size > ico.size() - at || size < 40)
                return 0;
            const std::span<const std::uint8_t> dib = ico.subspan(at, size);
            const std::uint32_t head = le32(dib, 0);
            const std::int32_t width = static_cast<std::int32_t>(le32(dib, 4));
            const std::int32_t height = static_cast<std::int32_t>(le32(dib, 8)); // (picture and mask)
            const int depth = le16(dib, 14);
            const std::uint32_t compression = le32(dib, 16);
            if (head < 40 || head > size || width != kSide || height != 2 * kSide || compression != 0)
                return 0;
            if (depth != 1 && depth != 4 && depth != 8 && depth != 24 && depth != 32)
                return 0;
            std::size_t colours = 0;
            if (depth <= 8)
            {
                const std::uint32_t used = le32(dib, 32);
                colours = used != 0 && used <= (1u << depth) ? used : 1u << depth;
            }
            const std::size_t palette = head;
            const std::size_t pixels = palette + colours * 4;
            const std::size_t stride = (static_cast<std::size_t>(kSide) * depth + 31) / 32 * 4;
            const std::size_t mask = pixels + stride * kSide;
            const std::size_t maskStride = (kSide + 31) / 32 * 4;
            if (mask + maskStride * kSide > size)
                return 0;
            // (A 32-bit one says what is see-through in its alpha; unless it
            // leaves that all 0, as old ones do, and has only the mask.)
            bool alpha = false;
            if (depth == 32)
            {
                for (std::size_t i = 0; i < static_cast<std::size_t>(kSide * kSide) && !alpha; ++i)
                    alpha = dib[pixels + i * 4 + 3] != 0;
            }
            for (int y = 0; y < kSide; ++y)
            {
                // (Rows from the bottom up.)
                const std::size_t row = pixels + stride * static_cast<std::size_t>(kSide - 1 - y);
                const std::size_t maskRow = mask + maskStride * static_cast<std::size_t>(kSide - 1 - y);
                for (int x = 0; x < kSide; ++x)
                {
                    int b = 0, g = 0, r = 0, a = 255;
                    if (depth <= 8)
                    {
                        const int bit = x * depth;
                        const int index = dib[row + bit / 8] >> (8 - depth - bit % 8) & ((1 << depth) - 1);
                        if (static_cast<std::size_t>(index) < colours)
                        {
                            b = dib[palette + index * 4];
                            g = dib[palette + index * 4 + 1];
                            r = dib[palette + index * 4 + 2];
                        }
                    }
                    else
                    {
                        const std::size_t p = row + static_cast<std::size_t>(x) * (depth / 8);
                        b = dib[p];
                        g = dib[p + 1];
                        r = dib[p + 2];
                        if (alpha)
                            a = dib[p + 3];
                    }
                    const bool masked = (dib[maskRow + x / 8] >> (7 - x % 8) & 1) != 0;
                    const bool shown = alpha ? a >= 128 : !masked;
                    out[static_cast<std::size_t>(y * kSide + x)] = shown ? five(r) | five(g) << 5 | five(b) << 10 : -1;
                }
            }
            return depth;
        }

        int channel(int colour, int c) { return colour >> (c * 5) & 31; }

        /// At most kColours colours for `counts` (each colour's pixels): its
        /// own if it has no more, else a median cut's.
        std::vector<int> paletteFor(const std::map<int, int> &counts)
        {
            std::vector<std::pair<int, int>> all(counts.begin(), counts.end()); // colour, pixels
            std::vector<int> out;
            if (all.size() <= static_cast<std::size_t>(kColours))
            {
                // (The commonest first; the same picture, the same palette.)
                std::stable_sort(all.begin(), all.end(), [](const auto &a, const auto &b) { return a.second > b.second; });
                for (const auto &[colour, pixels] : all)
                    out.push_back(colour);
                return out;
            }
            struct Box
            {
                std::size_t from, to; // in `all`
            };
            // (The box's widest channel and its width.)
            auto widest = [&](const Box &box, int &which)
            {
                int best = -1;
                for (int c = 0; c < 3; ++c)
                {
                    int low = 31, high = 0;
                    for (std::size_t i = box.from; i < box.to; ++i)
                    {
                        low = std::min(low, channel(all[i].first, c));
                        high = std::max(high, channel(all[i].first, c));
                    }
                    if (high - low > best)
                    {
                        best = high - low;
                        which = c;
                    }
                }
                return best;
            };
            std::vector<Box> boxes = {{0, all.size()}};
            while (boxes.size() < static_cast<std::size_t>(kColours))
            {
                // The box spanning most, by its widest channel, weighed by its pixels.
                std::size_t pick = boxes.size();
                long most = 0;
                int along = 0;
                for (std::size_t b = 0; b < boxes.size(); ++b)
                {
                    if (boxes[b].to - boxes[b].from < 2)
                        continue;
                    int which = 0;
                    const int width = widest(boxes[b], which);
                    long pixels = 0;
                    for (std::size_t i = boxes[b].from; i < boxes[b].to; ++i)
                        pixels += all[i].second;
                    const long weight = static_cast<long>(width) * pixels;
                    if (width > 0 && weight > most)
                    {
                        most = weight;
                        pick = b;
                        along = which;
                    }
                }
                if (pick == boxes.size())
                    break;
                const Box box = boxes[pick];
                std::stable_sort(all.begin() + static_cast<long>(box.from), all.begin() + static_cast<long>(box.to),
                                 [&](const auto &a, const auto &b)
                                 { return channel(a.first, along) < channel(b.first, along); });
                // Split where half its pixels are on each side, leaving each side one colour at least.
                long pixels = 0;
                for (std::size_t i = box.from; i < box.to; ++i)
                    pixels += all[i].second;
                std::size_t split = box.from + 1;
                for (long seen = all[box.from].second; split < box.to - 1 && seen * 2 < pixels; ++split)
                    seen += all[split].second;
                boxes[pick] = {box.from, split};
                boxes.push_back({split, box.to});
            }
            for (const Box &box : boxes)
            {
                long sum[3] = {}, pixels = 0;
                for (std::size_t i = box.from; i < box.to; ++i)
                {
                    for (int c = 0; c < 3; ++c)
                        sum[c] += static_cast<long>(channel(all[i].first, c)) * all[i].second;
                    pixels += all[i].second;
                }
                int colour = 0;
                for (int c = 0; c < 3; ++c)
                    colour |= static_cast<int>((sum[c] + pixels / 2) / pixels) << (c * 5);
                out.push_back(colour);
            }
            return out;
        }

        int nearest(const std::vector<int> &palette, int colour)
        {
            int best = 0, bestDistance = 1 << 30;
            for (std::size_t i = 0; i < palette.size(); ++i)
            {
                int distance = 0;
                for (int c = 0; c < 3; ++c)
                {
                    const int d = channel(palette[i], c) - channel(colour, c);
                    distance += d * d;
                }
                if (distance < bestDistance)
                {
                    bestDistance = distance;
                    best = static_cast<int>(i);
                }
            }
            return best;
        }

        /// `palette` moved to the middle of the pixels each colour stands for,
        /// until none moves: a median cut leaves a face's shades to its red.
        void settle(std::vector<int> &palette, const std::map<int, int> &counts)
        {
            for (int round = 0; round < 64; ++round)
            {
                std::vector<std::array<long, 4>> sums(palette.size());
                for (const auto &[colour, pixels] : counts)
                {
                    auto &sum = sums[static_cast<std::size_t>(nearest(palette, colour))];
                    for (int c = 0; c < 3; ++c)
                        sum[static_cast<std::size_t>(c)] += static_cast<long>(channel(colour, c)) * pixels;
                    sum[3] += pixels;
                }
                const std::vector<int> before = palette;
                for (std::size_t i = 0; i < palette.size(); ++i)
                {
                    if (sums[i][3] == 0)
                        continue;
                    palette[i] = 0;
                    for (int c = 0; c < 3; ++c)
                        palette[i] |= static_cast<int>((sums[i][static_cast<std::size_t>(c)] + sums[i][3] / 2) / sums[i][3]) << (c * 5);
                }
                if (palette == before)
                    break;
            }
        }

        /// `picture` as a banner's icon, its palette settled if `settled`.
        /// False, with `why`: nothing in it is seen.
        bool iconOf(const Picture &picture, bool settled, DsIcon &out, std::string &why)
        {
            std::map<int, int> counts;
            for (const int colour : picture)
            {
                if (colour >= 0)
                    ++counts[colour];
            }
            if (counts.empty())
            {
                why = "its 32x32 picture is all see-through";
                return false;
            }
            std::vector<int> palette = paletteFor(counts);
            if (settled)
                settle(palette, counts);
            out.fill(0);
            for (int y = 0; y < kSide; ++y)
            {
                for (int x = 0; x < kSide; ++x)
                {
                    const int colour = picture[static_cast<std::size_t>(y * kSide + x)];
                    const int index = colour < 0 ? 0 : 1 + nearest(palette, colour);
                    // (Tiles of 8x8, four across; the left pixel of each pair in the low half.)
                    const std::size_t tile = static_cast<std::size_t>(y / 8 * 4 + x / 8);
                    const std::size_t at = tile * 32 + static_cast<std::size_t>(y % 8 * 4 + x % 8 / 2);
                    out[at] |= static_cast<std::uint8_t>(index << (x % 2 * 4));
                }
            }
            for (std::size_t i = 0; i < palette.size(); ++i)
            {
                out[hldata::kIconPixelBytes + (i + 1) * 2] = static_cast<std::uint8_t>(palette[i]);
                out[hldata::kIconPixelBytes + (i + 1) * 2 + 1] = static_cast<std::uint8_t>(palette[i] >> 8);
            }
            return true;
        }

        /// A GIF's bytes, read from the front: past the end, zeros, and `cut`.
        struct GifReader
        {
            std::span<const std::uint8_t> bytes;
            std::size_t at = 0;
            bool cut = false;

            int byte()
            {
                if (at >= bytes.size())
                {
                    cut = true;
                    return 0;
                }
                return bytes[at++];
            }
            int word()
            {
                const int low = byte();
                return low | byte() << 8;
            }
            /// A palette of `colours`, each as a Picture has it.
            std::vector<int> palette(int colours)
            {
                std::vector<int> out;
                for (int i = 0; i < colours && !cut; ++i)
                {
                    const int r = byte(), g = byte(), b = byte();
                    out.push_back(five(r) | five(g) << 5 | five(b) << 10);
                }
                return out;
            }
            /// Blocks, each with its length before it, up to an empty one.
            std::vector<std::uint8_t> blocks()
            {
                std::vector<std::uint8_t> out;
                for (int length = byte(); length != 0 && !cut; length = byte())
                {
                    for (int i = 0; i < length && !cut; ++i)
                        out.push_back(static_cast<std::uint8_t>(byte()));
                }
                return out;
            }
        };

        /// A GIF's packed pixels undone: `count` of them. False: cut short, or no such code.
        bool gifPixels(const std::vector<std::uint8_t> &packed, int least, std::size_t count,
                       std::vector<std::uint8_t> &out)
        {
            constexpr int kMostCodes = 4096;
            const int clear = 1 << least, end = clear + 1;
            struct Entry
            {
                int before = -1;
                std::uint8_t last = 0;
            };
            std::vector<Entry> table(static_cast<std::size_t>(kMostCodes));
            for (int i = 0; i < clear; ++i)
                table[static_cast<std::size_t>(i)].last = static_cast<std::uint8_t>(i);
            int next = end + 1, width = least + 1, before = -1;
            std::uint32_t held = 0;
            int bits = 0;
            std::size_t at = 0;
            std::vector<std::uint8_t> run;
            while (out.size() < count)
            {
                while (bits < width)
                {
                    if (at >= packed.size())
                        return false;
                    held |= static_cast<std::uint32_t>(packed[at++]) << bits;
                    bits += 8;
                }
                const int code = static_cast<int>(held & ((1u << width) - 1));
                held >>= width;
                bits -= width;
                if (code == clear)
                {
                    next = end + 1;
                    width = least + 1;
                    before = -1;
                    continue;
                }
                // (The code about to be made may be used at once: the run
                // before it and that run's first pixel again.)
                if (code == end || code > next || (code == next && before < 0))
                    return false;
                run.clear();
                for (int c = code == next ? before : code; c >= 0; c = table[static_cast<std::size_t>(c)].before)
                    run.push_back(table[static_cast<std::size_t>(c)].last);
                const std::uint8_t first = run.back();
                out.insert(out.end(), run.rbegin(), run.rend());
                if (code == next)
                    out.push_back(first);
                if (before >= 0 && next < kMostCodes)
                {
                    table[static_cast<std::size_t>(next)] = {before, first};
                    if (++next == 1 << width && width < 12)
                        ++width;
                }
                before = code;
            }
            out.resize(count);
            return true;
        }
    } // namespace

    bool iconFromIco(std::span<const std::uint8_t> ico, DsIcon &out, std::string &why)
    {
        if (ico.size() < 6 || le16(ico, 0) != 0 || le16(ico, 2) != 1)
        {
            why = "not an icon file";
            return false;
        }
        const int count = le16(ico, 4);
        if (6 + static_cast<std::size_t>(count) * 16 > ico.size())
        {
            why = "the icon file is cut short";
            return false;
        }
        Picture picture{};
        int depth = 0;
        for (int i = 0; i < count; ++i)
        {
            const std::size_t entry = 6 + static_cast<std::size_t>(i) * 16;
            Picture one;
            const int got = readImage(ico, le32(ico, entry + 12), le32(ico, entry + 8), one);
            if (got > depth)
            {
                depth = got;
                picture = one;
            }
        }
        if (depth == 0)
        {
            why = "the icon file has no 32x32 picture this can read";
            return false;
        }
        return iconOf(picture, false, out, why);
    }

    bool iconFromGif(std::span<const std::uint8_t> gif, DsIcon &out, std::string &why)
    {
        if (gif.size() < 13 || std::memcmp(gif.data(), "GIF8", 4) != 0)
        {
            why = "not a GIF picture";
            return false;
        }
        GifReader in{gif, 6};
        const int width = in.word(), height = in.word(), flags = in.byte();
        in.byte(); // (the ground's colour: see-through here)
        in.byte(); // (the pixels' shape)
        if (width != kSide || height != kSide)
        {
            why = "the picture is not 32x32";
            return false;
        }
        std::vector<int> shared;
        if (flags & 0x80)
            shared = in.palette(2 << (flags & 7));
        int hidden = -1;
        for (;;)
        {
            const int what = in.byte();
            if (what == 0x21)
            {
                const int kind = in.byte();
                const std::vector<std::uint8_t> said = in.blocks();
                if (kind == 0xF9 && said.size() >= 4)
                    hidden = (said[0] & 1) != 0 ? said[3] : -1;
                continue;
            }
            if (what != 0x2C)
            {
                why = in.cut ? "the picture is cut short" : "there is no picture in the file";
                return false;
            }
            break;
        }
        // The first picture: where it lies in the whole, and its pixels.
        const int left = in.word(), top = in.word(), wide = in.word(), high = in.word(), how = in.byte();
        const std::vector<int> palette = (how & 0x80) != 0 ? in.palette(2 << (how & 7)) : shared;
        const int least = in.byte();
        const std::vector<std::uint8_t> packed = in.blocks();
        if (in.cut || least < 2 || least > 8 || wide == 0 || high == 0 || left + wide > kSide || top + high > kSide)
        {
            why = in.cut ? "the picture is cut short" : "the picture is not one this can read";
            return false;
        }
        std::vector<std::uint8_t> pixels;
        if (!gifPixels(packed, least, static_cast<std::size_t>(wide) * static_cast<std::size_t>(high), pixels))
        {
            why = "the picture's pixels are cut short, or wrong";
            return false;
        }
        Picture picture;
        picture.fill(-1);
        std::size_t from = 0;
        auto row = [&](int y)
        {
            for (int x = 0; x < wide; ++x)
            {
                const int index = pixels[from++];
                if (index != hidden && static_cast<std::size_t>(index) < palette.size())
                    picture[static_cast<std::size_t>((top + y) * kSide + left + x)] = palette[static_cast<std::size_t>(index)];
            }
        };
        if ((how & 0x40) != 0)
        {
            // (Its rows in four passes, each filling in the one before.)
            for (const auto &[first, step] : {std::pair{0, 8}, std::pair{4, 8}, std::pair{2, 4}, std::pair{1, 2}})
            {
                for (int y = first; y < high; y += step)
                    row(y);
            }
        }
        else
        {
            for (int y = 0; y < high; ++y)
                row(y);
        }
        return iconOf(picture, true, out, why);
    }

    namespace
    {
        bool sameNoCase(const std::string &a, const std::string &b)
        {
            return std::equal(a.begin(), a.end(), b.begin(), b.end(),
                              [](unsigned char x, unsigned char y) { return std::tolower(x) == std::tolower(y); });
        }

        /// The file `names` lead to under `dir`, in any mix of cases; empty if none.
        std::filesystem::path findFile(std::filesystem::path dir, std::initializer_list<const char *> names)
        {
            for (const char *name : names)
            {
                std::error_code ec;
                std::filesystem::path found;
                for (const auto &entry : std::filesystem::directory_iterator(dir, ec))
                {
                    if (sameNoCase(entry.path().filename().string(), name))
                        found = entry.path();
                }
                if (found.empty())
                    return {};
                dir = std::move(found);
            }
            return dir;
        }
    } // namespace

    bool gameIcon(hldata::GameId game, const std::filesystem::path &gameDir, const std::filesystem::path &baseDir,
                  DsIcon &out, std::string &why)
    {
        why.clear();
        auto from = [&](const std::filesystem::path &dir, std::initializer_list<const char *> names, auto &&read)
        {
            const std::filesystem::path file = dir.empty() ? std::filesystem::path() : findFile(dir, names);
            std::vector<std::uint8_t> bytes;
            std::string wrong;
            if (file.empty())
                return false;
            if (readFile(file, bytes, wrong) && read(bytes, out, wrong))
                return true;
            why += (why.empty() ? "" : "; ") + file.filename().string() + ": " + wrong;
            return false;
        };
        if (game != hldata::kGameDecay)
            return from(gameDir, {"game.ico"}, iconFromIco);
        // (Decay has no game.ico: its manual's picture of the two, or Half-Life's.)
        return from(gameDir, {"manual", "gfx", "decay_girls.gif"}, iconFromGif) || from(baseDir, {"game.ico"}, iconFromIco);
    }
} // namespace hlds
