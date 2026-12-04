#pragma once

// The game's own icon, from the player's game.ico: the converter writes it in
// each game's folder on the card (HlGame.hpp's cardDir), as the banner of a
// ROM holds one -- a 32x32 picture in 4-bit 8x8 tiles, then its 16 colours
// (BGR555), the first one see-through. The installer puts it in that game's
// ROM's banner, and a host sends Half-Life's in its Download Play offer.

#include <cstddef>

namespace hldata
{
    inline constexpr int kIconSide = 32;
    inline constexpr std::size_t kIconPixelBytes = 0x200; ///< 4x4 tiles of 8x8, 4 bits a pixel
    inline constexpr std::size_t kIconPaletteBytes = 0x20; ///< 16 colours, BGR555
    inline constexpr std::size_t kIconBytes = kIconPixelBytes + kIconPaletteBytes;
    inline constexpr const char *kIconFile = "icon.bin";
} // namespace hldata
