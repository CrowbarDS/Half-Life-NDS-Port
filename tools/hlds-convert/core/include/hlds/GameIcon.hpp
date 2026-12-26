#pragma once

// A game's own picture as the icon a DS ROM's banner shows (HlIcon.hpp): its
// game.ico, or, for Decay, a GIF of its manual's.

#include <array>
#include <cstdint>
#include <filesystem>
#include <span>
#include <string>

#include "HlGame.hpp"
#include "HlIcon.hpp"

namespace hlds
{
    using DsIcon = std::array<std::uint8_t, hldata::kIconBytes>;

    /// `ico`'s 32x32 picture -- of those it has, the one with the most
    /// colours -- as a banner's icon, into `out`. A picture of more than 15
    /// colours is cut down to 15; pixels the icon leaves out, or less than
    /// half opaque, are see-through. False, with `why`, if it has none to use.
    bool iconFromIco(std::span<const std::uint8_t> ico, DsIcon &out, std::string &why);
    /// ... and a 32x32 GIF's, the first of its pictures.
    bool iconFromGif(std::span<const std::uint8_t> gif, DsIcon &out, std::string &why);
    /// The icon of `game`, from the player's own files: `gameDir`'s, and for
    /// Decay, if it has none, Half-Life's (`baseDir`). False: none. `why`: what
    /// was wrong with a file that was there and not used.
    bool gameIcon(hldata::GameId game, const std::filesystem::path &gameDir, const std::filesystem::path &baseDir,
                  DsIcon &out, std::string &why);
} // namespace hlds
