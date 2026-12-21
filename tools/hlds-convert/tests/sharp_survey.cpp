// Which of a game's textures have something to read on them (kSharpTextures'
// candidates): for every texture of every map, how much of the world it
// covers and how often it repeats there, and how much detail its picture
// has and loses at half and a quarter of its size. A study tool, not a
// suite.
//
//   sharp_survey <game folder> [<valve folder> [<pictures folder>]] > survey.csv
//
// With a pictures folder, each texture's picture is written there once.
//
// One row per map and texture: map, texture, w, h, faces, area (square
// units), repeats (picture copies over that area), edges (share of
// neighbouring texels a strong step of light apart), psnr2 and psnr4 (the
// picture against itself taken down by 2 or 4 and back up).

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <map>
#include <regex>
#include <string>
#include <vector>

#include "hlds/BspFile.hpp"
#include "hlds/TextureImage.hpp"
#include "hlds/WadFile.hpp"

namespace fs = std::filesystem;
using namespace hlds;

namespace
{
    double luma(const std::uint8_t *p) { return 0.299 * p[0] + 0.587 * p[1] + 0.114 * p[2]; }

    /// The share of neighbouring texels more than 48 apart in light.
    double edges(const RgbaImage &image)
    {
        long strong = 0, pairs = 0;
        for (int y = 0; y < image.height; ++y)
            for (int x = 0; x < image.width; ++x)
            {
                const double l = luma(image.at(x, y));
                if (x + 1 < image.width)
                {
                    strong += std::abs(l - luma(image.at(x + 1, y))) > 48;
                    ++pairs;
                }
                if (y + 1 < image.height)
                {
                    strong += std::abs(l - luma(image.at(x, y + 1))) > 48;
                    ++pairs;
                }
            }
        return pairs ? double(strong) / pairs : 0;
    }

    /// The picture against itself boxed down by `by` and back up.
    double keeps(const RgbaImage &image, int by)
    {
        if (image.width < by || image.height < by)
            return 99;
        double sum = 0;
        long count = 0;
        for (int by0 = 0; by0 + by <= image.height; by0 += by)
            for (int bx0 = 0; bx0 + by <= image.width; bx0 += by)
            {
                double mean[3] = {0, 0, 0};
                for (int y = by0; y < by0 + by; ++y)
                    for (int x = bx0; x < bx0 + by; ++x)
                        for (int c = 0; c < 3; ++c)
                            mean[c] += image.at(x, y)[c];
                for (double &m : mean)
                    m /= by * by;
                for (int y = by0; y < by0 + by; ++y)
                    for (int x = bx0; x < bx0 + by; ++x)
                        for (int c = 0; c < 3; ++c)
                        {
                            const double d = image.at(x, y)[c] - mean[c];
                            sum += d * d;
                            ++count;
                        }
            }
        const double mse = count ? sum / count : 0;
        return mse <= 0 ? 99 : 10 * std::log10(255.0 * 255.0 / mse);
    }

    double faceArea(const BspFile &bsp, const BspFace &face)
    {
        std::vector<const float *> points;
        for (int e = 0; e < face.edgeCount; ++e)
        {
            const std::int32_t se = bsp.surfEdges[static_cast<std::size_t>(face.firstEdge + e)];
            const BspEdge &edge = bsp.edges[static_cast<std::size_t>(std::abs(se))];
            points.push_back(bsp.vertices[se >= 0 ? edge.v[0] : edge.v[1]].point);
        }
        double n[3] = {0, 0, 0};
        for (std::size_t i = 1; i + 1 < points.size(); ++i)
        {
            double a[3], b[3];
            for (int c = 0; c < 3; ++c)
            {
                a[c] = points[i][c] - points[0][c];
                b[c] = points[i + 1][c] - points[0][c];
            }
            n[0] += a[1] * b[2] - a[2] * b[1];
            n[1] += a[2] * b[0] - a[0] * b[2];
            n[2] += a[0] * b[1] - a[1] * b[0];
        }
        return 0.5 * std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
    }
} // namespace

int main(int argc, char **argv)
{
    if (argc < 2)
    {
        std::fprintf(stderr, "usage: sharp_survey <game folder> [<valve folder> [<pictures folder>]] > survey.csv\n");
        return 2;
    }
    const fs::path game = argv[1];
    std::vector<fs::path> folders{game};
    if (argc > 2)
        folders.push_back(argv[2]);
    const fs::path pictures = argc > 3 ? fs::path(argv[3]) : fs::path();
    std::vector<fs::path> maps;
    std::error_code ec;
    for (const auto &entry : fs::directory_iterator(game / "maps", ec))
        if (entry.path().extension() == ".bsp")
            maps.push_back(entry.path());
    std::sort(maps.begin(), maps.end());
    std::printf("map,texture,w,h,faces,area,repeats,edges,psnr2,psnr4\n");
    const std::regex wadKey("\"wad\"\\s*\"([^\"]*)\"");
    for (const fs::path &path : maps)
    {
        BspFile bsp;
        std::string error;
        if (!bsp.load(path, error))
        {
            std::fprintf(stderr, "%s: %s\n", path.string().c_str(), error.c_str());
            continue;
        }
        std::smatch m;
        const std::string key = std::regex_search(bsp.entities, m, wadKey) ? m[1].str() : "";
        WadSet wads;
        std::vector<std::string> missing;
        wads.openForMap(folders, key, missing);
        struct Use
        {
            int faces = 0;
            double area = 0, texelArea = 0;
        };
        std::map<int, Use> uses;
        for (const BspFace &face : bsp.faces)
        {
            if (face.texInfo < 0 || static_cast<std::size_t>(face.texInfo) >= bsp.texInfos.size())
                continue;
            const BspTexInfo &info = bsp.texInfos[static_cast<std::size_t>(face.texInfo)];
            if (info.flags & kTexSpecial)
                continue;
            Use &use = uses[info.miptex];
            const double area = faceArea(bsp, face);
            const double s = std::sqrt(info.vecs[0][0] * info.vecs[0][0] + info.vecs[0][1] * info.vecs[0][1] +
                                       info.vecs[0][2] * info.vecs[0][2]);
            const double t = std::sqrt(info.vecs[1][0] * info.vecs[1][0] + info.vecs[1][1] * info.vecs[1][1] +
                                       info.vecs[1][2] * info.vecs[1][2]);
            ++use.faces;
            use.area += area;
            use.texelArea += area * s * t;
        }
        const std::string map = path.stem().string();
        for (const auto &[index, use] : uses)
        {
            if (index < 0 || static_cast<std::size_t>(index) >= bsp.textures.size())
                continue;
            const BspTexture &tex = bsp.textures[static_cast<std::size_t>(index)];
            if (tex.missing || tex.name.empty() || tex.name == "sky")
                continue;
            IndexedImage image;
            bool have = false;
            if (tex.embedded && tex.pixels.size() == static_cast<std::size_t>(tex.width) * tex.height &&
                tex.palette.size() >= 768)
            {
                image.width = tex.width;
                image.height = tex.height;
                image.pixels = tex.pixels;
                image.palette = tex.palette;
                have = true;
            }
            have = have || wads.read(tex.name, image, error);
            if (!have)
                continue;
            const RgbaImage rgba = toRgba(image, !tex.name.empty() && tex.name[0] == '{');
            if (!pictures.empty() && !fs::exists(pictures / (tex.name + ".png")))
                writePng(pictures / (tex.name + ".png"), rgba, error);
            std::printf("%s,%s,%u,%u,%d,%.0f,%.2f,%.4f,%.2f,%.2f\n", map.c_str(), tex.name.c_str(), image.width,
                        image.height, use.faces, use.area, use.texelArea / (double(image.width) * image.height),
                        edges(rgba), keeps(rgba, 2), keeps(rgba, 4));
        }
    }
    return 0;
}
