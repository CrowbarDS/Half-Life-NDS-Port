#pragma once

// Opposing Force's night vision as the console draws it. The game lights
// all round the player (EF_BRIGHTLIGHT: a light of radius 400 at the player,
// added to what is lit already) and adds a green over the whole screen: a
// pale green picture, near walls washed out bright, far ones as lit as they
// are. The console has no light for its walls; three of its own things do it:
//
// - the toon table: in toon shading a texel is drawn times the table's entry
//   at its vertex's red (how lit it is), so entries of green, with half as
//   much red and blue, draw the world in green as lit as it is;
// - its fog, the other way round from a fog: a pale green, most at the eye
//   and none from the light's reach on -- the light the game adds near by,
//   less with distance;
// - HudDraw's wash, a green grain added over it all.
//
// (Highlight shading was tried first: its entry both multiplies and is
// added, so an entry of 0 draws black on a console -- tools/hwtest P7.)

#include <cstdint>

namespace hldata
{
    /// How bright the table makes what is lit `red` (0..31, the vertex's
    /// red): green from kNightGainDark in the dark up to whole at
    /// kNightWhole, and red and blue half of it -- a pale green.
    inline constexpr int kNightGainDark = 10;
    inline constexpr int kNightWhole = 24;
    inline constexpr std::uint16_t nightGain(int red)
    {
        red = red < 0 ? 0 : (red > 31 ? 31 : red);
        const int rise = kNightGainDark + red * (31 - kNightGainDark) / kNightWhole;
        const int green = rise > 31 ? 31 : rise;
        const int pale = green / 2;
        return static_cast<std::uint16_t>(pale | green << 5 | pale << 10);
    }
    /// The whole table, made when the program is built.
    struct NightGainTable
    {
        std::uint16_t entry[32];
        constexpr NightGainTable() : entry()
        {
            for (int i = 0; i < 32; ++i)
                entry[i] = nightGain(i);
        }
    };

    /// A glow's colour (RGB555) as night vision shows it: its brightness
    /// (its brightest channel) in the table's pale green -- the glows are
    /// the 2D engine's, added over the 3D picture, which the table never sees.
    inline constexpr std::uint16_t nightGlow(std::uint16_t colour)
    {
        int bright = 0;
        for (int k = 0; k < 3; ++k)
            bright = ((colour >> (5 * k)) & 31) > bright ? ((colour >> (5 * k)) & 31) : bright;
        return static_cast<std::uint16_t>(bright / 2 | bright << 5 | bright / 2 << 10);
    }

    /// The light added near by: the fog's colour (five bits each of red,
    /// green, blue), how much of it at the eye (of 127), and where it is
    /// none (units: the game's light's radius).
    inline constexpr std::uint16_t kNightLiftColour = 14 | 30 << 5 | 15 << 10;
    inline constexpr int kNightLiftMost = 56;
    inline constexpr int kNightReach = 400;
    /// The hardware's 32 densities (0..127) for it, the table covering
    /// `band` units from the eye: entry n is at band * (n + 1) / 32, and the
    /// first is used for all nearer. Falling straight to none at the
    /// light's reach, as the game's light falls off (its radius less the
    /// distance).
    inline constexpr void nightFogTable(int band, std::uint8_t *out)
    {
        for (int i = 0; i < 32; ++i)
        {
            const int at = band * (i + 1) / 32;
            out[i] = static_cast<std::uint8_t>(at >= kNightReach ? 0 : kNightLiftMost * (kNightReach - at) / kNightReach);
        }
    }
} // namespace hldata
