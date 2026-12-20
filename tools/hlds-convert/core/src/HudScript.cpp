#include "hlds/HudScript.hpp"

#include <locale>
#include <sstream>

namespace hlds
{
    std::vector<HudPiece> parseHudScript(const std::string &text)
    {
        std::vector<HudPiece> pieces;
        std::istringstream in(text);
        std::string line;
        while (std::getline(in, line))
        {
            std::istringstream words(line);
            words.imbue(std::locale::classic()); // (numbers as written, whatever the locale)
            HudPiece piece;
            if (words >> piece.name >> piece.resolution >> piece.sprite >> piece.x >> piece.y >> piece.w >> piece.h)
                pieces.push_back(piece);
        }
        return pieces;
    }

    const HudPiece *hudPiece(const std::vector<HudPiece> &pieces, const std::string &name, int resolution)
    {
        for (const HudPiece &piece : pieces)
        {
            if (piece.name == name && piece.resolution == resolution)
                return &piece;
        }
        return nullptr;
    }

    const char *const kWeaponScripts[hldata::kWeaponCount] = {
        "",
        "sprites/weapon_crowbar.txt",
        "sprites/weapon_9mmhandgun.txt",
        "sprites/weapon_shotgun.txt",
        "sprites/weapon_handgrenade.txt",
        "sprites/weapon_9mmar.txt",
        "sprites/weapon_357.txt",
        "sprites/weapon_crossbow.txt",
        "sprites/weapon_satchel.txt",
        "sprites/weapon_tripmine.txt",
        "sprites/weapon_snark.txt",
        "sprites/weapon_rpg.txt",
        "sprites/weapon_gauss.txt",
        "sprites/weapon_egon.txt",
        "sprites/weapon_hornetgun.txt",
        // Opposing Force's.
        "sprites/weapon_knife.txt",
        "sprites/weapon_pipewrench.txt",
        "sprites/weapon_grapple.txt",
        "sprites/weapon_eagle.txt",
        "sprites/weapon_m249.txt",
        "sprites/weapon_displacer.txt",
        "sprites/weapon_sniperrifle.txt",
        "sprites/weapon_sporelauncher.txt",
        "sprites/weapon_shockrifle.txt",
        "sprites/weapon_penguin.txt",
        // They Hunger's.
        "sprites/weapon_th_shovel.txt",
        "sprites/weapon_th_spanner.txt",
        "sprites/weapon_th_ap9.txt",
        "sprites/weapon_th_taurus.txt",
        "sprites/weapon_th_sniper.txt",
        "sprites/weapon_einar1.txt",
        "sprites/weapon_th_medkit.txt",
    };
} // namespace hlds
