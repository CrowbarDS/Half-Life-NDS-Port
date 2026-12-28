#pragma once

// The PlayStation 2 disc's maps (.bs2, version 40) as the PC's (.bsp, version
// 30): the same map, compiled for that game, with its textures in it.
//
// A .bsp is what the engine reads and turns into structures of its own; a
// .bs2 is those structures, as they are in the console's memory, each
// reference being where in the file the other thing is. So this is that
// loading undone: places back to numbers, bounds back to shorts, each face's
// texture axes back to a table of them.

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace hlds
{
    /// `in` is the map with its packing undone (a .bs2 is that, zlib's, after
    /// four bytes that say how long it comes to). `entities`: what its text
    /// of entities is made into on the way. False, and why, if it is not one.
    bool ps2MapToBsp(const std::vector<std::uint8_t> &in, std::vector<std::uint8_t> &out, std::string &why,
                     const std::function<std::string(const std::string &)> &entities = nullptr);
} // namespace hlds
