// What a map's sprites would take in video memory with their atlases cut
// short (ptexconv -tt: no rows past the last row of frames) and their
// frames trimmed to what is seen in any of them (one box for all a
// sprite's frames). A study tool, not a suite.
//
//   sprite_trim <game folder> <valve folder> <maps folder of a cooked card> > trim.csv
//
// A sprite is cooked again at the size its file on the card has (the cell
// and frames that make that size, the largest first). One row per map:
// map, sprites, texels today, with -tt, trimmed (with -tt).

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <regex>
#include <set>
#include <string>
#include <vector>

#include "hlds/SpriteCook.hpp"
#include "hlds/TextureImage.hpp"

namespace fs = std::filesystem;
using namespace hlds;

namespace
{
    struct Cost
    {
        long today = 0, cut = 0, trimmed = 0;
    };

    bool costOf(const SprFile &spr, bool light, int width, int height, Cost &cost)
    {
        static const int kCells[] = {64, 32, 16, 8};
        static const int kFrames[] = {8, 6, 4, 3, 2, 1};
        for (int cell : kCells)
            for (int frames : kFrames)
            {
                CookedSprite cooked;
                std::string error;
                if (!cookSprite(spr, cell, frames, light, cooked, error) || cooked.atlas.width != width ||
                    cooked.atlas.height != height)
                    continue;
                const hldata::SpriteRef &ref = cooked.ref;
                const int cw = ref.cellWidth, ch = ref.cellHeight, columns = std::max<int>(1, ref.columns);
                const int rows = (ref.frames + columns - 1) / columns;
                // One box over every frame: what is seen in any of them.
                int x0 = cw, y0 = ch, x1 = -1, y1 = -1;
                for (int f = 0; f < ref.frames; ++f)
                {
                    const int ox = (f % columns) * cw, oy = (f / columns) * ch;
                    for (int y = 0; y < ch; ++y)
                        for (int x = 0; x < cw; ++x)
                            if (cooked.atlas.at(ox + x, oy + y)[3] != 0)
                            {
                                x0 = std::min(x0, x);
                                y0 = std::min(y0, y);
                                x1 = std::max(x1, x);
                                y1 = std::max(y1, y);
                            }
                }
                const int tw = x1 < 0 ? 4 : (x1 - x0 + 4) & ~3, th = y1 < 0 ? 4 : (y1 - y0 + 4) & ~3;
                int atlasWidth = 8;
                while (atlasWidth < columns * tw)
                    atlasWidth *= 2;
                cost.today = long(width) * height;
                cost.cut = long(width) * rows * ch;
                cost.trimmed = long(atlasWidth) * rows * th;
                return true;
            }
        return false;
    }
} // namespace

int main(int argc, char **argv)
{
    if (argc < 4)
    {
        std::fprintf(stderr, "usage: sprite_trim <game folder> <valve folder> <maps folder> > trim.csv\n");
        return 2;
    }
    const fs::path game = argv[1], valve = argv[2], maps = argv[3];
    // Every sprite file of the game, by the name its files on the card go by.
    std::map<std::string, fs::path> files;
    for (const fs::path &folder : {valve / "sprites", game / "sprites"})
    {
        std::error_code ec;
        for (const auto &entry : fs::directory_iterator(folder, ec))
            if (entry.path().extension() == ".spr")
                files[spriteName(entry.path().filename().string())] = entry.path();
    }
    const std::regex name("([a-z0-9_~-]+)\\.(\\d+)x(\\d+)\\.htx");
    std::map<std::string, Cost> known;
    std::printf("map,sprites,today,cut,trimmed\n");
    std::vector<fs::path> archives;
    for (const auto &entry : fs::directory_iterator(maps))
        if (entry.path().extension() == ".npac")
            archives.push_back(entry.path());
    std::sort(archives.begin(), archives.end());
    for (const fs::path &archive : archives)
    {
        std::ifstream in(archive, std::ios::binary);
        std::string data((std::istreambuf_iterator<char>(in)), {});
        data.resize(std::min<std::size_t>(data.size(), 400000));
        std::set<std::string> seen;
        Cost sum;
        int count = 0;
        for (auto it = std::sregex_iterator(data.begin(), data.end(), name); it != std::sregex_iterator(); ++it)
        {
            const std::string key = (*it)[0];
            if (!seen.insert(key).second)
                continue;
            std::string sprite = (*it)[1];
            const bool light = sprite.size() > 2 && sprite.compare(sprite.size() - 2, 2, "-l") == 0;
            if (light)
                sprite.erase(sprite.size() - 2);
            const auto file = files.find(sprite);
            if (file == files.end())
                continue;
            auto cached = known.find(key);
            if (cached == known.end())
            {
                SprFile spr;
                std::string error;
                Cost cost;
                if (!spr.load(file->second, error) ||
                    !costOf(spr, light, std::stoi((*it)[2]), std::stoi((*it)[3]), cost))
                    continue;
                cached = known.emplace(key, cost).first;
            }
            sum.today += cached->second.today;
            sum.cut += cached->second.cut;
            sum.trimmed += cached->second.trimmed;
            ++count;
        }
        std::printf("%s,%d,%ld,%ld,%ld\n", archive.stem().string().c_str(), count, sum.today, sum.cut, sum.trimmed);
    }
    return 0;
}
