#pragma once

// Maps made for a PC's reach, which a DS console cannot draw as they are: the
// four that came with the game's anniversary update. A leaf of theirs sees
// about ten times what one of the older maps' does. For these alone the
// converter works out again what each leaf can see (StrictVis.hpp).

#include <string_view>

namespace hlds
{
    /// Whether the converter treats a map (its name, no path) as one of those.
    bool isHeavyMap(std::string_view name);
} // namespace hlds
