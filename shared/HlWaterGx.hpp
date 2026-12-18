#pragma once

// "water.gx": the level's liquid surfaces cut on a grid, for water that
// ripples as the game's does (the Water setting, Ripple). A member of the
// map's archive beside the level, read only while the setting is Ripple; a
// surface here is drawn as its run here instead of the level's own (and its
// polygons and vertices are these, for the pass's budget). The level is the
// same either way: a save, or a game between consoles, never knows of it,
// and a console sent the game never has it.
//
// How the game's liquids move (measured from its pictures, docs/TECHNICAL.md):
// each is cut on a grid of 64 units, and at each corner the texture is moved
// by a sine of the other coordinate and of the time --
//
//   s += 8 sin(t / 8 + time)      t += 8 sin(s / 8 + time)
//
// in the texture's own coordinates (the face's mapping), 64 of them to the
// texture whatever its size, the time in seconds: straight between corners.
// The converter works out each corner's two angles (in turns, 65536 to the
// circle); the console adds the clock, looks the sines up and moves the
// corner's TEXCOORD word by `ampS` and `ampT` (1/16 texel: 8 of the game's
// 64 to the texture, at its cooked size).
//
//   WaterGxHeader
//   WaterGxSurface[count]   by surface, rising
//   u32[words]              the runs, one after another
//   WaterGxPoint[points]    each run's corners, as its surface says
//
// std-only: the converter writes it, the console reads it, the host tests both.

#include <cstddef>
#include <cstdint>
#include <cstring>

#include "HlFullGuest.hpp"

namespace hldata
{
    inline constexpr char kWaterGxMember[] = "water.gx";
    inline constexpr char kWaterGxMagic[4] = {'H', 'L', 'W', 'G'};
    inline constexpr std::uint16_t kWaterGxVersion = 1;
    /// The grid the game cuts its liquids on (units).
    inline constexpr int kWaterGridUnits = 64;
    /// Of the texture's coordinates, how many the game takes for one repeat
    /// of a liquid's texture, whatever its size.
    inline constexpr int kWaterRepeat = 64;

    struct WaterGxHeader
    {
        char magic[4];
        std::uint16_t version;
        std::uint16_t count;    ///< liquid surfaces
        std::uint32_t levelCrc; ///< the level's LevelHeader::crc32: of that level only
        std::uint32_t words;    ///< of all the runs together
        std::uint32_t points;   ///< of all the runs' corners together
    };
    static_assert(sizeof(WaterGxHeader) == 20);

    struct WaterGxSurface
    {
        std::uint16_t surface;  ///< into Surfaces
        std::uint16_t words;
        std::uint16_t polygons; ///< what it costs the geometry engine, instead of the surface's own
        std::uint16_t vertices;
        std::uint32_t ofs;      ///< its first word, among the runs
        std::uint32_t first;    ///< its first corner, among the points
        std::uint16_t count;    ///< its corners: one for each TEXCOORD in its run
        std::uint16_t ampS;     ///< how far a corner moves across (1/16 texel)
        std::uint16_t ampT;     ///< ... and down
        std::uint16_t pad;
    };
    static_assert(sizeof(WaterGxSurface) == 24);

    struct WaterGxPoint
    {
        std::uint16_t word;   ///< its TEXCOORD's parameter word, within the surface's run
        std::uint16_t phaseS; ///< s / 8 in turns: the angle of t's move
        std::uint16_t phaseT; ///< t / 8 in turns: the angle of s's move
    };
    static_assert(sizeof(WaterGxPoint) == 6);

    inline std::size_t waterGxBytes(const WaterGxHeader &h)
    {
        return sizeof(WaterGxHeader) + std::size_t(h.count) * sizeof(WaterGxSurface) + std::size_t(h.words) * 4 +
               std::size_t(h.points) * sizeof(WaterGxPoint);
    }

    /// Whether `data` is a whole, well-formed member for a level of
    /// `surfaceCount` surfaces whose checksum is `levelCrc`.
    HL_FULL_INLINE inline bool waterGxValid(const std::uint8_t *data, std::size_t size, std::uint32_t surfaceCount, std::uint32_t levelCrc)
    {
        if (data == nullptr || size < sizeof(WaterGxHeader))
            return false;
        WaterGxHeader h;
        std::memcpy(&h, data, sizeof(h));
        if (std::memcmp(h.magic, kWaterGxMagic, 4) != 0 || h.version != kWaterGxVersion || h.levelCrc != levelCrc ||
            size != waterGxBytes(h))
            return false;
        const std::uint8_t *pointsAt =
            data + sizeof(WaterGxHeader) + std::size_t(h.count) * sizeof(WaterGxSurface) + std::size_t(h.words) * 4;
        std::uint32_t last = 0;
        for (std::uint32_t i = 0; i < h.count; ++i)
        {
            WaterGxSurface s;
            std::memcpy(&s, data + sizeof(WaterGxHeader) + i * sizeof(WaterGxSurface), sizeof(s));
            if (s.surface >= surfaceCount || (i != 0 && s.surface <= last) || s.words == 0 ||
                std::uint64_t(s.ofs) + s.words > h.words || std::uint64_t(s.first) + s.count > h.points)
                return false;
            for (std::uint32_t k = 0; k < s.count; ++k)
            {
                WaterGxPoint p;
                std::memcpy(&p, pointsAt + (std::size_t(s.first) + k) * sizeof(WaterGxPoint), sizeof(p));
                // (Word 0 is a command word, never a parameter.)
                if (p.word == 0 || p.word >= s.words)
                    return false;
            }
            last = s.surface;
        }
        return true;
    }
} // namespace hldata
