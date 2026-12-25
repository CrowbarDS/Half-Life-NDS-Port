#pragma once

// What goes with each weapon, loaded together (ModelCache): what is held, and
// what it fires, throws or spits out -- a bolt, a rocket, a casing. Where the
// map has one of these for another reason (a soldier's casings, a tank's
// rocket, a mine on a wall) it is the map's own and always there; only the
// rest is taken up with the weapon (kModelRefLazy).
//
// What lies about to be picked up (w_shotgun and so on) is not here: it has
// to be seen before it is anyone's.

#include "HlGameBuild.hpp"
#include <cstdint>
#include <cstring>

#include "HlModel.hpp"
#include "HlPlayerMove.hpp"

namespace hldata
{
    /// What is not held, of a bundle, is small on the screen: a smaller skin.
    inline constexpr int kLazyPieceSkinTexels = 64 * 64;
    /// How many of a map's lazy models are in memory at once: the most any
    /// one weapon has. (Each has a palette in video memory: the converter
    /// keeps room for this many.)
    inline constexpr int kLazyResident = 6;

    struct WeaponBundle
    {
        const char *models[3];
    };

    /// By kWeapon*, to kWeaponRows.
    inline constexpr WeaponBundle kWeaponBundles[kWeaponRows] = {
        {{nullptr, nullptr, nullptr}},
        {{"v_crowbar", nullptr, nullptr}},
        {{"v_9mmhandgun", "shell", nullptr}},
        {{"v_shotgun", "shotgunshell", nullptr}},
        {{"v_grenade", "w_grenade", nullptr}},
        {{"v_9mmar", "shell", "grenade"}},
        {{"v_357", nullptr, nullptr}},
        {{"v_crossbow", "crossbow_bolt", nullptr}},
        {{"v_satchel", "v_satchel_radio", "w_satchel"}},
        {{"v_tripmine", nullptr, nullptr}},
        {{"v_squeak", "w_squeak", nullptr}},
        {{"v_rpg", "rpgrocket", nullptr}},
        {{"v_gauss", nullptr, nullptr}},
        {{"v_egon", nullptr, nullptr}},
        {{"v_hgun", "hornet", nullptr}},
#if HLDS_WITH(OPFOR)
        // Opposing Force's.
        {{"v_knife", nullptr, nullptr}},
        {{"v_pipe_wrench", nullptr, nullptr}},
        {{"v_bgrap", "v_bgrap_tonguetip", nullptr}},
        {{"v_desert_eagle", "shell", nullptr}},
        {{"v_saw", "saw_shell", "saw_link"}},
        {{"v_displacer", nullptr, nullptr}},
        {{"v_m40a1", nullptr, nullptr}},
        {{"v_spore_launcher", "spore", nullptr}},
        {{"v_shock", "shock_effect", nullptr}},
        {{"v_penguin", "w_penguin", nullptr}},
#elif HLDS_WITH(HUNGER)
        {}, {}, {}, {}, {}, {}, {}, {}, {}, {},
#elif HLDS_WITH(DECAY)
        {}, {}, {}, {},
        {{"v_slave", nullptr, nullptr}},
        {{"v_displacer", nullptr, nullptr}},
#endif
#if HLDS_WITH(HUNGER)
        // They Hunger's (its TNT and chaingun: kHungerBundles).
        {{"v_shovel", nullptr, nullptr}},
        {{"v_tfc_spanner", nullptr, nullptr}},
        {{"v_ap9", "shell", nullptr}},
        {{"v_taurus", nullptr, nullptr}},
        {{"v_hkg36", nullptr, nullptr}},
        {{"v_tfc_sniper", nullptr, nullptr}},
        {{"v_tfc_medkit", nullptr, nullptr}},
#endif
    };
#if HLDS_WITH(HUNGER)
    /// They Hunger's in the places of Half-Life's: its TNT, its chaingun.
    struct HungerBundle
    {
        std::uint8_t weapon;
        WeaponBundle bundle;
    };
    inline constexpr HungerBundle kHungerBundles[] = {{kWeaponGrenade, {{"v_tnt", "w_tnt", nullptr}}},
                                                      {kWeaponHornetgun, {{"v_tfac", "shell", nullptr}}}};
#endif
    /// What goes with weapon `weapon` in the game in play.
    inline const WeaponBundle &weaponBundle(int weapon)
    {
#if HLDS_WITH(HUNGER)
        for (const HungerBundle &own : kHungerBundles)
        {
            if (activeGame == kGameHunger && own.weapon == weapon)
                return own.bundle;
        }
#endif
#if HLDS_WITH(DECAY) && HLDS_WITH(OPFOR)
        // (The converter's: every game's rows, and Decay's one its own.)
        static constexpr WeaponBundle kVorti = {{"v_slave", nullptr, nullptr}};
        if (activeGame == kGameDecay && weapon == kWeaponVorti)
            return kVorti;
#endif
        return kWeaponBundles[weapon];
    }

    /// What another player is seen holding, by kWeapon*. Cooked as one piece,
    /// relative to the hand it is in (the game's p_egon, its pack and all: the
    /// spine it is strapped to).
    inline constexpr const char *kHeldModels[kWeaponRows] = {
        nullptr,    "p_crowbar", "p_9mmhandgun", "p_shotgun", "p_grenade", "p_9mmar", "p_357", "p_crossbow",
        "p_satchel", "p_tripmine", "p_squeak", "p_rpg",      "p_gauss",   "p_egon",  "p_hgun",
#if HLDS_WITH(OPFOR)
        // Opposing Force's.
        "p_knife", "p_pipe_wrench", "p_bgrap", "p_desert_eagle", "p_saw", "p_displacer", "p_m40a1",
        "p_spore_launcher", "p_shock", "p_penguin",
#elif HLDS_WITH(HUNGER)
        nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr,
#elif HLDS_WITH(DECAY)
        nullptr, nullptr, nullptr, nullptr,
        nullptr, // (an alien slave's own arms)
        "p_displacer",
#endif
#if HLDS_WITH(HUNGER)
        // (They Hunger's: never seen held by another, with no match.)
        nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr,
#endif
    };
    /// How they stand holding it, by kWeapon*: the upper body of one of these
    /// clips (each cooked one frame, its two ends for how far up they look).
    inline constexpr const char *kAimClips[] = {"ref_aim_crowbar", "ref_aim_onehanded", "ref_aim_shotgun",
                                                "ref_aim_mp5",     "ref_aim_rpg",       "ref_aim_gauss"};
    inline constexpr std::uint8_t kAimOf[kWeaponRows] = {1, 0, 1, 2, 1, 3, 1, 4, 1, 1, 1, 4, 5, 5, 1,
#if HLDS_WITH(OPFOR)
                                                         0, 0, 1, 1, 3, 5, 3, 4, 3, 1,
#elif HLDS_WITH(HUNGER)
                                                         0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
#elif HLDS_WITH(DECAY)
                                                         0, 0, 0, 0, 0, 5,
#endif
#if HLDS_WITH(HUNGER)
                                                         0, 0, 0, 0, 0, 0, 0,
#endif
    };

    /// The weapon whose held model this is; -1: not one.
    inline int heldWeaponOf(const char *model)
    {
        for (int weapon = 0; weapon < kWeaponRows; ++weapon)
        {
            if (kHeldModels[weapon] != nullptr && std::strcmp(kHeldModels[weapon], model) == 0)
                return weapon;
        }
        return -1;
    }

    /// The weapons (a bit each, by kWeapon*) whose bundles have the model.
    inline std::uint32_t bundlesOf(const char *model)
    {
        std::uint32_t mask = 0;
        for (int weapon = 0; weapon < kWeaponRows; ++weapon)
        {
            for (const char *name : weaponBundle(weapon).models)
            {
                if (name != nullptr && std::strcmp(name, model) == 0)
                    mask |= 1u << weapon;
            }
        }
        return mask;
    }
} // namespace hldata
