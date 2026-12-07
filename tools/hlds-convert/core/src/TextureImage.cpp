#include "hlds/TextureImage.hpp"

#include <algorithm>
#include <cmath>

#include "HlLevel.hpp"
#include "hlds/AtomicWrite.hpp"

namespace hlds
{
    std::uint8_t brightened(std::uint8_t value)
    {
        // 255 * (value / 255) ^ kTextureGamma, to the nearest: written out,
        // as each machine's C library has its own pow, and a card is to be
        // the same bytes whichever made it (none of these is within a
        // thousandth of a half; test_atlas checks them against pow).
        static constexpr std::uint8_t kBrightened[256] = {
              0,   3,   5,   7,   9,  11,  13,  14,  16,  18,  19,  21,  22,  24,  25,  26,
             28,  29,  31,  32,  33,  35,  36,  37,  39,  40,  41,  42,  44,  45,  46,  47,
             48,  50,  51,  52,  53,  54,  56,  57,  58,  59,  60,  61,  63,  64,  65,  66,
             67,  68,  69,  70,  71,  73,  74,  75,  76,  77,  78,  79,  80,  81,  82,  83,
             84,  85,  86,  88,  89,  90,  91,  92,  93,  94,  95,  96,  97,  98,  99, 100,
            101, 102, 103, 104, 105, 106, 107, 108, 109, 110, 111, 112, 113, 114, 115, 116,
            117, 118, 119, 120, 121, 122, 123, 123, 124, 125, 126, 127, 128, 129, 130, 131,
            132, 133, 134, 135, 136, 137, 138, 139, 140, 140, 141, 142, 143, 144, 145, 146,
            147, 148, 149, 150, 151, 151, 152, 153, 154, 155, 156, 157, 158, 159, 160, 161,
            161, 162, 163, 164, 165, 166, 167, 168, 169, 169, 170, 171, 172, 173, 174, 175,
            176, 177, 177, 178, 179, 180, 181, 182, 183, 183, 184, 185, 186, 187, 188, 189,
            190, 190, 191, 192, 193, 194, 195, 196, 196, 197, 198, 199, 200, 201, 202, 202,
            203, 204, 205, 206, 207, 207, 208, 209, 210, 211, 212, 212, 213, 214, 215, 216,
            217, 217, 218, 219, 220, 221, 222, 222, 223, 224, 225, 226, 227, 227, 228, 229,
            230, 231, 232, 232, 233, 234, 235, 236, 236, 237, 238, 239, 240, 240, 241, 242,
            243, 244, 245, 245, 246, 247, 248, 249, 249, 250, 251, 252, 253, 253, 254, 255};
        return kBrightened[value];
    }
    void brighten(RgbaImage &image)
    {
        std::uint8_t table[256];
        for (int i = 0; i < 256; ++i)
            table[i] = brightened(static_cast<std::uint8_t>(i));
        for (std::size_t i = 0; i < image.rgba.size(); ++i)
        {
            if ((i & 3) != 3)
                image.rgba[i] = table[image.rgba[i]];
        }
    }

    RgbaImage toRgba(const IndexedImage &image, bool colourKey)
    {
        RgbaImage out;
        out.width = static_cast<int>(image.width);
        out.height = static_cast<int>(image.height);
        out.rgba.resize(image.pixels.size() * 4);
        for (std::size_t i = 0; i < image.pixels.size(); ++i)
        {
            const std::uint8_t index = image.pixels[i];
            const bool hole = colourKey && index == 255;
            out.rgba[i * 4 + 0] = hole ? 0 : image.palette[index * 3 + 0];
            out.rgba[i * 4 + 1] = hole ? 0 : image.palette[index * 3 + 1];
            out.rgba[i * 4 + 2] = hole ? 0 : image.palette[index * 3 + 2];
            out.rgba[i * 4 + 3] = hole ? 0 : 255;
        }
        return out;
    }

    RgbaImage resample(const RgbaImage &image, int width, int height, bool softAlpha)
    {
        RgbaImage out;
        out.width = width;
        out.height = height;
        out.rgba.assign(static_cast<std::size_t>(width) * height * 4, 0);

        const double sx = static_cast<double>(image.width) / width;
        const double sy = static_cast<double>(image.height) / height;
        for (int y = 0; y < height; ++y)
        {
            const double y0 = y * sy;
            const double y1 = (y + 1) * sy;
            for (int x = 0; x < width; ++x)
            {
                const double x0 = x * sx;
                const double x1 = (x + 1) * sx;
                double sum[3] = {0, 0, 0};
                double opaque = 0;
                double total = 0;
                // Every source pixel the destination pixel's footprint
                // touches, weighted by how much of it is covered. When
                // enlarging, the footprint lies inside one source pixel and
                // this reduces to nearest-neighbour.
                for (int v = static_cast<int>(std::floor(y0));
                     v < std::min(image.height, static_cast<int>(std::ceil(y1))); ++v)
                {
                    const double wy = std::min<double>(y1, v + 1) - std::max<double>(y0, v);
                    for (int u = static_cast<int>(std::floor(x0));
                         u < std::min(image.width, static_cast<int>(std::ceil(x1))); ++u)
                    {
                        const double wx = std::min<double>(x1, u + 1) - std::max<double>(x0, u);
                        const double weight = wx * wy;
                        if (weight <= 0)
                            continue;
                        const std::uint8_t *p = image.at(u, v);
                        total += weight;
                        if (p[3] != 0)
                        {
                            opaque += weight;
                            for (int c = 0; c < 3; ++c)
                                sum[c] += p[c] * weight;
                        }
                    }
                }
                std::uint8_t *dst = out.at(x, y);
                const double coverage = total > 0 ? opaque / total : 0;
                const int alpha = softAlpha ? static_cast<int>(std::lround(coverage * 255))
                                            : (coverage >= 0.5 ? 255 : 0);
                if (alpha > 0 && opaque > 0)
                {
                    for (int c = 0; c < 3; ++c)
                        dst[c] = static_cast<std::uint8_t>(std::lround(sum[c] / opaque));
                    dst[3] = static_cast<std::uint8_t>(alpha);
                }
            }
        }
        return out;
    }

    void lightToAlpha(RgbaImage &image)
    {
        for (std::size_t i = 0; i + 3 < image.rgba.size(); i += 4)
        {
            std::uint8_t *p = &image.rgba[i];
            const int most = p[3] == 0 ? 0 : std::max({p[0], p[1], p[2]});
            if (most == 0)
            {
                p[0] = p[1] = p[2] = p[3] = 0;
                continue;
            }
            for (int c = 0; c < 3; ++c)
                p[c] = static_cast<std::uint8_t>((p[c] * 255 + most / 2) / most);
            // (Under a texel that was partly there -- an edge made smaller --
            // the share of it that was.)
            p[3] = static_cast<std::uint8_t>((most * p[3] + 127) / 255);
        }
    }

    bool writePng(const std::filesystem::path &path, const RgbaImage &image, std::string &error)
    {
        std::vector<std::uint8_t> file = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
        auto be32 = [](std::vector<std::uint8_t> &v, std::uint32_t x)
        {
            for (int s = 24; s >= 0; s -= 8)
                v.push_back(static_cast<std::uint8_t>(x >> s));
        };
        auto chunk = [&](const char *type, const std::vector<std::uint8_t> &data)
        {
            be32(file, static_cast<std::uint32_t>(data.size()));
            std::vector<std::uint8_t> body(type, type + 4);
            body.insert(body.end(), data.begin(), data.end());
            file.insert(file.end(), body.begin(), body.end());
            be32(file, hldata::crc32(body.data(), static_cast<std::uint32_t>(body.size())));
        };

        std::vector<std::uint8_t> header;
        be32(header, static_cast<std::uint32_t>(image.width));
        be32(header, static_cast<std::uint32_t>(image.height));
        header.insert(header.end(), {8, 6, 0, 0, 0}); // 8 bits, RGBA, no interlace
        chunk("IHDR", header);

        // The scanlines, each led by filter type 0, wrapped in a zlib stream
        // of stored (uncompressed) blocks.
        std::vector<std::uint8_t> raw;
        for (int y = 0; y < image.height; ++y)
        {
            raw.push_back(0);
            raw.insert(raw.end(), image.at(0, y), image.at(0, y) + image.width * 4);
        }
        std::vector<std::uint8_t> zlib = {0x78, 0x01};
        std::size_t pos = 0;
        do
        {
            const std::size_t n = std::min<std::size_t>(65535, raw.size() - pos);
            zlib.push_back(pos + n == raw.size() ? 1 : 0);
            zlib.push_back(static_cast<std::uint8_t>(n));
            zlib.push_back(static_cast<std::uint8_t>(n >> 8));
            zlib.push_back(static_cast<std::uint8_t>(~n));
            zlib.push_back(static_cast<std::uint8_t>(~n >> 8));
            zlib.insert(zlib.end(), raw.begin() + pos, raw.begin() + pos + n);
            pos += n;
        } while (pos < raw.size());
        std::uint32_t a = 1, b = 0; // Adler-32
        for (std::uint8_t byte : raw)
        {
            a = (a + byte) % 65521;
            b = (b + a) % 65521;
        }
        be32(zlib, (b << 16) | a);
        chunk("IDAT", zlib);
        chunk("IEND", {});
        return writeFileAtomic(path, file, error);
    }
} // namespace hlds
