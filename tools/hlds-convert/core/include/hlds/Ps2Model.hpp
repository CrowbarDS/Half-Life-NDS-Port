#pragma once

// The PlayStation 2 disc's models (.dol) as the PC's (.mdl): the same studio
// model, version 10, all but its textures, which are kept as the disc's
// pictures are (Ps2Picture.hpp).

#include <cstdint>
#include <string>
#include <vector>

namespace hlds
{
    /// A model, or one of its files of sequences, made the PC's in place.
    /// False, and why, if it is neither.
    bool ps2ModelToMdl(std::vector<std::uint8_t> &bytes, std::string &why);
} // namespace hlds
