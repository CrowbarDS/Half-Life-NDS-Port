#pragma once

// The sky's box cut into tiles, and which of them the view meets: here rather
// than in the renderer so that the host's tests run it.
//
// Each side is kSkyTiles by kSkyTiles squares. Whole, a side goes behind the
// eye in most views, and a console misplaces what it then cuts from it
// (pictures that do not meet at the box's corners; melonDS draws them right).
// A tile the usual view meets is all in front of the eye: only the screen's
// own sides cut it, as they do the world's walls.

#include <cstdint>

#include "HlCull.hpp"
#include "HlFixed.hpp"

namespace hldata
{
    inline constexpr int kSkyTiles = 4; ///< tiles along each edge of a side

    /// The game's own table of which way each side faces: for a point (s, t)
    /// of a side's picture, each of x, y, z is plus or minus one of s, t and
    /// 1 (as 1, 2, 3).
    inline constexpr std::int8_t kSkyAxes[6][3] = {{3, -1, 2}, {-3, 1, 2},  {1, 3, 2},
                                                   {-1, -3, 2}, {-2, -1, 3}, {2, -1, -3}};

    /// The point (s, t) of a side, `half` from the eye: s and t from -half to
    /// half.
    inline void skyPoint(int side, int s, int t, int half, int *out)
    {
        const int b[3] = {s, t, half};
        for (int a = 0; a < 3; ++a)
        {
            const int k = kSkyAxes[side][a];
            out[a] = k < 0 ? -b[-k - 1] : b[k - 1];
        }
    }

    /// A tile's bit in skyTilesSeen's answer: of `row` (they go with t) and
    /// `column` (with s).
    inline constexpr std::uint32_t skyTileBit(int row, int column)
    {
        return 1u << (row * (kSkyTiles + 1) + column);
    }

    /// The tiles of a side the view meets: those not wholly outside one of
    /// its four side planes. (The planes go through the eye, as the box is
    /// round it: their distances say nothing here.)
    HL_COLD std::uint32_t skyTilesSeen(int side, const CullPlane *planes)
    {
        // A bit a corner of the tiles; a tile's is its first corner's.
        constexpr int kRow = kSkyTiles + 1;
        static_assert(kRow * kRow <= 32);
        std::uint32_t seen = 0;
        for (int row = 0; row < kSkyTiles; ++row)
            seen |= ((1u << kSkyTiles) - 1) << (row * kRow);
        for (int p = 0; p < 4; ++p)
        {
            // The plane's normal along s, along t and out to the side.
            std::int32_t along[3];
            for (int a = 0; a < 3; ++a)
            {
                const int k = kSkyAxes[side][a];
                along[(k < 0 ? -k : k) - 1] = k < 0 ? -planes[p].normal[a] : planes[p].normal[a];
            }
            std::uint32_t outside = 0, bit = 1;
            for (int t = -kSkyTiles; t <= kSkyTiles; t += 2)
            {
                for (int s = -kSkyTiles; s <= kSkyTiles; s += 2, bit <<= 1)
                {
                    if (along[0] * s + along[1] * t + along[2] * kSkyTiles < 0)
                        outside |= bit;
                }
            }
            seen &= ~(outside & outside >> 1 & outside >> kRow & outside >> (kRow + 1));
        }
        return seen;
    }
} // namespace hldata
