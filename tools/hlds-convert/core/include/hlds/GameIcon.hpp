#pragma once

// A game's game.ico as the icon a DS ROM's banner shows (HlIcon.hpp).

#include <array>
#include <cstdint>
#include <span>
#include <string>

#include "HlIcon.hpp"

namespace hlds
{
    using DsIcon = std::array<std::uint8_t, hldata::kIconBytes>;

    /// `ico`'s 32x32 picture -- of those it has, the one with the most
    /// colours -- as a banner's icon, into `out`. A picture of more than 15
    /// colours is cut down to 15; pixels the icon leaves out, or less than
    /// half opaque, are see-through. False, with `why`, if it has none to use.
    bool iconFromIco(std::span<const std::uint8_t> ico, DsIcon &out, std::string &why);
} // namespace hlds
