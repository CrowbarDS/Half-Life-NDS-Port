// What the skin studies share (skin_study, ptex_study): a model found by
// name, a skin texture's region, ptexconv run on a picture and read back,
// and how near one picture comes to another. Tools, not suites.

#pragma once

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <vector>

#include "hlds/ModelAtlas.hpp"
#include "hlds/TextureEncoder.hpp"
#include "hlds/TextureImage.hpp"

namespace skinkit
{
    namespace fs = std::filesystem;
    using namespace hlds;

    inline std::string lower(std::string text)
    {
        for (char &c : text)
            c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        return text;
    }

    inline fs::path findModel(const fs::path &game, const std::string &name)
    {
        for (const fs::path &folder : {game / "models", game.parent_path() / "valve" / "models"})
        {
            std::error_code ec;
            for (const auto &entry : fs::directory_iterator(folder, ec))
            {
                if (lower(entry.path().filename().string()) == lower(name) + ".mdl")
                    return entry.path();
            }
        }
        return {};
    }

    inline double luma(const std::uint8_t *p) { return 0.299 * p[0] + 0.587 * p[1] + 0.114 * p[2]; }

    struct Error
    {
        double sum = 0;
        double count = 0;
        void add(const std::uint8_t *a, const std::uint8_t *b)
        {
            for (int c = 0; c < 3; ++c)
            {
                const double d = double(a[c]) - double(b[c]);
                sum += d * d;
            }
            count += 3;
        }
        double psnr() const
        {
            if (count == 0)
                return 0;
            const double mse = sum / count;
            return mse <= 0 ? 99.0 : 10.0 * std::log10(255.0 * 255.0 / mse);
        }
    };

    /// What ptexconv wrote: texels, palette, 4x4 block index.
    struct PtexBins
    {
        std::vector<std::uint8_t> tex, pal, idx;
    };

    /// ptexconv on `image` with `args` (a format and its settings), decoded
    /// back to true colour. `bytes`: what it comes to on the card. `raw`,
    /// if given: the files themselves.
    inline bool ptexconv(const fs::path &exe, const fs::path &temp, const RgbaImage &image, const std::string &args,
                         RgbaImage &out, std::size_t &bytes, std::string &error, PtexBins *raw = nullptr)
    {
        static int counter = 0;
        const fs::path base = temp / ("s" + std::to_string(counter++));
        fs::path png = base;
        png += ".png";
        if (!writePng(png, image, error))
            return false;
        const std::string command = "\"" + exe.string() + "\" -gt -ob " + args + " -o \"" + base.string() + "\" \"" +
                                    png.string() + "\" > /dev/null 2>&1";
        const int status = std::system(command.c_str());
        auto read = [&](const char *suffix)
        {
            fs::path path = base;
            path += suffix;
            std::vector<std::uint8_t> data;
            if (FILE *f = std::fopen(path.string().c_str(), "rb"))
            {
                std::fseek(f, 0, SEEK_END);
                data.resize(static_cast<std::size_t>(std::ftell(f)));
                std::fseek(f, 0, SEEK_SET);
                if (std::fread(data.data(), 1, data.size(), f) != data.size())
                    data.clear();
                std::fclose(f);
            }
            std::error_code ec;
            fs::remove(path, ec);
            return data;
        };
        const std::vector<std::uint8_t> tex = read("_tex.bin"), pal = read("_pal.bin"), idx = read("_idx.bin");
        std::error_code ec;
        fs::remove(png, ec);
        if (status != 0 || tex.empty() || pal.empty())
        {
            error = "ptexconv " + args + " failed";
            return false;
        }
        bytes = tex.size() + pal.size() + idx.size();
        if (raw)
            *raw = {tex, pal, idx};
        out = RgbaImage();
        out.width = image.width;
        out.height = image.height;
        out.rgba.assign(static_cast<std::size_t>(image.width) * image.height * 4, 255);
        auto colour = [&](int i, std::uint8_t *to)
        {
            const int c = 2 * i + 1 < static_cast<int>(pal.size()) ? pal[2 * i] | (pal[2 * i + 1] << 8) : 0;
            to[0] = static_cast<std::uint8_t>((c & 31) << 3);
            to[1] = static_cast<std::uint8_t>(((c >> 5) & 31) << 3);
            to[2] = static_cast<std::uint8_t>(((c >> 10) & 31) << 3);
        };
        if (args.find("tex4x4") != std::string::npos || args.find("a3i5") != std::string::npos ||
            args.find("a5i3") != std::string::npos)
        {
            CookedTexture cooked;
            cooked.width = image.width;
            cooked.height = image.height;
            cooked.format = args.find("a3i5") != std::string::npos   ? TextureFormat::A3I5
                            : args.find("a5i3") != std::string::npos ? TextureFormat::A5I3
                                                                    : TextureFormat::Tex4x4;
            cooked.texels = tex;
            cooked.index = idx;
            cooked.palette = pal;
            return decodeTexture(cooked, out, error);
        }
        const bool sixteen = args.find("palette16") != std::string::npos;
        for (int i = 0; i < image.width * image.height; ++i)
        {
            const int index = sixteen ? (tex[static_cast<std::size_t>(i / 2)] >> ((i & 1) * 4)) & 15 : tex[static_cast<std::size_t>(i)];
            colour(index, &out.rgba[static_cast<std::size_t>(i) * 4]);
        }
        return true;
    }

    /// The upright texture as `skin` holds it in `rect` (halved by `shrink`).
    inline RgbaImage region(const RgbaImage &skin, const AtlasRect &rect, int shrink)
    {
        RgbaImage out;
        const int w = rect.w / shrink, h = rect.h / shrink;
        out.width = rect.rotated ? h : w;
        out.height = rect.rotated ? w : h;
        out.rgba.resize(static_cast<std::size_t>(out.width) * out.height * 4);
        for (int v = 0; v < out.height; ++v)
            for (int u = 0; u < out.width; ++u)
            {
                const std::uint8_t *from = rect.rotated ? skin.at(rect.x / shrink + v, rect.y / shrink + u)
                                                        : skin.at(rect.x / shrink + u, rect.y / shrink + v);
                std::copy(from, from + 4, out.at(u, v));
            }
        return out;
    }

    /// Two pictures of a texture, the same size: all of it, and only its 4 x 4
    /// blocks (of the skin's grid) that are smooth -- a gradient, not flat,
    /// with no edge in it (a range of light of 6 to 40).
    inline void againstSkin(const RgbaImage &plain, const RgbaImage &encoded, const AtlasRect &rect, int shrink, Error &all,
                     Error &smooth)
    {
        const int x0 = rect.x / shrink, y0 = rect.y / shrink, w = rect.w / shrink, h = rect.h / shrink;
        for (int by = y0; by + 4 <= y0 + h; by += 4)
            for (int bx = x0; bx + 4 <= x0 + w; bx += 4)
            {
                double least = 1e9, most = -1e9;
                for (int y = by; y < by + 4; ++y)
                    for (int x = bx; x < bx + 4; ++x)
                    {
                        const double l = luma(plain.at(x, y));
                        least = std::min(least, l);
                        most = std::max(most, l);
                    }
                const bool gradient = most - least >= 6 && most - least <= 40;
                for (int y = by; y < by + 4; ++y)
                    for (int x = bx; x < bx + 4; ++x)
                    {
                        all.add(plain.at(x, y), encoded.at(x, y));
                        if (gradient)
                            smooth.add(plain.at(x, y), encoded.at(x, y));
                    }
            }
    }
} // namespace skinkit
