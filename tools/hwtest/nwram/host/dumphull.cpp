// The probe's map data: a cooked level's clip hulls (planes, plane types,
// clip nodes) and the world's roots and box, written to one flat file the
// probe reads from the card (nwram_hull.bin at the card's root). A cooked
// level is the player's own game data: the file is made from it and stays on
// their card, never in the repository.
//
//   g++ -std=c++20 -O2 -I../../../../shared dumphull.cpp -o dumphull
//   ./dumphull <stage>/_nds/hl_nds/data/maps/c1a3a.hlm nwram_hull.bin

#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <vector>

#include "HlLevelReader.hpp"

namespace
{
    template <class T>
    void put(std::vector<std::uint8_t> &out, const T &value)
    {
        const auto *bytes = reinterpret_cast<const std::uint8_t *>(&value);
        out.insert(out.end(), bytes, bytes + sizeof(T));
    }
} // namespace

int main(int argc, char **argv)
{
    if (argc != 3)
    {
        std::fprintf(stderr, "usage: dumphull <map.hlm> <out.bin>\n");
        return 2;
    }
    std::ifstream in(argv[1], std::ios::binary);
    std::vector<std::uint8_t> data((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    hldata::LevelView view;
    const hldata::LevelError error = view.open(data.data(), static_cast<std::uint32_t>(data.size()));
    if (error != hldata::LevelError::Ok)
    {
        std::fprintf(stderr, "dumphull: %s does not open (error %d)\n", argv[1], static_cast<int>(error));
        return 1;
    }
    const hldata::Model &world = view.models[0];

    // Layout (little-endian, all 4-byte aligned):
    //   "NWHL", planes, clipNodes, standing, crouched, large roots,
    //   mins[3], maxs[3] as int32 whole units,
    //   planes (16 B each), plane types (padded to 4), clip nodes (8 B each)
    std::vector<std::uint8_t> out;
    out.insert(out.end(), {'N', 'W', 'H', 'L'});
    put(out, view.planeCount);
    put(out, view.clipNodeCount);
    put(out, world.clipStanding);
    put(out, world.clipCrouched);
    put(out, world.clipLarge);
    for (int i = 0; i < 3; ++i)
        put(out, static_cast<std::int32_t>(world.mins[i]));
    for (int i = 0; i < 3; ++i)
        put(out, static_cast<std::int32_t>(world.maxs[i]));
    static_assert(sizeof(hldata::Plane) == 16 && sizeof(hldata::ClipNode) == 8);
    const auto *planes = reinterpret_cast<const std::uint8_t *>(view.planes);
    out.insert(out.end(), planes, planes + view.planeCount * sizeof(hldata::Plane));
    out.insert(out.end(), view.planeTypes, view.planeTypes + view.planeCount);
    while (out.size() % 4 != 0)
        out.push_back(0);
    const auto *nodes = reinterpret_cast<const std::uint8_t *>(view.clipNodes);
    out.insert(out.end(), nodes, nodes + view.clipNodeCount * sizeof(hldata::ClipNode));

    std::ofstream(argv[2], std::ios::binary).write(reinterpret_cast<const char *>(out.data()),
                                                   static_cast<std::streamsize>(out.size()));
    std::printf("%s: %u planes, %u clip nodes, %zu bytes; box %d %d %d .. %d %d %d\n", argv[2], view.planeCount,
                view.clipNodeCount, out.size(), world.mins[0], world.mins[1], world.mins[2], world.maxs[0],
                world.maxs[1], world.maxs[2]);
    return 0;
}
