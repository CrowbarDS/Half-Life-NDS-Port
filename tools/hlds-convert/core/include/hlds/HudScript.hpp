#pragma once

// The game's head-up display scripts: sprites/hud.txt and each weapon's
// sprites/weapon_*.txt. Each is a count and then a row a piece:
//
//   <name> <resolution> <sprite> <x> <y> <w> <h>
//
// -- the piece's name (weapon, ammo, crosshair, title_half, ...), the screen
// width it is for (320, 640; the 25th anniversary's 2560 too), the sprite
// (sprites/<sprite>.spr) and where in its first frame. The converter takes
// what it cooks of the display from them where the game's own folder has
// them (an expansion's pictures are in sheets of its own: Opposing Force's
// 320hudof01).

#include <string>
#include <vector>

#include "HlPlayerMove.hpp"

namespace hlds
{
    struct HudPiece
    {
        std::string name;
        int resolution = 0;
        std::string sprite;
        int x = 0, y = 0, w = 0, h = 0;
    };

    /// The rows of a script (its count is not trusted: every row that reads
    /// whole is kept, any space or tab between its words).
    std::vector<HudPiece> parseHudScript(const std::string &text);

    /// The piece called `name` for `resolution`; null if there is none.
    const HudPiece *hudPiece(const std::vector<HudPiece> &pieces, const std::string &name, int resolution);

    /// Each weapon's script, by kWeapon* (sprites/<it>.txt); "" for none.
    extern const char *const kWeaponScripts[hldata::kWeaponCount];
} // namespace hlds
