// ptexconv's settings on people's skins and on sprites: what each gives
// against the picture it was made from, how many bytes, and whether three
// runs give the same bytes. A study tool, not a suite.
//
//   ptex_study <out folder> <game folder> <models...> [-- <sprites...>] [--- <map>:<texture>@WxH...]
//
// Skins are laid out as the cook lays a map's out (the density share, sizes
// between powers of two), the full copy and the half one. A map's texture
// is taken to WxH as the cook takes it, and tried in each form a
// texture with something to read on it could have. Writes <out>/skins.csv,
// <out>/sprites.csv, <out>/textures.csv and side-by-side crops in
// <out>/crops.

#include <chrono>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <map>
#include <regex>
#include <string>
#include <vector>

#include "hlds/BspFile.hpp"
#include "hlds/MdlFile.hpp"
#include "hlds/ModelAtlas.hpp"
#include "hlds/ModelCook.hpp"
#include "hlds/SpriteCook.hpp"
#include "hlds/TextureEncoder.hpp"
#include "hlds/TextureImage.hpp"
#include "hlds/WadFile.hpp"
#include "SkinStudyKit.hpp"

namespace fs = std::filesystem;
using namespace hlds;
using namespace skinkit;

namespace
{
    std::uint64_t fnv(const PtexBins &bins)
    {
        std::uint64_t h = 1469598103934665603ull;
        for (const std::vector<std::uint8_t> *part : {&bins.tex, &bins.pal, &bins.idx})
        {
            for (std::uint8_t b : *part)
                h = (h ^ b) * 1099511628211ull;
            h = (h ^ 0xff) * 1099511628211ull;
        }
        return h;
    }

    struct Encoded
    {
        RgbaImage image;
        std::size_t bytes = 0;
        int colours = 0;
        bool same = true; ///< three runs, one result
        double ms = 0;
    };

    bool encode(const fs::path &exe, const fs::path &temp, const RgbaImage &image, const std::string &args,
                Encoded &out, std::string &error, PtexBins *keep = nullptr)
    {
        std::uint64_t first = 0;
        for (int run = 0; run < 3; ++run)
        {
            RgbaImage image2;
            std::size_t bytes = 0;
            PtexBins bins;
            const auto start = std::chrono::steady_clock::now();
            if (!ptexconv(exe, temp, image, args, image2, bytes, error, &bins))
                return false;
            out.ms += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count() / 3;
            const std::uint64_t hash = fnv(bins);
            if (run == 0)
            {
                first = hash;
                out.image = std::move(image2);
                out.bytes = bytes;
                out.colours = static_cast<int>(bins.pal.size() / 2);
                if (keep)
                    *keep = std::move(bins);
            }
            else if (hash != first)
                out.same = false;
        }
        return true;
    }

    /// `pictures` side by side, each `zoom` times, a gap between.
    void writeStrip(const fs::path &path, const std::vector<RgbaImage> &pictures, int zoom)
    {
        RgbaImage out;
        for (const RgbaImage &p : pictures)
        {
            out.width += p.width * zoom + 2;
            out.height = std::max(out.height, p.height * zoom);
        }
        out.rgba.assign(static_cast<std::size_t>(out.width) * out.height * 4, 0);
        for (std::size_t i = 3; i < out.rgba.size(); i += 4)
            out.rgba[i] = 255;
        int x0 = 0;
        for (const RgbaImage &p : pictures)
        {
            for (int y = 0; y < p.height * zoom; ++y)
                for (int x = 0; x < p.width * zoom; ++x)
                {
                    const std::uint8_t *from = p.at(x / zoom, y / zoom);
                    std::copy(from, from + 4, out.at(x0 + x, y));
                }
            x0 += p.width * zoom + 2;
        }
        std::string error;
        writePng(path, out, error);
    }

    fs::path findSprite(const fs::path &game, const std::string &name)
    {
        for (const fs::path &folder : {game / "sprites", game.parent_path() / "valve" / "sprites"})
        {
            std::error_code ec;
            for (const auto &entry : fs::directory_iterator(folder, ec))
                if (lower(entry.path().filename().string()) == lower(name) + ".spr")
                    return entry.path();
        }
        return {};
    }

    const char *kSkinArgs[] = {
        "-f tex4x4 -cm 512",         "-f tex4x4 -cm 256",         "-f tex4x4 -cm 768",
        "-f tex4x4 -cm 1024",        "-f tex4x4 -cm 512 -be",     "-f tex4x4 -cm 512 -bb 15",
        "-f tex4x4 -cm 512 -bb 25",  "-f tex4x4 -cm 512 -bb 30",  "-f tex4x4 -cm 512 -bc 15",
        "-f tex4x4 -cm 512 -bc 25",  "-f tex4x4 -cm 512 -d 10",   "-f tex4x4 -cm 512 -d 20",
        "-f tex4x4 -cm 1024 -be",    "-f palette256",
    };

    const char *kTextureArgs[] = {
        "-f tex4x4 -cm 128", "-f tex4x4 -cm 256", "-f tex4x4 -cm 512", "-f palette16", "-f palette256",
    };

    /// A map's texture, from the map itself or its WADs (the game's, then
    /// Half-Life's).
    bool readMapTexture(const fs::path &game, const std::string &map, const std::string &texture, IndexedImage &out,
                        std::string &error)
    {
        BspFile bsp;
        fs::path path = game / "maps" / (map + ".bsp");
        if (!fs::exists(path))
            path = game.parent_path() / "valve" / "maps" / (map + ".bsp");
        if (!bsp.load(path, error))
            return false;
        for (const BspTexture &tex : bsp.textures)
            if (tex.embedded && tex.name == texture && tex.pixels.size() == std::size_t(tex.width) * tex.height &&
                tex.palette.size() >= 768)
            {
                out.width = tex.width;
                out.height = tex.height;
                out.pixels = tex.pixels;
                out.palette = tex.palette;
                return true;
            }
        std::smatch m;
        static const std::regex wadKey("\"wad\"\\s*\"([^\"]*)\"");
        const std::string key = std::regex_search(bsp.entities, m, wadKey) ? m[1].str() : "";
        WadSet wads;
        std::vector<std::string> missing;
        wads.openForMap(std::vector<fs::path>{game, game.parent_path() / "valve"}, key, missing);
        return wads.read(texture, out, error);
    }

    /// Where a picture has lines or letters: texels a strong step of light
    /// from a neighbour, and the texels next to them.
    std::vector<char> edgeMask(const RgbaImage &image)
    {
        std::vector<char> edge(static_cast<std::size_t>(image.width) * image.height, 0);
        for (int y = 0; y < image.height; ++y)
            for (int x = 0; x < image.width; ++x)
            {
                const double l = luma(image.at(x, y));
                bool strong = false;
                if (x + 1 < image.width)
                    strong = strong || std::abs(l - luma(image.at(x + 1, y))) > 32;
                if (y + 1 < image.height)
                    strong = strong || std::abs(l - luma(image.at(x, y + 1))) > 32;
                if (!strong)
                    continue;
                for (int dy = -1; dy <= 1; ++dy)
                    for (int dx = -1; dx <= 1; ++dx)
                        if (x + dx >= 0 && x + dx < image.width && y + dy >= 0 && y + dy < image.height)
                            edge[static_cast<std::size_t>(y + dy) * image.width + x + dx] = 1;
            }
        return edge;
    }

    const char *kSpriteArgs[] = {
        "-f a3i5 -cm 32",           "-f a3i5 -cm 32 -d 20",      "-f a3i5 -cm 32 -d 20 -da",
        "-f a3i5 -cm 32 -d 40 -da", "-f a5i3 -cm 8",             "-f a5i3 -cm 8 -d 20",
        "-f a5i3 -cm 8 -d 20 -da",  "-f a5i3 -cm 8 -d 40 -da",
    };
} // namespace

int main(int argc, char **argv)
{
    if (argc < 4)
    {
        std::fprintf(stderr, "usage: ptex_study <out folder> <game folder> <models...> [-- <sprites...>]\n");
        return 2;
    }
    const fs::path out = argv[1], game = argv[2];
    const fs::path exe = findPtexconv({});
    if (exe.empty())
    {
        std::fprintf(stderr, "ptex_study: no ptexconv\n");
        return 1;
    }
    std::error_code ec;
    fs::create_directories(out / "crops", ec);
    const fs::path temp = out / "tmp";
    fs::create_directories(temp, ec);
    std::vector<std::string> models, sprites, pictures;
    int list = 0;
    for (int a = 3; a < argc; ++a)
    {
        if (std::string(argv[a]) == "--")
            list = 1;
        else if (std::string(argv[a]) == "---")
            list = 2;
        else
            (list == 0 ? models : list == 1 ? sprites : pictures).push_back(argv[a]);
    }

    FILE *csv = std::fopen((out / "skins.csv").string().c_str(), "w");
    if (!csv)
        return 1;
    std::fprintf(csv, "model,copy,size,args,bytes,colours,same,ms,psnr_all,psnr_smooth,psnr_clothes,psnr_clothes_smooth,"
                      "psnr_head,psnr_head_smooth\n");
    for (const std::string &name : models)
    {
        const fs::path file = findModel(game, name);
        MdlFile mdl;
        std::string error;
        if (file.empty() || !mdl.load(file, error))
        {
            std::fprintf(stderr, "ptex_study: %s: %s\n", name.c_str(), file.empty() ? "not found" : error.c_str());
            continue;
        }
        const std::vector<bool> onHead = modelHeadTextures(mdl);
        const std::vector<AtlasDensity> density = modelTextureDensities(mdl);
        AtlasChoice choice;
        choice.density = &density;
        choice.between = true;
        RgbaImage skin;
        std::vector<AtlasRect> rects;
        int scale = 0;
        buildModelAtlas(mdl.textures, skin, rects, kModelSkinTexels, &scale, &onHead, choice);
        if (skin.width == 0)
            continue;
        const RgbaImage half = halfSkin(skin);
        // The largest texture off the head, for the crops.
        std::size_t clothes = rects.size();
        for (std::size_t t = 0; t < rects.size(); ++t)
            if (!(t < onHead.size() && onHead[t]) &&
                (clothes == rects.size() || rects[t].w * rects[t].h > rects[clothes].w * rects[clothes].h))
                clothes = t;
        std::printf("%s: skin %dx%d\n", name.c_str(), skin.width, skin.height);
        for (int copy = 0; copy < 2; ++copy)
        {
            const RgbaImage &plain = copy == 0 ? skin : half;
            const int shrink = copy == 0 ? 1 : 2;
            std::vector<RgbaImage> strip;
            if (clothes < rects.size())
                strip.push_back(region(plain, rects[clothes], shrink));
            for (const char *args : kSkinArgs)
            {
                Encoded encoded;
                if (!encode(exe, temp, plain, args, encoded, error))
                {
                    std::fprintf(stderr, "ptex_study: %s: %s\n", name.c_str(), error.c_str());
                    continue;
                }
                Error all, smooth, cloth, clothSmooth, head, headSmooth;
                for (std::size_t t = 0; t < rects.size(); ++t)
                {
                    if (rects[t].w <= 0 || rects[t].h <= 0)
                        continue;
                    const bool onIt = t < onHead.size() && onHead[t];
                    againstSkin(plain, encoded.image, rects[t], shrink, onIt ? head : cloth, onIt ? headSmooth : clothSmooth);
                    againstSkin(plain, encoded.image, rects[t], shrink, all, smooth);
                }
                std::fprintf(csv, "%s,%s,%dx%d,%s,%zu,%d,%d,%.0f,%.2f,%.2f,%.2f,%.2f,%.2f,%.2f\n", name.c_str(),
                             copy == 0 ? "full" : "half", plain.width, plain.height, args, encoded.bytes, encoded.colours,
                             encoded.same ? 1 : 0, encoded.ms, all.psnr(), smooth.psnr(), cloth.psnr(), clothSmooth.psnr(),
                             head.psnr(), headSmooth.psnr());
                std::fflush(csv);
                if (clothes < rects.size())
                    strip.push_back(region(encoded.image, rects[clothes], shrink));
            }
            if (!strip.empty())
                writeStrip(out / "crops" / (name + (copy == 0 ? "_full" : "_half") + ".png"), strip, copy == 0 ? 3 : 6);
        }
    }
    std::fclose(csv);

    csv = std::fopen((out / "sprites.csv").string().c_str(), "w");
    if (!csv)
        return 1;
    std::fprintf(csv, "sprite,size,args,bytes,colours,same,error\n");
    for (const std::string &name : sprites)
    {
        const fs::path file = findSprite(game, name);
        SprFile spr;
        std::string error;
        CookedSprite cooked;
        if (file.empty() || !spr.load(file, error) || !cookSprite(spr, 64, 16, false, cooked, error))
        {
            std::fprintf(stderr, "ptex_study: %s: %s\n", name.c_str(), file.empty() ? "not found" : error.c_str());
            continue;
        }
        std::vector<RgbaImage> strip{cooked.atlas};
        for (const char *args : kSpriteArgs)
        {
            Encoded encoded;
            PtexBins bins;
            if (!encode(exe, temp, cooked.atlas, args, encoded, error, &bins))
            {
                std::fprintf(stderr, "ptex_study: %s: %s\n", name.c_str(), error.c_str());
                continue;
            }
            CookedTexture texture;
            texture.width = cooked.atlas.width;
            texture.height = cooked.atlas.height;
            texture.format = std::string(args).find("a3i5") != std::string::npos ? TextureFormat::A3I5 : TextureFormat::A5I3;
            texture.texels = bins.tex;
            texture.palette = bins.pal;
            const double sum = spriteAtlasError(cooked.atlas, texture);
            const double texels = double(cooked.atlas.width) * cooked.atlas.height;
            std::fprintf(csv, "%s,%dx%d,%s,%zu,%d,%d,%.1f\n", name.c_str(), cooked.atlas.width, cooked.atlas.height, args,
                         encoded.bytes, encoded.colours, encoded.same ? 1 : 0, sum < 0 ? -1.0 : sum / texels);
            // (Shown over grey: what a dithered alpha looks like on screen.)
            RgbaImage over = encoded.image;
            for (std::size_t i = 0; i + 3 < over.rgba.size(); i += 4)
            {
                const int a = over.rgba[i + 3];
                for (int c = 0; c < 3; ++c)
                    over.rgba[i + c] = static_cast<std::uint8_t>((over.rgba[i + c] * a + 96 * (255 - a)) / 255);
                over.rgba[i + 3] = 255;
            }
            strip.push_back(over);
        }
        RgbaImage &first = strip.front();
        for (std::size_t i = 0; i + 3 < first.rgba.size(); i += 4)
        {
            const int a = first.rgba[i + 3];
            for (int c = 0; c < 3; ++c)
                first.rgba[i + c] = static_cast<std::uint8_t>((first.rgba[i + c] * a + 96 * (255 - a)) / 255);
            first.rgba[i + 3] = 255;
        }
        writeStrip(out / "crops" / ("spr_" + name + ".png"), strip, 2);
    }
    std::fclose(csv);

    csv = std::fopen((out / "textures.csv").string().c_str(), "w");
    if (!csv)
        return 1;
    std::fprintf(csv, "picture,size,args,bytes,colours,same,psnr_all,psnr_edges\n");
    for (const std::string &item : pictures)
    {
        const std::size_t at = item.rfind('@'), by = item.rfind('x');
        if (at == std::string::npos || by == std::string::npos || by < at)
            continue;
        const std::string where = item.substr(0, at);
        const std::size_t colon = where.find(':');
        if (colon == std::string::npos)
            continue;
        const std::string mapName = where.substr(0, colon), texture = lower(where.substr(colon + 1));
        const int w = std::atoi(item.substr(at + 1, by - at - 1).c_str()), h = std::atoi(item.substr(by + 1).c_str());
        IndexedImage indexed;
        std::string error;
        if (!readMapTexture(game, mapName, texture, indexed, error))
        {
            std::fprintf(stderr, "ptex_study: %s: %s\n", item.c_str(), error.c_str());
            continue;
        }
        const RgbaImage picture = toRgba(indexed, texture[0] == '{');
        const fs::path path = texture;
        const RgbaImage plain = resample(picture, w, h);
        const std::vector<char> edge = edgeMask(plain);
        const std::string name = path.stem().string() + "_" + std::to_string(w) + "x" + std::to_string(h);
        std::vector<RgbaImage> strip{plain};
        for (const char *args : kTextureArgs)
        {
            Encoded encoded;
            if (!encode(exe, temp, plain, args, encoded, error))
            {
                std::fprintf(stderr, "ptex_study: %s: %s\n", name.c_str(), error.c_str());
                continue;
            }
            Error all, edges;
            for (int y = 0; y < h; ++y)
                for (int x = 0; x < w; ++x)
                {
                    all.add(plain.at(x, y), encoded.image.at(x, y));
                    if (edge[static_cast<std::size_t>(y) * w + x])
                        edges.add(plain.at(x, y), encoded.image.at(x, y));
                }
            std::fprintf(csv, "%s,%dx%d,%s,%zu,%d,%d,%.2f,%.2f\n", path.stem().string().c_str(), w, h, args,
                         encoded.bytes, encoded.colours, encoded.same ? 1 : 0, all.psnr(), edges.psnr());
            strip.push_back(encoded.image);
        }
        writeStrip(out / "crops" / ("tex_" + name + ".png"), strip, 2);
    }
    std::fclose(csv);
    fs::remove_all(temp, ec);
    return 0;
}
