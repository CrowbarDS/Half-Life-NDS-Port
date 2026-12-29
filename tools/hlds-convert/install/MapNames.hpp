#pragma once

// A map's name from what the relay says of it: its hash alone.

#include <cstdint>
#include <string>
#include <vector>

namespace hlds::install
{
    /// The map whose name hashes (HlLevel.hpp's nameHash) to `hash`: of the
    /// games' own match maps, or of `others` (the player's own); empty if
    /// it is none of them.
    std::string mapNamed(std::uint32_t hash, const std::vector<std::string> &others = {});
    /// What is played there, in words: a deathmatch, teams... `mode` is
    /// HlNet.hpp's kNetMode*, `map` a name mapNamed gave.
    std::string matchKind(int game, int mode, const std::string &map);
} // namespace hlds::install
