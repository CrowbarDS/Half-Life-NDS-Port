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
    /// How they hold it: the game's names for it, the end of its clips' --
    /// ref_aim_<name> standing and crouch_aim_<name> crouched, and
    /// ref_shoot_<name>, crouch_shoot_<name> the shot fired from each. Of
    /// those clips only the upper body is used, over legs that walk on
    /// (overlayAimPose), so only that is cooked of them; an aim as one frame,
    /// its two ends for how far up they look.
    inline constexpr const char *kHoldNames[] = {"crowbar", "onehanded", "shotgun", "mp5",    "rpg",  "gauss",
                                                 "python",  "trip",      "egon",    "squeak", "hive", "bow"};
    inline constexpr int kHoldCount = sizeof(kHoldNames) / sizeof(kHoldNames[0]);
    /// ... of which a DS has only the first few, standing, and the crowbar's
    /// swing (holdOnDs): kAimOf is the nearest of those to each weapon,
    /// kHoldOf the weapon's own.
    inline constexpr int kHoldsOnDs = 6;
    inline constexpr std::uint8_t kAimOf[kWeaponRows] = {1, 0, 1, 2, 0, 3, 1, 4, 1, 1, 1, 4, 5, 5, 1,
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
    inline constexpr std::uint8_t kHoldOf[kWeaponRows] = {1, 0, 1, 2, 0, 3, 6, 11, 7, 7, 9, 4, 5, 8, 10,
#if HLDS_WITH(OPFOR)
                                                          0, 0, 1, 1, 3, 8, 11, 4, 3, 9,
#elif HLDS_WITH(HUNGER)
                                                          0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
#elif HLDS_WITH(DECAY)
                                                          0, 0, 0, 0, 0, 8,
#endif
#if HLDS_WITH(HUNGER)
                                                          0, 0, 0, 0, 0, 0, 0,
#endif
    };
    inline constexpr int kHoldShoots = 1;  ///< which of a way of holding's four clips:
    inline constexpr int kHoldCrouches = 2; ///< these two, or'd
    namespace detail
    {
        constexpr std::uint32_t holdHash(const char *how, const char *name)
        {
            char text[32] = {};
            int n = 0;
            for (; *how != 0; ++how)
                text[n++] = *how;
            for (; *name != 0; ++name)
                text[n++] = *name;
            return nameHash(text);
        }
        struct HoldHashes
        {
#ifdef HLDS_CHILD
            static constexpr int kHolds = kHoldsOnDs, kHows = 2;
#else
            static constexpr int kHolds = kHoldCount, kHows = 4;
#endif
            std::uint32_t of[kHolds][kHows] = {};
            constexpr HoldHashes()
            {
                for (int hold = 0; hold < kHolds; ++hold)
                {
                    of[hold][0] = holdHash("ref_aim_", kHoldNames[hold]);
                    of[hold][kHoldShoots] = holdHash("ref_shoot_", kHoldNames[hold]);
                    if (kHows == 4)
                    {
                        of[hold][kHoldCrouches] = holdHash("crouch_aim_", kHoldNames[hold]);
                        of[hold][kHoldShoots | kHoldCrouches] = holdHash("crouch_shoot_", kHoldNames[hold]);
                    }
                }
            }
        };
        inline constexpr HoldHashes kHoldHashes;
    } // namespace detail

    /// Whether a DS's model has the clip too.
    inline bool holdOnDs(const char *clip)
    {
        const std::uint32_t name = nameHash(clip);
        for (int hold = 0; hold < kHoldsOnDs; ++hold)
        {
            if (detail::kHoldHashes.of[hold][0] == name)
                return true;
        }
        return detail::kHoldHashes.of[0][kHoldShoots] == name;
    }

    /// The clip of `model` for holding `weapon`, `how` (kHold*): its own; or
    /// standing for crouched; or that of the nearest way of holding every
    /// model has. -1: it has none (a shot: the aim is all there is).
    inline int holdClip(const ModelView &model, int weapon, int how)
    {
#ifdef HLDS_CHILD
        // (A console sent the game has a DS's model whatever it is: standing,
        // and the crowbar's swing.)
        const int hold = kAimOf[weapon];
        return model.findClip(detail::kHoldHashes.of[hold][how & kHoldShoots]);
#else
        for (const std::uint8_t hold : {kHoldOf[weapon], kAimOf[weapon]})
        {
            for (int crouch = how & kHoldCrouches;; crouch = 0)
            {
                const int clip = model.findClip(detail::kHoldHashes.of[hold][crouch | (how & kHoldShoots)]);
                if (clip >= 0)
                    return clip;
                if (crouch == 0)
                    break;
            }
        }
        return -1;
#endif
    }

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
