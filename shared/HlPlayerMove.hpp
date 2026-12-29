#pragma once

// The player's movement: walking, falling, jumping, crouching, climbing steps.
//
// This follows the structure and the constants of Half-Life's own player
// movement (pm_shared.c: friction, accelerate, the four-bump slide move, the
// 18-unit step, the split gravity step) so that the game feels like itself --
// the speed, the jump height and the way the player slides along a wall are
// part of what the maps were built around. It is a fixed-point rewrite, not a
// translation: positions and velocities are Q12, time is Q16 seconds, and
// every product goes through 64 bits (HlFixed.hpp).
//
// Brush entities are collided with through HlMovers.hpp: the trace used here
// covers the world and every solid brush.
//
// Being carried and pushed by moving brushes is the entity logic's doing
// (HlLogic.hpp).
//
// Water is here too: swimming, drowning, climbing out onto a ledge. A
// landing leaves how fast it was (PlayerState::landed) for the caller to
// hurt the player by (source/game/Player.arm.cpp).
//
// std-only and inline, like HlHullTrace.hpp, so the host tests drive the very
// code the console runs. Sine and cosine are not available here (the DS's
// tables live in libnds), so the caller hands in the view's horizontal axes.

#include "HlGameBuild.hpp"
#include "HlDiag.hpp"
#include "HlDsp.hpp"
#include "HlFields.hpp"
#include "HlGame.hpp"
#include "HlMissionGrade.hpp"
#include "HlMovers.hpp"

namespace hldata
{
    // --- Half-Life's movement variables (the game's defaults).
    inline constexpr fx kGravity = fxFromInt(800);
    inline constexpr fx kMaxSpeed = fxFromInt(320);
    inline constexpr fx kStopSpeed = fxFromInt(100);
    inline constexpr int kAccelerate = 10;
    inline constexpr int kAirAccelerate = 10;
    inline constexpr int kFriction = 4;
    inline constexpr int kEdgeFriction = 2;
    inline constexpr fx kStepSize = fxFromInt(18);
    inline constexpr fx kMaxVelocity = fxFromInt(2000);
    inline constexpr fx kAirSpeedCap = fxFromInt(30);
    /// The speed the movement keys ask for; clamped to kMaxSpeed.
    inline constexpr fx kWishSpeed = fxFromInt(400);
    /// ... and with the walk held: three tenths of that (cl_movespeedkey).
    inline constexpr fx kWalkWishSpeed = fxFromInt(120);
    /// sqrt(2 * 800 * 45): the take-off speed that reaches 45 units.
    inline constexpr fx kJumpSpeed = 1099072;
    /// The long jump: how fast along the view (PLAYER_LONGJUMP_SPEED, 350, by
    /// 1.6), and sqrt(2 * 800 * 56) up. A crouch pressed no longer ago than this.
    inline constexpr fx kLongJumpSpeed = fxFromInt(560);
    inline constexpr fx kLongJumpUp = 1226066;
    inline constexpr fx kLongJumpLeast = fxFromInt(50);
    inline constexpr int kLongJumpDuckMs = 1000;
    /// Movement keys count for a third while crouched.
    inline constexpr fx kDuckSpeedScale = 1364;
    /// A floor is a plane whose normal's z is at least 0.7.
    inline constexpr std::int32_t kFloorNormalZ = 751619277; // 0.7 in Q30
    inline constexpr fx kStopEpsilon = 410;                  // 0.1 unit/s
    /// Above this upward speed the player is not on the ground whatever is
    /// under them.
    inline constexpr fx kLeaveGroundSpeed = fxFromInt(180);
    /// Bunny-hop cap: 1.7 times the top speed.
    inline constexpr fx kBunnyCap = (kMaxSpeed * 17) / 10;

    inline constexpr fx kViewHeight = fxFromInt(28);
    inline constexpr fx kDuckViewHeight = fxFromInt(12);
    /// How much lower the crouched hull's centre is than the standing one's.
    inline constexpr fx kDuckDrop = fxFromInt(18);
    inline constexpr fx kStandingFeet = fxFromInt(36); ///< origin to feet
    inline constexpr fx kCrouchedFeet = fxFromInt(18);
    inline constexpr int kDuckTimeMs = 400;
    /// On a ladder: how fast the keys climb, and how hard a jump kicks off it.
    inline constexpr fx kClimbSpeed = fxFromInt(200);
    inline constexpr fx kLadderJumpSpeed = fxFromInt(270);

    struct MoveCommand
    {
        int forward = 0; ///< -1, 0, 1
        int side = 0;    ///< -1 left, 1 right
        bool jump = false;
        bool duck = false;
        bool walk = false; ///< the keys ask for a walk, not a run
        bool use = false;  ///< USE is held: a third of the top speed, on the ground
        /// The view's horizontal axes, unit length, Q12: forward is
        /// (cos yaw, sin yaw) and right is (sin yaw, -cos yaw).
        fx forwardXY[2] = {kFxOne, 0};
        fx rightXY[2] = {0, -kFxOne};
        /// The view's own axes, pitch included, unit length, Q12. Only a
        /// ladder uses them: looking up and pressing forward climbs, looking
        /// down and pressing forward descends.
        fx viewForward[3] = {kFxOne, 0, 0};
        fx viewRight[3] = {0, -kFxOne, 0};
    };

    // What the player carries.
    inline constexpr std::uint8_t kWeaponNone = 0;
    inline constexpr std::uint8_t kWeaponCrowbar = 1;
    inline constexpr std::uint8_t kWeaponGlock = 2;
    inline constexpr std::uint8_t kWeaponShotgun = 3;
    inline constexpr std::uint8_t kWeaponGrenade = 4;
    inline constexpr std::uint8_t kWeaponMp5 = 5;    ///< with its grenade launcher
    inline constexpr std::uint8_t kWeaponPython = 6; ///< the .357
    // ... and those that came after the first six (Arsenal):
    inline constexpr std::uint8_t kWeaponCrossbow = 7;
    inline constexpr std::uint8_t kWeaponSatchel = 8;
    inline constexpr std::uint8_t kWeaponTripmine = 9;
    inline constexpr std::uint8_t kWeaponSnark = 10;
    inline constexpr std::uint8_t kWeaponRpg = 11;
    inline constexpr std::uint8_t kWeaponGauss = 12;
    inline constexpr std::uint8_t kWeaponEgon = 13;
    inline constexpr std::uint8_t kWeaponHornetgun = 14;
    // ... and Opposing Force's (Arsenal::haveOf):
    inline constexpr std::uint8_t kWeaponKnife = 15;
    inline constexpr std::uint8_t kWeaponPipeWrench = 16;
    inline constexpr std::uint8_t kWeaponGrapple = 17;   ///< the barnacle
    inline constexpr std::uint8_t kWeaponEagle = 18;     ///< the Desert Eagle: the .357's rounds, a laser
    inline constexpr std::uint8_t kWeaponM249 = 19;      ///< 5.56 mm
    inline constexpr std::uint8_t kWeaponDisplacer = 20; ///< the uranium of the gauss and the egon
    inline constexpr std::uint8_t kWeaponSniper = 21;    ///< the M40A1: 7.62 mm
    inline constexpr std::uint8_t kWeaponSpores = 22;    ///< the spore launcher
    inline constexpr std::uint8_t kWeaponShock = 23;     ///< the shock roach: grows its own
    inline constexpr std::uint8_t kWeaponPenguin = 24;
    // ... and Decay's: the displacer above, its own way (HlDecayWeapons.hpp);
    // and in the M249's place, which its game has not, what the players of
    // its last mission are: an alien slave's claws and its beam.
    inline constexpr std::uint8_t kWeaponVorti = kWeaponM249;
    // ... and They Hunger's own (Arsenal::haveOf, which its game has no
    // other use for). Its flamethrower is the egon's place, its chaingun the
    // hornetgun's, its TNT the hand grenade's: what they took the place of.
    inline constexpr std::uint8_t kWeaponShovel = 25;
    inline constexpr std::uint8_t kWeaponSpanner = 26;
    inline constexpr std::uint8_t kWeaponAp9 = 27;
    inline constexpr std::uint8_t kWeaponTaurus = 28;
    inline constexpr std::uint8_t kWeaponHkg36 = 29;  ///< weapon_th_sniper
    inline constexpr std::uint8_t kWeaponEinar1 = 30; ///< weapon_einar1: the other sniper rifle
    inline constexpr std::uint8_t kWeaponMedkit = 31;
    /// The first of They Hunger's: the end of Opposing Force's.
    inline constexpr std::uint8_t kWeaponFirstHunger = 25;
    /// (Every weapon is a bit of a 32-bit mask: 31 is the last there can be.)
    inline constexpr std::uint8_t kWeaponCount = HLDS_WITH(HUNGER) ? 32 : 25;
    /// Whether weapon `which` is fed from the uranium (Arsenal::uranium): the
    /// gauss, the egon -- and in Opposing Force the displacer.
    inline constexpr bool fedUranium(int which)
    {
#if HLDS_WITH(OPFOR) || HLDS_WITH(DECAY)
        return which == kWeaponGauss || which == kWeaponEgon || which == kWeaponDisplacer;
#else
        return which == kWeaponGauss || which == kWeaponEgon;
#endif
    }
    /// What the HUD shows of weapon `which`'s ammunition: a clip and what is
    /// carried for it; a count of one kind (what is thrown or put down, the
    /// uranium, what grows its own); or nothing (what is swung, the
    /// barnacle).
    enum class AmmoShown : std::uint8_t
    {
        None,
        Clip,
        Count,
    };
    inline constexpr AmmoShown weaponAmmoShown(int which)
    {
#if HLDS_WITH(HUNGER)
        // (They Hunger's chaingun, in the hornetgun's place, has a belt.)
        if (which == kWeaponHornetgun && activeGame == kGameHunger)
            return AmmoShown::Clip;
#endif
#if HLDS_WITH(DECAY)
        if (which == kWeaponVorti && activeGame == kGameDecay)
            return AmmoShown::None;
#endif
        if (which == kWeaponGlock || which == kWeaponShotgun || which == kWeaponMp5 || which == kWeaponPython ||
            which == kWeaponCrossbow || which == kWeaponRpg
#if HLDS_WITH(OPFOR)
            || which == kWeaponEagle || which == kWeaponM249 || which == kWeaponSniper || which == kWeaponSpores
#endif
#if HLDS_WITH(HUNGER)
            || which == kWeaponAp9 || which == kWeaponTaurus || which == kWeaponHkg36 || which == kWeaponEinar1
#endif
        )
            return AmmoShown::Clip;
        if (which == kWeaponGrenade || which == kWeaponSatchel || which == kWeaponTripmine || which == kWeaponSnark ||
            fedUranium(which) || which == kWeaponHornetgun
#if HLDS_WITH(OPFOR)
            || which == kWeaponShock || which == kWeaponPenguin
#endif
#if HLDS_WITH(HUNGER)
            || which == kWeaponMedkit
#endif
        )
            return AmmoShown::Count;
        return AmmoShown::None;
    }
    /// The first weapon Inventory::have has no bit for: from it on, they are
    /// the Arsenal's.
    inline constexpr std::uint8_t kWeaponFirstMore = 7;
    /// ... and the first of Opposing Force's, which have bits of their own
    /// there (Arsenal::haveOf).
    inline constexpr std::uint8_t kWeaponFirstOpFor = 15;
    /// How many weapons the tables of what each is (its models, its names)
    /// have rows for: all of them in Opposing Force's program; in the
    /// others (HlGameBuild.hpp), which have no Opposing Force to meet, not
    /// Opposing Force's. Read a row past it as none.
    /// (They Hunger's, whose rows are after Opposing Force's, has those as
    /// none; Decay's end at the displacer.)
#if HLDS_WITH(DECAY) && !HLDS_WITH(OPFOR) && !HLDS_WITH(HUNGER)
    inline constexpr std::uint8_t kWeaponRows = kWeaponDisplacer + 1;
#elif !HLDS_WITH(OPFOR) && !HLDS_WITH(HUNGER)
    inline constexpr std::uint8_t kWeaponRows = kWeaponFirstOpFor;
#else
    inline constexpr std::uint8_t kWeaponRows = kWeaponCount;
#endif

    /// What Opposing Force's weapons hold and the player carries for them
    /// (Arsenal::of), by place.
    enum ArsenalOfAmmo : std::uint8_t
    {
        kOfEagleClip, ///< in the Desert Eagle (it takes Inventory::ammo357)
        kOfM249Clip,  ///< in the M249
        kOf556,       ///< carried for it
        kOfSniperClip, ///< in the sniper rifle
        kOf762,       ///< carried for it
        kOfSporeClip, ///< in the spore launcher
        kOfSpores,    ///< carried for it
        kOfShocks,    ///< the shock roach's charge (it grows them)
        kOfPenguins,
        kOfAmmoCount
    };
    /// ... and the most of each.
    inline constexpr std::int16_t kArsenalOfMost[kOfAmmoCount] = {7, 50, 200, 5, 15, 5, 20, 10, 9};
#if HLDS_WITH(HUNGER)
    /// What They Hunger's weapons hold and the player carries for them, in
    /// the same places (Arsenal::of): its game has no Opposing Force's.
    enum ArsenalThAmmo : std::uint8_t
    {
        kThAp9Clip,
        kThAp9,         ///< carried for it
        kThTaurusClip,
        kThTaurus,      ///< carried for it
        kThHkg36Clip,
        kThEinar1Clip,
        kThRifle,       ///< carried for both sniper rifles (the game's "bullets")
        kThMedkit,      ///< the medkit's charges
        kThChaingunClip, ///< in the chaingun (it takes Inventory::ammo9mm)
        kThAmmoCount
    };
    static_assert(kThAmmoCount == kOfAmmoCount);
    inline constexpr std::int16_t kArsenalThMost[kThAmmoCount] = {40, 200, 10, 80, 5, 5, 50, 12, 100};
#endif
    /// The most of each Arsenal::of the game in play has.
    inline const std::int16_t *arsenalOfMost()
    {
#if HLDS_WITH(HUNGER)
        if (activeGame == kGameHunger)
            return kArsenalThMost;
#endif
        return kArsenalOfMost;
    }

    struct Inventory
    {
        /// A bit per weapon (1 << kWeapon*); bit 0, which is no weapon's, is
        /// the suit.
        std::uint8_t have = 0;
        std::uint8_t current = kWeaponNone;
        std::int16_t clipGlock = 0;   ///< rounds in the pistol
        std::int16_t clipShotgun = 0; ///< shells in the shotgun
        std::int16_t ammo9mm = 0;     ///< carried besides
        std::int16_t ammoBuck = 0;
        std::int16_t armor = 0;       ///< 0..100
        std::int16_t grenades = 0;    ///< 0..10
        std::int16_t clipMp5 = 0;     ///< rounds in the MP5 (it takes the pistol's 9 mm)
        std::int16_t clipPython = 0;  ///< ... in the .357
        std::int16_t ammo357 = 0;     ///< carried besides, 0..36
        std::int16_t ammoAr = 0;      ///< grenades for the MP5's launcher, 0..10
    };

    /// The cheats of the COMMAND line (Half-Life's own): for the session,
    /// never saved. Reached by a pointer from PlayerState, as the Arsenal is.
    struct Cheats
    {
        bool god = false;          ///< nothing hurts the player
        bool notarget = false;     ///< nothing goes for the player
        bool barnacleKill = false; ///< a barnacle that grabs the player dies of it
        fx gravity = fxFromInt(800); ///< sv_gravity
        int timescale = 256;       ///< host_timescale, Q8
    };

    /// What the player carries of the weapons that came after the first
    /// six (kWeaponFirstMore on): kept apart from Inventory, which is in
    /// every save and every level change as it is, so that a save made
    /// before these were is read as it was written. (It goes in a save after
    /// all the rest: HlSave.hpp.) Inventory::current may be any weapon.
    struct Arsenal
    {
        /// A bit per weapon: 1 << (kWeapon* - kWeaponFirstMore); and, at
        /// the top, the state of some (kArsenal*).
        std::uint16_t have = 0;
        std::int16_t boltsClip = 0;   ///< in the crossbow
        std::int16_t bolts = 0;       ///< carried besides, 0..50
        std::int16_t satchels = 0;    ///< 0..5
        std::int16_t tripmines = 0;   ///< 0..5
        std::int16_t snarks = 0;      ///< 0..15
        std::int16_t rockets = 0;     ///< carried for the RPG, 0..5 (one more may be in it: kArsenalRpgLoaded)
        std::int16_t uranium = 0;     ///< the gauss's and the egon's, 0..100
        std::int16_t hornets = 0;     ///< in the hornetgun, 0..8 (it grows them)
        std::uint8_t zoomed = 0;      ///< the crossbow's sight is up
        // What the game counts and shows nowhere (its item_antidote,
        // item_security). (In a save from version 9: HlSave.hpp.)
        std::int16_t antidotes = 0;
        std::int16_t securityCards = 0;
        /// The last move was a long jump: the view's kick is whoever looks's.
        /// (Not in a save.)
        bool longJumped = false;
        // Opposing Force's weapons (kWeaponFirstOpFor on) and what they take:
        // in a save from version 10, after all the rest (HlSave.hpp).
        /// A bit per weapon: 1 << (kWeapon* - kWeaponFirstOpFor); and, at
        /// the top, the state of some (kArsenalOf*).
        std::uint16_t haveOf = 0;
        /// What they hold and are carried for, by ArsenalOfAmmo.
        std::int16_t of[kOfAmmoCount] = {};

        template <class Ar>
        void serialize(Ar &ar)
        {
            ar &have &boltsClip &bolts &satchels &tripmines &snarks &rockets &uranium &hornets &zoomed;
        }
        /// Opposing Force's part, as a save has it.
        template <class Ar>
        void serializeOpFor(Ar &ar)
        {
            ar &haveOf;
            for (std::int16_t &held : of)
                ar &held;
        }
    };

    /// Arsenal::have's weapon bits, and the state kept above them (in the
    /// same field, so that a save holds it as it always held `have`).
    inline constexpr std::uint16_t kArsenalWeapons = (1u << (kWeaponFirstOpFor - kWeaponFirstMore)) - 1u;
    inline constexpr std::uint16_t kArsenalRpgLoaded = 1u << 15; ///< a rocket in the RPG
    inline constexpr std::uint16_t kArsenalLaserOff = 1u << 14;  ///< the RPG's laser is off
    inline constexpr std::uint16_t kArsenalLongJump = 1u << 13;  ///< the long jump module is worn
    /// They Hunger's suit with no HEV in it (item_suit's flag 32): a red
    /// display, no voice, and nothing of armour, batteries, chargers or the
    /// long jump. (Set in its game only.)
    inline constexpr std::uint16_t kArsenalNoHev = 1u << 12;
    inline constexpr std::uint16_t kArsenalKept = kArsenalWeapons | kArsenalRpgLoaded | kArsenalLaserOff |
                                                  kArsenalLongJump | (HLDS_WITH(HUNGER) ? kArsenalNoHev : 0u);
    /// Arsenal::haveOf's weapon bits, and the state kept above them.
    /// (They Hunger's are in the same bits, from kWeaponFirstHunger.)
    inline constexpr std::uint16_t kArsenalOfWeapons = (1u << (kWeaponFirstHunger - kWeaponFirstOpFor)) - 1u;
    inline constexpr std::uint16_t kArsenalOfEagleLaser = 1u << 15; ///< the Desert Eagle's laser is on
    /// (... in They Hunger: the pistol's silencer is on it.)
    inline constexpr std::uint16_t kArsenalThSilencer = kArsenalOfEagleLaser;
    /// Where the bits of Arsenal::haveOf start among the weapons, in the
    /// game in play: Opposing Force's, or They Hunger's.
    inline int weaponFirstOf()
    {
#if HLDS_WITH(HUNGER)
        if (activeGame == kGameHunger)
            return kWeaponFirstHunger;
#endif
        return kWeaponFirstOpFor;
    }
#if HLDS_WITH(HUNGER)
    static_assert(kWeaponCount - kWeaponFirstHunger <= kWeaponFirstHunger - kWeaponFirstOpFor);
#endif
    inline constexpr std::uint16_t kArsenalOfKept = kArsenalOfWeapons | kArsenalOfEagleLaser;
    static_assert(kArsenalWeapons < kArsenalNoHev && kArsenalOfWeapons < kArsenalOfEagleLaser);
#if HLDS_WITH(OPFOR)
    /// Capture the Flag's power-up carried, in haveOf: 1 + its ItemKind past
    /// CtfRegeneration, 0 for none. (A match's alone: never kept.)
    inline constexpr int kArsenalOfPowerupShift = 10;
    inline constexpr std::uint16_t kArsenalOfPowerup = 7u << kArsenalOfPowerupShift;
    inline constexpr int kPowerupRegeneration = 1, kPowerupPortableHev = 2, kPowerupLongJump = 3,
                         kPowerupBackpack = 4, kPowerupAccelerator = 5;
    static_assert(kArsenalOfWeapons < (1u << kArsenalOfPowerupShift) && (kArsenalOfPowerup & kArsenalOfKept) == 0);
#endif

    /// The kinds of hurt the head-up display shows a picture of, as bits:
    /// the game's own (its health.cpp's giDmgFlags), in its order.
    enum HurtKind : std::uint8_t
    {
        kHurtPoison = 1u << 0,
        kHurtAcid = 1u << 1,
        kHurtFreeze = 1u << 2,
        kHurtDrown = 1u << 3,
        kHurtBurn = 1u << 4,
        kHurtGas = 1u << 5,
        kHurtRadiation = 1u << 6,
        kHurtShock = 1u << 7,
    };
    inline constexpr int kHurtKinds = 8;
    /// ... of the game's DMG_* bits (a trigger_hurt's "damagetype").
    constexpr std::uint8_t hurtKindsOf(std::uint32_t dmg)
    {
        return static_cast<std::uint8_t>(((dmg & (1u << 17)) ? kHurtPoison : 0) | ((dmg & (1u << 20)) ? kHurtAcid : 0) |
                                         ((dmg & ((1u << 4) | (1u << 22))) ? kHurtFreeze : 0) |
                                         ((dmg & (1u << 14)) ? kHurtDrown : 0) |
                                         ((dmg & ((1u << 3) | (1u << 21))) ? kHurtBurn : 0) |
                                         ((dmg & (1u << 16)) ? kHurtGas : 0) | ((dmg & (1u << 18)) ? kHurtRadiation : 0) |
                                         ((dmg & (1u << 8)) ? kHurtShock : 0));
    }

    /// What carries the player besides their own going (PlayerState::push).
    struct BaseVelocity
    {
        fx v[3] = {0, 0, 0};
    };

    /// Where the guns' aim was bent to, this frame (HlMonsters.hpp's
    /// autoaim): by how much across and up (turns, 65536 a circle), and
    /// whether it is on a monster -- for the crosshair.
    struct AutoAim
    {
        std::int16_t yaw = 0;
        std::int16_t pitch = 0;
        bool onTarget = false;
    };

    // DMG_* (cbase.h)
    inline constexpr std::uint32_t kDmgGeneric = 0;
    inline constexpr std::uint32_t kDmgCrush = 1u << 0;
    inline constexpr std::uint32_t kDmgBullet = 1u << 1;
    inline constexpr std::uint32_t kDmgSlash = 1u << 2;
    inline constexpr std::uint32_t kDmgBurn = 1u << 3;
    inline constexpr std::uint32_t kDmgFreeze = 1u << 4;
    inline constexpr std::uint32_t kDmgFall = 1u << 5;
    inline constexpr std::uint32_t kDmgBlast = 1u << 6;
    inline constexpr std::uint32_t kDmgClub = 1u << 7;
    inline constexpr std::uint32_t kDmgShock = 1u << 8;
    inline constexpr std::uint32_t kDmgSonic = 1u << 9;
    inline constexpr std::uint32_t kDmgEnergyBeam = 1u << 10;
    inline constexpr std::uint32_t kDmgNeverGib = 1u << 12;
    inline constexpr std::uint32_t kDmgAlwaysGib = 1u << 13;
    inline constexpr std::uint32_t kDmgDrown = 1u << 14;
    inline constexpr std::uint32_t kDmgParalyze = 1u << 15;
    inline constexpr std::uint32_t kDmgNerveGas = 1u << 16;
    inline constexpr std::uint32_t kDmgPoison = 1u << 17;
    inline constexpr std::uint32_t kDmgRadiation = 1u << 18;
    inline constexpr std::uint32_t kDmgDrownRecover = 1u << 19;
    inline constexpr std::uint32_t kDmgAcid = 1u << 20;
    inline constexpr std::uint32_t kDmgSlowBurn = 1u << 21;
    inline constexpr std::uint32_t kDmgSlowFreeze = 1u << 22;
    /// (Not the game's: PlayerState::killedBy's mark that they died, kept
    /// beside the kind of what did it, which may be none.)
    inline constexpr std::uint32_t kDmgKilled = 1u << 31;
    /// What hurts on over time (DMG_TIMEBASED).
    inline constexpr std::uint32_t kDmgTimeBased = kDmgParalyze | kDmgNerveGas | kDmgPoison | kDmgRadiation |
                                                   kDmgDrownRecover | kDmgAcid | kDmgSlowBurn | kDmgSlowFreeze;
    inline constexpr std::uint32_t kDmgGibCorpse = kDmgCrush | kDmgFall | kDmgBlast | kDmgSonic | kDmgClub;
    /// (Not the game's: "work it out from `bullet`", for monsterHurt's old
    /// callers.)
    inline constexpr std::uint32_t kDmgUnset = 0xFFFFFFFFu;

    /// What the suit says of a hurt (the game's SetSuitUpdate lines, of
    /// sentences.txt). A map's sentences begin with these, in this order
    /// (the converter puts them there), so each is its own sentence number.
    enum SuitLine : std::uint8_t
    {
        kSuitDmg0, ///< minor laceration
        kSuitDmg1, ///< major laceration
        kSuitDmg2, ///< internal bleeding
        kSuitDmg3, ///< blood toxins
        kSuitDmg4, ///< minor fracture
        kSuitDmg5, ///< major fracture
        kSuitDmg6, ///< blood loss
        kSuitDmg7, ///< seek medical attention
        kSuitDet0, ///< biohazard
        kSuitDet1, ///< chemicals
        kSuitDet2, ///< radiation
        kSuitMed1, ///< automedic on
        kSuitHeal7, ///< morphine
        kSuitHlth2, ///< health critical
        kSuitHlth3, ///< near death
        kSuitLongJump, ///< the long jump module taken
        kSuitLines,
        /// How much power it has, as a battery charges it (HEV_0P): the
        /// first of kSuitPowerLines. Not among a map's first sentences: only
        /// a map with a battery has them, after its others
        /// (LevelHeader::powerLines).
        kSuitPower0 = kSuitLines
    };
    /// The sentences.txt names, by SuitLine.
    inline constexpr const char *kSuitLineNames[kSuitLines] = {
        "HEV_DMG0", "HEV_DMG1", "HEV_DMG2", "HEV_DMG3", "HEV_DMG4", "HEV_DMG5",  "HEV_DMG6",  "HEV_DMG7",
        "HEV_DET0", "HEV_DET1", "HEV_DET2", "HEV_MED1", "HEV_HEAL7", "HEV_HLTH2", "HEV_HLTH3", "HEV_A1"};

    /// The suit's lines to come (CSUITPLAYLIST), and how long before each
    /// may be said again (its no-repeat time).
    struct SuitVoice
    {
        std::int8_t queue[4] = {-1, -1, -1, -1};
        std::int32_t waitMs = 0; ///< until the next may be said (SUITUPDATETIME)
        std::int32_t againMs[kSuitLines] = {};
        /// In a game between consoles the suit says nothing (SetSuitUpdate:
        /// "We don't play HEV sounds in multiplayer"); nor are its words
        /// sent to a console that has no card.
        bool silent = false;
    };

#if HLDS_WITH(OPFOR)
    /// The player on an Opposing Force rope (HlOpforWire.hpp: the rope keeps
    /// who holds it where, with its state): what the move leaves it of the
    /// keys, read by the rope at its next tick.
    struct RopeKeys
    {
        /// The rope they hold, as a record index + 1; 0 none. The rope puts
        /// it here (and keeps it) as it holds them.
        std::int16_t rope = 0;
        /// Set by the rope each frame it holds them: the move makes none of
        /// its own, but keeps what follows -- and takes this back.
        bool hanging = false;
        /// The game's m_bIsClimbing: looking up or down, forward or back
        /// held since the frame before (the first such frame only sets it).
        bool climbing = false;
        std::int8_t forward = 0; ///< -1, 0, 1
        bool jump = false;       ///< pressed since the rope last looked
        /// The view's axes as they were (MoveCommand's), pitch included.
        fx viewForward[3] = {kFxOne, 0, 0};
        fx viewRight[3] = {0, -kFxOne, 0};
    };
#endif

#if HLDS_WITH(DECAY)
    struct CoopHurts; // (HlCoop.hpp)
#endif
    struct PlayerState
    {
        fx origin[3] = {0, 0, 0};
        fx velocity[3] = {0, 0, 0};
        fx viewHeight = kViewHeight; ///< eyes above the origin
        bool onGround = false;
        /// The brush entity stood on, as a mover index; -1 on the world or in
        /// the air. A lift carries whoever has it here.
        std::int16_t groundMover = -1;
        bool ducked = false;   ///< using the crouched hull
        bool ducking = false;  ///< on the way down, still in the standing hull
        bool onLadder = false;
        /// The way the player is facing, horizontal, unit, Q12: what a door
        /// that opens away from the player turns away from.
        fx facingXY[2] = {kFxOne, 0};
        bool jumpHeld = false; ///< jump has not been released since the last jump
        bool duckHeld = false;
        int duckMs = 0;        ///< time since the crouch began
        bool stuck = false;    ///< the last move started inside solid and stayed there
        int stuckMs = 0;       ///< ... and for how long now
        /// Out of solid at some move since they were put where they are
        /// (spawned, loaded). Only such a player is got out from far off
        /// (unstickFar): one the map puts inside solid stays there, as the
        /// game's does -- of0a0 keeps the player in a clip box in the
        /// Osprey all through the ride, and its teleports take them from
        /// there.
        Unsaved<std::uint8_t> freeSincePlaced;
        /// Set by the move that lands: how fast the player was falling
        /// (Q12 units a second); 0 otherwise. Whoever hurts for a fall reads
        /// it.
        fx landed = 0;
        /// What has hurt the player since the caller last looked: how much
        /// in all, and where the last of it came from (`hurtKnown`: it came
        /// from somewhere).
        int hurt = 0;
        fx hurtFrom[3] = {0, 0, 0};
        bool hurtKnown = false;
        /// ... and the kinds of it the display shows (kHurt*).
        Unsaved<std::uint8_t> hurtKinds;
        /// The armour's tenths, past `inv.armor` (the game's is a float:
        /// it is worn down by four tenths of a hurt; kept in a save, as its
        /// armorvalue is).
        std::uint8_t armorTenths = 0;
        /// What the suit has to say of what hurt them (kept in a save, as the
        /// game's m_rgSuitPlayList and its no-repeat times are).
        SuitVoice suit;
        /// Killed far enough below nothing to be in pieces (Killed's
        /// GibMonster): set by the hurt, taken by whoever throws the pieces.
        Unsaved<std::uint8_t> gib;
        /// The kind of hurt (kDmg*) that killed them, for the achievements
        /// to read: 0 while they live.
        Unsaved<std::uint32_t> killedBy;
        /// How hard the world pulls them, in percent of sv_gravity (Xen's
        /// trigger_gravity); 0: all of it. Not saved here: it is kept with
        /// the game's switches (kGlobalPlayerGravity), which logicTick puts
        /// back.
        Unsaved<std::uint8_t> gravityPercent;
        /// What the push fields they are in push them by this frame (Q12
        /// units a second): their base velocity, set by logicTick. Upwards it
        /// is an acceleration; along the ground, a carry (pm_shared's).
        Unsaved<BaseVelocity> push;
        /// How much less than the world's the ground holds them this frame,
        /// in percent (func_friction's volumes, set by logicTick: the game's
        /// pmove->friction, put back after each move).
        Unsaved<std::uint8_t> slip;
        /// Where the guns' aim was bent to (HlMonsters.hpp's autoaim).
        Unsaved<AutoAim> autoAim;
#if HLDS_WITH(DECAY)
        struct Coop
        {
            /// Decay's partner, on the host: what hurts them is noted here,
            /// to be told their own console (HlCoop.hpp). Null: nobody's
            /// partner.
            CoopHurts *hurts = nullptr;
            /// Where what they do in a mission is counted; null: nowhere.
            MissionTally *tally = nullptr;
        };
        Unsaved<Coop> coop;
#endif
        /// The brush entity the last move ran into sideways, as a mover
        /// index; -1 if none. What a box that can be pushed is pushed by.
        std::int16_t touchedMover = -1;
        /// ... and how fast the player was going when they ran into it: by
        /// the time the move is over, that speed has been taken off them.
        fx touchVelocity[2] = {0, 0};
        std::int32_t health = 100;
        Inventory inv;
        /// The rest of what they carry (owned by the game, not saved with
        /// this: a pointer is no part of the state). Null: none of it.
        Arsenal *arsenal = nullptr;
        /// The COMMAND line's cheats (owned by the game; not saved). Null:
        /// none.
        const Cheats *cheats = nullptr;
        /// How many ms until the next footstep may be heard (playerSteps).
        fx stepLeft = 0;
        /// How deep in liquid: 0 not at all, 1 feet, 2 waist, 3 over the
        /// eyes. And what the liquid is (kContents*).
        std::uint8_t waterLevel = 0;
        std::int8_t waterType = kContentsEmpty;
        int waterJumpMs = 0;   ///< left of a jump out of the water onto a ledge
        fx waterJumpDir[2] = {0, 0};
        int underMs = 0;       ///< how long the eyes have been under
        int hurtMs = 0;        ///< until the liquid (or the lack of air) next hurts
        int drownStep = 2;     ///< what the last breath not taken cost (the next costs 1 more, up to 5)
        /// Health drowning took, still to be given back, and how long until
        /// the next of it is (kept in a save, as m_idrowndmg and
        /// m_idrownrestored are).
        int drownOwed = 0;
        int drownBackMs = 2000;
#if HLDS_WITH(OPFOR)
        /// The barnacle grapple has hold of something the player is pulled
        /// to: their next move is the game's fly move (MOVETYPE_FLY) -- no
        /// weight, no keys, no ground to rub on -- and it takes this back.
        /// The grapple sets it again each frame it pulls.
        Unsaved<std::uint8_t> grappled;
        /// On a rope: the keys for it.
        Unsaved<RopeKeys> rope;
#endif
        /// How long before each of the suit's power lines (kSuitPower0) may
        /// be said again. (Last, so that all the hot code reads stays where
        /// it was.)
        Unsaved<std::array<std::uint16_t, kSuitPowerLines>> powerMs;
    };

    /// Whether the player is in the air, for the controls' crouch jump
    /// (HlControls.hpp): off the ground and off a ladder, and not where jump
    /// swims (to the waist) nor climbing out of the water.
    inline bool playerInAir(const PlayerState &s)
    {
        return !s.onGround && !s.onLadder && s.waterLevel < 2 && s.waterJumpMs <= 0;
    }

    /// Whether nothing may hurt the player (the god cheat).
    inline bool godMode(const PlayerState &player) { return player.cheats != nullptr && player.cheats->god; }

    /// Whether the suit worn is They Hunger's with no HEV in it
    /// (kArsenalNoHev). Never in another game.
    inline bool suitNoHev(const PlayerState &player)
    {
#if HLDS_WITH(HUNGER)
        return player.arsenal != nullptr && (player.arsenal->have & kArsenalNoHev) != 0;
#else
        (void)player;
        return false;
#endif
    }

#if HLDS_WITH(HUNGER)
    /// They Hunger's suit just put on: one with no HEV in it (its flag 32;
    /// any given by name) or one with, which takes the other's place.
    inline void suitTaken(PlayerState &player, bool noHev)
    {
        if (player.arsenal == nullptr)
            return;
        Arsenal &ars = *player.arsenal;
        ars.have = static_cast<std::uint16_t>(noHev ? ars.have | kArsenalNoHev : ars.have & ~kArsenalNoHev);
    }
#endif

    /// SetSuitUpdate: the suit is to say `line`, unless it has said it in
    /// the last `againMs` (or has no room for more, or there is no suit, or
    /// it is one with no voice: suitNoHev).
    inline void suitUpdate(PlayerState &player, int line, std::int32_t againMs)
    {
        SuitVoice &suit = player.suit;
        if (!(player.inv.have & 1) || suit.silent || suitNoHev(player) || line < 0 || line >= kSuitLines || suit.againMs[line] > 0)
            return;
        for (std::int8_t &slot : suit.queue)
        {
            if (slot >= 0)
                continue;
            slot = static_cast<std::int8_t>(line);
            suit.againMs[line] = againMs;
            return;
        }
    }

    /// The suit is to say how much power it has, as the game's battery has
    /// it do: to the nearest five in a hundred, and none of them twice in
    /// thirty seconds.
    inline void suitPowerUpdate(PlayerState &player)
    {
        const int power = player.inv.armor + (player.armorTenths >= 5 ? 1 : 0);
        int line = static_cast<int>(static_cast<unsigned>(power < 0 ? 0 : power) / 5u);
        line = line > kSuitPowerLines ? kSuitPowerLines - 1 : line > 0 ? line - 1 : 0;
        SuitVoice &suit = player.suit;
        if (!(player.inv.have & 1) || suit.silent || suitNoHev(player) || player.powerMs.value[line] > 0)
            return;
        for (std::int8_t &slot : suit.queue)
        {
            if (slot >= 0)
                continue;
            slot = static_cast<std::int8_t>(kSuitPower0 + line);
            player.powerMs.value[line] = 30000;
            return;
        }
    }

#if !defined(__NDS__)
    namespace detail
    {
        /// A hurt as diag::hurt is told of it: the player as they were at
        /// the start of playerTakeDamage and as they are at its end.
        struct HurtDiag
        {
            const PlayerState &player;
            diag::Hurt seen{};
            HurtDiag(const PlayerState &p, std::int32_t amount, std::uint32_t type, const fx *from) : player(p)
            {
                seen.amount = amount;
                seen.type = type;
                seen.known = from != nullptr;
                for (int a = 0; a < 3; ++a)
                {
                    seen.from[a] = from != nullptr ? from[a] : 0;
                    seen.velocity0[a] = p.velocity[a];
                }
                seen.health0 = p.health;
                seen.armor0 = p.inv.armor;
            }
            ~HurtDiag()
            {
                if (diag::hurt == nullptr)
                    return;
                for (int a = 0; a < 3; ++a)
                    seen.velocity[a] = player.velocity[a];
                seen.health = player.health;
                seen.armor = player.inv.armor;
                diag::hurt(seen);
            }
        };
    } // namespace detail
#endif

    /// CBasePlayer::TakeDamage: `amount` of the kind `type` (kDmg*). The
    /// armour takes four fifths of what is not a fall or drowning, being worn
    /// down by half of that; the rest, rounded down, is health. Then the
    /// suit says what it was, as the game's does; and one who dies of it
    /// below -40 is in pieces (`gib`). `from`: where it came from, if it came
    /// from somewhere. `kinds`: what the display shows of it (kHurt*). What
    /// came off their health.
    inline std::int32_t playerTakeDamage(PlayerState &player, std::int32_t amount, std::uint32_t type = kDmgGeneric,
                                         const fx *from = nullptr, std::uint8_t kinds = 0)
    {
        HL_DIAG_ONLY(const detail::HurtDiag hurtDiag(player, amount, type, from);)
        if (amount <= 0 || godMode(player) || player.health <= 0)
            return 0;
        player.hurt += amount;
#if HLDS_WITH(DECAY)
        if (player.coop.value.tally != nullptr)
            MissionTally::add(player.coop.value.tally->damage, amount);
#endif
        player.hurtKnown = from != nullptr;
        for (int i = 0; from != nullptr && i < 3; ++i)
            player.hurtFrom[i] = from[i];
        player.hurtKinds.value |= kinds;
        // In tenths: the game's armour is a float, worn by 0.4 of a hurt.
        std::int32_t taken10 = amount * 10;
        std::int32_t armor10 = player.inv.armor * 10 + player.armorTenths;
        if (armor10 > 0 && !(type & (kDmgFall | kDmgDrown)))
        {
            const std::int32_t cost10 = amount * 4;
            if (cost10 > armor10)
            {
                taken10 -= armor10 * 2;
                armor10 = 0;
            }
            else
            {
                armor10 -= cost10;
                taken10 = amount * 2;
            }
            player.inv.armor = static_cast<std::int16_t>(armor10 / 10);
            player.armorTenths = static_cast<std::uint8_t>(armor10 % 10);
        }
        const std::int32_t before = player.health;
        const std::int32_t lost = taken10 / 10; // (floor: the cast the game calls critical)
        // The push (CBaseMonster::TakeDamage's): away from where it came
        // from, taken 10 lower so that the body goes up a little, at five
        // times the health it costs -- ten crouched, the game's force being
        // by the box's size -- and at most 1000. None from nowhere (a fall,
        // the water, a trigger), none on a ladder. Before the death: a blow
        // that kills throws the body too.
        if (from != nullptr && !player.onLadder && lost > 0)
        {
            std::int32_t force = lost * (player.ducked ? 10 : 5);
            force = force > 1000 ? 1000 : force;
            const fx way[3] = {from[0] - player.origin[0], from[1] - player.origin[1],
                               from[2] - fxFromInt(10) - player.origin[2]};
            const fx length = fxLength(way);
            for (int a = 0; a < 3 && length > 0; ++a)
                player.velocity[a] -= static_cast<fx>(static_cast<std::int64_t>(way[a]) * fxFromInt(force) / length);
        }
        player.health -= lost;
        if (player.health <= 0)
        {
            // Killed: GIB_ALWAYS, or GIB_NORMAL below -40.
            if ((type & kDmgAlwaysGib) || (player.health < -40 && !(type & kDmgNeverGib)))
                player.gib.value = 1;
            player.killedBy.value = type | kDmgKilled;
            return lost;
        }
        if (lost <= 0)
            return lost;
        // How bad is it, doc? (On the health as it now is.)
        const bool trivial = player.health > 75 || amount < 5;
        const bool major = amount > 25;
        const bool critical = player.health < 30;
        constexpr std::int32_t k30Sec = 30000, k1Min = 60000, k5Min = 300000, k10Min = 600000, k30Min = 1800000;
        if (!trivial || (type & kDmgTimeBased))
        {
            if ((type & kDmgClub) && major)
                suitUpdate(player, kSuitDmg4, k30Sec);
            if (type & (kDmgFall | kDmgCrush))
                suitUpdate(player, major ? kSuitDmg5 : kSuitDmg4, k30Sec);
            if ((type & kDmgBullet) && amount > 5)
                suitUpdate(player, kSuitDmg6, k30Sec);
            if (type & kDmgSlash)
                suitUpdate(player, major ? kSuitDmg1 : kSuitDmg0, k30Sec);
            if ((type & kDmgSonic) && major)
                suitUpdate(player, kSuitDmg2, k1Min);
            if (type & (kDmgPoison | kDmgParalyze))
                suitUpdate(player, kSuitDmg3, k1Min);
            if (type & kDmgAcid)
                suitUpdate(player, kSuitDet1, k1Min);
            if (type & kDmgNerveGas)
                suitUpdate(player, kSuitDet0, k1Min);
            if (type & kDmgRadiation)
                suitUpdate(player, kSuitDet2, k1Min);
        }
        if (!trivial && major && before >= 75)
        {
            suitUpdate(player, kSuitMed1, k30Min);
            suitUpdate(player, kSuitHeal7, k30Min);
        }
        if (!trivial && critical && before < 75)
        {
            if (player.health < 6)
                suitUpdate(player, kSuitHlth3, k10Min);
            else if (player.health < 20)
                suitUpdate(player, kSuitHlth2, k10Min);
            // (One time in four: the game's RANDOM_LONG(0, 3); here by the
            // hurt so far, which is as good as chance.)
            if ((player.hurt & 3) == 0 && before < 50)
                suitUpdate(player, kSuitDmg7, k5Min);
        }
        return lost;
    }
    /// How hard the world pulls (sv_gravity).
    inline fx gravityOf(const PlayerState &player) { return player.cheats != nullptr ? player.cheats->gravity : kGravity; }
    /// ... nor anything go for them (notarget).
    inline bool unseen(const PlayerState &player) { return player.cheats != nullptr && player.cheats->notarget; }

    /// Every weapon the player has, a bit each (1 << kWeapon*): the first
    /// six's, the Arsenal's, then Opposing Force's.
    inline std::uint32_t weaponBits(const PlayerState &player)
    {
        std::uint32_t bits = player.inv.have & ~1u; // (bit 0 is the suit)
        if (const Arsenal *more = player.arsenal)
            bits |= static_cast<std::uint32_t>(more->have & kArsenalWeapons) << kWeaponFirstMore |
#if HLDS_WITH(HUNGER)
                    static_cast<std::uint32_t>(more->haveOf & kArsenalOfWeapons) << weaponFirstOf();
#else
                    static_cast<std::uint32_t>(more->haveOf & kArsenalOfWeapons) << kWeaponFirstOpFor;
#endif
        return bits;
    }
    /// Whether the player has weapon `which`.
    inline bool hasWeapon(const PlayerState &player, int which)
    {
        return static_cast<unsigned>(which) < kWeaponCount && ((weaponBits(player) >> which) & 1u) != 0;
    }
#if HLDS_WITH(OPFOR)
    /// The power-up the player carries (kPowerup*), 0 for none.
    inline int powerupCarried(const PlayerState &player)
    {
        return player.arsenal != nullptr ? (player.arsenal->haveOf & kArsenalOfPowerup) >> kArsenalOfPowerupShift : 0;
    }
#endif
    /// The game's five kinds of weapon, as its slots 1 to 5 have them: the
    /// crowbar; the pistols; the rifles; the heavy ones (still to come); what
    /// is thrown or put down. Each kind's weapons in the game's order; `count`
    /// is how many. Opposing Force has seven (GameInfo::weaponSlots), its own
    /// in among them, as its slots have them.
    inline constexpr int kWeaponCategories = 5;
    inline const std::uint8_t *weaponsOfCategory(int category, int &count)
    {
        static const std::uint8_t kLists[kWeaponCategories][4] = {
            {kWeaponCrowbar},
            {kWeaponGlock, kWeaponPython},
            {kWeaponMp5, kWeaponShotgun, kWeaponCrossbow},
            {kWeaponRpg, kWeaponGauss, kWeaponEgon, kWeaponHornetgun},
            {kWeaponGrenade, kWeaponSatchel, kWeaponTripmine, kWeaponSnark}};
        static const int kCounts[kWeaponCategories] = {1, 2, 3, 4, 4};
#if HLDS_WITH(OPFOR)
        // (Only Opposing Force's program has its weapons: kWeaponRows.)
        static const std::uint8_t kOpFor[7][5] = {
            {kWeaponCrowbar, kWeaponPipeWrench, kWeaponKnife, kWeaponGrapple},
            {kWeaponGlock, kWeaponPython, kWeaponEagle},
            {kWeaponMp5, kWeaponShotgun, kWeaponCrossbow},
            {kWeaponRpg, kWeaponGauss, kWeaponEgon, kWeaponHornetgun},
            {kWeaponGrenade, kWeaponSatchel, kWeaponTripmine, kWeaponSnark, kWeaponPenguin},
            {kWeaponM249, kWeaponDisplacer, kWeaponSniper},
            {kWeaponSpores, kWeaponShock}};
        static const std::uint8_t kOpForCounts[7] = {4, 3, 3, 4, 5, 3, 2};
        if (activeGame == kGameOpFor)
        {
            const bool in = category >= 1 && category <= 7;
            count = in ? kOpForCounts[category - 1] : 0;
            return in ? kOpFor[category - 1] : nullptr;
        }
#endif
#if HLDS_WITH(HUNGER)
        // They Hunger's in among Half-Life's, as its five slots have them.
        static const std::uint8_t kHunger[kWeaponCategories][5] = {
            {kWeaponCrowbar, kWeaponShovel, kWeaponSpanner},
            {kWeaponGlock, kWeaponPython, kWeaponAp9, kWeaponTaurus},
            {kWeaponMp5, kWeaponShotgun, kWeaponCrossbow, kWeaponHkg36, kWeaponEinar1},
            {kWeaponRpg, kWeaponGauss, kWeaponEgon, kWeaponHornetgun},
            {kWeaponGrenade, kWeaponSatchel, kWeaponTripmine, kWeaponSnark, kWeaponMedkit}};
        static const std::uint8_t kHungerCounts[kWeaponCategories] = {3, 4, 5, 4, 5};
        if (activeGame == kGameHunger)
        {
            const bool in = category >= 1 && category <= kWeaponCategories;
            count = in ? kHungerCounts[category - 1] : 0;
            return in ? kHunger[category - 1] : nullptr;
        }
#endif
        if (category < 1 || category > kWeaponCategories)
        {
            count = 0;
            return nullptr;
        }
#if HLDS_WITH(DECAY)
        // Decay's two of its own: its aliens' hands, the displacer.
        static const std::uint8_t kDecayHands[] = {kWeaponCrowbar, kWeaponVorti};
        static const std::uint8_t kDecayThrown[] = {kWeaponGrenade, kWeaponSatchel, kWeaponTripmine, kWeaponSnark,
                                                    kWeaponDisplacer};
        if (activeGame == kGameDecay && (category == 1 || category == 5))
        {
            count = category == 1 ? 2 : 5;
            return category == 1 ? kDecayHands : kDecayThrown;
        }
#endif
        count = kCounts[category - 1];
        return kLists[category - 1];
    }
    /// Which of them weapon `which` is (1..5, or 7), or 0.
    inline int weaponCategory(int which)
    {
        for (int c = 1; c <= activeGameInfo().weaponSlots; ++c)
        {
            int count = 0;
            const std::uint8_t *list = weaponsOfCategory(c, count);
            for (int k = 0; k < count; ++k)
            {
                if (list[k] == which)
                    return c;
            }
        }
        return 0;
    }

    /// ... given it, or taken from them.
    inline void giveWeapon(PlayerState &player, int which)
    {
        if (which > kWeaponNone && which < kWeaponFirstMore)
            player.inv.have = static_cast<std::uint8_t>(player.inv.have | (1u << which));
        else if (which >= kWeaponFirstMore && which < kWeaponFirstOpFor && player.arsenal != nullptr)
            player.arsenal->have = static_cast<std::uint16_t>(player.arsenal->have | (1u << (which - kWeaponFirstMore)));
#if HLDS_WITH(HUNGER)
        else if (which >= weaponFirstOf() && which < weaponFirstOf() + 10 && which < kWeaponCount &&
                 player.arsenal != nullptr)
            player.arsenal->haveOf =
                static_cast<std::uint16_t>(player.arsenal->haveOf | (1u << (which - weaponFirstOf())));
#else
        else if (which >= kWeaponFirstOpFor && which < kWeaponCount && player.arsenal != nullptr)
            player.arsenal->haveOf =
                static_cast<std::uint16_t>(player.arsenal->haveOf | (1u << (which - kWeaponFirstOpFor)));
#endif
    }
    inline void takeWeapon(PlayerState &player, int which)
    {
        if (which > kWeaponNone && which < kWeaponFirstMore)
            player.inv.have = static_cast<std::uint8_t>(player.inv.have & ~(1u << which));
        else if (which >= kWeaponFirstMore && which < kWeaponFirstOpFor && player.arsenal != nullptr)
            player.arsenal->have = static_cast<std::uint16_t>(player.arsenal->have & ~(1u << (which - kWeaponFirstMore)));
#if HLDS_WITH(HUNGER)
        else if (which >= weaponFirstOf() && which < weaponFirstOf() + 10 && which < kWeaponCount &&
                 player.arsenal != nullptr)
            player.arsenal->haveOf =
                static_cast<std::uint16_t>(player.arsenal->haveOf & ~(1u << (which - weaponFirstOf())));
#else
        else if (which >= kWeaponFirstOpFor && which < kWeaponCount && player.arsenal != nullptr)
            player.arsenal->haveOf =
                static_cast<std::uint16_t>(player.arsenal->haveOf & ~(1u << (which - kWeaponFirstOpFor)));
#endif
    }

    /// What a touch of category `category`'s slot asks for: with one of its
    /// weapons in hand, the next of them the player has (round again); else
    /// the first they have. The one in hand if it is the only one (the
    /// caller makes that a reload); kWeaponNone if they have none of them.
    inline std::uint8_t weaponOfCategory(const PlayerState &player, int category)
    {
        int count = 0;
        const std::uint8_t *list = weaponsOfCategory(category, count);
        int at = -1;
        for (int k = 0; k < count; ++k)
        {
            if (list[k] == player.inv.current)
                at = k;
        }
        for (int n = 1; n <= count; ++n)
        {
            const std::uint8_t which = list[(at + n + count) % count];
            if (hasWeapon(player, which))
                return which;
        }
        return kWeaponNone;
    }

    namespace detail
    {
        inline fx scaleTime(fx value, std::int32_t dt)
        {
            // (A step under half a second fits 16 bits: then one SMULWB.)
            if (dt >= -32768 && dt <= 32767)
                return smulwb(value, dt);
            return static_cast<fx>((static_cast<std::int64_t>(value) * dt) >> kTimeShift);
        }

        inline fx dotQ12(const fx *a, const fx *b)
        {
            return static_cast<fx>((static_cast<std::int64_t>(a[0]) * b[0] +
                                    static_cast<std::int64_t>(a[1]) * b[1] +
                                    static_cast<std::int64_t>(a[2]) * b[2]) >>
                                   kFxShift);
        }

        /// dot(v, n) with v Q12 and n Q30: Q12.
        inline fx dotNormal(const fx *v, const std::int32_t *n)
        {
            return static_cast<fx>((static_cast<std::int64_t>(v[0]) * n[0] +
                                    static_cast<std::int64_t>(v[1]) * n[1] +
                                    static_cast<std::int64_t>(v[2]) * n[2]) >>
                                   kNormalShift);
        }

        inline fx clampFx(fx v, fx lo, fx hi)
        {
            return v < lo ? lo : (v > hi ? hi : v);
        }

        /// Remove from `in` its component into the plane `normal` (times
        /// `overbounce`, in hundredths: above 100 it bounces off).
        inline void clipVelocity(const fx *in, const std::int32_t *normal, fx *out, int overbounce = 100)
        {
            fx backoff = dotNormal(in, normal);
            if (overbounce != 100)
                backoff = static_cast<fx>(static_cast<std::int64_t>(backoff) * overbounce / 100);
            for (int i = 0; i < 3; ++i)
            {
                const fx change =
                    static_cast<fx>((static_cast<std::int64_t>(normal[i]) * backoff) >> kNormalShift);
                out[i] = in[i] - change;
                if (out[i] > -kStopEpsilon && out[i] < kStopEpsilon)
                    out[i] = 0;
            }
        }

        struct Mover
        {
            PlayerState &s;
            const MoveWorld &world;
            std::int32_t dt; ///< Q16 seconds

            /// The WORLD's hull for the player's current stance: what "stuck in
            /// solid" is judged against (HlMovers.hpp says why brushes are
            /// left out of that question).
            const Hull &hull() const { return s.ducked ? world.crouched : world.standing; }

            /// `v` times the player's own friction (pmove->friction: 1, less
            /// in a func_friction), which scales what the keys can add as
            /// well as what the ground takes away. At 0, as down c1a1c's lift
            /// shaft, the keys do nothing at all.
            fx byFriction(fx v) const
            {
                return s.slip.value == 0 ? v
                                         : static_cast<fx>(static_cast<std::int64_t>(v) * (100 - s.slip.value) / 100);
            }
            /// A move, against the world and every solid brush.
            Trace trace(const fx *from, const fx *to) const
            {
                const Trace tr = traceAll(world, s.ducked, from, to);
                // Walked into, not stood on: its face is nearer upright than
                // flat.
                if (tr.mover >= 0 && tr.fraction < kFractionOne && tr.normal[2] < kFloorNormalZ &&
                    tr.normal[2] > -kFloorNormalZ)
                {
                    s.touchedMover = tr.mover;
                    s.touchVelocity[0] = s.velocity[0];
                    s.touchVelocity[1] = s.velocity[1];
                }
                return tr;
            }

            void checkVelocity()
            {
                for (int i = 0; i < 3; ++i)
                    s.velocity[i] = clampFx(s.velocity[i], -kMaxVelocity, kMaxVelocity);
            }

            /// Gravity is applied in two halves, before and after the move,
            /// which makes the position exact for constant acceleration.
            void halfGravity()
            {
                const int percent = s.gravityPercent.value;
                const fx pull = percent != 0 ? static_cast<fx>((static_cast<std::int64_t>(gravityOf(s)) * percent) / 100)
                                             : gravityOf(s);
                s.velocity[2] -= scaleTime(pull, dt) / 2;
                checkVelocity();
            }

            /// A push field's push up: what it adds to the speed upwards this
            /// move (PM_AddCorrectGravity's base velocity).
            void pushUp()
            {
                s.velocity[2] += scaleTime(s.push.value.v[2], dt);
                checkVelocity();
            }
            /// ... and its carry along the ground: in for the move, out again
            /// after it.
            /// (In the water nothing of it has gone into a push up: all
            /// three of it carry.)
            void carry(int sign, bool all = false)
            {
                for (int i = 0; i < (all ? 3 : 2); ++i)
                    s.velocity[i] += sign * s.push.value.v[i];
            }

            void categorizePosition()
            {
                if (s.velocity[2] > kLeaveGroundSpeed)
                {
                    s.onGround = false;
                    s.groundMover = -1;
                    return;
                }
                fx below[3] = {s.origin[0], s.origin[1], s.origin[2] - fxFromInt(2)};
                const Trace tr = trace(s.origin, below);
                // No hit leaves the normal at zero, which is "too steep" too.
                s.onGround = tr.normal[2] >= kFloorNormalZ;
                s.groundMover = s.onGround ? tr.mover : static_cast<std::int16_t>(-1);
                if (s.onGround && !tr.startSolid && !tr.allSolid)
                {
                    for (int i = 0; i < 3; ++i)
                        s.origin[i] = tr.endPos[i];
                }
            }

            /// How deep in liquid the player is: sampled at the feet, the
            /// waist and the eyes, as the game does.
            void checkWater()
            {
                const fx feet = s.ducked ? kCrouchedFeet : kStandingFeet;
                fx p[3] = {s.origin[0], s.origin[1], s.origin[2] - feet + fxFromInt(1)};
                s.waterLevel = 0;
                s.waterType = kContentsEmpty;
                const int atFeet = pointContents(world, p);
                if (!isLiquid(atFeet))
                    return;
                s.waterType = static_cast<std::int8_t>(atFeet);
                s.waterLevel = 1;
                p[2] = s.origin[2];
                if (!isLiquid(pointContents(world, p)))
                    return;
                s.waterLevel = 2;
                p[2] = s.origin[2] + s.viewHeight;
                if (isLiquid(pointContents(world, p)))
                    s.waterLevel = 3;
            }

            /// What being in it costs: breath, after twelve seconds under
            /// -- 3, then 4, then 5 a second -- given back 10 every two
            /// seconds once breathing again; and slime and lava, by the
            /// second and by how deep.
            void waterHurts(int ms)
            {
                if (s.hurtMs > 0)
                    s.hurtMs -= ms;
                if (s.waterLevel == 3)
                {
                    s.underMs += ms;
                    s.drownBackMs = 2000; // (none given back while under)
                    if (s.underMs > 12000 && s.hurtMs <= 0)
                    {
                        if (s.drownStep < 5)
                            ++s.drownStep;
                        playerTakeDamage(s, s.drownStep, kDmgDrown, nullptr, kHurtDrown);
                        s.drownOwed += s.drownStep;
                        s.hurtMs = 1000;
                    }
                }
                else
                {
                    s.underMs = 0;
                    s.drownStep = 2;
                    if (s.drownOwed > 0 && s.health > 0 && (s.drownBackMs -= ms) <= 0)
                    {
                        const int back = s.drownOwed < 10 ? s.drownOwed : 10;
                        s.health = s.health + back > 100 ? 100 : s.health + back;
                        s.drownOwed -= back;
                        s.drownBackMs += 2000;
                    }
                }
                if (s.waterLevel > 0 && s.hurtMs <= 0 &&
                    (s.waterType == kContentsLava || s.waterType == kContentsSlime))
                {
                    // (The game's DMG_BURN and DMG_ACID.)
                    const bool lava = s.waterType == kContentsLava;
                    playerTakeDamage(s, (lava ? 10 : 4) * s.waterLevel, lava ? kDmgBurn : kDmgAcid, nullptr,
                                     lava ? kHurtBurn : kHurtAcid);
                    s.hurtMs = 1000;
                }
            }

            /// The fastest the keys may ask for.
            fx topSpeed(const MoveCommand &cmd) const
            {
                return cmd.use && s.onGround ? kMaxSpeed / 3 : kMaxSpeed;
            }

            /// Swimming: the keys move along where the player LOOKS, there is
            /// no gravity, and left alone they sink slowly.
            void waterMove(const MoveCommand &cmd)
            {
                // (Crouched, a third of it, as on land.)
                fx asked = cmd.walk ? kWalkWishSpeed : kWishSpeed;
                if (s.ducked)
                    asked = fxMul(asked, kDuckSpeedScale);
                fx wishVel[3];
                for (int i = 0; i < 3; ++i)
                    wishVel[i] = fxMul(cmd.viewForward[i], asked * cmd.forward) +
                                 fxMul(cmd.viewRight[i], asked * cmd.side);
                if (cmd.forward == 0 && cmd.side == 0 && !cmd.jump)
                    wishVel[2] -= fxFromInt(60);
                fx wishSpeed = fxLength(wishVel);
                fx wishDir[3] = {0, 0, 0};
                if (wishSpeed > 0)
                {
                    for (int i = 0; i < 3; ++i)
                        wishDir[i] = static_cast<fx>(
                            (static_cast<std::int64_t>(wishVel[i]) << kFxShift) / wishSpeed);
                }
                if (wishSpeed > topSpeed(cmd))
                    wishSpeed = topSpeed(cmd);
                wishSpeed = (wishSpeed * 8) / 10;
                carry(1, true);

                // The water's drag, on all three axes.
                const fx speed = fxLength(s.velocity);
                fx newSpeed = 0;
                if (speed > 0)
                {
                    newSpeed = speed - byFriction(scaleTime(speed * kFriction, dt));
                    if (newSpeed < 0)
                        newSpeed = 0;
                    for (int i = 0; i < 3; ++i)
                        s.velocity[i] = static_cast<fx>(
                            (static_cast<std::int64_t>(s.velocity[i]) * newSpeed) / speed);
                }
                if (wishSpeed >= kStopEpsilon)
                {
                    const fx addSpeed = wishSpeed - newSpeed;
                    if (addSpeed > 0)
                    {
                        fx accelSpeed = byFriction(scaleTime(wishSpeed * kAccelerate, dt));
                        if (accelSpeed > addSpeed)
                            accelSpeed = addSpeed;
                        for (int i = 0; i < 3; ++i)
                            s.velocity[i] += fxMul(accelSpeed, wishDir[i]);
                    }
                }

                // As the game does in water: where the move ends, pressed
                // down onto from a step's height and a unit above it, so a
                // step or a slope under the water is gone up as it is swum
                // into. Only if that is in something solid, the move as any.
                // (In solid as the game's trace says, brushes included: a
                // trace ignores a brush it starts in, so a landing inside a
                // wall the press-down also starts in would be taken, and the
                // swimmer would go on through.)
                fx dest[3], start[3];
                for (int i = 0; i < 3; ++i)
                    start[i] = dest[i] = s.origin[i] + scaleTime(s.velocity[i], dt);
                start[2] += kStepSize + fxFromInt(1);
                const Trace tr = trace(start, dest);
                if (!tr.startSolid && !tr.allSolid && positionFree(world, s.ducked, start))
                {
                    for (int i = 0; i < 3; ++i)
                        s.origin[i] = tr.endPos[i];
                    return;
                }
                flyMove();
            }

            /// At the surface, facing a ledge with room above it: up and over.
            void checkWaterJump(const MoveCommand &cmd)
            {
                if (s.waterJumpMs > 0 || s.velocity[2] < -fxFromInt(180))
                    return;
                // Not while backing away from what is ahead.
                const fx flat[3] = {s.velocity[0], s.velocity[1], 0};
                if (fxLengthSquared(flat) > 0 &&
                    fxMul(s.velocity[0], cmd.forwardXY[0]) + fxMul(s.velocity[1], cmd.forwardXY[1]) < 0)
                    return;
                // Both looks are lines, not the player's box: a box as tall
                // as the player, lifted to the top of them, would meet the
                // very ledge it is looking over.
                fx from[3] = {s.origin[0], s.origin[1], s.origin[2] + fxFromInt(8)};
                fx to[3] = {from[0] + cmd.forwardXY[0] * 24, from[1] + cmd.forwardXY[1] * 24, from[2]};
                fx at[3], normal[3]; // (normal: Q12)
                if (!traceShotWall(world, from, to, at, normal))
                    return; // nothing ahead
                if ((normal[2] < 0 ? -normal[2] : normal[2]) * 10 >= kFxOne)
                    return; // not a wall: |z| is 0.1 or more
                from[2] = to[2] = s.origin[2] + (s.ducked ? kCrouchedFeet : kStandingFeet);
                if (!lineClear(world, from, to))
                    return; // no room over it
                s.waterJumpMs = 2000;
                s.velocity[2] = fxFromInt(225);
                s.waterJumpDir[0] = -normal[0] * 50;
                s.waterJumpDir[1] = -normal[1] * 50;
            }

            void friction()
            {
                const fx speed = fxLength(s.velocity);
                if (speed < kStopEpsilon)
                    return;
                fx drop = 0;
                if (s.onGround)
                {
                    // Standing at the lip of a drop doubles the friction, so
                    // the player does not slide off ledges: look 16 units ahead
                    // for ground within 34 units of the feet.
                    fx start[3];
                    fx stop[3];
                    for (int i = 0; i < 2; ++i)
                    {
                        start[i] = s.origin[i] +
                                   static_cast<fx>((static_cast<std::int64_t>(s.velocity[i]) * 16
                                                    << kFxShift) /
                                                   speed);
                        stop[i] = start[i];
                    }
                    start[2] = s.origin[2] - (s.ducked ? kCrouchedFeet : kStandingFeet);
                    stop[2] = start[2] - fxFromInt(34);
                    const Trace tr = trace(start, stop);
                    const int friction =
                        tr.fraction == kFractionOne ? kFriction * kEdgeFriction : kFriction;
                    const fx control = speed < kStopSpeed ? kStopSpeed : speed;
                    drop = scaleTime(static_cast<fx>(static_cast<std::int64_t>(control) * friction *
                                                     (100 - s.slip.value) / 100),
                                     dt);
                }
                fx newSpeed = speed - drop;
                if (newSpeed < 0)
                    newSpeed = 0;
                for (int i = 0; i < 3; ++i)
                {
                    s.velocity[i] = static_cast<fx>(
                        (static_cast<std::int64_t>(s.velocity[i]) * newSpeed) / speed);
                }
            }

            void accelerate(const fx *wishDir, fx wishSpeed, fx cappedSpeed, int accel)
            {
                const fx addSpeed = cappedSpeed - dotQ12(s.velocity, wishDir);
                if (addSpeed <= 0)
                    return;
                fx accelSpeed = byFriction(scaleTime(
                    static_cast<fx>(clampFx(wishSpeed, 0, kMaxVelocity)) * accel, dt));
                if (accelSpeed > addSpeed)
                    accelSpeed = addSpeed;
                for (int i = 0; i < 3; ++i)
                    s.velocity[i] += fxMul(accelSpeed, wishDir[i]);
            }

            /// Slide along whatever is in the way, up to four times.
            void flyMove()
            {
                constexpr int kMaxPlanes = 5;
                std::int32_t planes[kMaxPlanes][3];
                int planeCount = 0;
                fx original[3];
                fx primal[3];
                for (int i = 0; i < 3; ++i)
                    original[i] = primal[i] = s.velocity[i];

                std::int64_t allFraction = 0;
                std::int32_t timeLeft = dt;
                for (int bump = 0; bump < 4; ++bump)
                {
                    if (s.velocity[0] == 0 && s.velocity[1] == 0 && s.velocity[2] == 0)
                        break;
                    fx end[3];
                    for (int i = 0; i < 3; ++i)
                        end[i] = s.origin[i] + scaleTime(s.velocity[i], timeLeft);

                    const Trace tr = trace(s.origin, end);
                    allFraction += tr.fraction;
                    if (tr.allSolid)
                    {
                        s.velocity[0] = s.velocity[1] = s.velocity[2] = 0;
                        return;
                    }
                    if (tr.fraction > 0)
                    {
                        for (int i = 0; i < 3; ++i)
                        {
                            s.origin[i] = tr.endPos[i];
                            original[i] = s.velocity[i];
                        }
                        planeCount = 0;
                    }
                    if (tr.fraction == kFractionOne)
                        break;

                    timeLeft -= static_cast<std::int32_t>(
                        (static_cast<std::int64_t>(timeLeft) * tr.fraction) >> kFractionShift);

                    if (planeCount >= kMaxPlanes)
                    {
                        s.velocity[0] = s.velocity[1] = s.velocity[2] = 0;
                        break;
                    }
                    for (int i = 0; i < 3; ++i)
                        planes[planeCount][i] = tr.normal[i];
                    ++planeCount;

                    if (planeCount == 1 && (!s.onGround || s.slip.value != 0))
                    {
                        // In the air (or where it is slippery), off the first
                        // thing hit: just slide -- or, off a wall where
                        // friction is less, bounce back by as much less
                        // (sv_bounce 1).
                        fx clipped[3];
                        clipVelocity(original, planes[0], clipped,
                                     planes[0][2] > kFloorNormalZ ? 100 : 100 + s.slip.value);
                        for (int i = 0; i < 3; ++i)
                            s.velocity[i] = original[i] = clipped[i];
                    }
                    else
                    {
                        // Find a plane to slide along that does not push the
                        // move back into any of the others.
                        int i = 0;
                        for (; i < planeCount; ++i)
                        {
                            clipVelocity(original, planes[i], s.velocity);
                            int j = 0;
                            for (; j < planeCount; ++j)
                            {
                                if (j != i && dotNormal(s.velocity, planes[j]) < 0)
                                    break;
                            }
                            if (j == planeCount)
                                break;
                        }
                        if (i == planeCount)
                        {
                            // None will do: go along the crease between two
                            // planes, or stop in a corner of three.
                            if (planeCount != 2)
                            {
                                s.velocity[0] = s.velocity[1] = s.velocity[2] = 0;
                                break;
                            }
                            const std::int32_t *a = planes[0];
                            const std::int32_t *b = planes[1];
                            auto cross = [](std::int64_t x, std::int64_t y, std::int64_t z,
                                            std::int64_t w)
                            {
                                return static_cast<std::int32_t>((x * y - z * w) >> kNormalShift);
                            };
                            const std::int32_t dir[3] = {cross(a[1], b[2], a[2], b[1]),
                                                         cross(a[2], b[0], a[0], b[2]),
                                                         cross(a[0], b[1], a[1], b[0])};
                            const fx d = dotNormal(s.velocity, dir);
                            for (int k = 0; k < 3; ++k)
                            {
                                s.velocity[k] = static_cast<fx>(
                                    (static_cast<std::int64_t>(dir[k]) * d) >> kNormalShift);
                            }
                        }
                        // Turned right round: stop, rather than jitter in a
                        // sloping corner.
                        if (dotQ12(s.velocity, primal) <= 0)
                        {
                            s.velocity[0] = s.velocity[1] = s.velocity[2] = 0;
                            break;
                        }
                    }
                }
                if (allFraction == 0)
                    s.velocity[0] = s.velocity[1] = s.velocity[2] = 0;
            }

            /// The direction and speed the keys ask for.
            fx wish(const MoveCommand &cmd, fx *wishDir) const
            {
                fx scale = cmd.walk ? kWalkWishSpeed : kWishSpeed;
                if (s.ducked)
                    scale = fxMul(scale, kDuckSpeedScale);
                fx wishVel[3];
                for (int i = 0; i < 2; ++i)
                {
                    wishVel[i] = fxMul(cmd.forwardXY[i], scale * cmd.forward) +
                                 fxMul(cmd.rightXY[i], scale * cmd.side);
                }
                wishVel[2] = 0;
                fx speed = fxLength(wishVel);
                wishDir[0] = wishDir[1] = wishDir[2] = 0;
                if (speed == 0)
                    return 0;
                for (int i = 0; i < 2; ++i)
                {
                    wishDir[i] = static_cast<fx>(
                        (static_cast<std::int64_t>(wishVel[i]) << kFxShift) / speed);
                }
                return speed > topSpeed(cmd) ? topSpeed(cmd) : speed;
            }

            void walkMove(const MoveCommand &cmd)
            {
                fx wishDir[3];
                const fx wishSpeed = wish(cmd, wishDir);

                s.velocity[2] = 0;
                accelerate(wishDir, wishSpeed, wishSpeed, kAccelerate);
                s.velocity[2] = 0;
                carry(1);

                if (fxLengthBelow(s.velocity, kFxOne))
                {
                    s.velocity[0] = s.velocity[1] = s.velocity[2] = 0;
                    return;
                }

                // Straight ahead first: most steps of a walk are just that.
                fx dest[3] = {s.origin[0] + scaleTime(s.velocity[0], dt),
                              s.origin[1] + scaleTime(s.velocity[1], dt), s.origin[2]};
                Trace tr = trace(s.origin, dest);
                if (tr.fraction == kFractionOne)
                {
                    for (int i = 0; i < 3; ++i)
                        s.origin[i] = tr.endPos[i];
                    return;
                }

                // Blocked. Try it two ways -- sliding along the obstacle, and
                // stepping up onto it -- and keep whichever got further.
                fx original[3], originalVel[3];
                for (int i = 0; i < 3; ++i)
                {
                    original[i] = s.origin[i];
                    originalVel[i] = s.velocity[i];
                }
                flyMove();
                fx down[3], downVel[3];
                for (int i = 0; i < 3; ++i)
                {
                    down[i] = s.origin[i];
                    downVel[i] = s.velocity[i];
                    s.origin[i] = original[i];
                    s.velocity[i] = originalVel[i];
                }

                // Up a step's height, forward, and back down.
                fx up[3] = {s.origin[0], s.origin[1], s.origin[2] + kStepSize};
                tr = trace(s.origin, up);
                if (!tr.startSolid && !tr.allSolid)
                {
                    for (int i = 0; i < 3; ++i)
                        s.origin[i] = tr.endPos[i];
                }
                flyMove();
                fx downTo[3] = {s.origin[0], s.origin[1], s.origin[2] - kStepSize};
                tr = trace(s.origin, downTo);
                bool useDown = tr.normal[2] < kFloorNormalZ; // landed on a slope too steep to stand on
                if (!useDown)
                {
                    if (!tr.startSolid && !tr.allSolid)
                    {
                        for (int i = 0; i < 3; ++i)
                            s.origin[i] = tr.endPos[i];
                    }
                    auto dist2 = [&](const fx *p)
                    {
                        const std::int64_t dx = p[0] - original[0];
                        const std::int64_t dy = p[1] - original[1];
                        return dx * dx + dy * dy;
                    };
                    useDown = dist2(down) > dist2(s.origin);
                }
                if (useDown)
                {
                    for (int i = 0; i < 3; ++i)
                    {
                        s.origin[i] = down[i];
                        s.velocity[i] = downVel[i];
                    }
                }
                else
                {
                    s.velocity[2] = downVel[2];
                }
            }

            void airMove(const MoveCommand &cmd)
            {
                fx wishDir[3];
                const fx wishSpeed = wish(cmd, wishDir);
                // In the air the keys can only add up to 30 units/s in their
                // direction, however fast the player is going: that is what
                // makes air control weak and strafing matter.
                accelerate(wishDir, wishSpeed, wishSpeed > kAirSpeedCap ? kAirSpeedCap : wishSpeed,
                           kAirAccelerate);
                carry(1);
                flyMove();
            }

            void jump(const MoveCommand &cmd)
            {
                if (!cmd.jump)
                {
                    s.jumpHeld = false;
                    return;
                }
                if (!s.onGround || s.jumpHeld)
                {
                    s.jumpHeld = true; // holding jump does not hop on landing
                    return;
                }
                s.onGround = false;

                const fx speed = fxLength(s.velocity);
                if (speed > kBunnyCap)
                {
                    // 65% of the cap, as the game does it.
                    const std::int64_t scale =
                        (static_cast<std::int64_t>(kBunnyCap) * 65 / 100 << kFxShift) / speed;
                    for (int i = 0; i < 3; ++i)
                        s.velocity[i] = static_cast<fx>((s.velocity[i] * scale) >> kFxShift);
                }
                // With the module, running, and a crouch just pressed: far.
                if (cmd.duck && (s.ducked || s.ducking) && s.duckMs < kLongJumpDuckMs && s.arsenal != nullptr &&
                    (s.arsenal->have & kArsenalLongJump) && !fxLengthAtMost(s.velocity, kLongJumpLeast))
                {
                    s.velocity[0] = fxMul(cmd.viewForward[0], kLongJumpSpeed);
                    s.velocity[1] = fxMul(cmd.viewForward[1], kLongJumpSpeed);
                    s.velocity[2] = kLongJumpUp;
                    s.arsenal->longJumped = true;
                }
                else
                {
                    s.velocity[2] = kJumpSpeed;
                }
                halfGravity();
                s.jumpHeld = true;
            }

            /// The ladder the player is touching, as an index; -1 if none.
            /// (On two at once -- where one ends and the next goes on, as
            /// up a ladder that bends -- the one with a face to climb: the
            /// other's line to its middle may meet its top.)
            int findLadder() const
            {
                int first = -1;
                for (int i = 0; i < world.ladderCount; ++i)
                {
                    const LadderVolume &ladder = world.ladders[i];
                    if (!ladder.active)
                        continue;
                    // Where the player's box meets it, as the game's
                    // PM_Ladder has it -- no nearer. (One whose top is under
                    // the floor beside it, as c1a2b's *112 is, is not taken
                    // hold of by walking out over it, at a run or a walk, in
                    // the game either: tools/ref/diag's lad_shaft_*.)
                    bool touching = true;
                    for (int a = 0; a < 3 && touching; ++a)
                    {
                        const fx half = (a == 2 ? detail::kPlayerHalfHeight[s.ducked ? 1 : 0]
                                                : detail::kPlayerHalfWidth);
                        touching = s.origin[a] + half >= ladder.mins[a] && s.origin[a] - half <= ladder.maxs[a];
                    }
                    if (!touching || !onShape(i))
                        continue;
                    if (ladderShape(i) == nullptr)
                        return i;
                    std::int32_t normal[3], up[3];
                    ladderNormal(i, normal, up);
                    if (up[2] != 0)
                        return i;
                    if (first < 0)
                        first = i;
                }
                return first;
            }

            /// Ladder `i`'s model, if it is not a box (leaning, or turned);
            /// null for a box.
            const Model *ladderShape(int i) const
            {
                if (world.ladderModels == nullptr || world.models == nullptr || world.ladderModels[i] == 0)
                    return nullptr;
                return &world.models[world.ladderModels[i]];
            }

            /// For a ladder that is not a box: the player's origin inside its
            /// brush's hull for their size, as the game's PM_Ladder has it --
            /// its bounds alone are mostly air.
            bool onShape(int i) const
            {
                const Model *model = ladderShape(i);
                if (model == nullptr)
                    return true;
                const Hull &like = s.ducked ? world.crouched : world.standing;
                const Hull shape{like.nodes, like.planes, like.planeTypes,
                                 s.ducked ? model->clipCrouched : model->clipStanding};
                return hullPointContents(shape, shape.root, s.origin) == kContentsSolid;
            }

            /// Which way ladder `i` faces, as seen from the player (unit,
            /// Q30), and which way is up it (`up`, unit, Q30; none when the
            /// player is above or below it). One that is not a box: the face
            /// a line from the player to its middle meets first, its own
            /// (the game's PM_LadderMove), which may lean, and up it is
            /// along that face. A box: the side of it the player is on,
            /// and up is straight up.
            [[gnu::noinline]] void ladderNormal(int i, std::int32_t *normal, std::int32_t *up) const
            {
                const LadderVolume &ladder = world.ladders[i];
                up[0] = up[1] = 0;
                up[2] = kNormalOne;
                const Model *model = ladderShape(i);
                if (model != nullptr && world.nodes != nullptr && world.leaves != nullptr)
                {
                    const fx middle[3] = {(ladder.mins[0] + ladder.maxs[0]) / 2, (ladder.mins[1] + ladder.maxs[1]) / 2,
                                          (ladder.mins[2] + ladder.maxs[2]) / 2};
                    std::int32_t hit = kFractionOne;
                    int wall = -1;
                    if (!detail::lineThrough(world, model->headNode, 0, kFractionOne, s.origin, middle, hit, 0, -1, &wall) &&
                        wall >= 0)
                    {
                        const Plane &plane = world.standing.planes[wall >> 1];
                        for (int a = 0; a < 3; ++a)
                            normal[a] = (wall & 1) ? -plane.normal[a] : plane.normal[a];
                        // Up along it: n x (up x n), made unit -- (-nz nx, -nz
                        // ny, c) / c with c its horizontal length. (Once, on a
                        // ladder that is not a box: the divide is meant.)
                        const std::int64_t nx = normal[0], ny = normal[1], nz = normal[2];
                        const auto c = static_cast<std::int64_t>(isqrt64(static_cast<std::uint64_t>(nx * nx + ny * ny)));
                        if (c > (kNormalOne >> 6))
                        {
                            up[0] = static_cast<std::int32_t>(-(nz * nx) / c);
                            up[1] = static_cast<std::int32_t>(-(nz * ny) / c);
                            up[2] = static_cast<std::int32_t>(c);
                        }
                        else
                        {
                            up[2] = 0; // (its top or foot: no way up it from there)
                        }
                        return;
                    }
                }
                // A box: the face a line from the player to its middle enters
                // (the game's trace, PM_LadderMove's). Of the faces the player
                // is outside of, the one the line crosses last: on each axis,
                // how far outside (d) over how far to the middle (d and half
                // the box) -- compared crosswise, with no divide. Its top or
                // foot has no way up it (as a shaped one's).
                {
                    std::int64_t bestOut = 0, bestSpan = 1;
                    int face = -1, side = 0;
                    for (int a = 0; a < 3; ++a)
                    {
                        const fx out = s.origin[a] < ladder.mins[a]   ? ladder.mins[a] - s.origin[a]
                                       : s.origin[a] > ladder.maxs[a] ? s.origin[a] - ladder.maxs[a]
                                                                      : 0;
                        if (out == 0)
                            continue;
                        const std::int64_t span = static_cast<std::int64_t>(out) + ((ladder.maxs[a] - ladder.mins[a]) >> 1);
                        if (face < 0 || static_cast<std::int64_t>(out) * bestSpan > bestOut * span)
                        {
                            bestOut = out;
                            bestSpan = span;
                            face = a;
                            side = s.origin[a] < ladder.mins[a] ? -1 : 1;
                        }
                    }
                    if (face >= 0)
                    {
                        normal[0] = normal[1] = normal[2] = 0;
                        normal[face] = side * kNormalOne;
                        if (face == 2)
                            up[2] = 0;
                        return;
                    }
                }
                // (Inside it -- where the game's line starts in it, and finds
                // no face -- the side the player is nearest the outside of.)
                fx best = -0x7FFFFFFF;
                int axis = 0;
                int sign = 1;
                for (int a = 0; a < 2; ++a)
                {
                    const fx below = ladder.mins[a] - s.origin[a];
                    const fx above = s.origin[a] - ladder.maxs[a];
                    if (below > best)
                    {
                        best = below;
                        axis = a;
                        sign = -1;
                    }
                    if (above > best)
                    {
                        best = above;
                        axis = a;
                        sign = 1;
                    }
                }
                normal[0] = normal[1] = normal[2] = 0;
                normal[axis] = sign * kNormalOne;
            }

            /// On a ladder there is no gravity and no friction: the keys set
            /// the velocity outright. What would carry the player INTO the
            /// ladder carries them UP it instead. Returns false if the player
            /// jumped off, and so is no longer climbing.
            bool ladderMove(const MoveCommand &cmd, int index)
            {
                std::int32_t normal[3], up[3];
                ladderNormal(index, normal, up);
                // (Crouched, a third as fast; stepping off at the foot, below,
                // is not.)
                const fx climb = s.ducked ? fxMul(kClimbSpeed, kDuckSpeedScale) : kClimbSpeed;
                HL_DIAG(ladder, diag::Ladder{index, true, {normal[0], normal[1], normal[2]}, s.onGround,
                                             climb * cmd.forward, climb * cmd.side});
                if (cmd.jump)
                {
                    for (int a = 0; a < 3; ++a)
                    {
                        s.velocity[a] = static_cast<fx>(
                            (static_cast<std::int64_t>(normal[a]) * kLadderJumpSpeed) >>
                            kNormalShift);
                    }
                    s.jumpHeld = true;
                    return false;
                }
                s.jumpHeld = false;
                if (cmd.forward == 0 && cmd.side == 0)
                {
                    s.velocity[0] = s.velocity[1] = s.velocity[2] = 0;
                    return true;
                }
                fx wish[3];
                for (int a = 0; a < 3; ++a)
                {
                    wish[a] = fxMul(cmd.viewForward[a], climb * cmd.forward) +
                              fxMul(cmd.viewRight[a], climb * cmd.side);
                }
                // Split into the part along the ladder's normal and the rest;
                // what would carry the player into it carries them up it
                // (the game's: lateral - into * up).
                const fx into = dotNormal(wish, normal);
                for (int a = 0; a < 3; ++a)
                {
                    const fx along = static_cast<fx>(
                        (static_cast<std::int64_t>(normal[a]) * into) >> kNormalShift);
                    const fx climbs = static_cast<fx>(
                        (static_cast<std::int64_t>(up[a]) * into) >> kNormalShift);
                    s.velocity[a] = wish[a] - along - climbs;
                }
                // Standing on the floor and pushing away from the ladder: step
                // off it, rather than hang on by the fingertips.
                if (s.onGround && into > 0)
                {
                    for (int a = 0; a < 3; ++a)
                    {
                        s.velocity[a] += static_cast<fx>(
                            (static_cast<std::int64_t>(normal[a]) * kClimbSpeed) >> kNormalShift);
                    }
                }
                return true;
            }

            void finishDuck()
            {
                s.ducked = true;
                s.ducking = false;
                s.viewHeight = kDuckViewHeight;
                if (s.onGround)
                {
                    // The crouched hull's centre is lower: keep the feet where
                    // they are.
                    s.origin[2] -= kDuckDrop;
                    // If that is somehow inside something, come back up.
                    for (int i = 0; i < 36 && !hullPositionFree(hull(), s.origin); ++i)
                        s.origin[2] += kFxOne;
                    categorizePosition();
                }
            }

            void unDuck()
            {
                fx stand[3] = {s.origin[0], s.origin[1], s.origin[2]};
                if (s.onGround)
                    stand[2] += kDuckDrop;
                // Room to stand? If not, stay down: this is what keeps the
                // player crouched inside a vent, or under a grate.
                if (!positionFree(world, false, stand))
                    return;
                s.ducked = false;
                s.ducking = false;
                s.duckMs = 0;
                s.viewHeight = kViewHeight;
                for (int i = 0; i < 3; ++i)
                    s.origin[i] = stand[i];
                categorizePosition();
            }

            void duck(const MoveCommand &cmd, int ms)
            {
                const bool pressed = cmd.duck && !s.duckHeld;
                s.duckHeld = cmd.duck;

                if (!cmd.duck)
                {
                    if (s.ducked || s.ducking)
                        unDuck();
                    if (!s.ducked)
                        s.ducking = false;
                    return;
                }
                if (s.ducked)
                {
                    // (How long since it was pressed: a long jump's window.)
                    if (s.duckMs < kLongJumpDuckMs)
                        s.duckMs += ms;
                    return;
                }
                if (pressed || !s.ducking)
                {
                    s.ducking = true;
                    s.duckMs = 0;
                }
                s.duckMs += ms;
                if (s.duckMs >= kDuckTimeMs || !s.onGround)
                {
                    finishDuck(); // in the air the legs come up at once
                    return;
                }
                // On the way down the eyes follow a smooth-step curve from
                // standing height to crouched (measured from the same origin,
                // so 18 below the crouched view height).
                const fx t = (s.duckMs << kFxShift) / kDuckTimeMs;
                // (t is under one here, 4096: 16-bit, and t2 too.)
                const fx t2 = fxMulShort(t, t);
                const fx smooth = 3 * t2 - 2 * fxMulShort(t2, t);
                s.viewHeight =
                    kViewHeight + fxMul(kDuckViewHeight - kDuckDrop - kViewHeight, smooth);
            }

            /// The move starts inside solid: look for somewhere close that is
            /// not. False if there is nowhere.
            /// Just inside a brush entity -- by the last place of a number,
            /// in a corner of one that turns: edged back out, by the
            /// smallest step in any direction that does it. This matters
            /// more than it looks: a move that STARTS inside a brush does not
            /// collide with it at all, so a player a hair inside a tram's
            /// wall would walk through it, and one a hair inside its floor
            /// would fall. (Deeper than a unit is not this function's
            /// business: that is a door closing on someone.)
            void nudgeOutOfMovers()
            {
                if (positionFree(world, s.ducked, s.origin))
                    return;
                static constexpr std::int8_t kWays[10][3] = {
                    {0, 0, 1},  {1, 0, 0},  {-1, 0, 0}, {0, 1, 0},  {0, -1, 0},
                    {1, 1, 0},  {1, -1, 0}, {-1, 1, 0}, {-1, -1, 0}, {0, 0, -1}};
                for (fx reach = kFxOne / 64; reach <= kFxOne; reach *= 2)
                {
                    for (const auto &way : kWays)
                    {
                        const fx test[3] = {s.origin[0] + way[0] * reach, s.origin[1] + way[1] * reach,
                                            s.origin[2] + way[2] * reach};
                        if (positionFree(world, s.ducked, test))
                        {
                            for (int i = 0; i < 3; ++i)
                                s.origin[i] = test[i];
                            return;
                        }
                    }
                }
            }

            bool unstick()
            {
                static constexpr int kOffsets[][3] = {
                    {0, 0, 1},  {0, 0, -1}, {1, 0, 0},  {-1, 0, 0}, {0, 1, 0},  {0, -1, 0},
                    {0, 0, 2},  {2, 0, 0},  {-2, 0, 0}, {0, 2, 0},  {0, -2, 0}, {0, 0, 4},
                    {4, 0, 0},  {-4, 0, 0}, {0, 4, 0},  {0, -4, 0}, {0, 0, 8},  {0, 0, 16},
                    {8, 0, 0},  {-8, 0, 0}, {0, 8, 0},  {0, -8, 0}, {0, 0, 24}, {0, 0, 36}};
                // Somewhere clear of the brushes too, if there is such a place:
                // out of a wall and into the side of the tram one is riding
                // is out of one trouble into another. Failing that, clear of
                // the world.
                for (int pass = 0; pass < 2; ++pass)
                {
                    for (const auto &offset : kOffsets)
                    {
                        const fx test[3] = {s.origin[0] + fxFromInt(offset[0]),
                                            s.origin[1] + fxFromInt(offset[1]),
                                            s.origin[2] + fxFromInt(offset[2])};
                        if (pass == 0 ? positionFree(world, s.ducked, test)
                                      : hullPositionFree(hull(), test))
                        {
                            for (int i = 0; i < 3; ++i)
                                s.origin[i] = test[i];
                            return true;
                        }
                    }
                }
                return false;
            }

            /// Stuck fast, and for a while: somewhere clear is looked for
            /// much farther off -- every way, a body's width at a time, out
            /// to 128 units. Being put a few steps away is a small price
            /// for not being held in a wall for good (which nothing in the
            /// game gets anyone out of).
            bool unstickFar()
            {
                static constexpr int kReach[] = {16, 32, 48, 64, 96, 128};
                for (int reach : kReach)
                {
                    // (Up first: most of what one is stuck in is underfoot.)
                    for (int z = 1; z >= -1; --z)
                    {
                        for (int y = -1; y <= 1; ++y)
                        {
                            for (int x = -1; x <= 1; ++x)
                            {
                                if (x == 0 && y == 0 && z == 0)
                                    continue;
                                const fx test[3] = {s.origin[0] + fxFromInt(x * reach), s.origin[1] + fxFromInt(y * reach),
                                                    s.origin[2] + fxFromInt(z * reach)};
                                if (positionFree(world, s.ducked, test))
                                {
                                    for (int i = 0; i < 3; ++i)
                                        s.origin[i] = test[i];
                                    return true;
                                }
                            }
                        }
                    }
                }
                return false;
            }
        };
    } // namespace detail

    /// Advance the player by one time step. `dt` is Q16 seconds; the game runs
    /// it at a fixed 30 Hz (kPlayerTick).
    namespace detail
    {
        /// How fast sideways the move's angles roll their most (8 degrees:
        /// the game's sv_rollspeed, with sv_rollangle 2, four times over).
        inline constexpr fx kRollSpeed = fxFromInt(200);

        /// The game's roll of the move's angles (PM_CheckParamters:
        /// PM_CalcRoll, four times over): up to 8 degrees as the player goes
        /// sideways, by how fast at the move's start, which tilts the view's
        /// right. A walk flattens it away; a climb and a swim use the view's
        /// own axes, and a key sideways tilts with it -- on a ladder, a
        /// sideways climb sinks.
        inline void rollRight(const fx *velocity, MoveCommand &cmd)
        {
            const fx side = fxMul(velocity[0], cmd.rightXY[0]) + fxMul(velocity[1], cmd.rightXY[1]);
            // A 25th of a degree a unit a second: 65536 / (25 x 360) turns
            // a unit, 7457 / 2^22 of one in Q12.
            const fx limited = side > kRollSpeed ? kRollSpeed : side < -kRollSpeed ? -kRollSpeed : side;
            const auto turns = static_cast<std::int32_t>((static_cast<std::int64_t>(limited) * 7457) >> 22);
            if (turns == 0)
                return;
            fx sine, cosine;
            fxSinCos(static_cast<std::uint16_t>(turns), sine, cosine);
            // Right turned about forward: cos x right - sin x up, up being
            // right x forward (the view's up, unrolled).
            const fx *r = cmd.viewRight, *f = cmd.viewForward;
            const fx up[3] = {fxMul(r[1], f[2]) - fxMul(r[2], f[1]), fxMul(r[2], f[0]) - fxMul(r[0], f[2]),
                              fxMul(r[0], f[1]) - fxMul(r[1], f[0])};
            fx rolled[3];
            for (int a = 0; a < 3; ++a)
                rolled[a] = fxMul(cosine, r[a]) - fxMul(sine, up[a]);
            for (int a = 0; a < 3; ++a)
                cmd.viewRight[a] = rolled[a];
        }
    } // namespace detail

    inline void playerMove(PlayerState &state, const MoveCommand &asked, const MoveWorld &world,
                           std::int32_t dt)
    {
        // (The keys' axes as the game's move has them: rolled.)
        MoveCommand cmd = asked;
        detail::rollRight(state.velocity, cmd);
        detail::Mover m{state, world, dt};
        // (A landing is known by the end of the move: in the air before,
        // on the ground after, and how fast it was coming down.)
        struct Landing
        {
            PlayerState &state;
            const bool inAir;
            const fx falling;
            ~Landing()
            {
                state.landed = inAir && state.onGround && state.waterLevel == 0 && !state.onLadder && falling < 0
                                   ? -falling
                                   : 0;
            }
        } landing{state, !state.onGround, state.velocity[2]};
        state.facingXY[0] = cmd.forwardXY[0];
        state.facingXY[1] = cmd.forwardXY[1];
        const int ms = static_cast<int>((static_cast<std::int64_t>(dt) * 1000) >> kTimeShift);
#if HLDS_WITH(OPFOR)
        // On a rope: it has put them where they hang, and moves by the keys
        // kept for it (the game's PreThink: no move of their own, nor speed).
        if (state.rope.value.hanging)
        {
            RopeKeys &keys = state.rope.value;
            keys.hanging = false;
            keys.forward = static_cast<std::int8_t>(asked.forward);
            keys.jump = keys.jump || (asked.jump && !state.jumpHeld);
            state.jumpHeld = asked.jump;
            for (int a = 0; a < 3; ++a)
            {
                keys.viewForward[a] = asked.viewForward[a];
                keys.viewRight[a] = asked.viewRight[a];
                state.velocity[a] = 0;
            }
            state.onGround = false;
            state.groundMover = -1;
            state.onLadder = false;
            state.stuckMs = 0;
            return;
        }
#endif

        state.stuck = false;
        state.touchedMover = -1;
        if (!hullPositionFree(m.hull(), state.origin) && !m.unstick())
        {
            state.stuckMs += ms;
            if (state.stuckMs < 500 || !state.freeSincePlaced.value || !m.unstickFar())
            {
                state.stuck = true;
                state.velocity[0] = state.velocity[1] = state.velocity[2] = 0;
                return;
            }
        }
        state.stuckMs = 0;
        state.freeSincePlaced.value = 1;

        m.nudgeOutOfMovers();
        m.categorizePosition();
        // The ladder looked for before a duck changes the player's size, as
        // the game's PM_PlayerMove does; climbed after it.
        const int ladder = m.findLadder();
        m.duck(cmd, ms);

        state.onLadder = ladder >= 0 && m.ladderMove(cmd, ladder);
#if HLDS_WITH(OPFOR)
        const bool grappled = state.grappled.value != 0 && !state.onLadder;
        state.grappled.value = 0;
        if (state.onLadder || grappled)
#else
        if (state.onLadder)
#endif
        {
            // The game's fly move (PM_PlayerMove's MOVETYPE_FLY): the water
            // seen, what carries the player taken along for the move and
            // left out after it; and the ground as it was found before the
            // move, not looked for again after it.
            m.checkWater();
            m.checkVelocity();
            m.carry(1, true);
            m.flyMove();
            m.carry(-1, true);
            return;
        }

        m.checkWater();
        m.waterHurts(ms);

        // On the way out of the water onto a ledge: carried up and forwards,
        // deaf to the keys, until landed, clear of the water or out of time.
        // No gravity until then, as in the game: the rise lasts until the
        // feet are out of the water, however high the ledge.
        if (state.waterJumpMs > 0)
        {
            state.waterJumpMs -= ms;
            if (state.waterJumpMs <= 0 || state.waterLevel == 0 || state.onGround)
            {
                state.waterJumpMs = 0;
            }
            else
            {
                state.velocity[0] = state.waterJumpDir[0];
                state.velocity[1] = state.waterJumpDir[1];
                m.flyMove();
                m.categorizePosition();
                return;
            }
        }

        if (state.waterLevel >= 2)
        {
            if (state.waterLevel == 2)
                m.checkWaterJump(cmd);
            // Jump is "swim up": faster in water than in what burns.
            if (cmd.jump && state.waterJumpMs == 0)
                state.velocity[2] = state.waterType == kContentsWater
                                        ? fxFromInt(100)
                                        : (state.waterType == kContentsSlime ? fxFromInt(80)
                                                                             : fxFromInt(50));
            state.onGround = false;
            state.groundMover = -1;
            m.waterMove(cmd);
            m.carry(-1, true);
            m.categorizePosition();
            return;
        }

        m.halfGravity();
        m.pushUp();
        m.jump(cmd);
        if (state.onGround)
        {
            state.velocity[2] = 0;
            m.friction();
        }
        m.checkVelocity();

        if (state.onGround)
            m.walkMove(cmd);
        else
            m.airMove(cmd);

        m.categorizePosition();
        m.carry(-1);
        m.checkVelocity();
        m.halfGravity();
        if (state.onGround)
            state.velocity[2] = 0;
    }

    /// What the start of every move does about a player found a hair inside a
    /// brush entity: on its own, for whoever has to judge where the player is
    /// between moves (the tests).
    inline void playerSettle(PlayerState &state, const MoveWorld &world)
    {
        detail::Mover m{state, world, 0};
        m.nudgeOutOfMovers();
    }

    /// One thirtieth of a second, Q16.
    inline constexpr std::int32_t kPlayerTick = 2185;
    /// What the player's going sounds like, by the game's own rules
    /// (PM_UpdateStepSound, and checked against it): a step when the time since
    /// the last is up, for as long as they are moving at all. Under a run it
    /// is quieter and further apart -- so a walk is quiet, not silent -- and
    /// crouched, quieter and further apart again. A rung on a ladder, a wade
    /// through water to the waist or deeper, a slosh where it is only round
    /// the feet, and otherwise a footstep.
    enum class StepKind
    {
        Floor,
        Ladder,
        Slosh,
        Wade
    };
    struct StepsHeard
    {
        int count = 0; ///< 0 or 1
        StepKind kind = StepKind::Floor;
        bool ran = false;     ///< at a run's speed
        bool ducked = false;  ///< crouched
    };
    /// How loud a step is, 0..127. `floor`: how much louder than the plain
    /// one the floor it falls on makes it, in hundredths of full volume at
    /// the walk and at the run (dirt 5, a vent's 20).
    inline int stepVolume(const StepsHeard &heard, int floor = 0)
    {
        int percent = heard.ran ? 50 : 20;
        if (heard.kind == StepKind::Ladder)
            percent = 35;
        else if (heard.kind == StepKind::Wade)
            percent = 65;
        else
            percent += floor;
        if (heard.ducked)
            percent = percent * 35 / 100;
        return percent * 127 / 100;
    }
    /// The step that falls in the `ms` just gone, if one does. stepLeft: the
    /// ms until the next.
    inline StepsHeard playerSteps(PlayerState &s, int ms)
    {
        StepsHeard heard;
        // (A save from before this counted units in it, and far more.)
        if (s.stepLeft > 600)
            s.stepLeft = 600;
        // (The time a step came late by, at 30 frames a second, taken off
        // the wait for the next: the steps as evenly apart as the game's.)
        int late = 0;
        if (s.stepLeft > 0)
        {
            s.stepLeft -= ms;
            if (s.stepLeft > 0)
                return heard;
            late = -s.stepLeft;
            s.stepLeft = 0;
        }
        const fx speed = fxLength(s.velocity);
        const bool wading = s.waterLevel >= 2;
        // (Swum as well as walked: it is the only sound a swimmer makes here.)
        if (speed == 0 || (wading && speed < fxFromInt(60)) || (!wading && !s.onLadder && !s.onGround))
            return heard;
        heard.ducked = s.ducked && !s.onLadder && !wading;
        heard.ran = speed >= fxFromInt(heard.ducked || s.onLadder ? 80 : 210);
        int wait = heard.ran ? 300 : 400;
        if (s.onLadder)
        {
            heard.kind = StepKind::Ladder;
            wait = 350;
        }
        else if (wading)
        {
            heard.kind = StepKind::Wade;
            wait = 600;
        }
        else if (s.waterLevel == 1)
        {
            heard.kind = StepKind::Slosh;
        }
        if (s.ducked || s.onLadder)
            wait += 100;
        s.stepLeft = late < wait ? wait - late : 1;
        heard.count = 1;
        return heard;
    }
} // namespace hldata
