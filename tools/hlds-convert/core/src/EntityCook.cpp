#include "HlCharacters.hpp"
#include "HlCommands.hpp"
#include "HlSound.hpp"
#include "HlSprite.hpp"
#include "hlds/Ps2Disc.hpp"
#include "hlds/EntityCook.hpp"
#include "hlds/HeavyMaps.hpp"
#include "hlds/NumberText.hpp"
#include "hlds/MarkPieces.hpp"
#include "hlds/WadFile.hpp"
#include "hlds/TalkVoices.hpp"
#include "HlWeaponBundle.hpp"
#include "hlds/MdlFile.hpp"

#include "HlMonsters.hpp"
#include "HlNet.hpp"
#include "HlUi.hpp"

#include <algorithm>
#include <cctype>
#include <array>
#include <cmath>
#include <iterator>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace hlds
{
    using namespace hldata;

    namespace
    {
        double numberKey(const Entity &entity, std::string_view key, double fallback = 0)
        {
            const std::string text(entity.value(key));
            return text.empty() ? fallback : readNumber(text);
        }

        /// How loud a mover's sounds are, of 127 (LogicRecord::pad; never 0,
        /// which is a map cooked before): `volume` of full, held to 0..1 as
        /// the engine holds it, and `fallback` for none or 0 (the game's
        /// Spawn and Precache).
        std::uint16_t moverVolumeOf(double volume, double fallback)
        {
            if (volume == 0)
                volume = fallback;
            return static_cast<std::uint16_t>(std::clamp(std::lround(std::clamp(volume, 0.0, 1.0) * 127), 1L, 127L));
        }

        /// Seconds to milliseconds; a negative time is "never" and stays -1.
        std::int32_t millis(double seconds)
        {
            return seconds < 0 ? -1 : static_cast<std::int32_t>(std::lround(seconds * 1000));
        }

        // The map's own spawnflags, per class (SDK dlls/doors.h, buttons.cpp,
        // triggers.cpp).
        constexpr int kDoorStartOpen = 1;
        constexpr int kDoorNoAutoReturn = 32;
        constexpr int kDoorUseOnly = 256;
        constexpr int kDoorNoMonsters = 512;
        constexpr int kButtonDontMove = 1;
        constexpr int kButtonToggle = 32;
        constexpr int kButtonTouchOnly = 256;
        constexpr int kTriggerNoClients = 2;
        constexpr int kRelayFireOnce = 1;
        constexpr int kManagerThread = 1;
        constexpr int kManagerTakesAway = 2; // (Decay's)

        /// Classes that have no logic record and are not "unsupported" either:
        /// they are handled elsewhere, or are data the cooker has already used.
        bool isAccountedFor(const std::string &cls)
        {
            static const char *const kClasses[] = {
                "worldspawn", "info_player_start", "info_player_deathmatch", "info_intermission", "light", "light_spot", "light_environment",
                "func_wall", "func_illusionary", "func_ladder", "func_monsterclip", "infodecal", "info_null",
                // Opposing Force's dead and props (actorOf).
                "monster_human_grunt_ally_dead", "monster_otis_dead", "monster_cleansuit_scientist_dead",
                "monster_zombie_soldier_dead", "monster_alien_slave_dead", "monster_houndeye_dead", "monster_gonome_dead",
                "monster_skeleton_dead", "item_generic", "monster_otis", "monster_drillsergeant", "monster_recruit",
                "monster_human_grunt_ally", "monster_human_medic_ally",
                "monster_grunt_ally_repel", "monster_medic_ally_repel", "monster_cleansuit_scientist",
                "monster_zombie_soldier", "monster_zombie_barney", "monster_op4loader", "monster_shocktrooper", "monster_shockroach",
                "monster_human_torch_ally", "monster_torch_ally_repel", "monster_male_assassin",
                "monster_assassin_repel", "monster_massassin_dead", "weapon_pipewrench", "weapon_knife",
                "weapon_eagle", "ammo_eagleclip", "weapon_shockrifle", "weapon_displacer", "weapon_sporelauncher",
                "weapon_grapple", "ammo_spore", "ammo_556", "weapon_m249", "weapon_sniperrifle", "ammo_762", "weapon_penguin",
                // Capture the Flag's (Cooker.cpp's entities and actorOf).
                "info_ctfspawn", "info_ctfspawn_powerup", "game_team_master", "info_ctfdetect", "item_ctfflag", "item_ctfbase",
                "item_ctfregeneration", "item_ctfportablehev", "item_ctflongjump", "item_ctfbackpack",
                "item_ctfaccelerator",
                "info_displacer_xen_target", "info_displacer_earth_target", "monster_pitdrone", "monster_gonome",
                "monster_alien_voltigore", "monster_alien_babyvoltigore", "monster_pitworm_up", "info_pitworm_steam_lock", "pitworm_gibshooter",
                "monster_geneworm", "trigger_geneworm_hit", "item_nuclearbomb", "monster_blkop_apache", "trigger_ctfgeneric",
                "info_target", "path_corner", "info_landmark", "path_track",
                "info_teleport_destination", "monster_scientist", "monster_barney", "monster_gman", "monster_rosenberg",
                "monster_wheelchair",
                "monster_sitting_scientist", "monster_scientist_dead", "monster_barney_dead",
                "monster_miniturret", "monster_sentry", "monster_turret",
                "monster_generic", "monster_furniture", "cycler", "monster_headcrab",
                "monster_zombie", "monster_barnacle", "info_node", "info_node_air", "weapon_crowbar", "weapon_glock",
                "weapon_9mmhandgun", "weapon_shotgun", "ammo_glockclip", "ammo_9mmclip",
                "ammo_buckshot", "item_healthkit", "item_battery", "item_suit", "world_items",
                "ambient_generic", "trigger_cdaudio", "target_cdaudio", "env_sound",
                "monster_alien_slave", "monster_bullchicken", "monster_houndeye",
                "weapon_handgrenade", "env_bubbles", "weapon_9mmAR", "weapon_mp5", "weapon_357",
                "weapon_python", "ammo_9mmAR", "ammo_mp5clip", "ammo_9mmbox", "ammo_ARgrenades",
                "ammo_mp5grenades", "ammo_357", "monster_human_grunt", "monster_hgrunt_dead",
                "monster_tripmine", "weapon_crossbow", "ammo_crossbow", "weapon_satchel", "weapon_tripmine",
                "weapon_snark", "weapon_rpg", "ammo_rpgclip", "weapon_gauss", "ammo_gaussclip", "ammo_egonclip",
                "weapon_egon", "weapon_hornetgun", "weaponbox", "monster_cockroach", "monster_leech",
                "monster_alien_grunt", "monster_alien_controller", "monster_snark", "monster_osprey",
                "xen_hair", "xen_spore_small", "xen_spore_medium", "xen_spore_large", "xen_tree", "xen_plantlight",
                "item_antidote", "item_security", "item_airtank", "item_longjump", "item_armorvest", "item_helmet",
                "monster_gargantua", "monster_babycrab", "monster_hevsuit_dead",
                "monster_human_assassin", "monster_ichthyosaur", "monster_rat",
                "func_tank", "func_tanklaser", "func_tankrocket", "func_tankmortar", "func_tankcontrols",
                "func_mortar_field", "momentary_rot_button", "momentary_door", "monster_tentacle",
                "monster_apache", "monster_bigmomma", "info_bigmomma", "monster_nihilanth",
                "monster_flyer_flock", "monster_grunt_repel", "func_traincontrols",
                "monster_vortigaunt", "monster_flyer",
                // Decay's (actorOf).
                "monster_alienflyer", "item_focusemitter",
                // What of a wall unit is seen through (chargerEntity).
                "_unitglass",
                // They Hunger's (actorOf).
                "einar_civ", "einar_civ_sit", "einar_civ_dead", "monster_th_chicken", "einar_hand",
                "monster_th_zombiebull", "monster_th_megasquid", "monster_th_babykelly", "monster_th_cyberfranklin",
                "monster_th_boss",
                // ... and its weapons (kHungerItemClasses).
                "weapon_th_shovel", "weapon_th_spanner", "weapon_th_ap9", "ammo_th_ap9", "weapon_th_taurus",
                "ammo_th_taurus", "weapon_th_sniper", "weapon_einar1", "ammo_th_sniper", "ammo_einar1",
                "weapon_th_medkit", "weapon_th_chaingun"};
            for (const char *name : kClasses)
            {
                if (cls == name)
                    return true;
            }
            return false;
        }
    } // namespace

    namespace
    {
        /// Whether a box reaches any leaf of the world that is not solid.
        /// The game sends nobody an entity that touches none (SV_LinkEdict
        /// finds it no leaf): it is never seen.
        bool boxTouchesOpen(const BspFile &bsp, int child, const double *mins, const double *maxs)
        {
            while (child >= 0)
            {
                const BspNode &node = bsp.nodes[child];
                const BspPlane &plane = bsp.planes[node.plane];
                // The box's nearest and furthest corners along the plane.
                double near = -plane.dist, far = -plane.dist;
                for (int a = 0; a < 3; ++a)
                {
                    const double lo = plane.normal[a] * mins[a], hi = plane.normal[a] * maxs[a];
                    near += lo < hi ? lo : hi;
                    far += lo < hi ? hi : lo;
                }
                if (near >= 0)
                    child = node.children[0];
                else if (far < 0)
                    child = node.children[1];
                else
                {
                    if (boxTouchesOpen(bsp, node.children[0], mins, maxs))
                        return true;
                    child = node.children[1];
                }
            }
            const int leaf = -(child + 1);
            return leaf > 0 && leaf < static_cast<int>(bsp.leaves.size()) && bsp.leaves[leaf].contents != kContentsSolid;
        }

        /// For a trigger volume whose brush is not one plain box: its model,
        /// for the game's touch test -- the player's origin inside the
        /// brush's own hull, not just their box in its bounds (a slab lying
        /// along a slope, as down c1a1c's lift shaft, has bounds that fill
        /// the whole shaft). 0 for a box, where the bounds say it all.
        std::uint16_t shapedVolume(const BspFile &bsp, const BspModel *model)
        {
            if (model == nullptr || model->origin[0] != 0 || model->origin[1] != 0 || model->origin[2] != 0)
                return 0;
            const int index = static_cast<int>(model - bsp.models.data());
            // A box is six axial clip nodes; anything else is a shape.
            int nodes = 0;
            bool axial = true;
            std::vector<std::int32_t> open{bsp.clipHullRoot(index, 1)};
            while (!open.empty() && nodes <= 6)
            {
                const std::int32_t at = open.back();
                open.pop_back();
                if (at < 0 || at >= static_cast<std::int32_t>(bsp.clipNodes.size()))
                    continue;
                ++nodes;
                const BspClipNode &node = bsp.clipNodes[static_cast<std::size_t>(at)];
                axial = axial && bsp.planes[static_cast<std::size_t>(node.plane)].type < 3;
                open.push_back(node.children[0]);
                open.push_back(node.children[1]);
            }
            return nodes <= 6 && axial ? 0 : static_cast<std::uint16_t>(index);
        }

        std::string lowered(std::string_view text)
        {
            std::string out(text);
            for (char &c : out)
                c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            return out;
        }

        /// What an entity is as an actor, if it is one.
        struct ActorInfo
        {
            bool is = false;
            ActorKind kind = ActorKind::Generic;
            std::string file;              ///< the model, as the game names it
            std::vector<std::string> clips; ///< what it needs without being told
            std::string startClip;         ///< the clip it starts in; empty: the model's first
            bool firstSequence = false;
            bool activities = false; ///< every sequence with an activity (HlAi.hpp chooses by them)
            std::vector<std::uint8_t> dsActivities; ///< ... of which a DS keeps these (ModelNeed)
            bool solid = true;
            /// (A Pose whose skin changes as it plays, where another keeps its own.)
            bool skinsChange = false;
            ItemKind item = ItemKind::None;
            /// For what a monstermaker makes: how many places are kept for
            /// its children (they are not there when the map starts).
            int spare = 0;
            XenPlant xen = XenPlant::Hair; ///< for an ActorKind::Xen: which
        };

        /// What lies about to be picked up, by class.
        struct ItemClass
        {
            const char *cls;
            ItemKind kind;
            const char *file;
        };
        const ItemClass kItemClasses[] = {
            {"weapon_crowbar", ItemKind::Crowbar, "models/w_crowbar.mdl"},
            {"weapon_glock", ItemKind::Glock, "models/w_9mmhandgun.mdl"},
            {"weapon_9mmhandgun", ItemKind::Glock, "models/w_9mmhandgun.mdl"},
            {"weapon_shotgun", ItemKind::Shotgun, "models/w_shotgun.mdl"},
            {"ammo_glockclip", ItemKind::GlockClip, "models/w_9mmclip.mdl"},
            {"ammo_9mmclip", ItemKind::GlockClip, "models/w_9mmclip.mdl"},
            {"ammo_buckshot", ItemKind::Buckshot, "models/w_shotbox.mdl"},
            {"item_healthkit", ItemKind::HealthKit, "models/w_medkit.mdl"},
            {"item_battery", ItemKind::Battery, "models/w_battery.mdl"},
            {"item_suit", ItemKind::Suit, "models/w_suit.mdl"},
            {"weapon_handgrenade", ItemKind::Grenades, "models/w_grenade.mdl"},
            {"weapon_9mmar", ItemKind::Mp5, "models/w_9mmar.mdl"},
            {"weapon_mp5", ItemKind::Mp5, "models/w_9mmar.mdl"},
            {"weapon_357", ItemKind::Python, "models/w_357.mdl"},
            {"weapon_python", ItemKind::Python, "models/w_357.mdl"},
            {"ammo_9mmar", ItemKind::Mp5Clip, "models/w_9mmarclip.mdl"},
            {"ammo_mp5clip", ItemKind::Mp5Clip, "models/w_9mmarclip.mdl"},
            {"ammo_9mmbox", ItemKind::AmmoBox, "models/w_chainammo.mdl"},
            {"ammo_argrenades", ItemKind::ArGrenades, "models/w_argrenade.mdl"},
            {"ammo_mp5grenades", ItemKind::ArGrenades, "models/w_argrenade.mdl"},
            {"ammo_357", ItemKind::Ammo357, "models/w_357ammobox.mdl"},
            {"weapon_crossbow", ItemKind::Crossbow, "models/w_crossbow.mdl"},
            {"ammo_crossbow", ItemKind::Bolts, "models/w_crossbow_clip.mdl"},
            {"weapon_satchel", ItemKind::Satchel, "models/w_satchel.mdl"},
            {"weapon_tripmine", ItemKind::Tripmine, "models/v_tripmine.mdl"},
            {"weapon_snark", ItemKind::Snark, "models/w_sqknest.mdl"},
            {"weapon_rpg", ItemKind::Rpg, "models/w_rpg.mdl"},
            {"ammo_rpgclip", ItemKind::RpgClip, "models/w_rpgammo.mdl"},
            {"weapon_gauss", ItemKind::Gauss, "models/w_gauss.mdl"},
            {"ammo_gaussclip", ItemKind::GaussClip, "models/w_gaussammo.mdl"},
            {"ammo_egonclip", ItemKind::GaussClip, "models/w_gaussammo.mdl"},
            {"weapon_egon", ItemKind::Egon, "models/w_egon.mdl"},
            {"weapon_hornetgun", ItemKind::Hornetgun, "models/w_hgun.mdl"},
            {"weapon_pipewrench", ItemKind::PipeWrench, "models/w_pipe_wrench.mdl"},
            {"weapon_knife", ItemKind::Knife, "models/w_knife.mdl"},
            {"weapon_eagle", ItemKind::Eagle, "models/w_desert_eagle.mdl"},
            {"weapon_shockrifle", ItemKind::ShockRifle, "models/w_shock_rifle.mdl"},
            {"weapon_displacer", ItemKind::Displacer, "models/w_displacer.mdl"},
            {"weapon_sporelauncher", ItemKind::SporeLauncher, "models/w_spore_launcher.mdl"},
            {"ammo_556", ItemKind::Ammo556, "models/w_saw_clip.mdl"},
            {"weapon_grapple", ItemKind::Grapple, "models/w_bgrap.mdl"},
            {"weapon_m249", ItemKind::M249, "models/w_saw.mdl"},
            {"weapon_sniperrifle", ItemKind::Sniper, "models/w_m40a1.mdl"},
            {"ammo_762", ItemKind::Ammo762, "models/w_m40a1clip.mdl"},
            {"weapon_penguin", ItemKind::Penguin, "models/w_penguinnest.mdl"},
            {"item_ctfregeneration", ItemKind::CtfRegeneration, "models/w_health.mdl"},
            {"item_ctfportablehev", ItemKind::CtfPortableHev, "models/w_porthev.mdl"},
            {"item_ctflongjump", ItemKind::CtfLongJump, "models/w_jumppack.mdl"},
            {"item_ctfbackpack", ItemKind::CtfBackpack, "models/w_backpack.mdl"},
            {"item_ctfaccelerator", ItemKind::CtfAccelerator, "models/w_accelerator.mdl"},
            {"ammo_eagleclip", ItemKind::EagleClip, "models/w_9mmclip.mdl"},
            {"weaponbox", ItemKind::Weaponbox, "models/w_weaponbox.mdl"},
            {"item_antidote", ItemKind::Antidote, "models/w_antidote.mdl"},
            {"item_security", ItemKind::Security, "models/w_security.mdl"},
            {"item_airtank", ItemKind::Airtank, "models/w_oxygen.mdl"},
            {"item_longjump", ItemKind::LongJump, "models/w_longjump.mdl"},
            {"item_armorvest", ItemKind::ArmorVest, "models/barney_vest.mdl"},
            {"item_helmet", ItemKind::Helmet, "models/barney_helmet.mdl"},
        };

        /// They Hunger's, before those (its game only): its own weapons, and
        /// Half-Life's whose places its own took -- the hand grenade its
        /// TNT, the egon its flamethrower, the hornetgun its chaingun.
        const ItemClass kHungerItemClasses[] = {
            {"weapon_th_shovel", ItemKind::Shovel, "models/w_shovel.mdl"},
            {"weapon_th_spanner", ItemKind::Spanner, "models/backpack.mdl"},
            {"weapon_th_ap9", ItemKind::Ap9, "models/w_ap9.mdl"},
            {"ammo_th_ap9", ItemKind::Ap9Clip, "models/w_ap9clip.mdl"},
            {"weapon_th_taurus", ItemKind::Taurus, "models/w_taurus.mdl"},
            {"ammo_th_taurus", ItemKind::TaurusClip, "models/w_taurusclip.mdl"},
            {"weapon_th_sniper", ItemKind::Hkg36, "models/w_hkg36.mdl"},
            {"weapon_einar1", ItemKind::Einar1, "models/w_isotopebox.mdl"},
            {"ammo_th_sniper", ItemKind::RifleRounds, "models/w_antidote.mdl"},
            {"ammo_einar1", ItemKind::RifleRounds, "models/w_antidote.mdl"},
            {"weapon_th_medkit", ItemKind::Medkit, "models/w_tfc_medkit.mdl"},
            {"weapon_th_chaingun", ItemKind::Chaingun, "models/w_tfac.mdl"},
            {"weapon_hornetgun", ItemKind::Chaingun, "models/w_tfac.mdl"},
            {"weapon_egon", ItemKind::Flamethrower, "models/w_egon.mdl"},
            {"ammo_egonclip", ItemKind::Gas, "models/w_gas.mdl"},
            {"weapon_handgrenade", ItemKind::Grenades, "models/w_tnt.mdl"},
            // (The pistol, where the map sets it down with its silencer on,
            // "body" 1 -- most of its maps do: below.)
            {"weapon_9mmhandgun", ItemKind::SilencedGlock, "models/w_silencer.mdl"},
        };

        /// What a func_breakable or func_pushable leaves when it breaks: its
        /// "spawnobject", an index into the game's own list
        /// (CBreakable::pSpawnObjects). Null for none, or one not lying about
        /// in this port.
        const ItemClass *spawnObjectOf(const Entity &entity)
        {
            static const char *const kSpawnObjects[] = {
                nullptr,           "item_battery",   "item_healthkit",   "weapon_9mmhandgun", "ammo_9mmclip",
                "weapon_9mmar",    "ammo_9mmar",     "ammo_argrenades",  "weapon_shotgun",    "ammo_buckshot",
                "weapon_crossbow", "ammo_crossbow",  "weapon_357",       "ammo_357",          "weapon_rpg",
                "ammo_rpgclip",    "ammo_gaussclip", "weapon_handgrenade", "weapon_tripmine", "weapon_satchel",
                "weapon_snark",    "weapon_hornetgun"};
            const std::string cls = lowered(entity.className());
            if (cls != "func_breakable" && cls != "func_pushable")
                return nullptr;
            const long object = std::lround(numberKey(entity, "spawnobject"));
            if (object <= 0 || object >= static_cast<long>(std::size(kSpawnObjects)))
                return nullptr;
            // (They Hunger's own in Half-Life's places first, in its game.)
            // (A pistol out of a crate has no silencer.)
            for (const ItemClass &item : kHungerItemClasses)
            {
                if (activeGame == kGameHunger && item.kind != ItemKind::SilencedGlock &&
                    std::string(item.cls) == kSpawnObjects[object])
                    return &item;
            }
            for (const ItemClass &item : kItemClasses)
            {
                if (std::string(item.cls) == kSpawnObjects[object])
                    return &item;
            }
            return nullptr;
        }

        /// One of the people (talkmonster.cpp's): given chosen clips, not
        /// every one their model has.
        bool isPersonKind(ActorKind kind)
        {
            return kind == ActorKind::Scientist || kind == ActorKind::Guard || kind == ActorKind::Sitter ||
                   kind == ActorKind::Gman || kind == ActorKind::Generic || kind == ActorKind::Otis ||
                   kind == ActorKind::DrillSergeant || kind == ActorKind::Recruit;
        }

        /// They Hunger's guard by the map's flags (or, made, his maker's,
        /// which it passes on): a zombie cop (64), and the skin the game's
        /// Spawn gives each -- a cop's (0) a zombie's, young or old (one
        /// picked by `e`, the same every cook), the asylum guard's (3) his
        /// zombie's (4); and to one who is not a zombie, the living man's.
        std::uint32_t hungerGuardSkin(std::uint32_t skin, bool cop, std::size_t e)
        {
            if (cop)
                return skin == 0 ? 1 + static_cast<std::uint32_t>(e % 2) : (skin == 3 ? 4 : skin);
            return skin == 1 || skin == 2 ? 0 : (skin == 4 ? 3 : skin);
        }
        void hungerGuard(ActorRecord &actor, int spawnflags, std::size_t e)
        {
            const bool cop = (spawnflags & 64) != 0;
            const std::uint32_t skin = hungerGuardSkin((actor.item >> kActorSkinShift) & 0xFFu, cop, e);
            actor.item = (actor.item & ~(0xFFu << kActorSkinShift)) | (skin << kActorSkinShift) |
                         (cop ? kGuardZombieCop : 0u);
        }

        /// They Hunger's zombie, by the map's keys (or, made, its maker's,
        /// which it passes on): its voice, the folder its "message" names in
        /// place of "zombie" (kZombieVoice), and whether it walks fast
        /// (1024: kZombieFast).
        void hungerZombie(ActorRecord &actor, const Entity &entity)
        {
            actor.item |= static_cast<std::uint32_t>(hungerZombieVoice(entity.value("message")));
            if (static_cast<int>(numberKey(entity, "spawnflags")) & 1024)
                actor.item |= kZombieFast;
        }

        /// The most places a monstermaker keeps for what it makes (the
        /// game's largest, a snark pit's, is fifteen). The first
        /// kMakerPlacesInPlace are kept after its record's actor; the rest
        /// after every other actor (level version 66), so that none moves.
        constexpr int kMaxMakerPlaces = 16;
        constexpr int kMakerPlacesInPlace = 3;

        /// Whether an actor of this kind may move about, and so be told to
        /// walk or run: not what stays where the map put it -- a mine on a
        /// wall, a gun on its mount, a barnacle, a tentacle in its pit, a
        /// plant of Xen, a body, a pickup.
        bool walks(ActorKind kind)
        {
            switch (kind)
            {
            case ActorKind::Tripmine:
            case ActorKind::Item:
            case ActorKind::Pose:
            case ActorKind::Barnacle:
            case ActorKind::Miniturret:
            case ActorKind::Sentry:
            case ActorKind::Turret:
            case ActorKind::Tentacle:
            case ActorKind::Xen:
            case ActorKind::Cycler:
                return false;
            default:
                return true;
            }
        }
        /// Opposing Force's dead (their classes' m_szPoses: the map's "pose"
        /// picks one), and whose model each lies in.
        struct OpForPose
        {
            const char *cls;
            const char *model;
            const char *poses[9];
            int count;
        };
        inline const OpForPose *opForPose(const std::string &cls)
        {
            static const OpForPose kPoses[] = {
                {"monster_human_grunt_ally_dead", "models/hgrunt_opfor.mdl",
                 {"deadstomach", "deadside", "deadsitting", "dead_on_back", "hgrunt_dead_stomach", "dead_headcrabed",
                  "dead_canyon"},
                 7},
                {"monster_otis_dead", "models/otis.mdl",
                 {"lying_on_back", "lying_on_side", "lying_on_stomach", "stuffed_in_vent", "dead_sitting"},
                 5},
                {"monster_cleansuit_scientist_dead", "models/cleansuit_scientist.mdl",
                 {"lying_on_back", "lying_on_stomach", "dead_sitting", "dead_hang", "dead_table1", "dead_table2",
                  "dead_table3", "scientist_deadpose1", "dead_against_wall"},
                 9},
                {"monster_zombie_soldier_dead", "models/zombie_soldier.mdl", {"dead_on_stomach", "dead_on_back"}, 2},
                {"monster_gonome_dead", "models/gonome.mdl", {"dead_on_stomach1", "dead_on_back", "dead_on_side"}, 3},
                {"monster_massassin_dead", "models/massn.mdl", {"deadstomach", "deadside", "deadsitting"}, 3},
                {"monster_alien_slave_dead", "models/islave.mdl", {"dead_on_stomach"}, 1},
                {"monster_houndeye_dead", "models/houndeye_dead.mdl", {"dead"}, 1},
                {"monster_skeleton_dead", "models/skeleton.mdl",
                 {"s_onback", "s_sitting", "dead_against_wall", "dead_stomach"},
                 4},
            };
            for (const OpForPose &pose : kPoses)
            {
                if (cls == pose.cls)
                    return &pose;
            }
            return nullptr;
        }

        /// The soldier a rope sends down (CHGruntRepel and its kin make the
        /// plain monster): his class, or the class given when it is no rope.
        std::string unroped(const std::string &cls)
        {
            if (cls == "monster_grunt_repel")
                return "monster_human_grunt";
            if (cls == "monster_grunt_ally_repel")
                return "monster_human_grunt_ally";
            if (cls == "monster_medic_ally_repel")
                return "monster_human_medic_ally";
            if (cls == "monster_torch_ally_repel")
                return "monster_human_torch_ally";
            if (cls == "monster_assassin_repel")
                return "monster_male_assassin";
            return cls;
        }

        ActorInfo actorOf(const Entity &entity)
        {
            ActorInfo info;
            std::string cls(entity.className());
            const int pose = static_cast<int>(numberKey(entity, "pose"));
            int spare = 0;
            if (cls == "monstermaker")
            {
                // It is what it makes, a few times over: as many as the map
                // lets be alive at once (m_iMaxLiveChildren). A swarm of
                // roaches is scenery, and each is a place kept: three.
                cls = lowered(entity.value("monstertype"));
                const int count = static_cast<int>(numberKey(entity, "monstercount"));
                const int alive = static_cast<int>(numberKey(entity, "m_imaxlivechildren"));
                const int most = cls == "monster_cockroach" ? 3 : kMaxMakerPlaces;
                spare = std::clamp(alive > 0 ? alive : (count > 0 ? count : 2), 1, most);
                if (count > 0)
                    spare = std::min(spare, count);
            }
            // A soldier who comes down a rope when told (CHGruntRepel): a
            // soldier, with his rope's clips (below), not there until then.
            // (Opposing Force's soldiers of the player's side, and their
            // medic, the same: CHGruntAllyRepel, CMedicAllyRepel.)
            const std::string soldier = unroped(cls);
            const bool repel = soldier != cls;
            cls = soldier;
            // The game's other name for the alien slave (islave.cpp links
            // both to CISlave).
            if (cls == "monster_vortigaunt")
                cls = "monster_alien_slave";
            // The campaign's suit is not an item_suit: it is a "world_items"
            // of type 45 (44 is a battery; the antidote and the security
            // card, 42 and 43, were never finished in the game either).
            if (cls == "world_items")
            {
                const int type = static_cast<int>(numberKey(entity, "type"));
                cls = type == 45 ? "item_suit" : (type == 44 ? "item_battery" : "");
            }
            const bool hunger = activeGame == kGameHunger;
            for (std::size_t n = 0; n < (hunger ? std::size(kHungerItemClasses) : 0) + std::size(kItemClasses); ++n)
            {
                const std::size_t own = hunger ? std::size(kHungerItemClasses) : 0;
                const ItemClass &item = n < own ? kHungerItemClasses[n] : kItemClasses[n - own];
                // (The maps write some of these with capitals: weapon_9mmAR.)
                if (lowered(cls) != item.cls)
                    continue;
                if (item.kind == ItemKind::SilencedGlock && numberKey(entity, "body") != 1)
                    continue;
                info = {true, ActorKind::Item, item.file, {"idle"}, "idle"};
                // (A model with no "idle" lies as its first sequence has it,
                // as the game shows it: Blue Shift's vest and helmet have
                // idle1 and on. Not in the rest pose of its bones, turned
                // and off to one side.)
                info.firstSequence = true;
                // (A tripmine lying about is the held model's mine alone, as
                // it lies on the ground: below.)
                if (item.kind == ItemKind::Tripmine)
                {
                    info.clips = {"ground"};
                    info.startClip = "ground";
                }
                info.solid = false;
                info.item = item.kind;
                // (Made by a maker, as of3a2's displacer: kept, not there
                // until it is made.)
                info.spare = spare;
                return info;
            }
            if (cls == "monster_headcrab")
            {
                info = {true, ActorKind::Headcrab, "models/headcrab.mdl",
                        {"idle1", "run", "jump", "flinch", "dieback"}, "idle1"};
            }
            // (They Hunger's chicken and hand are headcrabs in other models:
            // kHeadcrabChicken, kHeadcrabHand. The hand's clips are named
            // as a headcrab's.)
            else if (activeGame == kGameHunger && cls == "monster_th_chicken")
            {
                info = {true, ActorKind::Headcrab, "models/chicken.mdl",
                        {"idle1", "run1", "walk1", "jump", "flinch2", "diesimple"}, "idle1"};
            }
            else if (activeGame == kGameHunger && cls == "einar_hand")
            {
                info = {true, ActorKind::Headcrab, "models/thehand.mdl",
                        {"idle1", "run", "jump", "flinch", "dieback"}, "idle1"};
            }
            // (Its zombie bull, a kind of its own; its megasquid, a bullsquid
            // in a bigger model: kSquidMega.)
            else if (activeGame == kGameHunger && cls == "monster_th_zombiebull")
            {
                info = {true, ActorKind::ZombieBull, "models/zombiebull.mdl",
                        {"idle", "walk", "run", "bite", "whip", "flinchs", "die1"}, "idle"};
            }
            else if (activeGame == kGameHunger && cls == "monster_th_megasquid")
            {
                info = {true, ActorKind::Bullsquid, "models/megasquid.mdl",
                        {"idle", "run", "range", "bite", "flinchs", "die1"}, "idle"};
            }
            else if (cls == "monster_zombie" || cls == "monster_zombie_soldier" || cls == "monster_zombie_barney")
            {
                // (Opposing Force's soldier and guard are zombies in their
                // own models, which have a zombie's clips: the guard is one
                // in all, the soldier a fifth tougher -- kZombieSoldier.
                // They Hunger's is in the map's model when it names one: its
                // others have a zombie's clips too.)
                info = {true, ActorKind::Zombie,
                        cls == "monster_zombie_soldier"  ? "models/zombie_soldier.mdl"
                        : cls == "monster_zombie_barney" ? "models/zombie_barney.mdl"
                        : activeGame == kGameHunger && !entity.value("model").empty()
                            ? lowered(entity.value("model"))
                            : "models/zombie.mdl",
                        {"idle1", "walk", "attack1", "attack2", "flinchsmall", "diesimple"}, "idle1"};
            }
            else if (cls == "monster_barnacle")
            {
                info = {true, ActorKind::Barnacle, "models/barnacle.mdl",
                        {"idle1", "attack1", "chewcycle", "flinch_sm", "death"}, "idle1"};
            }
            else if (cls == "monster_alien_slave")
            {
                info = {true, ActorKind::Slave, "models/islave.mdl",
                        {"idle1", "walk1", "attack1", "zapattack1", "flinch2", "diesimple"}, "idle1"};
            }
            // (They Hunger's baby kelly: an alien slave in its own model, with
            // the slave's clips -- kSlaveKelly.)
            else if (activeGame == kGameHunger && cls == "monster_th_babykelly")
            {
                info = {true, ActorKind::Slave, "models/babykelly.mdl",
                        {"idle1", "walk1", "attack1", "zapattack1", "flinch2", "diesimple"}, "idle1"};
            }
            else if (cls == "monster_bullchicken")
            {
                info = {true, ActorKind::Bullsquid, "models/bullsquid.mdl",
                        {"idle", "run", "range", "bite", "whip", "flinchs", "die1"}, "idle"};
            }
            else if (cls == "monster_houndeye")
            {
                info = {true, ActorKind::Houndeye, "models/houndeye.mdl",
                        {"idle1", "run", "attack", "flinch_small", "die", "madidle"}, "idle1"};
            }
            // Round 3 (HlAliens.hpp): what they play by name, besides what
            // their activities give them (kDsActivities, below).
            else if (cls == "monster_cockroach")
            {
                info = {true, ActorKind::Cockroach, "models/roach.mdl", {}, ""};
                info.firstSequence = true;
                info.solid = false; // (stepped on, not walked into)
            }
            else if (cls == "monster_rat")
            {
                info = {true, ActorKind::Rat, "models/bigrat.mdl", {}, "idle7"}; // (the heaviest idle: a DS keeps only it)
            }
            else if (cls == "monster_leech")
            {
                info = {true, ActorKind::Leech, "models/leech.mdl", {"swim", "attack", "death"}, "swim"};
                info.solid = false;
            }
            else if (cls == "monster_alien_grunt")
            {
                info = {true, ActorKind::AlienGrunt, "models/agrunt.mdl", {"idle1", "walk", "run", "diesimple"},
                        "idle1"};
            }
            // (They Hunger's Cyber Franklin: an alien grunt in a man's model,
            // the soldier's clips -- kGruntFranklin.)
            else if (activeGame == kGameHunger && cls == "monster_th_cyberfranklin")
            {
                info = {true, ActorKind::AlienGrunt, "models/franklin2.mdl", {"idle1", "walk1", "run", "diesimple"},
                        "idle1"};
            }
            else if (cls == "monster_alien_controller")
            {
                info = {true, ActorKind::Controller, "models/controller.mdl",
                        {"float", "forward", "backward", "up", "down", "fall", "die1"}, "float"};
            }
            else if (cls == "monster_snark")
            {
                info = {true, ActorKind::Snark, "models/w_squeak.mdl", {"run", "jump"}, "run"};
                info.solid = false;
            }
            else if (cls == "monster_miniturret" || cls == "monster_sentry" || cls == "monster_turret")
            {
                info = {true,
                        cls == "monster_sentry" ? ActorKind::Sentry
                                                : (cls == "monster_turret" ? ActorKind::Turret : ActorKind::Miniturret),
                        cls == "monster_sentry" ? "models/sentry.mdl"
                                                : (cls == "monster_turret" ? "models/turret.mdl" : "models/miniturret.mdl"),
                        {"idle_off", "fire", "spin", "deploy", "retire", "die"}, "idle_off"};
            }
            else if (cls == "monster_human_grunt")
            {
                // What he can be seen to do depends on what he carries (the
                // game's bits: none set is an MP5 and grenades).
                int weapons = static_cast<int>(numberKey(entity, "weapons"));
                weapons = weapons == 0 || spare != 0 ? 3 : weapons;
                std::vector<std::string> clips = {"idle1", "combatidle", "crouching_idle", "run", "limpingrun",
                                                  "smflinch", "frontkick", "diesimple", "dieback1", "diebackwards",
                                                  "dieforward", "dieheadshot", "diegutshot", "cower",
                                                  "victorydance", "advance_signal", "flank_signal", "drop_grenade",
                                                  "barnacled1", "barnacled2", "barnacled3", "barnacled4"};
                if (weapons & 8)
                    clips.insert(clips.end(), {"standing_shotgun", "crouching_shotgun", "reload_shotgun"});
                else
                    clips.insert(clips.end(), {"standing_mp5", "crouching_mp5", "reload_mp5"});
                if (weapons & 2)
                    clips.push_back("throwgrenade");
                if (weapons & 4)
                    clips.push_back("launchgrenade");
                if (repel)
                    clips.insert(clips.end(), {"repel_repel", "repel_shoot", "repel_land"});
                info = {true, ActorKind::Grunt, "models/hgrunt.mdl", clips, "idle1"};
            }
            else if (cls == "monster_tripmine")
            {
                info = {true, ActorKind::Tripmine, "models/v_tripmine.mdl", {"world"}, "world"};
                info.solid = false;
            }
            // Round 4 (HlMilitary.hpp).
            else if (cls == "monster_osprey")
            {
                info = {true, ActorKind::Osprey, "models/osprey.mdl", {"rotor"}, "rotor"};
                info.solid = false; // (in the sky; and its box would be its rotors')
            }
            else if (cls == "monster_gargantua")
            {
                info = {true, ActorKind::Gargantua, "models/garg.mdl", {"idle1", "walk", "run", "die"}, "idle1"};
            }
            else if (cls == "monster_human_assassin")
            {
                // (Its flight is no activity's: by name, as its code plays it.)
                info = {true, ActorKind::Assassin, "models/hassassin.mdl",
                        {"idle1", "run", "shoot", "jump", "fly_up", "fly_attack", "fly_down", "landfromjump",
                         "grenadethrow", "die_simple"},
                        "idle1"};
            }
            else if (cls == "monster_flyer_flock" || cls == "monster_flyer")
            {
                // (A flock's boids: cooked as many as it has, below. One on
                // its own is a flock of one, its own leader: CFlockingFlyer
                // with no squad leads itself.)
                info = {true, ActorKind::Boid, "models/boid.mdl", {"idle"}, "idle"};
                info.solid = false;
            }
            else if (cls == "monster_nihilanth")
            {
                // (Every clip its think plays by name.)
                info = {true, ActorKind::Nihilanth, "models/nihilanth.mdl",
                        {"float", "attack1", "attack2", "recharge", "float_open", "attack1_open", "attack2_open",
                         "flinch1", "die1", "walk_u", "walk_d", "walk_r", "walk_l"},
                        "float"};
            }
            else if (cls == "monster_bigmomma")
            {
                // (What her path's nodes have her play are added by name:
                // collectModelNeeds.)
                info = {true, ActorKind::BigMomma, "models/big_mom.mdl",
                        {"idle1", "walk", "run", "death", "claw", "spawn", "mortar", "flinch", "jump"}, "idle1"};
            }
            else if (cls == "monster_apache" || cls == "monster_blkop_apache")
            {
                // (Opposing Force's Black Ops apache: the same in its own
                // colours. They Hunger's is in the map's model when it names
                // one.)
                info = {true, ActorKind::Apache,
                        cls == "monster_blkop_apache"                             ? "models/blkop_apache.mdl"
                        : activeGame == kGameHunger && !entity.value("model").empty() ? lowered(entity.value("model"))
                                                                                    : "models/apache.mdl",
                        {"idle"}, "idle"};
            }
            // (Decay's: what flies as an apache does, and what it flies at.)
            else if (activeGame == kGameDecay && cls == "monster_alienflyer")
            {
                info = {true, ActorKind::Apache, "models/flyer.mdl", {"idle1"}, "idle1"};
            }
            else if (activeGame == kGameDecay && cls == "item_focusemitter")
            {
                info = {true, ActorKind::FocusEmitter, "models/focus_emitter.mdl",
                        {"idle_closed", "deploy", "idle_open", "broken1", "broken2", "death"}, "idle_closed"};
                info.solid = true;
            }
            // (They Hunger's boss: an apache in a model of its own, or the
            // map's -- kApacheBoss.)
            else if (activeGame == kGameHunger && cls == "monster_th_boss")
            {
                info = {true, ActorKind::Apache,
                        entity.value("model").empty() ? "models/boss.mdl" : lowered(entity.value("model")), {"idle"},
                        "idle"};
            }
            else if (cls == "monster_tentacle")
            {
                // Every clip its think finds by the model's own graph of them
                // (HlAliens.hpp's tentacle::kSeqs), and the map's scenes'.
                // (Opposing Force's spawnflag 64: its other model, which
                // rises and strikes as its own.)
                const bool third = (static_cast<int>(numberKey(entity, "spawnflags")) & 64) != 0;
                info = {true, ActorKind::Tentacle, third ? "models/tentacle3.mdl" : "models/tentacle2.mdl",
                        {"pit_idle", "rise_to_temp1", "temp1_to_floor", "floor_idle", "floor_fidget_pissed",
                         "floor_fidget_smallrise", "floor_fidget_wave", "floor_strike", "floor_tap", "floor_rotate",
                         "floor_rear", "floor_rear_idle", "floor_to_lev1", "lev1_idle", "lev1_fidget_claw",
                         "lev1_fidget_shake", "lev1_fidget_snap", "lev1_strike", "lev1_tap", "lev1_rotate",
                         "lev1_rear", "lev1_rear_idle", "lev1_to_lev2", "lev2_idle", "lev2_fidget_shake",
                         "lev2_fidget_tut", "lev2_strike", "lev2_tap", "lev2_rotate", "lev2_rear",
                         "lev2_rear_idle", "lev2_to_lev3", "lev3_idle", "lev3_fidget_shake", "lev3_fidget_side",
                         "lev3_strike", "lev3_tap", "lev3_rotate", "lev3_rear", "lev3_rear_idle",
                         "lev3_to_engine", "engine_idle", "engine_sway", "engine_swat", "engine_bob",
                         "engine_death1", "engine_death2", "engine_death3"},
                        "pit_idle"};
            }
            else if (cls == "monster_ichthyosaur")
            {
                info = {true, ActorKind::Ichthyosaur, "models/icky.mdl", {"swim", "thrust", "bite_r", "bite_l",
                                                                          "die1", "bellyup"},
                        "swim"};
            }
            else if (cls == "monster_babycrab")
            {
                info = {true, ActorKind::BabyCrab, "models/baby_headcrab.mdl",
                        {"idle1", "run", "jump", "flinch", "dieback"}, "idle1"};
            }
            // (Opposing Force's monsters, below, its makers make too: its
            // shock troopers, Black Ops and pit drones -- not its people.
            // They Hunger's make its guards and scientists too: zombie cops
            // as often as not.)
            else if (spare != 0 && cls != "monster_shocktrooper" && cls != "monster_male_assassin" &&
                     cls != "monster_shockroach" && cls != "monster_pitdrone" && cls != "monster_gonome" &&
                     !(activeGame == kGameHunger &&
                       (cls == "monster_barney" || cls == "monster_scientist" || cls == "einar_civ")))
            {
                return info; // a maker of something there is not
            }
            else if (cls == "monster_hevsuit_dead")
            {
                // (The game's is player.mdl; the suit it lies in is the
                // same as the one a player in a game between consoles wears,
                // which is not called "player" here: kPlayerModelName.)
                static const char *const kPoses[] = {"deadback", "deadsitting", "deadstomach", "deadtable"};
                const char *clip = kPoses[std::clamp(pose, 0, 3)];
                info = {true, ActorKind::Pose, "models/player/gordon/gordon.mdl", {clip}, clip};
                info.solid = false;
            }
            else if (cls == "monster_hgrunt_dead")
            {
                static const char *const kPoses[] = {"deadstomach", "deadside", "deadsitting"};
                const char *clip = kPoses[std::clamp(pose, 0, 2)];
                info = {true, ActorKind::Pose, "models/hgrunt.mdl", {clip}, clip};
                info.solid = false;
            }
            else if (cls == "monster_wheelchair")
            {
                // (Decay's Keller: what of a scientist's he has in his chair.)
                info = {true, ActorKind::Scientist, "models/wheelchair_sci.mdl",
                        {"idle", "walk", "run", "run_scared", "turn_left", "turn_right", "big_flinch", "small_flinch",
                         "scared", "scared2", "scared3", "die1", "die2"},
                        "idle"};
            }
            else if (cls == "monster_scientist" || cls == "monster_rosenberg" || cls == "monster_cleansuit_scientist" ||
                     cls == "einar_civ")
            {
                // (What his schedules ask for, by what each clip is for:
                // standing, going, going scared, flinching, crouching in
                // fear, his panic, his needle and its shot, his deaths and
                // the barnacle's -- not every one of his model's, which
                // would be three times the memory. Opposing Force's in his
                // clean suit is one in another model, which has them all:
                // the same health, the same heal. They Hunger's civilian is
                // a scientist in a model of five heads, the same clips.)
                info = {true, ActorKind::Scientist,
                        cls == "monster_cleansuit_scientist" ? "models/cleansuit_scientist.mdl"
                        : cls == "einar_civ"                 ? "models/civ.mdl"
                        : cls == "monster_rosenberg" && activeGame == kGameDecay
                            ? "models/scientist_rosenberg.mdl"
                                                             : "models/scientist.mdl",
                        {"idle1", "walk", "walk_scared", "run", "run1", "flinch", "flinch1", "crouchstand",
                         "crouch_idle", "panic", "pull_needle", "return_needle", "give_shot", "diesimple",
                         "dieforward1", "diebackward", "headshot", "gutshot", "barnacled1", "barnacled2",
                         "barnacled3", "barnacled4"},
                        "idle1"};
            }
            else if (cls == "monster_barney")
            {
                // (They Hunger's guard is in the map's model when it names
                // one: its pilots'.)
                info = {true, ActorKind::Guard,
                        activeGame == kGameHunger && !entity.value("model").empty() ? lowered(entity.value("model"))
                                                                                     : "models/barney.mdl",
                        {"idle1", "walk", "run", "diesimple", "diecrump", "dieforward", "diebackward", "diegutshot",
                         "shootgun", "shootgun2", "draw", "disarm", "smlflinch", "barnaclehit", "barnaclepull",
                         "barnaclecrunch", "barnaclechew"},
                        "idle1"};
            }
            else if (cls == "monster_otis")
            {
                // (Barney's clips: otis.mdl has them all.)
                info = {true, ActorKind::Otis, "models/otis.mdl",
                        {"idle1", "walk", "run", "diesimple", "diecrump", "dieforward", "diebackward", "diegutshot",
                         "shootgun", "shootgun2", "draw", "disarm", "smlflinch", "barnaclehit", "barnaclepull",
                         "barnaclecrunch", "barnaclechew"},
                        "idle1"};
            }
            else if (cls == "monster_drillsergeant")
            {
                // (Barney's clips that drill.mdl has: no gun, no barnacle.)
                info = {true, ActorKind::DrillSergeant, "models/drill.mdl",
                        {"idle1", "walk", "run", "diesimple", "dieforward", "diebackward", "smlflinch"},
                        "idle1"};
            }
            else if (cls == "monster_recruit")
            {
                // (recruit.mdl has no flinch nor death: the rest of his
                // clips are the scripts'.)
                info = {true, ActorKind::Recruit, "models/recruit.mdl", {"idle1", "walk", "run"}, "idle1"};
            }
            else if (cls == "monster_human_grunt_ally")
            {
                // A grunt's clips, his gun's (the first the map's "weapons"
                // has of MP5, shotgun, SAW), and a grunt's grenades.
                const int weapons = static_cast<int>(numberKey(entity, "weapons"));
                std::vector<std::string> clips = {"idle1", "combatidle", "crouching_idle", "run", "limpingrun",
                                                  "smflinch", "frontkick", "diesimple", "dieback1", "diebackwards",
                                                  "dieforward", "dieheadshot", "diegutshot", "cower",
                                                  "victorydance", "advance_signal", "flank_signal", "drop_grenade",
                                                  "barnacled1", "barnacled2", "barnacled3", "barnacled4"};
                if (weapons & 1)
                    clips.insert(clips.end(), {"standing_mp5", "crouching_mp5", "reload_mp5"});
                else if (weapons & 8)
                    clips.insert(clips.end(), {"standing_shotgun", "crouching_shotgun", "reload_shotgun"});
                else if (weapons & 16)
                    clips.insert(clips.end(), {"standing_saw", "crouching_saw", "reload_saw"});
                if (weapons & 2)
                    clips.push_back("throwgrenade");
                if (weapons & 4)
                    clips.push_back("launchgrenade");
                if (repel)
                    clips.insert(clips.end(), {"repel_repel", "repel_shoot", "repel_land"});
                info = {true, ActorKind::GruntAlly, "models/hgrunt_opfor.mdl", clips, "idle1"};
            }
            else if (cls == "monster_shocktrooper")
            {
                // Race X's soldier: a grunt's clips, with his gun's names
                // (the roach's), and his grenades'; his crouch is his own
                // (ACT_CROUCH, which a grunt's model has on crouching_idle).
                info = {true, ActorKind::ShockTrooper, "models/strooper.mdl",
                        {"idle1", "combatidle", "crouching_idle", "crouching_wait", "run", "limpingrun", "smflinch", "frontkick",
                         "diesimple", "dieback1", "diebackwards", "dieforward", "dieheadshot", "diegutshot", "cower",
                         "victorydance", "advance_signal", "flank_signal", "standing_mp5", "crouching_mp5",
                         "reload_mp5", "throwgrenade"},
                        "idle1"};
            }
            else if (cls == "monster_human_torch_ally")
            {
                // A soldier's clips, his Desert Eagle's (the MP5's names),
                // and his torch's own -- those his scripts play are theirs.
                std::vector<std::string> clips = {"idle1", "combatidle", "crouching_idle", "crouching_wait", "run",
                                                  "limpingrun", "smflinch", "frontkick", "diesimple", "dieback1",
                                                  "diebackwards", "dieforward", "dieheadshot", "diegutshot", "cower",
                                                  "victorydance", "advance_signal", "flank_signal", "barnacled1",
                                                  "barnacled2", "barnacled3", "barnacled4", "standing_mp5",
                                                  "crouching_mp5", "reload_mp5"};
                if (repel)
                    clips.insert(clips.end(), {"repel_repel", "repel_shoot", "repel_land"});
                info = {true, ActorKind::TorchAlly, "models/hgrunt_torch.mdl", clips, "idle1"};
            }
            else if (cls == "monster_male_assassin")
            {
                // A grunt's clips, his gun's (the MP5's, or the sniper
                // rifle's own: the map's "weapons" bit 8), his grenades'.
                int weapons = static_cast<int>(numberKey(entity, "weapons"));
                weapons = weapons == 0 ? 3 : weapons;
                std::vector<std::string> clips = {"idle1", "combatidle", "crouching_idle", "crouching_wait", "run",
                                                  "limpingrun", "smflinch", "frontkick", "diesimple", "dieback1",
                                                  "diebackwards", "dieforward", "dieheadshot", "diegutshot", "cower",
                                                  "victorydance", "advance_signal", "flank_signal", "drop_grenade",
                                                  "barnacled1", "barnacled2", "barnacled3", "barnacled4"};
                if (weapons & 8)
                    clips.insert(clips.end(), {"standing_m40a1", "crouching_m40a1", "reload_m40a1"});
                else
                    clips.insert(clips.end(), {"standing_mp5", "crouching_mp5", "reload_mp5"});
                if (weapons & 2)
                    clips.push_back("throwgrenade");
                if (weapons & 4)
                    clips.push_back("launchgrenade");
                if (repel)
                    clips.insert(clips.end(), {"repel_repel", "repel_shoot", "repel_land"});
                info = {true, ActorKind::MaleAssassin, "models/massn.mdl", clips, "idle1"};
            }
            else if (cls == "monster_shockroach")
            {
                // The roach off a shock trooper's arm: a headcrab's clips,
                // and its two other jumps.
                info = {true, ActorKind::ShockRoach, "models/w_shock_rifle.mdl",
                        {"idle1", "run", "walk", "jump", "jump_variation1", "jump_variation2", "flinch", "dieback"},
                        "idle1"};
            }
            else if (cls == "monster_pitdrone")
            {
                // Race X's pit drone: a bullsquid's clips, its spikes grown
                // again, and its hop.
                info = {true, ActorKind::PitDrone, "models/pit_drone.mdl",
                        {"idle", "run", "range", "bite", "whip", "reload", "jump", "flinchs", "die2"}, "idle"};
            }
            else if (cls == "monster_gonome")
            {
                // The gonome: a zombie's clips, its two runs, its bite, its
                // throw and its meal, all chosen by name or by what they are
                // for.
                info = {true, ActorKind::Gonome, "models/gonome.mdl",
                        {"idle1", "walk", "runshort", "runlong", "attack1", "attack2", "attack3", "small_flinch",
                         "diesimple", "victoryeat1"},
                        "idle1"};
            }
            else if (cls == "monster_alien_voltigore")
            {
                // Race X's voltigore: its clips chosen by what they are for.
                info = {true, ActorKind::Voltigore, "models/voltigore.mdl", {"idle1", "walk", "run", "diesimple"},
                        "idle1"};
            }
            else if (cls == "monster_alien_babyvoltigore")
            {
                // ... and its young, likewise.
                info = {true, ActorKind::BabyVoltigore, "models/baby_voltigore.mdl",
                        {"idle1", "walk", "run", "diesimple"}, "idle1"};
            }
            else if (cls == "monster_pitworm_up")
            {
                // The pit worm: every clip its think plays by name
                // (HlOpforBoss.hpp's kSeqNames).
                info = {true, ActorKind::PitWorm, "models/pit_worm_up.mdl",
                        {"idle", "idle2", "attack", "scream", "attacklow", "doorclaw1", "doorclaw2", "doorclaw3",
                         "eyeblast", "platclaw1", "platclaw2", "flinch1", "flinch2", "death"},
                        "idle"};
            }
            else if (cls == "item_nuclearbomb")
            {
                // Opposing Force's nuclear bomb: its case (its timer and
                // button are actors of their own, after it), which no one
                // walks through.
                info = {true, ActorKind::NuclearBomb, "models/nuke_case.mdl", {}, ""};
                info.firstSequence = true;
            }
            else if (cls == "monster_geneworm")
            {
                // The gene worm: every clip its think plays by name
                // (HlOpforBoss.hpp's kSeqNames). Its box is the game's, which
                // nobody walks into (they would be in its pool).
                info = {true, ActorKind::GeneWorm, "models/geneworm.mdl",
                        {"melee1", "melee2", "melee3", "dattack1", "dattack2", "dattack3", "eyepain1", "eyepain2",
                         "bigpain1", "bigpain2", "bigpain3", "bigpain4", "mad", "scream1", "scream2", "idle",
                         "idlepain", "idlepain2", "idlepain3", "death", "entry"},
                        "entry"};
                info.solid = false;
            }
            else if (cls == "monster_human_medic_ally")
            {
                // A soldier's clips, his pistol's (the MP5's names), and his
                // needle's.
                info = {true, ActorKind::MedicAlly, "models/hgrunt_medic.mdl",
                        {"idle1", "combatidle", "crouching_idle", "run", "limpingrun", "smflinch", "frontkick",
                         "diesimple", "dieback1", "diebackwards", "dieforward", "dieheadshot", "diegutshot", "cower",
                         "victorydance", "advance_signal", "flank_signal", "barnacled1", "barnacled2", "barnacled3",
                         "barnacled4", "standing_mp5", "crouching_mp5", "reload_mp5", "pull_needle", "store_needle",
                         "give_shot"},
                        "idle1"};
                if (repel)
                    info.clips.insert(info.clips.end(), {"repel_repel", "repel_shoot", "repel_land"});
            }
            else if (cls == "monster_gman")
            {
                info = {true, ActorKind::Gman, "models/gman.mdl", {"idle01", "walk"}, "idle01"};
            }
            else if (cls == "monster_sitting_scientist" || cls == "einar_civ_sit")
            {
                // (The five ways he sits, which he goes between: HlActors.hpp.
                // They Hunger's civilian sits as he does, in his own model.)
                info = {true, ActorKind::Sitter, cls == "einar_civ_sit" ? "models/civ.mdl" : "models/scientist.mdl",
                        {"sitlookleft", "sitlookright", "sitscared", "sitting2", "sitting3", "diesimple"},
                        "sitlookleft"};
            }
            else if (cls == "monster_scientist_dead" || cls == "einar_civ_dead")
            {
                static const char *const kPoses[] = {"lying_on_back", "lying_on_stomach", "dead_sitting",
                                                     "dead_hang",     "dead_table1",      "dead_table2",
                                                     "dead_table3"};
                const char *clip = kPoses[std::clamp(pose, 0, 6)];
                info = {true, ActorKind::Pose, cls == "einar_civ_dead" ? "models/civ.mdl" : "models/scientist.mdl",
                        {clip}, clip};
                info.solid = false;
            }
            else if (cls == "monster_barney_dead")
            {
                static const char *const kPoses[] = {"lying_on_back", "lying_on_side", "lying_on_stomach"};
                const char *clip = kPoses[std::clamp(pose, 0, 2)];
                info = {true, ActorKind::Pose, "models/barney.mdl", {clip}, clip};
                info.solid = false;
            }
            else if (opForPose(cls) != nullptr)
            {
                // Opposing Force's dead, each in the pose its map says.
                const OpForPose &dead = *opForPose(cls);
                const char *clip = dead.poses[std::clamp(pose, 0, dead.count - 1)];
                info = {true, ActorKind::Pose, dead.model, {clip}, clip};
                info.solid = false;
            }
            else if (cls == "op4mortar")
            {
                // Opposing Force's mortar: its model, its gun turned by its
                // logic record of the same name (HlOpforMortar.hpp); its idle,
                // and its kick as it fires. In nobody's way, as the game's.
                info = {true, ActorKind::Mortar, "models/mortar.mdl", {"idle", "fire"}, "idle"};
                info.solid = false;
            }
            else if (cls == "item_ctfflag" || cls == "item_ctfbase")
            {
                // Capture the Flag's flag, and the stand it is at home on:
                // the map's models (flag.mdl; civ_stand.mdl, mil_stand.mdl).
                // In nobody's way: the match takes a flag by where it is.
                info.is = true;
                info.file = lowered(entity.value("model"));
                if (info.file.empty())
                    info.file = cls == "item_ctfflag" ? "models/flag.mdl" : "models/civ_stand.mdl";
                info.solid = false;
                if (cls == "item_ctfflag")
                {
                    info.kind = ActorKind::CtfFlag;
                    info.clips = {kCtfFlagClips[0], kCtfFlagClips[1], kCtfFlagClips[2]};
                    info.startClip = kCtfFlagClips[0];
                }
                else
                {
                    info.kind = ActorKind::CtfBase;
                    info.firstSequence = true;
                }
            }
            else if (cls == "item_generic" && !entity.value("model").empty())
            {
                // Opposing Force's props (CItemGeneric): a model that plays
                // the sequence its map names over and over -- or, with none,
                // or one its model has not got (an egg's "null"; a
                // stretcher's is a sequence of its own), holds still
                // (HlActors' unknownClip); in nobody's way, hurt by nothing.
                const std::string sequence = lowered(entity.value("sequencename"));
                info.is = true;
                info.file = lowered(entity.value("model"));
                info.solid = false;
                info.firstSequence = true;
                const std::string held(entity.value("_pose")); // (Decay's: decayEntities)
                if (sequence.empty())
                {
                    info.kind = ActorKind::Pose;
                    if (!held.empty())
                    {
                        info.clips = {held};
                        info.startClip = held;
                    }
                }
                else
                {
                    info.kind = ActorKind::Cycler;
                    info.clips = {sequence};
                    info.startClip = sequence;
                }
            }
            else if (cls.rfind("xen_", 0) == 0)
            {
                // The plants of Xen: their own models, as the game gives
                // them. A light and a tree do things, by what their clips
                // are for; the rest only sway.
                struct Plant
                {
                    const char *cls;
                    XenPlant kind;
                    const char *file;
                    bool solid;
                };
                static const Plant kPlants[] = {
                    {"xen_hair", XenPlant::Hair, "models/hair.mdl", false},
                    {"xen_spore_small", XenPlant::SporeSmall, "models/fungus(small).mdl", true},
                    {"xen_spore_medium", XenPlant::SporeMedium, "models/fungus.mdl", true},
                    {"xen_spore_large", XenPlant::SporeLarge, "models/fungus(large).mdl", true},
                    {"xen_tree", XenPlant::Tree, "models/tree.mdl", true},
                    {"xen_plantlight", XenPlant::Light, "models/light.mdl", false},
                };
                for (const Plant &plant : kPlants)
                {
                    if (cls != plant.cls)
                        continue;
                    info = {true, ActorKind::Xen, plant.file, {}, ""};
                    info.solid = plant.solid;
                    info.xen = plant.kind;
                    if (plant.kind == XenPlant::Tree || plant.kind == XenPlant::Light)
                    {
                        info.activities = true;
                        if (plant.kind == XenPlant::Tree)
                            info.dsActivities = {kActIdle, kActMeleeAttack1};
                        else
                            info.dsActivities = {kActIdle, kActCrouch, kActCrouchIdle, kActStand};
                    }
                    else
                    {
                        info.firstSequence = true;
                    }
                }
            }
            else if (madeForPs2() &&
                     (cls == "item_healthcharger" || cls == "item_recharge" || cls == "item_eyescanner"))
            {
                // The PlayStation 2 version's wall units are models: this is what is seen
                // (HlUnits.hpp plays their clips), their record what is
                // used.
                if (cls == "item_healthcharger")
                    info = {true, ActorKind::Pose, "models/health_charger_body.mdl",
                            {"inactive", "deploy", "prep_shot", "give_shot", "shot_idle", "retract_shot", "retract_arm"},
                            "inactive"};
                else if (cls == "item_recharge")
                    info = {true, ActorKind::Pose, "models/hev.mdl",
                            {"rest", "deploy", "prep_charge", "give_charge", "charge_idle", "retract_charge", "retract_arm"},
                            "rest"};
                else
                    info = {true, ActorKind::Pose, "models/eye_scanner.mdl",
                            {"idle_closed", "activate", "idle_open", "deactivate"}, "idle_closed"};
                info.solid = false;
                info.skinsChange = true;
            }
            else if (madeForPs2() && cls == "_unitglass")
            {
                // What of a charger is seen through (chargerEntity): the
                // health one's tank, the suit one's pane.
                if (entity.value("model") == "models/hev_glass.mdl")
                    info = {true, ActorKind::Pose, "models/hev_glass.mdl", {"still"}, "still"};
                else
                    info = {true, ActorKind::Pose, "models/health_charger_both.mdl", {"still", "slosh", "to_rest"}, "still"};
                info.solid = false;
            }
            else if (cls == "ammo_spore")
            {
                // Opposing Force's spore plant: grows, is snatched, rests
                // bare, grows again (HlMonsters.hpp's sporePlantTick).
                info = {true, ActorKind::SporePlant, "models/spore_ammo.mdl", {"idle", "idle1", "spawndn", "snatchdn"},
                        "spawndn"};
            }
            else if (cls == "monster_op4loader")
            {
                // Opposing Force's loader: a monster_generic in its own
                // model that scripts walk about -- its idle, its walk (with
                // its steps), its turn; the rest its scripts' -- and that
                // nothing hurts (kGenericUnhurt).
                info = {true, ActorKind::Generic, "models/loader.mdl", {"idle", "boxwalk", "45_left"}, "idle"};
                info.firstSequence = true;
            }
            else if ((cls == "monster_generic" || cls == "monster_furniture" || cls == "cycler") &&
                     !entity.value("model").empty())
            {
                info.is = true;
                info.kind = cls == "cycler" ? ActorKind::Cycler
                                            : (cls == "monster_furniture" ? ActorKind::Furniture
                                                                          : ActorKind::Generic);
                info.file = lowered(entity.value("model"));
                info.firstSequence = true;
                // A monster_generic with flag 4 is scenery one walks through.
                info.solid = !(cls == "monster_generic" &&
                               (static_cast<int>(numberKey(entity, "spawnflags")) & 4));
            }
            // (The monsters that think as the game's do choose their clips by
            // what they are for: on a DSi all of those; on a DS what their
            // fights need -- not the hound's sleep or the squid's meal, nor
            // a death or a flinch for each place a blow lands.)
            // (People are given the clips their schedules ask for, above: the
            // DS has those; a DSi has every one with an activity besides.)
            static const std::uint8_t kDsActivities[] = {
                kActIdle,          kActWalk,          kActRun,           kActRangeAttack1, kActRangeAttack2,
                kActMeleeAttack1,  kActMeleeAttack2,  kActSpecialAttack1, kActSpecialAttack2, kActSmallFlinch,
                kActDieSimple,     kActHop,           kActLeap,          kActIdleAngry,    kActSignal1,
                kActSignal2,       kActSignal3,       kActCower,         kActWalkHurt,     kActRunHurt,
                kActBarnacleHit,   kActBarnaclePull,  kActBarnacleChomp, kActBarnacleChew, kActArm,
                kActDisarm};
            // (Not the tentacle: what it plays is no activity the game's
            // code knows; it is by name, all of it.)
            if (info.is && actorThinks(static_cast<std::uint8_t>(info.kind)) && info.kind != ActorKind::Generic &&
                info.kind != ActorKind::Tentacle && info.kind != ActorKind::Nihilanth)
            {
                info.activities = true;
                if (!isPersonKind(info.kind))
                    info.dsActivities.assign(std::begin(kDsActivities), std::end(kDsActivities));
            }
            // A monster_generic keeps what it stands about in (the game's
            // ACT_IDLE): its first sequence may be anything -- the
            // hologram's is a walk.
            if (info.is && info.kind == ActorKind::Generic)
                info.dsActivities.assign(1, kActIdle);
            // Only models, not sprites or brush models given by name.
            if (info.is && (info.file.size() < 5 || info.file.substr(info.file.size() - 4) != ".mdl"))
                info.is = false;
            info.spare = spare;
            return info;
        }

        std::string modelNameOf(const std::string &file)
        {
            const std::size_t slash = file.find_last_of("/\\");
            const std::string base = slash == std::string::npos ? file : file.substr(slash + 1);
            return base.substr(0, base.size() - 4);
        }

        /// The class name a scripted sequence may give in place of an
        /// actor's name, as the kind of actor it means; -1 if it is not one.
        int kindOfClass(const std::string &cls)
        {
            if (cls == "monster_scientist" || cls == "monster_rosenberg" || cls == "monster_cleansuit_scientist" ||
                cls == "einar_civ" || cls == "monster_wheelchair")
                return static_cast<int>(ActorKind::Scientist);
            if (cls == "monster_barney")
                return static_cast<int>(ActorKind::Guard);
            if (cls == "monster_otis")
                return static_cast<int>(ActorKind::Otis);
            if (cls == "monster_drillsergeant")
                return static_cast<int>(ActorKind::DrillSergeant);
            if (cls == "monster_recruit")
                return static_cast<int>(ActorKind::Recruit);
            if (cls == "monster_human_grunt_ally")
                return static_cast<int>(ActorKind::GruntAlly);
            if (cls == "monster_human_medic_ally")
                return static_cast<int>(ActorKind::MedicAlly);
            if (cls == "monster_human_torch_ally")
                return static_cast<int>(ActorKind::TorchAlly);
            if (cls == "monster_male_assassin")
                return static_cast<int>(ActorKind::MaleAssassin);
            if (cls == "monster_pitdrone")
                return static_cast<int>(ActorKind::PitDrone);
            if (cls == "monster_gonome")
                return static_cast<int>(ActorKind::Gonome);
            if (cls == "monster_alien_voltigore")
                return static_cast<int>(ActorKind::Voltigore);
            if (cls == "monster_alien_babyvoltigore")
                return static_cast<int>(ActorKind::BabyVoltigore);
            if (cls == "monster_pitworm_up")
                return static_cast<int>(ActorKind::PitWorm);
            if (cls == "monster_geneworm")
                return static_cast<int>(ActorKind::GeneWorm);
            if (cls == "monster_gman")
                return static_cast<int>(ActorKind::Gman);
            if (cls == "monster_generic")
                return static_cast<int>(ActorKind::Generic);
            if (cls == "monster_furniture")
                return static_cast<int>(ActorKind::Furniture);
            if (cls == "monster_headcrab")
                return static_cast<int>(ActorKind::Headcrab);
            if (cls == "monster_zombie" || cls == "monster_zombie_soldier" || cls == "monster_zombie_barney")
                return static_cast<int>(ActorKind::Zombie);
            if (cls == "monster_barnacle")
                return static_cast<int>(ActorKind::Barnacle);
            if (cls == "monster_alien_slave" || cls == "monster_vortigaunt" ||
                (activeGame == kGameHunger && cls == "monster_th_babykelly"))
                return static_cast<int>(ActorKind::Slave);
            if (cls == "monster_bullchicken" || (activeGame == kGameHunger && cls == "monster_th_megasquid"))
                return static_cast<int>(ActorKind::Bullsquid);
            if (activeGame == kGameHunger && cls == "monster_th_zombiebull")
                return static_cast<int>(ActorKind::ZombieBull);
            if (cls == "monster_houndeye")
                return static_cast<int>(ActorKind::Houndeye);
            if (cls == "monster_human_grunt")
                return static_cast<int>(ActorKind::Grunt);
            if (cls == "monster_gargantua")
                return static_cast<int>(ActorKind::Gargantua);
            if (cls == "monster_human_assassin")
                return static_cast<int>(ActorKind::Assassin);
            if (cls == "monster_ichthyosaur")
                return static_cast<int>(ActorKind::Ichthyosaur);
            return -1;
        }

        bool isScript(const std::string &cls)
        {
            return cls == "scripted_sequence" || cls == "aiscripted_sequence";
        }

        void addActivities(ModelNeed &need, const std::vector<std::uint8_t> &activities)
        {
            for (std::uint8_t activity : activities)
            {
                if (std::find(need.dsActivities.begin(), need.dsActivities.end(), activity) == need.dsActivities.end())
                    need.dsActivities.push_back(activity);
            }
        }
    } // namespace

    namespace
    {
        /// What an env_shooter throws, as the game names it, tidied (the
        /// maps write it with either slash and any case).
        std::string shootModel(const Entity &entity)
        {
            std::string file = lowered(entity.value("shootmodel"));
            for (char &c : file)
                c = c == '\\' ? '/' : c;
            while (!file.empty() && file[0] == '/')
                file.erase(0, 1);
            return file;
        }

        /// The models a breakable's pieces may be, as the game finds them:
        /// its own ("gibmodel", tidied as an env_shooter's is), then its
        /// material's (breakGibName). None for what never breaks -- the
        /// glass that never does, a box that only moves.
        std::vector<std::string> breakGibFiles(const Entity &entity)
        {
            const std::string cls = lowered(entity.className());
            const long spawnflags = std::lround(numberKey(entity, "spawnflags"));
            if (cls != "func_breakable" && !(cls == "func_pushable" && (spawnflags & 128)))
                return {};
            const auto material =
                static_cast<std::uint32_t>(std::clamp(std::lround(numberKey(entity, "material")), 0L, 9L));
            if (material == 7)
                return {};
            std::vector<std::string> files;
            std::string own = lowered(entity.value("gibmodel"));
            for (char &c : own)
                c = c == '\\' ? '/' : c;
            while (!own.empty() && own[0] == '/')
                own.erase(0, 1);
            if (own.size() > 4 && own.substr(own.size() - 4) == ".mdl")
                files.push_back(own);
            if (const char *name = breakGibName(material))
                files.push_back(std::string("models/") + name + ".mdl");
            return files;
        }

        /// An Opposing Force rope's models (env_rope's, env_electrified_wire's):
        /// its segments', then its last one's -- the game's own rope16.mdl if
        /// it names none. None for anything else.
        std::vector<std::string> ropeModelFiles(const Entity &entity)
        {
            const std::string cls = lowered(entity.className());
            if (cls != "env_electrified_wire" && cls != "env_rope")
                return {};
            std::vector<std::string> files;
            for (const char *key : {"bodymodel", "endingmodel"})
            {
                std::string file = lowered(entity.value(key));
                for (char &c : file)
                    c = c == '\\' ? '/' : c;
                while (!file.empty() && file[0] == '/')
                    file.erase(0, 1);
                files.push_back(file.size() > 4 && file.substr(file.size() - 4) == ".mdl" ? file
                                                                                          : "models/rope16.mdl");
            }
            return files;
        }
    } // namespace

    void modelClips(const MdlFile &mdl, const ModelNeed &need, std::vector<std::string> &ds,
                    std::vector<std::string> &dsi)
    {
        ds.clear();
        // (Its first sequence, unless it is asked for by name anyway.)
        if (need.firstSequence && !mdl.sequences.empty() &&
            std::none_of(need.clips.begin(), need.clips.end(), [&](const std::string &clip)
                         { return lowered(clip) == lowered(mdl.sequences[0].label); }))
            ds.push_back(mdl.sequences[0].label);
        ds.insert(ds.end(), need.clips.begin(), need.clips.end());
        // (A monster that chooses by what clips are for: on a DSi every one
        // that is for something; on a DS, for what it keeps of those, the
        // heaviest -- where none of its own clips is for that already.
        // People keep their own on a DS.)
        auto held = [&](const std::vector<std::string> &list, const std::string &label)
        {
            return std::find_if(list.begin(), list.end(), [&](const std::string &clip)
                                { return lowered(clip) == lowered(label); }) != list.end();
        };
        // (A sequence asked for by its place, "@n", where another has its
        // label: a roach's two are both "run" -- ModelCook.cpp.)
        auto nameOf = [&](const MdlSequence &seq)
        {
            int same = 0;
            for (const MdlSequence &other : mdl.sequences)
                same += lowered(other.label) == lowered(seq.label) ? 1 : 0;
            return same > 1 ? "@" + std::to_string(&seq - mdl.sequences.data()) : seq.label;
        };
        for (std::uint8_t activity : need.dsActivities)
        {
            const MdlSequence *heaviest = nullptr;
            bool has = false;
            for (const MdlSequence &seq : mdl.sequences)
            {
                if (seq.activity != activity)
                    continue;
                has = has || held(ds, nameOf(seq));
                if (heaviest == nullptr || seq.actWeight > heaviest->actWeight)
                    heaviest = &seq;
            }
            if (heaviest != nullptr && !has)
                ds.push_back(nameOf(*heaviest));
        }
        dsi = ds;
        dsi.insert(dsi.end(), need.dsiClips.begin(), need.dsiClips.end());
        for (const MdlSequence &seq : mdl.sequences)
        {
            if (need.activities && seq.activity != 0 && !held(dsi, nameOf(seq)))
                dsi.push_back(nameOf(seq));
        }
        // (A turn the DS has no frames for is still there for the game's
        // code -- SetTurnActivity, and the yaw speed a monster has while it
        // turns -- played with its idle's frames: "turn>idle", ModelCook.cpp.)
        if (!need.activities || need.dsActivities.empty())
            return;
        const MdlSequence *idle = nullptr;
        for (const MdlSequence &seq : mdl.sequences)
        {
            if (seq.activity == kActIdle && held(ds, nameOf(seq)) && (idle == nullptr || seq.actWeight > idle->actWeight))
                idle = &seq;
        }
        for (const std::uint8_t turn : {kActTurnLeft, kActTurnRight})
        {
            const MdlSequence *heaviest = nullptr;
            bool has = false;
            for (const MdlSequence &seq : mdl.sequences)
            {
                if (seq.activity != turn)
                    continue;
                has = has || held(ds, nameOf(seq));
                if (heaviest == nullptr || seq.actWeight > heaviest->actWeight)
                    heaviest = &seq;
            }
            if (heaviest != nullptr && !has && idle != nullptr)
                ds.push_back(nameOf(*heaviest) + ">" + nameOf(*idle));
        }
    }

    bool markOwn(const std::string &name, int &fallback, int &size)
    {
        // (Each as big as its picture is in the game's decals.wad, where a
        // texel is a unit: these are that file's sizes.)
        static const struct
        {
            const char *name;
            int fallback;
            int size;
        } kOwn[] = {
            {"{blood7", kDecalBlood, 32},        {"{blood8", kDecalBlood + 1, 16},   {"{bigblood1", kDecalBlood + 4, 96},
            {"{bigblood2", kDecalBlood + 4, 80}, {"{bloodhand1", kDecalBlood, 32},   {"{bloodhand2", kDecalBlood, 64},
            {"{bloodhand3", kDecalBlood, 64},    {"{bloodhand4", kDecalBlood, 16},   {"{bloodhand5", kDecalBlood, 32},
            {"{bloodhand6", kDecalBlood, 32},    {"{scorch3", kDecalScorch, 96},     {"{crack1", kDecalShot, 48},
            {"{crack2", kDecalShot, 96},         {"{crack3", kDecalShot, 64},        {"{crack4", kDecalShot, 64},
            {"{dent1", kDecalShot, 32},          {"{dent2", kDecalShot, 32},         {"{dent3", kDecalShot, 32},
            {"{dent4", kDecalShot, 32},          {"{dent5", kDecalShot, 32},         {"{dent6", kDecalShot, 32},
            {"{bigshot1", kDecalShot, 16},       {"{bigshot2", kDecalShot, 16},      {"{bigshot3", kDecalShot, 16},
            {"{bigshot4", kDecalShot, 16},       {"{bigshot5", kDecalShot, 16},      {"{ding1", kDecalShot, 64},
            {"{ding2", kDecalShot, 64},          {"{ding3", kDecalShot, 64},         {"{ding4", kDecalShot, 64},
            {"{ding5", kDecalShot, 64},          {"{ding6", kDecalShot, 64},         {"{ding7", kDecalShot, 64},
            {"{ding8", kDecalShot, 64},          {"{ding9", kDecalShot, 64},         {"{ding10", kDecalShot, 64},
            {"{ding11", kDecalShot, 64},
        };
        for (const auto &own : kOwn)
        {
            if (name == own.name)
            {
                fallback = own.fallback;
                size = own.size;
                return true;
            }
        }
        return false;
    }

    /// What a start of Decay's two is marked by, for isMultiplayerMap.
    static constexpr const char *kCoopStartKey = "_hlds_coop";

    bool isMultiplayerMap(const std::vector<Entity> &entities)
    {
        for (const Entity &entity : entities)
        {
            // (Or one of Decay's, where two start: decayEntities.)
            if (entity.className() == "info_player_deathmatch" || !entity.value(kCoopStartKey).empty())
                return true;
        }
        return false;
    }

    namespace
    {
        /// `key` made `value` in `entity` (its first, or a new one).
        void putKey(Entity &entity, std::string_view key, std::string value)
        {
            for (auto &pair : entity.pairs)
            {
                if (pair.first == key)
                {
                    pair.second = std::move(value);
                    return;
                }
            }
            entity.pairs.emplace_back(std::string(key), std::move(value));
        }

        /// The beams a mirrored laser may need at once, `limit` at most: one to
        /// each mirror of its longest way, and the last. The mirrors go on and
        /// off, so its way may go on from any whose box a beam comes through,
        /// as the console finds them (laserWalk); not told where the walls
        /// are, it counts no fewer than there can be. A way that comes round
        /// again needs all of `limit`, which also ends the search.
        long laserBeams(const std::vector<Entity> &entities, const Entity &laser, long limit)
        {
            struct Place
            {
                double at[3] = {0, 0, 0}, way[3] = {0, 0, 0};
                bool last = false;
            };
            auto placeOf = [](const Entity &entity)
            {
                Place place;
                double angles[3] = {0, 0, 0};
                entity.vec3("origin", place.at);
                entity.vec3("angles", angles);
                const double pitch = angles[0] * 3.14159265358979323846 / 180, yaw = angles[1] * 3.14159265358979323846 / 180;
                double reach = numberKey(entity, "searchdistance");
                reach = reach == 0 ? 1024 : std::clamp(reach, 1.0, 8192.0);
                place.way[0] = std::cos(pitch) * std::cos(yaw) * reach;
                place.way[1] = std::cos(pitch) * std::sin(yaw) * reach;
                place.way[2] = -std::sin(pitch) * reach;
                return place;
            };
            // The laser first, then the mirrors.
            std::vector<Place> places = {placeOf(laser)};
            for (const Entity &other : entities)
            {
                if (lowered(other.className()) != "env_lasermirror")
                    continue;
                places.push_back(placeOf(other));
                places.back().last = (std::lround(numberKey(other, "spawnflags")) & 1) != 0;
            }
            auto meets = [](const Place &from, const Place &mirror)
            {
                static constexpr double kMins[3] = {-24, -24, -8}, kMaxs[3] = {8, 24, 24};
                double enter = 0, leave = 1;
                for (int k = 0; k < 3; ++k)
                {
                    const double low = mirror.at[k] + kMins[k] - from.at[k], high = mirror.at[k] + kMaxs[k] - from.at[k];
                    // (Along the other axes: what is left of a right angle's cosine.)
                    if (std::abs(from.way[k]) < 1e-3)
                    {
                        if (low > 0 || high < 0)
                            return false;
                        continue;
                    }
                    const double t0 = low / from.way[k], t1 = high / from.way[k];
                    enter = std::max(enter, std::min(t0, t1));
                    leave = std::min(leave, std::max(t0, t1));
                }
                return enter <= leave;
            };
            std::vector<bool> here(places.size(), false);
            here[0] = true;
            long beams = 1;
            for (; beams < limit; ++beams)
            {
                std::vector<bool> next(places.size(), false);
                bool goesOn = false;
                for (std::size_t from = 0; from < places.size(); ++from)
                {
                    if (!here[from])
                        continue;
                    for (std::size_t to = 1; to < places.size(); ++to)
                    {
                        if (to == from || !meets(places[from], places[to]))
                            continue;
                        // (The beam to a last mirror is counted already.)
                        next[to] = !places[to].last;
                        goesOn |= !places[to].last;
                    }
                }
                if (!goesOn)
                    break;
                here = std::move(next);
            }
            return beams;
        }

        /// An env_warpball as the port has it (`before`: the map's entities;
        /// `balls`: those to be added to them).
        void warpEntity(Entity &entity, const std::vector<Entity> &before, std::vector<Entity> &balls)
        {
            const int spawnflags = static_cast<int>(numberKey(entity, "spawnflags"));
            // A monstermaker, whose children come out of a ball of
            // light: five seconds apart, where its "warp_target" is.
            const bool named = !entity.value("targetname").empty();
            const std::string at(entity.value("warp_target"));
            for (const Entity &other : before)
            {
                if (at.empty() || other.value("targetname") != at || other.value("origin").empty())
                    continue;
                putKey(entity, "origin", std::string(other.value("origin")));
                putKey(entity, "angles", std::string(other.value("angles", "0 0 0")));
                break;
            }
            putKey(entity, "classname", "monstermaker");
            putKey(entity, "m_imaxlivechildren", std::string(entity.value("maxlivechildren", "1")));
            putKey(entity, "delay", "5");
            if (spawnflags & 1)
                putKey(entity, "monstercount", "1");
            putKey(entity, "spawnflags", std::to_string((spawnflags & 4) | (named ? 0 : 1)));
            // (What it fires, the ball fires: it is fired by it.)
            Entity ball;
            const std::string name = "__warp" + std::to_string(balls.size());
            ball.pairs = {{"classname", "env_warpball"},
                          {"targetname", name},
                          {"origin", std::string(entity.value("origin", "0 0 0"))},
                          {"target", std::string(entity.value("target"))}};
            putKey(entity, "target", name);
            balls.push_back(std::move(ball));
        }

        /// A charger that is a model, and what goes with it.
        void chargerEntity(Entity &entity, std::vector<Entity> &balls)
        {
            const std::string cls = lowered(entity.className());
            // What is seen through of it, a model of its own; and the
            // suit one's arc, between its arm's prongs (kBeamCarried).
            const bool suit = cls == "item_recharge";
            const std::string own = "__unit" + std::to_string(balls.size());
            putKey(entity, "_unit", own);
            // (The suit one's pane is the mod's: the disc's arm has none.)
            if (!suit || activeEdition != kEditionPs2)
            {
                Entity glass;
                glass.pairs = {{"classname", "_unitglass"},
                               {"_of", own},
                               {"model", suit ? "models/hev_glass.mdl" : "models/health_charger_both.mdl"},
                               {"origin", std::string(entity.value("origin", "0 0 0"))},
                               {"angles", std::string(entity.value("angles", "0 0 0"))},
                               {"rendermode", "2"},
                               {"renderamt", "192"}};
                balls.push_back(std::move(glass));
            }
            if (suit)
            {
                if (entity.value("targetname").empty())
                    putKey(entity, "targetname", own);
                Entity arc;
                arc.pairs = {{"classname", "env_beam"},
                             {"_of", own},
                             {"targetname", own + "arc"},
                             {"_carrier", std::string(entity.value("targetname"))},
                             {"_ends", "1027"}, // (its third attachment, and its fourth)
                             {"origin", std::string(entity.value("origin", "0 0 0"))},
                             {"texture", "sprites/lgtning.spr"},
                             {"BoltWidth", "5"},
                             {"NoiseAmplitude", "10"},
                             {"TextureScroll", "35"},
                             {"rendercolor", "0 255 0"},
                             {"renderamt", "150"}};
                balls.push_back(std::move(arc));
            }
        }

        /// Of Half-Life's PlayStation 2 maps, what they have of Decay's.
        /// (The PC's maps have none of it.)
        void ps2Entities(std::vector<Entity> &entities)
        {
            const std::vector<Entity> before = entities;
            std::vector<Entity> balls;
            for (Entity &entity : entities)
            {
                const std::string cls = lowered(entity.className());
                if (cls == "env_warpball")
                    warpEntity(entity, before, balls);
                else if (cls == "item_healthcharger" || cls == "item_recharge")
                    chargerEntity(entity, balls);
                else if (cls == "monster_generic" && !entity.value("target_trigger").empty())
                {
                    // One that counts the shots it takes. (What has it start
                    // over is the count's name.)
                    const std::string own = "__hits" + std::to_string(balls.size());
                    Entity hits;
                    hits.pairs = {{"classname", "_hitcounter"},
                                  {"_of", own},
                                  {"target", std::string(entity.value("target_trigger"))},
                                  {"_missed", std::string(entity.value("no_target_trigger"))},
                                  {"count", std::string(entity.value("trigger_hits", "1"))}};
                    for (const Entity &other : before)
                        if (lowered(other.className()) == "trigger_resetgeneric" && other.value("target") == entity.value("targetname"))
                            putKey(hits, "targetname", std::string(other.value("targetname")));
                    putKey(entity, "_hits", own);
                    balls.push_back(std::move(hits));
                }
            }
            entities.erase(std::remove_if(entities.begin(), entities.end(),
                                          [](const Entity &entity) { return lowered(entity.className()) == "trigger_resetgeneric"; }),
                           entities.end());
            entities.insert(entities.end(), balls.begin(), balls.end());
        }

        /// Decay's maps as the disc has them, where the mod's say more: a
        /// sprite on a path by its own name, and in the last mission what the
        /// disc's leaves to its program, of the emitter and the flyer.
        void discEntities(std::vector<Entity> &entities)
        {
            auto named = [&](std::string_view name, const char *cls)
            {
                return !name.empty() && std::any_of(entities.begin(), entities.end(), [&](const Entity &other) {
                    return other.value("targetname") == name && lowered(other.className()) == cls;
                });
            };
            const bool flown = std::any_of(entities.begin(), entities.end(),
                                           [](const Entity &entity) { return lowered(entity.className()) == "monster_alienflyer"; });
            for (Entity &entity : entities)
            {
                const std::string cls = lowered(entity.className());
                if (cls == "monster_modeltrain" && lowered(entity.value("model")).find(".spr") != std::string::npos)
                    putKey(entity, "classname", "env_spritetrain");
                // (Where the emitter's beam comes from.)
                else if (cls == "item_focusemitter" && entity.value("lasertarget").empty() && named("lastarget_white", "info_target"))
                    putKey(entity, "lasertarget", "lastarget_white");
                // (The corners of its way: its beams are lit where they bring
                // others in, and where it stops to do something it strikes.)
                else if (flown && cls == "path_corner" && entity.value("spawnflags").empty() && !entity.value("message").empty())
                {
                    if (named(entity.value("message"), "env_warpball"))
                        putKey(entity, "spawnflags", "8");
                    else if (numberKey(entity, "speed") == 0)
                        putKey(entity, "spawnflags", "24");
                }
            }
        }

        /// Decay's entities by the names this port has for what they do, and
        /// without those that do nothing in the game either. What is left
        /// under a name of its own has a record of its own (HlDecay.hpp).
        void decayEntities(std::vector<Entity> &entities)
        {
            // (Left over from the maps' making, which the game's program has
            // no code for; and what is only seen while the other character
            // is picked, by a lens the port has not got, or never.)
            static const char *const kNothing[] = {
                "info_texlights", "monster_generic_bkup", "env_extremefunnel", "info_displacer_earthdeastination",
                "func_frame", "env_lensflare", "func_notepad", "env_rtcamera", "info_cheathelper",
                "info_player_deathmatch",
                // (Lights that are out a second after they are lit, and a
                // zombie's flags put back that no longer mean anything.)
                "env_dlight", "env_elight", "info_flaghelper"};
            auto nothing = [&](const Entity &entity)
            {
                const std::string cls = lowered(entity.className());
                return (cls.size() > 9 && cls.compare(cls.size() - 9, 9, "_obsolete") == 0) ||
                       std::any_of(std::begin(kNothing), std::end(kNothing), [&](const char *name) { return cls == name; });
            };
            entities.erase(std::remove_if(entities.begin(), entities.end(), nothing), entities.end());

            // A sprite's route, which its maps lay with a track train's
            // corners: a func_train's, as the port's sprite trains go by.
            for (const Entity &train : entities)
            {
                if (lowered(train.className()) != "env_spritetrain")
                    continue;
                std::string next(train.value("target"));
                for (int n = 0; n < 32 && !next.empty(); ++n)
                {
                    const auto corner = std::find_if(entities.begin(), entities.end(), [&](const Entity &other) {
                        return lowered(other.className()) == "path_track" && other.value("targetname") == next;
                    });
                    if (corner == entities.end())
                        break;
                    putKey(*corner, "classname", "path_corner");
                    next = std::string(corner->value("target"));
                }
            }

            // Where the two players start, the first player's place first (by
            // the map's "index", else in its order): the map's only starts.
            // Its others were for trying it alone.
            std::vector<Entity> starts;
            for (const int turn : {1, 0, 2})
            {
                for (const Entity &entity : entities)
                {
                    const int index = static_cast<int>(numberKey(entity, "index"));
                    if (lowered(entity.className()) == "info_player_coop" && (index == 1 || index == 2 ? index : 0) == turn)
                        starts.push_back(entity);
                }
            }
            if (!starts.empty())
            {
                entities.erase(std::remove_if(entities.begin(), entities.end(),
                                              [](const Entity &entity)
                                              {
                                                  const std::string cls = lowered(entity.className());
                                                  return cls == "info_player_start" || cls == "info_player_coop";
                                              }),
                               entities.end());
                for (Entity &start : starts)
                {
                    putKey(start, "classname", "info_player_start");
                    putKey(start, kCoopStartKey, "1");
                    entities.push_back(start);
                }
            }

            // Where the lobby's picture of it is taken from, if its two wait
            // for each other in a black room and are let out of it to
            // "levelstart1": the map's camera, or there, at the eye's height.
            const Entity *view = nullptr;
            for (const Entity &entity : entities)
            {
                if (entity.value("targetname") == "levelstart1")
                    view = view == nullptr ? &entity : view;
            }
            for (const Entity &entity : entities)
            {
                if (view != nullptr && view->className() != "trigger_camera" && entity.className() == "trigger_camera")
                    view = &entity;
            }
            if (double at[3]; view != nullptr && view->vec3("origin", at))
            {
                Entity shown = *view;
                if (view->className() != "trigger_camera")
                    putKey(shown, "origin", std::to_string(static_cast<int>(at[0])) + " " +
                                                std::to_string(static_cast<int>(at[1])) + " " +
                                                std::to_string(static_cast<int>(at[2]) + 64));
                putKey(shown, "classname", "info_intermission");
                putKey(shown, "targetname", "");
                entities.push_back(shown);
            }

            if (activeEdition == kEditionPs2)
                discEntities(entities);

            // (Its warps' places: another entity's, if they name one that
            // has a place.)
            const std::vector<Entity> before = entities;
            std::vector<Entity> balls;
            for (Entity &entity : entities)
            {
                const std::string cls = lowered(entity.className());
                const int spawnflags = static_cast<int>(numberKey(entity, "spawnflags"));
                if (cls == "trigger_new_hurt")
                {
                    // (A trigger_hurt that minds whether it is told on or
                    // off: the port's all do.)
                    putKey(entity, "classname", "trigger_hurt");
                }
                else if (cls == "trigger_clientspawn")
                {
                    // A player come into the game: as the map begins.
                    putKey(entity, "classname", "trigger_auto");
                    putKey(entity, "spawnflags", std::to_string(spawnflags & 1));
                }
                else if (cls == "env_model" || cls == "object_model")
                {
                    // Scenery, in nobody's way: held in its sequence.
                    putKey(entity, "classname", "item_generic");
                    putKey(entity, "sequencename", "");
                    const int sequence = static_cast<int>(numberKey(entity, "sequence"));
                    if (sequence > 0)
                        putKey(entity, "_pose", "@" + std::to_string(sequence));
                }
                else if (cls == "env_warpball")
                {
                    warpEntity(entity, before, balls);
                }
                else if (cls == "cycler_sprite" && lowered(entity.value("model")).find(".mdl") != std::string::npos)
                {
                    putKey(entity, "classname", "item_generic");
                }
                else if (cls == "monster_modeltrain")
                {
                    // A helicopter on a path: a model that is only seen, and
                    // what flies it from the first place of the path to the
                    // next, facing as they do. (The disc's path is of
                    // path_corners.)
                    Entity path;
                    path.pairs = {{"classname", "_modeltrain"},
                                  {"targetname", std::string(entity.value("targetname"))},
                                  {"speed", std::string(entity.value("speed", "100"))}};
                    std::string next(entity.value("target"));
                    for (const char *place : {"origin", "_to"})
                    {
                        for (const Entity &other : before)
                        {
                            const std::string its = lowered(other.className());
                            if (next.empty() || (its != "path_track" && its != "path_corner") || other.value("targetname") != next)
                                continue;
                            putKey(path, place, std::string(other.value("origin")));
                            putKey(path, place == std::string("origin") ? "_back" : "_out", std::string(other.value("message")));
                            putKey(entity, "angles", std::string(other.value("angles", "0 0 0")));
                            next = std::string(other.value("target"));
                            break;
                        }
                    }
                    putKey(entity, "classname", "item_generic");
                    putKey(entity, "sequencename", "idle");
                    if (!path.value("_to").empty())
                        balls.push_back(std::move(path));
                }
                else if (cls == "env_mirroredlaser" || cls == "item_slave_collar")
                {
                    // What shows itself with beams that it puts in place
                    // (kBeamPlaced): as many as it may need, by a name that
                    // nothing else has. And the collar's machine to be seen.
                    const bool laser = cls == "env_mirroredlaser";
                    long most = 2;
                    if (laser)
                    {
                        most = laserBeams(before, entity,
                                          std::clamp(std::lround(numberKey(entity, "maxstep", 12)), 1L,
                                                     static_cast<long>(hldata::decay::detail::kLaserSteps)));
                    }
                    const std::string name = "__beams" + std::to_string(balls.size());
                    putKey(entity, "_beams", name);
                    for (long n = 0; n < most; ++n)
                    {
                        Entity beam;
                        beam.pairs = {{"classname", "env_beam"},
                                      {"targetname", name},
                                      {"_placed", laser ? "2" : "1"},
                                      {"origin", std::string(entity.value("origin", "0 0 0"))},
                                      {"texture", laser ? "sprites/laserbeam.spr" : "sprites/lgtning.spr"},
                                      {"BoltWidth", laser ? "32" : "50"},
                                      {"NoiseAmplitude", laser ? "1" : "20"},
                                      {"TextureScroll", laser ? "35" : "0"},
                                      {"rendercolor", laser ? std::string(entity.value("rendercolor", "255 255 255")) : "180 255 96"},
                                      {"renderamt", laser ? std::string(entity.value("renderamt", "255")) : "255"}};
                        balls.push_back(std::move(beam));
                    }
                    if (!laser)
                    {
                        Entity machine;
                        machine.pairs = {{"classname", "item_generic"},
                                         {"model", "models/collar_test.mdl"},
                                         {"origin", std::string(entity.value("origin", "0 0 0"))},
                                         {"angles", std::string(entity.value("angles", "0 0 0"))},
                                         {"sequencename", "idle"}};
                        balls.push_back(std::move(machine));
                    }
                }
                else if (cls == "item_healthcharger" || cls == "item_recharge")
                {
                    chargerEntity(entity, balls);
                }
                else if (cls == "monster_alienflyer")
                {
                    // Its two beams, which hang under it (kBeamCarried).
                    const std::string name = "__beams" + std::to_string(balls.size());
                    putKey(entity, "_beams", name);
                    if (entity.value("targetname").empty())
                        putKey(entity, "targetname", "__flyer" + std::to_string(balls.size()));
                    for (const bool wide : {true, false})
                    {
                        Entity beam;
                        beam.pairs = {{"classname", "env_beam"},
                                      {"targetname", name},
                                      {"_carrier", std::string(entity.value("targetname"))},
                                      {"_ends", "513"}, // (its first attachment, and its second)
                                      {"origin", std::string(entity.value("origin", "0 0 0"))},
                                      {"texture", wide ? "sprites/xenobeam.spr" : "sprites/laserbeam.spr"},
                                      {"BoltWidth", wide ? "255" : "30"},
                                      {"NoiseAmplitude", wide ? "3" : "100"},
                                      {"TextureScroll", wide ? "40" : "35"},
                                      {"rendercolor", wide ? "254 244 233" : "255 255 255"},
                                      {"renderamt", wide ? "150" : "125"}};
                        balls.push_back(std::move(beam));
                    }
                }
                else if (cls == "item_focusemitter")
                {
                    // Open, it sets off what the map has for that, and all
                    // that is seen and heard of it: the beam to its lens, a
                    // hum, a flash. Broken, the beam goes, and what the map
                    // has for that comes.
                    if (entity.value("targetname").empty())
                        putKey(entity, "targetname", "__emitter");
                    putKey(entity, "body", "2");
                    putKey(entity, "_opened", "__emitter_opened");
                    putKey(entity, "_broken", "__emitter_broken");
                    std::string at(entity.value("origin", "0 0 0"));
                    for (const Entity &other : before)
                    {
                        if (other.value("targetname") == entity.value("lasertarget") && !other.value("origin").empty() &&
                            !entity.value("lasertarget").empty())
                        {
                            at = std::string(other.value("origin"));
                            break;
                        }
                    }
                    const std::string from(entity.value("origin", "0 0 0"));
                    Entity opened, broken, beam, hum, flash;
                    opened.pairs = {{"classname", "multi_manager"},
                                    {"targetname", "__emitter_opened"},
                                    {"origin", from},
                                    {"__emitter_beam", "0"},
                                    {"__emitter_seen", "0"}};
                    if (!entity.value("deploy_target").empty())
                        opened.pairs.emplace_back(std::string(entity.value("deploy_target")), "0");
                    broken.pairs = {{"classname", "trigger_relay"},
                                    {"targetname", "__emitter_broken"},
                                    {"origin", from},
                                    {"triggerstate", "2"},
                                    {"target", std::string(entity.value("death_target"))},
                                    {"killtarget", "__emitter_beam"}};
                    beam.pairs = {{"classname", "env_beam"},
                                  {"targetname", "__emitter_beam"},
                                  {"_carrier", std::string(entity.value("targetname"))},
                                  {"_ends", "768"}, // (from where it is, to its third attachment)
                                  {"origin", at},
                                  {"texture", "sprites/lgtning.spr"},
                                  {"BoltWidth", "50"},
                                  {"NoiseAmplitude", "3"},
                                  {"TextureScroll", "35"},
                                  {"rendercolor", "255 255 255"},
                                  {"renderamt", "255"}};
                    hum.pairs = {{"classname", "ambient_generic"}, {"targetname", "__emitter_seen"},
                                 {"origin", from},                 {"message", "debris/beamstart4.wav"},
                                 {"health", "5"},                  {"pitch", "150"},
                                 {"pitchstart", "150"},            {"spawnflags", "56"}};
                    flash.pairs = {{"classname", "env_fade"}, {"targetname", "__emitter_seen"},
                                   {"origin", from},          {"duration", "1"},
                                   {"holdtime", "0.1"},       {"renderamt", "150"},
                                   {"rendercolor", "255 255 255"}, {"spawnflags", "1"}};
                    for (Entity *made : {&opened, &broken, &beam, &hum, &flash})
                        balls.push_back(std::move(*made));
                }
                else if (cls == "env_lasermirror")
                {
                    // (Without one it keeps the "target" it may have.)
                    if (!entity.value("activated_target").empty())
                        putKey(entity, "target", std::string(entity.value("activated_target")));
                }
                else if (cls == "env_render" && entity.value("target").empty() && !entity.value("netname").empty())
                {
                    // One that names what it changes by "netname": the
                    // colour of the laser and the glows with it.
                    putKey(entity, "classname", "_lasercolour");
                }
                else if (cls == "env_sprite" && lowered(entity.value("netname")) == "markcolors")
                {
                    putKey(entity, "_marked", "1");
                }
                else if (cls == "effect_warpball")
                {
                    // The ball alone: what it fires, two seconds on.
                    putKey(entity, "classname", "env_warpball");
                    putKey(entity, "delay", "2");
                }
            }
            entities.insert(entities.end(), balls.begin(), balls.end());
        }
    } // namespace

    namespace
    {
        /// Whom of the two a trigger is for (kFor*): only one with flag 256
        /// says so, and with no "player_index" it waits for both in it
        /// (`both`; a teleport takes whoever comes).
        std::uint32_t decayFor(const Entity &entity, bool both)
        {
            if (!(static_cast<int>(numberKey(entity, "spawnflags")) & 256))
                return 0;
            const int index = static_cast<int>(numberKey(entity, "player_index"));
            return index == 1 ? kForFirst : index == 2 ? kForSecond : both ? kForBoth : 0;
        }
    } // namespace

    void standInEntities(std::vector<Entity> &entities)
    {
        if (activeGame == kGameDecay)
            decayEntities(entities);
        else if (activeEdition == kEditionPs2)
            ps2Entities(entities);
        // Opposing Force's guns on mounts are Half-Life's under other names
        // (the Unified SDK merges them so): renamed in every map.
        static const char *const kSameAs[][2] = {
            {"func_tank_of", "func_tank"},
            {"func_tanklaser_of", "func_tanklaser"},
            {"func_tankrocket_of", "func_tankrocket"},
            {"func_tankmortar_of", "func_tankmortar"},
            {"func_tankcontrols_of", "func_tankcontrols"},
        };
        for (Entity &entity : entities)
        {
            const std::string cls = lowered(entity.className());
            for (const auto &pair : kSameAs)
            {
                if (cls != pair[0])
                    continue;
                for (auto &keyValue : entity.pairs)
                {
                    if (keyValue.first == "classname")
                        keyValue.second = pair[1];
                }
                break;
            }
        }
    }

    void addStartDark(std::vector<Entity> &entities)
    {
        bool dark = false;
        for (const Entity &entity : entities)
            dark = dark || (entity.className() == "worldspawn" && numberKey(entity, "startdark") != 0);
        if (!dark)
            return;
        // A map that begins in the dark (worldspawn's "startdark": the
        // game's v_dark) is black as it starts, and the picture comes up
        // out of it -- held four and a half seconds, then a second and a
        // half (the client's fade with the game's title): a fade from black
        // that holds first, set off once as the map begins.
        Entity fade;
        fade.pairs = {{"classname", "env_fade"},  {"targetname", "__startdark"}, {"duration", "1.5"},
                      {"holdtime", "4.5"},       {"renderamt", "255"},          {"spawnflags", "1"},
                      {"_holdfirst", "1"}};
        Entity start;
        start.pairs = {{"classname", "trigger_auto"}, {"target", "__startdark"}, {"spawnflags", "1"}};
        entities.push_back(fade);
        entities.push_back(start);
    }

    void addHungerEnd(std::vector<Entity> &entities)
    {
        if (activeGame != kGameHunger)
            return;
        // They Hunger's credits end on its last card, THEND5, which the game
        // holds for ten minutes on a camera that the player is left to look
        // at: here the game is over ten seconds after it comes up, back to
        // the title (a trigger_endsection, set off by the trigger that
        // writes it).
        for (Entity &entity : entities)
        {
            const std::string cls = lowered(entity.className());
            if ((cls != "trigger_once" && cls != "trigger_multiple") || lowered(entity.value("message")) != "thend5" ||
                !entity.value("target").empty())
                continue;
            entity.pairs.emplace_back("target", "__hungerend");
            entity.pairs.emplace_back("delay", "10");
            Entity end;
            end.pairs = {{"classname", "trigger_endsection"}, {"targetname", "__hungerend"}, {"spawnflags", "1"}};
            entities.push_back(end);
            return;
        }
    }

    void addStartMusic(std::vector<Entity> &entities)
    {
        int track = 0;
        for (const Entity &entity : entities)
        {
            if (entity.className() == "worldspawn")
                track = static_cast<int>(numberKey(entity, "sounds"));
        }
        // The track a map begins with (worldspawn's "sounds": the game's CD
        // track, started as the map is: the tram ride's music under the
        // announcer, c0a0's). 0 and 1 start nothing: none, and the disc's
        // program -- c0a0b's 0 does not stop the ride's.
        if (track < 2 || track > 99)
            return;
        Entity music;
        music.pairs = {{"classname", "target_cdaudio"}, {"targetname", "__startmusic"},
                       {"health", std::to_string(track)}, {"_untouched", "1"}};
        Entity start;
        start.pairs = {{"classname", "trigger_auto"}, {"target", "__startmusic"}, {"spawnflags", "1"}};
        entities.push_back(music);
        entities.push_back(start);
    }

    void addCasingNeeds(bool playerArmed, std::vector<ModelNeed> &needs)
    {
        bool brass = playerArmed, saw = false;
        for (const ModelNeed &need : needs)
        {
            brass = brass || need.name == "hgrunt" || need.name == "hassassin";
            // (The M249's case and link: where the player may hold it --
            // and a SAW grunt is only where he may.)
            saw = saw || need.name == "v_saw";
        }
        if (!brass && !saw)
            return;
        for (const char *casing : {"shell", "shotgunshell", "saw_shell", "saw_link"})
        {
            const bool sawPiece = casing[0] == 's' && casing[1] == 'a';
            if (sawPiece ? !saw : !brass)
                continue;
            bool had = false;
            for (ModelNeed &need : needs)
            {
                if (need.name == casing)
                {
                    need.firstSequence = true;
                    had = true;
                }
            }
            if (had)
                continue;
            ModelNeed need;
            need.name = casing;
            need.file = std::string("models/") + casing + ".mdl";
            need.firstSequence = true;
            needs.push_back(need);
        }
    }

    void addGrenadeNeeds(bool playerGrenades, bool playerLauncher, std::vector<ModelNeed> &needs)
    {
        bool soldiers = false;
        for (const ModelNeed &need : needs)
            soldiers = soldiers || need.name == "hgrunt";
        auto want = [&](const char *name, std::vector<std::string> clips)
        {
            for (ModelNeed &need : needs)
            {
                if (need.name != name)
                    continue;
                // (A grenade to pick up is the same model: its clips are
                // added to.)
                for (const std::string &clip : clips)
                {
                    if (std::find(need.clips.begin(), need.clips.end(), clip) == need.clips.end())
                        need.clips.push_back(clip);
                }
                need.firstSequence = need.firstSequence || clips.empty();
                return;
            }
            ModelNeed need;
            need.name = name;
            need.file = std::string("models/") + name + ".mdl";
            need.clips = std::move(clips);
            need.firstSequence = need.clips.empty();
            needs.push_back(need);
        };
        // (They Hunger's player throws its TNT; its soldiers, the game's
        // grenades.)
        const bool tnt = activeGame == kGameHunger;
        if (playerGrenades && tnt)
            want("w_tnt", {"idle", "roll1", "toss"});
        if ((playerGrenades && !tnt) || soldiers)
            want("w_grenade", {"idle", "roll1", "toss"});
        if (playerLauncher || soldiers)
            want("grenade", {});
    }

    /// Decay's map whose players are alien slaves (worldspawn's "slavecoop").
    bool slaveCoop(const std::vector<Entity> &entities)
    {
        return hldata::activeGame == hldata::kGameDecay &&
               std::any_of(entities.begin(), entities.end(), [](const Entity &entity) {
                   return entity.className() == "worldspawn" && numberKey(entity, "slavecoop") != 0;
               });
    }

    std::set<std::string> weaponsOnMap(const std::vector<Entity> &entities)
    {
        struct Named
        {
            const char *cls;
            const char *model;
        };
        static constexpr Named kNamed[] = {
            {"weapon_crowbar", "v_crowbar"},     {"weapon_glock", "v_9mmhandgun"},
            {"weapon_9mmhandgun", "v_9mmhandgun"}, {"weapon_shotgun", "v_shotgun"},
            {"weapon_handgrenade", "v_grenade"}, {"weapon_9mmar", "v_9mmar"},
            {"weapon_mp5", "v_9mmar"},           {"weapon_357", "v_357"},
            {"weapon_python", "v_357"},          {"weapon_crossbow", "v_crossbow"},
            {"weapon_satchel", "v_satchel"},     {"weapon_satchel", "v_satchel_radio"},
            {"weapon_tripmine", "v_tripmine"},   {"weapon_snark", "v_squeak"},
            {"weapon_rpg", "v_rpg"},             {"weapon_gauss", "v_gauss"},
            {"weapon_egon", "v_egon"},           {"weapon_hornetgun", "v_hgun"},
            {"weapon_displacer", "v_displacer"}};
        std::set<std::string> models;
        if (slaveCoop(entities))
            return models;
        auto add = [&](const std::string &cls)
        {
            for (const Named &one : kNamed)
            {
                if (cls == one.cls)
                    models.insert(one.model);
            }
        };
        for (const Entity &entity : entities)
        {
            const std::string cls = lowered(entity.className());
            add(cls);
            if (const ItemClass *left = spawnObjectOf(entity))
                add(left->cls);
            if (cls == "game_player_equip" || cls == "weaponbox")
            {
                for (const auto &pair : entity.pairs)
                    add(lowered(pair.first));
            }
            // (One a maker makes, as one who stands there.)
            const std::string who = cls == "monstermaker" ? lowered(entity.value("monstertype")) : cls;
            if (who == "monster_barney" || who == "monster_barney_dead")
                add("weapon_9mmhandgun");
            else if (who == "monster_human_grunt" || who == "monster_grunt_repel" || who == "monster_hgrunt_dead")
            {
                // ("weapons": 8 a shotgun; else, or with none said, the MP5.)
                const bool shotgun = cls != "monstermaker" && (std::lround(numberKey(entity, "weapons")) & 8) != 0;
                add(shotgun ? "weapon_shotgun" : "weapon_9mmar");
            }
        }
        return models;
    }

    void addMultiplayerNeeds(const std::vector<Entity> &entities, std::vector<ModelNeed> &needs)
    {
        if (!isMultiplayerMap(entities))
            return;
        ModelNeed other;
        other.name = kPlayerModelName;
        // (The game's own player: Gordon's suit, or Opposing Force's Shephard.)
        // (Decay's: Gina and Colette, one model with a head each.)
        const std::string suit = slaveCoop(entities)                          ? "dm_slave"
                                 : hldata::activeGame == hldata::kGameDecay ? "ginacol"
                                                                            : hldata::characterFile(0);
        other.file = "models/player/" + suit + "/" + suit + ".mdl";
        other.clips = {"look_idle", "run",        "walk",          "crouch_idle",  "crawl",   "jump",
                       "die_simple", "die_backwards", "die_forwards", "headshot", "gutshot"};
        // (How they hold what they hold, and shoot it: HlWeaponBundle.hpp. A
        // DS has a pose for each way of holding, and the crowbar's swing;
        // its shots are seen by the arms thrown up a little.)
        for (int hold = 0; hold < hldata::kHoldCount; ++hold)
        {
            const std::string name = hldata::kHoldNames[hold];
            for (const char *how : {"ref_aim_", "ref_shoot_", "crouch_aim_", "crouch_shoot_"})
            {
                const std::string clip = how + name;
                const bool ds = hldata::holdOnDs(clip.c_str());
                (ds ? other.clips : other.dsiClips).push_back(clip);
            }
        }
        for (const char *water : {"long_jump", "swim", "treadwater"})
            other.dsiClips.push_back(water);
        needs.push_back(other);
        // ... and the box a player who dies leaves what they held in
        // (PackDeadPlayerItems' weaponbox: the game's own model).
        ModelNeed box;
        box.name = "w_weaponbox";
        box.file = "models/w_weaponbox.mdl";
        box.clips = {"idle"};
        needs.push_back(box);
    }

    int hungerZombieVoice(std::string_view message)
    {
        static constexpr std::string_view kVoices[] = {"zombiecop", "zfemale", "zombienew", "znurse"};
        static_assert(sizeof(kVoices) / sizeof(kVoices[0]) + 1 == kZombieVoices);
        const std::string name = lowered(message);
        for (int v = 0; v < kZombieVoices - 1; ++v)
        {
            if (name == kVoices[v])
                return v + 1;
        }
        return 0;
    }

    bool keepsSkin(ActorKind kind)
    {
        return kind == ActorKind::Scientist || kind == ActorKind::Guard || kind == ActorKind::Sitter ||
               kind == ActorKind::Pose;
    }

    std::uint32_t skinsCooked(const ModelNeed &need, hldata::GameId game)
    {
        (void)game;
        return !need.skinsChange && need.skins != 0 ? need.skins | 1u : ~0u;
    }

    namespace
    {
        /// Whether Luther's head (a scientist's third) takes his darker skin,
        /// the model's second, over the map's `skin`: in They Hunger only
        /// over the first (its other skins, a priest's or a patient's, are
        /// kept as the map has them).
        bool lutherDarker(std::uint32_t skin) { return activeGame != kGameHunger || skin == 0; }

        /// The skins an actor of `info` (by `entity`, its own or its
        /// maker) may start in, a bit each: the map's, as the actor's is
        /// cooked -- Luther's darker one (where the head is his, or any),
        /// They Hunger's guard's by whether he is a zombie (either of the
        /// zombies' faces: which, the actor's place decides).
        std::uint32_t startSkins(const Entity &entity, const ActorInfo &info)
        {
            const std::uint32_t skin =
                info.item != ItemKind::None
                    ? 0u
                    : static_cast<std::uint32_t>(std::clamp(static_cast<int>(numberKey(entity, "skin")), 0,
                                                            actorSkinsOf(activeGame) - 1));
            std::uint32_t skins = 1u << skin;
            const int body = static_cast<int>(numberKey(entity, "body"));
            if ((info.kind == ActorKind::Scientist || info.kind == ActorKind::Sitter || info.kind == ActorKind::Pose) &&
                info.file != "models/civ.mdl" && (body < 0 || body % 4 == 2) && lutherDarker(skin))
                skins |= 1u << (skin | 1u);
            if (activeGame == kGameHunger && info.kind == ActorKind::Guard)
            {
                const bool cop = (static_cast<int>(numberKey(entity, "spawnflags")) & 64) != 0;
                skins = (1u << hungerGuardSkin(skin, cop, 0)) | (1u << hungerGuardSkin(skin, cop, 1));
            }
            return skins;
        }

        // ---- an actor's "body", as the cook gives it: the same rules for
        // the actors it makes and for predictedBody.

        /// The map's "body". -1 on a scientist is "any head": one is
        /// picked, the same one every time the map is cooked (of five, on
        /// They Hunger's civilian).
        int rolledBody(const Entity &entity, std::size_t e, const ActorInfo &info)
        {
            int body = static_cast<int>(numberKey(entity, "body"));
            if (body < 0)
                body = static_cast<int>(e % (info.file == "models/civ.mdl" ? 5 : 4));
            return std::clamp(body, 0, 255);
        }

        /// A soldier's head and gun, by what he carries (the model's second
        /// and third body groups: four heads, three guns).
        int gruntBody(const Entity &entity, const ActorInfo &info)
        {
            const bool made = info.spare != 0;
            int weapons = made ? 0 : static_cast<int>(numberKey(entity, "weapons"));
            weapons = weapons == 0 ? 3 : (weapons & 15);
            const bool shotgun = (weapons & 8) != 0, launcher = (weapons & 4) != 0;
            return (shotgun ? 2 : (launcher ? 3 : 0)) + (shotgun ? 4 : 0);
        }

        /// Otis: his head (the map's "head", the first if it has none; -1
        /// any: one picked, the same every cook) 3 a step, his gun
        /// ("bodystate": 0 holstered, 1 drawn, 2 a donut; none or -1
        /// holstered, as his Spawn has it) 1.
        int otisBody(const Entity &entity, std::size_t e)
        {
            int head = static_cast<int>(numberKey(entity, "head", 0));
            const int gun = std::clamp(static_cast<int>(numberKey(entity, "bodystate", 0)), 0, 2);
            head = head < 0 ? static_cast<int>(e % 2) : std::clamp(head, 0, 1);
            return head * 3 + gun;
        }

        /// hgrunt_opfor.mdl's gun (32 a step: MP5, shotgun, SAW, none) and
        /// torso (8 a step: plain, SAW, none, shotgun) for a soldier of the
        /// player's side, alive or dead, by the map's "weapons": the first of
        /// MP5 1, shotgun 8 and SAW 16 (grenades 2 and a launcher 4 are not
        /// drawn); with none, the plain torso and no gun.
        int allyGunBody(int weapons)
        {
            const int gun = (weapons & 1) ? 0 : (weapons & 8) ? 1 : (weapons & 16) ? 2 : 3;
            static constexpr int kTorsoOf[4] = {0, 3, 1, 0};
            return kTorsoOf[gun] * 8 + gun * 32;
        }

        /// A soldier of the player's side: hgrunt_opfor.mdl's head (1 a
        /// step), from the map's "head" (-1: by his gun, as Spawn picks), and
        /// his torso and gun (allyGunBody).
        int gruntAllyBody(const Entity &entity, std::size_t e)
        {
            const int spawnflags = static_cast<int>(numberKey(entity, "spawnflags"));
            const int gunBody = allyGunBody(static_cast<int>(numberKey(entity, "weapons")));
            const int gun = gunBody / 32;
            int head = static_cast<int>(numberKey(entity, "head", 0));
            if (head < 0)
                head = (spawnflags & 32) ? 1 : gun == 1 ? 2 : gun == 2 ? 3 + static_cast<int>(e % 2) : gun == 3 ? 5 : 0;
            head = std::clamp(head, 0, 7);
            return head + gunBody;
        }

        /// A Black Ops: massn.mdl's head (the map's "head": 0 white, 1
        /// black, 2 goggles; -1 any) and gun (3 a step: MP5, sniper rifle,
        /// none) by "weapons" (a grunt's bits, 8 the sniper rifle; none set:
        /// an MP5 and grenades).
        int massnBody(const Entity &entity, std::size_t e)
        {
            int weapons = static_cast<int>(numberKey(entity, "weapons"));
            weapons = weapons == 0 ? 3 : weapons;
            int head = static_cast<int>(numberKey(entity, "head", 0));
            head = head < 0 ? static_cast<int>(e % 3) : std::clamp(head, 0, 2);
            const int gun = (weapons & 1) ? 0 : (weapons & 8) ? 1 : 2;
            return head + gun * 3;
        }

        /// A torch ally: what is in his hands -- his Desert Eagle (0), his
        /// torch (1) -- by the map's "weapons" (Desert Eagle 1, torch 2;
        /// none set is the Desert Eagle), the torch's if both.
        int torchBody(const Entity &entity)
        {
            int weapons = static_cast<int>(numberKey(entity, "weapons"));
            weapons = weapons == 0 ? 1 : weapons;
            return (weapons & 2) ? 1 : 0;
        }

        /// A pit drone: the spikes on its head (1 all six, one more for each
        /// fewer, 0 none), as many as the map's "initammo".
        int droneBody(const Entity &entity)
        {
            const int spikes = std::clamp(static_cast<int>(numberKey(entity, "initammo")), 0, 6);
            return spikes == 0 ? 0 : 7 - spikes;
        }

        /// Their medic: hgrunt_medic.mdl's head (1 a step: the map's "head",
        /// -1 either) and what is in his hand (2 a step: his Desert Eagle,
        /// Glock, needle, nothing) -- the map's "weapons" (Desert Eagle 1,
        /// Glock 2, needle 4; none set, a Glock; the Glock over the Desert
        /// Eagle).
        int medicBody(const Entity &entity, std::size_t e)
        {
            int weapons = static_cast<int>(numberKey(entity, "weapons"));
            weapons = weapons == 0 ? 2 : weapons;
            const int hand = (weapons & 2) ? 1 : (weapons & 1) ? 0 : (weapons & 4) ? 2 : 3;
            int head = static_cast<int>(numberKey(entity, "head", 0));
            head = head < 0 ? static_cast<int>(e % 2) : std::clamp(head, 0, 1);
            return head + hand * 2;
        }

        /// The dead the game poses: their "body" made the model's, by class;
        /// -1 for any other.
        int deadBody(const std::string &actorClass, const Entity &entity, int body)
        {
            if (actorClass == "monster_hgrunt_dead")
            {
                // The game's four: a soldier or his officer, with a gun or
                // without.
                const int which = std::clamp(body, 0, 3);
                return ((which & 1) ? 1 : 0) + (which >= 2 ? 8 : 0);
            }
            if (actorClass == "monster_hevsuit_dead")
                return 0; // (the suit's model has the one body)
            if (actorClass == "monster_massassin_dead")
            {
                // The game's four, as a dead grunt's: with a gun, white or
                // in goggles; without, black or in goggles (heads 1 a step,
                // guns 3: the MP5 0, none 2).
                static constexpr int kBodies[4] = {0, 2, 1 + 2 * 3, 2 + 2 * 3};
                return kBodies[std::clamp(body, 0, 3)];
            }
            if (actorClass == "monster_human_grunt_ally_dead")
            {
                // Its head (the map's "head", 0..7, 1 a step), its torso and
                // gun by its "weapons" (allyGunBody: of0a0's has a SAW).
                const int head = std::clamp(static_cast<int>(numberKey(entity, "head")), 0, 7);
                return head + allyGunBody(static_cast<int>(numberKey(entity, "weapons")));
            }
            if (actorClass == "monster_cleansuit_scientist_dead")
                return body % 4; // (its head by "body", as a scientist's)
            return -1;
        }
    } // namespace

    int predictedBody(const Entity &entity, std::size_t e)
    {
        const ActorInfo info = actorOf(entity);
        if (!info.is)
            return 0;
        if (info.item == ItemKind::Tripmine)
            return 3;
        const int body = rolledBody(entity, e, info);
        if (info.kind == ActorKind::SporePlant)
            return 1;
        // (In the order the actors' cook takes them.)
        if (info.kind == ActorKind::Grunt)
            return gruntBody(entity, info);
        if (info.kind == ActorKind::BigMomma || info.kind == ActorKind::Apache || info.kind == ActorKind::Osprey)
            return body;
        if (actorThinks(static_cast<std::uint8_t>(info.kind)) && info.spare == 0)
        {
            switch (info.kind)
            {
            case ActorKind::Otis: return otisBody(entity, e);
            case ActorKind::GruntAlly: return gruntAllyBody(entity, e);
            case ActorKind::MaleAssassin: return massnBody(entity, e);
            case ActorKind::TorchAlly: return torchBody(entity);
            case ActorKind::ShockTrooper: return 0;
            case ActorKind::PitDrone: return droneBody(entity);
            case ActorKind::MedicAlly: return medicBody(entity, e);
            case ActorKind::DrillSergeant: return 0;
            default: return body;
            }
        }
        const int dead = deadBody(lowered(entity.className()), entity, body);
        return dead >= 0 ? dead : body;
    }

    std::vector<ModelNeed> collectModelNeeds(const std::vector<Entity> &entities)
    {
        std::vector<ModelNeed> needs;
        auto needOf = [&](const std::string &file) -> ModelNeed &
        {
            for (ModelNeed &need : needs)
            {
                if (need.file == file)
                    return need;
            }
            needs.emplace_back();
            needs.back().file = file;
            needs.back().name = modelNameOf(file);
            return needs.back();
        };
        auto add = [](ModelNeed &need, const std::string &clip)
        {
            if (!clip.empty() && std::find(need.clips.begin(), need.clips.end(), clip) == need.clips.end())
                need.clips.push_back(clip);
        };
        for (std::size_t e = 0; e < entities.size(); ++e)
        {
            const Entity &entity = entities[e];
            const ActorInfo info = actorOf(entity);
            if (!info.is)
                continue;
            ModelNeed &need = needOf(info.file);
            const int body = predictedBody(entity, e);
            if (std::find(need.bodies.begin(), need.bodies.end(), body) == need.bodies.end())
                need.bodies.push_back(body);
            need.leader = need.leader || info.kind == ActorKind::Grunt;
            need.bodiesChange = need.bodiesChange || info.kind == ActorKind::PitDrone;
            need.firstSequence = need.firstSequence || info.firstSequence;
            need.activities = need.activities || info.activities;
            if (keepsSkin(info.kind) && !info.skinsChange)
                need.skins |= startSkins(entity, info);
            else
                need.skinsChange = true;
            addActivities(need, info.dsActivities);
            for (const std::string &clip : info.clips)
                add(need, clip);
        }
        // What comes apart, and what is thrown out: the pieces an alien
        // and a person come apart into, where the map has either that can
        // be killed; and the model each shooter names.
        bool aliens = false, people = false;
        for (const Entity &entity : entities)
        {
            const ActorInfo info = actorOf(entity);
            if (info.is && (info.kind == ActorKind::Grunt || info.kind == ActorKind::Scientist ||
                            info.kind == ActorKind::Guard || info.kind == ActorKind::Sitter ||
                            info.kind == ActorKind::Assassin || info.kind == ActorKind::Otis ||
                            info.kind == ActorKind::DrillSergeant || info.kind == ActorKind::Recruit ||
                            info.kind == ActorKind::GruntAlly || info.kind == ActorKind::MedicAlly ||
                            info.kind == ActorKind::TorchAlly || info.kind == ActorKind::MaleAssassin))
                people = true;
            else if (info.is && (info.kind == ActorKind::Headcrab || info.kind == ActorKind::BabyCrab ||
                                 info.kind == ActorKind::Zombie ||
                                 info.kind == ActorKind::Barnacle || info.kind == ActorKind::Slave ||
                                 info.kind == ActorKind::Bullsquid || info.kind == ActorKind::Houndeye ||
                                 info.kind == ActorKind::ZombieBull ||
                                 info.kind == ActorKind::AlienGrunt || info.kind == ActorKind::Controller ||
                                 info.kind == ActorKind::Gargantua || info.kind == ActorKind::Ichthyosaur ||
                                 isOpForIn(static_cast<std::uint8_t>(info.kind), kOpForAliens)))
                aliens = true;
            const std::string cls(entity.className());
            const std::string thrown = cls == "gibshooter"           ? "models/hgibs.mdl"
                                       : cls == "pitworm_gibshooter" ? "models/pit_worm_gibs.mdl"
                                                                     : (cls == "env_shooter" ? shootModel(entity) : "");
            if (thrown.size() > 4 && thrown.substr(thrown.size() - 4) == ".mdl")
                needOf(thrown).firstSequence = true;
        }
        // What a soldier drops when he dies (his gun; a launcher's grenades).
        // (A Black Ops' too: his MP5, or else his sniper rifle.)
        for (const Entity &entity : entities)
        {
            if (unroped(lowered(entity.className())) != "monster_male_assassin")
                continue;
            int weapons = static_cast<int>(numberKey(entity, "weapons"));
            weapons = weapons == 0 ? 3 : weapons;
            if (weapons & 1)
                add(needOf("models/w_9mmar.mdl"), "idle");
            else if (weapons & 8)
                add(needOf("models/w_m40a1.mdl"), "idle");
            if (weapons & 4)
                add(needOf("models/w_argrenade.mdl"), "idle");
        }
        for (const Entity &entity : entities)
        {
            if (unroped(lowered(entity.className())) != "monster_human_grunt")
                continue;
            const int weapons = static_cast<int>(numberKey(entity, "weapons"));
            add(needOf((weapons & 8) ? "models/w_shotgun.mdl" : "models/w_9mmar.mdl"), "idle");
            if (weapons & 4)
                add(needOf("models/w_argrenade.mdl"), "idle");
        }
        // (... and one of the player's side: his MP5, shotgun or SAW, and a
        // launcher's grenades.)
        for (const Entity &entity : entities)
        {
            if (unroped(lowered(entity.className())) != "monster_human_grunt_ally")
                continue;
            const int weapons = static_cast<int>(numberKey(entity, "weapons"));
            if (weapons & 1)
                add(needOf("models/w_9mmar.mdl"), "idle");
            else if (weapons & 8)
                add(needOf("models/w_shotgun.mdl"), "idle");
            else if (weapons & 16)
                add(needOf("models/w_saw.mdl"), "idle");
            if (weapons & 4)
                add(needOf("models/w_argrenade.mdl"), "idle");
        }
        // ... and what a rocket tank fires: the RPG's rocket.
        for (const Entity &entity : entities)
        {
            const std::string fires = lowered(entity.className());
            if (fires == "func_tankrocket" || fires == "monster_apache" || fires == "monster_blkop_apache")
                needOf("models/rpgrocket.mdl").firstSequence = true;
            // (... and a mortar's shell.)
            if (fires == "op4mortar")
                needOf("models/mortarshell.mdl").firstSequence = true;
            // (... and a nuclear bomb's timer and button.)
            if (fires == "item_nuclearbomb")
            {
                needOf("models/nuke_timer.mdl").firstSequence = true;
                needOf("models/nuke_button.mdl").firstSequence = true;
            }
        }
        // ... and what big momma plays at the nodes of her path, and the young
        // she lays.
        bool momma = false;
        for (const Entity &entity : entities)
            momma = momma || lowered(entity.className()) == "monster_bigmomma";
        for (const Entity &entity : entities)
        {
            if (!momma || lowered(entity.className()) != "info_bigmomma")
                continue;
            ModelNeed &need = needOf("models/big_mom.mdl");
            add(need, lowered(entity.value("presequence")));
            add(need, lowered(entity.value("reachsequence")));
        }
        // ... and the friends a nihilanth calls up: as a map that has them
        // would have them.
        bool nihilanth = false;
        for (const Entity &entity : entities)
            nihilanth = nihilanth || lowered(entity.className()) == "monster_nihilanth";
        if (nihilanth)
        {
            for (const char *cls : {"monster_alien_slave", "monster_alien_controller"})
            {
                Entity one;
                one.pairs.emplace_back("classname", cls);
                const ActorInfo info = actorOf(one);
                ModelNeed &need = needOf(info.file);
                need.activities = need.activities || info.activities;
                addActivities(need, info.dsActivities);
                for (const std::string &clip : info.clips)
                    add(need, clip);
            }
        }
        // ... and the shock troopers a gene worm lets through its portals.
        bool geneWorm = false;
        for (const Entity &entity : entities)
            geneWorm = geneWorm || lowered(entity.className()) == "monster_geneworm";
        if (geneWorm)
        {
            Entity one;
            one.pairs.emplace_back("classname", "monster_shocktrooper");
            const ActorInfo info = actorOf(one);
            ModelNeed &need = needOf(info.file);
            need.activities = need.activities || info.activities;
            for (const std::string &clip : info.clips)
                add(need, clip);
        }
        if (momma)
        {
            ModelNeed &crab = needOf("models/baby_headcrab.mdl");
            // (By name: the headcrab's list of them, which hers is.)
            for (const char *clip : {"idle1", "run", "walk", "jump", "flinch", "dieback"})
                add(crab, clip);
        }
        // ... and how soldiers come down from an osprey: on a rope.
        for (const Entity &entity : entities)
        {
            if (lowered(entity.className()) != "monster_osprey")
                continue;
            ModelNeed &grunt = needOf("models/hgrunt.mdl");
            add(grunt, "repel_repel");
            add(grunt, "repel_shoot");
            add(grunt, "repel_land");
        }
        // ... and what a guard drops: his pistol.
        for (const Entity &entity : entities)
        {
            const std::string cls = unroped(lowered(entity.className()));
            const int weapons = static_cast<int>(numberKey(entity, "weapons"));
            const bool medic = cls == "monster_human_medic_ally";
            if (cls == "monster_barney" || (medic && (weapons == 0 || (weapons & 2))))
                add(needOf("models/w_9mmhandgun.mdl"), "idle");
            else if ((medic && (weapons & 1)) ||
                     (cls == "monster_otis" && static_cast<int>(numberKey(entity, "bodystate", -1)) != 2) ||
                     (cls == "monster_human_torch_ally" && (weapons == 0 || (weapons & 1))))
                add(needOf("models/w_desert_eagle.mdl"), "idle");
        }
        // ... and the roaches the shock troopers drop (kept asleep: below).
        for (const Entity &entity : entities)
        {
            const ActorInfo dropper = actorOf(entity);
            if ((dropper.kind != ActorKind::ShockTrooper && dropper.kind != ActorKind::GeneWorm) || !dropper.is)
                continue;
            Entity roach;
            roach.pairs.emplace_back("classname", "monster_shockroach");
            const ActorInfo info = actorOf(roach);
            ModelNeed &need = needOf(info.file);
            for (const std::string &clip : info.clips)
                add(need, clip);
            need.activities = need.activities || info.activities;
            break;
        }
        // ... and the cans a soda machine gives (env_beverage's
        // item_sodacan: models/can.mdl, a skin for each drink).
        for (const Entity &entity : entities)
        {
            if (lowered(entity.className()) == "env_beverage")
                add(needOf("models/can.mdl"), "idle");
        }
        // ... and what breaks open to give something.
        for (const Entity &entity : entities)
        {
            if (const ItemClass *item = spawnObjectOf(entity))
                add(needOf(item->file), item->kind == ItemKind::Tripmine ? "ground" : "idle");
        }
        // ... and an Opposing Force rope's models, how long each is read
        // from it (ModelNeed::reach).
        for (const Entity &entity : entities)
        {
            for (const std::string &file : ropeModelFiles(entity))
            {
                ModelNeed &need = needOf(file);
                need.firstSequence = true;
                need.reach = true;
            }
        }
        // ... and the pieces of what breaks: its own model of them, or its
        // material's.
        for (const Entity &entity : entities)
        {
            const std::vector<std::string> files = breakGibFiles(entity);
            if (!files.empty())
                needOf(files[0]).firstSequence = true;
        }
        if (aliens)
            needOf("models/agibs.mdl").firstSequence = true;
        // (What a voltigore bursts into: its own.)
        for (const Entity &entity : entities)
        {
            const ActorInfo info = actorOf(entity);
            if (info.is && info.kind == ActorKind::Voltigore)
            {
                needOf("models/vgibs.mdl").firstSequence = true;
                break;
            }
        }
        // (What an alien grunt's gun sends, and a monstermaker's snark --
        // the player's to look at: HlAliens.hpp.)
        for (const Entity &entity : entities)
        {
            const ActorInfo info = actorOf(entity);
            // (None for They Hunger's with the map's flag 256, which fire
            // none.)
            if (info.is && info.kind == ActorKind::AlienGrunt &&
                !(activeGame == kGameHunger && (static_cast<int>(numberKey(entity, "spawnflags")) & 256)))
                needOf("models/hornet.mdl").firstSequence = true;
            if (info.is && info.kind == ActorKind::Snark)
                add(needOf("models/w_squeak.mdl"), "run");
        }
        // (A person's pieces: every map has the player, who may be blown
        // apart.)
        (void)people;
        needOf("models/hgibs.mdl").firstSequence = true;
        // What the scripts have their actors do: an actor by name, or every
        // actor of a class. (One a monstermaker makes is called by the
        // maker's netname, as it is named when it is made: the gargantua of
        // Uplink's end is the "garg" that spawn_garg makes, and acts out
        // what its scripts name.)
        for (const Entity &script : entities)
        {
            if (!isScript(std::string(script.className())))
                continue;
            const std::string who = lowered(script.value("m_iszEntity"));
            const std::string play = lowered(script.value("m_iszPlay"));
            const std::string idle = lowered(script.value("m_iszIdle"));
            const int moveTo = static_cast<int>(numberKey(script, "m_fMoveTo"));
            for (const Entity &entity : entities)
            {
                const ActorInfo info = actorOf(entity);
                if (!info.is)
                    continue;
                const std::string named = lowered(entity.value(info.spare != 0 ? "netname" : "targetname"));
                if (named != who && std::string(entity.className()) != who)
                    continue;
                ModelNeed &need = needOf(info.file);
                add(need, play);
                add(need, idle);
                // Anything may be told to walk or run somewhere.
                if (moveTo == 1 || moveTo == 2)
                {
                    add(need, "walk");
                    add(need, "run");
                }
            }
        }
        return needs;
    }

    bool wayBackFrom(const std::vector<Entity> &neighbour, const std::string &map, const std::string &landmark)
    {
        for (const Entity &entity : neighbour)
        {
            if (entity.className() != "trigger_changelevel" || (!map.empty() && lowered(entity.value("map")) != lowered(map)) ||
                lowered(entity.value("landmark")) != lowered(landmark))
                continue;
            // (Spawnflag 2: fired only by something else.)
            const bool useOnly = (static_cast<int>(numberKey(entity, "spawnflags")) & 2) != 0;
            if (!useOnly || !entity.value("targetname").empty())
                return true;
        }
        return false;
    }

    std::vector<std::string> modelsNearHeld(const std::vector<Entity> &entities, const std::vector<HeldPlace> &held)
    {
        std::vector<std::string> files;
        if (held.empty())
            return files;
        auto near = [&](const double *at)
        {
            for (const HeldPlace &place : held)
            {
                const double d[3] = {at[0] - place.eye[0], at[1] - place.eye[1], at[2] - place.eye[2]};
                if (d[0] * d[0] + d[1] * d[1] + d[2] * d[2] <= kHeldSkinReach * kHeldSkinReach)
                    return true;
            }
            return false;
        };
        for (const Entity &entity : entities)
        {
            const ActorInfo info = actorOf(entity);
            if (!info.is || std::find(files.begin(), files.end(), info.file) != files.end())
                continue;
            double at[3];
            bool close = entity.vec3("origin", at) && near(at);
            // (... or a script of theirs puts them there.)
            const std::string name = lowered(entity.value("targetname"));
            for (const Entity &script : entities)
            {
                if (close || name.empty() || !isScript(std::string(script.className())) ||
                    lowered(script.value("m_iszEntity")) != name)
                    continue;
                close = script.vec3("origin", at) && near(at);
            }
            if (close)
                files.push_back(info.file);
        }
        return files;
    }

    void addVisitorNeeds(const std::vector<Entity> &entities, const std::vector<Entity> &neighbour,
                         const std::string &landmark, std::vector<ModelNeed> &needs, std::uint8_t *families,
                         const BspFile *bsp, std::vector<VisitorOnly> *extra)
    {
        double mark[3] = {0, 0, 0};
        bool found = false;
        for (const Entity &entity : neighbour)
        {
            if (entity.className() == "info_landmark" &&
                lowered(entity.value("targetname")) == lowered(landmark))
                found = entity.vec3("origin", mark) || true;
        }
        if (!found)
            return;
        // What the landmark sees (bit n - 1 for leaf n), and its transition
        // volumes, as the console tests them.
        std::vector<std::uint8_t> sees;
        if (bsp != nullptr && !bsp->models.empty() && !bsp->nodes.empty())
            sees = bsp->decompressVis(bsp->leafAt(mark));
        std::vector<std::array<double, 6>> volumes;
        for (const Entity &entity : neighbour)
        {
            const std::string model(entity.value("model"));
            if (bsp == nullptr || entity.className() != "trigger_transition" ||
                lowered(entity.value("targetname")) != lowered(landmark) || model.size() < 2 || model[0] != '*')
                continue;
            const int m = std::atoi(model.c_str() + 1);
            if (m <= 0 || m >= static_cast<int>(bsp->models.size()))
                continue;
            const BspModel &box = bsp->models[static_cast<std::size_t>(m)];
            volumes.push_back({box.mins[0], box.mins[1], box.mins[2], box.maxs[0], box.maxs[1], box.maxs[2]});
        }
        auto seen = [&](const double *origin)
        {
            const double chest[3] = {origin[0], origin[1], origin[2] + 36};
            const int leaf = sees.empty() ? 0 : bsp->leafAt(chest);
            return sees.empty() || leaf <= 0 || (sees[static_cast<std::size_t>(leaf - 1) >> 3] & (1u << ((leaf - 1) & 7)));
        };
        auto inVolume = [&](const double *origin)
        {
            for (const std::array<double, 6> &v : volumes)
            {
                if (origin[0] + 16 >= v[0] && origin[0] - 16 <= v[3] && origin[1] + 16 >= v[1] &&
                    origin[1] - 16 <= v[4] && origin[2] + 72 >= v[2] && origin[2] <= v[5])
                    return true;
            }
            return volumes.empty();
        };
        for (std::size_t index = 0; index < neighbour.size(); ++index)
        {
            const Entity &entity = neighbour[index];
            const ActorInfo info = actorOf(entity);
            const std::string name = lowered(entity.value("targetname"));
            double origin[3] = {0, 0, 0};
            entity.vec3("origin", origin);
            // The same test the console makes when the player crosses
            // (kVisitorRange, what the landmark sees, its volume) -- but one
            // of the people may be following the player, from anywhere in
            // that map, named or not.
            const bool follower = info.kind == ActorKind::Scientist || info.kind == ActorKind::Guard ||
                                  info.kind == ActorKind::Otis || info.kind == ActorKind::GruntAlly ||
                                  info.kind == ActorKind::MedicAlly || info.kind == ActorKind::TorchAlly ||
                                  info.kind == ActorKind::DrillSergeant || info.kind == ActorKind::Recruit;
            const bool thinks = hldata::actorThinks(static_cast<std::uint8_t>(info.kind));
            const bool near = std::fabs(origin[0] - mark[0]) <= 2048 && std::fabs(origin[1] - mark[1]) <= 2048 &&
                              std::fabs(origin[2] - mark[2]) <= 2048 && seen(origin) && inVolume(origin);
            if (!info.is || (!follower && !(near && (thinks || !name.empty()))))
                continue;
            // (One that cannot move from where it is: only into a map that
            // has its model already.)
            const bool fixed = !walks(info.kind) || info.kind == ActorKind::Leech;
            if (thinks && fixed &&
                std::none_of(needs.begin(), needs.end(), [&](const ModelNeed &have) { return have.file == info.file; }))
                continue;
            // One who would have come before eight could -- one of the
            // people, or one with a name: its model and its family's code
            // are the map's as they were. One who comes only now (a monster
            // with no name), by a model the map has not, is noted in `extra`
            // instead: a DS has it only where there is room.
            const hldata::GameFamily family = hldata::familyOfKind(static_cast<std::uint8_t>(info.kind));
            const bool before = follower || !name.empty() || extra == nullptr;
            const bool had =
                std::any_of(needs.begin(), needs.end(), [&](const ModelNeed &have) { return have.file == info.file; });
            if (before)
            {
                if (families != nullptr && family != hldata::kFamilyCore)
                    *families |= hldata::familyBit(family);
                if (extra != nullptr)
                    extra->erase(std::remove_if(extra->begin(), extra->end(),
                                                [&](const VisitorOnly &one) { return one.file == info.file; }),
                                 extra->end());
            }
            else if (!had)
            {
                extra->push_back({info.file, modelNameOf(info.file), static_cast<std::uint8_t>(family)});
            }
            ModelNeed *need = nullptr;
            for (ModelNeed &have : needs)
            {
                if (have.file == info.file)
                    need = &have;
            }
            if (need == nullptr)
            {
                needs.emplace_back();
                need = &needs.back();
                need->file = info.file;
                need->name = modelNameOf(info.file);
            }
            auto add = [&](const std::string &clip)
            {
                if (!clip.empty() &&
                    std::find(need->clips.begin(), need->clips.end(), clip) == need->clips.end())
                    need->clips.push_back(clip);
            };
            need->firstSequence = need->firstSequence || info.firstSequence;
            need->activities = need->activities || info.activities;
            // (With the head that map gave him.)
            const int body = predictedBody(entity, index);
            if (std::find(need->visitorBodies.begin(), need->visitorBodies.end(), body) == need->visitorBodies.end())
                need->visitorBodies.push_back(body);
            addActivities(*need, info.dsActivities);
            // (A visitor comes in the first skin; They Hunger's zombie cop
            // in a zombie's, the young one: HlTransition.hpp.)
            if (keepsSkin(info.kind) && !info.skinsChange)
                need->skins |= 1u | (activeGame == kGameHunger && info.kind == ActorKind::Guard ? 2u : 0u);
            else
                need->skinsChange = true;
            for (const std::string &clip : info.clips)
                add(clip);
            // (One that moves may be told to walk or run once it is here.)
            if (walks(info.kind))
            {
                add("walk");
                add("run");
            }
            for (const Entity &script : entities)
            {
                if (name.empty() || !isScript(std::string(script.className())) ||
                    lowered(script.value("m_iszEntity")) != name)
                    continue;
                add(lowered(script.value("m_iszPlay")));
                add(lowered(script.value("m_iszIdle")));
            }
        }
    }

    void entityAngles(const Entity &entity, double *out)
    {
        out[0] = out[1] = out[2] = 0;
        for (const auto &[key, value] : entity.pairs)
        {
            double three[3];
            int read = 0;
            if (key == "angles")
            {
                std::string_view rest(value);
                for (; read < 3; ++read)
                {
                    std::size_t used = 0;
                    three[read] = readNumber(rest, &used);
                    if (used == 0)
                        break;
                    rest.remove_prefix(used);
                }
            }
            if (key == "angles" && read == 3)
            {
                for (int a = 0; a < 3; ++a)
                    out[a] = three[a];
            }
            else if (key == "angle")
            {
                out[0] = out[2] = 0;
                out[1] = readNumber(value);
            }
        }
    }

    namespace
    {
        /// What a brush on hinges starts turned by (the game's CRotDoor
        /// keeps its angles: it opens from them), as turns, in the record's
        /// extra[1..3] (pitch, yaw, roll).
        /// Degrees as turns (65536 to the circle).
        std::uint32_t turnsFromDegrees(double degrees)
        {
            return static_cast<std::uint16_t>(
                static_cast<std::int32_t>(std::lround(std::remainder(degrees, 360.0) * 65536.0 / 360.0)) & 0xFFFF);
        }

        bool faceTurn(const BspFile &bsp, int faceIndex, const double *n, double *normal, std::uint8_t &turn);

        /// The wall a sign (an infodecal of the map's own picture) is on:
        /// the world's face nearest `origin` that it lies on, as the game
        /// finds the surfaces under a decal. The way that face looks
        /// (`normal`), and how the picture lies on it (kSignTurn*): in the
        /// game a decal's right is the face's texture's s axis and its
        /// down the t axis, so it turns and flips as the texture does. False
        /// if no face is under it.
        bool signWall(const BspFile &bsp, const double *origin, double *normal, std::uint8_t &turn)
        {
            if (bsp.models.empty())
                return false;
            const BspModel &world = bsp.models[0];
            int best = -1;
            double bestDistance = 0, bestNormal[3] = {0, 0, 0};
            for (int f = world.firstFace; f < world.firstFace + world.faceCount; ++f)
            {
                if (f < 0 || static_cast<std::size_t>(f) >= bsp.faces.size())
                    break;
                const BspFace &face = bsp.faces[static_cast<std::size_t>(f)];
                if (face.plane >= bsp.planes.size() || face.edgeCount < 3)
                    continue;
                const BspPlane &plane = bsp.planes[face.plane];
                const double sign = face.side != 0 ? -1.0 : 1.0;
                const double n[3] = {plane.normal[0] * sign, plane.normal[1] * sign, plane.normal[2] * sign};
                const double distance = origin[0] * n[0] + origin[1] * n[1] + origin[2] * n[2] - plane.dist * sign;
                // (In front of it or on it, within a hand's breadth.)
                if (distance < -2 || distance > 8 || (best >= 0 && std::fabs(distance) >= bestDistance))
                    continue;
                const double q[3] = {origin[0] - n[0] * distance, origin[1] - n[1] * distance,
                                     origin[2] - n[2] * distance};
                // Inside its outline (a face is convex), give or take a unit
                // or two.
                int above = 0, below = 0;
                for (int e = 0; e < face.edgeCount; ++e)
                {
                    const std::size_t at = static_cast<std::size_t>(face.firstEdge + e);
                    if (at >= bsp.surfEdges.size())
                        return false;
                    const std::int32_t edge = bsp.surfEdges[at];
                    const BspEdge &pair = bsp.edges[static_cast<std::size_t>(edge < 0 ? -edge : edge)];
                    const float *a = bsp.vertices[edge < 0 ? pair.v[1] : pair.v[0]].point;
                    const float *b = bsp.vertices[edge < 0 ? pair.v[0] : pair.v[1]].point;
                    const double ab[3] = {b[0] - a[0], b[1] - a[1], b[2] - a[2]};
                    const double aq[3] = {q[0] - a[0], q[1] - a[1], q[2] - a[2]};
                    const double c = (ab[1] * aq[2] - ab[2] * aq[1]) * n[0] + (ab[2] * aq[0] - ab[0] * aq[2]) * n[1] +
                                     (ab[0] * aq[1] - ab[1] * aq[0]) * n[2];
                    const double length = std::sqrt(ab[0] * ab[0] + ab[1] * ab[1] + ab[2] * ab[2]);
                    if (c > 2 * length)
                        ++above;
                    else if (c < -2 * length)
                        ++below;
                }
                if (above > 0 && below > 0)
                    continue;
                best = f;
                bestDistance = std::fabs(distance);
                for (int i = 0; i < 3; ++i)
                    bestNormal[i] = n[i];
            }
            if (best < 0)
                return false;
            return faceTurn(bsp, best, bestNormal, normal, turn);
        }

        /// How a sign lies on BSP face `faceIndex`, which faces `n` (kSignTurn*):
        /// its right the face's texture's s axis, its down the t axis.
        /// `normal` is given `n`. False if the face's axes are no help.
        bool faceTurn(const BspFile &bsp, int faceIndex, const double *n, double *normal, std::uint8_t &turn)
        {
            const BspFace &face = bsp.faces[static_cast<std::size_t>(faceIndex)];
            if (face.texInfo < 0 || static_cast<std::size_t>(face.texInfo) >= bsp.texInfos.size())
                return false;
            // The texture's axes, laid flat on the face.
            const BspTexInfo &info = bsp.texInfos[static_cast<std::size_t>(face.texInfo)];
            double axis[2][3];
            for (int k = 0; k < 2; ++k)
            {
                const double along = info.vecs[k][0] * n[0] + info.vecs[k][1] * n[1] + info.vecs[k][2] * n[2];
                double length = 0;
                for (int i = 0; i < 3; ++i)
                {
                    axis[k][i] = info.vecs[k][i] - along * n[i];
                    length += axis[k][i] * axis[k][i];
                }
                length = std::sqrt(length);
                if (length < 1e-6)
                    return false;
                for (int i = 0; i < 3; ++i)
                    axis[k][i] /= length;
            }
            // The port's upright (EffectDraw's shapeMake): right = ref x n,
            // with ref the world's up on a wall, its X on a floor; up = n x right.
            const bool wall = n[2] < 0.7 && n[2] > -0.7;
            const double ref[3] = {wall ? 0.0 : 1.0, 0.0, wall ? 1.0 : 0.0};
            double right[3] = {ref[1] * n[2] - ref[2] * n[1], ref[2] * n[0] - ref[0] * n[2], ref[0] * n[1] - ref[1] * n[0]};
            const double rightLength = std::sqrt(right[0] * right[0] + right[1] * right[1] + right[2] * right[2]);
            if (rightLength < 1e-6)
                return false;
            for (double &v : right)
                v /= rightLength;
            const double up[3] = {n[1] * right[2] - n[2] * right[1], n[2] * right[0] - n[0] * right[2],
                                  n[0] * right[1] - n[1] * right[0]};
            // How far the texture's s axis is turned from that right, towards
            // that up; and whether its t axis (the picture's down) then
            // points down or, flipped, up.
            const double cosine = axis[0][0] * right[0] + axis[0][1] * right[1] + axis[0][2] * right[2];
            const double sine = axis[0][0] * up[0] + axis[0][1] * up[1] + axis[0][2] * up[2];
            const int steps = static_cast<int>(std::lround(std::atan2(sine, cosine) * 32.0 / 3.14159265358979323846));
            turn = static_cast<std::uint8_t>(steps & hldata::kSignTurnMask);
            const double s[3] = {axis[0][0], axis[0][1], axis[0][2]};
            const double sUp[3] = {n[1] * s[2] - n[2] * s[1], n[2] * s[0] - n[0] * s[2], n[0] * s[1] - n[1] * s[0]};
            if (sUp[0] * axis[1][0] + sUp[1] * axis[1][1] + sUp[2] * axis[1][2] > 0)
                turn |= hldata::kSignMirror;
            for (int i = 0; i < 3; ++i)
                normal[i] = n[i];
            return true;
        }

        /// A map's decal laid as the game lays it (MarkPieces), into its
        /// Mark record: what it is on and where (kMarkCooked); on nothing
        /// (kMarkNowhere); or cut to the faces under it, its pieces its list
        /// (kMarkPieces). Left as before -- looked for where the player is
        /// -- if its picture is not in decals.wad, or it is on a brush built
        /// to turn.
        void layMark(const BspFile &bsp, const std::vector<MarkOwner> &owners,
                     const std::vector<int> &brushRecordOfEntity, const WadFile &decals, const std::string &picture,
                     const double *origin, bool sign, hldata::LogicRecord &record, LogicCook &out,
                     std::vector<std::uint8_t> &list)
        {
            IndexedImage image;
            std::string why;
            if (!decals.read(picture, image, why) || image.width == 0 || image.height == 0)
                return;
            const MarkFit fit = fitMark(bsp, owners, origin, image.width, image.height);
            const MarkOwner *owner = fit.owner >= 0 ? &owners[static_cast<std::size_t>(fit.owner)] : nullptr;
            if (owner != nullptr && owner->pivot)
                return;
            int brush = -1;
            if (owner != nullptr)
            {
                brush = brushRecordOfEntity[static_cast<std::size_t>(owner->entity)];
                if (brush < 0 || brush >= 0xFFFF)
                    return;
            }
            ++out.marksLaid;
            record.extra[3] = (record.extra[3] & 0xFFu) | kMarkCooked |
                              static_cast<std::uint32_t>(brush + 1) << kMarkBrushShift;
            // (On a brush that is never seen, it is never seen either.)
            if (fit.pieces.empty() || (owner != nullptr && !owner->drawn))
            {
                record.extra[3] |= kMarkNowhere;
                ++out.marksNowhere;
                return;
            }
            // Its place: on the face most of it is on.
            std::size_t main = 0;
            double mainArea = -1;
            for (std::size_t i = 0; i < fit.pieces.size(); ++i)
            {
                const auto &points = fit.pieces[i].points;
                double area = 0;
                for (std::size_t k = 1; k + 1 < points.size(); ++k)
                {
                    double a[3], b[3];
                    for (int j = 0; j < 3; ++j)
                    {
                        a[j] = points[k].at[j] - points[0].at[j];
                        b[j] = points[k + 1].at[j] - points[0].at[j];
                    }
                    const double c[3] = {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
                    area += std::sqrt(c[0] * c[0] + c[1] * c[1] + c[2] * c[2]);
                }
                if (area > mainArea)
                {
                    mainArea = area;
                    main = i;
                }
            }
            const MarkPiece &face = fit.pieces[main];
            const double *n = face.normal;
            const double off = (origin[0] - face.points[0].at[0]) * n[0] + (origin[1] - face.points[0].at[1]) * n[1] +
                               (origin[2] - face.points[0].at[2]) * n[2];
            double anchor[3];
            for (int a = 0; a < 3; ++a)
            {
                anchor[a] = origin[a] - n[a] * off;
                record.move[a] = fxFromDouble(anchor[a]);
                record.mins[a] = static_cast<std::int16_t>(std::lround(n[a] * 16384.0));
            }
            if (sign)
            {
                double normal[3];
                std::uint8_t turn = 0;
                if (faceTurn(bsp, face.face, n, normal, turn))
                    record.extra[3] = (record.extra[3] & ~0xFFu) | 1u | static_cast<std::uint32_t>(turn) << 1;
            }
            // Whole on one face: the one square, as before.
            if (fit.pieces.size() == 1 && face.points.size() == 4)
            {
                double lo[2] = {1, 1}, hi[2] = {0, 0};
                for (const MarkPoint &p : face.points)
                {
                    lo[0] = std::min(lo[0], p.u), hi[0] = std::max(hi[0], p.u);
                    lo[1] = std::min(lo[1], p.v), hi[1] = std::max(hi[1], p.v);
                }
                if (lo[0] < 1e-3 && lo[1] < 1e-3 && hi[0] > 1 - 1e-3 && hi[1] > 1 - 1e-3)
                    return;
            }
            // Cut: its pieces, from its place, in halves of a unit (whole
            // units, a large one; as before, one too large for those).
            double reach = 0;
            for (const MarkPiece &piece : fit.pieces)
                for (const MarkPoint &p : piece.points)
                    for (int a = 0; a < 3; ++a)
                        reach = std::max(reach, std::fabs(p.at[a] - anchor[a]));
            const bool coarse = reach * 2 > 127.4;
            if (reach > 127.4 || fit.pieces.size() > 255)
                return;
            const double scale = coarse ? 1.0 : 2.0;
            std::vector<std::uint8_t> bytes(sizeof(MarkPiecesHead), 0);
            int polygons = 0;
            for (const MarkPiece &piece : fit.pieces)
            {
                if (piece.points.size() > 255)
                    return;
                MarkPieceHead head{};
                head.corners = static_cast<std::uint8_t>(piece.points.size());
                for (int a = 0; a < 3; ++a)
                    head.normal[a] = static_cast<std::int8_t>(std::clamp(std::lround(piece.normal[a] * 127.0), -127L, 127L));
                const auto *h = reinterpret_cast<const std::uint8_t *>(&head);
                bytes.insert(bytes.end(), h, h + sizeof(head));
                for (const MarkPoint &p : piece.points)
                {
                    MarkCorner corner{};
                    for (int a = 0; a < 3; ++a)
                        corner.at[a] = static_cast<std::int8_t>(std::clamp(std::lround((p.at[a] - anchor[a]) * scale), -127L, 127L));
                    corner.u = static_cast<std::uint8_t>(std::lround(std::clamp(p.u, 0.0, 1.0) * 255.0));
                    corner.v = static_cast<std::uint8_t>(std::lround(std::clamp(p.v, 0.0, 1.0) * 255.0));
                    const auto *c = reinterpret_cast<const std::uint8_t *>(&corner);
                    bytes.insert(bytes.end(), c, c + sizeof(corner));
                }
                polygons += markPiecePolygons(static_cast<int>(piece.points.size()));
            }
            MarkPiecesHead head{};
            head.pieces = static_cast<std::uint8_t>(fit.pieces.size());
            head.flags = coarse ? kMarkCoarse : 0;
            head.polygons = static_cast<std::uint8_t>(std::min(polygons, 255));
            std::memcpy(bytes.data(), &head, sizeof(head));
            bytes.resize((bytes.size() + sizeof(LogicAux) - 1) / sizeof(LogicAux) * sizeof(LogicAux), 0);
            // (Its list, made with the others' once every record is known.)
            list = std::move(bytes);
            record.extra[3] |= kMarkPieces;
            ++out.marksCut;
            out.markPieces += static_cast<int>(fit.pieces.size());
            out.markPolygons += polygons;
            out.markBytes += static_cast<int>(list.size());
        }

        void turnedFrom(const Entity &entity, hldata::LogicRecord &record)
        {
            double angles[3];
            entityAngles(entity, angles);
            for (int a = 0; a < 3; ++a)
                record.extra[1 + a] = static_cast<std::uint16_t>(
                    static_cast<std::int32_t>(std::lround(std::remainder(angles[a], 360.0) * 65536.0 / 360.0)) & 0xFFFF);
        }
    } // namespace

    void moverDirection(const Entity &entity, double *out)
    {
        double angles[3];
        entityAngles(entity, angles);
        out[0] = out[1] = out[2] = 0;
        if (angles[0] == 0 && angles[2] == 0 && angles[1] == -1)
        {
            out[2] = 1;
            return;
        }
        if (angles[0] == 0 && angles[2] == 0 && angles[1] == -2)
        {
            out[2] = -1;
            return;
        }
        const double pitch = angles[0] * M_PI / 180.0;
        const double yaw = angles[1] * M_PI / 180.0;
        out[0] = std::cos(pitch) * std::cos(yaw);
        out[1] = std::cos(pitch) * std::sin(yaw);
        out[2] = -std::sin(pitch);
        // A heading of 90 degrees is exactly +Y, not +Y and a rounding error
        // of X: the travel below multiplies it by hundreds of units.
        for (int a = 0; a < 3; ++a)
        {
            if (std::fabs(out[a]) < 1e-9)
                out[a] = 0;
        }
    }

    double engineSize(const BspModel &model, int axis)
    {
        // (The engine's loader spreads every brush model's bounds by a unit
        // each way, and what a mover works out its travel from is that
        // size: a door of 64 goes 64 less its lip, not 62. The PlayStation 2
        // version's doesn't, with the same rule for the travel: there it
        // goes 62, and the drinks machines' buttons are two units deeper
        // than the PC's to go in the one unit those do. Any further, and
        // they are in the wall behind them.)
        const double spread = activeEdition == kEditionPs2 ? 0 : 2;
        return double(model.maxs[axis]) - model.mins[axis] + spread;
    }

    void moverTravel(const double *direction, const double *size, double lip, double *out)
    {
        // The whole brush slides clear of where it stood, less two units and
        // less the lip that is meant to stay showing.
        const double distance = std::fabs(direction[0] * (size[0] - 2)) +
                                std::fabs(direction[1] * (size[1] - 2)) +
                                std::fabs(direction[2] * (size[2] - 2)) - lip;
        for (int a = 0; a < 3; ++a)
            out[a] = direction[a] * distance;
    }

    namespace
    {
        /// An ambient_generic's presets ("preset" 1 to 27: sound.cpp's), as
        /// its keys would say them: pitch, pitchstart, spinup, spindown,
        /// health (volume, tenths), volstart (tenths), fadein, fadeout,
        /// lfotype, lforate, lfomodpitch, lfomodvol, cspinup.
        constexpr std::uint16_t kAmbientPresets[27][13] = {
            {255, 75, 95, 95, 10, 1, 50, 95, 0, 0, 0, 0, 0},  {255, 85, 70, 88, 10, 1, 20, 88, 0, 0, 0, 0, 0},
            {255, 100, 50, 75, 10, 1, 10, 75, 0, 0, 0, 0, 0}, {100, 100, 0, 0, 10, 1, 90, 90, 0, 0, 0, 0, 0},
            {100, 100, 0, 0, 10, 1, 80, 80, 0, 0, 0, 0, 0},   {100, 100, 0, 0, 10, 1, 50, 70, 0, 0, 0, 0, 0},
            {100, 100, 0, 0, 5, 1, 40, 50, 1, 50, 0, 10, 0},  {100, 100, 0, 0, 5, 1, 40, 50, 1, 150, 0, 10, 0},
            {100, 100, 0, 0, 5, 1, 40, 50, 1, 750, 0, 10, 0}, {128, 100, 50, 75, 10, 1, 30, 40, 2, 8, 20, 0, 0},
            {128, 100, 50, 75, 10, 1, 30, 40, 2, 25, 20, 0, 0}, {128, 100, 50, 75, 10, 1, 30, 40, 2, 70, 20, 0, 0},
            {50, 50, 0, 0, 10, 1, 20, 50, 0, 0, 0, 0, 0},     {70, 70, 0, 0, 10, 1, 20, 50, 0, 0, 0, 0, 0},
            {90, 90, 0, 0, 10, 1, 20, 50, 0, 0, 0, 0, 0},     {120, 120, 0, 0, 10, 1, 20, 50, 0, 0, 0, 0, 0},
            {180, 180, 0, 0, 10, 1, 20, 50, 0, 0, 0, 0, 0},   {255, 255, 0, 0, 10, 1, 20, 50, 0, 0, 0, 0, 0},
            {200, 75, 90, 90, 10, 1, 50, 90, 2, 100, 20, 0, 0}, {255, 75, 97, 90, 10, 1, 50, 90, 1, 40, 50, 0, 0},
            {100, 100, 0, 0, 10, 1, 30, 50, 3, 15, 20, 0, 0}, {160, 160, 0, 0, 10, 1, 50, 50, 3, 500, 25, 0, 0},
            {255, 75, 88, 0, 10, 1, 40, 0, 0, 0, 0, 0, 5},    {200, 20, 95, 70, 10, 1, 70, 70, 3, 20, 50, 0, 0},
            {180, 100, 50, 60, 10, 1, 40, 60, 2, 90, 100, 100, 0}, {60, 60, 0, 0, 10, 1, 40, 70, 3, 80, 20, 50, 0},
            {128, 90, 10, 10, 10, 1, 20, 40, 1, 5, 10, 20, 0},
        };
    } // namespace

    bool ambientRampOfEntity(const Entity &entity, AmbientRamp &ramp)
    {
        // (The game reads them as whole numbers: "fadein" ".2" is none.)
        auto key = [&](std::string_view name, int lo, int hi)
        {
            const std::string text(entity.value(name));
            return std::clamp(std::atoi(text.c_str()), lo, hi);
        };
        const int preset = std::atoi(std::string(entity.value("preset")).c_str());
        int keys[13];
        if (preset >= 1 && preset <= 27)
        {
            for (int k = 0; k < 13; ++k)
                keys[k] = kAmbientPresets[preset - 1][k];
        }
        else
        {
            keys[0] = key("pitch", 0, 255);
            keys[1] = key("pitchstart", 0, 255);
            keys[2] = key("spinup", 0, 100);
            keys[3] = key("spindown", 0, 100);
            keys[4] = 0; // (health: below)
            keys[5] = key("volstart", 0, 10);
            keys[6] = key("fadein", 0, 100);
            keys[7] = key("fadeout", 0, 100);
            keys[8] = std::atoi(std::string(entity.value("lfotype")).c_str());
            keys[9] = key("lforate", 0, 1000);
            keys[10] = key("lfomodpitch", 0, 100);
            keys[11] = key("lfomodvol", 0, 100);
            keys[12] = key("cspinup", 0, 100);
        }
        // Its volume, in percent: a preset's own; else ten times "health"
        // (a fraction, cut to a whole), held to 0..100.
        const int volume = preset >= 1 && preset <= 27
                               ? keys[4] * 10
                               : static_cast<int>(std::clamp(numberKey(entity, "health") * 10.0, 0.0, 100.0));
        // (The wobble: square, triangle or random -- any other than these
        // three is a triangle; its speed beyond 255 swings end to end each
        // step, as 255 does.)
        const int shape = keys[8] == 0 ? 0 : (keys[8] == 1 || keys[8] == 3 ? keys[8] : 2);
        ramp.pitchRun = static_cast<std::uint8_t>(keys[0]);
        ramp.pitchStart = static_cast<std::uint8_t>(keys[1]);
        ramp.volRun = static_cast<std::uint8_t>(volume);
        ramp.volStart = static_cast<std::uint8_t>(keys[5] * 10);
        ramp.spinUp = static_cast<std::uint8_t>(keys[2]);
        ramp.spinDown = static_cast<std::uint8_t>(keys[3]);
        ramp.fadeIn = static_cast<std::uint8_t>(keys[6]);
        ramp.fadeOut = static_cast<std::uint8_t>(keys[7]);
        ramp.lfo = lfoPack(static_cast<std::uint32_t>(shape), static_cast<std::uint32_t>(std::min(keys[9], 255)),
                           static_cast<std::uint32_t>(keys[10]), static_cast<std::uint32_t>(keys[11]),
                           static_cast<std::uint32_t>(keys[12]));
        // Worth the record's place: a preset, a ramp, a fade, a wobble that
        // moves something, or a pitch its record does not hold (30..255; the
        // game's 0 is as recorded).
        const bool wobbles = shape != 0 && (keys[10] != 0 || keys[11] != 0);
        const bool changes = keys[2] != 0 || keys[3] != 0 || keys[6] != 0 || keys[7] != 0 || wobbles || keys[12] != 0;
        const long held = std::lround(numberKey(entity, "pitch", 100)); // (as the record has it)
        const int recordPitch = held >= 30 && held <= 255 ? static_cast<int>(held) : 100;
        const bool otherPitch = (keys[0] == 0 ? 100 : keys[0]) != recordPitch;
        return (preset >= 1 && preset <= 27) || changes || otherPitch;
    }

    namespace
    {
        /// How a model that is only seen is drawn (kActorLook*): see-through
        /// (the game's render modes 2 and 5), or as its hologram (renderfx 16).
        std::uint32_t lookOf(const Entity &entity, const ActorRecord &actor)
        {
            const int mode = static_cast<int>(numberKey(entity, "rendermode"));
            if (mode != 2 && mode != 5)
                return 0;
            if (static_cast<int>(numberKey(entity, "renderfx")) == 16)
                return kActorLookHologram;
            // (Of nothing at all, unseen: kActorLightUnseen.)
            if (actor.light & kActorLightUnseen)
                return 0;
            return static_cast<std::uint32_t>(std::clamp(std::lround(numberKey(entity, "renderamt") * 7 / 255), 1L, 6L));
        }
    } // namespace

    void cookLogic(const BspFile &bsp, const std::vector<Entity> &entities,
                   const std::vector<int> &brushRecordOfEntity,
                   const std::vector<std::string> &models, LogicCook &out, const SentenceBook *book,
                   const TitlesBook *titles, const std::string &chapterName,
                   const std::vector<std::string> &lazyModels, const WadFile *decals)
    {
        out = LogicCook();
        out.recordOfEntity.assign(entities.size(), -1);
        out.actorOfEntity.assign(entities.size(), -1);
        // (What the map's decals may be on: MarkPieces.)
        const std::vector<MarkOwner> markOwnerList =
            decals != nullptr ? markOwners(analyseBrushes(bsp, entities), entities) : std::vector<MarkOwner>();
        // (A cut mark's pieces, as bytes, by the record it will be: its list.)
        std::map<std::size_t, std::vector<std::uint8_t>> markLists;
        std::map<std::size_t, std::vector<LogicAux>> equipLists; // (by record: what it gives)
        std::map<std::size_t, std::vector<LogicAux>> ownLists;   // (by record: Decay's kinds')
        // (A map with a nihilanth keeps its named info_targets: it goes by
        // them, and the map takes them away.)
        // (... as a map with a pit worm keeps them: its levels.)
        bool nihilanthMap = false;
        for (const Entity &entity : entities)
            nihilanthMap = nihilanthMap || entity.className() == "monster_nihilanth" ||
                           entity.className() == "monster_pitworm_up";

        // The sounds: the common ones first, at their fixed places, then
        // whatever the map names. A sound that loops and the same one played
        // once are two sounds (they are cooked differently).
        const int commonCount = static_cast<int>(CommonSound::Count);
        std::vector<bool> soundUsed(commonCount, false);
        for (int c = 0; c < commonCount; ++c)
        {
            out.sounds.push_back(commonSoundPath(static_cast<CommonSound>(c)));
            out.soundLoops.push_back(commonSoundLoops(static_cast<CommonSound>(c)));
        }
        // The sprites: the common ones first, as the sounds.
        for (int c = 0; c < static_cast<int>(CommonSprite::Count); ++c)
        {
            const auto sprite = static_cast<CommonSprite>(c);
            // (They Hunger's bullsquids spit red: its own sprite in the spit's
            // place.)
            out.sprites.push_back(activeGame == kGameHunger && sprite == CommonSprite::Spit ? "sprites/redbspit.spr"
                                                                                             : commonSpritePath(sprite));
            out.spriteLights.push_back(sprite == CommonSprite::Beam || sprite == CommonSprite::Lightning ||
                                       sprite == CommonSprite::EgonBeam || sprite == CommonSprite::EgonFlare ||
                                       sprite == CommonSprite::ShellChrome);
        }
        auto spriteIndex = [&](std::string path, bool light) -> std::uint16_t
        {
            for (char &c : path)
                c = c == '\\' ? '/' : static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            if (path.size() < 5 || path.substr(path.size() - 4) != ".spr")
                return kNoSprite;
            for (std::size_t i = 0; i < out.sprites.size(); ++i)
            {
                if (out.sprites[i] == path && out.spriteLights[i] == light)
                    return static_cast<std::uint16_t>(i);
            }
            out.sprites.push_back(path);
            out.spriteLights.push_back(light);
            return static_cast<std::uint16_t>(out.sprites.size() - 1);
        };
        auto soundIndex = [&](std::string path, bool loops) -> std::uint16_t
        {
            for (char &c : path)
                c = c == '\\' ? '/' : static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            // (The game lets a name start with a character that says how it
            // is to be streamed: not part of the name.)
            while (!path.empty() && (path[0] == '*' || path[0] == '/' || path[0] == '#' || path[0] == '@'))
                path.erase(0, 1);
            if (path.empty() || path == "common/null.wav")
                return kNoSound;
            for (std::size_t i = commonCount; i < out.sounds.size(); ++i)
            {
                if (out.sounds[i] == path && out.soundLoops[i] == loops)
                    return static_cast<std::uint16_t>(i);
            }
            out.sounds.push_back(path);
            out.soundLoops.push_back(loops);
            return static_cast<std::uint16_t>(out.sounds.size() - 1);
        };
        auto numbered = [&](const char *stem, int number, int most) -> std::uint16_t
        {
            if (number < 1 || number > most)
                return kNoSound;
            return soundIndex(std::string(stem) + std::to_string(number) + ".wav", false);
        };
        // A spoken line, as an index into out.sentences; -1 if the book has
        // none of that name.
        std::map<std::string, int> sentenceIds;
        // (A line's record and words, at the end of out.sentences.)
        auto addLine = [&](const Sentence *sentence)
        {
            SentenceRecord record{};
            record.firstWord = static_cast<std::uint16_t>(out.sentenceWords.size());
            record.volume = static_cast<std::uint8_t>(std::clamp(sentence->volume, 0, 127));
            record.kin = 0;
            for (std::size_t w = 0; w < sentence->words.size(); ++w)
            {
                const WordSaid said = w < sentence->said.size() ? sentence->said[w] : WordSaid();
                // (Squeezed whole away, it is not said at all.)
                if (said.squeeze >= 100)
                    continue;
                // A word started late or squeezed is a sound of its own,
                // cut so when it is cooked -- its end with it.
                const bool own = said.start > 0 || said.squeeze > 0;
                const std::uint16_t index =
                    soundIndex(own ? markedWordPath(sentence->words[w], said.start, said.end, said.squeeze)
                                   : sentence->words[w],
                               false);
                if (index == kNoSound)
                    continue;
                SentenceWord word{};
                word.sound = index;
                word.pitch = static_cast<std::uint8_t>(said.pitch == 100 ? 0 : std::clamp(said.pitch, 30, 255));
                word.volume = static_cast<std::uint8_t>(std::clamp(said.volume, 0, 100));
                word.end = static_cast<std::uint8_t>(own ? 100 : std::clamp(said.end, 10, 100));
                out.sentenceWords.push_back(word);
            }
            record.wordCount = static_cast<std::uint8_t>(out.sentenceWords.size() - record.firstWord);
            out.sentences.push_back(record);
            return static_cast<int>(out.sentences.size() - 1);
        };
        auto sentenceIndex = [&](const std::string &name) -> int
        {
            const Sentence *sentence = book != nullptr ? book->find(name) : nullptr;
            if (sentence == nullptr && activeGame == kGameDecay)
            {
                static const SentenceBook pains = parseSentences(kDoctorPains);
                sentence = pains.find(name);
            }
            if (sentence == nullptr || sentence->words.size() > 255)
                return -1;
            const auto known = sentenceIds.find(name);
            if (known != sentenceIds.end())
                return known->second;
            sentenceIds[name] = addLine(sentence);
            return sentenceIds[name];
        };
        // All the lines of a group (NAME0, NAME1...), one after another, the
        // first saying how many follow it (SentenceRecord::kin): a door or a
        // button says them in turn. -1 if the book has none.
        std::map<std::string, int> groupIds;
        // Who has lines of their own when asked to follow and to stop
        // (kOwnLineWords each): Section::Speech's last.
        std::vector<std::uint16_t> ownLines;
        auto groupIndex = [&](const std::string &prefix) -> int
        {
            const auto known = groupIds.find(prefix);
            if (known != groupIds.end())
                return known->second;
            int first = -1;
            for (int n = 0; n < 64 && book != nullptr; ++n)
            {
                // (By its whole name: find() would take NA10 for a missing NA1.)
                const auto line = book->lines.find(prefix + std::to_string(n));
                if (line == book->lines.end() || line->second.words.size() > 255)
                    continue;
                const int index = addLine(&line->second);
                first = first < 0 ? index : first;
            }
            if (first >= 0)
                out.sentences[static_cast<std::size_t>(first)].kin =
                    static_cast<std::uint8_t>(out.sentences.size() - 1 - static_cast<std::size_t>(first));
            groupIds[prefix] = first;
            return first;
        };
        // The suit's lines first, in SuitLine's order, so that each is its
        // own sentence number (a book without one: an empty line kept in its
        // place).
        for (int line = 0; line < kSuitLines; ++line)
        {
            if (sentenceIndex(kSuitLineNames[line]) != line)
            {
                out.sentences.resize(static_cast<std::size_t>(line));
                SentenceRecord none{};
                none.firstWord = static_cast<std::uint16_t>(out.sentenceWords.size());
                out.sentences.push_back(none);
            }
        }
        std::vector<LogicSound> heard; // parallel to out.records

        std::map<std::string, std::uint16_t> nameIds;
        auto nameId = [&](std::string_view text) -> std::uint16_t
        {
            if (text.empty())
                return 0;
            // The game compares names without regard to case.
            const std::string key = lowered(text);
            const auto found = nameIds.find(key);
            if (found != nameIds.end())
                return found->second;
            const auto id = static_cast<std::uint16_t>(nameIds.size() + 1);
            nameIds[key] = id;
            return id;
        };

        // Strings records point into; offset 0 is the empty string.
        out.strings.assign(1, '\0');
        auto stringOffset = [&](std::string_view text) -> std::uint32_t
        {
            const auto offset = static_cast<std::uint32_t>(out.strings.size());
            for (char c : text)
                out.strings.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
            out.strings.push_back('\0');
            return offset;
        };
        // What the map writes on the screen: one record for each thing
        // written, however many entities write it.
        std::map<std::string, std::uint32_t> messageIds;
        auto addMessage = [&](const std::string &wanted, std::uint8_t flags) -> std::uint32_t
        {
            const std::string key = wanted + '\x01' + static_cast<char>('0' + flags);
            if (const auto found = messageIds.find(key); found != messageIds.end())
                return found->second;
            const Title *title = titles != nullptr ? titles->find(wanted) : nullptr;
            const Title plain;
            const Title &t = title != nullptr ? *title : plain;
            MessageRecord message{};
            message.text = static_cast<std::uint32_t>(out.strings.size());
            for (char c : title != nullptr ? t.text : wanted)
                out.strings.push_back(c);
            out.strings.push_back('\0');
            auto place = [](double v) -> std::int16_t
            { return v < 0 ? std::int16_t(-1) : static_cast<std::int16_t>(std::clamp(v, 0.0, 1.0) * 256 + 0.5); };
            auto colour = [](const int *c) -> std::uint16_t
            { return static_cast<std::uint16_t>((c[0] >> 3) | (c[1] >> 3) << 5 | (c[2] >> 3) << 10); };
            auto ms = [](double seconds) -> std::uint16_t
            { return static_cast<std::uint16_t>(std::clamp(seconds * 1000 + 0.5, 0.0, 60000.0)); };
            message.x = place(t.x);
            message.y = place(t.y);
            message.effect = static_cast<std::uint8_t>(std::clamp(t.effect, 0, 2));
            message.flags = flags;
            message.colour = colour(t.colour);
            message.colour2 = colour(t.colour2);
            message.fadeInMs = ms(t.fadeIn);
            message.fadeOutMs = ms(t.fadeOut);
            message.holdMs = ms(t.hold);
            message.fxMs = ms(t.fxTime);
            const auto id = static_cast<std::uint32_t>(out.messages.size());
            out.messages.push_back(message);
            messageIds[key] = id;
            return id;
        };
        // The world's own: the game's title (on the map the game begins
        // with) and the chapter's name, shown as the map is come into.
        for (const Entity &entity : entities)
        {
            if (entity.className() != "worldspawn")
                continue;
            if (numberKey(entity, "gametitle") != 0)
                addMessage("GAMETITLE", kMessageLogo | kMessageAtStart);
            const std::string chapter(entity.value("chaptertitle"));
            if (!chapter.empty())
                addMessage(chapter, kMessageAtStart);
        }
        // A map with flags (Capture the Flag): the game's lines for them,
        // from its titles.txt, in kCtfLine* order -- said as its server
        // says them, in the middle of the screen, plainly, for two seconds.
        {
            bool flags = false;
            for (const Entity &entity : entities)
                flags = flags || lowered(entity.className()) == "item_ctfflag";
            static constexpr const char *kCtfLines[kCtfLineCount] = {
                "CTFPickUpFlagP",  "CTFPickUpFlagG",  "CTFPickUpFlagT",   "CTFLoseFlag",      "CTFCaptureFlagP",
                "CTFCaptureFlagT", "CTFFlagCaptured", "CTFFlagReturnedT", "CTFFlagReturnedE",
            };
            if (flags && titles != nullptr && titles->find(kCtfLines[0]) != nullptr)
            {
                for (const char *name : kCtfLines)
                {
                    const Title *title = titles->find(name);
                    MessageRecord message{};
                    message.text = static_cast<std::uint32_t>(out.strings.size());
                    for (char c : title != nullptr ? title->text : std::string())
                        out.strings.push_back(c);
                    out.strings.push_back('\0');
                    message.x = message.y = -1;
                    message.effect = kMessageFade;
                    message.flags = kMessageCtf;
                    message.colour = message.colour2 = 0x7FFF;
                    message.holdMs = 2000;
                    out.messages.push_back(message);
                }
            }
        }
        // The chapter the map is part of, for whoever lists the saves: its
        // own title if it opens one, else the title of the chapter it is
        // in -- there to be read, not shown.
        if (!chapterName.empty())
        {
            const std::uint32_t id = addMessage(chapterName, 0);
            out.messages[id].flags |= kMessageChapter;
        }
        auto hashOf = [](std::string_view text) -> std::uint32_t
        {
            return text.empty() ? 0 : nameHash(std::string(text).c_str());
        };

        for (const Entity &entity : entities)
        {
            if (entity.className() != "info_landmark" || entity.value("targetname").empty())
                continue;
            Landmark landmark{};
            landmark.hash = hashOf(entity.value("targetname"));
            double origin[3] = {0, 0, 0};
            entity.vec3("origin", origin);
            for (int a = 0; a < 3; ++a)
                landmark.origin[a] = fxFromDouble(origin[a]);
            out.landmarks.push_back(landmark);
        }

        // Path corners first: a train names the one it starts at. Each is
        // found by its own name; "target" is the name of the next.
        constexpr int kCornerFlagWait = 1;
        constexpr int kCornerFlagTeleport = 2;
        constexpr int kCornerFlagFireOnce = 4;
        std::map<std::string, std::uint16_t> cornerOfName;
        std::vector<std::string> cornerNext;
        for (const Entity &entity : entities)
        {
            if (entity.className() != "path_corner")
                continue;
            PathCorner corner{};
            double origin[3] = {0, 0, 0};
            entity.vec3("origin", origin);
            for (int a = 0; a < 3; ++a)
                corner.pos[a] = fxFromDouble(origin[a]);
            corner.speed = fxFromDouble(std::max(0.0, numberKey(entity, "speed")));
            corner.waitMs = std::max(0, millis(numberKey(entity, "wait")));
            corner.fireTarget = nameId(entity.value("message"));
            const int flags = static_cast<int>(numberKey(entity, "spawnflags"));
            corner.flags = static_cast<std::uint16_t>((flags & kCornerFlagWait ? kCornerWaitForUse : 0) |
                                                      (flags & kCornerFlagTeleport ? kCornerTeleport : 0) |
                                                      (flags & kCornerFlagFireOnce ? kCornerFireOnce : 0));
            corner.next = kNoCorner;
            corner.alt = kNoCorner;
            const std::string name(entity.value("targetname"));
            // Two corners with one name: the first is the one found, as in
            // the game.
            if (!name.empty() && cornerOfName.find(name) == cornerOfName.end())
                cornerOfName[name] = static_cast<std::uint16_t>(out.corners.size());
            cornerNext.emplace_back(entity.value("target"));
            out.corners.push_back(corner);
        }
        for (std::size_t c = 0; c < out.corners.size(); ++c)
        {
            const auto found = cornerOfName.find(cornerNext[c]);
            if (found != cornerOfName.end())
                out.corners[c].next = found->second;
        }
        // (An alien flyer's: which way it faces at each, and what it does
        // there -- the map's 8 its beams, 16 its strike.)
        for (const Entity &flyer : entities)
        {
            if (activeGame != kGameDecay || lowered(flyer.className()) != "monster_alienflyer")
                continue;
            const auto first = cornerOfName.find(std::string(flyer.value("target")));
            std::vector<bool> had(out.corners.size());
            for (std::size_t c = first != cornerOfName.end() ? first->second : kNoCorner; c < had.size() && !had[c];
                 c = out.corners[c].next)
            {
                had[c] = true;
                for (const Entity &entity : entities)
                {
                    const auto its = cornerOfName.find(std::string(entity.value("targetname")));
                    if (entity.className() != "path_corner" || its == cornerOfName.end() || its->second != c)
                        continue;
                    double angles[3] = {0, 0, 0};
                    entity.vec3("angles", angles);
                    const int flags = static_cast<int>(numberKey(entity, "spawnflags"));
                    out.corners[c].waitMs = static_cast<std::int32_t>(std::lround(angles[1] * 65536 / 360)) & 0xFFFF;
                    out.corners[c].flags |= static_cast<std::uint16_t>((flags & 8 ? kCornerLaser : 0) |
                                                                       (flags & 16 ? kCornerAttack : 0));
                    break;
                }
            }
        }

        // A track is the same list again, in a namespace of its own: a
        // path_track's "target" is another path_track, and so is its
        // branch ("altpath"). Each has its own name: used, it is switched
        // on or off, or onto its branch and back (CPathTrack::Use).
        std::map<std::string, std::uint16_t> trackOfName;
        {
            const std::size_t firstTrack = out.corners.size();
            std::vector<std::string> trackNext, trackAlt;
            for (const Entity &entity : entities)
            {
                if (entity.className() != "path_track")
                    continue;
                PathCorner node{};
                double origin[3] = {0, 0, 0};
                entity.vec3("origin", origin);
                for (int a = 0; a < 3; ++a)
                    node.pos[a] = fxFromDouble(origin[a]);
                node.speed = fxFromDouble(std::max(0.0, numberKey(entity, "speed")));
                node.fireTarget = nameId(entity.value("message"));
                node.netName = nameId(entity.value("netname"));
                const int flags = static_cast<int>(numberKey(entity, "spawnflags"));
                // (Its first flag is also what a func_train riding it reads,
                // as a path_corner's: wait there to be used again -- c2a2e's
                // floating lift, at either end. A track train reads it as
                // the track ending there, and never the other.)
                node.flags = static_cast<std::uint16_t>((flags & 1 ? kCornerDisabled | kCornerWaitForUse : 0) |
                                                        (flags & 2 ? kCornerFireOnce : 0) |
                                                        (flags & 4 ? kCornerAltReverse : 0) |
                                                        (flags & 8 ? kCornerDisableTrain : 0));
                node.next = kNoCorner;
                node.alt = kNoCorner;
                const std::string name(entity.value("targetname"));
                node.name = nameId(name);
                if (!name.empty() && trackOfName.find(name) == trackOfName.end())
                    trackOfName[name] = static_cast<std::uint16_t>(out.corners.size());
                trackNext.emplace_back(entity.value("target"));
                trackAlt.emplace_back(entity.value("altpath"));
                out.corners.push_back(node);
            }
            for (std::size_t c = firstTrack; c < out.corners.size(); ++c)
            {
                const auto found = trackOfName.find(trackNext[c - firstTrack]);
                if (found != trackOfName.end())
                    out.corners[c].next = found->second;
                const auto branch = trackOfName.find(trackAlt[c - firstTrack]);
                if (branch != trackOfName.end())
                    out.corners[c].alt = branch->second;
            }
        }
        auto trackNode = [&](std::string_view name) -> std::uint16_t
        {
            const auto found = trackOfName.find(std::string(name));
            return found != trackOfName.end() ? found->second : kNoCorner;
        };
        // The corner a train or a target on a path starts at: a path_corner
        // or a path_track, whichever of that name comes first in the map, as
        // the game finds it by name alone (t0a0b's ride tracks; of1a4b's
        // carriage door, whose last stop sends the player on to of1a5).
        auto firstCorner = [&](std::string_view name) -> std::uint16_t
        {
            for (const Entity &node : entities)
            {
                if (name.empty() || node.value("targetname") != name)
                    continue;
                const std::string key(name);
                if (node.className() == "path_corner" && cornerOfName.count(key) != 0)
                    return cornerOfName[key];
                if (node.className() == "path_track" && trackOfName.count(key) != 0)
                    return trackOfName[key];
            }
            return kNoCorner;
        };

        struct ManagerOutput
        {
            std::uint16_t target;
            std::uint32_t delayMs;
        };
        std::vector<std::vector<ManagerOutput>> managerOutputs; // by record
        std::vector<std::vector<std::array<double, 3>>> beamPlacesOf; // by record
        std::vector<std::vector<std::uint16_t>> speakerLinesOf;     // by record
        std::vector<std::uint16_t> trainCorners;                // by record

        for (std::size_t e = 0; e < entities.size(); ++e)
        {
            const Entity &entity = entities[e];
            const std::string cls(entity.className());
            const int spawnflags = static_cast<int>(numberKey(entity, "spawnflags"));
            const bool named = !entity.value("targetname").empty();

            // The entity's brush model, if it has one, for sizes and volumes.
            const BspModel *model = nullptr;
            {
                const std::string text(entity.value("model"));
                if (text.size() >= 2 && text[0] == '*')
                {
                    const int index = std::atoi(text.c_str() + 1);
                    if (index > 0 && index < static_cast<int>(bsp.models.size()))
                        model = &bsp.models[index];
                }
            }
            double origin[3] = {0, 0, 0};
            entity.vec3("origin", origin);

            if (cls == "env_sound")
            {
                // Not something that acts: a place, and how it sounds.
                RoomRecord room{};
                for (int a = 0; a < 3; ++a)
                    room.origin[a] = fxFromDouble(origin[a]);
                room.radius = static_cast<std::uint16_t>(
                    std::clamp(numberKey(entity, "radius", 128), 0.0, 65535.0));
                room.type = static_cast<std::uint8_t>(
                    std::clamp(static_cast<int>(numberKey(entity, "roomtype")), 0, 28));
                out.rooms.push_back(room);
                continue;
            }

            // A colour (the game's "rendercolor"; none, or black, is the
            // picture's own) and how solid (its "render amount", 0..255),
            // as the Sprite and Beam records keep them.
            auto look = [&](double amount) -> std::uint32_t
            {
                double colour[3] = {255, 255, 255};
                if (!entity.vec3("rendercolor", colour) || (colour[0] == 0 && colour[1] == 0 && colour[2] == 0))
                    colour[0] = colour[1] = colour[2] = 255;
                std::uint32_t packed = 0;
                for (int c = 0; c < 3; ++c)
                    packed |= static_cast<std::uint32_t>(std::clamp(std::lround(colour[c]), 0L, 255L) >> 3) << (c * 5);
                const long solid = std::clamp(std::lround(amount * 31 / 255), 1L, 31L);
                return packed | (static_cast<std::uint32_t>(solid) << 16);
            };
            // Where the entity called `name` is: its origin, or the middle
            // of its brush.
            auto pointOf = [&](std::string_view name, double *at) -> bool
            {
                if (name.empty())
                    return false;
                for (const Entity &other : entities)
                {
                    if (other.value("targetname") != name)
                        continue;
                    double place[3] = {0, 0, 0};
                    const bool has = other.vec3("origin", place);
                    const std::string text(other.value("model"));
                    if (text.size() >= 2 && text[0] == '*')
                    {
                        const int index = std::atoi(text.c_str() + 1);
                        if (index > 0 && index < static_cast<int>(bsp.models.size()))
                        {
                            for (int a = 0; a < 3; ++a)
                                at[a] = place[a] + (bsp.models[index].mins[a] + bsp.models[index].maxs[a]) * 0.5;
                            return true;
                        }
                    }
                    if (!has)
                        continue;
                    for (int a = 0; a < 3; ++a)
                        at[a] = place[a];
                    return true;
                }
                return false;
            };
            std::uint16_t heardSpark = kNoSound;
            std::uint16_t beamStart = 0;
            std::vector<std::array<double, 3>> beamPlaces;
            std::vector<std::uint16_t> speakerLines;
            bool isBeam = false;
            // Left out because the game itself would do nothing with it,
            // so not reported as missing.
            bool inertInGame = false;
            bool delayIsOwn = false, renderTarget = false;
            // (What is used of a wall unit that is a model: its box, `wide`
            // each way from its origin, from `low` to `high`.)
            auto modelBox = [&](LogicRecord &of, int wide, int low, int high)
            {
                for (int a = 0; a < 3; ++a)
                {
                    const long at = std::lround(origin[a]);
                    of.mins[a] = static_cast<std::int16_t>(std::clamp(at + (a < 2 ? -wide : low), -32768L, 32767L));
                    of.maxs[a] = static_cast<std::int16_t>(std::clamp(at + (a < 2 ? wide : high), -32768L, 32767L));
                }
            };
            (void)renderTarget;

            LogicRecord record{};
            record.brush = brushRecordOfEntity[e] >= 0
                               ? static_cast<std::uint16_t>(brushRecordOfEntity[e])
                               : kNoBrush;
            record.useType = kUseToggle;
            record.waitMs = -1;
            bool make = false;
            std::uint16_t trainCorner = kNoCorner;
            std::vector<ManagerOutput> outputs;

            auto travel = [&](double lip)
            {
                if (model == nullptr)
                    return;
                double direction[3], move[3];
                const double size[3] = {engineSize(*model, 0), engineSize(*model, 1), engineSize(*model, 2)};
                moverDirection(entity, direction);
                moverTravel(direction, size, lip, move);
                for (int a = 0; a < 3; ++a)
                    record.move[a] = fxFromDouble(move[a]);
            };

            if (cls == "func_door" || cls == "func_water")
            {
                make = true;
                record.kind = static_cast<std::uint8_t>(LogicKind::Door);
                record.speed = fxFromDouble(numberKey(entity, "speed", 100));
                if (record.speed <= 0)
                    record.speed = fxFromInt(100);
                record.waitMs = millis(numberKey(entity, "wait"));
                record.damage = static_cast<std::uint16_t>(
                    std::clamp(numberKey(entity, "dmg"), 0.0, 65535.0));
                travel(numberKey(entity, "lip"));
                if (spawnflags & kDoorStartOpen)
                    record.flags |= kLogicStartOpen;
                if (spawnflags & kDoorNoAutoReturn)
                    record.flags |= kLogicToggle;
                if (spawnflags & kDoorNoMonsters)
                    record.flags |= kLogicNoMonsters;
                if (spawnflags & kDoorUseOnly)
                    record.flags |= kLogicUseOnly;
                // Walking into a door opens it only if nothing else is meant
                // to: a door with a name waits to be told. And one of water
                // or the like (a "skin" of contents) is not solid, so
                // nothing ever touches it: it moves only when told (c1a4g's
                // water, which would slide away from under the player).
                else if (!named && numberKey(entity, "skin") == 0)
                    record.flags |= kLogicTouch;
                record.netName = nameId(entity.value("netname"));
            }
            else if (cls == "func_door_rotating")
            {
                make = true;
                record.kind = static_cast<std::uint8_t>(LogicKind::DoorRotating);
                // The hinge is vertical unless the map says otherwise. The
                // flags are named for the AXIS in the editor ("Z", "X") but
                // choose an ANGLE: 64 is roll, 128 is pitch.
                record.extra[0] = (spawnflags & 64) ? kRoll : ((spawnflags & 128) ? kPitch : kYaw);
                turnedFrom(entity, record);
                // Degrees, and degrees a second, as turns * 65536.
                double distance = numberKey(entity, "distance", 90);
                if (spawnflags & 2)
                    distance = -distance; // "reverse direction"
                record.move[0] = static_cast<fx>(std::lround(distance * 65536.0 / 360.0));
                double speed = numberKey(entity, "speed", 100);
                if (speed <= 0)
                    speed = 100;
                record.speed = static_cast<fx>(std::lround(speed * 65536.0 / 360.0));
                record.waitMs = millis(numberKey(entity, "wait"));
                record.damage = static_cast<std::uint16_t>(
                    std::clamp(numberKey(entity, "dmg"), 0.0, 65535.0));
                if (spawnflags & kDoorStartOpen)
                    record.flags |= kLogicStartOpen;
                if (spawnflags & kDoorNoAutoReturn)
                    record.flags |= kLogicToggle;
                if (spawnflags & 16)
                    record.flags |= kLogicOneWay;
                if (spawnflags & kDoorNoMonsters)
                    record.flags |= kLogicNoMonsters;
                if (spawnflags & kDoorUseOnly)
                    record.flags |= kLogicUseOnly;
                else if (!named)
                    record.flags |= kLogicTouch;
                record.netName = nameId(entity.value("netname"));
            }
            else if (cls == "func_rot_button")
            {
                // A button that turns: a valve's wheel. Pressed, it turns
                // its `distance` at its `speed` (degrees, and degrees a
                // second), fires its target when it is round, waits, and
                // turns back -- the game's CRotButton. Which way round is
                // by the flags a door on hinges has (64 roll, 128 pitch;
                // else about the upright), and 2 turns it the other way.
                make = true;
                record.kind = static_cast<std::uint8_t>(LogicKind::Button);
                record.flags |= kLogicTurns;
                record.extra[0] = (spawnflags & 64) ? kRoll : ((spawnflags & 128) ? kPitch : kYaw);
                turnedFrom(entity, record);
                double distance = numberKey(entity, "distance", 90);
                if (spawnflags & 2)
                    distance = -distance;
                record.move[0] = static_cast<fx>(std::lround(distance * 65536.0 / 360.0));
                double speed = numberKey(entity, "speed", 40);
                if (speed <= 0)
                    speed = 40;
                record.speed = static_cast<fx>(std::lround(speed * 65536.0 / 360.0));
                double wait = numberKey(entity, "wait");
                if (wait == 0)
                    wait = 1;
                record.waitMs = millis(wait);
                if (spawnflags & kButtonToggle)
                    record.flags |= kLogicToggle;
                if (spawnflags & kButtonTouchOnly)
                    record.flags |= kLogicTouch;
                // ("health": a shot presses it, as a touch would.)
                if (numberKey(entity, "health") > 0)
                    record.flags |= kLogicShotPresses;
            }
            else if ((cls == "func_tank" || cls == "func_tanklaser" || cls == "func_tankrocket" ||
                      cls == "func_tankmortar") &&
                     brushRecordOfEntity[e] >= 0)
            {
                // A gun on a mount (the game's CFuncTank): its keys, packed
                // (LogicKind::Tank says where).
                make = true;
                record.kind = static_cast<std::uint8_t>(LogicKind::Tank);
                double angles[3] = {0, 0, 0};
                if (!entity.vec3("angles", angles))
                    angles[1] = numberKey(entity, "angle");
                auto turns = [](double degrees)
                { return static_cast<std::uint32_t>(static_cast<std::uint16_t>(std::lround(degrees * 65536.0 / 360.0))); };
                auto byte = [](double value) { return static_cast<std::uint32_t>(std::clamp(std::lround(value), 0L, 255L)); };
                record.extra[0] = turns(angles[1]) | (turns(angles[0]) << 16);
                record.extra[1] = byte(numberKey(entity, "yawrange")) | (byte(numberKey(entity, "pitchrange")) << 8) |
                                  (byte(numberKey(entity, "yawtolerance")) << 16) |
                                  (byte(numberKey(entity, "pitchtolerance")) << 24);
                double rate = numberKey(entity, "firerate");
                if (rate <= 0)
                    rate = 1;
                const int variant = cls == "func_tanklaser" ? kTankLaser
                                    : cls == "func_tankrocket" ? kTankRocket
                                    : cls == "func_tankmortar" ? kTankMortar
                                                               : kTankGun;
                int spread = static_cast<int>(numberKey(entity, "firespread"));
                if (spread < 0 || spread > 4)
                    spread = 0;
                record.extra[2] = static_cast<std::uint32_t>(std::clamp(std::lround(rate * 16), 1L, 65535L)) |
                                  (byte(numberKey(entity, "pitchrate")) << 16) |
                                  (static_cast<std::uint32_t>(std::clamp(static_cast<int>(numberKey(entity, "bullet")), 0, 3)) << 24) |
                                  (static_cast<std::uint32_t>(spread) << 26) | (static_cast<std::uint32_t>(variant) << 29);
                record.extra[3] = static_cast<std::uint32_t>(std::clamp(millis(numberKey(entity, "persistence")), 0, 65535));
                record.speed = fxFromDouble(numberKey(entity, "yawrate"));
                record.move[0] = fxFromDouble(numberKey(entity, "barrel"));
                record.move[1] = fxFromDouble(numberKey(entity, "barrely"));
                record.move[2] = fxFromDouble(numberKey(entity, "barrelz"));
                record.mins[0] = static_cast<std::int16_t>(std::clamp(numberKey(entity, "minRange"), 0.0, 32767.0));
                record.mins[1] = static_cast<std::int16_t>(std::clamp(numberKey(entity, "maxRange"), 0.0, 32767.0));
                record.mins[2] = static_cast<std::int16_t>(std::clamp(numberKey(entity, "iMagnitude"), 0.0, 32767.0));
                record.maxs[0] = static_cast<std::int16_t>((spawnflags & 0x3FFF) |
                                                           (numberKey(entity, "enemytype") != 0 ? kTankAllies : 0));
                record.damage = static_cast<std::uint16_t>(std::clamp(numberKey(entity, "bullet_damage"), 0.0, 65535.0));
                record.netName = nameId(entity.value("laserentity"));
                if (spawnflags & kTankActive)
                    record.flags |= kLogicStartOpen;
                // What it shows as it fires: its flash (light) and its smoke,
                // at its scale (none given: the sprite's own size).
                double scale = numberKey(entity, "spritescale");
                if (scale <= 0)
                    scale = 1;
                const std::uint16_t quarters = static_cast<std::uint16_t>(std::clamp(std::lround(scale * 4), 1L, 15L));
                auto packed = [&](std::uint16_t sprite)
                {
                    return static_cast<std::int16_t>(
                        static_cast<std::uint16_t>((sprite < kTankSpriteNone ? sprite : kTankSpriteNone) | (quarters << 12)));
                };
                record.maxs[1] = packed(spriteIndex(std::string(entity.value("spriteflash")), true));
                record.maxs[2] = packed(spriteIndex(std::string(entity.value("spritesmoke")), false));
            }
            else if (cls == "info_target" && named && nihilanthMap)
            {
                // A place the nihilanth goes by, or a pit worm's level
                // (LogicKind::Target).
                make = true;
                record.kind = static_cast<std::uint8_t>(LogicKind::Target);
                for (int a = 0; a < 3; ++a)
                    record.move[a] = fxFromDouble(origin[a]);
            }
            else if (cls == "monster_grunt_repel" || cls == "monster_grunt_ally_repel" || cls == "monster_medic_ally_repel" ||
                     cls == "monster_torch_ally_repel" || cls == "monster_assassin_repel")
            {
                // A soldier down a rope when told (LogicKind::Repel); his
                // actor's place is filled in with the actors -- none until
                // then, so that a rope whose soldier is left out sends
                // nobody down it, not whoever is first.
                make = true;
                record.kind = static_cast<std::uint8_t>(LogicKind::Repel);
                record.extra[0] = kRepelNobody;
                for (int a = 0; a < 3; ++a)
                    record.move[a] = fxFromDouble(origin[a]);
            }
            else if (cls == "monster_male_assassin" && numberKey(entity, "standgroundrange") != 0)
            {
                // A Black Ops who holds his place till his enemy comes this
                // near (LogicKind::StandGround); his actor's place filled in
                // with the actors, as a rope's.
                make = true;
                record.kind = static_cast<std::uint8_t>(LogicKind::StandGround);
                record.extra[0] = kRepelNobody;
                record.extra[1] = static_cast<std::uint32_t>(
                    fxFromDouble(std::clamp(numberKey(entity, "standgroundrange"), -32767.0, 32767.0)));
            }
            else if (cls == "info_bigmomma")
            {
                // A place on big momma's path (LogicKind::MommaNode).
                make = true;
                record.kind = static_cast<std::uint8_t>(LogicKind::MommaNode);
                for (int a = 0; a < 3; ++a)
                    record.move[a] = fxFromDouble(origin[a]);
                record.extra[0] = static_cast<std::uint32_t>(std::clamp(numberKey(entity, "health"), 0.0, 30000.0));
                record.extra[1] = static_cast<std::uint32_t>(std::clamp(numberKey(entity, "radius"), 0.0, 32767.0));
                record.waitMs = millis(numberKey(entity, "reachdelay"));
                record.extra[2] = nameId(entity.value("reachtarget"));
                record.extra[3] = hashOf(lowered(entity.value("reachsequence")));
                const std::uint32_t before = hashOf(lowered(entity.value("presequence")));
                record.damage = static_cast<std::uint16_t>(before);
                record.pad = static_cast<std::uint16_t>(before >> 16);
                record.mins[0] = static_cast<std::int16_t>(spawnflags & 3);
                double angles[3] = {0, 0, 0};
                if (!entity.vec3("angles", angles))
                    angles[1] = numberKey(entity, "angle");
                record.maxs[0] = static_cast<std::int16_t>(std::lround(angles[1] * 65536.0 / 360.0));
            }
            else if ((cls == "func_tankcontrols" || cls == "func_mortar_field") && model != nullptr)
            {
                // Volumes: where a player takes a gun's controls; and where
                // mortars fall on call.
                make = true;
                for (int a = 0; a < 3; ++a)
                {
                    record.mins[a] = static_cast<std::int16_t>(
                        std::clamp(std::floor(model->mins[a] + origin[a]), -32768.0, 32767.0));
                    record.maxs[a] = static_cast<std::int16_t>(
                        std::clamp(std::ceil(model->maxs[a] + origin[a]), -32768.0, 32767.0));
                }
                if (cls == "func_tankcontrols")
                {
                    record.kind = static_cast<std::uint8_t>(LogicKind::TankControls);
                }
                else
                {
                    record.kind = static_cast<std::uint8_t>(LogicKind::MortarField);
                    record.extra[0] = static_cast<std::uint32_t>(std::clamp(static_cast<int>(numberKey(entity, "m_iCount")), 0, 32));
                    record.extra[1] = static_cast<std::uint32_t>(std::clamp(numberKey(entity, "m_flSpread"), 0.0, 4096.0));
                    record.extra[2] = static_cast<std::uint32_t>(std::clamp(static_cast<int>(numberKey(entity, "m_fControl")), 0, 2));
                    record.extra[3] = static_cast<std::uint32_t>(nameId(entity.value("m_iszXController"))) |
                                      (static_cast<std::uint32_t>(nameId(entity.value("m_iszYController"))) << 16);
                }
            }
            else if (cls == "momentary_rot_button" && brushRecordOfEntity[e] >= 0)
            {
                // A wheel turned by hand: as a func_rot_button turns
                // (CMomentaryRotButton), and what it targets goes with it.
                make = true;
                record.kind = static_cast<std::uint8_t>(LogicKind::MomentaryButton);
                // (Flag 1: not to be used, only turned with the wheel that
                // moves the same thing: t0a0a's bridge.)
                if (spawnflags & 1)
                    record.flags |= kLogicTriggerOnly;
                record.extra[0] = (spawnflags & 64) ? kRoll : ((spawnflags & 128) ? kPitch : kYaw);
                turnedFrom(entity, record);
                double distance = numberKey(entity, "distance", 90);
                if (spawnflags & 2)
                    distance = -distance;
                record.move[0] = static_cast<fx>(std::lround(distance * 65536.0 / 360.0));
                double speed = numberKey(entity, "speed", 40);
                if (speed <= 0)
                    speed = 40;
                record.speed = static_cast<fx>(std::lround(speed * 65536.0 / 360.0));
                // (Flag 16: let go of, it goes back by itself, at its
                // "returnspeed" -- none, it stays.)
                const double back = numberKey(entity, "returnspeed");
                if ((spawnflags & 16) && back > 0)
                    record.move[1] = static_cast<fx>(std::lround(back * 65536.0 / 360.0));
                // (Decay's: what it fires, let go of once it is all the way
                // round. dy_dampen's three cranks: its end hangs on them.)
                if (activeGame == kGameDecay)
                    record.netName = nameId(entity.value("endlocktarget"));
            }
            else if (cls == "momentary_door" && brushRecordOfEntity[e] >= 0)
            {
                make = true;
                record.kind = static_cast<std::uint8_t>(LogicKind::MomentaryDoor);
                record.speed = fxFromDouble(numberKey(entity, "speed", 100));
                if (record.speed <= 0)
                    record.speed = fxFromInt(100);
                travel(numberKey(entity, "lip"));
            }
            else if (cls == "func_button")
            {
                make = true;
                record.kind = static_cast<std::uint8_t>(LogicKind::Button);
                record.speed = fxFromDouble(numberKey(entity, "speed", 40));
                if (record.speed <= 0)
                    record.speed = fxFromInt(40);
                // The game's own defaults when the map leaves these at 0.
                double wait = numberKey(entity, "wait");
                if (wait == 0)
                    wait = 1;
                record.waitMs = millis(wait);
                double lip = numberKey(entity, "lip");
                if (lip == 0)
                    lip = 4;
                if (!(spawnflags & kButtonDontMove))
                {
                    travel(lip);
                    // A button whose travel comes to nothing does not move.
                    const fx length = fxLength(record.move);
                    if (length < kFxOne)
                        record.move[0] = record.move[1] = record.move[2] = 0;
                }
                if (spawnflags & kButtonToggle)
                    record.flags |= kLogicToggle;
                if (spawnflags & kButtonTouchOnly)
                    record.flags |= kLogicTouch;
                // "health": a shot presses it, as a touch would (the game's
                // CBaseButton::TakeDamage). ofboot4's range has one, unseen,
                // in front of each target that falls.
                if (numberKey(entity, "health") > 0)
                    record.flags |= kLogicShotPresses;
            }
            else if (cls == "func_train" && model != nullptr)
            {
                make = true;
                record.kind = static_cast<std::uint8_t>(LogicKind::Train);
                // ("volume", as it is; 0.85 for none: CFuncTrain::Spawn.)
                record.pad = moverVolumeOf(numberKey(entity, "volume"), 0.85);
                record.speed = fxFromDouble(numberKey(entity, "speed", 100));
                if (record.speed <= 0)
                    record.speed = fxFromInt(100);
                // (None, or none said: two -- CFuncTrain::Spawn's.)
                const double dmg = numberKey(entity, "dmg");
                record.damage = static_cast<std::uint16_t>(std::clamp(dmg == 0 ? 2.0 : dmg, 0.0, 65535.0));
                // The point of the brush that visits each corner: its middle.
                for (int a = 0; a < 3; ++a)
                    record.move[a] =
                        fxFromDouble((double(model->mins[a]) + model->maxs[a]) / 2 + origin[a]);
                trainCorner = firstCorner(entity.value("target"));
                // Known by the same name in the next map (a lift that goes
                // from one map into the next): it crosses the level change.
                record.extra[3] = hashOf(entity.value("globalname"));
                // A train keeps the angles it is given (it is not a door,
                // for which "angle" is a way to go): built round an origin,
                // it is drawn turned about it. (pitch, yaw, roll.)
                double origin3[3];
                if (entity.vec3("origin", origin3))
                {
                    double angles[3] = {0, 0, 0};
                    if (!entity.vec3("angles", angles))
                        angles[1] = numberKey(entity, "angle");
                    // (Turned as any brush entity is, "angle" 90 a quarter
                    // turn to the left: the tram's door, c0a0e's and c5a1's,
                    // then has its outer face in line with the tram's side,
                    // and its first corner takes it out of the doorway.)
                    for (int a = 0; a < 3; ++a)
                        record.extra[a] = static_cast<std::uint16_t>(std::lround(angles[a] * 65536.0 / 360.0));
                }
            }
            else if (cls == "func_guntarget" && model != nullptr)
            {
                // A target on a path (its "target" the node it starts at):
                // hit while it rides, it takes "health" and then stops and
                // fires its "message". Flag 1: it rides from the start.
                make = true;
                record.kind = static_cast<std::uint8_t>(LogicKind::GunTarget);
                record.speed = fxFromDouble(numberKey(entity, "speed", 100));
                if (record.speed <= 0)
                    record.speed = fxFromInt(100);
                for (int a = 0; a < 3; ++a)
                    record.move[a] =
                        fxFromDouble((double(model->mins[a]) + model->maxs[a]) / 2 + origin[a]);
                trainCorner = firstCorner(entity.value("target"));
                record.extra[0] = static_cast<std::uint32_t>(std::max(1.0, numberKey(entity, "health", 1)));
                record.netName = nameId(entity.value("message"));
                if (spawnflags & 1)
                    record.flags |= kLogicStartOpen;
            }
            else if ((cls == "func_platrot" || cls == "func_plat") && brushRecordOfEntity[e] >= 0 && model != nullptr)
            {
                // A platform: from where it is built to `height` under it
                // (its own height, less a step, if it says none), turning
                // on the way if it is the kind that does.
                make = true;
                // ("volume", as it is; 0.85 for none: CFuncPlat::Setup.)
                record.pad = moverVolumeOf(numberKey(entity, "volume"), 0.85);
                record.kind = static_cast<std::uint8_t>(LogicKind::PlatRot);
                double height = numberKey(entity, "height");
                if (height == 0)
                    height = engineSize(*model, 2) - 8;
                record.move[2] = fxFromDouble(-height);
                double speed = numberKey(entity, "speed");
                record.speed = fxFromDouble(speed > 0 ? speed : 150);
                if (cls == "func_platrot")
                    record.extra[0] = static_cast<std::uint32_t>(
                        static_cast<std::int32_t>(std::lround(numberKey(entity, "rotation") * 65536.0 / 360.0)));
                if (spawnflags & 1)
                    record.flags |= kLogicToggle;
                // (With no name it waits at the far end to be stood on.)
                if (!named)
                    record.flags |= kLogicStartOpen;
            }
            else if ((cls == "light" || cls == "light_spot") && named)
            {
                // A light something switches: its style is the handle on
                // the light it gives (the level's LightPatch).
                const int style = static_cast<int>(numberKey(entity, "style"));
                if (style >= 32 && style < kLightStyles)
                {
                    make = true;
                    record.kind = static_cast<std::uint8_t>(LogicKind::Light);
                    record.extra[0] = static_cast<std::uint32_t>(style);
                    // How it shines while it is on (its "pattern": the
                    // game's letters, a to z, ten a second).
                    const std::string pattern(entity.value("pattern"));
                    if (!pattern.empty())
                        record.extra[1] = stringOffset(pattern);
                    if (spawnflags & 1)
                        record.flags |= kLogicStartOpen;
                }
            }
            else if (cls == "infodecal")
            {
                // A mark the map's makers put there: with a name, one that
                // appears when it is told to; without, one that is there
                // from the start. The nearest of the marks the card has to
                // the picture it names (and nothing, for the signs and
                // letters the card has not got).
                std::string picture(entity.value("texture"));
                for (char &c : picture)
                    c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                // The game's own pictures are themselves; the map's own --
                // its hand prints, pools, a wall's cracks and dents -- each a
                // picture of the map's sheet (from kDecalMapFirst), drawn as
                // the nearest of the game's if the sheet has no room
                // (Converter). Each as big as its picture is in decals.wad,
                // where a texel is a unit: these are that file's sizes.
                int which = -1, half = 12;
                for (int n = 0; n < kDecalCount; ++n)
                {
                    if (picture == kDecalNames[n])
                    {
                        which = n;
                        half = decalHalf(static_cast<std::uint8_t>(n));
                        if (std::find(out.markGameUsed.begin(), out.markGameUsed.end(), n) == out.markGameUsed.end())
                            out.markGameUsed.push_back(static_cast<std::uint8_t>(n));
                    }
                }
                int ownFallback = 0, ownSize = 0;
                if (which < 0 && markOwn(picture, ownFallback, ownSize))
                {
                    auto at = std::find(out.markNames.begin(), out.markNames.end(), picture);
                    if (at == out.markNames.end() && out.markNames.size() < kDecalMapMost)
                    {
                        out.markNames.push_back(picture);
                        out.markFallbacks.push_back(static_cast<std::uint8_t>(ownFallback));
                        at = out.markNames.end() - 1;
                    }
                    which = at != out.markNames.end() ? kDecalMapFirst + static_cast<int>(at - out.markNames.begin())
                                                       : ownFallback;
                    half = ownSize / 2;
                }
                std::uint16_t sign = kNoSprite;
                // Anything else -- a number, an arrow, a letter, a stain of
                // the map's own -- is its own picture, as one of the map's
                // sprites (its size is the sprite's).
                if (which < 0 && picture.size() > 1 && picture.size() < 16)
                {
                    sign = spriteIndex(std::string(kDecalSignPath) + picture + ".spr", false);
                    if (sign != kNoSprite)
                        which = kDecalSign, half = 0;
                }
                if (which >= 0 && !named)
                    record.flags |= kLogicStartOpen;
                if (which >= 0)
                {
                    make = true;
                    record.kind = static_cast<std::uint8_t>(LogicKind::Mark);
                    for (int a = 0; a < 3; ++a)
                        record.move[a] = fxFromDouble(origin[a]);
                    record.extra[0] = static_cast<std::uint32_t>(which);
                    record.extra[1] = static_cast<std::uint32_t>(half);
                    record.extra[2] = sign;
                    // A sign: the wall it is on, and how it lies there.
                    double normal[3];
                    std::uint8_t turn = 0;
                    if (which == kDecalSign && signWall(bsp, origin, normal, turn))
                    {
                        for (int a = 0; a < 3; ++a)
                            record.mins[a] = static_cast<std::int16_t>(std::lround(normal[a] * 16384.0));
                        record.extra[3] = 1u | static_cast<std::uint32_t>(turn) << 1;
                    }
                    // What the game lays it on, and how (MarkPieces).
                    if (decals != nullptr)
                        layMark(bsp, markOwnerList, brushRecordOfEntity, *decals, picture, origin,
                                which == kDecalSign, record, out, markLists[out.records.size()]);
                }
            }
            else if (cls == "func_pendulum" && brushRecordOfEntity[e] >= 0)
            {
                make = true;
                record.kind = static_cast<std::uint8_t>(LogicKind::Pendulum);
                record.extra[0] = (spawnflags & 64) ? kRoll : ((spawnflags & 128) ? kPitch : kYaw);
                record.move[0] = static_cast<fx>(std::lround(numberKey(entity, "distance", 90) * 65536.0 / 360.0));
                record.speed = static_cast<fx>(std::lround(std::max(1.0, numberKey(entity, "speed", 100)) * 65536.0 / 360.0));
                record.extra[1] = static_cast<std::uint32_t>(std::clamp(std::lround(numberKey(entity, "damp") * 1000), 0L, 1000000L));
                record.extra[2] = (spawnflags & 16) ? 1u : 0u; // (stopped, it goes back)
                if (spawnflags & 1)
                    record.flags |= kLogicStartOpen;
                // Turned as its "angles" say, and swung from there (CPendulum
                // keeps them as m_start): of0a0's door, hanging half open.
                {
                    double angles[3] = {0, 0, 0};
                    entity.vec3("angles", angles);
                    auto turns = [](double degrees)
                    { return static_cast<std::uint32_t>(static_cast<std::uint16_t>(std::lround(degrees * 65536.0 / 360.0))); };
                    record.move[1] = static_cast<fx>(turns(angles[kPitch]) | (turns(angles[kYaw]) << 16));
                    record.move[2] = static_cast<fx>(turns(angles[kRoll]));
                }
                // What it does to whoever it swings into (CPendulum::Touch).
                record.damage = static_cast<std::uint16_t>(std::clamp(numberKey(entity, "dmg"), 0.0, 65535.0));
            }
            else if (cls == "env_beverage")
            {
                make = true;
                record.kind = static_cast<std::uint8_t>(LogicKind::Beverage);
                for (int a = 0; a < 3; ++a)
                    record.move[a] = fxFromDouble(origin[a]);
                const double cans = numberKey(entity, "health");
                record.extra[0] = static_cast<std::uint32_t>(cans > 0 ? cans : 10);
                // (Which drink: a skin of can.mdl, or 6 for any of the six.)
                record.extra[2] = static_cast<std::uint32_t>(std::clamp(numberKey(entity, "skin"), 0.0, 6.0));
            }
            else if (cls == "env_funnel")
            {
                make = true;
                record.kind = static_cast<std::uint8_t>(LogicKind::Funnel);
                for (int a = 0; a < 3; ++a)
                    record.move[a] = fxFromDouble(origin[a]);
            }
            else if (cls == "func_tracktrain" && brushRecordOfEntity[e] >= 0)
            {
                make = true;
                record.kind = static_cast<std::uint8_t>(LogicKind::TrackTrain);
                // ("volume", a whole number of tenths; full for none.)
                record.pad = moverVolumeOf(std::trunc(numberKey(entity, "volume")) * 0.1, 1.0);
                double speed = numberKey(entity, "speed");
                if (speed == 0)
                    speed = 100;
                record.speed = fxFromDouble(speed);
                record.extra[0] = static_cast<std::uint32_t>(fxFromDouble(numberKey(entity, "wheels")));
                record.extra[1] = static_cast<std::uint32_t>(fxFromDouble(numberKey(entity, "height")));
                record.extra[2] = hashOf(entity.value("globalname"));
                record.extra[3] =
                    static_cast<std::uint32_t>(fxFromDouble(numberKey(entity, "startspeed")));
                if (spawnflags & 2)
                    record.flags |= kLogicSelfDriven;
                if (spawnflags & 4)
                    record.flags |= kLogicForwardOnly;
                // How hard it shoves what is in its way, and hurts it
                // (CFuncTrackTrain::Blocked).
                record.damage = static_cast<std::uint16_t>(std::clamp(numberKey(entity, "dmg"), 0.0, 65535.0));
                trainCorner = trackNode(entity.value("target"));
            }
            else if ((cls == "func_trackautochange" || cls == "func_trackchange") &&
                     brushRecordOfEntity[e] >= 0)
            {
                make = true;
                record.kind = static_cast<std::uint8_t>(LogicKind::TrackChange);
                double speed = numberKey(entity, "speed");
                if (speed <= 0)
                    speed = 150;
                record.speed = fxFromDouble(speed);
                // Its way down: "height", or with none its own height less 8.
                // One that only turns (16) stays where it is.
                const bool turnsOnly = (spawnflags & 16) != 0;
                double height = numberKey(entity, "height");
                if (height == 0 && model != nullptr)
                    height = engineSize(*model, 2) - 8;
                if (turnsOnly)
                    height = 0;
                record.move[2] = -fxFromDouble(height);
                const double rotation = numberKey(entity, "rotation");
                record.extra[0] = static_cast<std::uint32_t>(static_cast<std::int32_t>(
                    std::lround(rotation * 65536.0 / 360.0)));
                // How long the way takes: its length at its speed, or for one
                // that only turns, the turn at as many degrees a second. The
                // turn is spread over the same time. Kept as the share of the
                // way done in a millisecond, so play needs no division.
                const double seconds = (turnsOnly ? std::fabs(rotation) : std::fabs(height)) / speed;
                const double perMs = seconds > 0 ? double(kFractionOne) / (seconds * 1000.0) : double(kFractionOne);
                record.waitMs = static_cast<std::int32_t>(std::clamp(std::lround(perMs), 1L, long(kFractionOne)));
                if (spawnflags & 8)
                    record.flags |= kLogicStartOpen; // starts at the bottom
                if (cls == "func_trackautochange")
                    record.flags |= kLogicSelfDriven;
                // Its tracks: along each, from the node the map names, the
                // node nearest its middle seen from above -- where the train
                // stands on it. (c2a1's turntable names "track01", 800 units
                // out; its cart stops on track03, on the turntable: issue #21.)
                double middle[2] = {0, 0};
                if (model != nullptr)
                {
                    for (int a = 0; a < 2; ++a)
                        middle[a] = (model->mins[a] + model->maxs[a]) / 2 + origin[a];
                }
                auto nearestOn = [&](std::uint16_t first) -> std::uint16_t
                {
                    if (first == kNoCorner || model == nullptr)
                        return first;
                    std::uint16_t best = first;
                    double bestDistance = -1;
                    std::uint16_t node = first;
                    for (std::size_t steps = 0; node != kNoCorner && steps < out.corners.size(); ++steps)
                    {
                        const double dx = static_cast<double>(out.corners[node].pos[0]) / kFxOne - middle[0];
                        const double dy = static_cast<double>(out.corners[node].pos[1]) / kFxOne - middle[1];
                        const double distance = dx * dx + dy * dy;
                        if (bestDistance < 0 || distance < bestDistance)
                        {
                            bestDistance = distance;
                            best = node;
                        }
                        node = out.corners[node].next;
                        if (node == first)
                            break;
                    }
                    return best;
                };
                record.extra[1] = nearestOn(trackNode(entity.value("toptrack")));
                record.extra[2] = nearestOn(trackNode(entity.value("bottomtrack")));
                record.extra[3] = nameId(entity.value("train"));
            }
            else if (cls == "func_rotating" && brushRecordOfEntity[e] >= 0)
            {
                make = true;
                record.kind = static_cast<std::uint8_t>(LogicKind::Rotating);
                // ("Volume", in tenths; full for none. The game asks for it
                // with a capital: the maps' own "volume" is not read, and
                // their fans play at full.)
                record.pad = moverVolumeOf(numberKey(entity, "Volume") / 10.0, 1.0);
                // As for a door: flag 4 ("Z axis") is roll, 8 ("X axis") is
                // pitch, neither is a turn about the vertical.
                record.extra[0] = (spawnflags & 4) ? kRoll : ((spawnflags & 8) ? kPitch : kYaw);
                // Degrees a second, as turns * 65536. The game's comment says
                // "default 100" and its code does not: no speed is no spin.
                double speed = std::max(0.0, numberKey(entity, "speed"));
                if (spawnflags & 2)
                    speed = -speed;
                record.speed = static_cast<fx>(std::lround(speed * 65536.0 / 360.0));
                // "fanfriction" is the share of full speed gained or lost
                // each tenth of a second, in percent; 0 is all of it.
                double friction = numberKey(entity, "fanfriction") / 100.0;
                if (friction <= 0)
                    friction = 1;
                record.extra[1] = static_cast<std::uint32_t>(
                    std::max(1L, std::lround(std::fabs(speed) * friction * 65536.0 / 360.0)));
                if (spawnflags & 1)
                    record.flags |= kLogicStartOpen;
                if (spawnflags & 16)
                    record.flags |= kLogicToggle;
                // 32: it hurts whatever touches it, by how fast it turns
                // (SF_BRUSH_HURT, HurtTouch).
                if (spawnflags & 32)
                    record.flags |= kLogicTouch;
                record.damage = static_cast<std::uint16_t>(
                    std::clamp(numberKey(entity, "dmg"), 0.0, 65535.0));
            }
            else if ((cls == "func_breakable" || cls == "func_pushable") &&
                     brushRecordOfEntity[e] >= 0)
            {
                make = true;
                const bool box = cls == "func_pushable";
                record.kind =
                    static_cast<std::uint8_t>(box ? LogicKind::Pushable : LogicKind::Breakable);
                // "health" has no default: with none, the first blow does it.
                record.extra[0] = static_cast<std::uint32_t>(
                    std::clamp(std::lround(numberKey(entity, "health")), 0L, 1000000L));
                record.extra[1] = static_cast<std::uint32_t>(
                    std::clamp(std::lround(numberKey(entity, "material")), 0L, 9L));
                // (Glass that breaks, cracked by a fight: its marks' pictures
                // go in the map's sheet.)
                if (record.extra[1] == 0 && (!box || (spawnflags & 128)))
                    out.markGlass = true;
                if (box)
                {
                    // "friction" is how HARD it is to push: the fastest it
                    // goes is 400 less that.
                    const double friction = std::min(numberKey(entity, "friction"), 399.0);
                    record.extra[2] =
                        static_cast<std::uint32_t>(fxFromDouble(400.0 - std::max(0.0, friction)));
                    // It moves through the world as the player's standing
                    // hull or the crouched one, whichever is nearer its
                    // height: those are the hulls a map has.
                    const double height = model != nullptr ? double(model->maxs[2]) - model->mins[2] : 64;
                    record.extra[3] = height < 54 ? 1 : 0;
                    // How it floats: its buoyancy, by the area it sits on the
                    // water with (the game's CPushable::Spawn).
                    if (model != nullptr)
                        record.speed = fxFromDouble(std::max(0.0, numberKey(entity, "buoyancy")) *
                                                    (double(model->maxs[0]) - model->mins[0]) *
                                                    (double(model->maxs[1]) - model->mins[1]) * 0.0005);
                    if (spawnflags & 128)
                        record.flags |= kLogicBreaks;
                }
                else
                {
                    if (spawnflags & 1)
                        record.flags |= kLogicTriggerOnly;
                    if (spawnflags & 2)
                        record.flags |= kLogicTouch;
                    if (spawnflags & 4)
                        record.flags |= kLogicPressure;
                }
                if (spawnflags & 256)
                    record.flags |= kLogicInstant;
                // How it goes off when it breaks ("explodemagnitude": the
                // game's ExplosionSetMagnitude), and whether its pieces fly
                // the way the blow went -- only for "1" (the game's
                // KeyValue reads "directed" and then sets it back).
                record.damage = static_cast<std::uint16_t>(
                    std::clamp(std::lround(numberKey(entity, "explodemagnitude")), 0L, 65535L));
                if (entity.value("explosion") == "1")
                    record.flags |= kLogicDirected;
                // What it leaves when it breaks (an item kept where it is:
                // below, with the actors).
                if (const ItemClass *item = spawnObjectOf(entity))
                    record.pad = static_cast<std::uint16_t>(item->kind);
                // What its pieces are: the first of its models the map has
                // had cooked (breakGibRef).
                for (const std::string &file : breakGibFiles(entity))
                {
                    const auto found = std::find(models.begin(), models.end(), modelNameOf(file));
                    if (found == models.end())
                        continue;
                    record.extra[1] |= static_cast<std::uint32_t>(found - models.begin() + 1) << 16;
                    break;
                }
            }
            else if ((cls == "trigger_hurt" || cls == "trigger_geneworm_hit" || cls == "trigger_push" || cls == "trigger_teleport" ||
                      cls == "trigger_gravity" || cls == "trigger_xen_return") &&
                     model != nullptr &&
                     (!(spawnflags & (cls == "trigger_teleport" || cls == "trigger_xen_return" ? 2 : 0)) ||
                      (cls == "trigger_teleport" && (spawnflags & 1))))
            {
                // (Flag 2 on a teleport: not for the player. On a
                // trigger_push 2 is something else: it starts switched off.
                // A teleport with flag 1 is for the monsters too: c1a0e's
                // sends the slaves of the cascade away. A trigger_hurt with
                // flag 8 is the monsters' alone: below.)
                if (cls == "trigger_teleport")
                {
                    if (spawnflags & 1)
                        record.flags |= kLogicMonsters;
                    if (spawnflags & 2)
                        record.flags |= kLogicNoPlayer;
                }
                record.pad = shapedVolume(bsp, model);
                for (int a = 0; a < 3; ++a)
                {
                    record.mins[a] = static_cast<std::int16_t>(
                        std::clamp(std::floor(model->mins[a] + origin[a]), -32768.0, 32767.0));
                    record.maxs[a] = static_cast<std::int16_t>(
                        std::clamp(std::ceil(model->maxs[a] + origin[a]), -32768.0, 32767.0));
                }
                if (cls == "trigger_hurt" || cls == "trigger_geneworm_hit")
                {
                    make = true;
                    record.kind = static_cast<std::uint8_t>(LogicKind::TriggerHurt);
                    record.extra[0] = static_cast<std::uint32_t>(
                        static_cast<std::int32_t>(std::lround(numberKey(entity, "dmg"))));
                    // (What kind of hurt it is: the game's DMG_* bits. A map
                    // cooked before this has none, and its hurt shows no
                    // picture of its kind.)
                    record.extra[1] = static_cast<std::uint32_t>(std::lround(numberKey(entity, "damagetype")));
                    if (spawnflags & 2)
                        record.flags |= kLogicStartOpen; // starts off
                    // (The monsters' alone -- of3a2's at the foot of the shaft
                    // the scientist falls down -- and one whose target only
                    // the player sets off.)
                    if (spawnflags & 8)
                        record.flags |= kLogicNoPlayer;
                    if (spawnflags & 16)
                        record.flags |= kLogicNoMonsters;
                    // (Opposing Force's gene worm's claw: a blow every two
                    // seconds, by skill, the game's -- its flags as a
                    // trigger_hurt's.)
                    if (cls == "trigger_geneworm_hit")
                    {
                        record.extra[0] = 0;
                        record.extra[1] = kDmgCrush;
                        record.extra[2] = kGeneWormHit;
                        for (int level = kSkillEasy; level <= kSkillHard; ++level)
                            record.extra[2] |= static_cast<std::uint32_t>(
                                                   std::clamp(skillOpfor(level).genewormDmgHit, 0, 255))
                                               << (8 * (level - kSkillEasy));
                    }
                }
                else if (cls == "trigger_xen_return")
                {
                    // (Opposing Force's way back from Xen: the player's.)
                    make = true;
                    record.kind = static_cast<std::uint8_t>(LogicKind::XenReturn);
                }
                else if (cls == "trigger_gravity")
                {
                    // (The game's 0 is "as the world pulls".)
                    make = true;
                    record.kind = static_cast<std::uint8_t>(LogicKind::TriggerGravity);
                    const double gravity = numberKey(entity, "gravity");
                    record.extra[0] = static_cast<std::uint32_t>(
                        gravity > 0 ? std::clamp(std::lround(gravity * 100), 1L, 255L) : 100L);
                }
                else if (cls == "trigger_push")
                {
                    make = true;
                    record.kind = static_cast<std::uint8_t>(LogicKind::TriggerPush);
                    if (spawnflags & 2)
                        record.flags |= kLogicStartOpen; // starts off: something switches it on
                    if (spawnflags & 1)
                        record.flags |= kLogicFireOnce; // once, and gone
                    double direction[3];
                    moverDirection(entity, direction);
                    double speed = numberKey(entity, "speed");
                    if (speed == 0)
                        speed = 100;
                    for (int a = 0; a < 3; ++a)
                        record.move[a] = fxFromDouble(direction[a] * speed);
                }
                else
                {
                    // Where it sends them is another entity, found by name.
                    const std::string to(entity.value("target"));
                    for (const Entity &other : entities)
                    {
                        if (to.empty() || other.value("targetname") != to)
                            continue;
                        double at[3] = {0, 0, 0}, angles[3] = {0, 0, 0};
                        other.vec3("origin", at);
                        if (!other.vec3("angles", angles))
                            angles[1] = numberKey(other, "angle");
                        make = true;
                        record.kind = static_cast<std::uint8_t>(LogicKind::TriggerTeleport);
                        // The destination is where their FEET go: the middle
                        // of a standing player is 36 units above that.
                        record.move[0] = fxFromDouble(at[0]);
                        record.move[1] = fxFromDouble(at[1]);
                        record.move[2] = fxFromDouble(at[2] + 36);
                        record.extra[0] = static_cast<std::uint16_t>(
                            std::lround(angles[1] * 65536.0 / 360.0));
                        if (activeGame == kGameDecay)
                            record.extra[3] = decayFor(entity, false);
                        break;
                    }
                }
            }
            else if (cls == "func_wall_toggle")
            {
                make = true;
                record.kind = static_cast<std::uint8_t>(LogicKind::WallToggle);
            }
            else if (cls == "trigger_once" || cls == "trigger_multiple")
            {
                // A trigger that ignores the player is for a box that is
                // pushed into it (flag 4), or for the monsters (flag 1).
                if (model != nullptr && (!(spawnflags & kTriggerNoClients) || (spawnflags & 5)))
                {
                    make = true;
                    if (spawnflags & 4)
                        record.flags |= kLogicPushables;
                    if (spawnflags & 1)
                        record.flags |= kLogicMonsters;
                    if (spawnflags & kTriggerNoClients)
                        record.flags |= kLogicNoPlayer;
                    const bool once = cls == "trigger_once";
                    record.kind = static_cast<std::uint8_t>(once ? LogicKind::TriggerOnce
                                                                 : LogicKind::TriggerMultiple);
                    double wait = numberKey(entity, "wait");
                    if (wait == 0)
                        wait = 0.2;
                    record.waitMs = once ? -1 : millis(wait);
                    // (They Hunger's: what the player sets off writes its
                    // "message" on the screen, as an env_message does --
                    // its episodes' titles, its credits. Its id plus one.)
                    if (activeGame == kGameHunger && !entity.value("message").empty())
                        record.extra[3] = addMessage(std::string(entity.value("message")), 0) + 1;
                    if (activeGame == kGameDecay)
                        record.extra[3] = decayFor(entity, true);
                    for (int a = 0; a < 3; ++a)
                    {
                        record.mins[a] = static_cast<std::int16_t>(
                            std::clamp(std::floor(model->mins[a] + origin[a]), -32768.0, 32767.0));
                        record.maxs[a] = static_cast<std::int16_t>(
                            std::clamp(std::ceil(model->maxs[a] + origin[a]), -32768.0, 32767.0));
                    }
                }
            }
            else if (cls == "trigger_ctfgeneric" && model != nullptr)
            {
                // Capture the Flag's trigger of the map's own (op4cp_park's
                // points): its team, the points it gives that team, how it
                // fires ("triggerstate" 1 on, 2 toggle, else off), whether
                // it scores a player instead, and its wait (5 s if none).
                make = true;
                record.kind = static_cast<std::uint8_t>(LogicKind::CtfGeneric);
                record.extra[0] = static_cast<std::uint32_t>(std::clamp(static_cast<int>(numberKey(entity, "team_no")), 0, 2));
                record.extra[1] = static_cast<std::uint32_t>(std::clamp(std::lround(numberKey(entity, "team_score")), 0L, 255L));
                const int how = static_cast<int>(numberKey(entity, "triggerstate"));
                record.extra[2] = static_cast<std::uint32_t>(how == 1 ? kUseOn : (how == 2 ? kUseToggle : kUseOff));
                record.extra[3] = numberKey(entity, "score") != 0 ? 1 : 0;
                double wait = numberKey(entity, "trigger_delay");
                if (wait == 0)
                    wait = 5;
                record.waitMs = millis(wait);
                for (int a = 0; a < 3; ++a)
                {
                    record.mins[a] = static_cast<std::int16_t>(
                        std::clamp(std::floor(model->mins[a] + origin[a]), -32768.0, 32767.0));
                    record.maxs[a] = static_cast<std::int16_t>(
                        std::clamp(std::ceil(model->maxs[a] + origin[a]), -32768.0, 32767.0));
                }
            }
            else if (cls == "ctf_hudicon")
            {
                // Opposing Force's picture on the screen of the map's own
                // (op4cp_park's points): its slot, its colour, and the piece
                // of its sprite it shows -- a cell of the map's sheet, as the
                // 640 display has it at 0.4.
                make = true;
                record.kind = static_cast<std::uint8_t>(LogicKind::HudIcon);
                const long slot = std::lround(numberKey(entity, "icon_index"));
                record.extra[0] = static_cast<std::uint32_t>(slot >= 0 && slot < hldata::kHudIconSlots ? slot : hldata::kHudIconSlots);
                double rgb[3] = {0, 0, 0};
                entity.vec3("rendercolor", rgb);
                for (int k = 0; k < 3; ++k)
                    record.extra[1] |= static_cast<std::uint32_t>(std::clamp(std::lround(rgb[k]), 0L, 255L) >> 3) << (5 * k);
                HudIconPiece piece;
                for (const char c : entity.value("icon_name"))
                    piece.sprite += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                piece.left = static_cast<int>(std::clamp(std::lround(numberKey(entity, "icon_left")), 0L, 255L));
                piece.top = static_cast<int>(std::clamp(std::lround(numberKey(entity, "icon_top")), 0L, 255L));
                piece.width = static_cast<int>(std::clamp(std::lround(numberKey(entity, "icon_width")), 0L, 255L));
                piece.height = static_cast<int>(std::clamp(std::lround(numberKey(entity, "icon_height")), 0L, 255L));
                std::uint32_t cell = hldata::kHudIconNone;
                if (!piece.sprite.empty() && piece.width > 0 && piece.height > 0)
                {
                    const auto had = std::find(out.hudIcons.begin(), out.hudIcons.end(), piece);
                    if (had != out.hudIcons.end())
                        cell = static_cast<std::uint32_t>(had - out.hudIcons.begin());
                    else if (out.hudIcons.size() < static_cast<std::size_t>(hldata::kHudIconCells))
                    {
                        cell = static_cast<std::uint32_t>(out.hudIcons.size());
                        out.hudIcons.push_back(piece);
                    }
                }
                // (At 0.4, rounded, no bigger than a cell.)
                const int wide = std::min((piece.width * 2 + 2) / 5, hldata::kHudIconsWidth);
                const int high = std::min((piece.height * 2 + 2) / 5, hldata::kHudIconCellHeight);
                record.extra[2] = cell | static_cast<std::uint32_t>(wide) << 8 | static_cast<std::uint32_t>(high) << 16;
            }
            else if (cls == "func_ladder" && model != nullptr)
            {
                make = true;
                record.kind = static_cast<std::uint8_t>(LogicKind::Ladder);
                // (One that is not a box -- leaning, or turned -- keeps its
                // model: whether the player is on it is its hull's to say,
                // and which way it faces its own faces'.)
                record.pad = shapedVolume(bsp, model);
                for (int a = 0; a < 3; ++a)
                {
                    record.mins[a] = static_cast<std::int16_t>(
                        std::clamp(std::floor(model->mins[a] + origin[a]), -32768.0, 32767.0));
                    record.maxs[a] = static_cast<std::int16_t>(
                        std::clamp(std::ceil(model->maxs[a] + origin[a]), -32768.0, 32767.0));
                }
            }
            else if (cls == "func_friction" && model != nullptr)
            {
                // (Its "modifier": the percent of the world's friction the
                // ground has in it.)
                make = true;
                record.kind = static_cast<std::uint8_t>(LogicKind::Friction);
                record.pad = shapedVolume(bsp, model);
                record.extra[0] = static_cast<std::uint32_t>(
                    std::clamp(std::lround(numberKey(entity, "modifier", 100)), 0L, 100L));
                for (int a = 0; a < 3; ++a)
                {
                    record.mins[a] = static_cast<std::int16_t>(
                        std::clamp(std::floor(model->mins[a] + origin[a]), -32768.0, 32767.0));
                    record.maxs[a] = static_cast<std::int16_t>(
                        std::clamp(std::ceil(model->maxs[a] + origin[a]), -32768.0, 32767.0));
                }
            }
            else if (cls == "trigger_changelevel" && !entity.value("map").empty())
            {
                make = true;
                record.kind = static_cast<std::uint8_t>(LogicKind::ChangeLevel);
                record.extra[0] = stringOffset(entity.value("map"));
                record.extra[1] = hashOf(entity.value("landmark"));
                record.extra[2] = hashOf(entity.value("changetarget"));
                record.extra[3] =
                    static_cast<std::uint32_t>(std::max(0, millis(numberKey(entity, "changedelay"))));
                // Flag 2: only when fired by name. Otherwise walking in does
                // it, name or no name.
                if (!(spawnflags & 2) && model != nullptr)
                    record.flags |= kLogicTouch;
                if (model != nullptr)
                {
                    for (int a = 0; a < 3; ++a)
                    {
                        record.mins[a] = static_cast<std::int16_t>(
                            std::clamp(std::floor(model->mins[a] + origin[a]), -32768.0, 32767.0));
                        record.maxs[a] = static_cast<std::int16_t>(
                            std::clamp(std::ceil(model->maxs[a] + origin[a]), -32768.0, 32767.0));
                    }
                }
            }
            else if (cls == "trigger_transition" && model != nullptr && !entity.value("targetname").empty())
            {
                // Where the player has to be for the way out by the landmark
                // of its name to work (LogicKind::Transition).
                make = true;
                record.kind = static_cast<std::uint8_t>(LogicKind::Transition);
                record.extra[0] = hashOf(entity.value("targetname"));
                for (int a = 0; a < 3; ++a)
                {
                    record.mins[a] = static_cast<std::int16_t>(
                        std::clamp(std::floor(model->mins[a] + origin[a]), -32768.0, 32767.0));
                    record.maxs[a] = static_cast<std::int16_t>(
                        std::clamp(std::ceil(model->maxs[a] + origin[a]), -32768.0, 32767.0));
                }
            }
            else if (cls == "trigger_counter")
            {
                make = true;
                record.kind = static_cast<std::uint8_t>(LogicKind::Counter);
                const double count = numberKey(entity, "count");
                record.extra[0] = static_cast<std::uint32_t>(count >= 1 ? std::lround(count) : 2);
            }
            else if (cls == "game_counter")
            {
                make = true;
                record.kind = static_cast<std::uint8_t>(LogicKind::GameCounter);
                record.extra[0] = static_cast<std::uint32_t>(static_cast<std::int32_t>(std::lround(numberKey(entity, "health"))));
                record.extra[1] = static_cast<std::uint32_t>(static_cast<std::int32_t>(std::lround(numberKey(entity, "frags"))));
                record.extra[2] = static_cast<std::uint32_t>(spawnflags & 3);
            }
            else if (cls == "game_counter_set")
            {
                make = true;
                record.kind = static_cast<std::uint8_t>(LogicKind::GameCounterSet);
                record.extra[0] = static_cast<std::uint32_t>(static_cast<std::int32_t>(std::lround(numberKey(entity, "frags"))));
                record.extra[2] = static_cast<std::uint32_t>(spawnflags & 1);
            }
            else if (cls == "game_player_equip")
            {
                // Each key it does not know for itself is a thing to give,
                // its value how many (one at least). (The long jump stands
                // in as a battery, as one lying about does.)
                make = true;
                record.kind = static_cast<std::uint8_t>(LogicKind::PlayerEquip);
                record.extra[0] = static_cast<std::uint32_t>(spawnflags & 1);
                // (Decay's last mission: its players are alien slaves.)
                record.extra[2] = slaveCoop(entities) ? 1 : 0;
                // A team's: its master a game_team_master, whose teamindex
                // (0, 1) is the team less one.
                const std::string master(entity.value("master"));
                for (const Entity &other : entities)
                {
                    if (master.empty() || lowered(other.className()) != "game_team_master" ||
                        other.value("targetname") != master || other.value("teamindex").empty())
                        continue;
                    const long index = std::lround(numberKey(other, "teamindex"));
                    if (index == 0 || index == 1)
                        record.extra[1] = static_cast<std::uint32_t>(index + 1);
                }
                std::vector<LogicAux> &list = equipLists[out.records.size()];
                for (const auto &keyValue : entity.pairs)
                {
                    const std::string key = lowered(keyValue.first);
                    const ItemKind item = key == "item_longjump" ? ItemKind::LongJump : itemOfName(key.c_str());
                    if (item == ItemKind::None)
                        continue;
                    const long count = std::lround(std::atof(keyValue.second.c_str()));
                    list.push_back(LogicAux{0, static_cast<std::uint16_t>(item),
                                            static_cast<std::uint32_t>(count < 1 ? 1 : (count > 20 ? 20 : count))});
                }
            }
            else if (cls == "env_warpball")
            {
                // (Blue Shift's: its sprites and its sound the game's own.)
                const std::uint16_t flare = spriteIndex("sprites/xflare1.spr", true);
                const std::uint16_t glow = spriteIndex("sprites/fexplo1.spr", true);
                if (flare != kNoSprite && glow != kNoSprite)
                {
                    make = true;
                    record.kind = static_cast<std::uint8_t>(LogicKind::WarpBall);
                    for (int a = 0; a < 3; ++a)
                        record.move[a] = fxFromDouble(origin[a]);
                    record.netName = nameId(entity.value("warp_target"));
                    record.extra[0] = flare | static_cast<std::uint32_t>(glow) << 16;
                    record.extra[1] = static_cast<std::uint32_t>(std::max(0, millis(numberKey(entity, "damage_delay"))));
                    // (Decay's hurts nobody: what comes out of it stands there.)
                    record.extra[2] = madeForPs2() ? 4u : static_cast<std::uint32_t>(spawnflags & 3);
                    record.maxs[0] = static_cast<std::int16_t>(
                        std::clamp(std::lround(numberKey(entity, "radius", 256)), 16L, 4096L));
                }
            }
            else if (madeForPs2() && cls == "trigger_random")
            {
                // One of <target>0, <target>1 ... by chance.
                const std::string stem(entity.value("target"));
                const long range = std::clamp(std::lround(numberKey(entity, "randomrange")), 0L, 64L);
                if (!stem.empty() && range > 0)
                {
                    make = true;
                    record.kind = static_cast<std::uint8_t>(LogicKind::TriggerRandom);
                    for (long n = 0; n < range; ++n)
                        ownLists[out.records.size()].push_back(LogicAux{nameId(stem + std::to_string(n)), 0, 0});
                }
            }
            else if (cls == "_hitcounter")
            {
                make = true;
                record.kind = static_cast<std::uint8_t>(LogicKind::HitCounter);
                record.extra[0] = static_cast<std::uint32_t>(std::clamp(std::lround(numberKey(entity, "count", 1)), 1L, 1000L));
                record.extra[1] = nameId(entity.value("_missed"));
            }
            else if (activeGame == kGameDecay && cls == "trigger_bit")
            {
                // (The mod's says which bit, from one; the disc's is the bit.)
                const long bit = std::lround(numberKey(entity, "skin"));
                if (bit >= 1 && bit <= 32)
                {
                    make = true;
                    record.kind = static_cast<std::uint8_t>(LogicKind::TriggerBit);
                    record.extra[0] = activeEdition == kEditionPs2 ? static_cast<std::uint32_t>(bit) : 1u << (bit - 1);
                }
            }
            else if (activeGame == kGameDecay && cls == "trigger_bit_counter")
            {
                make = true;
                record.kind = static_cast<std::uint8_t>(LogicKind::BitCounter);
                record.extra[0] = static_cast<std::uint32_t>(std::lround(numberKey(entity, "skin")));
                record.extra[1] = static_cast<std::uint32_t>(std::lround(numberKey(entity, "triggermask")));
            }
            else if (madeForPs2() && cls == "item_eyescanner")
            {
                make = true;
                record.kind = static_cast<std::uint8_t>(LogicKind::EyeScanner);
                record.extra[0] = nameId(entity.value("unlocked_target"));
                record.extra[1] = nameId(entity.value("locked_target"));
                record.extra[2] = nameId(entity.value("unlockersname"));
                // (The disc's own: units::eyeUse.)
                if (activeEdition == kEditionPs2)
                {
                    record.waitMs = std::clamp(millis(numberKey(entity, "reset_delay", 2.5)) / kEyeScanBlinkMs, 1, 200);
                    record.extra[2] = spawnflags & 1;
                }
                // (The disc's stands on its place; the PC mod's is round it.)
                if (activeEdition == kEditionPs2)
                    modelBox(record, 13, 28, 72);
                else
                    modelBox(record, 13, -15, 22);
            }
            else if (activeGame == kGameDecay && cls == "_modeltrain")
            {
                double to[3] = {0, 0, 0}, length = 0;
                std::sscanf(std::string(entity.value("_to")).c_str(), "%lf %lf %lf", &to[0], &to[1], &to[2]);
                for (int a = 0; a < 3; ++a)
                {
                    length += (to[a] - origin[a]) * (to[a] - origin[a]);
                    record.move[a] = fxFromDouble(origin[a]);
                    record.mins[a] = static_cast<std::int16_t>(std::clamp(std::lround(to[a]), -32768L, 32767L));
                }
                make = true;
                record.kind = static_cast<std::uint8_t>(LogicKind::ModelTrain);
                record.waitMs = static_cast<std::int32_t>(
                    std::clamp(std::sqrt(length) * 1000 / std::max(1.0, numberKey(entity, "speed")), 1.0, 600000.0));
                record.extra[0] = nameId(entity.value("_out"));
                record.extra[1] = nameId(entity.value("_back"));
                record.extra[2] = static_cast<std::uint32_t>(0xFFFFFFFFu / static_cast<std::uint32_t>(record.waitMs));
            }
            else if (activeGame == kGameDecay &&
                     (cls == "env_mirroredlaser" || cls == "env_lasermirror" || cls == "item_slave_collar"))
            {
                // The laser that mirrors turn, a mirror of it; the machine
                // that zaps a collar: each at a place, facing a way.
                make = true;
                double angles[3] = {0, 0, 0};
                entity.vec3("angles", angles);
                const double pitch = angles[0] * 3.14159265358979323846 / 180, yaw = angles[1] * 3.14159265358979323846 / 180;
                const double way[3] = {std::cos(pitch) * std::cos(yaw), std::cos(pitch) * std::sin(yaw), -std::sin(pitch)};
                for (int a = 0; a < 3; ++a)
                {
                    record.move[a] = fxFromDouble(origin[a]);
                    record.mins[a] = static_cast<std::int16_t>(std::lround(way[a] * 16384));
                }
                if (cls == "item_slave_collar")
                {
                    record.kind = static_cast<std::uint8_t>(LogicKind::SlaveCollar);
                    if (spawnflags & 1)
                        record.flags |= kLogicStartOpen;
                    // (Where its model has its two ends, which it stands
                    // still with: collar_test.mdl's first two attachments.)
                    static constexpr double kEnds[2][3] = {{-26.5, -5.6, 71.6}, {34.2, -7.9, 76}};
                    for (int n = 0; n < 6; ++n)
                    {
                        const double *end = kEnds[n / 3];
                        const double turned[3] = {end[0] * std::cos(yaw) - end[1] * std::sin(yaw),
                                                  end[0] * std::sin(yaw) + end[1] * std::cos(yaw), end[2]};
                        const long at = std::clamp(std::lround(origin[n % 3] + turned[n % 3]), -32768L, 32767L);
                        record.extra[n / 2] |= static_cast<std::uint32_t>(static_cast<std::uint16_t>(at)) << (n % 2 * 16);
                    }
                }
                else
                {
                    record.kind = static_cast<std::uint8_t>(cls == "env_lasermirror" ? LogicKind::LaserMirror
                                                                                     : LogicKind::MirroredLaser);
                    const long reach = std::lround(numberKey(entity, "searchdistance"));
                    record.extra[0] = static_cast<std::uint32_t>(std::clamp(reach == 0 ? 1024L : reach, 1L, 8192L));
                }
                if (cls == "env_lasermirror")
                {
                    const long when = std::lround(numberKey(entity, "useglobalstatewhen"));
                    record.flags |= kLogicStartOpen | ((spawnflags & 2) ? kLogicFireOnce : 0);
                    if (when >= 0 && !entity.value("globalstate").empty())
                        record.extra[1] = static_cast<std::uint32_t>(std::min(when, 2L) + 1);
                    record.extra[2] = nameId(entity.value("snoozed_target"));
                    record.extra[3] = static_cast<std::uint32_t>(spawnflags & 1);
                }
                else
                    record.netName = nameId(entity.value("_beams"));
            }
            else if (activeGame == kGameDecay && cls == "info_emittertarget")
            {
                make = true;
                record.kind = static_cast<std::uint8_t>(LogicKind::EmitterTarget);
                for (int a = 0; a < 3; ++a)
                    record.move[a] = fxFromDouble(origin[a]);
            }
            else if (activeGame == kGameDecay && cls == "_lasercolour")
            {
                make = true;
                record.kind = static_cast<std::uint8_t>(LogicKind::LaserColour);
                double rgb[3] = {255, 255, 255};
                entity.vec3("rendercolor", rgb);
                for (int k = 0; k < 3; ++k)
                    record.extra[0] |= static_cast<std::uint32_t>(std::clamp(std::lround(rgb[k]), 0L, 255L) >> 3) << (5 * k);
            }
            else if (activeGame == kGameDecay && cls == "trigger_enddecay")
            {
                // The end of a mission: walked into (flag 1: only used). Its
                // marks are for the wounds, the kills and the aim, each the
                // least there is for an A, a B and a C (HlLevel.hpp).
                make = true;
                record.kind = static_cast<std::uint8_t>(LogicKind::MissionEnd);
                if (model != nullptr && !(spawnflags & 1))
                {
                    record.flags |= kLogicTouch;
                    record.pad = shapedVolume(bsp, model);
                    for (int a = 0; a < 3; ++a)
                    {
                        record.mins[a] = static_cast<std::int16_t>(
                            std::clamp(std::floor(model->mins[a] + origin[a]), -32768.0, 32767.0));
                        record.maxs[a] = static_cast<std::int16_t>(
                            std::clamp(std::ceil(model->maxs[a] + origin[a]), -32768.0, 32767.0));
                    }
                }
                record.extra[0] = static_cast<std::uint32_t>(std::max(0, millis(numberKey(entity, "duration"))));
                const std::string said(entity.value("message"));
                record.extra[1] = said.empty() ? 0xFFFFFFFFu : addMessage(said, 0);
                // (The PC version's Uplink has the ends for either of them
                // dead marked as a success, as its own end is.)
                const bool firstDead = entity.value("targetname") == "decay_player1_dead";
                const bool secondDead = entity.value("targetname") == "decay_player2_dead";
                record.extra[2] = (numberKey(entity, "success") != 0 && !firstDead && !secondDead ? kMissionWon : 0u) |
                                  ((spawnflags & 2) ? kMissionStays : 0u) | (firstDead ? kMissionFirstDead : 0u) |
                                  (secondDead ? kMissionSecondDead : 0u);
                for (const char *mark : {"wounds", "kills", "accuracy"})
                {
                    std::uint32_t packed = 0;
                    for (int grade = 0; grade < 3; ++grade)
                        packed |= static_cast<std::uint32_t>(std::clamp(
                                      std::lround(numberKey(entity, (mark + std::string(1, "abc"[grade])).c_str())), 0L, 1023L))
                                  << (10 * grade);
                    ownLists[out.records.size()].push_back(LogicAux{0, 0, packed});
                }
            }
            else if (cls == "trigger_playerfreeze")
            {
                make = true;
                record.kind = static_cast<std::uint8_t>(LogicKind::PlayerFreeze);
            }
            else if (cls == "trigger_changetarget")
            {
                make = true;
                record.kind = static_cast<std::uint8_t>(LogicKind::ChangeTarget);
                record.extra[0] = nameId(entity.value("m_iszNewTarget"));
                // A path_corner's next, changed: the new one is the corner's
                // branch, and this switches it onto that or back. (A corner
                // given two new ways keeps the first: it has one branch.)
                const auto corner = cornerOfName.find(std::string(entity.value("target")));
                const auto onto = cornerOfName.find(std::string(entity.value("m_iszNewTarget")));
                if (corner != cornerOfName.end() && onto != cornerOfName.end())
                {
                    PathCorner &changed = out.corners[corner->second];
                    if (onto->second == changed.next)
                        record.extra[1] = corner->second + 1u;
                    else if (changed.alt == kNoCorner || changed.alt == onto->second)
                    {
                        changed.alt = onto->second;
                        record.extra[1] = corner->second + 1u;
                        record.extra[2] = 1;
                    }
                }
            }
            else if (cls == "player_weaponstrip")
            {
                make = true;
                record.kind = static_cast<std::uint8_t>(LogicKind::WeaponStrip);
            }
            else if (cls == "player_loadsaved")
            {
                // The screen goes as dark as it says (the game's renderamt,
                // over "duration", held), and "loadtime" after, the last save.
                make = true;
                record.kind = static_cast<std::uint8_t>(LogicKind::LoadSaved);
                record.extra[0] = static_cast<std::uint32_t>(std::max(0, millis(numberKey(entity, "duration", 2))));
                record.extra[1] = static_cast<std::uint32_t>(std::max(0, millis(numberKey(entity, "loadtime"))));
                record.extra[2] = static_cast<std::uint32_t>(std::clamp(numberKey(entity, "renderamt", 255), 0.0, 255.0));
                const std::string said(entity.value("message"));
                record.extra[3] = said.empty() ? 0xFFFFFFFFu : addMessage(said, 0);
            }
            else if (cls == "trigger_endsection")
            {
                // Walked into (flag 1: only used), or used: the game is over,
                // as far as this part of it goes.
                make = true;
                record.kind = static_cast<std::uint8_t>(LogicKind::EndSection);
                if (model != nullptr && !(spawnflags & 1))
                {
                    record.flags |= kLogicTouch;
                    for (int a = 0; a < 3; ++a)
                    {
                        record.mins[a] = static_cast<std::int16_t>(
                            std::clamp(std::floor(model->mins[a] + origin[a]), -32768.0, 32767.0));
                        record.maxs[a] = static_cast<std::int16_t>(
                            std::clamp(std::ceil(model->maxs[a] + origin[a]), -32768.0, 32767.0));
                    }
                }
            }
            else if (cls == "trigger_monsterjump" && model != nullptr)
            {
                // The game throws at 200 along its angle and 150 up, whatever
                // the map says. Named, it waits to be switched on.
                make = true;
                record.kind = static_cast<std::uint8_t>(LogicKind::MonsterJump);
                double direction[3];
                moverDirection(entity, direction);
                for (int a = 0; a < 3; ++a)
                    record.move[a] = fxFromDouble(direction[a] * 200 + (a == 2 ? 150 : 0));
                if (named)
                    record.flags |= kLogicStartOpen;
                for (int a = 0; a < 3; ++a)
                {
                    record.mins[a] = static_cast<std::int16_t>(
                        std::clamp(std::floor(model->mins[a] + origin[a]), -32768.0, 32767.0));
                    record.maxs[a] = static_cast<std::int16_t>(
                        std::clamp(std::ceil(model->maxs[a] + origin[a]), -32768.0, 32767.0));
                }
            }
            else if (cls == "trigger_camera")
            {
                make = true;
                record.kind = static_cast<std::uint8_t>(LogicKind::Camera);
                for (int a = 0; a < 3; ++a)
                    record.move[a] = fxFromDouble(origin[a]);
                record.extra[0] = static_cast<std::uint32_t>(spawnflags & 7);
                double angles[3];
                entityAngles(entity, angles);
                // Its yaw, and (format 82) its pitch above -- up positive, the
                // map's is down -- that it starts from and turns from towards
                // what it looks at (extra[2] bit 0: it turns, as the game's).
                record.extra[1] = static_cast<std::uint32_t>(turnsFromDegrees(angles[1])) |
                                  static_cast<std::uint32_t>(turnsFromDegrees(-angles[0])) << 16;
                record.extra[2] = 1;
                // What it looks at, if that is a place and nothing more (an
                // info_target: Blue Shift's monitors): where it is, in
                // `mins`, with extra[2] bit 1. (Anything that moves is
                // looked for by name as it goes: placeOfName.)
                const std::string_view looks = entity.value("target");
                for (const Entity &other : entities)
                {
                    if (looks.empty() || other.value("targetname") != looks)
                        continue;
                    const std::string kind = lowered(other.className());
                    double point[3];
                    if ((kind == "info_target" || kind == "info_null" || kind == "info_landmark" ||
                         kind == "path_corner" || kind == "path_track") &&
                        other.vec3("origin", point))
                    {
                        for (int a = 0; a < 3; ++a)
                            record.mins[a] = static_cast<std::int16_t>(std::lround(point[a]));
                        record.extra[2] |= 2;
                    }
                    break;
                }
                // A security monitor's: the map has the scan lines of one
                // (sprites/interlace.spr, Blue Shift's) hung just in front of
                // it -- extra[2] bit 2, and the picture is a monitor's
                // (Game: the lines torn and shaken). A cut-scene's camera
                // has none.
                for (const Entity &other : entities)
                {
                    double point[3];
                    if (lowered(other.className()) != "env_sprite" || !other.vec3("origin", point))
                        continue;
                    const std::string sprite = lowered(other.value("model"));
                    if (sprite.size() < 13 || sprite.compare(sprite.size() - 13, 13, "interlace.spr") != 0)
                        continue;
                    const double d[3] = {point[0] - origin[0], point[1] - origin[1], point[2] - origin[2]};
                    if (d[0] * d[0] + d[1] * d[1] + d[2] * d[2] < 96.0 * 96.0)
                        record.extra[2] |= 4;
                }
                record.waitMs = std::max(0, millis(numberKey(entity, "wait")));
                // (Format 142) One that moves: along the path corners from
                // the one "moveto" names, in extra[2]'s top half (+ 1); at
                // `speed` to begin with, each corner's own after, sped up
                // and slowed at extra[3]'s rates (500 a second each where
                // the map gives none, as the game's).
                const auto path = cornerOfName.find(std::string(entity.value("moveto")));
                if (path != cornerOfName.end())
                {
                    record.extra[2] |= static_cast<std::uint32_t>(path->second + 1) << 16;
                    record.speed = fxFromDouble(std::max(0.0, numberKey(entity, "speed")));
                    const auto rate = [&](const char *key) {
                        const double v = numberKey(entity, key);
                        return static_cast<std::uint32_t>(v > 0 ? std::min(v, 65535.0) : 500.0);
                    };
                    record.extra[3] = rate("acceleration") | rate("deceleration") << 16;
                }
            }
            else if (cls == "speaker")
            {
                // The announcements: a group of the game's sentences by its
                // number ("preset"), or the map's own ("message": a group, or
                // one sentence after a '!').
                static const char *const kPresets[] = {"C1A0_", "C1A1_", "C1A2_", "C1A3_", "C1A4_", "C2A1_",
                                                       "C2A2_", "C2A3_", "C2A4_", "C2A5_", "C3A1_", "C3A2_"};
                const int preset = static_cast<int>(numberKey(entity, "preset"));
                std::string group = preset >= 1 && preset <= 12 ? kPresets[preset - 1]
                                                                 : std::string(entity.value("message"));
                if (!group.empty() && group[0] == '!')
                {
                    const int one = sentenceIndex(group.substr(1));
                    if (one >= 0)
                        speakerLines.push_back(static_cast<std::uint16_t>(one));
                }
                else
                {
                    for (int n = 0, misses = 0; n < 64 && misses < 3 && !group.empty(); ++n)
                    {
                        const int line = sentenceIndex(group + std::to_string(n));
                        misses = line < 0 ? misses + 1 : 0;
                        if (line >= 0)
                            speakerLines.push_back(static_cast<std::uint16_t>(line));
                    }
                }
                if (!speakerLines.empty())
                {
                    make = true;
                    record.kind = static_cast<std::uint8_t>(LogicKind::Speaker);
                    for (int a = 0; a < 3; ++a)
                        record.move[a] = fxFromDouble(origin[a]);
                    // (Its "health" is how loud, in tenths.)
                    record.extra[0] = static_cast<std::uint32_t>(
                        std::clamp(std::lround(numberKey(entity, "health", 10) * 0.1 * 127), 1L, 127L));
                    if (!(spawnflags & 1))
                        record.flags |= kLogicStartOpen;
                }
            }
            else if (cls == "button_target")
            {
                make = true;
                record.kind = static_cast<std::uint8_t>(LogicKind::ButtonTarget);
                if (spawnflags & 1)
                    record.flags |= kLogicUseOnly;
                if (spawnflags & 2)
                    record.flags |= kLogicStartOpen;
            }
            else if (cls == "env_blood")
            {
                make = true;
                record.kind = static_cast<std::uint8_t>(LogicKind::Blood);
                for (int a = 0; a < 3; ++a)
                    record.move[a] = fxFromDouble(origin[a]);
                record.extra[0] = numberKey(entity, "color") != 0 ? 1 : 0;
                record.extra[1] = static_cast<std::uint32_t>(std::clamp(numberKey(entity, "amount", 100), 0.0, 10000.0));
                record.extra[2] = static_cast<std::uint32_t>(spawnflags & 0xF);
                double angles[3];
                entityAngles(entity, angles);
                record.extra[3] = turnsFromDegrees(angles[1]) | (turnsFromDegrees(angles[0]) << 16);
            }
            else if (cls == "trigger_autosave" && model != nullptr)
            {
                make = true;
                record.kind = static_cast<std::uint8_t>(LogicKind::AutoSave);
                for (int a = 0; a < 3; ++a)
                {
                    record.mins[a] = static_cast<std::int16_t>(
                        std::clamp(std::floor(model->mins[a] + origin[a]), -32768.0, 32767.0));
                    record.maxs[a] = static_cast<std::int16_t>(
                        std::clamp(std::ceil(model->maxs[a] + origin[a]), -32768.0, 32767.0));
                }
            }
            else if (cls == "env_global" && !entity.value("globalstate").empty())
            {
                make = true;
                record.kind = static_cast<std::uint8_t>(LogicKind::EnvGlobal);
                record.extra[0] = hashOf(entity.value("globalstate"));
                record.extra[1] = static_cast<std::uint32_t>(
                    std::clamp(numberKey(entity, "triggermode"), 0.0, 3.0));
                record.extra[2] = static_cast<std::uint32_t>(
                    std::clamp(numberKey(entity, "initialstate"), 0.0, 2.0));
                if (spawnflags & 1)
                    record.flags |= kLogicStartOpen;
            }
            else if (cls == "trigger_auto" || cls == "trigger_relay")
            {
                make = true;
                const bool automatic = cls == "trigger_auto";
                record.kind = static_cast<std::uint8_t>(automatic ? LogicKind::TriggerAuto
                                                                  : LogicKind::TriggerRelay);
                // "triggerstate": 0 off, 1 on, 2 toggle.
                const int state = static_cast<int>(numberKey(entity, "triggerstate"));
                record.useType = state == 0 ? kUseOff : (state == 1 ? kUseOn : kUseToggle);
                // (Only some of the disc's doors heed what they are told, by a
                // flag of their own: the rest just go. The mod's, which are
                // what logicUse knows, all heed it.)
                constexpr int kDoorHeeds = 65536;
                if (activeGame == kGameDecay && activeEdition == kEditionPs2 && !entity.value("target").empty())
                    for (const Entity &other : entities)
                        if (lowered(other.className()).rfind("func_door", 0) == 0 && other.value("targetname") == entity.value("target") &&
                            (static_cast<int>(numberKey(other, "spawnflags")) & kDoorHeeds) == 0)
                            record.useType = kUseToggle;
                // (Both remove themselves on "1": for a trigger_auto that
                // is only what a map come back to remembers.)
                if (spawnflags & kRelayFireOnce)
                    record.flags |= kLogicFireOnce;
            }
            else if (isScript(cls))
            {
                make = true;
                record.kind = static_cast<std::uint8_t>(LogicKind::Script);
                const std::string who = lowered(entity.value("m_iszEntity"));
                // An actor by name -- or, if nothing is called that, the
                // nearest actor of that class.
                bool byName = false;
                for (const Entity &other : entities)
                    byName = byName || (!who.empty() && lowered(other.value("targetname")) == who &&
                                        actorOf(other).is);
                // (A name nobody in this map has is still a name: its owner
                // may be someone who walks in from the map next door.)
                if (byName || kindOfClass(who) < 0)
                    record.extra[0] = nameId(who);
                else
                    record.damage = static_cast<std::uint16_t>(kindOfClass(who) + 1);
                double radius = numberKey(entity, "m_flRadius");
                if (radius <= 0)
                    radius = 512;
                record.waitMs = static_cast<std::int32_t>(std::min(radius, 32000.0));
                const std::string idle = lowered(entity.value("m_iszIdle"));
                const std::string play = lowered(entity.value("m_iszPlay"));
                record.extra[1] = idle.empty() ? 0 : nameHash(idle.c_str());
                record.extra[2] = play.empty() ? 0 : nameHash(play.c_str());
                record.extra[3] = static_cast<std::uint32_t>(
                    std::clamp(static_cast<int>(numberKey(entity, "m_fMoveTo")), 0, 5));
                for (int a = 0; a < 3; ++a)
                    record.move[a] = fxFromDouble(origin[a]);
                double angles[3] = {0, 0, 0};
                if (!entity.vec3("angles", angles))
                    angles[1] = numberKey(entity, "angle");
                record.speed = static_cast<fx>(
                    static_cast<std::uint16_t>(std::lround(angles[1] * 65536.0 / 360.0)));
                // With no name it has nothing to wait for and plays as soon
                // as it has its actor; with an idle clip it takes its actor
                // at once and holds it there until used.
                if (!named || !idle.empty())
                    record.flags |= kLogicStartOpen;
                if (named)
                    record.flags |= kLogicUseOnly;
                if (spawnflags & 4)
                    record.flags |= kLogicToggle; // can be played again
                // The rest of what the game's scripts are told (scripted.h).
                record.pad = static_cast<std::uint16_t>(
                    (spawnflags & (kScriptLeaveCorpse | kScriptNoInterrupt | kScriptOverrideState |
                                   kScriptNoScriptMovement)) |
                    (cls == "aiscripted_sequence" ? kScriptAi : 0) |
                    (cls == "aiscripted_sequence" && numberKey(entity, "m_iFinishSchedule") == 1 ? kScriptAmbush
                                                                                                   : 0));
            }
            else if (cls == "monstermaker" && actorOf(entity).is)
            {
                // Its children's places are filled in below, with the actors
                // (extra[0] and [1]).
                make = true;
                record.kind = static_cast<std::uint8_t>(LogicKind::Maker);
                const double delay = numberKey(entity, "delay");
                record.waitMs = millis(delay > 0.1 ? delay : 1.0);
                const int count = static_cast<int>(numberKey(entity, "monstercount"));
                record.extra[2] = count > 0 ? static_cast<std::uint32_t>(count) : 0;
                if (spawnflags & 4)
                    record.flags |= kLogicToggle; // one each time it is used
                else if (spawnflags & 1)
                    record.flags |= kLogicStartOpen;
            }
            else if (cls == "func_conveyor" && brushRecordOfEntity[e] >= 0)
            {
                // A belt: its way and its speed, for what stands on it and
                // for its texture.
                make = true;
                record.kind = static_cast<std::uint8_t>(LogicKind::Conveyor);
                double way[3];
                moverDirection(entity, way);
                const double speed = numberKey(entity, "speed", 100);
                for (int a = 0; a < 3; ++a)
                    record.move[a] = static_cast<fx>(std::lround(way[a] * speed * 4096.0));
                record.speed = static_cast<fx>(std::lround(speed * 4096.0));
                if (spawnflags & 1)
                    record.extra[0] |= 1; // "no push"
            }
            else if (((cls == "func_healthcharger" || cls == "func_recharge") && brushRecordOfEntity[e] >= 0) ||
                     (madeForPs2() && (cls == "item_healthcharger" || cls == "item_recharge")))
            {
                make = true;
                const bool suit = cls == "func_recharge" || cls == "item_recharge";
                if (brushRecordOfEntity[e] < 0)
                    modelBox(record, 11, -17, 16);
                record.kind = static_cast<std::uint8_t>(suit ? LogicKind::SuitCharger
                                                             : LogicKind::HealthCharger);
                // (What it holds is the game's level's: chargerCapacity. This,
                // the easy level's, is for a build from before there was one.)
                record.extra[0] = suit ? 75 : 50;
            }
            else if (cls == "ambient_generic")
            {
                // Flags: 1 heard everywhere, 2 / 4 / 8 a small, medium or
                // large radius; 16 starts silent; 32 is played once each
                // time it is used rather than switched on and off.
                const std::string message(entity.value("message"));
                const bool spoken = !message.empty() && message[0] == '!';
                const bool looped = !spoken && !(spawnflags & 32);
                const int index = spoken ? sentenceIndex(message)
                                         : static_cast<int>(soundIndex(message, looped));
                if (index >= 0 && index != kNoSound)
                {
                    make = true;
                    record.kind = static_cast<std::uint8_t>(LogicKind::Ambient);
                    for (int a = 0; a < 3; ++a)
                        record.move[a] = fxFromDouble(origin[a]);
                    record.extra[0] = static_cast<std::uint32_t>(index);
                    // (Flags 1, 2, 4, 8: everywhere, small, medium, large;
                    // none is the game's medium.)
                    record.extra[1] = (spawnflags & 1)   ? kRadiusEverywhere
                                      : (spawnflags & 2) ? kRadiusSmall
                                      : (spawnflags & 8) && !(spawnflags & 4) ? kRadiusLarge
                                                         : kRadiusMedium;
                    const double volume = numberKey(entity, "health", 10);
                    record.extra[2] = static_cast<std::uint32_t>(
                        std::clamp(std::lround(volume * 12.7), 0L, 127L));
                    record.extra[3] = spoken ? 1 : 0;
                    // How fast it is played: "pitch", in percent (100, or
                    // none, is as it was recorded).
                    const long pitch = std::lround(numberKey(entity, "pitch", 100));
                    record.pad = pitch >= 30 && pitch <= 255 && pitch != 100 ? static_cast<std::uint16_t>(pitch) : 0;
                    if (looped)
                    {
                        record.flags |= kLogicToggle;
                        if (!(spawnflags & 16))
                            record.flags |= kLogicStartOpen;
                    }
                }
            }
            else if (cls == "env_message")
            {
                // Writes on the screen what the game's titles.txt has under
                // its "message" -- or, if it has nothing by that name, the
                // name itself.
                const std::string wanted(entity.value("message"));
                if (!wanted.empty())
                {
                    make = true;
                    record.kind = static_cast<std::uint8_t>(LogicKind::Message);
                    if (spawnflags & 1)
                        record.flags |= kLogicFireOnce;
                    // (The Hazard Course's lessons are all named HZ...)
                    const bool lesson = wanted.size() > 2 && (wanted[0] == 'H' || wanted[0] == 'h') &&
                                        (wanted[1] == 'Z' || wanted[1] == 'z');
                    record.extra[0] = addMessage(wanted, lesson ? kMessageLesson : 0);
                }
            }
            else if (cls == "trigger_cdaudio" && model != nullptr)
            {
                make = true;
                record.kind = static_cast<std::uint8_t>(LogicKind::Music);
                record.flags |= kLogicTouch;
                record.extra[0] = static_cast<std::uint32_t>(std::max(0.0, numberKey(entity, "health")));
                for (int a = 0; a < 3; ++a)
                {
                    record.mins[a] = static_cast<std::int16_t>(
                        std::clamp(std::floor(model->mins[a] + origin[a]), -32768.0, 32767.0));
                    record.maxs[a] = static_cast<std::int16_t>(
                        std::clamp(std::ceil(model->maxs[a] + origin[a]), -32768.0, 32767.0));
                }
            }
            else if (cls == "target_cdaudio")
            {
                // A point with a radius: coming within it starts the track.
                // (Or, the map's own start track, only when it is fired:
                // addStartMusic.)
                make = true;
                record.kind = static_cast<std::uint8_t>(LogicKind::Music);
                record.extra[0] = static_cast<std::uint32_t>(std::max(0.0, numberKey(entity, "health")));
                if (numberKey(entity, "_untouched") == 0)
                    record.flags |= kLogicTouch;
                const double radius = std::max(16.0, numberKey(entity, "radius", 128));
                for (int a = 0; a < 3; ++a)
                {
                    record.mins[a] = static_cast<std::int16_t>(
                        std::clamp(std::floor(origin[a] - radius), -32768.0, 32767.0));
                    record.maxs[a] = static_cast<std::int16_t>(
                        std::clamp(std::ceil(origin[a] + radius), -32768.0, 32767.0));
                }
            }
            else if (cls == "scripted_sentence")
            {
                // Somebody says something (when there is someone able to),
                // and the target fires as they start (scripted.cpp's
                // CScriptedSentence).
                make = true;
                const int index = sentenceIndex(std::string(entity.value("sentence")));
                if (index >= 0)
                {
                    record.kind = static_cast<std::uint8_t>(LogicKind::Sentence);
                    for (int a = 0; a < 3; ++a)
                        record.move[a] = fxFromDouble(origin[a]);
                    record.extra[0] = static_cast<std::uint32_t>(index);
                    record.extra[1] = static_cast<std::uint32_t>(
                        std::clamp(std::lround(numberKey(entity, "duration") * 1000.0), 0L, 600000L));
                    // (The game's volume is tenths; none at all is full.)
                    const double volume = numberKey(entity, "volume") * 0.1;
                    record.extra[2] = static_cast<std::uint32_t>(
                        volume <= 0 ? 127L : std::clamp(std::lround(volume * 127.0), 0L, 127L));
                    record.extra[3] = static_cast<std::uint32_t>(
                        std::clamp(std::lround(numberKey(entity, "refire") * 1000.0), 0L, 600000L));
                    record.waitMs = static_cast<std::int32_t>(std::clamp(numberKey(entity, "radius"), 0.0, 32000.0));
                    // How far it carries: the game's attenuations (IDLE,
                    // STATIC, NORM, NONE), as distances.
                    static const std::int16_t kCarries[] = {kRadiusSmall, kRadiusMedium, kRadiusLarge,
                                                            kRadiusEverywhere};
                    const int attenuation = static_cast<int>(numberKey(entity, "attenuation"));
                    record.mins[0] = kCarries[attenuation >= 1 && attenuation <= 3 ? attenuation : 0];
                    const std::string listener = lowered(entity.value("listener"));
                    record.mins[1] = static_cast<std::int16_t>(listener.empty() || listener == "player" ? 0 : nameId(listener));
                    record.mins[2] = listener == "player" ? 1 : 0;
                    record.maxs[0] = static_cast<std::int16_t>(spawnflags & 15);
                    // Who says it: someone by name, or the nearest of a
                    // class within the radius.
                    const std::string speaker = lowered(entity.value("entity"));
                    if (kindOfClass(speaker) >= 0)
                        record.damage = static_cast<std::uint16_t>(kindOfClass(speaker) + 1);
                    else if (!speaker.empty())
                        record.netName = nameId(speaker);
                    if (!named)
                        record.flags |= kLogicStartOpen;
                }
                else
                {
                    // A line the book does not have: only the target fires.
                    record.kind = static_cast<std::uint8_t>(LogicKind::TriggerRelay);
                }
            }
            else if (cls == "env_sprite" || cls == "env_glow" || cls == "cycler_sprite")
            {
                // The game's render modes: 3 (glow) and 5 (additive) are
                // light; in the others the sprite's own file says.
                const int mode = static_cast<int>(numberKey(entity, "rendermode"));
                const std::uint16_t sprite =
                    spriteIndex(std::string(entity.value("model")), mode == 3 || mode == 5);
                if (sprite != kNoSprite)
                {
                    make = true;
                    record.kind = static_cast<std::uint8_t>(LogicKind::Sprite);
                    for (int a = 0; a < 3; ++a)
                        record.move[a] = fxFromDouble(origin[a]);
                    record.extra[0] = sprite;
                    record.extra[1] = static_cast<std::uint32_t>(
                        std::clamp(std::lround(numberKey(entity, "framerate", 10) * 256), 0L, 65535L));
                    record.extra[2] = look(mode == 0 ? 255.0 : numberKey(entity, "renderamt", 255)) |
                                      (static_cast<std::uint32_t>(std::clamp(
                                           std::lround(numberKey(entity, "scale", 1) * 16), 1L, 255L))
                                       << 24);
                    // A glow is always there. A sprite is if it says so (1),
                    // or if nothing could ever switch it on. A cycler_sprite
                    // is always there, and plays on and on; used, its frames
                    // stop, or start again (bit 2).
                    const bool glow = cls == "env_glow";
                    const bool cycler = cls == "cycler_sprite";
                    // (Bit 1: a glow, which the game draws over whatever
                    // it sits in -- a lamp's glass, as a rule. Bit 3: one
                    // whose render fx is 14, kRenderFxNoDissipation -- as
                    // big and as bright at any distance; the others fade
                    // and keep their size on the screen: glowFalloff.)
                    const bool keeps = static_cast<int>(numberKey(entity, "renderfx")) == 14;
                    record.extra[3] = (!glow && !cycler && (spawnflags & 2) ? 1 : 0) | (glow || mode == 3 ? 2 : 0) |
                                      (cycler ? 4 : 0) | (keeps ? 8 : 0) |
                                      (numberKey(entity, "_marked") != 0 ? kSpriteMarked : 0) |
                                      (static_cast<std::uint32_t>(
                                           std::clamp(numberKey(entity, kSpriteFarKey), 0.0, 65535.0))
                                       << 16);
                    if (glow || cycler || (spawnflags & 1) || !named)
                        record.flags |= kLogicStartOpen;
                }
            }
            else if (cls == "env_spritetrain")
            {
                // Opposing Force's sprite on a route (CSpriteTrain): as an
                // env_sprite, but added to the picture at its full amount
                // unless its map says otherwise, and taken from corner to
                // corner at its speed (100 if none) as a func_train is.
                const int mode = static_cast<int>(numberKey(entity, "rendermode"));
                const std::uint16_t sprite = spriteIndex(std::string(entity.value("model")), mode == 0 || mode == 3 || mode == 5);
                const auto first = cornerOfName.find(std::string(entity.value("target")));
                if (sprite != kNoSprite && first != cornerOfName.end())
                {
                    make = true;
                    record.kind = static_cast<std::uint8_t>(LogicKind::SpriteTrain);
                    for (int a = 0; a < 3; ++a)
                        record.move[a] = fxFromDouble(origin[a]);
                    record.speed = fxFromDouble(numberKey(entity, "speed", 100));
                    if (record.speed <= 0)
                        record.speed = fxFromInt(100);
                    trainCorner = first->second;
                    record.extra[0] = sprite;
                    record.extra[1] = static_cast<std::uint32_t>(
                        std::clamp(std::lround(numberKey(entity, "framerate", 10) * 256), 0L, 65535L));
                    const double amount = numberKey(entity, "renderamt", 0);
                    record.extra[2] = look(amount > 0 ? amount : 255.0) |
                                      (static_cast<std::uint32_t>(std::clamp(
                                           std::lround(numberKey(entity, "scale", 1) * 16), 1L, 255L))
                                       << 24);
                    // (Named, it waits to be used; else it sets off at once.)
                    if (!named)
                        record.flags |= kLogicStartOpen;
                }
            }
            else if (cls == "env_electrified_wire" || cls == "env_rope")
            {
                // Opposing Force's live wire (CElectrifiedWire), or its rope
                // (CRope: a wire that never sparks, heard as it is taken hold
                // of and swung): hung from its place, a segment of its body
                // model's after another and its ending model's last; how long
                // those are, the converter fills in once the models are read
                // (ModelNeed::reach). Its "disable" 1: nobody takes hold of it.
                const std::vector<std::string> files = ropeModelFiles(entity);
                auto refOf = [&](const std::string &file) -> std::uint32_t
                {
                    const auto found = std::find(models.begin(), models.end(), modelNameOf(file));
                    return found == models.end() ? 0u : static_cast<std::uint32_t>(found - models.begin() + 1);
                };
                auto often = [&](const char *key)
                { return static_cast<std::uint32_t>(std::clamp(std::lround(numberKey(entity, key)), 0L, 255L)); };
                make = true;
                record.kind = static_cast<std::uint8_t>(LogicKind::Wire);
                for (int a = 0; a < 3; ++a)
                    record.move[a] = fxFromDouble(origin[a]);
                record.extra[0] = refOf(files[0]) | refOf(files[1]) << 16;
                record.extra[1] =
                    static_cast<std::uint32_t>(std::clamp(std::lround(numberKey(entity, "segments")), 2L,
                                                          static_cast<long>(kWireSegmentsMost))) |
                    often("sparkfrequency") << kWireTipShift | often("bodysparkfrequency") << kWireBodyShift |
                    often("lightningfrequency") << kWireLightningShift;
                const char *forces[3] = {"xforce", "yforce", "zforce"};
                for (int a = 0; cls == "env_electrified_wire" && a < 3; ++a)
                    record.extra[3] |= static_cast<std::uint32_t>(std::clamp(
                                           std::lround(std::fabs(numberKey(entity, forces[a])) / 100), 0L, 1023L))
                                       << (10 * a);
                if (cls == "env_rope")
                {
                    record.extra[1] &= kWireSegments;
                    record.extra[3] |= kWireCreaks;
                }
                if (std::lround(numberKey(entity, "disable")) == 1)
                    record.extra[3] |= kWireNoHold;
            }
            else if (cls == "env_blowercannon")
            {
                // Opposing Force's gun with no one at it (CBlowerCannon):
                // what it fires, and whether once a use; how much higher
                // than its target it aims; its time between shots (the
                // game's own "delay", not a delay before its targets: 1 s
                // if nothing or below, or not given). An info_target or the like it aims at
                // is a place, in `mins` (extra[2] bit 1); anything else is
                // looked for by name as it goes.
                make = true;
                record.kind = static_cast<std::uint8_t>(LogicKind::BlowerCannon);
                for (int a = 0; a < 3; ++a)
                    record.move[a] = fxFromDouble(origin[a]);
                record.extra[0] =
                    static_cast<std::uint32_t>(std::clamp(std::lround(numberKey(entity, "weaptype")), 0L, 255L)) |
                    (std::lround(numberKey(entity, "firetype")) == 2 ? kCannonOnce : 0u);
                record.extra[1] = static_cast<std::uint32_t>(
                    static_cast<std::int32_t>(std::clamp(std::lround(numberKey(entity, "zoffset")), -8192L, 8192L)));
                const double delay = numberKey(entity, "delay");
                record.extra[3] = static_cast<std::uint32_t>(delay <= 0 ? 1000 : std::min(60000L, std::lround(delay * 1000)));
                delayIsOwn = true;
                const std::string_view aims = entity.value("target");
                for (const Entity &other : entities)
                {
                    if (aims.empty() || other.value("targetname") != aims)
                        continue;
                    const std::string kind = lowered(other.className());
                    double point[3];
                    if ((kind == "info_target" || kind == "info_null" || kind == "info_landmark" ||
                         kind == "path_corner" || kind == "path_track") &&
                        other.vec3("origin", point))
                    {
                        for (int a = 0; a < 3; ++a)
                            record.mins[a] = static_cast<std::int16_t>(std::lround(point[a]));
                        record.extra[2] |= 2;
                    }
                    break;
                }
            }
            else if (cls == "op4mortar")
            {
                // Opposing Force's mortar (COp4Mortar), drawn as its actor:
                // its flags, its shells' speed, the nearest and farthest it
                // aims at by itself (128 and 2,048 if none), how far its gun
                // turns each way, and its time between its own shots (5 s if
                // under half a second). Its "target", if any, is never fired.
                make = true;
                record.kind = static_cast<std::uint8_t>(LogicKind::Mortar);
                for (int a = 0; a < 3; ++a)
                    record.move[a] = fxFromDouble(origin[a]);
                record.extra[0] = static_cast<std::uint32_t>(spawnflags) & (kMortarActive | kMortarSight | kMortarControlled);
                record.extra[1] = static_cast<std::uint32_t>(std::clamp(std::lround(numberKey(entity, "mortar_velocity")), 0L, 65535L));
                long nearest = std::lround(numberKey(entity, "mindist")), farthest = std::lround(numberKey(entity, "maxdist"));
                nearest = nearest == 0 ? 128 : std::clamp(nearest, 0L, 65535L);
                farthest = farthest == 0 ? 2048 : std::clamp(farthest, 0L, 65535L);
                record.extra[2] = static_cast<std::uint32_t>(nearest) | (static_cast<std::uint32_t>(farthest) << 16);
                auto turns = [&](const char *key)
                {
                    const long degrees = std::clamp(std::lround(numberKey(entity, key)), -179L, 179L);
                    return static_cast<std::uint32_t>(static_cast<std::uint16_t>(static_cast<std::int16_t>(degrees * 65536 / 360)));
                };
                record.extra[3] = turns("h_min") | (turns("h_max") << 16);
                const double wait = numberKey(entity, "firedelay");
                record.waitMs = wait < 0.5 ? 5000 : static_cast<std::int32_t>(std::min(600000L, std::lround(wait * 1000)));
            }
            else if (cls == "func_op4mortarcontroller" && brushRecordOfEntity[e] >= 0)
            {
                // ... and a wheel that turns its gun, held: up and down (0),
                // or round (1).
                make = true;
                record.kind = static_cast<std::uint8_t>(LogicKind::MortarWheel);
                record.extra[0] = std::lround(numberKey(entity, "mortar_axis")) == 0 ? 0u : 1u;
            }
            else if (cls == "env_beam" || cls == "env_laser")
            {
                // An end of it: nothing (no name, or one nothing answers to);
                // a place, or several to pick from (entities that are only
                // places: the game's rule for which); or something that
                // moves -- a brush, a monster -- which the beam is to follow.
                struct End
                {
                    int kind = 0; ///< 0 none, 1 places, 2 follows
                    std::vector<std::array<double, 3>> places;
                    std::uint16_t name = 0;
                };
                auto endOf = [&](std::string_view name) -> End
                {
                    End end;
                    if (name.empty())
                        return end;
                    for (const Entity &other : entities)
                    {
                        if (other.value("targetname") != name)
                            continue;
                        const std::string its(other.className());
                        const std::string text(other.value("model"));
                        const bool place = text.empty() || its == "info_target" || its == "info_landmark" ||
                                           its == "path_corner";
                        if (!place)
                        {
                            end.kind = 2;
                            end.name = nameId(name);
                            end.places.clear();
                            return end;
                        }
                        double at[3] = {0, 0, 0};
                        if (!other.vec3("origin", at))
                            continue;
                        end.kind = 1;
                        end.places.push_back(std::array<double, 3>{at[0], at[1], at[2]});
                    }
                    return end;
                };
                const bool laser = cls == "env_laser";
                End start, finish;
                if (laser)
                {
                    start.kind = 1;
                    start.places.push_back(std::array<double, 3>{origin[0], origin[1], origin[2]});
                    finish = endOf(entity.value("LaserTarget"));
                }
                else
                {
                    start = endOf(entity.value("LightningStart"));
                    finish = endOf(entity.value("LightningEnd"));
                    // (With neither end the game strikes about its own
                    // place; with only an end, from there.)
                    if (start.kind == 0 && finish.kind != 0)
                        std::swap(start, finish);
                    if (start.kind == 0 && entity.value("LightningStart").empty() &&
                        entity.value("LightningEnd").empty())
                    {
                        start.kind = 1;
                        start.places.push_back(std::array<double, 3>{origin[0], origin[1], origin[2]});
                    }
                }
                const std::uint16_t sprite = spriteIndex(std::string(entity.value("texture")), true);
                // A name that nothing answers to (the maps have a few): no
                // beam. An end left out on purpose: struck at random.
                const bool lost = (!entity.value(laser ? "LaserTarget" : "LightningEnd").empty() && finish.kind == 0 &&
                                   !(start.kind != 0 && entity.value("LightningStart").empty())) ||
                                  (!laser && !entity.value("LightningStart").empty() && start.kind == 0);
                // (The game strikes only between ends it finds: of2a2 has
                // beams whose named ends it does not have.)
                inertInGame = lost;
                if (start.kind != 0 && !lost && sprite != kNoSprite)
                {
                    make = true;
                    record.kind = static_cast<std::uint8_t>(LogicKind::Beam);
                    const std::array<double, 3> from =
                        start.kind == 1 ? start.places[0] : std::array<double, 3>{origin[0], origin[1], origin[2]};
                    const std::array<double, 3> to =
                        finish.kind == 1 ? finish.places[0] : from;
                    for (int a = 0; a < 3; ++a)
                    {
                        record.move[a] = fxFromDouble(from[a]);
                        record.mins[a] = static_cast<std::int16_t>(std::clamp(std::lround(to[a]), -32768L, 32767L));
                    }
                    beamStart = start.kind == 2 ? start.name : std::uint16_t(0);
                    record.netName = finish.kind == 2 ? finish.name : std::uint16_t(0);
                    // The places its end is picked from, if it has more
                    // than one; the reach of a strike at random, if it has
                    // no end at all.
                    if (finish.kind == 1 && finish.places.size() > 1)
                        beamPlaces = finish.places;
                    std::uint16_t how = 0;
                    if (finish.kind == 0)
                    {
                        how |= kBeamRandom;
                        record.maxs[0] = static_cast<std::int16_t>(
                            std::clamp(std::lround(numberKey(entity, "Radius", 256)), 16L, 4096L));
                    }
                    // (Decay's, put in place by what shows itself with it.)
                    if (const int placed = static_cast<int>(numberKey(entity, "_placed")); placed != 0)
                    {
                        how = static_cast<std::uint16_t>(kBeamPlaced | (placed == 2 ? kBeamMarked : 0));
                        record.maxs[0] = 0;
                    }
                    // (... or on what carries it.)
                    if (!entity.value("_carrier").empty())
                    {
                        how = kBeamCarried;
                        record.maxs[0] = 0;
                        record.maxs[2] = static_cast<std::int16_t>(numberKey(entity, "_ends"));
                        beamStart = nameId(entity.value("_carrier"));
                    }
                    // (Decay's, above, keep their own rule.)
                    if (!laser && !(how & (kBeamPlaced | kBeamCarried)))
                        how |= kBeamWhole;
                    if (!laser && (spawnflags & 8))
                        how |= kBeamRing;
                    // (16 and 32: sparks at its start, at its end.)
                    if (spawnflags & 16)
                        how |= kBeamSparkStart;
                    if (spawnflags & 32)
                        how |= kBeamSparkEnd;
                    // Its time to strike again, as the game counts it: taken
                    // off its life when below 0 (strikes that overlap), and
                    // drawn afresh each time with 4.
                    if (!laser && numberKey(entity, "StrikeTime") < 0)
                        how |= kBeamStrikeBack;
                    if (!laser && (spawnflags & 4))
                        how |= kBeamStrikeRandom;
                    // How its light comes and goes (beamAlpha has these).
                    const int fx = static_cast<int>(numberKey(entity, "renderfx"));
                    if ((fx >= 1 && fx <= 4) || (fx >= 9 && fx <= 13))
                        how |= static_cast<std::uint16_t>(fx << kBeamFxShift);
                    record.maxs[1] = static_cast<std::int16_t>(how);
                    record.extra[0] = sprite;
                    const double width = numberKey(entity, laser ? "width" : "BoltWidth", 20);
                    const double noise = laser ? 0 : numberKey(entity, "NoiseAmplitude");
                    record.extra[1] = static_cast<std::uint32_t>(std::clamp(std::lround(width), 1L, 65535L)) |
                                      (static_cast<std::uint32_t>(std::clamp(std::lround(noise), 0L, 255L)) << 16);
                    record.extra[2] = look(numberKey(entity, "renderamt", 255));
                    const double life = laser ? 0 : numberKey(entity, "life");
                    const double again = laser ? 0 : numberKey(entity, "StrikeTime");
                    record.extra[3] =
                        static_cast<std::uint32_t>(std::clamp(std::lround(life * 1000), 0L, 65535L)) |
                        (static_cast<std::uint32_t>(std::clamp(std::lround(std::fabs(again) * 1000), 0L, 65535L))
                         << 16);
                    record.damage = static_cast<std::uint16_t>(
                        std::clamp(std::lround(numberKey(entity, "damage")), 0L, 65535L));
                    // How fast its picture moves along it: the game's
                    // "TextureScroll" is in tenths of a picture a second.
                    record.speed = fxFromDouble(std::clamp(numberKey(entity, "TextureScroll"), -1000.0, 1000.0) / 10.0);
                    // Flags: 1 starts on; 2 (a beam's) is switched on and
                    // off. A laser always is.
                    if ((spawnflags & 1) || !named)
                        record.flags |= kLogicStartOpen;
                    if (laser || (spawnflags & 2) || life == 0)
                        record.flags |= kLogicToggle;
                    isBeam = true;
                }
            }
            else if (cls == "env_explosion")
            {
                make = true;
                record.kind = static_cast<std::uint8_t>(LogicKind::Explosion);
                for (int a = 0; a < 3; ++a)
                    record.move[a] = fxFromDouble(origin[a]);
                record.extra[0] = static_cast<std::uint32_t>(
                    std::clamp(std::lround(numberKey(entity, "iMagnitude", 100)), 0L, 1000L));
                record.extra[1] = static_cast<std::uint32_t>(spawnflags);
            }
            else if (cls == "env_shake")
            {
                make = true;
                record.kind = static_cast<std::uint8_t>(LogicKind::Shake);
                for (int a = 0; a < 3; ++a)
                    record.move[a] = fxFromDouble(origin[a]);
                record.extra[0] = static_cast<std::uint32_t>(
                    std::clamp(std::lround(numberKey(entity, "amplitude", 4) * 256), 0L, 16L * 256));
                record.extra[1] = static_cast<std::uint32_t>(
                    std::clamp(std::lround(numberKey(entity, "duration", 1) * 1000), 0L, 60000L));
                // (Flag 1: felt everywhere.)
                record.extra[2] = (spawnflags & 1) ? 0
                                                   : static_cast<std::uint32_t>(std::clamp(
                                                         std::lround(numberKey(entity, "radius", 500)), 1L, 65535L));
            }
            else if (cls == "env_spark")
            {
                make = true;
                record.kind = static_cast<std::uint8_t>(LogicKind::Spark);
                for (int a = 0; a < 3; ++a)
                    record.move[a] = fxFromDouble(origin[a]);
                // (No delay, or none above 0: the game's 1.5 s.)
                const double maxDelay = numberKey(entity, "MaxDelay", 0);
                record.waitMs = static_cast<std::int32_t>(
                    std::clamp(std::lround((maxDelay > 0 ? maxDelay : 1.5) * 1000), 100L, 60000L));
                // Flags: 32 is switched on and off, 64 starts on. Without 32
                // it sparks from the start and using it does nothing; with
                // 32 and not 64 it waits to be used, even if nothing can.
                if (spawnflags & 32)
                    record.flags |= kLogicToggle;
                if ((spawnflags & 64) || !(spawnflags & 32))
                    record.flags |= kLogicStartOpen;
                // Its six sounds, one picked each time (two to a word of
                // extra[0..2], extra[3] how many); and the one a build that
                // reads only `move` plays.
                for (int n = 0; n < 6; ++n)
                    record.extra[n / 2] |= static_cast<std::uint32_t>(numbered("buttons/spark", n + 1, 6))
                                           << (n % 2 * 16);
                record.extra[3] = 6;
                heardSpark = soundIndex("buttons/spark5.wav", false);
            }
            else if (cls == "info_pitworm_steam_lock")
            {
                // Opposing Force's steam on the pit worm: used, it keeps it
                // down (LogicKind::PitWormLock).
                make = true;
                record.kind = static_cast<std::uint8_t>(LogicKind::PitWormLock);
            }
            else if (cls == "env_shooter" || cls == "gibshooter" || cls == "pitworm_gibshooter")
            {
                make = true;
                record.kind = static_cast<std::uint8_t>(LogicKind::Shooter);
                double angles[3] = {0, 0, 0};
                if (!entity.vec3("angles", angles))
                    angles[1] = numberKey(entity, "angle");
                // (The game's "up" and "down" for an angle of -1 and -2.)
                double way[3];
                if (angles[1] == -1 && angles[0] == 0)
                    way[0] = way[1] = 0, way[2] = 1;
                else if (angles[1] == -2 && angles[0] == 0)
                    way[0] = way[1] = 0, way[2] = -1;
                else
                {
                    const double pitch = angles[0] * M_PI / 180.0, yaw = angles[1] * M_PI / 180.0;
                    way[0] = std::cos(pitch) * std::cos(yaw);
                    way[1] = std::cos(pitch) * std::sin(yaw);
                    way[2] = -std::sin(pitch);
                }
                for (int a = 0; a < 3; ++a)
                {
                    record.move[a] = fxFromDouble(origin[a]);
                    record.mins[a] = static_cast<std::int16_t>(std::lround(way[a] * 1000));
                }
                // (Opposing Force's pit worm's throws one piece of it, used,
                // and is gone; the piece floats on as long as it may.)
                const bool worm = cls == "pitworm_gibshooter";
                record.extra[0] = worm ? 1u
                                       : static_cast<std::uint32_t>(
                                             std::clamp(std::lround(numberKey(entity, "m_iGibs", 3)), 1L, 32L));
                record.extra[1] = worm ? 0u
                                       : static_cast<std::uint32_t>(
                                             std::clamp(std::lround(numberKey(entity, "delay") * 1000), 0L, 10000L));
                record.extra[2] = static_cast<std::uint32_t>(
                    std::clamp(std::lround(numberKey(entity, "m_flVelocity", 200)), 0L, 2000L));
                record.extra[3] = worm ? 8000u
                                       : static_cast<std::uint32_t>(std::clamp(
                                             std::lround(numberKey(entity, "m_flGibLife", 4) * 1000), 500L, 8000L));
                if (spawnflags & 1)
                    record.flags |= kLogicToggle;
                delayIsOwn = true;
                // What it throws: pieces of a model the map has had cooked,
                // or a sprite.
                const std::string thrown = cls == "gibshooter"           ? "models/hgibs.mdl"
                                           : cls == "pitworm_gibshooter" ? "models/pit_worm_gibs.mdl"
                                                                         : shootModel(entity);
                if (thrown.size() > 4 && thrown.substr(thrown.size() - 4) == ".mdl")
                {
                    const auto found = std::find(models.begin(), models.end(), modelNameOf(thrown));
                    if (found != models.end())
                        record.damage = static_cast<std::uint16_t>(found - models.begin() + 1);
                }
                else if (!thrown.empty())
                {
                    const std::uint16_t sprite = spriteIndex(thrown, false);
                    if (sprite != kNoSprite)
                        record.maxs[0] = static_cast<std::int16_t>(sprite + 1);
                }
            }
            else if (cls == "env_render")
            {
                make = true;
                record.kind = static_cast<std::uint8_t>(LogicKind::Render);
                record.extra[0] = static_cast<std::uint32_t>(
                    std::clamp(std::lround(numberKey(entity, "renderamt")), 0L, 255L));
                record.extra[1] = static_cast<std::uint32_t>(std::max(0.0, numberKey(entity, "rendermode")));
                // Its flags (format 82): 2 leaves the amount as it is, 4 the
                // mode. (Both left: there is nothing here for it to do.)
                record.extra[2] = static_cast<std::uint32_t>(spawnflags & 6) | 0x100u;
                if ((spawnflags & 2) && ((spawnflags & 4) || record.extra[1] != 0))
                    make = false;
                renderTarget = true;
            }
            else if (cls == "env_fade")
            {
                make = true;
                record.kind = static_cast<std::uint8_t>(LogicKind::Fade);
                record.extra[0] = static_cast<std::uint32_t>(
                    std::clamp(std::lround(numberKey(entity, "duration", 1) * 1000), 0L, 60000L));
                record.extra[1] = static_cast<std::uint32_t>(
                    std::clamp(std::lround(numberKey(entity, "holdtime") * 1000), 0L, 60000L));
                record.extra[2] = static_cast<std::uint32_t>(
                    std::clamp(std::lround(numberKey(entity, "renderamt", 255)), 0L, 255L));
                // Fade From; and its colour, as RGB15 (bit 31: it has one --
                // the DS was once given none, and read black).
                std::uint32_t colour = 0;
                double rgb[3];
                if (entity.vec3("rendercolor", rgb))
                {
                    for (int k = 0; k < 3; ++k)
                        colour |= static_cast<std::uint32_t>(std::clamp(std::lround(rgb[k]), 0L, 255L) >> 3) << (5 * k);
                }
                record.extra[3] = static_cast<std::uint32_t>(spawnflags & 1) | colour << 8 | 0x80000000u;
                // (Bit 1: a fade from that is held before it lifts -- the
                // dark a map begins in: addStartDark.)
                if (numberKey(entity, "_holdfirst") != 0)
                    record.extra[3] |= 2;
            }
            else if (cls == "multi_manager")
            {
                make = true;
                record.kind = static_cast<std::uint8_t>(LogicKind::MultiManager);
                if (spawnflags & kManagerThread)
                    record.flags |= kLogicThread;
                if (activeGame == kGameDecay && (spawnflags & kManagerTakesAway))
                    record.flags |= kLogicTakesAway;
                // Every key that is not one of the entity's own is a target,
                // and its value is how long after the manager is used it
                // fires. The editor writes a repeated name as "name#1".
                static const char *const kOwn[] = {"classname", "targetname", "origin",
                                                   "spawnflags", "angles", "angle", "wait",
                                                   "delay",     "master", "killtarget"};
                for (const auto &pair : entity.pairs)
                {
                    bool own = false;
                    for (const char *key : kOwn)
                        own = own || pair.first == key;
                    if (own)
                        continue;
                    std::string target = pair.first;
                    const std::size_t hash = target.find('#');
                    if (hash != std::string::npos)
                        target.resize(hash);
                    const double delay = readNumber(pair.second);
                    outputs.push_back(ManagerOutput{
                        nameId(target), static_cast<std::uint32_t>(std::max(0, millis(delay)))});
                }
                std::stable_sort(outputs.begin(), outputs.end(),
                                 [](const ManagerOutput &a, const ManagerOutput &b)
                                 { return a.delayMs < b.delayMs; });
            }
            else if (cls == "multisource")
            {
                make = true;
                record.kind = static_cast<std::uint8_t>(LogicKind::MultiSource);
                // (Flag 2, on the PlayStation 2 disc: no inputs to be kept.
                // Whenever it is used, what it targets is, if its global
                // state is on.)
                if (activeEdition == kEditionPs2 && (std::lround(numberKey(entity, "spawnflags")) & 2) != 0)
                    ownLists[out.records.size()] = {};
            }
            else if (brushRecordOfEntity[e] >= 0 && named)
            {
                // A brush that does nothing but can be named: so that a
                // killtarget can take it away.
                make = true;
                record.kind = static_cast<std::uint8_t>(LogicKind::Static);
                // It stands there and can be taken away, but whatever its
                // class does is still missing.
                if (!isAccountedFor(cls))
                    ++out.unsupported[cls];
            }

            if (!make)
            {
                if (inertInGame)
                    continue;
                if (!isAccountedFor(cls) && brushRecordOfEntity[e] < 0)
                    ++out.unsupported[cls];
                else if (!isAccountedFor(cls) && cls.rfind("func_", 0) == 0)
                    ++out.unsupported[cls]; // drawn and solid, but its behaviour is missing
                continue;
            }

            // An env_global's "globalstate" is the state it SETS; on a
            // trigger_auto or a multisource it is one that has to be on.
            if (record.kind != static_cast<std::uint8_t>(LogicKind::EnvGlobal))
                record.globalState = hashOf(entity.value("globalstate"));
            record.name = nameId(entity.value("targetname"));
            // A multi_manager's "targets" are its keys, not a target key; and
            // a train's "target" is the corner it starts at, not something it
            // fires.
            if (record.kind != static_cast<std::uint8_t>(LogicKind::MultiManager) &&
                record.kind != static_cast<std::uint8_t>(LogicKind::Train) &&
                record.kind != static_cast<std::uint8_t>(LogicKind::GunTarget) &&
                record.kind != static_cast<std::uint8_t>(LogicKind::TrackTrain) &&
                record.kind != static_cast<std::uint8_t>(LogicKind::TriggerRandom) &&
                record.kind != static_cast<std::uint8_t>(LogicKind::TriggerTeleport))
                record.target = nameId(entity.value("target"));
            // (A beam's "target" is what its start follows, if anything.)
            if (isBeam)
                record.target = beamStart;
            record.killTarget = nameId(entity.value("killtarget"));
            record.master = nameId(entity.value("master"));
            record.delayMs =
                static_cast<std::uint32_t>(std::max(0, millis(numberKey(entity, "delay"))));
            // (A shooter's "delay" is the time between two of what it
            // throws, which it has kept.)
            if (delayIsOwn)
                record.delayMs = 0;
            // (A Black Ops's holding of his place is his alone: what his
            // name is and what he sets off are his actor's.)
            if (record.kind == static_cast<std::uint8_t>(LogicKind::StandGround))
            {
                record.name = record.target = record.killTarget = record.master = 0;
                record.globalState = 0;
                record.delayMs = 0;
            }

            // What it sounds like: a door's or a button's sounds are numbers
            // into the game's fixed lists; what breaks sounds of what it is
            // made of.
            LogicSound sound{kNoSound, kNoSound, kNoSound, kNoSound, kNoSound, kNoSound};
            // (The game's one list for buttons, and for what a locked door
            // or button answers with: its buttons.cpp.)
            auto buttonSound = [&](int number) -> std::uint16_t
            {
                if (number >= 1 && number <= 11)
                    return soundIndex("buttons/button" + std::to_string(number) + ".wav", false);
                if (number == 12)
                    return soundIndex("buttons/latchlocked1.wav", false);
                if (number == 13)
                    return soundIndex("buttons/latchunlocked1.wav", false);
                if (number == 14)
                    return soundIndex("buttons/lightswitch2.wav", false);
                if (number >= 21 && number <= 25)
                    return soundIndex("buttons/lever" + std::to_string(number - 20) + ".wav", false);
                return kNoSound;
            };
            if (cls == "func_door" || cls == "func_door_rotating" || cls == "func_button" ||
                cls == "func_rot_button" || cls == "momentary_door")
            {
                // (A number into the game's list -- or, in a few maps, the
                // sound's own name.)
                auto lockSound = [&](const char *key) -> std::uint16_t
                {
                    const std::string value(entity.value(key));
                    if (value.find(".wav") != std::string::npos || value.find('/') != std::string::npos)
                        return soundIndex(value, false);
                    return buttonSound(static_cast<int>(numberKey(entity, key)));
                };
                sound.locked = lockSound("locked_sound");
                sound.unlocked = lockSound("unlocked_sound");
                // "Access denied" and "access granted" and their like: the
                // game's group for the number, any line of it.
                static const char *const kLockedLines[] = {"", "NA", "ND", "NF", "NFIRE", "NCHEM", "NRAD", "NCON", "NH", "NG"};
                static const char *const kUnlockedLines[] = {"", "EA", "ED", "EF", "EFIRE", "ECHEM", "ERAD", "ECON", "EH"};
                const int line = static_cast<int>(numberKey(entity, "locked_sentence"));
                if (line >= 1 && line <= 9)
                {
                    const int index = groupIndex(kLockedLines[line]);
                    if (index >= 0)
                        sound.lockedLine = static_cast<std::uint16_t>(index);
                }
                const int open = static_cast<int>(numberKey(entity, "unlocked_sentence"));
                if (open >= 1 && open <= 8)
                {
                    const int index = groupIndex(kUnlockedLines[open]);
                    if (index >= 0)
                        sound.unlockedLine = static_cast<std::uint16_t>(index);
                }
            }
            if (cls == "func_door" || cls == "func_door_rotating" || cls == "func_water" || cls == "momentary_door")
            {
                // (Asked for as sounds that may go round: those that do are
                // heard for as long as the door moves.)
                const int move = static_cast<int>(numberKey(entity, "movesnd"));
                if (move >= 1 && move <= 10)
                    sound.move = soundIndex("doors/doormove" + std::to_string(move) + ".wav", true);
                sound.stop = numbered("doors/doorstop", static_cast<int>(numberKey(entity, "stopsnd")), 8);
            }
            else if (cls == "func_button" || cls == "func_rot_button" || cls == "momentary_rot_button")
            {
                sound.move = buttonSound(static_cast<int>(numberKey(entity, "sounds")));
            }
            else if (cls.rfind("func_tank", 0) == 0 && !entity.value("rotatesound").empty())
            {
                // What a tank sounds like for as long as it turns.
                sound.move = soundIndex(std::string(entity.value("rotatesound")), true);
            }
            else if (cls == "op4mortar")
            {
                // Opposing Force's mortar: fired, its shells coming down, and
                // its gun turned.
                sound.move = soundIndex("weapons/mortarhit.wav", false);
                sound.stop = soundIndex("weapons/ofmortar.wav", false);
                sound.locked = soundIndex("player/pl_grate1.wav", false);
            }
            else if (cls == "func_mortar_field")
            {
                // The shells' whistle as they come, and where they land
                // (mortar.cpp's).
                sound.move = soundIndex("weapons/mortar.wav", false);
                sound.stop = soundIndex("weapons/mortarhit.wav", false);
            }
            else if (cls == "func_rotating")
            {
                // What it hums like for as long as it turns: a sound of its
                // own ("message"), or one of the game's fans.
                const std::string own(entity.value("message"));
                const int fan = static_cast<int>(numberKey(entity, "sounds"));
                if (!own.empty())
                    sound.move = soundIndex(own, true);
                else if (fan >= 1 && fan <= 5)
                    sound.move = soundIndex("fans/fan" + std::to_string(fan) + ".wav", true);
            }
            else if (cls == "func_train" || cls == "func_plat" || cls == "func_platrot")
            {
                // A lift's or a train's sounds are numbers into two more of
                // the game's lists (its plats.cpp): going, and stopping.
                static const char *const kMoves[] = {"",
                                                     "plats/bigmove1.wav",     "plats/bigmove2.wav",  "plats/elevmove1.wav",
                                                     "plats/elevmove2.wav",    "plats/elevmove3.wav", "plats/freightmove1.wav",
                                                     "plats/freightmove2.wav", "plats/heavymove1.wav", "plats/rackmove1.wav",
                                                     "plats/railmove1.wav",    "plats/squeekmove1.wav", "plats/talkmove1.wav",
                                                     "plats/talkmove2.wav"};
                static const char *const kStops[] = {"",
                                                     "plats/bigstop1.wav",    "plats/bigstop2.wav",  "plats/freightstop1.wav",
                                                     "plats/heavystop2.wav",  "plats/rackstop1.wav", "plats/railstop1.wav",
                                                     "plats/squeekstop1.wav", "plats/talkstop1.wav"};
                const int move = static_cast<int>(numberKey(entity, "movesnd"));
                const int stop = static_cast<int>(numberKey(entity, "stopsnd"));
                if (move >= 1 && move <= 13)
                    sound.move = soundIndex(kMoves[move], true);
                if (stop >= 1 && stop <= 8)
                    sound.stop = soundIndex(kStops[stop], false);
            }
            else if (cls == "env_warpball")
            {
                if (madeForPs2())
                {
                    sound.move = soundIndex("debris/beamstart7.wav", false);
                    sound.stop = soundIndex("debris/beamstart2.wav", false);
                }
                else
                    sound.move = soundIndex("debris/alien_teleport.wav", false);
            }
            else if (record.kind == static_cast<std::uint8_t>(LogicKind::SlaveCollar))
            {
                sound.move = soundIndex("debris/zap4.wav", false);
                sound.stop = soundIndex("weapons/electro4.wav", false);
            }
            else if (record.kind == static_cast<std::uint8_t>(LogicKind::EyeScanner))
            {
                sound.move = soundIndex("buttons/blip1.wav", false);
                sound.unlocked = soundIndex("buttons/blip2.wav", false);
                sound.locked = soundIndex("buttons/button11.wav", false);
            }
            else if (cls == "func_tracktrain")
            {
                // Its engine for as long as it goes, its brakes as it stops
                // (plats.cpp's Precache and StopSound); and what the player
                // hears taking its controls, said as "what it says when it
                // works for them".
                static const char *const kEngines[] = {"",
                                                       "plats/ttrain1.wav", "plats/ttrain2.wav", "plats/ttrain3.wav",
                                                       "plats/ttrain4.wav", "plats/ttrain6.wav", "plats/ttrain7.wav"};
                const int engine = static_cast<int>(numberKey(entity, "sounds"));
                if (engine >= 1 && engine <= 6)
                {
                    sound.move = soundIndex(kEngines[engine], true);
                    sound.stop = soundIndex("plats/ttrain_brake1.wav", false);
                }
                if (!(spawnflags & 2))
                    sound.unlocked = soundIndex("plats/train_use1.wav", false);
                // They Hunger's train with its flag 32 (SF_TRACKTRAIN_TH_
                // SOUNDS) and an engine past the first: that engine's own
                // start (kept as its "locked"), brakes and controls taken.
                if (activeGame == kGameHunger && (spawnflags & 32) && engine >= 2 && engine <= 6)
                {
                    static const char *const kOwn[] = {"", "", "2", "3", "4", "6", "7"};
                    const std::string n = kOwn[engine];
                    sound.locked = soundIndex("plats/ttrain_start" + n + ".wav", false);
                    sound.stop = soundIndex("plats/ttrain_brake" + n + ".wav", false);
                    if (!(spawnflags & 2))
                        sound.unlocked = soundIndex("plats/train_use" + n + ".wav", false);
                }
            }
            else if (cls == "func_healthcharger" || cls == "func_recharge" ||
                     record.kind == static_cast<std::uint8_t>(LogicKind::HealthCharger) ||
                     record.kind == static_cast<std::uint8_t>(LogicKind::SuitCharger))
            {
                // A wall charger's: as it starts, as it goes on (round and
                // round, from the file's cue), and as it refuses.
                const bool suit = record.kind == static_cast<std::uint8_t>(LogicKind::SuitCharger);
                sound.unlocked = soundIndex(suit ? "items/suitchargeok1.wav" : "items/medshot4.wav", false);
                sound.move = soundIndex(suit ? "items/suitcharge1.wav" : "items/medcharge4.wav", true);
                sound.locked = soundIndex(suit ? "items/suitchargeno1.wav" : "items/medshotno1.wav", false);
            }
            if (heardSpark != kNoSound)
                sound.move = heardSpark;
            // (An ambient_generic's has none: it is how it plays, if it changes.)
            AmbientRamp ramp;
            if (record.kind == static_cast<std::uint8_t>(LogicKind::Ambient) && ambientRampOfEntity(entity, ramp))
                std::memcpy(&sound, &ramp, sizeof(sound));
            heard.push_back(sound);

            out.recordOfEntity[e] = static_cast<int>(out.records.size());
            out.records.push_back(record);
            managerOutputs.push_back(std::move(outputs));
            trainCorners.push_back(trainCorner);
            beamPlacesOf.push_back(std::move(beamPlaces));
            speakerLinesOf.push_back(std::move(speakerLines));
        }

        // The actors: every entity that is a model this map had cooked.
        // (Then the weapons it has not, to be loaded if one is taken up.)
        for (const std::string &model : models)
        {
            ModelRef ref{};
            std::strncpy(ref.name, model.c_str(), sizeof(ref.name) - 2);
            out.modelRefs.push_back(ref);
        }
        for (const std::string &model : lazyModels)
        {
            ModelRef ref{};
            std::strncpy(ref.name, model.c_str(), sizeof(ref.name) - 2);
            ref.name[sizeof(ref.name) - 1] = kModelRefLazy;
            out.modelRefs.push_back(ref);
        }
        // (In three rounds: the items of the weapons that came later after
        // all the rest, and those of the last ones after even those, so that
        // every other actor is where a save made before they were says it
        // is.)
        // (In rounds, each after all of the one before: what each version of
        // the format added comes after everything that was there before it,
        // so an actor a save points at keeps its place -- the later items,
        // then the last ones, then round 3's monsters, then round 4's, then
        // round 5's ... then the rats, level version 65's.)
        // (A maker's places past its first three, to go last.)
        struct MakerMore
        {
            int record;
            int count;
            ActorRecord actor;
        };
        std::vector<MakerMore> makerMore;
        for (int round = 0; round < 10; ++round)
        for (std::size_t e = 0; e < entities.size(); ++e)
        {
            const Entity &entity = entities[e];
            const ActorInfo info = actorOf(entity);
            if (!info.is)
                continue;
            // (Round 4's include the dead man in the suit, who is a pose.)
            const bool round4 = static_cast<int>(info.kind) >= static_cast<int>(ActorKind::Osprey) ||
                                lowered(entity.className()) == "monster_hevsuit_dead";
            const bool round5 = static_cast<int>(info.kind) >= static_cast<int>(ActorKind::Tentacle) ||
                                lowered(entity.className()) == "monster_grunt_repel";
            // (Round 6: level version 39's -- Xen's plants, and three items.)
            const bool round6 = info.kind == ActorKind::Xen ||
                                static_cast<int>(info.item) >= static_cast<int>(ItemKind::Antidote);
            // (Round 9: what a build before 67 left out -- the slave by its
            // other name, a flyer on its own.)
            const std::string named = lowered(entity.className());
            const bool round9 = named == "monster_vortigaunt" || named == "monster_flyer" ||
                                (named == "monstermaker" &&
                                 (lowered(entity.value("monstertype")) == "monster_vortigaunt" ||
                                  lowered(entity.value("monstertype")) == "monster_flyer"));
            const int itemRound = round9 ? 9 // (level version 67's)
                                  : info.kind == ActorKind::Rat ? 8 // (level version 65's)
                                  : info.item == ItemKind::LongJump ? 7 // (level version 45's)
                                  : round6 ? 6
                                  : round5 ? 5
                                  : round4 ? 4
                                  : info.item == ItemKind::None
                                      ? (static_cast<int>(info.kind) >= static_cast<int>(ActorKind::Cockroach) ? 3 : 0)
                                  : static_cast<int>(info.item) >= static_cast<int>(kItemFirstLast) ? 2
                                  : static_cast<int>(info.item) >= static_cast<int>(kItemFirstMore) ? 1
                                                                                                     : 0;
            if (itemRound != round)
                continue;
            const auto found = std::find(models.begin(), models.end(), modelNameOf(info.file));
            if (found == models.end())
            {
                ++out.unsupported[std::string(entity.className())];
                continue;
            }
            // A barnacle the map has buried in its ceiling (c1a4f's at 438
            // 266 1664, in solid all round) is never seen in the game, and
            // its tongue never comes down: left out. (The game's box for one
            // hangs from where it is fixed. One with a name may be wanted.)
            if (info.kind == ActorKind::Barnacle && entity.value("targetname").empty())
            {
                double at[3] = {0, 0, 0};
                entity.vec3("origin", at);
                const double lo[3] = {at[0] - 16, at[1] - 16, at[2] - 32};
                const double hi[3] = {at[0] + 16, at[1] + 16, at[2]};
                if (!boxTouchesOpen(bsp, bsp.models[0].headNode[0], lo, hi))
                    continue;
            }
            // (A maker whose model is missing keeps a record that makes
            // nothing: it has no places.)
            ActorRecord actor{};
            actor.model = static_cast<std::uint16_t>(found - models.begin());
            actor.name = nameId(entity.value(info.spare != 0 ? "netname" : "targetname"));
            // (An item's kind; for anything else, its skin.)
            actor.item = info.item != ItemKind::None
                             ? static_cast<std::uint32_t>(info.item)
                             : (static_cast<std::uint32_t>(std::clamp(
                                    static_cast<int>(numberKey(entity, "skin")), 0, actorSkinsOf(activeGame) - 1))
                                << kActorSkinShift);
            if (info.item == ItemKind::Weaponbox)
            {
                // What is in it, written out where the level keeps its
                // strings: the game's ammunition names, as the game reads
                // them, made short ("Trip Mine" 7 is "tripmines=7").
                static const char *const kAmmo[][2] = {
                    {"9mm", "9mm"},           {"357", "357"},           {"buckshot", "buckshot"},
                    {"argrenades", "argrenades"}, {"bolts", "bolts"},   {"rockets", "rockets"},
                    {"uranium", "uranium"},   {"hand grenade", "grenades"}, {"trip mine", "tripmines"},
                    {"satchel charge", "satchels"}, {"snarks", "snarks"}, {"hornets", "hornets"}};
                // (Opposing Force's own too: of6a5's M249 rounds. The other
                // games' programs pass over them.)
                static const char *const kOpForAmmo[][2] = {{"556", "556"},     {"762", "762"},
                                                            {"spores", "spores"}, {"shock", "shocks"},
                                                            {"penguins", "penguins"}};
                std::string contents;
                for (const auto &pair : entity.pairs)
                {
                    const std::string key = lowered(pair.first);
                    const int amount = std::atoi(pair.second.c_str());
                    auto put = [&](const char *const(&ammo)[2])
                    {
                        if (key == ammo[0] && amount > 0)
                            contents += (contents.empty() ? "" : " ") + std::string(ammo[1]) + "=" + std::to_string(amount);
                    };
                    for (const auto &ammo : kAmmo)
                        put(ammo);
                    for (const auto &ammo : kOpForAmmo)
                        put(ammo);
                }
                actor.item = static_cast<std::uint32_t>(ItemKind::Weaponbox) |
                             (stringOffset(contents) << kItemStringShift);
            }
            // (A Capture the Flag power-up with flag 4 starts at one of the
            // map's places for them: the game's CItemCTF.)
            if (info.item >= ItemKind::CtfRegeneration && info.item <= ItemKind::CtfAccelerator &&
                (static_cast<int>(numberKey(entity, "spawnflags")) & 4) != 0)
                actor.item |= kItemCtfRandomPlace;
            if (info.item == ItemKind::Suit)
            {
                // What it says as it is taken (items.cpp's CItemSuit): the
                // whole of its logon, or with flag 1 only its first words.
                // (They Hunger's with flag 32 has no HEV in it: nothing.)
                const int flags = static_cast<int>(numberKey(entity, "spawnflags"));
                const bool shortLogon = (flags & 1) != 0;
                const bool noHev = activeGame == kGameHunger && (flags & 32) != 0;
                const int line = noHev ? -1 : sentenceIndex(shortLogon ? "HEV_A0" : "HEV_AAx");
                if (noHev)
                    actor.item |= kItemSuitNoHev;
                if (line >= 0 && line < 0xFFFF)
                    actor.item |= (static_cast<std::uint32_t>(line + 1) << kItemSuitLineShift) |
                                  (shortLogon ? kItemSuitShort : 0u);
            }
            // (A weapon, as the game's CBasePlayerItem is a CBaseDelay, also
            // takes away its "killtarget" as it is taken, after its "delay":
            // ba_security2's pistol on the armoury counter, a monster_generic
            // the one lying under it removes. An item or ammunition fires its
            // target alone, at once.)
            const bool delayed = itemIsWeapon(info.item);
            if (info.item != ItemKind::None &&
                (!entity.value("target").empty() || (delayed && !entity.value("killtarget").empty())))
            {
                // What it fires when taken goes through a relay of its own:
                // then a multisource it targets counts it among its inputs
                // like anything else that does.
                LogicRecord relay{};
                relay.kind = static_cast<std::uint8_t>(LogicKind::TriggerRelay);
                relay.useType = kUseToggle;
                relay.waitMs = -1;
                relay.brush = kNoBrush;
                relay.name = nameId("\x01item" + std::to_string(e));
                relay.target = nameId(entity.value("target"));
                if (delayed)
                {
                    relay.killTarget = nameId(entity.value("killtarget"));
                    relay.delayMs = static_cast<std::uint32_t>(std::max(0, millis(numberKey(entity, "delay"))));
                }
                out.records.push_back(relay);
                heard.push_back(LogicSound{kNoSound, kNoSound, kNoSound, kNoSound, kNoSound, kNoSound});
                managerOutputs.emplace_back();
                trainCorners.push_back(kNoCorner);
                actor.target = relay.name;
            }
            double origin[3] = {0, 0, 0}, angles[3] = {0, 0, 0};
            entity.vec3("origin", origin);
            if (!entity.vec3("angles", angles))
                angles[1] = numberKey(entity, "angle");
            for (int a = 0; a < 3; ++a)
                actor.origin[a] = fxFromDouble(origin[a]);
            actor.yaw = static_cast<std::uint16_t>(std::lround(angles[1] * 65536.0 / 360.0));
            // "body" -1 on a scientist is "any head" (rolledBody).
            const int body = rolledBody(entity, e, info);
            actor.body = static_cast<std::uint8_t>(body);
            if (info.item == ItemKind::Tripmine)
                actor.body = 3; // (the mine alone)
            if (info.kind == ActorKind::SporePlant)
            {
                // Its pitch: the map's, "angle" -1 up and -2 down as the
                // engine reads them (and then no yaw); turned a quarter more
                // nose down, its pod points the way the map's pitch looks up
                // (CSporeAmmo::Spawn). Its middle 16 over where it was put.
                double pitch = angles[0];
                if (entity.value("angles").empty())
                {
                    const long angle = std::lround(numberKey(entity, "angle"));
                    if (angle == -1 || angle == -2)
                    {
                        pitch = angle == -1 ? -90.0 : 90.0;
                        actor.yaw = 0;
                    }
                }
                const long tilt = std::lround((pitch - 90.0) * 256.0 / 360.0);
                actor.item = static_cast<std::uint32_t>(((tilt % 256) + 256) % 256);
                actor.origin[2] += fxFromInt(16);
                actor.body = 1;
            }
            if (info.kind == ActorKind::CtfFlag || info.kind == ActorKind::CtfBase)
            {
                // Whose (its goal_no: 1 Black Mesa, 2 Opposing Force), and
                // its skin, which the map chooses.
                const long team = std::lround(numberKey(entity, "goal_no"));
                actor.item |= static_cast<std::uint32_t>(team == 1 || team == 2 ? team : 0);
            }
            if (info.kind == ActorKind::PitWorm)
            {
                // The level its target names it to start at, plus one (0:
                // where it was put). Its skins are its blink's: its own.
                const std::string target = lowered(std::string(entity.value("target")));
                actor.item = target == "pw_leveldead" ? 1u
                             : target == "pw_level1"  ? 2u
                             : target == "pw_level2"  ? 3u
                             : target == "pw_level3"  ? 4u
                                                      : 0u;
            }
            actor.kind = static_cast<std::uint8_t>(info.kind);
            actor.clip = info.startClip.empty() ? 0 : nameHash(info.startClip.c_str());
            actor.flags = info.solid ? kActorSolid : 0;
            actor.light = 24;
            // (The gene worm is unseen until the map calls it up.)
            if (info.kind == ActorKind::GeneWorm)
                actor.light |= kActorLightUnseen;
            // A nuclear bomb: on at the start or not, its wait (-1: used
            // once only), and what it fires as it is switched.
            if (info.kind == ActorKind::NuclearBomb)
            {
                const double wait = numberKey(entity, "wait");
                actor.item = (static_cast<int>(numberKey(entity, "initialstate")) != 0 ? kNukeOn : 0) |
                             (wait == -1 ? kNukeOnce : 0) |
                             (static_cast<std::uint32_t>(std::clamp(std::lround(wait * 10), 0L, 65535L)) << kNukeWaitShift);
                actor.target = nameId(entity.value("target"));
            }
            if (static_cast<int>(numberKey(entity, "spawnflags")) & 16)
                actor.flags |= kActorPrisoner;
            // Scenery the map turns over (c1a4b and c1a4d's bubbles in their
            // pipes: "angles" 180 0 0): a half turn of pitch is a half turn
            // of yaw and one about the way it then faces, which is how a
            // turret under a ceiling is drawn (actorHungOver). The game's
            // models are turned no other way but about the upright.
            if (info.kind == ActorKind::Cycler || info.kind == ActorKind::Generic ||
                info.kind == ActorKind::Furniture)
            {
                auto half = [](double degrees)
                {
                    const long turns = std::lround(std::fmod(std::fabs(degrees), 360.0));
                    return turns == 180 ? 1 : (turns == 0 || turns == 360 ? 0 : -1);
                };
                const int pitch = half(angles[0]), roll = half(angles[2]);
                if (pitch == 1 && roll == 0)
                {
                    actor.flags |= kActorCeiling;
                    actor.yaw = static_cast<std::uint16_t>(actor.yaw + 32768);
                }
                else if (pitch != 0 || roll != 0)
                    ++out.unsupported[std::string(entity.className()) + " tipped (drawn upright)"];
            }
            // (SF_MONSTER_FADECORPSE: its body fades once it has fallen.)
            if (entity.className().rfind("monster_", 0) == 0 && (static_cast<int>(numberKey(entity, "spawnflags")) & 512))
                actor.light |= kActorLightFadeCorpse;
            // (SF_MONSTER_HITMONSTERCLIP, or a monstermaker's
            // SF_MONSTERMAKER_MONSTERCLIP for what it makes: kept out of the
            // map's monster clips.)
            {
                const int flags = static_cast<int>(numberKey(entity, "spawnflags"));
                if ((entity.className().rfind("monster_", 0) == 0 && (flags & 4)) ||
                    (entity.className() == "monstermaker" && (flags & 8)))
                    actor.light |= kActorLightMonsterClip;
            }
            // Drawn see-through to nothing (a render mode other than normal
            // and the glow's, with an amount of 0): unseen until an
            // env_render shows it. (A hologram flickers in by itself.)
            {
                const int mode = static_cast<int>(numberKey(entity, "rendermode"));
                if (mode != 0 && mode != 3 && std::lround(numberKey(entity, "renderamt")) <= 0 &&
                    static_cast<int>(numberKey(entity, "renderfx")) != 16)
                    actor.light |= kActorLightUnseen;
            }
            const std::string actorClass = lowered(entity.className());
            if (info.kind == ActorKind::Xen)
            {
                // Which plant; a light's glow its colour, and what it
                // switches off as it hides.
                std::uint32_t colour = 0x7FFF;
                double rgb[3];
                if (entity.vec3("rendercolor", rgb) && (rgb[0] + rgb[1] + rgb[2]) > 0)
                    colour = (static_cast<std::uint32_t>(std::clamp(rgb[0], 0.0, 255.0)) >> 3) |
                             ((static_cast<std::uint32_t>(std::clamp(rgb[1], 0.0, 255.0)) >> 3) << 5) |
                             ((static_cast<std::uint32_t>(std::clamp(rgb[2], 0.0, 255.0)) >> 3) << 10);
                actor.item = static_cast<std::uint32_t>(info.xen) | (colour << 16);
                if (info.xen == XenPlant::Light)
                    actor.target = nameId(entity.value("target"));
            }
            // (A monster_generic of the player's own shape: its origin is its
            // middle -- genericmonster.cpp gives it the player's box.)
            if (info.kind == ActorKind::Generic)
            {
                const std::string file = lowered(entity.value("model"));
                if (file == "models/holo.mdl" || file == "models/player.mdl")
                    actor.flags |= kActorCentred;
            }
            // They Hunger's headcrab in another shape (made by a maker too):
            // by its model.
            if (activeGame == kGameHunger && info.kind == ActorKind::Headcrab)
                actor.item |= info.file == "models/chicken.mdl"   ? kHeadcrabChicken
                              : info.file == "models/thehand.mdl" ? kHeadcrabHand
                                                                  : 0u;
            // ... and its megasquid, whose body always fades (Spawn's
            // SF_MONSTER_FADECORPSE).
            if (activeGame == kGameHunger && info.kind == ActorKind::Bullsquid && info.file == "models/megasquid.mdl")
            {
                actor.item |= kSquidMega;
                actor.light |= kActorLightFadeCorpse;
            }
            // ... and its baby kelly, a slave in its model.
            if (activeGame == kGameHunger && info.kind == ActorKind::Slave && info.file == "models/babykelly.mdl")
                actor.item |= kSlaveKelly;
            // ... and its Cyber Franklin, an alien grunt in his.
            if (activeGame == kGameHunger && info.kind == ActorKind::AlienGrunt && info.file == "models/franklin2.mdl")
                actor.item |= kGruntFranklin;
            if (info.kind == ActorKind::Grunt)
            {
                // His head and his gun are by what he carries (the model's
                // second and third body groups: four heads, three guns);
                // one in five is dark, and whoever has the launcher always.
                const bool made = info.spare != 0;
                const int spawnflags = made ? 0 : static_cast<int>(numberKey(entity, "spawnflags"));
                int weapons = made ? 0 : static_cast<int>(numberKey(entity, "weapons"));
                weapons = weapons == 0 ? 3 : (weapons & 15);
                const bool shotgun = (weapons & 8) != 0, launcher = (weapons & 4) != 0;
                actor.body = static_cast<std::uint8_t>(gruntBody(entity, info));
                const std::uint32_t skin = (launcher && !shotgun) || e % 5 == 0 ? 1 : 0;
                const std::uint32_t squad = made ? 0 : nameId(entity.value("netname"));
                // (What he sets off, and when: the game's own numbers.)
                const int condition = made ? 0 : std::clamp(static_cast<int>(numberKey(entity, "TriggerCondition")), 0, 15);
                if (condition != 0 && !made)
                    actor.target = nameId(entity.value("TriggerTarget"));
                actor.item = static_cast<std::uint32_t>(weapons) |
                             (static_cast<std::uint32_t>(condition) << kGruntTriggerShift) |
                             (skin << kActorSkinShift) | (squad << kActorSquadShift);
                if (spawnflags & 1)
                    actor.flags |= kActorWaitSeen;
                if (spawnflags & 2)
                    actor.flags |= kActorGag;
                if (spawnflags & 32)
                    actor.flags |= kActorLeader;
                if (spawnflags & 128)
                    actor.flags |= kActorWaitScript;
            }
            else if (info.kind == ActorKind::BigMomma)
            {
                // Her first node: the one her netname names (as a record).
                const std::uint16_t first = nameId(entity.value("netname"));
                actor.item = 0;
                for (std::size_t r = 0; r < out.records.size() && first != 0; ++r)
                {
                    if (out.records[r].name == first &&
                        out.records[r].kind == static_cast<std::uint8_t>(LogicKind::MommaNode))
                    {
                        actor.item = static_cast<std::uint32_t>(r) + 1;
                        break;
                    }
                }
                const int condition = std::clamp(static_cast<int>(numberKey(entity, "TriggerCondition")), 0, 15);
                if (condition != 0)
                    actor.target = nameId(entity.value("TriggerTarget"));
            }
            else if (info.kind == ActorKind::Apache)
            {
                // Where it flies first, as an osprey's; it waits to be
                // switched on (the game's 4 or 64), and leaves no wreck (8).
                const auto corner = cornerOfName.find(std::string(entity.value("target")));
                actor.item = corner != cornerOfName.end() ? static_cast<std::uint32_t>(corner->second) + 1 : 0;
                const int spawnflags = static_cast<int>(numberKey(entity, "spawnflags"));
                if (spawnflags & (4 | 64))
                    actor.flags |= kActorCeiling; // (apache::kActorWaitTrigger)
                if (spawnflags & 8)
                    actor.flags |= kActorAuto;
                // (Decay's flyer: its beams, and what its end sets off.)
                if (activeGame == kGameDecay && actorClass == "monster_alienflyer")
                {
                    actor.flags = static_cast<std::uint8_t>((actor.flags & ~kActorAuto) | kApacheBoss);
                    actor.item = (actor.item & 0xFFFF) |
                                 (static_cast<std::uint32_t>(nameId(entity.value("_beams"))) << kActorSquadShift);
                    actor.target = nameId(entity.value("death_target"));
                }
                // They Hunger's: its boss, and what it sets off when it is
                // down (the only TriggerCondition its apache keeps: 4).
                if (activeGame == kGameHunger)
                {
                    if (actorClass == "monster_th_boss")
                        actor.flags |= kApacheBoss;
                    if (static_cast<int>(numberKey(entity, "TriggerCondition")) == 4)
                        actor.target = nameId(entity.value("TriggerTarget"));
                }
            }
            else if (info.kind == ActorKind::FocusEmitter)
            {
                actor.item = static_cast<std::uint32_t>(nameId(entity.value("_opened"))) << kActorSquadShift;
                actor.target = nameId(entity.value("_broken"));
            }
            else if (info.kind == ActorKind::Osprey)
            {
                // Where it flies to first: the corner it targets (plus one;
                // 0, nowhere). It waits to be switched on, with the game's
                // flag 64.
                const auto corner = cornerOfName.find(std::string(entity.value("target")));
                actor.item = corner != cornerOfName.end() ? static_cast<std::uint32_t>(corner->second) + 1 : 0;
                if (static_cast<int>(numberKey(entity, "spawnflags")) & 64)
                    actor.flags |= kActorCeiling; // (osprey::kActorWaitTrigger)
            }
            else if (actorThinks(actor.kind) && info.spare == 0)
            {
                // A monster as the game has it: its squad (or whom it calls
                // for help), what it sets off and when, and its flags --
                // waits to be seen, says nothing, waits for its script,
                // leads its squad; an alien slave waits to be provoked.
                const int spawnflags = static_cast<int>(numberKey(entity, "spawnflags"));
                const std::uint32_t squad = nameId(entity.value("netname"));
                const int condition = std::clamp(static_cast<int>(numberKey(entity, "TriggerCondition")), 0, 15);
                if (condition != 0)
                    actor.target = nameId(entity.value("TriggerTarget"));
                actor.item |= (static_cast<std::uint32_t>(condition) << kGruntTriggerShift) |
                              (squad << kActorSquadShift);
                if (spawnflags & 1)
                    actor.flags |= kActorWaitSeen;
                if (spawnflags & 2)
                    actor.flags |= kActorGag;
                if (spawnflags & 32)
                    actor.flags |= kActorLeader;
                if (spawnflags & 128)
                    actor.flags |= kActorWaitScript;
                // (A monster_generic: Blue Shift's that turns its head. Its
                // bit 8 is kActorCentred -- the player's and the hologram's
                // models, whose origin is their middle -- not "waits for a
                // script", which one that never walks has no use for: with
                // it, ba_security2's range guard stood a half-height up, on
                // his counter.)
                if (info.kind == ActorKind::Generic)
                {
                    const std::string file = lowered(entity.value("model"));
                    const bool centred = file == "models/holo.mdl" || file == "models/player.mdl";
                    actor.flags = static_cast<std::uint8_t>((actor.flags & ~(kActorLeader | kActorCentred)) |
                                                            ((spawnflags & 8) ? kActorHeadTurns : 0) |
                                                            (centred ? kActorCentred : 0));
                    if (activeGame == kGameDecay &&
                        (file == "models/wheelchair_sci.mdl" || file == "models/scientist_rosenberg.mdl"))
                        actor.item |= kGenericDoctor;
                }
                if (info.kind == ActorKind::Slave && (spawnflags & 64))
                    actor.flags |= kActorCeiling; // (HlAiMonsters.hpp: slave::kActorWaitProvoked)
                // One of the people before the disaster: will not follow.
                if ((spawnflags & 256) && info.kind != ActorKind::Generic)
                    actor.item |= kPersonPreDisaster;
                // Blue Shift's Rosenberg: a scientist with a voice of his own.
                if (lowered(entity.className()) == "monster_rosenberg")
                    actor.item |= kPersonRosenberg;
                if (lowered(entity.className()) == "monster_wheelchair")
                    actor.item |= kPersonKeller;
                // (In Decay each of the two is in a model of one head.)
                if (activeGame == kGameDecay && info.kind == ActorKind::Scientist &&
                    (actor.item & (kPersonRosenberg | kPersonKeller)))
                    actor.body = 0;
                if (activeGame == kGameHunger && info.kind == ActorKind::Guard)
                    hungerGuard(actor, spawnflags, e);
                // How a monster_generic is drawn: see-through (the game's
                // render modes 2 and 5), or as its hologram (renderfx 16).
                if (info.kind == ActorKind::Generic)
                    actor.item |= lookOf(entity, actor) << kActorLookShift;
                // (Luther's head is darker: the model's second skin. Not
                // They Hunger's civilian's third, who has no Luther.)
                if (info.kind == ActorKind::Scientist && actor.body % 4 == 2 && info.file != "models/civ.mdl" &&
                    lutherDarker((actor.item >> kActorSkinShift) & 0xFFu))
                    actor.item |= 1u << kActorSkinShift;
                // Otis: his head (the map's "head", -1 any: one picked, the
                // same every cook) 3 a step, his gun ("bodystate": 0
                // holstered, 1 drawn, 2 a donut; -1 holstered or drawn) 1.
                if (info.kind == ActorKind::Otis)
                    actor.body = static_cast<std::uint8_t>(otisBody(entity, e));
                // The drill sergeant: nothing in his hand, whatever the map's
                // "body" (his Spawn's: drill.mdl's first, blank).
                if (info.kind == ActorKind::DrillSergeant)
                    actor.body = 0;
                // A soldier of the player's side: hgrunt_opfor.mdl's head,
                // torso and gun (1, 8 and 32 a step), from the map's "head"
                // (-1: by his gun, as Spawn picks) and "weapons" (MP5 1,
                // grenades 2, launcher 4, shotgun 8, SAW 16: the first gun
                // of MP5, shotgun, SAW); his grenades in the item's bits, as
                // a grunt's (its lowest is one of the people's, not the MP5).
                if (info.kind == ActorKind::GruntAlly)
                {
                    const int weapons = static_cast<int>(numberKey(entity, "weapons"));
                    actor.body = static_cast<std::uint8_t>(gruntAllyBody(entity, e));
                    actor.item |= static_cast<std::uint32_t>(weapons) & (kGruntGrenades | kGruntLauncher);
                }
                if (info.kind == ActorKind::Zombie && actorClass == "monster_zombie_soldier")
                    actor.item |= kZombieSoldier;
                if (info.kind == ActorKind::Zombie && activeGame == kGameHunger)
                    hungerZombie(actor, entity);
                // A Black Ops: massn.mdl's head (the map's "head": 0 white,
                // 1 black, 2 goggles; -1 any) and gun (3 a step: MP5,
                // sniper rifle, none) by "weapons" (a grunt's bits, 8 the
                // sniper rifle; none set: an MP5 and grenades).
                if (info.kind == ActorKind::MaleAssassin)
                {
                    int weapons = static_cast<int>(numberKey(entity, "weapons"));
                    weapons = weapons == 0 ? 3 : weapons;
                    actor.body = static_cast<std::uint8_t>(massnBody(entity, e));
                    actor.item |= static_cast<std::uint32_t>(weapons) & (kGruntMp5 | kGruntGrenades | kGruntLauncher);
                    if (!(weapons & 1) && (weapons & 8))
                        actor.item |= kMassnSniper;
                }
                // A torch ally: hgrunt_torch.mdl's one part of many is what
                // is in his hands -- his Desert Eagle (0), his torch (1),
                // nothing (2) -- by the map's "weapons" (Desert Eagle 1,
                // torch 2; none set is the Desert Eagle), the torch's if
                // both.
                if (info.kind == ActorKind::TorchAlly)
                {
                    int weapons = static_cast<int>(numberKey(entity, "weapons"));
                    weapons = weapons == 0 ? 1 : weapons;
                    actor.body = static_cast<std::uint8_t>(torchBody(entity));
                    if (weapons & 1)
                        actor.item |= kTorchEagle;
                }
                // A shock trooper: a grunt's MP5 and grenades, whatever the
                // map says (Spawn), and the roach on his arm.
                if (info.kind == ActorKind::ShockTrooper)
                {
                    actor.item |= kGruntMp5 | kGruntGrenades;
                    actor.body = 0;
                }
                if (actorClass == "monster_op4loader")
                    actor.item |= kGenericUnhurt;
                // A pit drone: the spikes on its head (pit_drone.mdl's second
                // group: 1 all six, one more for each fewer, 0 none) as
                // many as the map's "initammo" (the Unified SDK's: none set,
                // none -- it grows them when it first fights).
                if (info.kind == ActorKind::PitDrone)
                {
                    actor.body = static_cast<std::uint8_t>(droneBody(entity));
                }
                // Their medic: hgrunt_medic.mdl's head (1 a step: the map's
                // "head", -1 either) and what is in his hand (2 a step: his
                // Desert Eagle, Glock, needle, nothing) -- the map's
                // "weapons" (Desert Eagle 1, Glock 2, needle 4; none set, a
                // Glock; the Glock over the Desert Eagle). No grenades.
                if (info.kind == ActorKind::MedicAlly)
                {
                    actor.body = static_cast<std::uint8_t>(medicBody(entity, e));
                }
            }
            else if (activeGame == kGameHunger && info.spare != 0 && info.kind == ActorKind::Zombie)
            {
                // (A zombie a maker makes: its maker's voice and pace.)
                hungerZombie(actor, entity);
            }
            else if (activeGame == kGameHunger && info.spare != 0 && isPersonKind(info.kind))
            {
                // One of They Hunger's people a maker makes: its maker's
                // flags are his (its MakeMonster passes them on) -- before
                // the disaster (256), a zombie cop (64). (Its other bits are
                // its own: on from the start, one each use.)
                const int spawnflags = static_cast<int>(numberKey(entity, "spawnflags"));
                if (spawnflags & 256)
                    actor.item |= kPersonPreDisaster;
                if (info.kind == ActorKind::Guard)
                    hungerGuard(actor, spawnflags, e);
            }
            else if (activeGame == kGameHunger && info.spare != 0 &&
                     (info.kind == ActorKind::Houndeye || info.kind == ActorKind::Slave ||
                      info.kind == ActorKind::AlienGrunt))
            {
                // (Its houndeyes, slaves and alien grunts a maker makes: its
                // maker's 256 is theirs too -- to bite instead of blasting,
                // not to zap, never to fire a hornet.)
                if (static_cast<int>(numberKey(entity, "spawnflags")) & 256)
                    actor.item |= kPersonPreDisaster;
            }
            else if (info.kind == ActorKind::Sitter && actor.body % 4 == 2 && info.file != "models/civ.mdl")
            {
                if (lutherDarker((actor.item >> kActorSkinShift) & 0xFFu))
                    actor.item |= 1u << kActorSkinShift;
            }
            else if (activeGame == kGameHunger && actorClass == "monster_scientist_dead" && actor.body % 4 == 2 &&
                     ((actor.item >> kActorSkinShift) & 0xFFu) == 0)
            {
                // (They Hunger's dead Luther is darker too, over the first.)
                actor.item |= 1u << kActorSkinShift;
            }
            else if (actorClass == "monster_hgrunt_dead" || actorClass == "monster_hevsuit_dead" ||
                     actorClass == "monster_massassin_dead" || actorClass == "monster_human_grunt_ally_dead")
            {
                actor.body = static_cast<std::uint8_t>(deadBody(actorClass, entity, body));
            }
            else if (actorClass == "monster_cleansuit_scientist_dead")
            {
                // (Its head by "body", as a scientist's; Luther's darker.)
                actor.body = static_cast<std::uint8_t>(deadBody(actorClass, entity, actor.body));
                if (actor.body == 2)
                    actor.item |= 1u << kActorSkinShift;
            }
            else if (info.kind == ActorKind::Tripmine)
            {
                // The mine alone (the model is the one held, hands and all),
                // pointing as the map has it; on at once, or after a while.
                actor.body = 3;
                // (Tipped right over is turned round: the model is drawn
                // by which way it faces alone.)
                double pitch = std::remainder(angles[0], 360.0);
                if (std::fabs(pitch) > 90)
                {
                    pitch = (pitch > 0 ? 180 : -180) - pitch;
                    actor.yaw = static_cast<std::uint16_t>(actor.yaw + 32768);
                }
                actor.item = static_cast<std::uint32_t>(
                    static_cast<std::uint8_t>(static_cast<std::int8_t>(std::lround(pitch * 256.0 / 360.0))));
                if (static_cast<int>(numberKey(entity, "spawnflags")) & 1)
                    actor.flags |= kActorQuick;
            }
            if (activeGame == kGameDecay && info.kind == ActorKind::Item && actorClass.rfind("weapon_", 0) == 0)
            {
                // Put there for one of the two players: nobody else's.
                const int whose = static_cast<int>(numberKey(entity, "player_index"));
                actor.flags |= whose == 1 ? kItemForFirst : whose == 2 ? kItemForSecond : 0;
            }
            if (isTurret(actor.kind))
            {
                // Under a ceiling or on a floor; out by itself at the sight
                // of someone, or only when it is switched on; and what it
                // sets off as it comes out, folds away and is destroyed.
                const int spawnflags = static_cast<int>(numberKey(entity, "spawnflags"));
                if (static_cast<int>(numberKey(entity, "orientation")) == 1)
                    actor.flags |= kActorCeiling;
                if ((spawnflags & 32) && !(spawnflags & 64))
                    actor.flags |= kActorAuto;
                actor.target = nameId(entity.value("target"));
                // (Decay's: or only once it is destroyed. dy_hazard's way
                // out is opened when its last two are.)
                if (activeGame == kGameDecay && actor.target == 0 && static_cast<int>(numberKey(entity, "TriggerCondition")) == 4)
                {
                    actor.target = nameId(entity.value("TriggerTarget"));
                    actor.item |= 4u << kGruntTriggerShift;
                }
            }
            if (info.kind == ActorKind::Tentacle)
            {
                // How far round it may turn from where it was put ("sweeparc"
                // is the whole of it), and what its taps sound of ("sound").
                const long arc = std::clamp(std::lround(numberKey(entity, "sweeparc") / 2), 0L, 180L);
                const long tap = std::lround(numberKey(entity, "sound"));
                const std::uint32_t taps = tap == 1 ? kTentacleTapDirt
                                           : tap == 2 ? kTentacleTapWater
                                           : tap == -1 ? kTentacleTapNone
                                                       : kTentacleTapSilo;
                actor.item = (actor.item & 0xFFFFu) | (static_cast<std::uint32_t>(arc) << kTentacleArcShift) |
                             (taps << kTentacleTapShift);
            }
            if (activeGame == kGameHunger && info.spare == 0 && actorHealthKind(static_cast<std::uint8_t>(info.kind)))
            {
                // They Hunger's Spawn takes the map's "health" over the
                // game's: in its squad's bits, which it never has.
                const long health = std::clamp(std::lround(numberKey(entity, "health")), 0L, 0xFFFFL);
                actor.item = (actor.item & 0xFFFFu) | (static_cast<std::uint32_t>(health) << kActorSquadShift);
            }
            if (info.spare != 0)
            {
                // A maker's children: places kept, nobody in them yet.
                actor.flags |= kActorDormant;
                const int record = out.recordOfEntity[e];
                const int here = std::min(info.spare, kMakerPlacesInPlace);
                if (record >= 0)
                {
                    out.records[record].extra[0] = static_cast<std::uint32_t>(out.actors.size());
                    out.records[record].extra[1] = static_cast<std::uint32_t>(here);
                    if (info.spare > here)
                        makerMore.push_back({record, info.spare - here, actor});
                }
                for (int n = 1; n < here; ++n)
                    out.actors.push_back(actor);
            }
            if (actorClass == "monster_grunt_repel" || actorClass == "monster_grunt_ally_repel" ||
                actorClass == "monster_medic_ally_repel" || actorClass == "monster_torch_ally_repel" ||
                actorClass == "monster_assassin_repel")
            {
                // Kept for him, not there until his rope is used: his record
                // (LogicKind::Repel) knows the place.
                actor.flags |= kActorDormant;
                actor.name = 0;
                const int record = out.recordOfEntity[e];
                if (record >= 0)
                    out.records[record].extra[0] = static_cast<std::uint32_t>(out.actors.size());
            }
            if (info.kind == ActorKind::MaleAssassin && out.recordOfEntity[e] >= 0 &&
                out.records[out.recordOfEntity[e]].kind == static_cast<std::uint8_t>(LogicKind::StandGround))
                out.records[out.recordOfEntity[e]].extra[0] = static_cast<std::uint32_t>(out.actors.size());
            if (info.kind == ActorKind::Boid && lowered(entity.className()) == "monster_flyer_flock")
            {
                // SpawnFlock: iFlockSize boids within flFlockRadius about it
                // (by the map's own numbers, the same each cook), the first
                // their leader -- the others know it by its number.
                const int size = std::clamp(static_cast<int>(numberKey(entity, "iFlockSize", 8)), 1, 12);
                const double radius = std::max(16.0, numberKey(entity, "flFlockRadius", 128));
                const std::uint32_t leader = static_cast<std::uint32_t>(out.actors.size()) + 1;
                std::uint32_t roll = static_cast<std::uint32_t>(e) * 2654435761u + 12345u;
                auto next = [&]() { roll = roll * 1664525u + 1013904223u; return static_cast<double>(roll >> 8) / 16777216.0; };
                for (int n = 0; n < size; ++n)
                {
                    ActorRecord one = actor;
                    one.origin[0] = fxFromDouble(origin[0] + (next() * 2 - 1) * radius);
                    one.origin[1] = fxFromDouble(origin[1] + (next() * 2 - 1) * radius);
                    one.origin[2] = fxFromDouble(origin[2] + next() * 16);
                    one.item = n == 0 ? 0 : leader;
                    one.name = 0;
                    one.target = 0;
                    out.actors.push_back(one);
                }
                continue;
            }
            {
                // What it says when asked to follow, and to stop, if the map
                // gives it lines of its own (a group, or one line after a '!').
                const std::string use(entity.value("UseSentence")), unuse(entity.value("UnUseSentence"));
                if (!use.empty() || !unuse.empty())
                {
                    auto lineOf = [&](const std::string &said) -> std::uint16_t
                    {
                        if (said.empty())
                            return kOwnLineNone;
                        const int index = said[0] == '!' ? sentenceIndex(said.substr(1)) : groupIndex(said);
                        return index < 0 ? kOwnLineNone : static_cast<std::uint16_t>(index);
                    };
                    const std::uint16_t lines[2] = {lineOf(use), lineOf(unuse)};
                    if (lines[0] != kOwnLineNone || lines[1] != kOwnLineNone)
                        ownLines.insert(ownLines.end(),
                                        {static_cast<std::uint16_t>(out.actors.size()), lines[0], lines[1]});
                }
            }
            if (madeForPs2() && info.kind == ActorKind::Pose)
            {
                // What of a wall unit it is, and which records say so; a
                // still model of the map's hangs where it is.
                const std::string unit = lowered(entity.className());
                const PosePart part = unit == "item_healthcharger" ? PosePart::HealthArm
                                      : unit == "item_recharge"    ? PosePart::SuitArm
                                      : unit == "item_eyescanner"  ? PosePart::Scanner
                                      : info.file == "models/health_charger_both.mdl" && unit == "_unitglass"
                                          ? PosePart::Tank
                                      : unit == "_unitglass" || info.file == "models/eye_scanner_broken.mdl"
                                          ? PosePart::Still
                                      : unit == "item_generic" ? PosePart::Hangs
                                                               : PosePart::None;
                actor.item |= static_cast<std::uint32_t>(part) << kPosePartShift | lookOf(entity, actor) << kActorLookShift;
            }
            if (info.spare == 0 && !(actor.flags & kActorDormant))
                out.actorOfEntity[e] = static_cast<int>(out.actors.size());
            out.actors.push_back(actor);
            if (info.kind == ActorKind::Nihilanth)
            {
                // The places for its friends, after it (nihilanth::kFriends):
                // three alien slaves, three controllers, not there until it
                // calls them up.
                const auto slave = std::find(models.begin(), models.end(), std::string("islave"));
                const auto controller = std::find(models.begin(), models.end(), std::string("controller"));
                for (int n = 0; slave != models.end() && controller != models.end() && n < 6; ++n)
                {
                    ActorRecord friendly = actor;
                    friendly.model = static_cast<std::uint16_t>((n < 3 ? slave : controller) - models.begin());
                    friendly.name = 0;
                    friendly.kind = static_cast<std::uint8_t>(n < 3 ? ActorKind::Slave : ActorKind::Controller);
                    friendly.clip = nameHash(n < 3 ? "idle1" : "float");
                    friendly.flags = kActorSolid | kActorDormant;
                    friendly.item = 0;
                    friendly.target = 0;
                    friendly.body = 0;
                    out.actors.push_back(friendly);
                }
            }
            if (info.kind == ActorKind::NuclearBomb)
            {
                // Its timer and its button, after it (nuclearBombTick sets
                // their skins): where it is, in nobody's way. On, its timer
                // counts from its first skin and its button is lit; off, the
                // timer shows its last.
                const bool on = (actor.item & kNukeOn) != 0;
                for (int n = 0; n < 2; ++n)
                {
                    const auto file = std::find(models.begin(), models.end(), std::string(n == 0 ? "nuke_timer" : "nuke_button"));
                    if (file == models.end())
                        continue;
                    ActorRecord part = actor;
                    part.model = static_cast<std::uint16_t>(file - models.begin());
                    part.name = 0;
                    part.kind = static_cast<std::uint8_t>(ActorKind::Pose);
                    part.clip = 0;
                    part.flags = 0;
                    part.item = static_cast<std::uint32_t>(n == 0 ? (on ? 0 : 3) : (on ? 1 : 0)) << kActorSkinShift;
                    part.target = 0;
                    part.body = 0;
                    out.actors.push_back(part);
                }
            }
            if (info.kind == ActorKind::GeneWorm)
            {
                // The places for the shock troopers it lets through, after
                // it (geneworm::kTroopers): not there until then. (As a
                // shock trooper is placed: his MP5 and grenades.)
                const auto trooper = std::find(models.begin(), models.end(), std::string("strooper"));
                for (int n = 0; trooper != models.end() && n < 4; ++n)
                {
                    ActorRecord through = actor;
                    through.model = static_cast<std::uint16_t>(trooper - models.begin());
                    through.name = 0;
                    through.kind = static_cast<std::uint8_t>(ActorKind::ShockTrooper);
                    through.clip = nameHash("idle1");
                    through.flags = kActorSolid | kActorDormant;
                    through.light = 24;
                    through.item = kGruntMp5 | kGruntGrenades;
                    through.target = 0;
                    through.body = 0;
                    out.actors.push_back(through);
                }
            }
            if (info.kind == ActorKind::BigMomma)
            {
                // The places for her young, after her (momma::kChildren):
                // baby crabs, not there until she lays them.
                const auto crab = std::find(models.begin(), models.end(), std::string("baby_headcrab"));
                for (int n = 0; crab != models.end() && n < 6; ++n)
                {
                    ActorRecord child = actor;
                    child.model = static_cast<std::uint16_t>(crab - models.begin());
                    child.name = 0;
                    child.kind = static_cast<std::uint8_t>(ActorKind::BabyCrab);
                    child.clip = nameHash("idle1");
                    child.flags = kActorSolid | kActorDormant;
                    child.item = 0;
                    child.target = 0;
                    child.body = 0;
                    out.actors.push_back(child);
                }
            }
        }
        // (After everything else, so that no other actor is moved: what a
        // soldier drops when he dies -- his gun, and a launcher's grenades --
        // where he stands, there but not yet: HlGrunt.hpp finds them by
        // that place.)
        for (const Entity &entity : entities)
        {
            const std::string soldier = unroped(lowered(entity.className()));
            const bool massn = soldier == "monster_male_assassin";
            if (soldier != "monster_human_grunt" && !massn)
                continue;
            int weapons = static_cast<int>(numberKey(entity, "weapons"));
            weapons = weapons == 0 ? 3 : (weapons & 15);
            // (A Black Ops' bit 8 is his sniper rifle, held if he has no
            // MP5.)
            const bool sniper = massn && !(weapons & 1) && (weapons & 8) != 0;
            double origin[3] = {0, 0, 0};
            entity.vec3("origin", origin);
            const bool shotgun = !massn && (weapons & 8) != 0;
            const struct
            {
                bool wanted;
                const char *model;
                ItemKind item;
            } kDrops[] = {{!massn || (weapons & 1) != 0, shotgun ? "w_shotgun" : "w_9mmar",
                           shotgun ? ItemKind::Shotgun : ItemKind::Mp5},
                          {sniper, "w_m40a1", ItemKind::Sniper},
                          {(weapons & 4) != 0, "w_argrenade", ItemKind::ArGrenades}};
            for (const auto &drop : kDrops)
            {
                const auto found = std::find(models.begin(), models.end(), std::string(drop.model));
                if (!drop.wanted || found == models.end())
                    continue;
                ActorRecord item{};
                item.model = static_cast<std::uint16_t>(found - models.begin());
                for (int a = 0; a < 3; ++a)
                    item.origin[a] = fxFromDouble(origin[a]);
                item.kind = static_cast<std::uint8_t>(ActorKind::Item);
                item.clip = nameHash("idle");
                item.flags = kActorDormant;
                item.light = 24;
                item.item = static_cast<std::uint32_t>(drop.item);
                out.actors.push_back(item);
            }
        }
        // (... and their medic's pistol, his Glock or his Desert Eagle; and
        // Otis's Desert Eagle, unless he holds his donut.)
        for (const Entity &entity : entities)
        {
            const std::string cls = unroped(lowered(entity.className()));
            const bool otis = cls == "monster_otis";
            const bool torch = cls == "monster_human_torch_ally";
            if (cls != "monster_human_medic_ally" && !otis && !torch)
                continue;
            int weapons = static_cast<int>(numberKey(entity, "weapons"));
            weapons = weapons == 0 ? (torch ? 1 : 2) : weapons;
            const bool glock = !otis && !torch && (weapons & 2) != 0;
            const bool eagle = otis ? static_cast<int>(numberKey(entity, "bodystate", -1)) != 2 : !glock && (weapons & 1) != 0;
            const auto found =
                std::find(models.begin(), models.end(), std::string(glock ? "w_9mmhandgun" : "w_desert_eagle"));
            if (!(glock || eagle) || found == models.end())
                continue;
            double origin[3] = {0, 0, 0};
            entity.vec3("origin", origin);
            ActorRecord item{};
            item.model = static_cast<std::uint16_t>(found - models.begin());
            for (int a = 0; a < 3; ++a)
                item.origin[a] = fxFromDouble(origin[a]);
            item.kind = static_cast<std::uint8_t>(ActorKind::Item);
            item.clip = nameHash("idle");
            item.flags = kActorDormant;
            item.light = 24;
            item.item = static_cast<std::uint32_t>(glock ? ItemKind::Glock : ItemKind::Eagle);
            out.actors.push_back(item);
        }
        // (... and one of the player's side's, the same, his SAW too.)
        for (const Entity &entity : entities)
        {
            if (unroped(lowered(entity.className())) != "monster_human_grunt_ally")
                continue;
            const int weapons = static_cast<int>(numberKey(entity, "weapons"));
            double origin[3] = {0, 0, 0};
            entity.vec3("origin", origin);
            const struct
            {
                bool wanted;
                const char *model;
                ItemKind item;
            } kDrops[] = {{(weapons & 1) != 0, "w_9mmar", ItemKind::Mp5},
                          {!(weapons & 1) && (weapons & 8) != 0, "w_shotgun", ItemKind::Shotgun},
                          {!(weapons & 1) && !(weapons & 8) && (weapons & 16) != 0, "w_saw", ItemKind::M249},
                          {(weapons & 4) != 0, "w_argrenade", ItemKind::ArGrenades}};
            for (const auto &drop : kDrops)
            {
                const auto found = std::find(models.begin(), models.end(), std::string(drop.model));
                if (!drop.wanted || found == models.end())
                    continue;
                ActorRecord item{};
                item.model = static_cast<std::uint16_t>(found - models.begin());
                for (int a = 0; a < 3; ++a)
                    item.origin[a] = fxFromDouble(origin[a]);
                item.kind = static_cast<std::uint8_t>(ActorKind::Item);
                item.clip = nameHash("idle");
                item.flags = kActorDormant;
                item.light = 24;
                item.item = static_cast<std::uint32_t>(drop.item);
                out.actors.push_back(item);
            }
        }
        // (And after even those: a guard's pistol, likewise -- barney.cpp's
        // DropItem when he is killed. HlAiPeople.hpp finds it by his place.)
        for (const Entity &entity : entities)
        {
            if (lowered(entity.className()) != "monster_barney")
                continue;
            const auto found = std::find(models.begin(), models.end(), std::string("w_9mmhandgun"));
            if (found == models.end())
                continue;
            double origin[3] = {0, 0, 0};
            entity.vec3("origin", origin);
            ActorRecord item{};
            item.model = static_cast<std::uint16_t>(found - models.begin());
            for (int a = 0; a < 3; ++a)
                item.origin[a] = fxFromDouble(origin[a]);
            item.kind = static_cast<std::uint8_t>(ActorKind::Item);
            item.clip = nameHash("idle");
            item.flags = kActorDormant;
            item.light = 24;
            item.item = static_cast<std::uint32_t>(ItemKind::Glock);
            out.actors.push_back(item);
        }
        // (... and what a box or a crate has in it, where its middle is at
        // rest: HlLogic.hpp's breakIt finds it by that, and puts it where
        // the box then is -- the game's Create at VecBModelOrigin.)
        for (const Entity &entity : entities)
        {
            const ItemClass *what = spawnObjectOf(entity);
            const std::string text(entity.value("model"));
            const int index = text.size() >= 2 && text[0] == '*' ? std::atoi(text.c_str() + 1) : 0;
            if (what == nullptr || index <= 0 || index >= static_cast<int>(bsp.models.size()))
                continue;
            std::string file = what->file;
            file = file.substr(file.find('/') + 1);
            file = file.substr(0, file.rfind('.'));
            const auto found = std::find(models.begin(), models.end(), file);
            if (found == models.end())
                continue;
            const BspModel &model = bsp.models[index];
            double origin[3] = {0, 0, 0};
            entity.vec3("origin", origin);
            ActorRecord item{};
            item.model = static_cast<std::uint16_t>(found - models.begin());
            for (int a = 0; a < 3; ++a)
                item.origin[a] = fxFromDouble(origin[a] + (double(model.mins[a]) + model.maxs[a]) / 2);
            item.kind = static_cast<std::uint8_t>(ActorKind::Item);
            item.clip = nameHash(what->kind == ItemKind::Tripmine ? "ground" : "idle");
            if (what->kind == ItemKind::Tripmine)
                item.body = 3; // (the mine alone, as a placed one)
            item.flags = kActorDormant;
            item.light = 24;
            item.item = static_cast<std::uint32_t>(what->kind);
            out.actors.push_back(item);
        }

        // (And last of all, a maker's places past its first three: level
        // version 66's.)
        for (const MakerMore &more : makerMore)
        {
            out.records[more.record].extra[3] =
                static_cast<std::uint32_t>(out.actors.size()) | (static_cast<std::uint32_t>(more.count) << 16);
            for (int n = 0; n < more.count; ++n)
                out.actors.push_back(more.actor);
        }

        // (Who a count of shots is of.)
        for (std::size_t e = 0; e < entities.size(); ++e)
        {
            if (out.recordOfEntity[e] < 0 || lowered(entities[e].className()) != "_hitcounter")
                continue;
            for (std::size_t o = 0; o < entities.size(); ++o)
                if (entities[o].value("_hits") == entities[e].value("_of") && out.actorOfEntity[o] >= 0)
                    out.records[static_cast<std::size_t>(out.recordOfEntity[e])].extra[2] = static_cast<std::uint32_t>(out.actorOfEntity[o]) + 1;
        }

        // (The wall units: which actors they are, and which arc.)
        for (std::size_t e = 0; madeForPs2() && e < entities.size(); ++e)
        {
            const std::string_view own = entities[e].value("_unit");
            const int record = out.recordOfEntity[e];
            const auto kept = [](int index) { return index < 0 ? 0u : static_cast<std::uint32_t>(index) + 1; };
            if (record < 0)
                continue;
            LogicRecord &unit = out.records[static_cast<std::size_t>(record)];
            if (unit.kind == static_cast<std::uint8_t>(LogicKind::EyeScanner))
                unit.extra[3] = kept(out.actorOfEntity[e]);
            if (own.empty())
                continue;
            unit.extra[1] = kept(out.actorOfEntity[e]);
            for (std::size_t o = 0; o < entities.size(); ++o)
            {
                if (entities[o].value("_of") != own)
                    continue;
                const bool arc = lowered(entities[o].className()) == "env_beam";
                if (arc == (unit.kind == static_cast<std::uint8_t>(LogicKind::SuitCharger)))
                    unit.extra[2] = kept(arc ? out.recordOfEntity[o] : out.actorOfEntity[o]);
            }
        }

        // (And after even those, the can each soda machine gives, kept
        // dormant where the machine is: the game's never has two out at once
        // -- the next only once this one is taken. The machine's record
        // keeps which actor it is, plus one, in extra[1].)
        {
            const auto can = std::find(models.begin(), models.end(), std::string("can"));
            for (std::size_t r = 0; can != models.end() && r < out.records.size(); ++r)
            {
                LogicRecord &machine = out.records[r];
                if (machine.kind != static_cast<std::uint8_t>(LogicKind::Beverage))
                    continue;
                ActorRecord item{};
                item.model = static_cast<std::uint16_t>(can - models.begin());
                for (int a = 0; a < 3; ++a)
                    item.origin[a] = machine.move[a];
                item.kind = static_cast<std::uint8_t>(ActorKind::Item);
                item.clip = nameHash("idle");
                item.flags = kActorDormant;
                item.light = 24;
                item.item = static_cast<std::uint32_t>(ItemKind::SodaCan);
                machine.extra[1] = static_cast<std::uint32_t>(out.actors.size()) + 1;
                out.actors.push_back(item);
            }
        }

        // (And last, the roaches a map's shock troopers drop, asleep till one
        // falls -- roach::release: one for each placed, and up to three for
        // each maker of them, sixteen at the most -- where the first of them
        // stands. A dead roach lies where it died, as the game's does, so
        // its place is not given again: of5a3's sixteen troopers each have
        // their own.)
        {
            const auto roachModel = std::find(models.begin(), models.end(), std::string("w_shock_rifle"));
            int roaches = 0;
            const double *first = nullptr;
            double firstAt[3] = {0, 0, 0};
            for (const Entity &entity : entities)
            {
                const ActorInfo info = actorOf(entity);
                if (!info.is || (info.kind != ActorKind::ShockTrooper && info.kind != ActorKind::GeneWorm))
                    continue;
                // (A gene worm's: as many as it has troopers to let through.)
                roaches += info.kind == ActorKind::GeneWorm ? 4 : (info.spare != 0 ? std::min(info.spare, 3) : 1);
                if (first == nullptr && entity.vec3("origin", firstAt))
                    first = firstAt;
            }
            roaches = std::min(roaches, 16);
            for (int n = 0; roachModel != models.end() && first != nullptr && n < roaches; ++n)
            {
                ActorRecord roach{};
                roach.model = static_cast<std::uint16_t>(roachModel - models.begin());
                for (int a = 0; a < 3; ++a)
                    roach.origin[a] = fxFromDouble(first[a]);
                roach.kind = static_cast<std::uint8_t>(ActorKind::ShockRoach);
                roach.clip = nameHash("idle1");
                roach.flags = kActorSolid | kActorDormant;
                roach.light = 24;
                out.actors.push_back(roach);
            }
        }

        // (And after all, on a map of a match, the boxes its players leave
        // what they held in when they die, asleep till one does: HlNetGame.hpp
        // takes the map's dormant weaponboxes for them, one after another.)
        {
            const auto box = std::find(models.begin(), models.end(), std::string("w_weaponbox"));
            for (int n = 0; box != models.end() && isMultiplayerMap(entities) && n < hldata::kNetBoxes; ++n)
            {
                ActorRecord item{};
                item.model = static_cast<std::uint16_t>(box - models.begin());
                item.kind = static_cast<std::uint8_t>(ActorKind::Item);
                item.clip = nameHash("idle");
                item.flags = kActorDormant;
                item.light = 24;
                item.item = static_cast<std::uint32_t>(ItemKind::Weaponbox);
                out.actors.push_back(item);
            }
        }

        // Where a train is driven from (CFuncTrainControls::Find and the
        // train's SetControls): the box of the func_traincontrols that names
        // it, as it is at the start, which is the train's own space as built.
        for (std::size_t c = 0; c < entities.size(); ++c)
        {
            const Entity &controls = entities[c];
            if (controls.className() != "func_traincontrols" || controls.value("target").empty())
                continue;
            const std::string text(controls.value("model"));
            const int index = text.size() >= 2 && text[0] == '*' ? std::atoi(text.c_str() + 1) : 0;
            if (index <= 0 || index >= static_cast<int>(bsp.models.size()))
                continue;
            const BspModel &model = bsp.models[index];
            double at[3] = {0, 0, 0};
            controls.vec3("origin", at);
            for (std::size_t t = 0; t < entities.size(); ++t)
            {
                const int r = out.recordOfEntity[t];
                if (r < 0 || entities[t].value("targetname") != controls.value("target") ||
                    out.records[r].kind != static_cast<std::uint8_t>(LogicKind::TrackTrain))
                    continue;
                for (int a = 0; a < 3; ++a)
                {
                    out.records[r].mins[a] = static_cast<std::int16_t>(
                        std::clamp(std::floor(model.mins[a] + at[a]), -32768.0, 32767.0));
                    out.records[r].maxs[a] = static_cast<std::int16_t>(
                        std::clamp(std::ceil(model.maxs[a] + at[a]), -32768.0, 32767.0));
                }
                break;
            }
        }

        // Lists. A multi_manager's outputs are known; a multisource's inputs
        // are every record that targets it, which needs all the records first.
        for (std::size_t r = 0; r < out.records.size(); ++r)
        {
            LogicRecord &record = out.records[r];
            if (record.kind == static_cast<std::uint8_t>(LogicKind::Train) ||
                record.kind == static_cast<std::uint8_t>(LogicKind::GunTarget) ||
                record.kind == static_cast<std::uint8_t>(LogicKind::TrackTrain) ||
                record.kind == static_cast<std::uint8_t>(LogicKind::SpriteTrain))
            {
                record.firstAux = trainCorners[r];
                record.auxCount = 0;
                continue;
            }
            record.firstAux = static_cast<std::uint16_t>(out.aux.size());
            if (record.kind == static_cast<std::uint8_t>(LogicKind::MultiManager))
            {
                for (const ManagerOutput &output : managerOutputs[r])
                    out.aux.push_back(LogicAux{output.target, 0, output.delayMs});
            }
            else if (record.kind == static_cast<std::uint8_t>(LogicKind::PlayerEquip) && equipLists.count(r) != 0)
            {
                for (const LogicAux &entry : equipLists[r])
                    out.aux.push_back(entry);
            }
            else if (ownLists.count(r) != 0)
            {
                for (const LogicAux &entry : ownLists[r])
                    out.aux.push_back(entry);
            }
            else if (record.kind == static_cast<std::uint8_t>(LogicKind::Speaker) && r < speakerLinesOf.size())
            {
                for (const std::uint16_t line : speakerLinesOf[r])
                    out.aux.push_back(LogicAux{line, 0, 0});
            }
            else if (record.kind == static_cast<std::uint8_t>(LogicKind::Mark) && markLists.count(r) != 0)
            {
                // A cut mark's: its pieces, as bytes (MarkPiecesHead).
                const std::vector<std::uint8_t> &bytes = markLists[r];
                for (std::size_t at = 0; at + sizeof(LogicAux) <= bytes.size(); at += sizeof(LogicAux))
                {
                    LogicAux entry{};
                    std::memcpy(&entry, bytes.data() + at, sizeof(entry));
                    out.aux.push_back(entry);
                }
            }
            else if (record.kind == static_cast<std::uint8_t>(LogicKind::MirroredLaser) ||
                     record.kind == static_cast<std::uint8_t>(LogicKind::SlaveCollar))
            {
                // The laser's mirrors, first; the beams that are its own;
                // and its colours.
                auto put = [&](LogicKind kind)
                {
                    for (std::size_t other = 0; other < out.records.size(); ++other)
                    {
                        const LogicRecord &its = out.records[other];
                        if (its.kind != static_cast<std::uint8_t>(kind) || out.aux.size() - record.firstAux >= 64 ||
                            (kind == LogicKind::Beam && ((its.maxs[1] & kBeamPlaced) == 0 || its.name != record.netName)))
                            continue;
                        out.aux.push_back(LogicAux{static_cast<std::uint16_t>(other), 0, 0});
                    }
                };
                if (record.kind == static_cast<std::uint8_t>(LogicKind::MirroredLaser))
                    put(LogicKind::LaserMirror);
                put(LogicKind::Beam);
                if (record.kind == static_cast<std::uint8_t>(LogicKind::MirroredLaser))
                    put(LogicKind::LaserColour);
            }
            else if (record.kind == static_cast<std::uint8_t>(LogicKind::Beam) && r < beamPlacesOf.size())
            {
                // The places its end is picked from: x, y and z in whole
                // units, in the three fields.
                for (const std::array<double, 3> &place : beamPlacesOf[r])
                {
                    if (out.aux.size() - record.firstAux >= 16)
                        break;
                    out.aux.push_back(LogicAux{
                        static_cast<std::uint16_t>(static_cast<std::int16_t>(std::clamp(std::lround(place[0]), -32768L, 32767L))),
                        static_cast<std::uint16_t>(static_cast<std::int16_t>(std::clamp(std::lround(place[1]), -32768L, 32767L))),
                        static_cast<std::uint32_t>(static_cast<std::int32_t>(std::lround(place[2])))});
                }
            }
            else if (record.kind == static_cast<std::uint8_t>(LogicKind::MultiSource) &&
                     record.name != 0)
            {
                for (std::size_t other = 0; other < out.records.size(); ++other)
                {
                    // 32 inputs is the width of the state word; the game's own
                    // limit is the same.
                    // What targets it -- and a multi_manager targets what
                    // its keys name, which is how the game's own maps switch
                    // a multisource on from a sequence. (Not one of Decay's
                    // that takes it away.)
                    bool targets = out.records[other].target == record.name;
                    for (const ManagerOutput &output : managerOutputs[other])
                        targets = targets || (output.target == record.name && !(out.records[other].flags & kLogicTakesAway));
                    if (targets && out.aux.size() - record.firstAux < 32)
                        out.aux.push_back(LogicAux{static_cast<std::uint16_t>(other), 0, 0});
                }
            }
            record.auxCount = static_cast<std::uint16_t>(out.aux.size() - record.firstAux);
        }
        // Which of the common sounds this map has a use for: the player's
        // own always, a monster's only where there is one.
        std::vector<bool> soundLazy(commonCount, false);
        bool lazy = false;
        auto use = [&](CommonSound from, CommonSound to)
        {
            for (int c = static_cast<int>(from); c <= static_cast<int>(to); ++c)
            {
                if (lazy)
                    soundLazy[c] = !soundUsed[c];
                else
                    soundUsed[c] = true;
            }
        };
        use(CommonSound::Step1, CommonSound::Explode);
        use(CommonSound::Ricochet1, CommonSound::BulletFlesh);
        // (... and the other three whines, a round in a wall of flesh, and
        // a computer's sparks -- the last two go again where the map has no
        // such wall: Cooker.cpp.)
        use(CommonSound::Ricochet3, CommonSound::Spark6);
        // (Water and coming down hard are everywhere; rungs where there is
        // a ladder.)
        use(CommonSound::Wade1, CommonSound::JumpLand);
        // (Swimming where there is water to be under: the world's, or a
        // func_water's.)
        bool water = false;
        for (const BspLeaf &leaf : bsp.leaves)
            water = water || (leaf.contents <= kContentsWater && leaf.contents >= kContentsLava);
        for (const Entity &entity : entities)
            water = water || entity.value("classname") == "func_water";
        if (water)
            use(CommonSound::Swim1, CommonSound::Swim4);
        // (Steps by what is underfoot: all of them here; whoever knows the
        // map's textures drops those it has no floor for -- Cooker.cpp.)
        use(CommonSound::Metal1, CommonSound::Tile4);
        use(CommonSound::CrowbarHit2, CommonSound::GlassHit3);
        for (const LogicRecord &record : out.records)
        {
            if (record.kind == static_cast<std::uint8_t>(LogicKind::Ladder))
                use(CommonSound::Ladder1, CommonSound::Ladder4);
            // (... and the scrape of a box, where there is one to push.)
            if (record.kind == static_cast<std::uint8_t>(LogicKind::Pushable))
                use(CommonSound::PushBox1, CommonSound::PushBox3);
            // (... and a track train's start, where there is one.)
            if (record.kind == static_cast<std::uint8_t>(LogicKind::TrackTrain))
                use(CommonSound::TrainStart, CommonSound::TrainStart);
            // (... and the claws of Opposing Force's gene worm landing.)
            if (record.kind == static_cast<std::uint8_t>(LogicKind::TriggerHurt) && (record.extra[2] & kGeneWormHit))
            {
                use(CommonSound::ClawStrike, CommonSound::ClawStrike);
                use(CommonSound::ClawStrike2, CommonSound::ClawStrike3);
            }
            // (... and Opposing Force's rope taken hold of, and its creaks.)
            if (record.kind == static_cast<std::uint8_t>(LogicKind::Wire) && (record.extra[3] & kWireCreaks))
                use(CommonSound::RopeGrab, CommonSound::RopeCreak3);
            // (... and Opposing Force's blower cannon's bolts landing, or
            // the displacer's balls.)
            if (record.kind == static_cast<std::uint8_t>(LogicKind::BlowerCannon))
            {
                if ((record.extra[0] & 0xFF) == kCannonDisplacer)
                    use(CommonSound::DisplacerImpact, CommonSound::DisplacerSelf);
                else
                    use(CommonSound::ShockImpact, CommonSound::ShockImpact);
            }
            // (... and what breaks, by what it is made of: struck, breaking,
            // and its pieces landing. The glass that never breaks is none
            // of those; what only its name breaks is never struck, but its
            // pieces land.)
            const bool breaks = record.kind == static_cast<std::uint8_t>(LogicKind::Breakable) ||
                                (record.kind == static_cast<std::uint8_t>(LogicKind::Pushable) &&
                                 (record.flags & kLogicBreaks));
            if (breaks && breakMaterial(record) != 7)
            {
                const BreakSounds sounds = breakSounds(breakMaterial(record));
                auto useSome = [&](CommonSound first, int count)
                {
                    if (count > 0)
                        use(first, static_cast<CommonSound>(static_cast<int>(first) + count - 1));
                };
                if (!(record.flags & kLogicTriggerOnly))
                {
                    useSome(sounds.struck, sounds.struckCount);
                    if (sounds.orMetal)
                        useSome(CommonSound::DebrisMetal1, 2);
                }
                useSome(sounds.bust, sounds.bustCount);
                CommonSound landing = CommonSound::Count;
                int landings = 0;
                shardSounds(breakMaterial(record), landing, landings);
                useSome(landing, landings);
            }
        }
        // The guns' own: those of what the map has to be held, and (`lazy`)
        // of what it has not -- a weapon given by a cheat, whose model and
        // sounds are loaded when it is taken up (ModelCache): kept named,
        // but neither loaded with the map nor in its archive.
        auto gunSounds = [&](const std::vector<std::string> &held)
        {
            // (The first six: where the map has them to be held. Those that
            // came later: where it has them to be held, or lying about to be
            // picked up.)
            auto holds = [&](const char *viewModel, ItemKind item, ItemKind other = ItemKind::None)
            {
                if (std::find(held.begin(), held.end(), viewModel) != held.end())
                    return true;
                if (lazy || item == ItemKind::None)
                    return false; // (what lies about is the map's own)
                for (const ActorRecord &actor : out.actors)
                {
                    if (actor.kind == static_cast<std::uint8_t>(ActorKind::Item) &&
                        (actor.item == static_cast<std::uint32_t>(item) || actor.item == static_cast<std::uint32_t>(other)))
                        return true;
                }
                return false;
            };
            for (const GunSounds &gun : kGunSounds)
            {
                // (They Hunger's egon is its flamethrower, which sounds as
                // nothing of Half-Life's does.)
                if (activeGame == kGameHunger && gun.item == ItemKind::Egon)
                    continue;
                // (Decay's displacer has fewer, below.)
                if (activeGame == kGameDecay && gun.item == ItemKind::Displacer)
                    continue;
                if (holds(gun.viewModel, gun.item, gun.other))
                    use(gun.first, gun.last);
            }
            if (activeGame == kGameDecay && holds("v_displacer", ItemKind::Displacer, ItemKind::None))
            {
                use(CommonSound::DisplacerTeleport, CommonSound::DisplacerTeleport);
                use(CommonSound::DisplacerSpin, CommonSound::DisplacerSpin);
                use(CommonSound::DisplacerFire, CommonSound::DisplacerFire);
                use(CommonSound::BeamStart, CommonSound::BeamStart);
                use(CommonSound::VoltigoreCharge, CommonSound::VoltigoreCharge);
            }
            if (activeGame == kGameDecay && holds("v_slave", ItemKind::None, ItemKind::None))
            {
                use(CommonSound::ClawStrike, CommonSound::ClawMiss);
                use(CommonSound::ClawStrike2, CommonSound::ClawStrike3);
                use(CommonSound::Electro4, CommonSound::Electro6);
                use(CommonSound::VortiCharge, CommonSound::VortiCharge);
            }
            // (They Hunger's pistol with its silencer on sounds as an
            // assassin's.)
            if (activeGame == kGameHunger && holds("v_9mmhandgun", ItemKind::Glock, ItemKind::SilencedGlock))
                use(CommonSound::AssassinShot1, CommonSound::AssassinShot2);
        };
        gunSounds(models);
        // (A grenade's debris: where one of the guns that throw one -- a
        // grenade, the MP5's, a satchel, a tripmine, a rocket -- is to be
        // had, or a tank's rocket or an apache's.)
        bool blasts = soundUsed[static_cast<int>(CommonSound::GrenadeBounce2)] ||
                      soundUsed[static_cast<int>(CommonSound::Launcher)] ||
                      soundUsed[static_cast<int>(CommonSound::SatchelBounce)] ||
                      soundUsed[static_cast<int>(CommonSound::MineDeploy)] ||
                      soundUsed[static_cast<int>(CommonSound::RocketFire)];
        for (const Entity &entity : entities)
        {
            const std::string_view cls = entity.value("classname");
            blasts = blasts || cls == "func_tankrocket" || cls == "monster_apache" || cls == "monster_blkop_apache" ||
                     cls == "monster_human_grunt" ||
                     cls == "monster_human_grunt_ally" ||
                     cls == "monster_tripmine" || cls == "monster_satchel" || cls == "weapon_penguin" ||
                     cls == "op4mortar";
        }
        if (blasts)
            use(CommonSound::Debris1, CommonSound::Debris3);
        // (An air tank's, where there is one.)
        for (const ActorRecord &actor : out.actors)
        {
            if (actor.kind == static_cast<std::uint8_t>(ActorKind::Item) &&
                (actor.item & 0xFF) == static_cast<std::uint32_t>(ItemKind::Airtank))
                use(CommonSound::AirTank, CommonSound::AirTank);
            // (Capture the Flag's, where there is a flag; its power-ups'
            // with them.)
            if (actor.kind == static_cast<std::uint8_t>(ActorKind::CtfFlag))
                use(CommonSound::CtfFlagTakenBm, CommonSound::CtfBigJump);
        }
        lazy = true;
        gunSounds(lazyModels);
        lazy = false;
        // (What comes apart is heard to -- and a fall the player does not
        // get up from, and a snark's burst: every map.)
        use(CommonSound::BodySplat, CommonSound::BodySplat);
        // (A body falling to the floor: every map has someone to.)
        use(CommonSound::BodyDrop3, CommonSound::BodyDrop4);
        bool soldiers = false;
        for (const ActorRecord &actor : out.actors)
        {
            if (actor.kind == static_cast<std::uint8_t>(ActorKind::Scientist) ||
                actor.kind == static_cast<std::uint8_t>(ActorKind::Sitter))
            {
                use(CommonSound::ScientistPain, CommonSound::ScientistDie);
                use(CommonSound::ScientistPain2, CommonSound::ScientistPain5);
            }
            else if (actor.kind == static_cast<std::uint8_t>(ActorKind::Guard))
            {
                use(CommonSound::GuardPain, CommonSound::GuardDie);
                use(CommonSound::GuardPain2, CommonSound::GuardShot);
            }
            else if (actor.kind == static_cast<std::uint8_t>(ActorKind::Otis))
            {
                // (Barney's pain and death; his own gun.)
                use(CommonSound::GuardPain, CommonSound::GuardDie);
                use(CommonSound::GuardPain2, CommonSound::GuardDie3);
                use(CommonSound::OtisShot, CommonSound::OtisShot);
            }
            else if (actor.kind == static_cast<std::uint8_t>(ActorKind::DrillSergeant) ||
                     actor.kind == static_cast<std::uint8_t>(ActorKind::Recruit))
            {
                // (Barney's pain and death.)
                use(CommonSound::GuardPain, CommonSound::GuardDie);
                use(CommonSound::GuardPain2, CommonSound::GuardDie3);
            }
            if (hungerCrab(actor) != 0)
            {
                // (They Hunger's chicken's voice, and the hand's leap and
                // bite, which are the chicken's too.)
                if (hungerCrab(actor) == kHeadcrabChicken)
                    use(CommonSound::ChickenIdle1, CommonSound::ChickenDie2);
                use(CommonSound::HandAttack, CommonSound::HandBite);
            }
            else if (actor.kind == static_cast<std::uint8_t>(ActorKind::Headcrab) ||
                     actor.kind == static_cast<std::uint8_t>(ActorKind::BabyCrab))
                use(CommonSound::HeadcrabAlert, CommonSound::HeadcrabBite);
            else if (actor.kind == static_cast<std::uint8_t>(ActorKind::Zombie))
            {
                // (Its voice, which may be one of They Hunger's others, and
                // its claws.)
                const int voice = zombieVoice(actor);
                if (voice == 0)
                    use(CommonSound::ZombieAlert, CommonSound::ClawMiss);
                else
                {
                    const auto alert =
                        static_cast<CommonSound>(static_cast<int>(CommonSound::ZombieCopAlert) + (voice - 1) * 3);
                    use(alert, static_cast<CommonSound>(static_cast<int>(alert) + 2));
                    use(CommonSound::ClawStrike, CommonSound::ClawMiss);
                }
            }
            else if (actor.kind == static_cast<std::uint8_t>(ActorKind::Barnacle))
                use(CommonSound::BarnacleAlert, CommonSound::BarnacleDie);
            else if (actor.kind == static_cast<std::uint8_t>(ActorKind::Slave))
            {
                use(CommonSound::SlaveAlert, CommonSound::SlaveDie);
                use(CommonSound::ClawStrike, CommonSound::ClawMiss);
                // (They Hunger's are skeletons, with their own sounds as a
                // round or a blow meets them; its baby kelly has its own
                // voice too.)
                if (activeGame == kGameHunger)
                    use(CommonSound::KellyBullet1, CommonSound::KellyHit3);
                if (babyKelly(actor))
                    use(CommonSound::BabyKellyAlert, CommonSound::BabyKellyDie);
            }
            else if (actor.kind == static_cast<std::uint8_t>(ActorKind::Bullsquid))
                use(CommonSound::SquidAlert, CommonSound::SpitHit);
            else if (actor.kind == static_cast<std::uint8_t>(ActorKind::ZombieBull))
                use(CommonSound::BullWhip1, CommonSound::BullDie3); // (They Hunger's zombie bull: its own)
            else if (actor.kind == static_cast<std::uint8_t>(ActorKind::PitDrone))
            {
                // (Its alerts and pains, its spikes landing, and the crunch
                // of what it throws: a bullsquid's bite.)
                use(CommonSound::DroneAlert1, CommonSound::DronePain4);
                use(CommonSound::XbowHit, CommonSound::XbowHitBody);
                use(CommonSound::SquidBite, CommonSound::SquidBite);
            }
            else if (actor.kind == static_cast<std::uint8_t>(ActorKind::Gonome))
            {
                // (A zombie's alert and claws, its own idles and pains, and
                // its guts landing: a bullsquid's spit.)
                use(CommonSound::ZombieAlert, CommonSound::ClawMiss);
                use(CommonSound::GonomeIdle1, CommonSound::GonomePain4);
                use(CommonSound::SpitHit, CommonSound::SpitHit);
            }
            else if (actor.kind == static_cast<std::uint8_t>(ActorKind::Voltigore))
            {
                // (Its alerts, pains and charge; an alien grunt's fists.)
                use(CommonSound::VoltigoreAlert1, CommonSound::VoltigoreCharge);
                use(CommonSound::ClawStrike, CommonSound::ClawMiss);
            }
            else if (actor.kind == static_cast<std::uint8_t>(ActorKind::BabyVoltigore))
            {
                // (Its parent's alerts and pains, its call as it strikes and
                // its grunts as it runs; an alien grunt's fists.)
                use(CommonSound::VoltigoreAlert1, CommonSound::VoltigorePain4);
                use(CommonSound::VoltigoreAttack1, CommonSound::VoltigoreRun2);
                use(CommonSound::ClawStrike, CommonSound::ClawMiss);
            }
            else if (actor.kind == static_cast<std::uint8_t>(ActorKind::PitWorm))
            {
                // (Its cries, swipes and beam; and the first of its claws'
                // and of their landing's sounds, a zombie's and a tentacle's.)
                use(CommonSound::PitWormAlert, CommonSound::BeamStart8);
                use(CommonSound::ClawStrike, CommonSound::ClawStrike);
                use(CommonSound::TentacleStrike, CommonSound::TentacleStrike);
            }
            else if (actor.kind == static_cast<std::uint8_t>(ActorKind::GeneWorm))
                use(CommonSound::GeneWormIdle1, CommonSound::GeneWormIdle4); // (the rest its model's)
            else if (actor.kind == static_cast<std::uint8_t>(ActorKind::NuclearBomb))
                use(CommonSound::NukeTicking, CommonSound::NukeOn);
            else if (actor.kind == static_cast<std::uint8_t>(ActorKind::Houndeye))
            {
                // (They Hunger's that bite: their bites, and no blast.)
                if (activeGame == kGameHunger && (actor.item & kPersonPreDisaster) != 0)
                {
                    use(CommonSound::HoundAlert, CommonSound::HoundAttack);
                    use(CommonSound::HoundPain, CommonSound::HoundDie);
                    use(CommonSound::HoundBite1, CommonSound::HoundBite3);
                }
                else
                    use(CommonSound::HoundAlert, CommonSound::HoundDie);
            }
            else if (actor.kind == static_cast<std::uint8_t>(ActorKind::Turret))
            {
                use(CommonSound::TurretAlert, CommonSound::TurretPing);
                use(CommonSound::TurretDie, CommonSound::TurretSpinDown);
            }
            else if (isTurret(actor.kind))
                use(CommonSound::TurretAlert, CommonSound::TurretDie);
            else if (actor.kind == static_cast<std::uint8_t>(ActorKind::Tripmine))
                use(CommonSound::MineActivate, CommonSound::MineActivate);
            else if (actor.kind == static_cast<std::uint8_t>(ActorKind::Grunt))
            {
                use(CommonSound::GruntFire1, CommonSound::GruntDie2);
                if (actor.item & kGruntLauncher)
                    use(CommonSound::Launcher, CommonSound::Launcher);
                soldiers = true;
            }
            else if (actor.kind == static_cast<std::uint8_t>(ActorKind::GruntAlly))
            {
                // (A grunt's guns and reload; his own pain and death; the
                // SAW's, if his is one.)
                use(CommonSound::GruntFire1, CommonSound::GruntDie2);
                use(CommonSound::AllyPain1, CommonSound::AllyDie6);
                if (actor.item & kGruntLauncher)
                    use(CommonSound::Launcher, CommonSound::Launcher);
                if (actor.body / 32 == 2) // (hgrunt_opfor.mdl's third gun: allyGunBody)
                    use(CommonSound::SawFire1, CommonSound::SawReload);
            }
            else if (actor.kind == static_cast<std::uint8_t>(ActorKind::MedicAlly))
            {
                // (A soldier's pain and death, his pistols, his needle; and
                // the call for him every soldier of the map may make.)
                use(CommonSound::GruntFire1, CommonSound::GruntDie2);
                use(CommonSound::AllyPain1, CommonSound::AllyDie6);
                use(CommonSound::Pistol, CommonSound::Pistol);
                use(CommonSound::EagleShot, CommonSound::EagleShot);
                use(CommonSound::EagleReload, CommonSound::MedicCall);
            }
            else if (actor.kind == static_cast<std::uint8_t>(ActorKind::MaleAssassin))
            {
                // (A grunt's guns, reload and death; his sniper rifle's; a
                // launcher's.)
                use(CommonSound::GruntFire1, CommonSound::GruntDie2);
                use(CommonSound::SniperFire, CommonSound::SniperFire);
                if (actor.item & kGruntLauncher)
                    use(CommonSound::Launcher, CommonSound::Launcher);
                // (No lines of a grunt's: he says nothing.)
            }
            else if (actor.kind == static_cast<std::uint8_t>(ActorKind::TorchAlly))
            {
                // (A soldier's pain and death, his Desert Eagle.)
                use(CommonSound::GruntFire1, CommonSound::GruntDie2);
                use(CommonSound::AllyPain1, CommonSound::AllyDie6);
                use(CommonSound::EagleShot, CommonSound::EagleShot);
                use(CommonSound::EagleReload, CommonSound::EagleReload);
            }
            else if (actor.kind == static_cast<std::uint8_t>(ActorKind::ShockTrooper) ||
                     actor.kind == static_cast<std::uint8_t>(ActorKind::ShockRoach))
            {
                // (A shock trooper's roach, its bolts, his pain and his
                // spores; and his roach's bite -- and, as that roach may
                // give the player a shock rifle, the rifle's.)
                use(CommonSound::ShockImpact, CommonSound::ShockImpact);
                use(CommonSound::ShockFire, CommonSound::SporeImpact);
                use(CommonSound::RoachBite, CommonSound::ShockDischarge);
            }
            else if (actor.kind == static_cast<std::uint8_t>(ActorKind::SporePlant))
            {
                // (Taken; and the spore it throws, shot.)
                use(CommonSound::SporeAmmo, CommonSound::SporeAmmo);
                use(CommonSound::SporeBounce, CommonSound::SporeImpact);
            }
            else if (actor.kind == static_cast<std::uint8_t>(ActorKind::Cockroach))
                use(CommonSound::RoachWalk, CommonSound::RoachDie);
            else if (actor.kind == static_cast<std::uint8_t>(ActorKind::Leech))
                use(CommonSound::LeechBite, CommonSound::LeechAlert);
            else if (actor.kind == static_cast<std::uint8_t>(ActorKind::AlienGrunt))
            {
                // (They Hunger's never talk to themselves, and fire no
                // hornet with the map's flag 256; its Cyber Franklin has a
                // voice of his own.)
                const bool hunger = activeGame == kGameHunger;
                if (cyberFranklin(actor))
                    use(CommonSound::FranklinAlert, CommonSound::FranklinDie3);
                else
                    use(hunger ? CommonSound::AgruntAlert1 : CommonSound::AgruntIdle1, CommonSound::AgruntDie2);
                if (!hunger || (actor.item & kPersonPreDisaster) == 0)
                    use(CommonSound::HornetFire1, CommonSound::HornetHit3);
                use(CommonSound::ClawStrike, CommonSound::ClawMiss);
            }
            else if (actor.kind == static_cast<std::uint8_t>(ActorKind::Controller))
            {
                use(CommonSound::ControllerIdle, CommonSound::ControllerDie);
                use(CommonSound::Electro4, CommonSound::Electro4);
            }
            else if (actor.kind == static_cast<std::uint8_t>(ActorKind::Snark))
                use(CommonSound::SnarkDeploy, CommonSound::SnarkBlast);
            else if (actor.kind == static_cast<std::uint8_t>(ActorKind::Osprey))
                use(CommonSound::OspreyRotor, CommonSound::MortarHit);
            else if (actor.kind == static_cast<std::uint8_t>(ActorKind::Assassin))
                use(CommonSound::AssassinShot1, CommonSound::AssassinShot2);
            else if (actor.kind == static_cast<std::uint8_t>(ActorKind::Ichthyosaur))
                use(CommonSound::IckyIdle, CommonSound::IckyDie);
            else if (actor.kind == static_cast<std::uint8_t>(ActorKind::Tentacle))
                use(CommonSound::TentacleAlert, CommonSound::Squirm);
            else if (actor.kind == static_cast<std::uint8_t>(ActorKind::Boid))
                use(CommonSound::BoidIdle, CommonSound::BoidAlert);
            else if (actor.kind == static_cast<std::uint8_t>(ActorKind::Nihilanth))
            {
                use(CommonSound::BeamStart, CommonSound::NihilDie);
                use(CommonSound::Electro4, CommonSound::Electro4);
                use(CommonSound::SlaveAlert, CommonSound::SlaveDie);
                use(CommonSound::ControllerIdle, CommonSound::ControllerDie);
            }
            else if (actor.kind == static_cast<std::uint8_t>(ActorKind::BigMomma))
            {
                use(CommonSound::MommaAlert, CommonSound::MommaStep);
                use(CommonSound::ClawStrike, CommonSound::ClawMiss);
                use(CommonSound::SpitHit, CommonSound::SpitHit);
                use(CommonSound::HeadcrabAlert, CommonSound::HeadcrabBite);
            }
            else if (actor.kind == static_cast<std::uint8_t>(ActorKind::Apache))
            {
                use(CommonSound::ApacheRotor, CommonSound::ApacheRotor);
                use(CommonSound::MortarHit, CommonSound::MortarHit);
                use(CommonSound::TurretFire, CommonSound::TurretFire);
                use(CommonSound::RocketFire, CommonSound::RocketFire);
            }
            else if (actor.kind == static_cast<std::uint8_t>(ActorKind::Gargantua))
            {
                use(CommonSound::GargIdle, CommonSound::GargFlameOff);
                use(CommonSound::ClawStrike, CommonSound::ClawMiss);
            }
        }
        // What the people say (the game's talkmonster groups): for each voice
        // whose model the map has (its own people, and those who may come in
        // from next door), a few of each group's lines.
        // (Opposing Force's, after Half-Life's: by its people's models.)
        bool voices[kVoicesMost] = {
            std::find(models.begin(), models.end(), "scientist") != models.end() ||
                std::find(models.begin(), models.end(), "cleansuit_scientist") != models.end() ||
                std::find(models.begin(), models.end(), "civ") != models.end(),
            std::find(models.begin(), models.end(), "barney") != models.end()};
        int voiceCount = voices[kVoiceScientist] || voices[kVoiceBarney] ? kVoicesHalfLife : 0;
        for (int voice = kVoicesHalfLife; voice < kVoicesMost; ++voice)
        {
            for (const std::string &model : models)
                voices[voice] = voices[voice] || opForVoiceOfModel(voice, model);
            // (Decay's doctors, by who they are: their models are its
            // scenes' too.)
            const std::uint32_t doctor = voice == kVoiceKeller      ? kPersonKeller
                                         : voice == kVoiceRosenberg ? kPersonRosenberg
                                                                    : 0;
            for (const ActorRecord &actor : out.actors)
                voices[voice] = voices[voice] ||
                                (activeGame == kGameDecay && (actor.item & doctor) != 0 &&
                                 actor.kind == static_cast<std::uint8_t>(ActorKind::Scientist));
            if (voices[voice])
                voiceCount = voice + 1;
        }
        const bool talk = voiceCount > 0;
        // Blue Shift's Rosenberg speaks as himself (RO_), a scientist who
        // has his own lines: in a map where he is the only scientist (his
        // one map, ba_yard5a), the scientists' lines are his -- the console
        // knows nothing of it.
        bool rosenbergOnly = false;
        for (const Entity &entity : entities)
        {
            const std::string cls = lowered(entity.className());
            if (cls == "monster_rosenberg" && activeGame != kGameDecay)
                rosenbergOnly = true;
            else if (cls == "monster_scientist" || cls == "monster_sitting_scientist" ||
                     cls == "monster_cleansuit_scientist")
            {
                rosenbergOnly = false;
                break;
            }
        }
        auto groupOf = [&](int voice, int slot) -> const char *
        {
            static const char *const kRosenberg[kTalkSlots] = {
                "RO_ANSWER", "RO_QUESTION", "RO_IDLE",   "RO_STARE",  "RO_OK",     "RO_WAIT",   "RO_STOP",   "RO_SCARED",
                "RO_HELLO",  "RO_PHELLO",   "RO_PIDLE",  "RO_PQUEST", "!RO_CUREA", "!RO_CUREB", "!RO_CUREC", "RO_SMELL",
                "RO_WOUND",  "RO_MORTAL",   "RO_POK",    "RO_SCREAM", "RO_HEAL",   "RO_FEAR",   "RO_PLFEAR"};
            if (slot == kTalkDoctorPain && (voice == kVoiceKeller || voice == kVoiceRosenberg))
                return voice == kVoiceKeller ? "DK_PAIN" : "RO_PAIN";
            if (voice >= kVoicesHalfLife)
                return opForTalkGroup(voice, slot);
            return rosenbergOnly && voice == kVoiceScientist ? kRosenberg[slot] : talkGroupName(voice, slot);
        };
        // What soldiers call out: the first few of each of the game's lists.
        if (soldiers || talk)
            out.speech.assign(kSpeechGroups * kSpeechLines, 0xFFFF);
        if (talk)
        {
            // (How many voices, each group's heading, then its lines.)
            std::vector<std::uint16_t> lines;
            std::vector<std::uint16_t> heading(talkHeading(voiceCount), 0);
            for (int voice = 0; voice < voiceCount; ++voice)
            {
                for (int slot = 0; slot < kTalkSlots; ++slot)
                {
                    const int g = voice * kTalkSlots + slot;
                    heading[g * 2] = static_cast<std::uint16_t>(lines.size());
                    const char *group = groupOf(voice, slot);
                    if (!voices[voice] || group == nullptr)
                        continue;
                    if (group[0] == '!')
                    {
                        const int index = sentenceIndex(group + 1);
                        if (index >= 0)
                            lines.push_back(static_cast<std::uint16_t>(index));
                    }
                    else
                    {
                        for (int n = 0; n < 32 && static_cast<int>(lines.size()) - heading[g * 2] < kTalkLines; ++n)
                        {
                            const int index = sentenceIndex(std::string(group) + std::to_string(n));
                            if (index >= 0)
                                lines.push_back(static_cast<std::uint16_t>(index));
                        }
                    }
                    heading[g * 2 + 1] = static_cast<std::uint16_t>(lines.size() - heading[g * 2]);
                }
            }
            out.speech.push_back(static_cast<std::uint16_t>(voiceCount));
            out.speech.insert(out.speech.end(), heading.begin(), heading.end());
            out.speech.insert(out.speech.end(), lines.begin(), lines.end());
        }
        if (soldiers)
        {
            static const char *const kGroups[kSpeechGroups] = {"HG_GREN",   "HG_ALERT", "HG_COVER", "HG_THROW",
                                                               "HG_TAUNT",  "HG_CHARGE", "HG_IDLE",  "HG_QUEST",
                                                               "HG_ANSWER", "HG_CLEAR", "HG_CHECK",  "HG_MONST"};
            for (int g = 0; g < kSpeechGroups; ++g)
            {
                int kept = 0;
                for (int n = 0; n < 16 && kept < kSpeechLines; ++n)
                {
                    const int index = sentenceIndex(std::string(kGroups[g]) + std::to_string(n));
                    if (index >= 0)
                        out.speech[g * kSpeechLines + kept++] = static_cast<std::uint16_t>(index);
                }
            }
        }
        // Last, who says lines of their own (kOwnLineWords), and how many:
        // after the soldiers' table at least.
        if (!ownLines.empty() && out.speech.empty())
            out.speech.assign(kSpeechGroups * kSpeechLines, 0xFFFF);
        if (!out.speech.empty())
        {
            out.speech.insert(out.speech.end(), ownLines.begin(), ownLines.end());
            out.speech.push_back(static_cast<std::uint16_t>(ownLines.size() / kOwnLineWords));
        }
        // What the suit says of its power, where there is a battery to take,
        // lying about or in a crate: after every other line, so that theirs
        // are the numbers they were. (Never in a match, where the suit is
        // silent; Decay's missions have a match's places to come in at.)
        const bool battery = std::any_of(out.actors.begin(), out.actors.end(),
                                         [](const ActorRecord &actor)
                                         {
                                             return actor.kind == static_cast<std::uint8_t>(ActorKind::Item) &&
                                                    (actor.item & 0xFF) == static_cast<std::uint32_t>(ItemKind::Battery);
                                         });
        if (battery && book != nullptr && (activeGame == kGameDecay || !isMultiplayerMap(entities)))
        {
            const std::size_t first = out.sentences.size(), firstWord = out.sentenceWords.size();
            for (int n = 0; n < kSuitPowerLines; ++n)
            {
                const Sentence *line = book->find("HEV_" + std::to_string(n) + "P");
                if (line != nullptr && line->words.size() <= 255)
                    addLine(line);
            }
            // (All of them or none; and none of a game whose suit has no
            // words for it, as Blue Shift's.)
            if (out.sentences.size() - first == kSuitPowerLines && out.sentenceWords.size() > firstWord &&
                first < 0xFFFF)
                out.powerLines = static_cast<std::uint16_t>(first + 1);
            else
            {
                out.sentences.resize(first);
                out.sentenceWords.resize(firstWord);
            }
        }
        for (int c = 0; c < commonCount; ++c)
        {
            if (!soundUsed[c] && !soundLazy[c])
                out.sounds[c].clear();
        }
        out.soundLazy.assign(out.sounds.size(), false);
        for (int c = 0; c < commonCount; ++c)
            out.soundLazy[c] = !soundUsed[c] && soundLazy[c];
        out.logicSounds = std::move(heard);

        out.nameHashes.assign(nameIds.size() + 1, 0);
        for (const auto &entry : nameIds)
            out.nameHashes[entry.second] = nameHash(entry.first.c_str());
        out.names = static_cast<int>(nameIds.size());
    }
} // namespace hlds
