// skin_study: why a person's clothes look softer on the console than their
// face. Not a suite: a measure, made before any skin changes on the card.
//
// For each model named, its skin is made as the cook makes it
// (buildModelAtlas, at the most a skin may have, kModelSkinTexels, and the
// resident half of it, halfSkin), and for every texture it reports:
//
//   its size, its rectangle and scale in the skin, whether it is the head's;
//   texels per unit of the model standing: the game's, the skin's, the half's,
//     and how far off a texel of each is a pixel of the screen (74 degrees
//     across 256 pixels: a unit is 170 / distance pixels);
//   (b) the box filter the cook makes the skin with, against a sharper one
//       (Lanczos, three lobes) at the same size: how near each comes to the
//       game's picture, shown a texel at a time as the console shows it, and
//       how much of its contrast each keeps;
//   (c) the skin encoded as the cook encodes it (4x4, 512 colours), with 256,
//       and at 256 colours a texel (palette256): how near each comes to the
//       skin unencoded, on the whole texture and on its smooth blocks (the
//       gradients of cloth);
//   (d) the game's own texels per unit, against the head's.
//
// usage: skin_study <out folder> <game folder> <model> [<model> ...]
//
// A model is looked for in <game folder>/models, then in valve/models beside
// it. Out: clothes.csv, and crops/ with, for each texture, the game's picture
// beside the cook's (box), the sharper filter's, the encoded skin's and the
// encoded half's, each a texel of the skin shown as the console shows it.
// Those are made from the game's own textures: never put them in the
// repository.

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <vector>

#include "hlds/AtlasStudy.hpp"
#include "hlds/MdlFile.hpp"
#include "hlds/ModelAtlas.hpp"
#include "hlds/ModelCook.hpp"
#include "hlds/TextureEncoder.hpp"
#include "hlds/TextureImage.hpp"

namespace fs = std::filesystem;
using namespace hlds;

namespace
{
    std::string lower(std::string text)
    {
        for (char &c : text)
            c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        return text;
    }

    fs::path findModel(const fs::path &game, const std::string &name)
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

    double luma(const std::uint8_t *p) { return 0.299 * p[0] + 0.587 * p[1] + 0.114 * p[2]; }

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

    /// Lanczos, three lobes, each way in turn: a sharper filter than the
    /// box for the same size.
    RgbaImage lanczos(const RgbaImage &image, int width, int height)
    {
        auto kernel = [](double x)
        {
            x = std::fabs(x);
            if (x < 1e-9)
                return 1.0;
            if (x >= 3)
                return 0.0;
            const double px = M_PI * x;
            return 3 * std::sin(px) * std::sin(px / 3) / (px * px);
        };
        auto pass = [&](const std::vector<double> &in, int inW, int inH, int outW, int outH, bool across)
        {
            std::vector<double> out(static_cast<std::size_t>(outW) * outH * 3, 0);
            const int inLen = across ? inW : inH, outLen = across ? outW : outH;
            const double scale = double(outLen) / inLen;
            const double stretch = std::min(1.0, scale);
            const double reach = 3 / stretch;
            for (int o = 0; o < outLen; ++o)
            {
                const double centre = (o + 0.5) / scale - 0.5;
                const int first = static_cast<int>(std::floor(centre - reach)), last = static_cast<int>(std::ceil(centre + reach));
                std::vector<std::pair<int, double>> taps;
                double total = 0;
                for (int i = first; i <= last; ++i)
                {
                    const double w = kernel((i - centre) * stretch);
                    if (w == 0)
                        continue;
                    taps.emplace_back(std::clamp(i, 0, inLen - 1), w);
                    total += w;
                }
                const int lines = across ? outH : outW;
                for (int l = 0; l < lines; ++l)
                {
                    double sum[3] = {0, 0, 0};
                    for (const auto &[i, w] : taps)
                    {
                        const std::size_t at = across ? (static_cast<std::size_t>(l) * inW + i) : (static_cast<std::size_t>(i) * inW + l);
                        for (int c = 0; c < 3; ++c)
                            sum[c] += in[at * 3 + c] * w;
                    }
                    const std::size_t to = across ? (static_cast<std::size_t>(l) * outW + o) : (static_cast<std::size_t>(o) * outW + l);
                    for (int c = 0; c < 3; ++c)
                        out[to * 3 + c] = sum[c] / total;
                }
            }
            return out;
        };
        std::vector<double> start(static_cast<std::size_t>(image.width) * image.height * 3);
        for (std::size_t i = 0; i < start.size() / 3; ++i)
            for (int c = 0; c < 3; ++c)
                start[i * 3 + c] = image.rgba[i * 4 + c];
        const std::vector<double> wide = pass(start, image.width, image.height, width, image.height, true);
        const std::vector<double> done = pass(wide, width, image.height, width, height, false);
        RgbaImage out;
        out.width = width;
        out.height = height;
        out.rgba.resize(static_cast<std::size_t>(width) * height * 4);
        for (std::size_t i = 0; i < done.size() / 3; ++i)
        {
            for (int c = 0; c < 3; ++c)
                out.rgba[i * 4 + c] = static_cast<std::uint8_t>(std::clamp(std::lround(done[i * 3 + c]), 0L, 255L));
            out.rgba[i * 4 + 3] = 255;
        }
        return out;
    }

    /// ptexconv on `image` with `args` (a format and its settings), decoded
    /// back to true colour. `bytes`: what it comes to on the card.
    bool ptexconv(const fs::path &exe, const fs::path &temp, const RgbaImage &image, const std::string &args,
                  RgbaImage &out, std::size_t &bytes, std::string &error)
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
    RgbaImage region(const RgbaImage &skin, const AtlasRect &rect, int shrink)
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

    /// The game's texel (x, y) as `shown` (the texture at another size) shows
    /// it: its nearest texel.
    const std::uint8_t *nearestOf(const RgbaImage &shown, int x, int y, int width, int height)
    {
        const int u = std::min(shown.width - 1, (2 * x + 1) * shown.width / (2 * width));
        const int v = std::min(shown.height - 1, (2 * y + 1) * shown.height / (2 * height));
        return shown.at(u, v);
    }

    Error againstGame(const AtlasStudyTexture &texture, const RgbaImage &shown)
    {
        Error e;
        for (int y = 0; y < texture.height; ++y)
            for (int x = 0; x < texture.width; ++x)
                if (texture.seen[static_cast<std::size_t>(y) * texture.width + x])
                    e.add(texture.picture.at(x, y), nearestOf(shown, x, y, texture.width, texture.height));
        return e;
    }

    double contrast(const RgbaImage &image)
    {
        double sum = 0, squares = 0;
        const double n = double(image.width) * image.height;
        for (int y = 0; y < image.height; ++y)
            for (int x = 0; x < image.width; ++x)
            {
                const double l = luma(image.at(x, y));
                sum += l;
                squares += l * l;
            }
        const double mean = sum / n;
        return std::sqrt(std::max(0.0, squares / n - mean * mean));
    }

    /// Two pictures of a texture, the same size: all of it, and only its 4 x 4
    /// blocks (of the skin's grid) that are smooth -- a gradient, not flat,
    /// with no edge in it (a range of light of 6 to 40).
    void againstSkin(const RgbaImage &plain, const RgbaImage &encoded, const AtlasRect &rect, int shrink, Error &all,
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

    /// The game's picture and what each way shows of it, side by side, each
    /// at the game's size (a texel of the skin shown as the console shows it).
    RgbaImage strip(const AtlasStudyTexture &texture, const std::vector<const RgbaImage *> &ways)
    {
        RgbaImage out;
        const int w = texture.width, h = texture.height, gap = 4;
        out.width = (w + gap) * static_cast<int>(ways.size() + 1) - gap;
        out.height = h;
        out.rgba.assign(static_cast<std::size_t>(out.width) * h * 4, 0);
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x)
            {
                std::copy(texture.picture.at(x, y), texture.picture.at(x, y) + 4, out.at(x, y));
                for (std::size_t k = 0; k < ways.size(); ++k)
                {
                    const std::uint8_t *p = nearestOf(*ways[k], x, y, w, h);
                    std::uint8_t *to = out.at(static_cast<int>((k + 1) * (w + gap)) + x, y);
                    std::copy(p, p + 3, to);
                    to[3] = 255;
                }
            }
        return out;
    }
} // namespace

int main(int argc, char **argv)
{
    if (argc < 4)
    {
        std::fprintf(stderr, "usage: skin_study <out folder> <game folder> <model> [<model> ...]\n");
        return 2;
    }
    const fs::path out = argv[1], game = argv[2];
    const fs::path exe = findPtexconv({});
    if (exe.empty())
    {
        std::fprintf(stderr, "skin_study: no ptexconv\n");
        return 1;
    }
    std::error_code ec;
    fs::create_directories(out / "crops", ec);
    const fs::path temp = out / "tmp";
    fs::create_directories(temp, ec);
    FILE *csv = std::fopen((out / "clothes.csv").string().c_str(), "w");
    if (csv == nullptr)
        return 1;
    std::fprintf(csv, "model,skin,scale,texture,name,w,h,head,area,seen,rot,rw,rh,sx,sy,game_tpu,skin_tpu,half_tpu,"
                      "pixel_at_skin,pixel_at_half,psnr_box,psnr_lanczos,contrast_game,contrast_box,contrast_lanczos,"
                      "enc512,enc256,pal256,smooth512,smooth256,smoothpal256,game_box512,game_half512\n");
    for (int a = 3; a < argc; ++a)
    {
        const std::string name = argv[a];
        const fs::path file = findModel(game, name);
        MdlFile mdl;
        std::string error;
        if (file.empty() || !mdl.load(file, error))
        {
            std::fprintf(stderr, "skin_study: %s: %s\n", name.c_str(), file.empty() ? "not found" : error.c_str());
            continue;
        }
        const AtlasStudyModel study = atlasStudyModel(mdl);
        const std::vector<bool> onHead = modelHeadTextures(mdl);
        RgbaImage skin;
        std::vector<AtlasRect> rects;
        int scale = 0;
        buildModelAtlas(mdl.textures, skin, rects, kModelSkinTexels, &scale, &onHead);
        if (skin.width == 0)
            continue;
        const RgbaImage half = halfSkin(skin);
        RgbaImage enc512, enc256, pal256, half512;
        std::size_t bytes = 0;
        if (!ptexconv(exe, temp, skin, "-f tex4x4 -cm 512", enc512, bytes, error) ||
            !ptexconv(exe, temp, skin, "-f tex4x4 -cm 256", enc256, bytes, error) ||
            !ptexconv(exe, temp, skin, "-f palette256", pal256, bytes, error) ||
            !ptexconv(exe, temp, half, "-f tex4x4 -cm 512", half512, bytes, error))
        {
            std::fprintf(stderr, "skin_study: %s: %s\n", name.c_str(), error.c_str());
            continue;
        }
        writePng(out / "crops" / (name + "_skin.png"), skin, error);
        writePng(out / "crops" / (name + "_skin512.png"), enc512, error);
        std::printf("%s: skin %dx%d, scale %d/1024 (head %d/1024)\n", name.c_str(), skin.width, skin.height, scale,
                    std::min(kAtlasScaleOne, 2 * scale));
        for (std::size_t t = 0; t < mdl.textures.size(); ++t)
        {
            const AtlasStudyTexture &texture = study.textures[t];
            const AtlasRect &rect = rects[t];
            if (texture.seenTexels == 0 || texture.area <= 0)
                continue;
            const bool head = t < onHead.size() && onHead[t];
            const RgbaImage box = region(skin, rect, 1);
            const RgbaImage sharp = lanczos(texture.picture, box.width, box.height);
            const RgbaImage boxEnc = region(enc512, rect, 1), halfEnc = region(half512, rect, 2);
            const double sx = double(box.width) / texture.width, sy = double(box.height) / texture.height;
            const double gameTpu = std::sqrt(texture.seenTexels / texture.area);
            const double skinTpu = gameTpu * std::sqrt(sx * sy), halfTpu = skinTpu / 2;
            // (A unit is 170 / distance pixels across: 128 / tan 37 degrees.)
            const double pixelsPerUnitAtOne = 128.0 / std::tan(37.0 * M_PI / 180.0);
            Error e512, s512, e256, s256, eP, sP;
            againstSkin(skin, enc512, rect, 1, e512, s512);
            againstSkin(skin, enc256, rect, 1, e256, s256);
            againstSkin(skin, pal256, rect, 1, eP, sP);
            std::fprintf(csv,
                         "%s,%dx%d,%d,%zu,%s,%d,%d,%d,%.0f,%d,%d,%d,%d,%.3f,%.3f,%.3f,%.3f,%.3f,%.0f,%.0f,%.2f,%.2f,%.1f,%.1f,"
                         "%.1f,%.2f,%.2f,%.2f,%.2f,%.2f,%.2f,%.2f,%.2f\n",
                         name.c_str(), skin.width, skin.height, scale, t, texture.width > 0 ? mdl.textures[t].name.c_str() : "",
                         texture.width, texture.height, head ? 1 : 0, texture.area, texture.seenTexels, rect.rotated ? 1 : 0,
                         box.width, box.height, sx, sy, gameTpu, skinTpu, halfTpu, pixelsPerUnitAtOne / skinTpu,
                         pixelsPerUnitAtOne / halfTpu, againstGame(texture, box).psnr(), againstGame(texture, sharp).psnr(),
                         contrast(texture.picture), contrast(box), contrast(sharp), e512.psnr(), e256.psnr(), eP.psnr(),
                         s512.psnr(), s256.psnr(), sP.psnr(), againstGame(texture, boxEnc).psnr(),
                         againstGame(texture, halfEnc).psnr());
            const RgbaImage shown = strip(texture, {&box, &sharp, &boxEnc, &halfEnc});
            writePng(out / "crops" / (name + "_" + std::to_string(t) + (head ? "_head" : "") + ".png"), shown, error);
        }
    }
    std::fclose(csv);
    fs::remove_all(temp, ec);
    return 0;
}
