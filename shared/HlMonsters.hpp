#pragma once

// What fights, what it is fought with, and what is picked up on the way.
//
// MONSTERS are actors (HlActors.hpp) with the game's mind: its schedules,
// tasks and conditions (HlAi.hpp, HlAiCore.hpp), and each kind's own on top
// (HlAiMonsters.hpp, HlGrunt.hpp, HlAliens.hpp, HlMilitary.hpp; the people
// in HlAiPeople.hpp). They walk by the game's own rule (HlWalk.hpp): a step
// forward is allowed if, lifted a stair's height, nothing is in the way, and
// there is floor under where it ends; straight there when that can be
// walked, otherwise from path node to path node by a route found when it is
// needed. This file has what they share: what each kind is in numbers, the
// makers, chargers, turrets, mines and tanks, and the frame that runs them.
//
// A scripted sequence that has taken a monster has it: it does not think
// until the script lets it go.
//
// WEAPONS are the crowbar, the pistol and the shotgun, with the game's
// numbers at its middle difficulty. A shot is a line: through the world's
// own tree (not the clip hulls, which are the world grown by the player's
// size), against the doors and boxes, and against the box each monster
// stands in.
//
// ITEMS are actors that do nothing but lie there until walked over.
//
// std-only and inline: the host tests run it.

#include "HlGameBuild.hpp"
#include "HlFullGuest.hpp"
#include <cstdlib>
#include <cstring>

#include "HlLogic.hpp"
#include "HlMaterial.hpp"
#include "HlAi.hpp"
#include "HlLamp.hpp"
#include "HlSharedRandom.hpp"
#if HLDS_WITH(DECAY)
#include "HlCoop.hpp"
#endif

namespace hldata
{
    inline void aiTick(LogicWorld &w, PlayerState &player, int index, int ms);
    HL_COLD void aiRide(LogicWorld &w, PlayerState &player, int index);
    inline void aiWorldTick(LogicWorld &w, PlayerState &player, int ms);
} // namespace hldata

namespace hldata
{
    // What happened to the player's things (ActorWorld::got).
    inline constexpr std::uint32_t kGotItem = 1;   ///< something was picked up
    inline constexpr int kAirtankRechargeMs = 30000; ///< before an air tank gives again
    inline constexpr std::uint32_t kGotWeapon = 2; ///< ... and it was a weapon not had before
    inline constexpr std::uint32_t kGotHurt = 4;   ///< a monster hurt the player
    /// ... and which of the things the display has a picture of it was
    /// (kHudItem*, from this bit up): for the display alone, which clears
    /// them.
    inline constexpr int kGotPictureShift = 3;
    inline constexpr std::uint32_t kGotPictures = ((1u << kHudItems) - 1) << kGotPictureShift;
    inline std::uint32_t gotPicture(std::uint8_t item)
    {
        switch (static_cast<ItemKind>(item))
        {
        // (Blue Shift's display has no battery: its place is the vest's.)
        case ItemKind::Battery: return activeGame == kGameBlueShift ? 0 : 1u << (kGotPictureShift + kHudItemBattery);
        case ItemKind::HealthKit: return 1u << (kGotPictureShift + kHudItemHealthKit);
        case ItemKind::LongJump: return 1u << (kGotPictureShift + kHudItemLongJump);
#if HLDS_WITH(SHIFT)
        case ItemKind::ArmorVest: return 1u << (kGotPictureShift + kHudItemBattery);
        case ItemKind::Helmet: return 1u << (kGotPictureShift + kHudItemHelmet);
#endif
        default: return 0;
        }
    }

    // What a weapon did this tick (weaponsTick's result).
    inline constexpr std::uint32_t kWeaponFired = 1;  ///< a shot, or a swing that missed
    inline constexpr std::uint32_t kWeaponHit = 2;    ///< ... that landed on something
    inline constexpr std::uint32_t kWeaponReload = 4; ///< began to reload
    inline constexpr std::uint32_t kWeaponDrawn = 8;  ///< another weapon is in hand

    inline constexpr std::uint8_t kHaveSuit = 1; ///< in Inventory::have

    inline bool isMonster(std::uint8_t kind)
    {
        return kind == static_cast<std::uint8_t>(ActorKind::Headcrab) ||
               kind == static_cast<std::uint8_t>(ActorKind::Zombie) ||
               kind == static_cast<std::uint8_t>(ActorKind::Barnacle) ||
               kind == static_cast<std::uint8_t>(ActorKind::Slave) ||
               kind == static_cast<std::uint8_t>(ActorKind::Bullsquid) ||
               kind == static_cast<std::uint8_t>(ActorKind::Houndeye) ||
               kind == static_cast<std::uint8_t>(ActorKind::Cockroach) ||
               kind == static_cast<std::uint8_t>(ActorKind::Leech) ||
               kind == static_cast<std::uint8_t>(ActorKind::AlienGrunt) ||
               kind == static_cast<std::uint8_t>(ActorKind::Controller) ||
               kind == static_cast<std::uint8_t>(ActorKind::Snark) ||
               kind == static_cast<std::uint8_t>(ActorKind::Gargantua) ||
               kind == static_cast<std::uint8_t>(ActorKind::BabyCrab) ||
               kind == static_cast<std::uint8_t>(ActorKind::Ichthyosaur) ||
               kind == static_cast<std::uint8_t>(ActorKind::Tentacle) ||
               kind == static_cast<std::uint8_t>(ActorKind::BigMomma) ||
               kind == static_cast<std::uint8_t>(ActorKind::Nihilanth) ||
               kind == static_cast<std::uint8_t>(ActorKind::Boid) ||
               kind == static_cast<std::uint8_t>(ActorKind::Rat) ||
#if HLDS_WITH(HUNGER)
               kind == static_cast<std::uint8_t>(ActorKind::ZombieBull) ||
#endif
               isOpForIn(kind, kOpForAliens | kOpForBeasts);
    }

    inline bool isGrunt(std::uint8_t kind)
    {
        return kind == static_cast<std::uint8_t>(ActorKind::Grunt) || isOpForIn(kind, kOpForSoldiers | kOpForMilitary);
    }
    /// The people of the place, who can be hurt (the man in the suit
    /// cannot).
    inline bool isPerson(std::uint8_t kind)
    {
        return kind == static_cast<std::uint8_t>(ActorKind::Scientist) ||
               kind == static_cast<std::uint8_t>(ActorKind::Guard) ||
               kind == static_cast<std::uint8_t>(ActorKind::Sitter) || isOpForIn(kind, kOpForPeople);
    }
    /// The military's machines (HlMilitary.hpp): they fight, and do not
    /// bleed.
    inline bool isMachine(std::uint8_t kind)
    {
        return kind == static_cast<std::uint8_t>(ActorKind::Osprey) ||
#if HLDS_WITH(DECAY)
               kind == static_cast<std::uint8_t>(ActorKind::FocusEmitter) ||
#endif
               kind == static_cast<std::uint8_t>(ActorKind::Apache);
    }
    /// The military's assassins: they fight, and bleed red.
    inline bool isAssassin(std::uint8_t kind)
    {
        return kind == static_cast<std::uint8_t>(ActorKind::Assassin);
    }
    /// What comes out of something that is hit, as the game has it: red
    /// from people (and from the barnacle, which is made of what it has
    /// eaten), yellow from the aliens, nothing from a machine.
    inline constexpr int kBloodNone = 0;
    inline constexpr int kBloodRed = 1;
    inline constexpr int kBloodYellow = 2;
    inline int bloodOf(std::uint8_t kind)
    {
#if HLDS_WITH(HUNGER)
        // (In They Hunger the headcrab, zombie, bullsquid, houndeye and
        // alien grunt bleed red, and the alien slave not at all, whatever
        // the map says. Its flag 32, red blood, is for monsters none of its
        // maps has.)
        if (activeGame == kGameHunger)
        {
            switch (static_cast<ActorKind>(kind))
            {
            case ActorKind::Headcrab:
            case ActorKind::BabyCrab:
            case ActorKind::Zombie:
            case ActorKind::Bullsquid:
            case ActorKind::ZombieBull:
            case ActorKind::Houndeye:
            case ActorKind::AlienGrunt: return kBloodRed;
            case ActorKind::Slave:      return kBloodNone;
            default:                    break;
            }
        }
#endif
#if HLDS_WITH(DECAY)
        if (slavePlayers && kind == static_cast<std::uint8_t>(ActorKind::Player))
            return kBloodYellow;
#endif
        if (isGrunt(kind) || isPerson(kind) || isAssassin(kind) || kind == static_cast<std::uint8_t>(ActorKind::Barnacle) ||
            kind == static_cast<std::uint8_t>(ActorKind::Player))
            return kBloodRed;
        // (Opposing Force's pit worm bleeds only from its eye: its own.)
        return isMonster(kind) && !isOpForIn(kind, kOpForBeasts) ? kBloodYellow : kBloodNone;
    }
    /// Whether a blow or a round meets flesh (or a machine): what bleeds,
    /// and They Hunger's alien slave, which does not.
    inline bool isFlesh(std::uint8_t kind)
    {
#if HLDS_WITH(HUNGER)
        if (activeGame == kGameHunger && kind == static_cast<std::uint8_t>(ActorKind::Slave))
            return true;
#endif
        return bloodOf(kind) != kBloodNone;
    }
#if HLDS_WITH(HUNGER)
    /// Whether one of They Hunger's skeletons (the game's CLASS_SKELETON:
    /// its alien slave), which sounds as bones as a blow or a monster's round
    /// meets it.
    inline bool hungerSkeleton(std::uint8_t kind)
    {
        return activeGame == kGameHunger && kind == static_cast<std::uint8_t>(ActorKind::Slave);
    }
#endif
    /// How much a person takes before they are dead (the game's, at its
    /// middle difficulty).
    inline int personHealth(std::uint8_t kind)
    {
        return kind == static_cast<std::uint8_t>(ActorKind::Guard) || isOpForIn(kind, kOpForPeople)
                   ? 35
                   : 20;
    }
    /// ... of the doctors, who have more than a scientist (`item`: kPerson*):
    /// Blue Shift's Rosenberg twice as much; in Decay a guard's, and
    /// Rosenberg ten more.
    inline int doctorHealth(std::uint32_t item)
    {
#if HLDS_WITH(DECAY)
        if (activeGame == kGameDecay)
            return personHealth(static_cast<std::uint8_t>(ActorKind::Guard)) + ((item & kPersonRosenberg) ? 10 : 0);
#endif
        (void)item;
        return personHealth(static_cast<std::uint8_t>(ActorKind::Scientist)) * 2;
    }
    /// ... and what one of them, of `kind`, at `index` in `a` (an
    /// ActorWorld) starts with: that, or in They Hunger the map's "health"
    /// (actorOwnHealth). (Always inlined: elsewhere it is personHealth, as
    /// it was.)
    template <typename World>
    [[gnu::always_inline]] inline int personStartHealth(const World &a, int index, std::uint8_t kind)
    {
#if HLDS_WITH(HUNGER)
        if (index < a.recordCount && a.records != nullptr)
        {
            const int own = actorOwnHealth(a.records[index]);
            if (own > 0)
                return own;
        }
#else
        (void)a;
        (void)index;
#endif
#if HLDS_WITH(SHIFT) || HLDS_WITH(DECAY)
        if (kind == static_cast<std::uint8_t>(ActorKind::Scientist) && index < a.recordCount && a.records != nullptr &&
            (a.records[index].item & (kPersonRosenberg | kPersonKeller)) != 0)
            return doctorHealth(a.records[index].item);
#endif
        return personHealth(kind);
    }
    /// How much health a monster of `kind` is made with, at the game's
    /// difficulty (its Spawn's gSkillData.*Health); `fallback` for a kind
    /// whose health is the same at every level.
    inline int skillHealth(const SkillData &s, std::uint8_t kind, int fallback)
    {
        switch (static_cast<ActorKind>(kind))
        {
        case ActorKind::Headcrab:    return s.headcrabHealth;
        case ActorKind::BabyCrab:    return s.headcrabHealth / 4; // (CBabyCrab::Spawn: a quarter of one)
        case ActorKind::Zombie:      return s.zombieHealth;
        case ActorKind::Slave:       return s.islaveHealth;
        case ActorKind::Bullsquid:   return s.bullsquidHealth;
        case ActorKind::Houndeye:    return s.houndeyeHealth;
        case ActorKind::Grunt:       return s.hgruntHealth;
        case ActorKind::AlienGrunt:  return s.agruntHealth;
        case ActorKind::Controller:  return s.controllerHealth;
        case ActorKind::Gargantua:   return s.gargantuaHealth;
        case ActorKind::Assassin:    return s.hassassinHealth;
        case ActorKind::Ichthyosaur: return s.ichthyosaurHealth;
        case ActorKind::Apache:      return s.apacheHealth;
        case ActorKind::Nihilanth:   return s.nihilanthHealth;
        case ActorKind::Leech:       return s.leechHealth;
        case ActorKind::Snark:       return s.snarkHealth;
        case ActorKind::Scientist:   return s.scientistHealth;
        case ActorKind::Guard:       return s.barneyHealth;
#if HLDS_WITH(OPFOR)
        // (Otis's sk_otis_health is 35 at every level: a guard's.)
        case ActorKind::Otis:        return s.barneyHealth;
        case ActorKind::DrillSergeant: return s.barneyHealth; // (barney_health)
        case ActorKind::Recruit:       return s.barneyHealth;
#endif
#if HLDS_WITH(HUNGER)
        case ActorKind::ZombieBull:  return s.bullsquidHealth * 5; // (They Hunger's: five bullsquids')
#endif
        case ActorKind::BigMomma:    return 150 * s.bigmommaHealthFactorTenths / 10;
        case ActorKind::Miniturret:  return s.miniturretHealth;
        case ActorKind::Sentry:      return s.sentryHealth;
        case ActorKind::Turret:      return s.turretHealth;
        default:                     return fallback;
        }
    }
    inline bool isMine(std::uint8_t kind)
    {
        return kind == static_cast<std::uint8_t>(ActorKind::Tripmine);
    }

    /// What each kind of monster is, in numbers. The game's, at "normal".
    struct MonsterKind
    {
        int health;
        bool small;  ///< moves as the crouched hull (32 x 32 x 36), not the standing one
        fx half;     ///< half its width, for what hits it
        fx height;
        fx speed;    ///< units a second, if its clip does not say
        const char *idle;
        const char *move;
        const char *flinch;
        const char *die;
    };

    inline const MonsterKind &monsterKind(std::uint8_t kind)
    {
        static const MonsterKind kHeadcrab = {10, true, fxFromInt(12), fxFromInt(24), fxFromInt(140),
                                              "idle1", "run", "flinch", "dieback"};
        static const MonsterKind kZombie = {50, false, fxFromInt(16), fxFromInt(72), fxFromInt(45),
                                            "idle1", "walk", "flinchsmall", "diesimple"};
        static const MonsterKind kBarnacle = {25, true, fxFromInt(16), fxFromInt(32), 0,
                                              "idle1", "idle1", "flinch_sm", "death"};
        static const MonsterKind kSlave = {30, false, fxFromInt(16), fxFromInt(64), fxFromInt(90),
                                           "idle1", "walk1", "flinch2", "diesimple"};
        // (It goes only where something 64 units across has room:
        // monsterHull.)
        static const MonsterKind kBullsquid = {40, false, fxFromInt(20), fxFromInt(48), fxFromInt(110),
                                               "idle", "run", "flinchs", "die1"};
        static const MonsterKind kHoundeye = {20, true, fxFromInt(16), fxFromInt(36), fxFromInt(160),
                                              "idle1", "run", "flinch_small", "die"};
        // (A soldier: HlGrunt.hpp has the rest of him.)
        static const MonsterKind kGrunt = {50, false, fxFromInt(16), fxFromInt(72), fxFromInt(170),
                                           "idle1", "run", "smflinch", "diesimple"};
        // (The people, and whatever stands as one: the human hull.)
        static const MonsterKind kPerson = {20, false, fxFromInt(16), fxFromInt(72), fxFromInt(150),
                                            "idle1", "run", "flinch", "diesimple"};
        // Round 3 (HlAliens.hpp). (The roach, the leech and the snark are a
        // few units across in the game -- too small to be shot at all on a
        // console's screen: a little more here.)
        // (Both of the roach's clips are called "run" in its model: it plays
        // them by what they are for, idle and walk.)
        static const MonsterKind kCockroach = {1, true, fxFromInt(4), fxFromInt(4), fxFromInt(60),
                                               "run", "run", "run", "run"};
        // (The rat is no size at all in the game: a little, as the roach.)
        static const MonsterKind kRat = {8, true, fxFromInt(6), fxFromInt(8), fxFromInt(40),
                                         "idle7", "walk2", "idle7", "die1"};
        static const MonsterKind kLeech = {2, true, fxFromInt(6), fxFromInt(6), fxFromInt(100),
                                           "swim", "swim", "swim", "death"};
        static const MonsterKind kAlienGrunt = {90, false, fxFromInt(32), fxFromInt(64), fxFromInt(150),
                                                "idle1", "run", "smallflinch", "diesimple"};
        static const MonsterKind kController = {60, false, fxFromInt(32), fxFromInt(64), fxFromInt(150),
                                                "float", "run", "flinch1", "die1"};
        static const MonsterKind kSnark = {2, true, fxFromInt(6), fxFromInt(8), fxFromInt(300),
                                           "run", "run", "run", "run"};
        // Round 4. (The osprey's box is the game's height, -100 to 32 about
        // where it is (targetBox), and less wide than its 800: that is its
        // rotors' reach, which shots go through.)
        static const MonsterKind kOsprey = {400, false, fxFromInt(200), fxFromInt(132), 0,
                                            "rotor", "rotor", "rotor", "rotor"};
        // (The gargantua walks as something 64 across, as the game's does
        // (monsterHull); what is shot at is more of it, though not the
        // game's whole 214 -- its swipe comes from the middle of this.)
        static const MonsterKind kGargantua = {800, false, fxFromInt(48), fxFromInt(128), fxFromInt(100),
                                               "idle1", "walk", "Flinchlight", "die"};
        static const MonsterKind kBabyCrab = {2, true, fxFromInt(12), fxFromInt(24), fxFromInt(140),
                                              "idle1", "run", "flinch", "dieback"};
        static const MonsterKind kAssassin = {50, false, fxFromInt(16), fxFromInt(72), fxFromInt(200),
                                              "idle1", "run", "idle1", "die_simple"};
        // (Its box is about its middle: targetBox.)
        static const MonsterKind kIchthyosaur = {200, false, fxFromInt(32), fxFromInt(64), fxFromInt(150),
                                                 "swim", "swim", "smflinch", "die1"};
        // (A tentacle is shot at up its stalk, as high as it reaches; its
        // root is the game's box, 64 across.)
        static const MonsterKind kTentacle = {75, false, fxFromInt(32), fxFromInt(640), 0,
                                              "pit_idle", "pit_idle", "pit_idle", "pit_idle"};
        // (The apache's box is the game's, 64 across and below where it is:
        // targetBox.)
        static const MonsterKind kApache = {250, false, fxFromInt(32), fxFromInt(64), 0, "idle", "idle", "idle", "idle"};
#if HLDS_WITH(DECAY)
        static const MonsterKind kEmitter = {600, false, fxFromInt(30), fxFromInt(700), 0,
                                             "idle_open", "idle_open", "idle_open", "death"};
#endif
        // (Big momma is shot at as the game's box, 190 across and high; she
        // walks as something 64 across: monsterHull.)
        static const MonsterKind kBigMomma = {225, false, fxFromInt(95), fxFromInt(190), fxFromInt(80),
                                              "idle1", "walk", "flinch", "death"};
        // (The nihilanth's box is the game's: 240 about, from 720 below
        // where it is to 420 above -- targetBox.)
        static const MonsterKind kNihilanth = {800, false, fxFromInt(240), fxFromInt(1140), 0, "float", "float",
                                               "flinch1", "die1"};
        // (A boid is a few units across in the game: a little more here,
        // as the roach is.)
        static const MonsterKind kBoid = {10, true, fxFromInt(8), fxFromInt(8), fxFromInt(125), "idle", "idle", "idle", "idle"};
#if HLDS_WITH(OPFOR)
        // Opposing Force's shock trooper: a grunt's clips, a box 48 across.
        static const MonsterKind kTrooper = {50, false, fxFromInt(24), fxFromInt(72), fxFromInt(170),
                                             "idle1", "run", "smflinch", "diesimple"};
        // (His roach is a headcrab's, below: the game's is 4 high, too flat
        // to be shot on a console's screen.)
        // Its pit drone: 32 across and 48 high, a bullsquid's clips.
        static const MonsterKind kDrone = {40, false, fxFromInt(16), fxFromInt(48), fxFromInt(110),
                                           "idle", "run", "flinchs", "die2"};
        // Its gonome: a zombie's box, its own clips.
        static const MonsterKind kGonome = {85, false, fxFromInt(16), fxFromInt(72), fxFromInt(45),
                                            "idle1", "walk", "small_flinch", "diesimple"};
        // Its voltigore: as high as the game's box, 90; shot at across 80
        // of its 160 (its body, not the reach of its arms and legs). It
        // walks as something 64 across (monsterHull).
        static const MonsterKind kVoltigore = {320, false, fxFromInt(40), fxFromInt(90), fxFromInt(150),
                                               "idle1", "walk", "flinch", "diesimple"};
        // Its pit worm: shot at as the game's box, 400 about and 850 high
        // (its hit boxes then say where); never walks.
        static const MonsterKind kPitWorm = {100, false, fxFromInt(400), fxFromInt(850), 0,
                                             "idle", "idle", "flinch1", "death"};
        // Its gene worm: shot at as its own box (targetBox), its hit boxes
        // then saying where; never walks.
        static const MonsterKind kGeneWorm = {100, false, fxFromInt(440), fxFromInt(690), 0,
                                              "idle", "idle", "eyepain1", "death"};
        // A voltigore's young: the game's box, 32 across and 32 high; it
        // walks as the crouched hull.
        static const MonsterKind kBabyVoltigore = {60, true, fxFromInt(16), fxFromInt(32), fxFromInt(150),
                                                   "idle1", "walk", "flinch", "diesimple"};
#endif
        switch (static_cast<ActorKind>(kind))
        {
#if HLDS_WITH(OPFOR)
        case ActorKind::ShockTrooper: return kTrooper;
        case ActorKind::PitDrone:   return kDrone;
        case ActorKind::Gonome:     return kGonome;
        case ActorKind::Voltigore:  return kVoltigore;
        case ActorKind::PitWorm:    return kPitWorm;
        case ActorKind::GeneWorm:   return kGeneWorm;
        case ActorKind::BabyVoltigore: return kBabyVoltigore;
#endif
        case ActorKind::Cockroach:  return kCockroach;
        case ActorKind::Leech:      return kLeech;
        case ActorKind::AlienGrunt: return kAlienGrunt;
        case ActorKind::Controller: return kController;
        case ActorKind::Snark:      return kSnark;
        case ActorKind::Osprey:     return kOsprey;
        case ActorKind::Gargantua:  return kGargantua;
        case ActorKind::BabyCrab:   return kBabyCrab;
        case ActorKind::Assassin:   return kAssassin;
        case ActorKind::Ichthyosaur: return kIchthyosaur;
        case ActorKind::Tentacle:   return kTentacle;
        case ActorKind::Apache:     return kApache;
#if HLDS_WITH(DECAY)
        case ActorKind::FocusEmitter: return kEmitter;
#endif
        case ActorKind::BigMomma:   return kBigMomma;
        case ActorKind::Nihilanth:  return kNihilanth;
        case ActorKind::Boid:       return kBoid;
        case ActorKind::Rat:        return kRat;
        default:                    break;
        }
        // (Opposing Force's soldiers too: the same body.)
        if (isGrunt(kind))
            return kGrunt;
        if (isPerson(kind) || kind == static_cast<std::uint8_t>(ActorKind::Gman) ||
            kind == static_cast<std::uint8_t>(ActorKind::Generic))
            return kPerson;
        if (kind == static_cast<std::uint8_t>(ActorKind::Slave))
            return kSlave;
        if (kind == static_cast<std::uint8_t>(ActorKind::Bullsquid))
            return kBullsquid;
#if HLDS_WITH(HUNGER)
        // (They Hunger's zombie bull: the bullsquid's size and clips' names.)
        if (kind == static_cast<std::uint8_t>(ActorKind::ZombieBull))
            return kBullsquid;
#endif
        if (kind == static_cast<std::uint8_t>(ActorKind::Houndeye))
            return kHoundeye;
        if (kind == static_cast<std::uint8_t>(ActorKind::Zombie))
            return kZombie;
        if (kind == static_cast<std::uint8_t>(ActorKind::Barnacle))
            return kBarnacle;
        return kHeadcrab;
    }

    // The weapons, as the game's skill settings have them (the same at
    // every level: HlSkill.hpp).
    inline constexpr int kBoltDamage = skillData(kSkillMedium).plrXbowBoltMonster; ///< a crossbow bolt, into a monster
    inline constexpr int kSatchelBlast = skillData(kSkillMedium).plrSatchel; ///< (to two and a half times as far)
    inline constexpr int kSnarkBite = skillData(kSkillMedium).snarkDmgBite;
    inline constexpr int kSnarkPop = skillData(kSkillMedium).snarkDmgPop; ///< its burst, and as much again for each bite
    inline constexpr int kMineBlast = skillData(kSkillMedium).plrTripmine; ///< a tripmine (HlMonsters.hpp's mines)
    inline constexpr int kMineRange = 2048;
    inline constexpr int kGrenadeBlast = skillData(kSkillMedium).plrHandGrenade;
    inline constexpr int kGrenadeRadius = 250;
    inline constexpr fx kSpitSpeed = fxFromInt(900);

    inline constexpr fx kSightRange = fxFromInt(1024);
    /// The size a kind walks about as (HlWalk.hpp kWalk*).
    inline int monsterHull(std::uint8_t kind)
    {
        // (The alien grunt and the controller are as wide as the squid, the
        // game's 64.)
        if (kind == static_cast<std::uint8_t>(ActorKind::Bullsquid) ||
            kind == static_cast<std::uint8_t>(ActorKind::AlienGrunt) ||
            kind == static_cast<std::uint8_t>(ActorKind::Controller) ||
            kind == static_cast<std::uint8_t>(ActorKind::Gargantua) ||
            kind == static_cast<std::uint8_t>(ActorKind::BigMomma))
            return kWalkLarge;
#if HLDS_WITH(OPFOR)
        if (kind == static_cast<std::uint8_t>(ActorKind::Voltigore))
            return kWalkLarge;
#endif
#if HLDS_WITH(HUNGER)
        if (kind == static_cast<std::uint8_t>(ActorKind::ZombieBull))
            return kWalkLarge;
#endif
        return monsterKind(kind).small ? kWalkCrouched : kWalkStanding;
    }

    inline constexpr fx kLeapRange = fxFromInt(256);
    inline constexpr fx kZombieReach = fxFromInt(70);

    // ------------------------------------------------------------- the player

    /// A monster's blow (`type`: what kind, kDmg*): playerTakeDamage's.
    /// `from`: where it came from, if it came from somewhere.
    inline void playerHurt(PlayerState &player, int damage, const fx *from = nullptr,
                           std::uint32_t type = kDmgGeneric)
    {
#if HLDS_WITH(DECAY)
        if (coopHurtNoted(player, damage, from, type))
            return;
#endif
        playerTakeDamage(player, damage, type, from);
    }

    namespace detail
    {
        /// Something heard from where a monster is.
        inline void monsterSound(LogicWorld &w, const ActorState &actor, CommonSound sound, int pitch = 100)
        {
            if (w.heard != nullptr)
                w.heard->add(sound, actor.pos, 127, kRadiusLarge, pitch);
        }
        /// A turret's machinery -- spinning up and down, the alarm, opening
        /// and closing -- at the game's half of full (TURRET_MACHINE_VOLUME).
        inline void turretMachineSound(LogicWorld &w, const ActorState &actor, CommonSound sound, int pitch = 100)
        {
            if (w.heard != nullptr)
                w.heard->add(sound, actor.pos, 64, kRadiusLarge, pitch);
        }
        /// ... the one that belongs to its kind: `which` is 0 for being
        /// roused, 1 for being hurt, 2 for dying.
        inline void monsterVoice(LogicWorld &w, const ActorState &actor, int which)
        {
            static const CommonSound kVoices[][3] = {
                {CommonSound::HeadcrabAlert, CommonSound::HeadcrabPain, CommonSound::HeadcrabDie},
                {CommonSound::ZombieAlert, CommonSound::ZombiePain, CommonSound::ZombiePain},
                {CommonSound::BarnacleAlert, CommonSound::BarnacleChew, CommonSound::BarnacleDie},
                {CommonSound::SlaveAlert, CommonSound::SlavePain, CommonSound::SlaveDie},
                {CommonSound::SquidAlert, CommonSound::SquidPain, CommonSound::SquidDie},
                {CommonSound::HoundAlert, CommonSound::HoundPain, CommonSound::HoundDie},
            };
#if HLDS_WITH(HUNGER)
            // (They Hunger's baby kelly: its own.)
            if (babyKelly(actor))
            {
                static const CommonSound kKelly[3] = {CommonSound::BabyKellyAlert, CommonSound::BabyKellyPain,
                                                      CommonSound::BabyKellyDie};
                monsterSound(w, actor, kKelly[which]);
                return;
            }
#endif
            int row = 0;
            switch (static_cast<ActorKind>(actor.kind))
            {
            case ActorKind::Zombie:    row = 1; break;
            case ActorKind::Barnacle:  row = 2; break;
            case ActorKind::Slave:     row = 3; break;
            case ActorKind::Bullsquid: row = 4; break;
            case ActorKind::Houndeye:  row = 5; break;
            default:                   row = 0; break;
            }
            monsterSound(w, actor, kVoices[row][which]);
        }

        /// A line through the world and its brushes as a Trace: where it got
        /// to (a sixteenth of a unit short of what it met), and which way
        /// that faces.
        inline Trace pointTrace(const MoveWorld &world, const fx *from, const fx *to)
        {
            Trace t;
            t.allSolid = false;
            const Shot shot = traceShot(world, from, to);
            t.fraction = shot.fraction;
            const fx d[3] = {to[0] - from[0], to[1] - from[1], to[2] - from[2]};
            const fx far = fxLength(d);
            for (int i = 0; i < 3; ++i)
            {
                t.endPos[i] = from[i] + static_cast<fx>((static_cast<std::int64_t>(d[i]) * shot.fraction) >> kFractionShift);
                if (shot.fraction < kFractionOne && far > 0)
                    t.endPos[i] -= static_cast<fx>((static_cast<std::int64_t>(d[i]) * (kFxOne / 16)) / far);
            }
            if (shot.fraction < kFractionOne)
            {
                fx at[3], normal[3];
                t.hit = traceShotWall(world, from, to, at, normal);
                for (int i = 0; t.hit && i < 3; ++i)
                    t.normal[i] = normal[i] << (kNormalShift - kFxShift);
            }
            return t;
        }

        inline std::uint32_t chance(ActorWorld &a)
        {
            a.seed = a.seed * 1664525u + 1013904223u;
            return a.seed >> 8;
        }

        /// What the wall at `at` that faces `normal` (Q12) is made of: of the
        /// world (`mover` -1), or of a brush entity, by the texture it is
        /// drawn with there.
        inline Material surfaceMaterial(const LogicWorld &w, const fx *at, const fx *normal, int mover)
        {
            if (w.level == nullptr)
                return Material::Concrete;
            if (mover < 0)
                return wallMaterial(*w.level, at, normal);
            if (w.world == nullptr || mover >= w.world->moverCount)
                return Material::Concrete;
            // (Its surfaces are where it was built, turned as it was built:
            // the point and the way it faces go there.)
            const MoverHull &hull = w.world->movers[mover];
            const fx out[3] = {at[0] + normal[0], at[1] + normal[1], at[2] + normal[2]};
            fx local[3], ahead[3], facing[3];
            toMoverSpace(hull, at, local);
            toMoverSpace(hull, out, ahead);
            for (int k = 0; k < 3; ++k)
                facing[k] = ahead[k] - local[k];
            const Material made = brushMaterial(*w.level, mover, local, facing);
            // (None of its faces there: it is met a little in front of a
            // wall -- its collision is bigger than what is drawn.)
            return made != Material::Count ? made : wallMaterial(*w.level, at, normal);
        }

        /// A round has landed at `at`, on a wall that faces `normal` (Q12),
        /// and has left its mark (markShot): on the world (`mover` -1) or
        /// on a brush entity. What the game makes of it besides
        /// (TEXTURETYPE_PlaySound, and the client's impact): the sound of
        /// what the wall is made of, pitch 96..111, quieter on something
        /// that breaks -- but not for a shotgun's pellet of the player's
        /// (`pellet`), which the game's client leaves out; half the time
        /// the whine of it glancing off, one of five; two sparks off it and a
        /// spray of dark grit (kEffectGrit); and off a computer, half the
        /// time, a shower of sparks and its crackle. The sounds of no more
        /// than two impacts a tick (kMaxImpactSounds). Its chances come from
        /// where it landed, not from the actors' own: how a round sounds
        /// changes nothing a monster does.
        inline void bulletImpact(LogicWorld &w, const fx *at, const fx *normal, int mover, bool pellet)
        {
            if (w.actors == nullptr)
                return;
            ActorWorld &a = *w.actors;
            // (Where, mixed with the actors' stream as it is now: read, not
            // drawn from.)
            std::uint32_t roll = lookRoll(a, at);
            auto next = [&roll]()
            {
                roll = roll * 1664525u + 1013904223u;
                return roll >> 8;
            };
            // What it is made of; and whether it is something that breaks.
            const Material made = surfaceMaterial(w, at, normal, mover);
            const int taker = mover >= 0 ? blowTaker(w, mover) : -1;
            const bool breaks = taker >= 0 && isBreakable(w.records[taker]);
            const bool computer = made == Material::Computer || (breaks && breakMaterial(w.records[taker]) == 6); // (matComputer)
            const fx off[3] = {at[0] + normal[0], at[1] + normal[1], at[2] + normal[2]};
            // (One the map was cooked without -- an older map, or one with
            // no room for it -- is not there to be heard: `instead` is.)
            // (The first of its sounds is marked: what is counted is impacts.)
            const bool room = w.heard != nullptr && w.heard->impactRoom();
            std::uint8_t mark = kSoundImpact;
            auto play = [&](CommonSound sound, CommonSound instead, int volume, int pitch)
            {
                if (!room)
                    return;
                auto there = [&](CommonSound c)
                {
                    const std::uint16_t i = static_cast<std::uint16_t>(c);
                    return i < w.heard->commons && w.level->soundThere(i);
                };
                const CommonSound heard = there(sound) ? sound : instead;
                if (!there(heard))
                    return;
                w.heard->add(static_cast<std::uint16_t>(heard), at, volume, kRadiusLarge, mark, pitch);
                mark = 0;
            };
            if (w.level != nullptr)
            {
                const MaterialHit &hit = materialHit(made);
                std::uint32_t r = next();
                if (!pellet)
                    play(static_cast<CommonSound>(materialHitSound(hit, r)), hit.first,
                         breaks ? hit.loud * 2 / 3 : hit.loud, 96 + static_cast<int>((r >> 16) & 15));
                r = next();
                if (r & 1)
                {
                    static constexpr CommonSound kWhines[5] = {CommonSound::Ricochet1, CommonSound::Ricochet3,
                                                               CommonSound::Ricochet4, CommonSound::Ricochet2,
                                                               CommonSound::Ricochet5};
                    play(kWhines[(((r >> 4) & 0xFFFFu) * 5) >> 16],
                         (r >> 2) & 1 ? CommonSound::Ricochet1 : CommonSound::Ricochet2, 127, 100);
                }
            }
            // Two sparks thrown off it, short and quick (the game's two
            // streaks).
            for (int n = 0; n < 2; ++n)
            {
                fx to[3];
                for (int k = 0; k < 3; ++k)
                    to[k] = off[k] + normal[k] * 6 + fxFromInt(static_cast<int>((next() >> 12) & 7) - 3);
                effectAdd(a, kEffectTracer, off, to, 0, 40 + static_cast<int>((next() >> 12) & 31));
            }
            // And the dark grit it throws (the game's impact particles; its
            // seed read from the roll, which goes on as it did).
            gritAdd(a, off, static_cast<std::uint16_t>(sparkHash(roll) >> 8));
            if (computer && (next() & 1))
            {
                // A computer's shower of sparks (UTIL_Sparks), and its
                // crackle at 0.7..1.0.
                Effect &spark = effectAdd(a, kEffectSprite, off, nullptr, 14, 150);
                spark.sprite = static_cast<std::uint16_t>(CommonSprite::Glow);
                spark.colour = 0x3BFF; // a yellow white, as env_spark's
                sparksAdd(a, off);
                // (The chance its three tracers took before the streaks, still
                // taken: what the fight draws next is as it was.)
                for (int n = 0; n < 12; ++n)
                    next();
                const std::uint32_t r = next();
                if (w.level != nullptr)
                    play(r & 1 ? CommonSound::Spark5 : CommonSound::Spark6, r & 1 ? CommonSound::Spark6 : CommonSound::Spark5,
                         89 + static_cast<int>((r >> 8) & 31) + static_cast<int>((r >> 13) & 7), 100);
            }
        }

        /// A monster's round has missed whoever it was for: what it lands on
        /// beyond, along the line from `start` to `end`, has its mark and
        /// the rest (bulletImpact).
        inline void bulletLands(LogicWorld &w, const fx *start, const fx *end)
        {
            fx at[3], normal[3];
            int on = -1;
            if (w.actors != nullptr && w.world != nullptr &&
                markShot(*w.actors, *w.world, start, end, false, at, normal, &on))
                bulletImpact(w, at, normal, on, false);
        }

        inline fx playerFeet(const PlayerState &player)
        {
            return player.origin[2] - (player.ducked ? kCrouchedFeet : kStandingFeet);
        }

        /// Whether a box with its feet at `feet` is in the player: `half`
        /// either way across, from `below` under the feet to `height` above
        /// them; the player's own box grown by `grow` every way.
        inline bool touchesPlayer(const PlayerState &player, const fx *feet, fx half, fx height, fx below = 0,
                                  fx grow = 0)
        {
            const fx mins[3] = {feet[0] - half, feet[1] - half, feet[2] - below};
            const fx maxs[3] = {feet[0] + half, feet[1] + half, feet[2] + height};
            return playerTouchesBox(player, mins, maxs, grow);
        }

    } // namespace detail

    // ------------------------------------------------------------- monsters

    namespace detail
    {
        inline void monsterClip(ActorWorld &a, ActorState &actor, const char *clip, bool once)
        {
            const ModelView *model = actorModel(a, actor);
            const int index = model != nullptr ? model->findClip(nameHash(clip)) : -1;
            // (Already in it, and it loops: let it run on.)
            if (index >= 0 && index == actor.clip && !once && !actor.once)
                return;
            if (!actorPlay(a, actor, nameHash(clip), once) && once)
            {
                // A clip this map's model was not given: it is over at once.
                actor.once = true;
                actor.finished = true;
            }
            actor.lastFrame = 0;
        }

        /// Whether the frame `at` of the actor's clip went by this tick.
        inline bool passedFrame(const ActorState &actor, int at)
        {
            const std::uint32_t frame = static_cast<std::uint32_t>(at) << 8;
            return actor.lastFrame < frame && frame <= actor.frame;
        }
    } // namespace detail

    // ------------------------------------------------ things seen, things thrown

    inline void effectsTick(LogicWorld &w, PlayerState &player, int ms);
    inline bool gibBurst(LogicWorld &w, int index);
    inline bool lineEntersBox(const fx *from, const fx *to, const fx *mins, const fx *maxs, std::int64_t &enter);
    inline bool lineHitsHitbox(const ActorWorld &a, const ActorState &actor, const fx *from, const fx *to,
                               std::int64_t &enter, int &group);
    inline void shakeStart(LogicWorld &w, fx amplitude, int ms);
    inline void explodeAt(LogicWorld &w, PlayerState &player, const fx *at, int size, bool fireball, bool sound,
                          bool hurts, int smoke, bool showers, const fx *pushFrom, const fx *scorch);
    /// What a grenade's blast throws up, a moment after it: one of three,
    /// at a little over half of full (CGrenade::Explode). Every grenade's:
    /// a hand grenade, the MP5's, a satchel, a tripmine, a rocket.
    inline void grenadeDebris(LogicWorld &w, const fx *at)
    {
        if (w.heard == nullptr || w.actors == nullptr)
            return;
        w.actors->seed = w.actors->seed * 1664525u + 1013904223u;
        w.heard->add(static_cast<CommonSound>(static_cast<int>(CommonSound::Debris1) + static_cast<int>((w.actors->seed >> 12) % 3)),
                     at, 70, kRadiusLarge);
    }
    namespace detail
    {
        /// How far a mortar shell's line goes down the map's tree (`num`,
        /// from `f1` to `f2` of the whole line): as the game's line goes,
        /// past the solid it begins in and through the sky -- unlike a
        /// shot's, which either stops -- to where it first comes out of the
        /// open into the solid. False if it got there: `hit`, how far, and
        /// `wall`, that face's plane (twice its number, plus one if met
        /// from behind; -1 if none). `open`: it has been out of the solid.
        /// (Not hot: once a shell.)
        inline bool fallLine(const MoveWorld &world, std::int32_t num, std::int32_t f1, std::int32_t f2, const fx *from,
                             const fx *to, std::int32_t &hit, int &wall, bool &open, int depth, int crossed)
        {
            fx p1[3] = {from[0], from[1], from[2]};
            while (true)
            {
                if (num < 0)
                {
                    if (world.leaves[-1 - num].contents != kContentsSolid)
                    {
                        open = true;
                        return true;
                    }
                    if (!open)
                        return true;
                    hit = f1;
                    wall = crossed;
                    return false;
                }
                if (depth > 96)
                {
                    hit = f1;
                    wall = -1;
                    return false;
                }
                const Node &node = world.nodes[num];
                const Plane &plane = world.standing.planes[node.plane];
                const std::uint8_t type = world.standing.planeTypes[node.plane];
                const fx t1 = planeDistance(plane, type, p1);
                const fx t2 = planeDistance(plane, type, to);
                if ((t1 >= 0) == (t2 >= 0))
                {
                    num = node.children[t1 >= 0 ? 0 : 1];
                    continue;
                }
                const std::int64_t part = (static_cast<std::int64_t>(t1) << kFractionShift) / (t1 - t2);
                fx mid[3];
                for (int i = 0; i < 3; ++i)
                    mid[i] = p1[i] + static_cast<fx>((static_cast<std::int64_t>(to[i] - p1[i]) * part) >> kFractionShift);
                const std::int32_t fm =
                    f1 + static_cast<std::int32_t>((static_cast<std::int64_t>(f2 - f1) * part) >> kFractionShift);
                const int side = t1 < 0 ? 1 : 0;
                if (!fallLine(world, node.children[side], f1, fm, p1, mid, hit, wall, open, depth + 1, crossed))
                    return false;
                crossed = static_cast<int>(node.plane) * 2 + side;
                num = node.children[side ^ 1];
                f1 = fm;
                for (int i = 0; i < 3; ++i)
                    p1[i] = mid[i];
                ++depth;
            }
        }
        /// Where a grenade's blast of `damage` is (CGrenade::Explode): off
        /// the face it went off against, along that face's normal, by six
        /// tenths of its damage over 24 (45.6 units for 100). The face: for
        /// one that went off where it lay (Detonate), what is under it, 8
        /// above to 32 below; for one that went off at what it met
        /// (ExplodeTouch), along `velocity`, 32 back to 32 on. No face met,
        /// where it is.
        /// ... the face found by a line `from`..`to` (a tripmine's: from 8
        /// out from its wall to 64 behind it). That line, if `line` is
        /// given (from, then to): the game marks its scorch along it.
        [[gnu::noinline]] inline void blastSpotOn(const MoveWorld &world, fx *pos, const fx *from, const fx *to, int damage,
                                                  fx *line = nullptr)
        {
            for (int i = 0; line != nullptr && i < 3; ++i)
            {
                line[i] = from[i];
                line[3 + i] = to[i];
            }
            const Trace t = tracePoint(world, from, to);
            if (!t.hit || t.startSolid)
                return;
            const fx lift = fxFromInt(damage - 24) * 6 / 10;
            for (int i = 0; i < 3; ++i)
                pos[i] = t.endPos[i] + static_cast<fx>((static_cast<std::int64_t>(t.normal[i]) * lift) >> kNormalShift);
        }
        inline void blastSpot(const MoveWorld &world, fx *pos, const fx *velocity, int damage, fx *line = nullptr)
        {
            fx from[3] = {pos[0], pos[1], pos[2] + fxFromInt(8)};
            fx to[3] = {pos[0], pos[1], pos[2] - fxFromInt(32)};
            const fx speed = velocity != nullptr ? fxLength(velocity) : 0;
            if (speed > 0)
            {
                for (int i = 0; i < 3; ++i)
                {
                    const fx along = static_cast<fx>((static_cast<std::int64_t>(velocity[i]) * fxFromInt(32)) / speed);
                    from[i] = pos[i] - along;
                    to[i] = pos[i] + along;
                }
            }
            blastSpotOn(world, pos, from, to, damage, line);
        }
    } // namespace detail
    inline void monsterHurt(LogicWorld &w, int index, int damage, bool bullet, int group = kHitBody,
                            std::uint32_t type = kDmgUnset, std::int16_t attacker = kAiPlayer,
                            const fx *from = nullptr);
    inline void aiActorHurt(LogicWorld &w, PlayerState *player, int index, const AiDamage &d);
    inline void turretHurt(LogicWorld &w, int index, int damage, bool bullet, int group);
    inline void mineHurt(LogicWorld &w, int index);
    namespace detail
    {
        inline void mineTick(LogicWorld &w, PlayerState &player, int index, int ms);
    }
#if HLDS_WITH(OPFOR)
    inline void sporePlantHurt(LogicWorld &w, int index);
    namespace detail
    {
        inline void sporePlantTick(LogicWorld &w, PlayerState &player, int index, int ms);
    }
#endif
    inline bool fights(std::uint8_t kind);
    /// What a shot, a blow or a blast can hurt: what fights, and people.
    inline bool canBeHurt(std::uint8_t kind);
    inline fx aiEyeOf(std::uint8_t kind);
    inline void targetBox(const ActorState &actor, fx *mins, fx *maxs);
    /// Blood where something that bleeds was hurt at `at`: a puff of its
    /// colour, and a mark on the wall or floor behind it along `dir` (null:
    /// on the floor under it) -- more of it, and a pool, for the blow that
    /// killed.
    inline void bleed(LogicWorld &w, int index, const fx *at, const fx *dir, int damage);

    /// A blast at `origin`: hurts the player and every monster within
    /// `radius` units that it can reach in a straight line, less with
    /// distance (all of `damage` at the middle, none at the edge), and breaks
    /// what breaks. `except` is a monster it leaves alone (its own maker),
    /// or -1.
    namespace detail
    {
        /// What of a blast from `src` reaches a box `mins`..`maxs` along the
        /// line to `target` in it: `damage` less as far as where the line
        /// comes into the box (none from inside it), none at `radius`, none
        /// through the world. (One copy: a blast is rare.)
        [[gnu::noinline]] inline int blastShare(const MoveWorld &world, const fx *src, const fx *mins, const fx *maxs,
                                                const fx *target, int damage, int radius)
        {
            const std::int64_t enter = lineIntoBox(src, target, mins, maxs);
            fx at[3];
            for (int k = 0; k < 3; ++k)
                at[k] = enter < 0 ? target[k]
                                  : src[k] + static_cast<fx>((static_cast<std::int64_t>(target[k] - src[k]) * enter) >>
                                                             kFractionShift);
            const fx d[3] = {at[0] - src[0], at[1] - src[1], at[2] - src[2]};
            const int distance = fxToInt(fxLength(d));
            if (distance >= radius || !lineClear(world, src, at))
                return 0;
            return (damage * (radius - distance)) / radius;
        }
    } // namespace detail

    /// `pushFrom`: where the player is pushed away from, if not `origin` --
    /// a grenade where it lay, its blast lifted off the floor (the game's
    /// grenade is not moved there for its Center()).
    inline void radiusDamage(LogicWorld &w, PlayerState &player, const fx *origin, int damage, int radius,
                             int except, std::uint32_t type = kDmgBlast, std::int16_t attacker = kAiPlayer,
                             const fx *pushFrom = nullptr)
    {
        HL_DIAG(boom, diag::Boom{origin, damage, radius, type});
        ActorWorld &a = *w.actors;
        // RadiusDamage's: from a unit above where it went off (a grenade
        // lying on the floor), along the line to what it may hurt -- to
        // `target`, its chest -- as far as where that line comes into its
        // box `mins`..`maxs` (no way at all from inside it), and not through
        // the world: all of `damage` there, none at `radius`. Not into or out
        // of the water: a blast under water reaches only what is wet (`dry`
        // not), one in the air nothing wholly under (`under`).
        const fx src[3] = {origin[0], origin[1], origin[2] + kFxOne};
        const bool wet = pointContents(*w.world, origin) == kContentsWater;
        auto share = [&](const fx *mins, const fx *maxs, const fx *target, bool dry, bool under) -> int
        {
            if (wet ? dry : under)
                return 0;
            return detail::blastShare(*w.world, src, mins, maxs, target, damage, radius);
        };
        // ... a monster's: its box, its chest a quarter of the way from its
        // middle to its eyes (BodyTarget), wet as its feet and eyes are.
        auto shareActor = [&](const ActorState &actor, const fx *mins, const fx *maxs, const fx *middle) -> int
        {
            const fx eye = actor.pos[2] + aiEyeOf(actor.kind);
            const fx chest[3] = {middle[0], middle[1], middle[2] + (eye - middle[2]) / 4};
            const fx feet[3] = {actor.pos[0], actor.pos[1], mins[2] + kFxOne};
            const fx eyes[3] = {actor.pos[0], actor.pos[1], eye};
            return share(mins, maxs, chest, !isLiquid(pointContents(*w.world, feet)),
                         isLiquid(pointContents(*w.world, eyes)));
        };
        // A tripmine the player put down, caught in it, goes too (a moment
        // after, as any mine does). (Its box: 16 across.)
        for (Projectile &shot : a.shots)
        {
            if (!shot.active || shot.kind != kShotMine || shot.sprite == 2)
                continue;
            const fx mins[3] = {shot.pos[0] - fxFromInt(8), shot.pos[1] - fxFromInt(8), shot.pos[2] - fxFromInt(8)};
            const fx maxs[3] = {shot.pos[0] + fxFromInt(8), shot.pos[1] + fxFromInt(8), shot.pos[2] + fxFromInt(8)};
            const bool mineWet = isLiquid(pointContents(*w.world, shot.pos));
            if (share(mins, maxs, shot.pos, !mineWet, mineWet) > 0)
            {
                shot.sprite = 2;
                shot.leftMs = 100 + static_cast<int>(detail::chance(a) % 200);
            }
        }
        if (player.health > 0)
        {
            // The player's box, and their chest: the middle and four fifths of
            // the way to the eye (the game's 0.5 to 1.1 of it, at random).
            const fx feet = player.ducked ? kCrouchedFeet : kStandingFeet;
            const fx mins[3] = {player.origin[0] - fxFromInt(16), player.origin[1] - fxFromInt(16), player.origin[2] - feet};
            const fx maxs[3] = {player.origin[0] + fxFromInt(16), player.origin[1] + fxFromInt(16), player.origin[2] + feet};
            const fx chest[3] = {player.origin[0], player.origin[1], player.origin[2] + player.viewHeight * 4 / 5};
            const int hurt = share(mins, maxs, chest, player.waterLevel == 0, player.waterLevel == 3);
            if (hurt > 0)
            {
                // (From the blast: the player is thrown away from it.)
                playerHurt(player, hurt, pushFrom != nullptr ? pushFrom : origin, kDmgBlast);
                a.got |= kGotHurt;
            }
        }
        for (int i = 0; i < a.count; ++i)
        {
            const ActorState &actor = a.states[i];
            if (i == except || !actor.active || !canBeHurt(actor.kind))
                continue;
            fx mins[3], maxs[3];
            targetBox(actor, mins, maxs);
            const fx middle[3] = {actor.pos[0], actor.pos[1], (mins[2] + maxs[2]) / 2};
            if (actor.ai >= kAiDying)
            {
                // Something lying dead, caught in it: it comes apart (the
                // game's rule: a blast of more than what is left of it).
                if (actorThinks(actor.kind))
                {
                    const int hurt = shareActor(actor, mins, maxs, middle);
                    if (hurt > 0)
                        monsterHurt(w, i, hurt, false, kHitBody, type, attacker, origin);
                }
                else if ((isGrunt(actor.kind) || isPerson(actor.kind)) && shareActor(actor, mins, maxs, middle) >= 40)
                {
                    gibBurst(w, i);
                }
                continue;
            }
            const int hurt = shareActor(actor, mins, maxs, middle);
            if (hurt > 0)
            {
                monsterHurt(w, i, hurt, false, kHitBody, type, attacker, origin);
                // (Away from the blast.)
                fx away[3] = {middle[0] - origin[0], middle[1] - origin[1], middle[2] - origin[2]};
                const fx far = fxLength(away);
                for (int k = 0; k < 3 && far > 0; ++k)
                    away[k] = static_cast<fx>((static_cast<std::int64_t>(away[k]) << kFxShift) / far);
                bleed(w, i, middle, far > 0 ? away : nullptr, hurt);
            }
        }
        for (int i = 0; i < w.recordCount; ++i)
        {
            const LogicRecord &record = w.records[i];
            if (w.states[i].dead || record.brush == kNoBrush || !detail::takesBlows(record))
                continue;
            // (RadiusDamage's: as far as where the line to its middle meets
            // it -- a long pipe is near all along -- and only if that line
            // gets there.)
            const MoverHull &hull = w.movers[record.brush];
            const fx middle[3] = {(hull.mins[0] + hull.maxs[0]) / 2, (hull.mins[1] + hull.maxs[1]) / 2,
                                  (hull.mins[2] + hull.maxs[2]) / 2};
            const fx d[3] = {middle[0] - origin[0], middle[1] - origin[1], middle[2] - origin[2]};
            const fx whole = fxLength(d);
            std::int64_t enter = 0;
            const fx reach = lineEntersBox(origin, middle, hull.mins, hull.maxs, enter)
                                 ? static_cast<fx>((static_cast<std::int64_t>(whole) * enter) >> kFractionShift)
                                 : whole;
            const int distance = fxToInt(reach);
            if (distance >= radius)
                continue;
            // (Something else in the way -- a wall, another brush -- well
            // short of it. A blast set into a wall is not stopped by it.)
            const Shot shot = traceShot(*w.world, origin, middle);
            const fx stopped = static_cast<fx>((static_cast<std::int64_t>(whole) * shot.fraction) >> kFractionShift);
            if (shot.fraction > 0 && shot.mover != static_cast<std::int16_t>(record.brush) &&
                stopped < reach - fxFromInt(8))
                continue;
            // (The blow's way: out from the blast -- what it breaks into
            // flies that way, if it is one that does.)
            for (int k = 0; k < 3 && whole > 0; ++k)
                w.struckFrom[k] = static_cast<fx>((static_cast<std::int64_t>(d[k]) << kFxShift) / whole);
            logicStrike(w, player, i, (damage * (radius - distance)) / radius, kDmgBlast);
        }
    }

    /// The monster at `index` comes apart: its body is gone, and the game's
    /// pieces fly -- an alien's four; a person's skull and four of the five
    /// others -- from inside its box, faster the further past dead it was
    /// taken. False (and nothing done) if the map has not got the pieces.
    inline bool gibBurst(LogicWorld &w, int index)
    {
        ActorWorld &a = *w.actors;
        ActorState &actor = a.states[index];
        const bool human = isGrunt(actor.kind) || isPerson(actor.kind) || isAssassin(actor.kind);
#if HLDS_WITH(OPFOR)
        // (A voltigore: twelve of its own, where the map has them.)
        const bool voltigore = actor.kind == static_cast<std::uint8_t>(ActorKind::Voltigore) && a.voltigoreGibs.value >= 0;
        const int model = voltigore ? a.voltigoreGibs.value : (human ? a.humanGibs : a.alienGibs);
#else
        const int model = human ? a.humanGibs : a.alienGibs;
#endif
        const int pieces = gibPieces(a, model);
        if (pieces == 0)
            return false;
        fx mins[3], maxs[3];
        targetBox(actor, mins, maxs);
        // (The game's: seven tenths as fast for something only just far
        // enough gone, twice for something well past, four times beyond.)
        const int scale = actor.health > -50 ? 7 : (actor.health > -200 ? 20 : 40);
#if HLDS_WITH(OPFOR)
        const int count = voltigore ? 12 : (human ? 5 : 4);
#else
        const int count = human ? 5 : 4;
#endif
        for (int n = 0; n < count; ++n)
        {
            // A person's first piece is the skull, from where the head was.
            const int body = human ? (n == 0 ? 0 : 1 + static_cast<int>(detail::chance(a) % 5)) % pieces
                                   : static_cast<int>(detail::chance(a) % static_cast<std::uint32_t>(pieces));
            fx at[3], velocity[3];
            for (int k = 0; k < 3; ++k)
            {
                const fx span = maxs[k] - mins[k];
                at[k] = mins[k] + static_cast<fx>((static_cast<std::int64_t>(span) * (detail::chance(a) & 255)) >> 8);
                velocity[k] = fxFromInt(static_cast<int>(detail::chance(a) % 201) - 100) * scale / 10;
            }
            if (human && n == 0)
                at[2] = maxs[2];
            // (A piece is where a crouching person's middle would be -- its
            // trace is theirs: from lower in the body it starts in the floor
            // and is given up.)
            if (at[2] < mins[2] + kCrouchedFeet + fxFromInt(1))
                at[2] = mins[2] + kCrouchedFeet + fxFromInt(1);
            velocity[2] = fxFromInt(200 + static_cast<int>(detail::chance(a) % 101)) * scale / 10;
            for (int k = 0; k < 3; ++k)
                velocity[k] = velocity[k] > fxFromInt(1500) ? fxFromInt(1500)
                                                           : (velocity[k] < -fxFromInt(1500) ? -fxFromInt(1500) : velocity[k]);
            Gib &gib = gibAdd(a, model, body, at, velocity,
                              (6000 + static_cast<int>(detail::chance(a) % 2000)) * a.lifePercent / 100);
            gib.yaw = static_cast<std::uint16_t>(detail::chance(a));
            gib.spin = static_cast<std::int16_t>(40 + detail::chance(a) % 60);
#if HLDS_WITH(HUNGER)
            // (Its pieces bleed as it did: in They Hunger, not by whether
            // they are a person's.)
            const int blood = activeGame == kGameHunger ? bloodOf(actor.kind) : (human ? kBloodRed : kBloodYellow);
            if (blood != kBloodNone)
                effectAdd(a, kEffectBlood, at, nullptr, blood == kBloodYellow ? 1 : 0, 300);
#else
            effectAdd(a, kEffectBlood, at, nullptr, human ? 0 : 1, 300);
#endif
        }
        if (w.heard != nullptr)
            w.heard->add(CommonSound::BodySplat, actor.pos, 127, kRadiusLarge);
        if (actor.script >= 0 && actor.script < w.recordCount)
        {
            w.states[actor.script].dead = true;
            actor.script = -1;
            actor.scriptPhase = kActorFree;
        }
        actor.ai = kAiDead;
        actor.active = false;
        actor.flags &= static_cast<std::uint8_t>(~kActorSolid);
        actorPlaceBox(a, index);
        return true;
    }

    /// Hurt the monster at `index`. `bullet`: by a bullet, which a zombie
    /// hardly feels (three tenths, as in the game).
    /// `group`: the part of it that was hit (kHit*).
    inline void monsterHurt(LogicWorld &w, int index, int damage, bool bullet, int group, std::uint32_t type,
                            std::int16_t attacker, const fx *from)
    {
        ActorWorld &a = *w.actors;
        ActorState &actor = a.states[index];
        if (actor.active && actor.kind == static_cast<std::uint8_t>(ActorKind::Player))
        {
#if HLDS_WITH(DECAY)
            // (Decay's other player: hurt as the player is.)
            if (const int p = coopPlayerOf(a, index); p >= 0)
            {
                // (Not by the other: they are on one side.)
                if (attacker == kAiPlayer && !a.ai->coop->monsters)
                    return;
                playerHurt(*a.ai->coop->players[p], bullet && group == kHitHead ? damage * 3 : damage, from,
                           type == kDmgUnset ? kDmgGeneric : type);
                return;
            }
#endif
            // Another player: what they take is theirs to take, on their
            // own console. Here it is only counted, off a health nobody
            // dies of (HlNetGame.hpp reads it and tells them). A bullet in
            // the head is three, as the game has it for players.
            actor.health = static_cast<std::int16_t>(actor.health - (bullet && group == kHitHead ? damage * 3 : damage));
            actor.aimPitch = bullet ? group : 0; // (and where: told with it)
            return;
        }
#if HLDS_WITH(DECAY)
        // (The partner's console: the host's to do.)
        if (a.ai != nullptr && a.ai->guest != nullptr)
        {
            if (actor.active && damage > 0)
                a.ai->guest->claim(index, damage, bullet, group, type);
            return;
        }
#endif
        if (actor.active && isTurret(actor.kind))
        {
            const bool standing = actor.ai < kAiDying;
            turretHurt(w, index, damage, bullet, group);
#if HLDS_WITH(DECAY)
            if (standing && actor.ai >= kAiDying && attacker == kAiPlayer)
                coopKilled(w);
#endif
            if (standing && actor.ai >= kAiDying && w.achievements != nullptr)
                w.achievements->push(AchEventType::Killed, 0, actor.kind, attacker == kAiPlayer ? kAchByPlayer : 0);
            return;
        }
        if (actor.active && isMine(actor.kind))
        {
            mineHurt(w, index);
            return;
        }
#if HLDS_WITH(OPFOR)
        if (isOpForIn(actor.kind, kOpForPlants))
        {
            sporePlantHurt(w, index);
            return;
        }
#endif
        if (!actor.active || !actorThinks(actor.kind))
            return;
        // The monsters that think as the game's do: its TakeDamage. (A shot
        // is a bullet that never tears apart: the game's multidamage.)
        AiDamage d;
        d.amount = damage;
        d.type = type != kDmgUnset ? type : (bullet ? kDmgBullet | kDmgNeverGib : kDmgGeneric);
        d.attacker = attacker;
        d.group = static_cast<std::uint8_t>(group);
#if HLDS_WITH(OPFOR) && !defined(HLDS_CHILD)
        d.laser = w.laserFiring.value;
#endif
        if (from != nullptr)
        {
            d.hasFrom = true;
            for (int k = 0; k < 3; ++k)
                d.from[k] = from[k];
        }
        else if (attacker == kAiPlayer && w.actors->ai != nullptr && w.actors->ai->player != nullptr)
        {
            d.hasFrom = true;
            for (int k = 0; k < 3; ++k)
                d.from[k] = w.actors->ai->player->origin[k];
        }
        aiActorHurt(w, w.actors->ai != nullptr ? w.actors->ai->player : nullptr, index, d);
    }

    /// Every one of `kind` there is, dead of it at once -- each as it would
    /// die shot, its own death, its own cry (the COMMAND line's killall).
    /// How many there were.
    inline int killAllOfKind(LogicWorld &w, ActorKind kind)
    {
        if (w.actors == nullptr)
            return 0;
        ActorWorld &a = *w.actors;
        int killed = 0;
        // (What a cheat kills counts for nothing.)
        if (w.achievements != nullptr)
            ++w.achievements->muted;
        for (int i = 0; i < a.count; ++i)
        {
            const ActorState &actor = a.states[i];
            if (!actor.active || actor.kind != static_cast<std::uint8_t>(kind) || actor.ai >= kAiDying ||
                !canBeHurt(actor.kind))
                continue;
            // (Just enough each time, so that it dies and is not blown
            // apart; one not yet given its health -- it has not had a first
            // look -- may take another.)
            for (int tries = 0; tries < 3 && a.states[i].active && a.states[i].ai < kAiDying; ++tries)
            {
                const int health = a.states[i].health > 0 ? a.states[i].health : monsterKind(actor.kind).health;
                monsterHurt(w, i, (health > 0 ? health : 20) + 1, false);
            }
            ++killed;
        }
        if (w.achievements != nullptr)
            --w.achievements->muted;
        return killed;
    }

    namespace detail
    {
        inline void peopleGround(LogicWorld &w, ActorState &actor, int ms);

        /// A scene has let a monster go: it thinks again by itself, idle (or
        /// lying in wait, `ambush`) -- now, not at its next think, so that
        /// whatever follows has its mind as it is (CineCleanup).
        inline void scriptRouse(LogicWorld &w, int actorIndex, bool ambush);

        // ----------------------------------------------------------- items

        /// The player walks over an item: true if it was taken. (`skill`:
        /// the game's level's numbers -- how much a kit or a battery gives.)
        inline bool itemTake(PlayerState &player, std::uint8_t item, std::uint32_t &got,
                             const SkillData &skill = skillData(kSkillMedium))
        {
            // (An expansion's own first: Blue Shift's armour and batteries.)
#if HLDS_WITH(SHIFT)
            {
                bool took = false;
                if (expansionHooks.itemTake != nullptr && expansionHooks.itemTake(player, item, got, skill, took))
                    return took;
            }
#endif
            Inventory &inv = player.inv;
            auto add = [](std::int16_t &what, int amount, int most)
            {
                if (what >= most)
                    return false;
                what = static_cast<std::int16_t>(what + amount > most ? most : what + amount);
                return true;
            };
            auto weapon = [&](std::uint8_t which)
            {
                if (inv.have & (1u << which))
                    return false;
                inv.have |= static_cast<std::uint8_t>(1u << which);
                inv.current = which;
                got |= kGotWeapon;
                return true;
            };
            switch (static_cast<ItemKind>(item))
            {
            case ItemKind::Crowbar:
                return weapon(kWeaponCrowbar);
            case ItemKind::Glock:
                // A new one comes loaded; another is its rounds.
                if (weapon(kWeaponGlock))
                {
                    inv.clipGlock = 17;
#if HLDS_WITH(HUNGER)
                    // (They Hunger's: without its silencer, whatever the
                    // last one had.)
                    if (activeGame == kGameHunger && player.arsenal != nullptr)
                        player.arsenal->haveOf = static_cast<std::uint16_t>(player.arsenal->haveOf & ~kArsenalThSilencer);
#endif
                    return true;
                }
                return add(inv.ammo9mm, 17, 250);
            case ItemKind::Shotgun:
                if (weapon(kWeaponShotgun))
                {
                    inv.clipShotgun = 8;
                    add(inv.ammoBuck, 4, 125);
                    return true;
                }
                return add(inv.ammoBuck, 12, 125);
            case ItemKind::GlockClip:
                return add(inv.ammo9mm, 17, 250);
            case ItemKind::Mp5:
                // (Twenty-five rounds with it, as the game gives.)
                if (weapon(kWeaponMp5))
                {
                    inv.clipMp5 = 25;
                    return true;
                }
                return add(inv.ammo9mm, 25, 250);
            case ItemKind::Python:
                if (weapon(kWeaponPython))
                {
                    inv.clipPython = 6;
                    return true;
                }
                return add(inv.ammo357, 6, 36);
            case ItemKind::Mp5Clip:
                return add(inv.ammo9mm, 50, 250);
            case ItemKind::AmmoBox:
                return add(inv.ammo9mm, 200, 250);
            case ItemKind::ArGrenades:
                return add(inv.ammoAr, 2, 10);
            case ItemKind::Ammo357:
                return add(inv.ammo357, 6, 36);
            case ItemKind::Buckshot:
                return add(inv.ammoBuck, 12, 125);
            case ItemKind::SodaCan:
                // A bit of health, and taken even at full (CItemSoda::CanTouch).
                if (player.health < 100)
                    ++player.health;
                return true;
            case ItemKind::HealthKit:
                if (player.health >= 100)
                    return false;
            {
                const int heal = skill.healthkit;
                player.health = player.health + heal > 100 ? 100 : player.health + heal;
                return true;
            }
            case ItemKind::Battery:
                // Armour is the suit's: without one a battery is left lying
                // (as it is by They Hunger's with no HEV in it).
                if ((inv.have & kHaveSuit) == 0 || suitNoHev(player) || !add(inv.armor, skill.battery, 100))
                    return false;
#if !defined(HLDS_CHILD) || HLDS_WITH(DECAY)
                suitPowerUpdate(player);
#endif
                return true;
            case ItemKind::Grenades:
                if (!add(inv.grenades, 5, 10))
                    return false;
                if (!(inv.have & (1u << kWeaponGrenade)))
                {
                    inv.have |= static_cast<std::uint8_t>(1u << kWeaponGrenade);
                    got |= kGotWeapon;
                }
                return true;
            case ItemKind::Suit:
                if (inv.have & kHaveSuit)
                    return false;
                inv.have |= kHaveSuit;
                return true;
            default:
                break;
            }
            // The weapons that came later: the Arsenal's (none without one).
            Arsenal *ars = player.arsenal;
            if (ars == nullptr)
                return false;
            auto later = [&](std::uint8_t which)
            {
                if (hasWeapon(player, which))
                    return false;
                giveWeapon(player, which);
                inv.current = which;
                got |= kGotWeapon;
                return true;
            };
            switch (static_cast<ItemKind>(item))
            {
#if HLDS_WITH(OPFOR)
            case ItemKind::PipeWrench:
                return later(kWeaponPipeWrench);
            case ItemKind::Knife:
                return later(kWeaponKnife);
            case ItemKind::Grapple:
                return later(kWeaponGrapple);
            case ItemKind::Eagle:
                // A new one comes loaded; another is its rounds.
                if (later(kWeaponEagle))
                {
                    ars->of[kOfEagleClip] = 7;
                    return true;
                }
                return add(inv.ammo357, 7, 36);
            case ItemKind::EagleClip:
                return add(inv.ammo357, 7, 36);
            case ItemKind::Ammo556:
                // (Taken before the M249 is: carried for it.)
                return add(ars->of[kOf556], 50, kArsenalOfMost[kOf556]);
            case ItemKind::M249:
                // A new one comes with its belt full; another is its 50
                // rounds to carry.
                if (later(kWeaponM249))
                {
                    ars->of[kOfM249Clip] = kArsenalOfMost[kOfM249Clip];
                    return true;
                }
                return add(ars->of[kOf556], 50, kArsenalOfMost[kOf556]);
            case ItemKind::Sniper:
                // A new one comes with its five in it; another is five more
                // to carry (15 at most).
                if (later(kWeaponSniper))
                {
                    ars->of[kOfSniperClip] = kArsenalOfMost[kOfSniperClip];
                    return true;
                }
                return add(ars->of[kOf762], 5, kArsenalOfMost[kOf762]);
            case ItemKind::Ammo762:
                return add(ars->of[kOf762], 5, kArsenalOfMost[kOf762]);
            case ItemKind::Penguin:
                // Three to a nest, nine at most; the first nest is the
                // weapon too.
                if (!add(ars->of[kOfPenguins], 3, kArsenalOfMost[kOfPenguins]))
                    return false;
                if (!hasWeapon(player, kWeaponPenguin))
                {
                    giveWeapon(player, kWeaponPenguin);
                    got |= kGotWeapon;
                }
                return true;
            case ItemKind::ShockRifle:
                // A new one comes charged; another is nothing (a roach the
                // player has one of goes for them: HlOpforTrooper.hpp).
                if (later(kWeaponShock))
                {
                    ars->of[kOfShocks] = kArsenalOfMost[kOfShocks];
                    return true;
                }
                return false;
#endif
#if HLDS_WITH(OPFOR) || HLDS_WITH(DECAY)
            case ItemKind::Displacer:
            {
#if HLDS_WITH(DECAY)
                // (Decay's comes with sixty.)
                if (activeGame == kGameDecay)
                {
                    const bool mine = later(kWeaponDisplacer);
                    return add(ars->uranium, 60, 100) || mine;
                }
#endif
                // (The uranium of the gauss and the egon: a new one comes
                // with 40, another is 40 more.)
                const bool fresh = later(kWeaponDisplacer);
                return add(ars->uranium, 40, 100) || fresh;
            }
#endif
#if HLDS_WITH(OPFOR)
            case ItemKind::SporeLauncher:
                // A new one comes with its five in it; another is five more
                // to carry (20 at most).
                if (later(kWeaponSpores))
                {
                    ars->of[kOfSporeClip] = 5;
                    return true;
                }
                return add(ars->of[kOfSpores], 5, 20);
            case ItemKind::CtfRegeneration:
            case ItemKind::CtfPortableHev:
            case ItemKind::CtfLongJump:
            case ItemKind::CtfBackpack:
            case ItemKind::CtfAccelerator:
            {
                // Capture the Flag's: one at a time, kept until death (what
                // each does: HlNetGame.hpp, netPowerupTick).
                if (powerupCarried(player) != 0)
                    return false;
                const int which = item - static_cast<int>(ItemKind::CtfRegeneration) + 1;
                ars->haveOf = static_cast<std::uint16_t>(ars->haveOf | which << kArsenalOfPowerupShift);
                if (which == kPowerupLongJump)
                    ars->have |= kArsenalLongJump;
                return true;
            }
#endif
#if HLDS_WITH(HUNGER)
            // They Hunger's, by its game's amounts: a new gun comes with its
            // clip full and the rest of what it gives carried; another is
            // all it gives, carried.
            case ItemKind::Shovel:
                return later(kWeaponShovel);
            case ItemKind::Spanner:
                return later(kWeaponSpanner);
            case ItemKind::Ap9:
                if (later(kWeaponAp9))
                {
                    ars->of[kThAp9Clip] = 40;
                    add(ars->of[kThAp9], 40, kArsenalThMost[kThAp9]);
                    return true;
                }
                return add(ars->of[kThAp9], 80, kArsenalThMost[kThAp9]);
            case ItemKind::Ap9Clip:
                return add(ars->of[kThAp9], 40, kArsenalThMost[kThAp9]);
            case ItemKind::Taurus:
                if (later(kWeaponTaurus))
                {
                    ars->of[kThTaurusClip] = 10;
                    add(ars->of[kThTaurus], 10, kArsenalThMost[kThTaurus]);
                    return true;
                }
                return add(ars->of[kThTaurus], 20, kArsenalThMost[kThTaurus]);
            case ItemKind::TaurusClip:
                return add(ars->of[kThTaurus], 10, kArsenalThMost[kThTaurus]);
            case ItemKind::Hkg36:
            case ItemKind::Einar1:
            {
                // (The two rifles take the same rounds, five in each.)
                const bool hk = static_cast<ItemKind>(item) == ItemKind::Hkg36;
                if (later(hk ? kWeaponHkg36 : kWeaponEinar1))
                {
                    ars->of[hk ? kThHkg36Clip : kThEinar1Clip] = 5;
                    return true;
                }
                return add(ars->of[kThRifle], 5, kArsenalThMost[kThRifle]);
            }
            case ItemKind::RifleRounds:
                return add(ars->of[kThRifle], 5, kArsenalThMost[kThRifle]);
            case ItemKind::Medkit:
            {
                const bool fresh = later(kWeaponMedkit);
                return add(ars->of[kThMedkit], 8, kArsenalThMost[kThMedkit]) || fresh;
            }
            case ItemKind::Chaingun:
                // (It takes the 9 mm, a hundred to its belt.)
                if (later(kWeaponHornetgun))
                {
                    ars->of[kThChaingunClip] = 100;
                    return true;
                }
                return add(inv.ammo9mm, 100, 250);
            case ItemKind::Flamethrower:
            {
                const bool fresh = later(kWeaponEgon);
                return add(ars->uranium, 25, 100) || fresh;
            }
            case ItemKind::Gas:
                return add(ars->uranium, 25, 100);
            case ItemKind::SilencedGlock:
                // The pistol as the map set it down, its silencer on: taken
                // new, it is on still.
                if (weapon(kWeaponGlock))
                {
                    inv.clipGlock = 17;
                    ars->haveOf = static_cast<std::uint16_t>(ars->haveOf | kArsenalThSilencer);
                    return true;
                }
                return add(inv.ammo9mm, 17, 250);
#endif
            case ItemKind::Crossbow:
                // A new one comes loaded; another is its bolts.
                if (later(kWeaponCrossbow))
                {
                    ars->boltsClip = 5;
                    return true;
                }
                return add(ars->bolts, 5, 50);
            case ItemKind::Bolts:
                return add(ars->bolts, 5, 50);
            case ItemKind::Satchel:
            case ItemKind::Tripmine:
            case ItemKind::Snark:
            {
                const bool satchel = static_cast<ItemKind>(item) == ItemKind::Satchel;
                const bool snark = static_cast<ItemKind>(item) == ItemKind::Snark;
                std::int16_t &count = satchel ? ars->satchels : (snark ? ars->snarks : ars->tripmines);
                if (!add(count, snark ? 5 : 1, snark ? 15 : 5))
                    return false;
                const std::uint8_t which = satchel ? kWeaponSatchel : (snark ? kWeaponSnark : kWeaponTripmine);
                if (!hasWeapon(player, which))
                {
                    giveWeapon(player, which);
                    got |= kGotWeapon;
                }
                return true;
            }
            // The last four, by the game's single-player amounts: the RPG
            // comes with its rocket in it; a box of rockets is one more.
            case ItemKind::Rpg:
                if (later(kWeaponRpg))
                {
                    ars->have = static_cast<std::uint16_t>(ars->have | kArsenalRpgLoaded);
                    return true;
                }
                return add(ars->rockets, 1, 5);
            case ItemKind::RpgClip:
                return add(ars->rockets, 1, 5);
            case ItemKind::Gauss:
            case ItemKind::Egon:
            {
                const std::uint8_t which = static_cast<ItemKind>(item) == ItemKind::Gauss ? kWeaponGauss : kWeaponEgon;
                if (later(which))
                {
                    add(ars->uranium, 20, 100);
                    return true;
                }
                return add(ars->uranium, 20, 100);
            }
            case ItemKind::GaussClip:
                return add(ars->uranium, 20, 100);
            case ItemKind::Hornetgun:
                // (It grows its own hornets: another is no more of them.)
                if (later(kWeaponHornetgun))
                {
                    ars->hornets = 8;
                    return true;
                }
                return false;
            case ItemKind::Antidote:
                return add(ars->antidotes, 1, 99);
            case ItemKind::Security:
                return add(ars->securityCards, 1, 99);
            case ItemKind::LongJump:
                // (Only for someone in the suit -- one with the HEV in it --
                // and only once.)
                if (!(inv.have & 1) || (ars->have & kArsenalLongJump) || suitNoHev(player))
                    return false;
                ars->have = static_cast<std::uint16_t>(ars->have | kArsenalLongJump);
                suitUpdate(player, kSuitLongJump, 0);
                return true;
            default:
                return false;
            }
        }

        /// What is in a weaponbox (`contents`: "uranium=60 rockets=8", as
        /// the level writes it), all of it at once, each up to what may be
        /// carried; and the grenades, satchels, tripmines, snarks and
        /// penguins in it are their weapons too, as picking those up is.
        /// True if there was anything.
        inline bool weaponboxTake(PlayerState &player, const char *contents, std::uint32_t &got)
        {
            if (contents == nullptr)
                return false;
            Inventory &inv = player.inv;
            Arsenal *ars = player.arsenal;
            bool any = false;
            auto add = [&](std::int16_t &what, int amount, int most)
            {
                if (amount > 0 && what < most)
                    what = static_cast<std::int16_t>(what + amount > most ? most : what + amount);
                any = any || amount > 0;
            };
            auto arm = [&](std::uint8_t which)
            {
                if (!hasWeapon(player, which))
                {
                    giveWeapon(player, which);
                    got |= kGotWeapon;
                }
            };
            for (const char *p = contents; *p != '\0';)
            {
                while (*p == ' ')
                    ++p;
                char key[16];
                int n = 0;
                while (*p != '\0' && *p != '=' && *p != ' ' && n < 15)
                    key[n++] = *p++;
                key[n] = '\0';
                int amount = 0;
                if (*p == '=')
                {
                    ++p;
                    while (*p >= '0' && *p <= '9')
                        amount = amount * 10 + (*p++ - '0');
                }
                while (*p != '\0' && *p != ' ')
                    ++p;
                if (amount <= 0)
                    continue;
                if (std::strcmp(key, "9mm") == 0)
                    add(inv.ammo9mm, amount, 250);
                else if (std::strcmp(key, "357") == 0)
                    add(inv.ammo357, amount, 36);
                else if (std::strcmp(key, "buckshot") == 0)
                    add(inv.ammoBuck, amount, 125);
                else if (std::strcmp(key, "argrenades") == 0)
                    add(inv.ammoAr, amount, 10);
                else if (std::strcmp(key, "grenades") == 0)
                {
                    add(inv.grenades, amount, 10);
                    arm(kWeaponGrenade);
                }
                else if (ars == nullptr)
                    continue;
                else if (std::strcmp(key, "bolts") == 0)
                    add(ars->bolts, amount, 50);
                else if (std::strcmp(key, "rockets") == 0)
                    add(ars->rockets, amount, 5);
                else if (std::strcmp(key, "uranium") == 0)
                    add(ars->uranium, amount, 100);
                else if (std::strcmp(key, "satchels") == 0)
                {
                    add(ars->satchels, amount, 5);
                    arm(kWeaponSatchel);
                }
                else if (std::strcmp(key, "tripmines") == 0)
                {
                    add(ars->tripmines, amount, 5);
                    arm(kWeaponTripmine);
                }
                else if (std::strcmp(key, "snarks") == 0)
                {
                    add(ars->snarks, amount, 15);
                    arm(kWeaponSnark);
                }
#if HLDS_WITH(OPFOR)
                // (Opposing Force's: rounds for the M249 and the sniper
                // rifle, spores, the shock roach's charge, penguins.)
                else if (std::strcmp(key, "556") == 0)
                    add(ars->of[kOf556], amount, kArsenalOfMost[kOf556]);
                else if (std::strcmp(key, "762") == 0)
                    add(ars->of[kOf762], amount, kArsenalOfMost[kOf762]);
                else if (std::strcmp(key, "spores") == 0)
                    add(ars->of[kOfSpores], amount, kArsenalOfMost[kOfSpores]);
                else if (std::strcmp(key, "shocks") == 0)
                    add(ars->of[kOfShocks], amount, kArsenalOfMost[kOfShocks]);
                else if (std::strcmp(key, "penguins") == 0)
                {
                    add(ars->of[kOfPenguins], amount, kArsenalOfMost[kOfPenguins]);
                    arm(kWeaponPenguin);
                }
#endif
            }
            return any;
        }

        /// What a weaponbox actor has in it (the level's text for it), or null.
        inline const char *weaponboxContents(const LogicWorld &w, int index)
        {
            if (w.actors == nullptr || w.level == nullptr || w.level->strings == nullptr ||
                index >= w.actors->recordCount || w.actors->records == nullptr)
                return nullptr;
            const std::uint32_t at = w.actors->records[index].item >> kItemStringShift;
            return at < w.level->stringsSize ? w.level->strings + at : nullptr;
        }
        /// An item actor taken: a weaponbox by what is in it, anything else by
        /// its kind.
        inline bool itemTakeAt(const LogicWorld &w, PlayerState &player, int index, std::uint32_t &got)
        {
            const ActorState &actor = w.actors->states[index];
            if (actor.item == static_cast<std::uint8_t>(ItemKind::Weaponbox))
                return weaponboxTake(player, weaponboxContents(w, index), got);
#if HLDS_WITH(HUNGER)
            if (actor.item == static_cast<std::uint8_t>(ItemKind::Suit) && activeGame == kGameHunger)
            {
                if (!itemTake(player, actor.item, got, skillOf(w)))
                    return false;
                const bool noHev = w.actors->records != nullptr && index < w.actors->recordCount &&
                                   (w.actors->records[index].item & kItemSuitNoHev) != 0;
                suitTaken(player, noHev);
                return true;
            }
#endif
            return itemTake(player, actor.item, got, skillOf(w));
        }

        // --------------------------------------------- makers and chargers

#if HLDS_WITH(DECAY)
        inline constexpr int kMonsterVolumes = 32;
        HL_FULL_APART int monsterVolumesOf(const LogicWorld &w, std::int16_t *out);
        HL_FULL_APART void monsterVolumes(LogicWorld &w, PlayerState &player, const std::int16_t *volumes, int count,
                                          int index, const fx *from);
#endif
        inline void makerTick(LogicWorld &w, PlayerState &player, int index, int ms)
        {
            const LogicRecord &record = w.records[index];
            LogicState &state = w.states[index];
            ActorWorld &a = *w.actors;
            // Its children who have fallen fade away (ShouldFadeOnDeath: one
            // that came from a spawner does), and their places are free once
            // they are gone.
            const int count = makerPlaces(record);
            for (int n = 0; n < count; ++n)
            {
                const int child = makerPlace(record, n);
                if (child < a.count && a.states[child].active && a.states[child].ai == kAiDead)
                    corpseFadeStart(a.states[child]);
            }
            if (state.dead)
                return;
            bool make = false;
            if (record.flags & kLogicToggle)
            {
                make = state.phase > 0;
            }
            else if (state.running)
            {
                state.speed -= ms;
                make = state.speed <= 0;
            }
            if (!make)
                return;
            // A place of its own that is free: never used, or whose last
            // tenant is dead and has lain a while.
            int slot = -1;
            // (A maker of an item: c2a1's ammo in a crate, of3a2's displacer.
            // Not on a DS sent the game: no map of a match has one.)
            const bool made = fullGuest() && count > 0 && makerPlace(record, 0) < a.recordCount &&
                              a.records[makerPlace(record, 0)].kind == static_cast<std::uint8_t>(ActorKind::Item);
            for (int n = 0; n < count; ++n)
            {
                const int place = makerPlace(record, n);
                if (place >= a.recordCount)
                    continue;
                const ActorState &there = a.states[place];
                if (there.active && there.ai != kAiDead)
                    continue;
                // (An item made is never one of its children that died: the
                // game counts it alive for good, taken or not.)
                if (!there.active && made && !(there.flags & kActorDormant))
                    continue;
                if (!there.active)
                {
                    slot = place;
                    break;
                }
                // (A body still fading: its place, if no other is free --
                // the game makes the next while the last is going.)
                if (slot < 0 && there.ai == kAiDead)
                    slot = place;
            }
            if (slot < 0)
            {
                // All of its children are about: it waits for one to die.
                state.speed = 500;
                return;
            }
            // Not on top of the player -- nor of anyone in the column under
            // it, down to the floor (MakeMonster: "don't build a stack of
            // monsters", 34 out each way).
            const ActorRecord &born = a.records[slot];
            const MonsterKind &kind = monsterKind(born.kind);
            if (touchesPlayer(player, born.origin, kind.half + fxFromInt(8), kind.height))
            {
                state.speed = 500;
                return;
            }
            {
                const fx down[3] = {born.origin[0], born.origin[1], born.origin[2] - fxFromInt(2048)};
                const Shot floor = traceShot(*w.world, born.origin, down);
                const fx ground = born.origin[2] -
                                  static_cast<fx>((static_cast<std::int64_t>(fxFromInt(2048)) * floor.fraction) >> kFractionShift);
                const fx lo[3] = {born.origin[0] - fxFromInt(34), born.origin[1] - fxFromInt(34), ground};
                const fx hi[3] = {born.origin[0] + fxFromInt(34), born.origin[1] + fxFromInt(34), born.origin[2]};
                bool stacked = playerTouchesBox(player, lo, hi, 0);
                for (int n = 0; n < a.count && !stacked; ++n)
                {
                    const ActorState &other = a.states[n];
                    if (!other.active || !isMonster(other.kind))
                        continue;
                    fx olo[3], ohi[3];
                    targetBox(other, olo, ohi);
                    stacked = ohi[0] >= lo[0] && olo[0] <= hi[0] && ohi[1] >= lo[1] && olo[1] <= hi[1] &&
                              ohi[2] >= lo[2] && olo[2] <= hi[2];
                }
                if (stacked)
                {
                    state.speed = 500;
                    return;
                }
            }
            actorSetup(a, slot, born, *w.world);
            a.states[slot].flags &= static_cast<std::uint8_t>(~kActorDormant);
            if (made)
            {
                // (Tossed from where the maker is, as the game drops what it
                // spawns: down to whatever is under it, however far.)
                for (int k = 0; k < 3; ++k)
                    a.states[slot].pos[k] = born.origin[k];
                pointToFloor(*w.world, a.states[slot].pos, fxFromInt(2048));
            }
            aiForget(a, slot); // (a new monster in the old one's place: it thinks afresh)
            actorPlaceBox(a, slot);
#if HLDS_WITH(DECAY)
            // (It comes a little over the floor and falls to it: so it touches
            // what it falls in, though it then stands still. The slave beamed
            // onto the platform over dy_hazard's range brings it down.)
            if (activeGame == kGameDecay && !made)
            {
                std::int16_t volumes[kMonsterVolumes];
                const fx *at = a.states[slot].pos;
                const fx from[3] = {at[0], at[1], at[2] + kFxOne};
                monsterVolumes(w, player, volumes, monsterVolumesOf(w, volumes), slot, from);
            }
#endif
            if (state.phase > 0)
                --state.phase;
            state.speed = record.waitMs > 0 ? record.waitMs : 1000;
            ++state.bits;
            // (At once: a maker's "delay" is the time between two, not one
            // before what it fires.)
            logicFire(w, player, logicTargetOf(w, index), index, kUseToggle, 0);
            if (record.extra[2] != 0 && state.bits >= record.extra[2])
                state.dead = true;
        }

        // A wall charger (CWallHealth, healthkit.cpp; CRecharge, h_battery.cpp),
        // used each frame USE is held on it. Its state: `bits` how much it
        // has given; `phase` the game's m_iOn (0 off, 1 its first sound
        // heard, 2 its loop going round); `hurt` the ms until its next
        // sound may be (m_flSoundTime); `speed` the ms until its next point
        // (m_flNextCharge); `travel[0]` the ms until it is off, if it is
        // not used again (its Off think, a quarter of a second on).
        inline void chargerSound(LogicWorld &w, int index, std::uint16_t sound, std::uint8_t flags)
        {
            const LogicRecord &record = w.records[index];
            fx mins[3], maxs[3];
            if (w.heard == nullptr || !usableBox(w, record, mins, maxs))
                return;
            const fx at[3] = {(mins[0] + maxs[0]) / 2, (mins[1] + maxs[1]) / 2, (mins[2] + maxs[2]) / 2};
            // (The suit's at 0.85 of the health's: h_battery.cpp's.)
            const int volume = record.kind == static_cast<std::uint8_t>(LogicKind::SuitCharger) ? 108 : 127;
            w.heard->add(sound, at, volume, kRadiusLarge, flags, 100, static_cast<std::uint16_t>(index));
        }

        /// Off: its loop stopped, ready to start again (Off()).
        inline void chargerOff(LogicWorld &w, int index)
        {
            LogicState &state = w.states[index];
            if (state.phase > 1 && w.heard != nullptr)
                w.heard->add(kNoSound, nullptr, 0, 0, kSoundLoopOff, 100, static_cast<std::uint16_t>(index));
            state.phase = 0;
            state.running = false;
        }

        inline void chargerUse(LogicWorld &w, PlayerState &player, int index)
        {
            const LogicRecord &record = w.records[index];
            LogicState &state = w.states[index];
            const bool suit = record.kind == static_cast<std::uint8_t>(LogicKind::SuitCharger);
            const LogicSound none = {kNoSound, kNoSound, kNoSound, kNoSound, kNoSound, kNoSound};
            const LogicSound &sounds = w.sounds != nullptr ? w.sounds[index] : none;
            // Empty, or a player without the suit (either kind wants it, and
            // They Hunger's with no HEV in it will not do): its refusal, no
            // more often than it takes to be heard.
            const bool empty = static_cast<int>(state.bits) >= chargerCapacity(w, record);
            if (empty && state.running)
                chargerOff(w, index);
            if (empty || !(player.inv.have & kHaveSuit) || suitNoHev(player))
            {
                if (state.hurt <= 0)
                {
                    state.hurt = 620;
                    chargerSound(w, index, sounds.locked, 0);
                }
                return;
            }
            // Someone with no room for it: nothing, not a sound -- and, one
            // just filled, its loop stops.
            if (suit ? player.inv.armor >= 100 : player.health >= 100)
            {
                if (state.running)
                    chargerOff(w, index);
                return;
            }
            state.running = true;
            state.travel[0] = 250;
            if (state.speed > 0)
                return;
            // On: its first sound; then, still held when that is done, its
            // loop.
            if (state.phase == 0)
            {
                state.phase = 1;
                if (sounds.unlocked != kNoSound)
                    chargerSound(w, index, sounds.unlocked, 0);
                else if (w.heard != nullptr) // (a map cooked before it had its own)
                    w.heard->add(CommonSound::Charge, nullptr, 127);
                state.hurt = 560;
            }
            // A point.
            if (suit)
                player.inv.armor = static_cast<std::int16_t>(player.inv.armor + 1);
            else
                ++player.health;
            ++state.bits;
            state.speed = 100;
            // The point that fills them: it is off there and then, its loop
            // with it (not a frame on, or when its quarter second is up).
            if (suit ? player.inv.armor >= 100 : player.health >= 100)
            {
                chargerOff(w, index);
                return;
            }
            if (state.phase == 1 && state.hurt <= 0)
            {
                state.phase = 2;
                chargerSound(w, index, sounds.move, kSoundLoopOn);
            }
        }

        inline void chargerTick(LogicWorld &w, [[maybe_unused]] PlayerState &player, int index, int ms)
        {
            LogicState &state = w.states[index];
#if HLDS_WITH(DECAY)
            if (gameHasUnits(activeGame))
                units::chargerShow(w, player, index, ms);
#elif HLDS_WITH(UNITS)
            if (expansionHooks.chargerShow != nullptr)
                expansionHooks.chargerShow(w, player, index, ms);
#endif
            // (Its clocks run down whether or not it is on: a refusal is
            // timed as much as a charge.)
            if (state.hurt > -1000)
                state.hurt -= ms;
            if (state.speed > -1000)
                state.speed -= ms;
            if (state.running && (state.travel[0] -= ms) <= 0)
                chargerOff(w, index);
        }
    } // namespace detail

    namespace detail
    {
        /// How far along a tripmine's beam from `from` to `end` (Q30) the first
        /// thing is: the world and what moves in it, the player, anyone who
        /// fights or is one of the people. (`skip`: an actor not to count, the
        /// mine itself.)
        inline std::int32_t beamReach(const LogicWorld &w, const PlayerState &player, const fx *from, const fx *end,
                                      int skip)
        {
            const ActorWorld &a = *w.actors;
            std::int64_t reach = traceShot(*w.world, from, end).fraction;
            std::int64_t enter;
            if (player.health > 0)
            {
                const fx tall = player.ducked ? kCrouchedFeet : kStandingFeet;
                const fx mins[3] = {player.origin[0] - fxFromInt(16), player.origin[1] - fxFromInt(16),
                                    player.origin[2] - tall};
                const fx maxs[3] = {player.origin[0] + fxFromInt(16), player.origin[1] + fxFromInt(16),
                                    player.origin[2] + tall};
                if (lineEntersBox(from, end, mins, maxs, enter) && enter < reach)
                    reach = enter;
            }
            for (int i = 0; i < a.count; ++i)
            {
                const ActorState &actor = a.states[i];
                // (Anyone at all breaks the beam: a scientist running from
                // the silo's glass, as much as a soldier.)
                if (i == skip || !actor.active || !(fights(actor.kind) || isPerson(actor.kind)) || isMine(actor.kind) ||
                    actor.ai >= kAiDying)
                    continue;
                fx mins[3], maxs[3];
                targetBox(actor, mins, maxs);
                if (lineEntersBox(from, end, mins, maxs, enter) && enter < reach)
                    reach = enter;
            }
            return static_cast<std::int32_t>(reach);
        }

        /// A snark's next bite and how many it has had (Projectile::sprite).
        inline int snarkBites(const Projectile &shot) { return shot.sprite & 0xFF; }
    } // namespace detail

    /// What the core asks of the families (HlLevel.hpp's GameFamily), set by
    /// each as it comes and cleared as it goes: null, not there -- what is
    /// theirs then does nothing (none of it is in a map without them).
    struct WeaponState;
    struct FamilyHooks
    {
        /// A soldier on his rope (military: HlMilitary.hpp).
        void (*repelTick)(LogicWorld &, PlayerState &, int index, int ms) = nullptr;
        /// A gargantua's stomp, a big momma's spit (boss).
        void (*stompTick)(LogicWorld &, PlayerState &, Projectile &, int ms) = nullptr;
        void (*mommaSpitTick)(LogicWorld &, PlayerState &, Projectile &, int ms) = nullptr;
#if HLDS_WITH(OPFOR)
        /// Opposing Force's (kShotFirstOpFor on).
        void (*shotTick)(LogicWorld &, PlayerState &, Projectile &, int ms) = nullptr;
        /// One of the people the player USEs -- pressed, or (`held`) each
        /// frame USE is held (opfor: its medic heals while it is). True: it
        /// was theirs, and nothing else is done with it.
        bool (*personUse)(LogicWorld &, PlayerState &, int actor, bool held) = nullptr;
        /// One of its weapons in hand, a tick (opfor: from kWeaponFirstOpFor
        /// on): what weaponsTick says it did (kWeapon*).
        std::uint32_t (*weaponTick)(LogicWorld &, PlayerState &, WeaponState &, const fx *eye, const fx *forward,
                                    const fx *right, const fx *up, bool attack, bool second, bool reload,
                                    int ms) = nullptr;
        /// The steam that keeps the pit worm down used (LogicKind::
        /// PitWormLock: opforboss, HlOpforBoss.hpp).
        void (*lockUse)(LogicWorld &, PlayerState &, int index) = nullptr;
#endif
    };
    inline FamilyHooks familyHooks;

#if HLDS_WITH(DECAY)
    namespace decay
    {
        // (HlDecayWeapons.hpp: its displacer's ball in flight.)
        namespace displacer
        {
            inline void tick(LogicWorld &w, PlayerState &player, Projectile &shot, int ms);
        }
    } // namespace decay
#endif
#if HLDS_WITH(HUNGER)
    namespace hunger
    {
        // (HlHungerWeapons.hpp: its flamethrower's flame in flight.)
        inline void flameTick(LogicWorld &w, PlayerState &player, Projectile &shot, int ms);
    } // namespace hunger
#endif

    namespace detail
    {

        /// A gargantua's stomp, a frame on (CStomp::Think, in the frame's
        /// time rather than tenths of a second): it gathers speed, and its
        /// speed gathers speed; whatever is in its way just ahead is hurt
        /// (the player once); it leaves sparks on the ground where it has
        /// been, and is gone at the wall.
        inline void stompTick(LogicWorld &w, PlayerState &player, Projectile &shot, int ms)
        {
            ActorWorld &a = *w.actors;
            const int stomp = skillOf(w).gargantuaDmgStomp;
            std::int32_t length = shot.leftMs & kStompLengthMask;
            std::int64_t speed = shot.leftMs >> kStompSpeedShift; // (sixteenths)
            const int framerate = shot.sprite & ~kStompHitPlayer;
            // (deltaTime, a quarter of the time: the game's.)
            speed += static_cast<std::int64_t>(framerate) * 16 * ms / 4000;
            const int faster = framerate + 1500 * ms / 4000;
            const fx step = static_cast<fx>((speed * kFxOne * ms) / (16 * 1000));
            // In its way: the head hull's reach ahead of it, 30 up.
            const fx from[3] = {shot.pos[0], shot.pos[1], shot.pos[2] + fxFromInt(30)};
            const fx reach = step + fxFromInt(16);
            const fx to[3] = {from[0] + fxMul(shot.velocity[0], reach), from[1] + fxMul(shot.velocity[1], reach),
                              from[2] + fxMul(shot.velocity[2], reach)};
            std::uint16_t hit = shot.sprite & kStompHitPlayer;
            if (!hit && player.health > 0)
            {
                const fx tall = player.ducked ? kCrouchedFeet : kStandingFeet;
                const fx lo[3] = {player.origin[0] - fxFromInt(32), player.origin[1] - fxFromInt(32), player.origin[2] - tall - fxFromInt(18)};
                const fx hi[3] = {player.origin[0] + fxFromInt(32), player.origin[1] + fxFromInt(32), player.origin[2] + tall + fxFromInt(18)};
                std::int64_t enter = 0;
                if (lineEntersBox(from, to, lo, hi, enter))
                {
                    playerHurt(player, stomp, shot.pos, kDmgSonic);
                    a.got |= kGotHurt;
                    hit = kStompHitPlayer;
                }
            }
            for (int i = 0; i < a.count; ++i)
            {
                const ActorState &other = a.states[i];
                if (!other.active || other.ai >= kAiDying || !canBeHurt(other.kind) ||
                    other.kind == static_cast<std::uint8_t>(ActorKind::Gargantua))
                    continue;
                fx lo[3], hi[3];
                targetBox(other, lo, hi);
                std::int64_t enter = 0;
                if (lineEntersBox(from, to, lo, hi, enter))
                    monsterHurt(w, i, stomp, false, kHitGeneric, kDmgSonic, kAiNone, shot.pos);
            }
            // On, and the sparks it leaves on the ground under it (two each
            // fortieth of a second in the game's; here one each 32 units it
            // goes, which is as many as there is room for).
            for (int k = 0; k < 3; ++k)
                shot.pos[k] += fxMul(shot.velocity[k], step);
            const std::int32_t was = length;
            length -= fxToInt(step) > 0 ? fxToInt(step) : 0;
            if (was / 32 != length / 32)
            {
                const fx down[3] = {shot.pos[0], shot.pos[1], shot.pos[2] - fxFromInt(500)};
                const Shot ground = traceShot(*w.world, shot.pos, down);
                fx spark[3];
                for (int k = 0; k < 3; ++k)
                    spark[k] = shot.pos[k] + static_cast<fx>((static_cast<std::int64_t>(down[k] - shot.pos[k]) * ground.fraction) >> kFractionShift);
                effectAdd(a, kEffectBurst, spark, nullptr, 24, 300);
            }
            if (length <= 0)
            {
                shot.active = false;
                return;
            }
            const std::int64_t most = (std::int64_t(1) << (31 - kStompSpeedShift)) - 1;
            shot.leftMs = static_cast<std::int32_t>(((speed > most ? most : speed) << kStompSpeedShift) | length);
            shot.sprite = static_cast<std::uint16_t>((faster > 0x7FFF ? 0x7FFF : faster) | hit);
        }

        /// Big momma's mortar (CBMortar), a frame on: thrown, it falls; where
        /// it meets the world, the player or anyone, it bursts, its acid
        /// hurting all about (sk_bigmomma_dmg_blast, _radius_blast).
        inline void mommaSpitTick(LogicWorld &w, PlayerState &player, Projectile &shot, int ms)
        {
            ActorWorld &a = *w.actors;
            shot.leftMs -= ms;
            shot.velocity[2] -= fxTimesMs(gravityOf(player), ms);
            fx to[3];
            for (int i = 0; i < 3; ++i)
                to[i] = shot.pos[i] + fxTimesMs(shot.velocity[i], ms);
            const Shot line = traceShot(*w.world, shot.pos, to);
            std::int64_t reach = line.fraction;
            bool met = line.fraction < kFractionOne;
            if (player.health > 0)
            {
                const fx tall = player.ducked ? kCrouchedFeet : kStandingFeet;
                const fx lo[3] = {player.origin[0] - fxFromInt(16), player.origin[1] - fxFromInt(16), player.origin[2] - tall};
                const fx hi[3] = {player.origin[0] + fxFromInt(16), player.origin[1] + fxFromInt(16), player.origin[2] + tall};
                std::int64_t enter;
                if (lineEntersBox(shot.pos, to, lo, hi, enter) && enter < reach)
                {
                    reach = enter;
                    met = true;
                }
            }
            for (int i = 0; i < a.count; ++i)
            {
                const ActorState &actor = a.states[i];
                if (!actor.active || actor.ai >= kAiDying || !canBeHurt(actor.kind) ||
                    actor.kind == static_cast<std::uint8_t>(ActorKind::BigMomma) ||
                    actor.kind == static_cast<std::uint8_t>(ActorKind::BabyCrab))
                    continue;
                fx lo[3], hi[3];
                targetBox(actor, lo, hi);
                std::int64_t enter;
                if (lineEntersBox(shot.pos, to, lo, hi, enter) && enter < reach)
                {
                    reach = enter;
                    met = true;
                }
            }
            for (int i = 0; i < 3; ++i)
                shot.pos[i] += static_cast<fx>((static_cast<std::int64_t>(to[i] - shot.pos[i]) * reach) >> kFractionShift);
            if (!met && shot.leftMs > 0)
                return;
            shot.active = false;
            effectAdd(a, kEffectSplat, shot.pos, nullptr, 48, 500);
            if (w.heard != nullptr)
                w.heard->add(CommonSound::SpitHit, shot.pos, 127, kRadiusLarge, 90 + static_cast<int>(chance(a) % 21));
            radiusDamage(w, player, shot.pos, skillOf(w).bigmommaDmgBlast, skillOf(w).bigmommaRadiusBlast, -1, kDmgAcid, kAiNone);
        }

        /// How a thrown thing (the game's MOVETYPE_BOUNCE) takes meeting
        /// something: `overbounce` (Q12, the game's 2 - friction) of what it
        /// had going into it is taken off -- a little more than all of it,
        /// so it comes back off with that little -- and on a floor it rolls,
        /// keeping `keepPerMs` (Q30) of its speed a millisecond. (The game
        /// takes a fixed part each of its frames, at a hundred a second;
        /// here it is by the time gone, whatever the frame rate.)
        struct Toss
        {
            fx overbounce;
            std::uint32_t keepPerMs;
        };
        inline constexpr Toss kTossGrenade = {4915, 1050047315}; // friction 0.8; 0.8 a frame
        inline constexpr Toss kTossSatchel = {4915, 1068248349}; // friction 0.8; 0.95 a frame
        inline constexpr Toss kTossGib = {5939, 1062488213};     // friction 0.55; 0.9 a frame

        inline constexpr int kTossBounced = 0, kTossRolling = 1, kTossResting = 2;

        /// `velocity` after meeting `t` in a frame of `ms` under `gravity`:
        /// bounced off it, rolling on it, or at rest -- under 30 a second on
        /// a floor, which stops it dead.
        inline int tossBounce(fx *velocity, const Trace &t, const Toss &toss, int ms, fx gravity)
        {
            std::int64_t into = 0;
            for (int i = 0; i < 3; ++i)
                into += static_cast<std::int64_t>(velocity[i]) * t.normal[i];
            const std::int64_t backoff = ((into >> kNormalShift) * toss.overbounce) >> 12;
            for (int i = 0; i < 3; ++i)
                velocity[i] -= static_cast<fx>((backoff * t.normal[i]) >> kNormalShift);
            if (t.normal[2] <= kNormalOne / 10 * 7)
                return kTossBounced;
            // (Coming off it slower than this frame's gravity would bring it
            // back: it has not left the floor. 67109 / 2^26: a thousandth.)
            if (velocity[2] >= static_cast<fx>((static_cast<std::int64_t>(gravity) * ms * 67109) >> 26))
                return kTossBounced;
            velocity[2] = 0;
            std::uint64_t keep = 1u << 30, step = toss.keepPerMs;
            for (int n = ms > 0 ? ms : 0; n != 0; n >>= 1)
            {
                if (n & 1)
                    keep = (keep * step) >> 30;
                step = (step * step) >> 30;
            }
            std::int64_t speed2 = 0;
            for (int i = 0; i < 2; ++i)
            {
                velocity[i] = static_cast<fx>((static_cast<std::int64_t>(velocity[i]) * static_cast<std::int64_t>(keep)) >> 30);
                speed2 += static_cast<std::int64_t>(velocity[i]) * velocity[i];
            }
            if (speed2 < static_cast<std::int64_t>(900) << (2 * kFxShift))
            {
                velocity[0] = velocity[1] = 0;
                return kTossResting;
            }
            return kTossRolling;
        }

        /// ... and the rest of its frame, after meeting `t` part of the way:
        /// on along where it now goes, nine tenths of what time is left (as
        /// the game's toss does), so it does not stick where it touched --
        /// which would make how far it rolls depend on the frame rate.
        /// `point`: it moves as a point (traceToss), not a crouched person.
        inline void tossOn(const MoveWorld &world, const Trace &t, const fx *velocity, int ms, fx *at, bool point = false)
        {
            const std::int64_t left = (static_cast<std::int64_t>(kFractionOne - t.fraction) * 58982) >> 16; // (0.9)
            fx to[3];
            for (int i = 0; i < 3; ++i)
            {
                at[i] = t.endPos[i];
                const std::int64_t move = (static_cast<std::int64_t>(velocity[i]) * ms * 67109) >> 26; // (/ 1000)
                to[i] = at[i] + static_cast<fx>((move * left) >> kFractionShift);
            }
            if (to[0] == at[0] && to[1] == at[1] && to[2] == at[2])
                return;
            const Trace on = point ? traceToss(world, at, to) : traceAll(world, true, at, to);
            if (on.startSolid)
                return;
            for (int i = 0; i < 3; ++i)
                at[i] = on.endPos[i];
        }

        /// A lit rocket's think, ten a second (CRpgRocket::FollowThink): it
        /// turns to the laser's dot, if it can all but see it and it is
        /// ahead (`steered`: the player's), else keeps the way it goes; and
        /// for its first second after it was lit takes a fifth of what it
        /// had and four fifths of its speed and 400 more that way, at most
        /// 2000 (300 under water) -- after that, the same less a little,
        /// and it goes off once slower than 1500 out of the water.
        inline void rocketThink(LogicWorld &w, Projectile &shot, bool steered)
        {
            const fx speed = fxLength(shot.velocity);
            fx target[3] = {0, 0, 0};
            for (int i = 0; i < 3 && speed > 0; ++i)
                target[i] = static_cast<fx>((static_cast<std::int64_t>(shot.velocity[i]) << kFxShift) / speed);
            const LogicWorld::LaserSpot &spot = w.laser.value;
            if (steered && spot.on && traceShot(*w.world, shot.pos, spot.at).fraction >= kFractionOne / 10 * 9)
            {
                const fx d[3] = {spot.at[0] - shot.pos[0], spot.at[1] - shot.pos[1], spot.at[2] - shot.pos[2]};
                const fx far = fxLength(d);
                if (far > 0)
                {
                    fx dir[3];
                    std::int64_t dot = 0;
                    for (int i = 0; i < 3; ++i)
                    {
                        dir[i] = static_cast<fx>((static_cast<std::int64_t>(d[i]) << kFxShift) / far);
                        dot += static_cast<std::int64_t>(dir[i]) * target[i];
                    }
                    dot >>= kFxShift;
                    // (Ahead, and off its way by less than the game's 4096.)
                    if (dot > 0 && ((static_cast<std::int64_t>(far) * (kFxOne - dot)) >> kFxShift) < fxFromInt(4096))
                    {
                        for (int i = 0; i < 3; ++i)
                            target[i] = dir[i];
                    }
                }
            }
            const bool under = isLiquid(pointContents(*w.world, shot.pos));
            const int lit = 30000 - 400 - shot.leftMs; // (ms since it was lit)
            const fx push = lit < 1000 ? fxMul(speed, 3277) + fxFromInt(400) : fxMul(speed, 3269); // (0.8, 0.798)
            for (int i = 0; i < 3; ++i)
                shot.velocity[i] = fxMul(shot.velocity[i], 819) + fxMul(target[i], push); // (0.2)
            const fx now = fxLength(shot.velocity);
            if (lit < 1000)
            {
                const fx most = fxFromInt(under ? 300 : 2000);
                for (int i = 0; i < 3 && now > most; ++i)
                    shot.velocity[i] = static_cast<fx>((static_cast<std::int64_t>(shot.velocity[i]) * most) / now);
            }
            else if (!under && now < fxFromInt(1500))
                shot.leftMs = 0; // (off where it is)
        }

        /// A piece of something broken, made of `material`, heard landing
        /// at `at` (its client's, one landing in six): of what it was, at
        /// 0.8 -- less as it comes down slower than 450 -- and now and then
        /// at 95 to 105. Its chances from how it was turned (`spin`).
        [[gnu::noinline]] inline void shardHeard(LogicWorld &w, int material, const fx *at, fx speed, std::uint32_t spin)
        {
            if (w.heard == nullptr || w.actors == nullptr || material < 0)
                return;
            CommonSound first = CommonSound::Count;
            int count = 0;
            shardSounds(static_cast<std::uint32_t>(material), first, count);
            const std::uint32_t roll = spin * 0x9E3779B1u ^ w.actors->seed;
            const CommonSound sound =
                static_cast<CommonSound>(static_cast<int>(first) + static_cast<int>((((roll >> 8) & 0xFFu) * count) >> 8));
            const int fast = fxToInt(speed);
            if (count > 0 && commonThere(w, sound))
                w.heard->add(static_cast<std::uint16_t>(sound), at, fast >= 450 ? 102 : 102 * fast / 450, kRadiusLarge, 0,
                             ((roll >> 16) & 3) == 0 ? 95 + static_cast<int>((((roll >> 18) & 0xFFu) * 11) >> 8) : 100);
        }

        inline void projectilesTick(LogicWorld &w, PlayerState &player, int ms)
        {
            ActorWorld &a = *w.actors;
            for (Effect &effect : a.effects)
            {
                if (effect.kind == 0)
                    continue;
                effect.leftMs = static_cast<std::int16_t>(effect.leftMs - ms);
                if (effect.leftMs <= 0)
                    effect.kind = 0;
            }
            // The pieces of what has come apart: they fall, bounce (losing
            // nearly half their speed each time), turn while they fly, lie
            // where they stop, and are gone when their time is up. (A
            // breakable's are heard as its shards are: one landing in six,
            // one a tick.)
            const Gib *landed = nullptr;
            fx landedSpeed = 0;
            for (Gib &gib : a.gibs)
            {
                if (!gib.active)
                    continue;
                if ((gib.leftMs -= ms) <= 0)
                {
                    gib.active = false;
                    continue;
                }
                if (gib.resting)
                    continue;
                gib.velocity[2] -= fxTimesMs(gravityOf(player), ms);
                fx to[3];
                for (int i = 0; i < 3; ++i)
                    to[i] = gib.pos[i] + fxTimesMs(gib.velocity[i], ms);
                gib.yaw = static_cast<std::uint16_t>(gib.yaw + gib.spin * ms);
                gib.pitch = static_cast<std::uint16_t>(gib.pitch + (gib.spin / 2) * ms);
                // (A point, as the game's gibs are: CGib::Spawn's size of
                // nothing, a break model's pieces.)
                const Trace t = traceToss(*w.world, gib.pos, to);
                if (t.startSolid)
                {
                    // Thrown from inside something (a monster hard against a
                    // wall): moved towards the open a little at a time, and
                    // given up if it never gets there.
                    gib.pos[2] += fxFromInt(4);
                    if (gib.leftMs > 600)
                        gib.leftMs -= 2000;
                    continue;
                }
                if (t.fraction < kFractionOne)
                {
                    if (landed == nullptr && a.breakGibs != nullptr && gib.velocity[2] < -fxFromInt(60) &&
                        ((gib.yaw >> 8) * 6 >> 8) == 0 && breakGibMaterial(a, gib.model) >= 0)
                    {
                        landed = &gib;
                        landedSpeed = gib.velocity[2] < 0 ? -gib.velocity[2] : gib.velocity[2];
                    }
                    const int met = tossBounce(gib.velocity, t, kTossGib, ms, gravityOf(player));
                    tossOn(*w.world, t, gib.velocity, ms, to, true);
                    gib.spin = static_cast<std::int16_t>(gib.spin / 2);
#if HLDS_WITH(OPFOR)
                    const bool alien = static_cast<int>(gib.model) == a.alienGibs ||
                                       static_cast<int>(gib.model) == a.voltigoreGibs.value;
#else
                    const bool alien = static_cast<int>(gib.model) == a.alienGibs;
#endif
                    const bool meat = static_cast<int>(gib.model) == a.humanGibs || alien;
                    // On something flat enough to lie on, and slow: it lies.
                    if (met == kTossResting)
                    {
                        gib.resting = true;
                        gib.pitch = 0;
                        // (Meat, to whatever eats it: CGib::WaitTillLand.)
                        if (meat)
                            aiSound(a, kSoundMeat, gib.pos, 384, 25000);
                    }
                    else if (meat)
                    {
                        // A piece of someone that bounces leaves a stain
                        // under it, one of the six, while it is still in the
                        // air: the game's CGib::BounceGibTouch, from 8 over
                        // it to 16 under. (The game's gives up after five;
                        // ours come to rest sooner.)
                        const std::uint8_t picture = markPick(a, gib.pos, alien ? kDecalAlien : kDecalBlood,
                                                              alien ? kDecalAliens : kDecalBloods, 4);
                        markFloor(a, *w.world, gib.pos, 16, picture, decalHalf(picture), alien ? kMarkAlien : kMarkBlood,
                                  8);
                    }
                }
                for (int i = 0; i < 3; ++i)
                    gib.pos[i] = to[i];
            }
            if (landed != nullptr)
                shardHeard(w, breakGibMaterial(a, landed->model), landed->pos, landedSpeed, landed->yaw);
            for (Projectile &shot : a.shots)
            {
#if HLDS_WITH(DECAY)
                if (a.ai != nullptr && a.ai->guest != nullptr && ((a.ai->guest->theirs >> (&shot - a.shots)) & 1) != 0)
                    continue; // (the host's: shown where it says)
#endif
                if (!shot.active)
                    continue;
                // (Let go this frame: moved by it, but its fuse and thinks
                // counted from the next -- the game's nextthink = time + ...)
                const std::uint32_t bit = 1u << (&shot - a.shots);
                const int timed = a.ai != nullptr && (a.ai->shotsBorn & bit) ? 0 : ms;
                if (a.ai != nullptr)
                    a.ai->shotsBorn &= ~bit;
#if HLDS_WITH(HUNGER)
                // (They Hunger's flame: before Opposing Force's kinds, which
                // the host's program has too.)
                if (shot.kind == kShotFlame)
                {
                    hunger::flameTick(w, player, shot, ms);
                    continue;
                }
#endif
#if HLDS_WITH(DECAY)
                if (shot.kind == kShotDisplacer && activeGame == kGameDecay)
                {
                    decay::displacer::tick(w, player, shot, ms);
                    continue;
                }
#endif
#if HLDS_WITH(OPFOR)
                if (shot.kind == kShotGeneWormSpit || shot.kind == kShotGeneWormPortal)
                    continue; // (the gene worm's own: HlOpforBoss.hpp)
                // (A penguin is the snark's, below.)
                if (shot.kind == kShotStomp || shot.kind == kShotMommaSpit ||
                    (shot.kind >= kShotFirstOpFor && shot.kind != kShotPenguin))
#else
                if (shot.kind == kShotStomp || shot.kind == kShotMommaSpit)
#endif
                {
                    // (The bosses', Opposing Force's: theirs to move. Without
                    // them, none is made.)
                    aiFamiliesReady();
#if HLDS_WITH(OPFOR)
                    auto tick = shot.kind == kShotStomp       ? familyHooks.stompTick
                                : shot.kind == kShotMommaSpit ? familyHooks.mommaSpitTick
                                                              : familyHooks.shotTick;
#else
                    auto tick = shot.kind == kShotStomp ? familyHooks.stompTick : familyHooks.mommaSpitTick;
#endif
                    if (tick != nullptr)
                        tick(w, player, shot, ms);
                    else
                        shot.active = false;
                    continue;
                }
                if (shot.kind == kShotNihilZap || shot.kind == kShotNihilPortal || shot.kind == kShotNihilGreen)
                    continue; // (the nihilanth's own: HlAliens.hpp)
                // (An armed mine keeps its beam's length there, not a time.)
                if (!(shot.kind == kShotMine && shot.sprite == 1))
                    shot.leftMs -= timed;
                const bool gib = shot.kind == kShotGib;
                if (shot.kind == kShotBolt)
                {
                    // In a wall: there a while, and then gone.
                    if (shot.sprite == 1)
                    {
                        if (shot.leftMs <= 0)
                            shot.active = false;
                        continue;
                    }
                    fx to[3];
                    for (int i = 0; i < 3; ++i)
                        to[i] = shot.pos[i] + fxTimesMs(shot.velocity[i], ms);
                    const Shot line = traceShot(*w.world, shot.pos, to);
                    std::int64_t reach = line.fraction;
                    int struck = -1;
                    for (int i = 0; i < a.count; ++i)
                    {
                        const ActorState &actor = a.states[i];
                        if (!actor.active || !canBeHurt(actor.kind) || actor.ai >= kAiDying)
                            continue;
                        fx mins[3], maxs[3];
                        targetBox(actor, mins, maxs);
                        std::int64_t enter;
                        if (lineEntersBox(shot.pos, to, mins, maxs, enter) && enter < reach)
                        {
                            reach = enter;
                            struck = i;
                        }
                    }
                    for (int i = 0; i < 3; ++i)
                        shot.pos[i] += static_cast<fx>((static_cast<std::int64_t>(to[i] - shot.pos[i]) * reach) >>
                                                       kFractionShift);
                    if (struck >= 0)
                    {
                        // Into flesh (the game's: never in pieces).
                        shot.active = false;
                        monsterHurt(w, struck, kBoltDamage, false);
                        if (w.heard != nullptr)
                            w.heard->add(CommonSound::XbowHitBody, shot.pos, 127, kRadiusLarge);
                    }
                    else if (line.fraction < kFractionOne && line.mover >= 0)
                    {
                        // Into a brush entity: what breaks takes the blow
                        // as from a round; the bolt stays in none of them
                        // (BoltTouch keeps it in the world alone).
                        shot.active = false;
                        const int taker = blowTaker(w, line.mover);
                        const fx speed = fxLength(shot.velocity);
                        if (taker >= 0 && speed > 0)
                        {
                            for (int i = 0; i < 3; ++i)
                                w.struckFrom[i] =
                                    static_cast<fx>((static_cast<std::int64_t>(shot.velocity[i]) << kFxShift) / speed);
                            logicStrike(w, player, taker, kBoltDamage, kDmgBullet, true);
                        }
                        if (w.heard != nullptr)
                            w.heard->add(CommonSound::XbowHit, shot.pos, 127, kRadiusLarge);
                    }
                    else if (line.fraction < kFractionOne)
                    {
                        // Into the wall, and stays there: 12 back along its
                        // way, its point in it (BoltTouch).
                        const fx speed = fxLength(shot.velocity);
                        for (int i = 0; i < 3 && speed > 0; ++i)
                            shot.pos[i] -= static_cast<fx>((static_cast<std::int64_t>(shot.velocity[i]) * fxFromInt(12)) / speed);
                        shot.sprite = 1;
                        shot.leftMs = 10000;
                        if (w.heard != nullptr)
                            w.heard->add(CommonSound::XbowHit, shot.pos, 127, kRadiusLarge);
                    }
                    else if (shot.leftMs <= 0)
                    {
                        shot.active = false;
                    }
                    continue;
                }
                if (shot.kind == kShotMine)
                {
                    const fx end[3] = {shot.pos[0] + shot.velocity[0] * kMineRange,
                                       shot.pos[1] + shot.velocity[1] * kMineRange,
                                       shot.pos[2] + shot.velocity[2] * kMineRange};
                    if (shot.sprite == 2)
                    {
                        // Set off: it goes a moment after.
                        if (shot.leftMs > 0)
                            continue;
                        shot.active = false;
                        // (Off its wall: DelayDeathThink's line, 8 out to 64
                        // behind it.)
                        fx at[3] = {shot.pos[0], shot.pos[1], shot.pos[2]};
                        const fx out[3] = {shot.pos[0] + shot.velocity[0] * 8, shot.pos[1] + shot.velocity[1] * 8,
                                           shot.pos[2] + shot.velocity[2] * 8};
                        const fx behind[3] = {shot.pos[0] - shot.velocity[0] * 64, shot.pos[1] - shot.velocity[1] * 64,
                                              shot.pos[2] - shot.velocity[2] * 64};
                        fx line[6];
                        blastSpotOn(*w.world, at, out, behind, kMineBlast, line);
                        explodeAt(w, player, at, kMineBlast, true, true, true, grenadeSmoke(kMineBlast), true, shot.pos,
                                  line);
                        grenadeDebris(w, at);
                        continue;
                    }
                    if (shot.sprite == 0)
                    {
                        // Charging: then its beam comes on, as long as it is.
                        if (shot.leftMs > 0)
                            continue;
                        shot.sprite = 1;
                        shot.leftMs = beamReach(w, player, shot.pos, end, -1);
                        if (w.heard != nullptr)
                            w.heard->add(CommonSound::MineActivate, shot.pos, 64, kRadiusLarge, 75);
                        continue;
                    }
                    // Armed: anything across its beam, and it goes -- or its
                    // wall gone from behind it (broken, moved away).
                    const std::int32_t reach = beamReach(w, player, shot.pos, end, -1);
                    const std::int32_t off = reach > shot.leftMs ? reach - shot.leftMs : shot.leftMs - reach;
                    const fx behind[3] = {shot.pos[0] - shot.velocity[0] * 16, shot.pos[1] - shot.velocity[1] * 16,
                                          shot.pos[2] - shot.velocity[2] * 16};
                    if (off > kFractionOne / 1000 || traceShot(*w.world, shot.pos, behind).fraction >= kFractionOne)
                    {
                        shot.sprite = 2;
                        shot.leftMs = 100 + static_cast<int>(chance(a) % 200);
                    }
                    continue;
                }
#if HLDS_WITH(OPFOR)
                // (A penguin hunts and bites as the player's snark does.)
                if (shot.kind == kShotSnark || shot.kind == kShotSnarkFoe || shot.kind == kShotPenguin)
#else
                if (shot.kind == kShotSnark || shot.kind == kShotSnarkFoe)
#endif
                {
                    // (A monstermaker's is after the player and their side
                    // from the first; the player's, after what fights.)
                    const bool foe = shot.kind == kShotSnarkFoe;
                    // Its time is up: it bursts, the harder for each bite.
                    if (shot.leftMs <= 0)
                    {
                        shot.active = false;
#if HLDS_WITH(OPFOR)
                        // A penguin's burst is a hand grenade's, as much
                        // again for each bite, 500 at most (CPenguinGrenade).
                        if (shot.kind == kShotPenguin)
                        {
                            const int bites = snarkBites(shot) < 9 ? snarkBites(shot) : 9;
                            const int more = kGrenadeBlast * (1 + bites);
                            const int damage = more < 500 ? more : 500;
                            effectAdd(a, kEffectSplat, shot.pos, nullptr, 16, 300);
                            const fx was[3] = {shot.pos[0], shot.pos[1], shot.pos[2]};
                            fx line[6];
                            blastSpot(*w.world, shot.pos, shot.velocity, damage, line);
                            explodeAt(w, player, shot.pos, damage, true, true, true, grenadeSmoke(damage), true, was, line);
                            grenadeDebris(w, shot.pos);
                            continue;
                        }
#endif
                        const int damage = kSnarkPop + kSnarkPop * snarkBites(shot);
                        effectAdd(a, kEffectSplat, shot.pos, nullptr, 16, 300);
                        if (w.heard != nullptr)
                        {
                            w.heard->add(CommonSound::SnarkBlast, shot.pos, 127, 2000); // (attn 0.5)
                            // (... and the game's splat with it, high.)
                            w.heard->add(CommonSound::BodySplat, shot.pos, 95, kRadiusLarge, 200);
                        }
                        radiusDamage(w, player, shot.pos, damage, damage * 5 / 2, -1);
                        aiSound(w, kSoundCombat, shot.pos, kSmallExplosionVolume, 3000);
                        continue;
                    }
                    // (Its wait between bites, in hundredths of a second.)
                    int wait = shot.sprite >> 8;
                    wait = wait > ms / 10 ? wait - ms / 10 : 0;
                    // What it is after: the nearest that fights within 512 that
                    // it can see -- in a match, the other players up as well,
                    // as the game's go for any; or, a moment after it was let
                    // go and with nothing else, the player.
                    int target = -1;
                    fx goal[3] = {0, 0, 0};
                    std::int64_t best = static_cast<std::int64_t>(fxFromInt(512)) * fxFromInt(512);
                    for (int i = 0; i < a.count; ++i)
                    {
                        const ActorState &actor = a.states[i];
                        // (Decay's two are on one side.)
                        const bool another = a.shared && activeGame != kGameDecay &&
                                             actor.kind == static_cast<std::uint8_t>(ActorKind::Player);
                        if (!actor.active || actor.ai >= kAiDying ||
                            (another ? foe || !(actor.flags & kActorSolid)
                             : foe   ? !(isPerson(actor.kind) || isGrunt(actor.kind))
                                     : (!fights(actor.kind) || isMine(actor.kind) || isTurret(actor.kind))))
                            continue;
                        // (A player's place is their middle; a monster's, its feet.)
                        const fx rise = another ? 0 : fxFromInt(16);
                        const fx d[3] = {actor.pos[0] - shot.pos[0], actor.pos[1] - shot.pos[1],
                                         actor.pos[2] + rise - shot.pos[2]};
                        const std::int64_t far = static_cast<std::int64_t>(fxLength(d)) * fxLength(d);
                        if (far >= best)
                            continue;
                        const fx at[3] = {actor.pos[0], actor.pos[1], actor.pos[2] + rise};
                        if (traceShot(*w.world, shot.pos, at).fraction < kFractionOne)
                            continue;
                        best = far;
                        target = i;
                        for (int k = 0; k < 3; ++k)
                            goal[k] = at[k];
                    }
                    bool atPlayer = false;
                    if ((target < 0 || foe) && (foe || shot.leftMs < 13500) && player.health > 0 && !unseen(player))
                    {
                        const fx d[3] = {player.origin[0] - shot.pos[0], player.origin[1] - shot.pos[1],
                                         player.origin[2] - shot.pos[2]};
                        const fx length = fxLength(d); // (one root, not two)
                        if (static_cast<std::int64_t>(length) * length < best &&
                            traceShot(*w.world, shot.pos, player.origin).fraction >= kFractionOne)
                        {
                            atPlayer = true;
                            target = -1; // (the nearer of the two)
                            for (int k = 0; k < 3; ++k)
                                goal[k] = player.origin[k];
                        }
                    }
                    // A bite, if it is on what it is after.
                    if (wait == 0 && (target >= 0 || atPlayer))
                    {
                        fx mins[3], maxs[3];
                        bool on = false;
                        if (target >= 0)
                        {
                            // (On it: as near as it can come, its middle being
                            // a crouched hull's half width off what it runs
                            // into, and that the monster's solid box.)
                            targetBox(a.states[target], mins, maxs);
                            for (int k = 0; k < 3; ++k)
                            {
                                mins[k] -= fxFromInt(40);
                                maxs[k] += fxFromInt(40);
                            }
                            on = shot.pos[0] >= mins[0] && shot.pos[0] <= maxs[0] && shot.pos[1] >= mins[1] &&
                                 shot.pos[1] <= maxs[1] && shot.pos[2] >= mins[2] && shot.pos[2] <= maxs[2];
                        }
                        else
                        {
                            on = playerTouchesBox(player, shot.pos, shot.pos, fxFromInt(12));
                        }
                        if (on)
                        {
                            if (target >= 0)
                                monsterHurt(w, target, kSnarkBite, false);
                            else
                            {
                                playerHurt(player, kSnarkBite, shot.pos, kDmgSlash);
                                a.got |= kGotHurt;
                            }
                            if (w.heard != nullptr)
                                w.heard->add(CommonSound::SnarkDeploy, shot.pos, 127, kRadiusLarge);
                            const int bites = snarkBites(shot) < 255 ? snarkBites(shot) + 1 : 255;
                            wait = 50; // (half a second)
                            shot.sprite = static_cast<std::uint16_t>(bites | (wait << 8));
                            for (int k = 0; k < 3; ++k)
                                shot.velocity[k] = -shot.velocity[k] / 3;
                            continue;
                        }
                    }
                    shot.sprite = static_cast<std::uint16_t>(snarkBites(shot) | (wait << 8));
                    // It falls at half the world's pull, and where it lands it
                    // hops at what it is after.
                    shot.velocity[2] -= fxTimesMs(gravityOf(player) / 2, ms);
                    fx to[3];
                    for (int i = 0; i < 3; ++i)
                        to[i] = shot.pos[i] + fxTimesMs(shot.velocity[i], ms);
                    // (A monstermaker's goes as the game's does: a few units
                    // across, a point -- out of the vents a person's box never
                    // fits; the player's, as a crouching person's box.)
                    const Trace t = foe ? detail::pointTrace(*w.world, shot.pos, to) : traceAll(*w.world, true, shot.pos, to);
                    if (!t.startSolid && t.fraction < kFractionOne)
                    {
                        for (int i = 0; i < 3; ++i)
                            to[i] = t.endPos[i];
                        if (t.normal[2] > kNormalOne / 10 * 7 && (target >= 0 || atPlayer))
                        {
                            // The game's hop: what it had, less the faster it
                            // went, and 300 at what it is after.
                            fx dir[3] = {goal[0] - to[0], goal[1] - to[1], goal[2] - to[2]};
                            const fx far = fxLength(dir);
                            const fx speed = fxLength(shot.velocity);
                            const int adjust = static_cast<int>((static_cast<std::int64_t>(fxFromInt(50)) * 1024) /
                                                                (speed + fxFromInt(10)));
                            const int keep = adjust > 1228 ? 1228 : adjust; // (1.2, in 1024ths)
                            for (int i = 0; i < 3; ++i)
                            {
                                const fx unit = far > 0 ? static_cast<fx>((static_cast<std::int64_t>(dir[i]) << kFxShift) / far) : 0;
                                shot.velocity[i] = static_cast<fx>((static_cast<std::int64_t>(shot.velocity[i]) * keep) >> 10) +
                                                   unit * 300;
                            }
                            shot.velocity[2] += fxFromInt(120);
                            // (Heard by the monsters as it hunts: louder with
                            // its squeak, else its scrabbling.)
                            const bool squeaks = (chance(a) & 3) == 0;
                            aiSound(w, kSoundCombat, to, squeaks ? 256 : 100, squeaks ? 250 : 100);
                            if (w.heard != nullptr && squeaks)
                            {
                                // (Higher the nearer its end.)
                                const int pitch = 155 - shot.leftMs * 75 / 15000;
                                const int which = static_cast<int>(chance(a) % 3);
                                w.heard->add(which == 0 ? CommonSound::SnarkHunt1
                                                        : (which == 1 ? CommonSound::SnarkHunt2 : CommonSound::SnarkHunt3),
                                             shot.pos, 127, kRadiusLarge, pitch);
                            }
                        }
                        else
                        {
                            // Off a wall, or with nothing to go for: a bounce.
                            std::int64_t into = 0;
                            for (int i = 0; i < 3; ++i)
                                into += static_cast<std::int64_t>(shot.velocity[i]) * t.normal[i];
                            into >>= kNormalShift;
                            for (int i = 0; i < 3; ++i)
                            {
                                const fx off = static_cast<fx>((into * t.normal[i] * 2) >> kNormalShift);
                                shot.velocity[i] = ((shot.velocity[i] - off) * 2) / 3;
                            }
                        }
                    }
                    for (int i = 0; i < 3; ++i)
                        shot.pos[i] = t.startSolid ? shot.pos[i] : to[i];
                    continue;
                }
                if (shot.kind == kShotRocket || shot.kind == kShotRocketFoe || shot.kind == kShotHornet ||
                    shot.kind == kShotHornetFoe)
                {
                    const bool rocket = shot.kind == kShotRocket || shot.kind == kShotRocketFoe;
                    // (An alien grunt's: always homing, at 600 -- 800 for
                    // the orange kind, `sprite` 2 -- after the player and
                    // their side, never the aliens.)
                    const bool foe = shot.kind == kShotHornetFoe;
                    auto prey = [&](const ActorState &actor)
                    {
                        return actor.active && actor.ai < kAiDying &&
                               (foe ? (isPerson(actor.kind) || isGrunt(actor.kind))
                                    : (fights(actor.kind) && !isTurret(actor.kind) && !isMine(actor.kind)));
                    };
                    // The rocket: a moment at half the world's pull, then lit
                    // -- and faster, up to 2000, along where it goes. (Its
                    // steering is the RPG's, while it is in hand: weaponsTick.)
                    if (rocket)
                    {
                        if (shot.sprite == 0)
                        {
                            shot.velocity[2] -= fxTimesMs(gravityOf(player) / 2, ms);
                            if (shot.leftMs <= 30000 - 400)
                            {
                                shot.sprite = 1;
                                if (w.heard != nullptr)
                                    w.heard->add(CommonSound::RocketFly, shot.pos, 127, 2000); // (attn 0.5)
                            }
                        }
                        // (A think each tenth after the one that lit it: the
                        // clock come down to a tenth this tick, not left one.)
                        else if ((shot.leftMs + timed - 1) / 100 != (shot.leftMs - 1) / 100)
                            rocketThink(w, shot, shot.kind == kShotRocket);
                    }
                    else if (shot.sprite == 0 || foe)
                    {
                        // A homing hornet: after the nearest that fights within
                        // 512 that it can see, at 600; and buzzing.
                        int best = -1;
                        const fx sight = fxFromInt(foe ? 1024 : 512);
                        std::int64_t nearest = static_cast<std::int64_t>(sight) * sight;
                        fx goal[3] = {0, 0, 0};
                        if (foe && player.health > 0 && !unseen(player))
                        {
                            const fx d[3] = {player.origin[0] - shot.pos[0], player.origin[1] - shot.pos[1],
                                             player.origin[2] - shot.pos[2]};
                            const std::int64_t far = static_cast<std::int64_t>(fxLength(d)) * fxLength(d);
                            if (far < nearest && traceShot(*w.world, shot.pos, player.origin).fraction >= kFractionOne)
                            {
                                nearest = far;
                                best = a.count; // (the player)
                                for (int k = 0; k < 3; ++k)
                                    goal[k] = player.origin[k];
                            }
                        }
                        for (int i = 0; i < a.count; ++i)
                        {
                            const ActorState &actor = a.states[i];
                            if (!prey(actor))
                                continue;
                            const fx at[3] = {actor.pos[0], actor.pos[1], actor.pos[2] + fxFromInt(24)};
                            const fx d[3] = {at[0] - shot.pos[0], at[1] - shot.pos[1], at[2] - shot.pos[2]};
                            const std::int64_t far = static_cast<std::int64_t>(fxLength(d)) * fxLength(d);
                            if (far >= nearest || traceShot(*w.world, shot.pos, at).fraction < kFractionOne)
                                continue;
                            nearest = far;
                            best = i;
                            for (int k = 0; k < 3; ++k)
                                goal[k] = at[k];
                        }
                        if (best >= 0)
                        {
                            const fx d[3] = {goal[0] - shot.pos[0], goal[1] - shot.pos[1], goal[2] - shot.pos[2]};
                            const fx far = fxLength(d);
                            // (Turned most of the way a tenth of a second.)
                            const int keep = ms >= 100 ? 0 : 1024 - (ms * 819) / 100;
                            const int speed = foe && shot.sprite == 2 ? 800 : 600;
                            for (int i = 0; far > 0 && i < 3; ++i)
                            {
                                const fx want = static_cast<fx>((static_cast<std::int64_t>(d[i]) * speed) / (far >> kFxShift > 0 ? far >> kFxShift : 1));
                                shot.velocity[i] = static_cast<fx>((static_cast<std::int64_t>(shot.velocity[i]) * keep +
                                                                    static_cast<std::int64_t>(want) * (1024 - keep)) >> 10);
                            }
                        }
                        if (w.heard != nullptr && (chance(a) % 40) == 0)
                            w.heard->add(static_cast<CommonSound>(static_cast<int>(CommonSound::HornetBuzz1) + static_cast<int>(chance(a) % 3)),
                                         shot.pos, 102, kRadiusLarge); // (HORNET_BUZZ_VOLUME)
                    }
                    fx to[3];
                    for (int i = 0; i < 3; ++i)
                        to[i] = shot.pos[i] + fxTimesMs(shot.velocity[i], ms);
                    const Shot line = traceShot(*w.world, shot.pos, to);
                    std::int64_t reach = line.fraction;
                    int struck = -1;
                    for (int i = 0; i < a.count; ++i)
                    {
                        const ActorState &actor = a.states[i];
                        if (!actor.active || !canBeHurt(actor.kind) || actor.ai >= kAiDying ||
                            (foe && !(isPerson(actor.kind) || isGrunt(actor.kind))))
                            continue;
                        fx mins[3], maxs[3];
                        targetBox(actor, mins, maxs);
                        std::int64_t enter;
                        if (lineEntersBox(shot.pos, to, mins, maxs, enter) && enter < reach)
                        {
                            reach = enter;
                            struck = i;
                        }
                    }
                    if (shot.kind == kShotRocketFoe && player.health > 0)
                    {
                        // (A tank's: the player is in its way too.)
                        const fx tall = player.ducked ? kCrouchedFeet : kStandingFeet;
                        const fx lo[3] = {player.origin[0] - fxFromInt(16), player.origin[1] - fxFromInt(16), player.origin[2] - tall};
                        const fx hi[3] = {player.origin[0] + fxFromInt(16), player.origin[1] + fxFromInt(16), player.origin[2] + tall};
                        std::int64_t enter;
                        if (lineEntersBox(shot.pos, to, lo, hi, enter) && enter < reach)
                        {
                            reach = enter;
                            struck = a.count; // (the player: no actor of that number)
                        }
                    }
                    if (foe && player.health > 0 && playerTouchesBox(player, to, to, fxFromInt(4)))
                    {
                        // (The player stung: hornet.cpp's monDmgHornet.)
                        shot.active = false;
                        playerHurt(player, skillOf(w).hornetDmg, shot.pos, kDmgBullet);
                        a.got |= kGotHurt;
                        if (w.heard != nullptr)
                            w.heard->add(static_cast<CommonSound>(static_cast<int>(CommonSound::HornetHit1) + static_cast<int>(chance(a) % 3)),
                                         shot.pos, 127, kRadiusLarge);
                        continue;
                    }
                    for (int i = 0; i < 3; ++i)
                        shot.pos[i] += static_cast<fx>((static_cast<std::int64_t>(to[i] - shot.pos[i]) * reach) >> kFractionShift);
                    const bool met = struck >= 0 || line.fraction < kFractionOne;
                    if (rocket && (met || shot.leftMs <= 0))
                    {
                        // Off, where it met something: 100, to 250 units.
                        shot.active = false;
                        const fx met[3] = {shot.pos[0], shot.pos[1], shot.pos[2]};
                        fx line[6];
                        blastSpot(*w.world, shot.pos, shot.velocity, 100, line);
                        explodeAt(w, player, shot.pos, 100, true, true, true, grenadeSmoke(100), true, met, line);
                        grenadeDebris(w, shot.pos);
                        continue;
                    }
                    if (!rocket && struck >= 0)
                    {
                        // A sting.
                        shot.active = false;
                        monsterHurt(w, struck, foe ? skillOf(w).hornetDmg : 7, false); // (plrDmgHornet: 7 at every level)
                        if (w.heard != nullptr)
                            w.heard->add(static_cast<CommonSound>(static_cast<int>(CommonSound::HornetHit1) + static_cast<int>(chance(a) % 3)),
                                         shot.pos, 127, kRadiusLarge);
                        continue;
                    }
                    if (!rocket && (line.fraction < kFractionOne || shot.leftMs <= 0))
                        shot.active = false; // (into a wall, or its time up)
                    continue;
                }
                if (shot.kind == kShotHeadBall || shot.kind == kShotZapBall)
                {
                    // A controller's (HlAliens.hpp): after the player and
                    // their side -- the nearest, within 1024, that it can see.
                    const bool head = shot.kind == kShotHeadBall;
                    int target = -1; // (a.count: the player)
                    fx goal[3] = {0, 0, 0};
                    std::int64_t nearest = static_cast<std::int64_t>(fxFromInt(1024)) * fxFromInt(1024);
                    if (player.health > 0 && !unseen(player))
                    {
                        const fx d[3] = {player.origin[0] - shot.pos[0], player.origin[1] - shot.pos[1],
                                         player.origin[2] - shot.pos[2]};
                        const std::int64_t far = static_cast<std::int64_t>(fxLength(d)) * fxLength(d);
                        if (far < nearest)
                        {
                            nearest = far;
                            target = a.count;
                            for (int k = 0; k < 3; ++k)
                                goal[k] = player.origin[k];
                        }
                    }
                    for (int i = 0; head && i < a.count; ++i)
                    {
                        const ActorState &actor = a.states[i];
                        if (!actor.active || actor.ai >= kAiDying || !(isPerson(actor.kind) || isGrunt(actor.kind)))
                            continue;
                        const fx at[3] = {actor.pos[0], actor.pos[1], actor.pos[2] + fxFromInt(36)};
                        const fx d[3] = {at[0] - shot.pos[0], at[1] - shot.pos[1], at[2] - shot.pos[2]};
                        const std::int64_t far = static_cast<std::int64_t>(fxLength(d)) * fxLength(d);
                        if (far >= nearest)
                            continue;
                        nearest = far;
                        target = i;
                        for (int k = 0; k < 3; ++k)
                            goal[k] = at[k];
                    }
                    auto jolt = [&](int whom, int damage, std::uint32_t type)
                    {
                        if (whom == a.count)
                        {
                            playerHurt(player, damage, shot.pos, type);
                            a.got |= kGotHurt;
                        }
                        else if (whom >= 0)
                        {
                            monsterHurt(w, whom, damage, false, kHitGeneric, type, kAiNone, shot.pos);
                        }
                        if (w.heard != nullptr)
                            w.heard->add(CommonSound::Electro4, shot.pos, head ? 64 : 40, kRadiusLarge);
                    };
                    if (head)
                    {
                        // MovetoTarget: what it had, at most 400, and a
                        // hundred more towards what it is after, ten times a
                        // second; within 64, a jolt, and it is done.
                        if (target >= 0)
                        {
                            const fx d[3] = {goal[0] - shot.pos[0], goal[1] - shot.pos[1], goal[2] - shot.pos[2]};
                            const fx far = fxLength(d);
                            if (far < fxFromInt(64))
                            {
                                effectAdd(a, kEffectBolt, shot.pos, goal, 0, 300);
                                jolt(target, skillOf(w).controllerDmgzap, kDmgShock);
                                shot.active = false;
                                continue;
                            }
                            const fx speed = fxLength(shot.velocity);
                            if (speed > fxFromInt(400))
                                for (int k = 0; k < 3; ++k)
                                    shot.velocity[k] = static_cast<fx>((static_cast<std::int64_t>(shot.velocity[k]) * fxFromInt(400)) / speed);
                            for (int k = 0; far > 0 && k < 3; ++k)
                                shot.velocity[k] += static_cast<fx>((static_cast<std::int64_t>(d[k]) * 100 * ms) / (100 * (far >> kFxShift > 0 ? far >> kFxShift : 1)));
                        }
                        else if (shot.leftMs > 300)
                        {
                            shot.leftMs = 300; // (nothing to go for: it fades)
                        }
                    }
                    if (shot.leftMs <= 0)
                    {
                        shot.active = false;
                        continue;
                    }
                    fx to[3];
                    for (int i = 0; i < 3; ++i)
                        to[i] = shot.pos[i] + fxTimesMs(shot.velocity[i], ms);
                    if (!head)
                    {
                        // ExplodeTouch: what it runs into, a little hurt.
                        int struck = -1;
                        const Shot line = traceShot(*w.world, shot.pos, to);
                        std::int64_t reach = line.fraction;
                        for (int i = 0; i < a.count; ++i)
                        {
                            const ActorState &actor = a.states[i];
                            if (!actor.active || actor.ai >= kAiDying || !(isPerson(actor.kind) || isGrunt(actor.kind)))
                                continue;
                            fx mins[3], maxs[3];
                            targetBox(actor, mins, maxs);
                            std::int64_t enter;
                            if (lineEntersBox(shot.pos, to, mins, maxs, enter) && enter < reach)
                            {
                                reach = enter;
                                struck = i;
                            }
                        }
                        if (player.health > 0 && playerTouchesBox(player, to, to, fxFromInt(2)))
                            struck = a.count;
                        if (struck >= 0 || line.fraction < kFractionOne)
                        {
                            if (struck >= 0)
                                jolt(struck, skillOf(w).controllerDmgball, kDmgEnergyBeam);
                            shot.active = false;
                            continue;
                        }
                        for (int i = 0; i < 3; ++i)
                            shot.pos[i] = to[i];
                        continue;
                    }
                    // (The head ball off a wall: BounceTouch.)
                    const Trace t = detail::pointTrace(*w.world, shot.pos, to);
                    if (t.fraction < kFractionOne && t.hit)
                    {
                        std::int64_t into = 0;
                        for (int i = 0; i < 3; ++i)
                            into += static_cast<std::int64_t>(shot.velocity[i]) * t.normal[i];
                        into >>= kNormalShift;
                        for (int i = 0; i < 3; ++i)
                            shot.velocity[i] -= static_cast<fx>((into * t.normal[i] * 2) >> kNormalShift);
                    }
                    for (int i = 0; i < 3; ++i)
                        shot.pos[i] = t.endPos[i];
                    continue;
                }
                if (shot.kind == kShotContact)
                {
                    // A launcher's grenade: an arc at half gravity, and off
                    // at the first thing it meets -- the world, or anything
                    // that fights, or (a soldier's) the player.
                    shot.velocity[2] -= fxTimesMs(gravityOf(player) / 2, ms);
                    fx to[3];
                    for (int i = 0; i < 3; ++i)
                        to[i] = shot.pos[i] + fxTimesMs(shot.velocity[i], ms);
                    const Shot line = traceShot(*w.world, shot.pos, to);
                    std::int64_t reach = line.fraction;
                    bool met = line.fraction < kFractionOne || shot.leftMs <= 0;
                    for (int i = 0; i < a.count; ++i)
                    {
                        const ActorState &actor = a.states[i];
                        if (!actor.active || !fights(actor.kind) || actor.ai >= kAiDying)
                            continue;
                        fx mins[3], maxs[3];
                        targetBox(actor, mins, maxs);
                        std::int64_t enter;
                        if (lineEntersBox(shot.pos, to, mins, maxs, enter) && enter < reach && shot.leftMs < 9900)
                        {
                            reach = enter;
                            met = true;
                        }
                    }
                    if (shot.sprite == 1 && player.health > 0 && playerTouchesBox(player, to, to, fxFromInt(8)))
                        met = true;
                    for (int i = 0; i < 3; ++i)
                        shot.pos[i] += static_cast<fx>((static_cast<std::int64_t>(to[i] - shot.pos[i]) * reach) >>
                                                       kFractionShift);
                    if (met)
                    {
                        shot.active = false;
                        const fx met[3] = {shot.pos[0], shot.pos[1], shot.pos[2]};
                        fx line[6];
                        blastSpot(*w.world, shot.pos, shot.velocity, kGrenadeBlast, line);
                        explodeAt(w, player, shot.pos, kGrenadeBlast, true, true, true, grenadeSmoke(kGrenadeBlast), true, met,
                                  line);
                        grenadeDebris(w, shot.pos);
                    }
                    else if ((shot.leftMs + timed) / 200 != shot.leftMs / 200)
                    {
                        // (Danger, five times a second, half a second ahead,
                        // as loud as it is fast: DangerSoundThink.)
                        const fx ahead[3] = {shot.pos[0] + shot.velocity[0] / 2, shot.pos[1] + shot.velocity[1] / 2,
                                             shot.pos[2] + shot.velocity[2] / 2};
                        aiSound(a, kSoundDanger, ahead, fxToInt(fxLength(shot.velocity)), 200);
                    }
                    continue;
                }
                const bool satchel = shot.kind == kShotSatchel;
                const bool grenade = shot.kind == kShotGrenade || gib || satchel;
                // (Half gravity for what is thrown -- aerodynamic, the game
                // says; a gib falls as anything does, and a satchel once it
                // has met anything: SatchelSlide.)
                const bool whole = gib || (satchel && shot.sprite == 0xFFFE);
                if (grenade)
                    shot.velocity[2] -= fxTimesMs(whole ? gravityOf(player) : gravityOf(player) / 2, ms);
                fx to[3];
                for (int i = 0; i < 3; ++i)
                    to[i] = shot.pos[i] + fxTimesMs(shot.velocity[i], ms);
                if (grenade)
                {
                    // It bounces, hardly at all, and rolls to a stop on a
                    // floor: a point, as the game moves anything this small,
                    // off the world as it is drawn.
                    const Trace t = traceToss(*w.world, shot.pos, to);
                    if (!t.startSolid && t.fraction < kFractionOne)
                    {
                        const int met =
                            tossBounce(shot.velocity, t, gib ? kTossGib : (satchel ? kTossSatchel : kTossGrenade), ms,
                                       gravityOf(player));
                        tossOn(*w.world, t, shot.velocity, ms, to, true);
                        if (satchel && shot.sprite == 0xFFFF)
                            shot.sprite = 0xFFFE;
                        if (!gib && met == kTossBounced && w.heard != nullptr && !fxLengthAtMost(shot.velocity, fxFromInt(60)))
                        {
                            // (One of its three knocks: a grenade's quiet, a
                            // quarter of full; a satchel's at full.)
                            w.actors->seed = w.actors->seed * 1664525u + 1013904223u;
                            const int which = static_cast<int>((w.actors->seed >> 12) % 3);
                            w.heard->add(satchel      ? CommonSound::SatchelBounce
                                         : which == 0 ? CommonSound::GrenadeBounce
                                                      : (which == 1 ? CommonSound::GrenadeBounce2 : CommonSound::GrenadeBounce3),
                                         shot.pos, satchel ? 127 : 32, kRadiusLarge);
                        }
                    }
                    for (int i = 0; i < 3; ++i)
                        shot.pos[i] = t.startSolid ? shot.pos[i] : to[i];
                    // In the water, half as fast at each of its thinks, ten
                    // a second (TumbleThink): its fuse is counted in them.
                    if (shot.kind == kShotGrenade && (shot.leftMs + timed) / 100 != shot.leftMs / 100 &&
                        isLiquid(pointContents(*w.world, shot.pos)))
                    {
                        for (fx &v : shot.velocity)
                            v /= 2;
                    }
                    if (shot.kind == kShotGrenade && shot.leftMs > 0)
                    {
                        // What the monsters hear of it: once, louder than its
                        // blast, as soon as it all but stops; and ten times a
                        // second in its last second, where it will be
                        // (TumbleThink, BounceTouch).
                        const fx slow[3] = {shot.velocity[0], shot.velocity[1], shot.velocity[2] * 45 / 100};
#if HLDS_WITH(HUNGER)
                        // (They Hunger's TNT as well: kSpriteTnt.)
                        if ((shot.sprite | 0x8000u) == 0xFFFFu && fxLengthAtMost(slow, fxFromInt(60)))
                        {
                            shot.sprite = static_cast<std::uint16_t>(shot.sprite - 1);
#else
                        if (shot.sprite == 0xFFFF && fxLengthAtMost(slow, fxFromInt(60)))
                        {
                            shot.sprite = 0xFFFE;
#endif
                            aiSound(a, kSoundDanger, shot.pos, kGrenadeBlast * 10 / 4, 300);
                        }
                        if (shot.leftMs < 1000 && (shot.leftMs + timed) / 100 != shot.leftMs / 100)
                        {
                            fx ahead[3];
                            for (int i = 0; i < 3; ++i)
                                ahead[i] = shot.pos[i] +
                                           static_cast<fx>((static_cast<std::int64_t>(shot.velocity[i]) * shot.leftMs) / 1000);
                            aiSound(a, kSoundDanger, ahead, 400, 100);
                        }
                    }
                    if (satchel)
                    {
                        // A satchel goes off when it is told to (the radio):
                        // 150, to 375 units.
                        if (shot.sprite == 1)
                        {
                            shot.active = false;
                            const fx lay[3] = {shot.pos[0], shot.pos[1], shot.pos[2]};
                            fx line[6];
                            blastSpot(*w.world, shot.pos, nullptr, kSatchelBlast, line);
                            explodeAt(w, player, shot.pos, kSatchelBlast, true, true, true, grenadeSmoke(kSatchelBlast), true,
                                      lay, line);
                            grenadeDebris(w, shot.pos);
                        }
                        continue;
                    }
                    if (shot.leftMs <= 0)
                    {
                        shot.active = false;
                        if (gib)
                            continue; // (what was thrown out is simply gone)
                        const fx lay[3] = {shot.pos[0], shot.pos[1], shot.pos[2]};
                        fx line[6];
                        blastSpot(*w.world, shot.pos, nullptr, kGrenadeBlast, line);
                        effectAdd(a, kEffectBurst, shot.pos, nullptr, 96, 450);
                        markBlast(a, *w.world, shot.pos, 48, line);
                        aiSound(a, kSoundCombat, shot.pos, kNormalExplosionVolume, 3000);
                        if (w.heard != nullptr)
                            w.heard->add(CommonSound::Explode, shot.pos, 127, 2000);
                        radiusDamage(w, player, shot.pos, kGrenadeBlast, kGrenadeRadius, -1, kDmgBlast, kAiPlayer, lay);
                        grenadeDebris(w, shot.pos);
                        // (Felt, near to.)
                        const fx d[3] = {player.origin[0] - shot.pos[0], player.origin[1] - shot.pos[1],
                                         player.origin[2] - shot.pos[2]};
                        const int far = fxToInt(fxLength(d));
                        if (far < 500)
                            shakeStart(w, fxFromInt(5) * (500 - far) / 500, 450);
                    }
                    continue;
                }
                // Spit: straight on until it meets the world or the player.
                const Shot line = traceShot(*w.world, shot.pos, to);
                fx end[3];
                for (int i = 0; i < 3; ++i)
                    end[i] = shot.pos[i] + static_cast<fx>((static_cast<std::int64_t>(to[i] - shot.pos[i]) *
                                                            line.fraction) >> kFractionShift);
                // (The player is a box; the spit a point taken at the middle
                // and the end of this tick's flight.)
                const fx middle[3] = {(shot.pos[0] + end[0]) / 2, (shot.pos[1] + end[1]) / 2,
                                      (shot.pos[2] + end[2]) / 2};
                bool hits = player.health > 0 &&
                            (playerTouchesBox(player, middle, middle, fxFromInt(4)) ||
                             playerTouchesBox(player, end, end, fxFromInt(4)));
#if HLDS_WITH(HUNGER)
                // (They Hunger's spit hurts by its size: its megasquid's,
                // twice the bullsquid's, twice as much.)
                const int spitDamage = skillOf(w).bullsquidDmgSpit *
                                       (shot.sprite < a.count && megaSquid(a.states[shot.sprite]) ? 2 : 1);
#endif
                if (hits)
                {
#if HLDS_WITH(HUNGER)
                    playerHurt(player, spitDamage, shot.pos);
#else
                    playerHurt(player, skillOf(w).bullsquidDmgSpit, shot.pos);
#endif
                    a.got |= kGotHurt;
                }
                else
                {
                    // ... or anything else that can be hurt (CSquidSpit::Touch),
                    // but whoever spat it.
                    for (int i = 0; i < a.count && !hits; ++i)
                    {
                        const ActorState &other = a.states[i];
                        if (i == shot.sprite || !other.active || !(other.flags & kActorSolid) || !canBeHurt(other.kind))
                            continue;
                        fx lo[3], hi[3];
                        targetBox(other, lo, hi);
                        std::int64_t enter = 0;
                        if (lineEntersBox(shot.pos, end, lo, hi, enter))
                        {
                            hits = true;
#if HLDS_WITH(HUNGER)
                            monsterHurt(w, i, spitDamage, false, kHitBody, kDmgGeneric,
#else
                            monsterHurt(w, i, skillOf(w).bullsquidDmgSpit, false, kHitBody, kDmgGeneric,
#endif
                                        shot.sprite < a.count ? static_cast<std::int16_t>(shot.sprite) : kAiNone,
                                        shot.pos);
                        }
                    }
                }
                if (hits || line.fraction < kFractionOne || shot.leftMs <= 0)
                {
                    shot.active = false;
                    effectAdd(a, kEffectSplat, end, nullptr, 12, 200);
                    if (w.heard != nullptr)
                        w.heard->add(CommonSound::SpitHit, end, 127, kRadiusLarge, 90 + static_cast<int>(chance(a) % 21));
                    continue;
                }
                for (int i = 0; i < 3; ++i)
                    shot.pos[i] = end[i];
            }
        }
    } // namespace detail


    // ------------------------------------------------------------- turrets
    //
    // The guns that mind a place: the game's turret.cpp, think for think
    // (ten times a second). Folded away until one sees someone (if it is the
    // kind that looks) or is switched on by name; then out, sweeping round
    // and pinging; on whoever it sees, turning to them and firing a round a
    // think while they are within thirty degrees of where it points; folded
    // away again when it has seen nobody for a while. Angles are 65536 to
    // the circle.

    inline constexpr std::uint8_t kTurretOff = kAiIdle;
    inline constexpr std::uint8_t kTurretDeploy = 1;
    inline constexpr std::uint8_t kTurretSearch = 2;
    inline constexpr std::uint8_t kTurretActive = 3;
    inline constexpr std::uint8_t kTurretRetire = 4;

    /// What each kind of turret is, in numbers: the game's, at "normal".
    struct TurretKind
    {
        int health;
        int half;     ///< of its box, across
        int offHigh;  ///< ... and up and down from where it is fixed, folded away
        int onHigh;   ///< ... and out
        int eye;      ///< how far its gun is from where it is fixed
        int minPitch; ///< how far down it can point, in degrees (a negative number)
        int maxSpinMs; ///< how long its barrels turn with nobody to fire at (0: for good)
        int maxWaitMs; ///< how long it looks for someone before it folds away (0: for good)
        int damage;   ///< of a round
        CommonSound fire;
        bool spinsUp; ///< its barrels have to get going before it fires
        bool tough;   ///< armoured; shrugs off a tenth while folded away; goes wild when nearly done for
    };

    inline const TurretKind &turretKind(std::uint8_t kind)
    {
        static const TurretKind kMini = {40, 16, 16, 32, 13, -15, 0, 15000, 5, CommonSound::SentryFire, false, true};
        static const TurretKind kSentry = {40, 16, 64, 64, 48, -60, 0, 0, 4, CommonSound::SentryFire, false, false};
        static const TurretKind kBig = {50, 32, 16, 32, 13, -15, 5000, 15000, 10, CommonSound::TurretFire, true, true};
        if (kind == static_cast<std::uint8_t>(ActorKind::Sentry))
            return kSentry;
        return kind == static_cast<std::uint8_t>(ActorKind::Turret) ? kBig : kMini;
    }

    inline constexpr int kTurretRange = 1200;
    inline constexpr int kTurretTurnRate = 30; ///< degrees a second, to begin with
    inline constexpr std::int32_t kDegree = 65536 / 360;

    /// The box a shot at a turret is tried against (and a sentry's touch).
    inline void turretBox(const ActorState &actor, fx *mins, fx *maxs)
    {
        const TurretKind &kind = turretKind(actor.kind);
        const fx high = fxFromInt(actor.ai == kTurretOff ? kind.offHigh : kind.onHigh);
        for (int i = 0; i < 2; ++i)
        {
            mins[i] = actor.pos[i] - fxFromInt(kind.half);
            maxs[i] = actor.pos[i] + fxFromInt(kind.half);
        }
        mins[2] = actor.pos[2] - high;
        maxs[2] = actor.pos[2] + high;
    }

    /// Where a line from `from` to `to` enters the box, as a fraction of the
    /// way (Q30); false if it does not.
    inline bool lineEntersBox(const fx *from, const fx *to, const fx *mins, const fx *maxs,
                              std::int64_t &enter)
    {
        std::int64_t leave = kFractionOne;
        enter = 0;
        // (Wholly beyond a face: no divide to say so.)
        if (detail::lineBeyondBox(from, to, mins, maxs))
            return false;
        for (int k = 0; k < 3; ++k)
        {
            const fx d = to[k] - from[k];
            if (d == 0)
            {
                if (from[k] < mins[k] || from[k] > maxs[k])
                    return false;
                continue;
            }
            std::int64_t t0 = (static_cast<std::int64_t>(mins[k] - from[k]) << kFractionShift) / d;
            std::int64_t t1 = (static_cast<std::int64_t>(maxs[k] - from[k]) << kFractionShift) / d;
            if (t0 > t1)
            {
                const std::int64_t swap = t0;
                t0 = t1;
                t1 = swap;
            }
            enter = t0 > enter ? t0 : enter;
            leave = t1 < leave ? t1 : leave;
            if (enter > leave)
                return false;
        }
        return true;
    }

    inline bool actorAttachment(const ActorWorld &a, const ActorState &actor, int which, fx *out); // (below)

    namespace detail
    {
        inline void turretEye(const ActorState &actor, fx *eye)
        {
            const fx up = fxFromInt(turretKind(actor.kind).eye);
            eye[0] = actor.pos[0];
            eye[1] = actor.pos[1];
            eye[2] = actor.pos[2] + ((actor.flags & kActorCeiling) ? -up : up);
        }

        /// The way the gun points (Q12, unit).
        inline void turretForward(const ActorState &actor, fx *forward)
        {
            fx sinYaw, cosYaw, sinPitch, cosPitch;
            fxSinCos(static_cast<std::uint16_t>(actor.aimYaw), sinYaw, cosYaw);
            fxSinCos(static_cast<std::uint16_t>(actor.aimPitch), sinPitch, cosPitch);
            forward[0] = fxMulShort(cosPitch, cosYaw); // (sines and cosines: 16-bit)
            forward[1] = fxMulShort(cosPitch, sinYaw);
            forward[2] = sinPitch;
        }

        inline bool turretSees(const LogicWorld &w, const PlayerState &player, const fx *eye)
        {
            if ((player.health <= 0 || unseen(player)))
                return false;
            const fx d[3] = {player.origin[0] - eye[0], player.origin[1] - eye[1], player.origin[2] - eye[2]};
            if (!fxLengthAtMost(d, fxFromInt(kTurretRange)))
                return false;
            const fx head[3] = {player.origin[0], player.origin[1], player.origin[2] + player.viewHeight};
            return lineClear(*w.world, eye, player.origin) || lineClear(*w.world, eye, head);
        }

        /// One think's turning towards where it is wanted. The game's rule:
        /// up and down at the rate it has; round by the shorter way, the
        /// rate building while there is far to go (to ten times what it
        /// began at) and easing off close to. False when it is there.
        inline bool turretTurn(ActorState &actor)
        {
            bool moved = false;
            if (actor.aimPitch != actor.wantPitch)
            {
                const std::int32_t step = actor.turnRate * kDegree / 10;
                const std::int32_t left = actor.wantPitch - actor.aimPitch;
                actor.aimPitch += left > 0 ? (left < step ? left : step) : (-left < step ? left : -step);
                moved = true;
            }
            const std::int32_t left = static_cast<std::int16_t>(static_cast<std::uint32_t>(actor.wantYaw - actor.aimYaw));
            if (left != 0)
            {
                const std::int32_t far = left < 0 ? -left : left;
                if (far > 30 * kDegree)
                {
                    if (actor.turnRate < kTurretTurnRate * 10)
                        actor.turnRate += kTurretTurnRate;
                }
                else if (actor.turnRate > 45)
                {
                    actor.turnRate -= kTurretTurnRate;
                }
                else
                {
                    actor.turnRate += kTurretTurnRate;
                }
                const std::int32_t step = actor.turnRate * kDegree / 10;
                // (There, or as good as: a degree and a half.)
                if (step >= far || far < kTurretTurnRate * kDegree / 20)
                    actor.aimYaw = actor.wantYaw;
                else
                    actor.aimYaw += left > 0 ? step : -step;
                actor.aimYaw &= 0xFFFF;
                actor.wantYaw &= 0xFFFF;
                moved = true;
            }
            if (!moved)
                actor.turnRate = kTurretTurnRate;
            return moved;
        }

        /// Its barrels: got going (the big one takes two seconds and more
        /// over it; the others are ready at once) ...
        inline void turretSpinUp(LogicWorld &w, ActorState &actor, const TurretKind &kind)
        {
            if (actor.struck)
                return;
            if (!kind.spinsUp)
            {
                actor.struck = 1;
                return;
            }
            if (actor.speed == 0)
            {
                turretMachineSound(w, actor, CommonSound::TurretSpinUp);
                actor.speed = kFxOne / 10;
                actor.thinkMs -= 900; // (it waits a second over the first of it)
                return;
            }
            actor.speed += kFxOne * 3 / 40;
            if (actor.speed >= kFxOne)
            {
                actor.speed = kFxOne;
                actor.struck = 1;
            }
        }
        /// ... and let run down (five seconds, for the big one).
        inline void turretSpinDown(LogicWorld &w, ActorState &actor, const TurretKind &kind)
        {
            if (!actor.struck && actor.speed == 0)
                return;
            if (!kind.spinsUp)
            {
                actor.struck = 0;
                return;
            }
            if (actor.speed >= kFxOne)
                turretMachineSound(w, actor, CommonSound::TurretSpinDown);
            actor.speed -= kFxOne / 50;
            if (actor.speed <= 0)
            {
                actor.speed = 0;
                actor.struck = 0;
            }
        }

        /// A round, along the way the gun points: it hurts the player if
        /// that line meets them before it meets anything else.
        inline void turretShoot(LogicWorld &w, PlayerState &player, ActorState &actor, const TurretKind &kind,
                                const fx *eye, const fx *forward)
        {
            ActorWorld &a = *w.actors;
            // (The big one's gun carries further: attenuation 0.6.)
            if (w.heard != nullptr)
                w.heard->add(kind.fire, actor.pos, 127, kind.fire == CommonSound::TurretFire ? 1667 : kRadiusLarge);
            const fx end[3] = {eye[0] + forward[0] * kTurretRange * 2, eye[1] + forward[1] * kTurretRange * 2,
                               eye[2] + forward[2] * kTurretRange * 2};
            const Shot shot = traceShot(*w.world, eye, end);
            std::int64_t reach = shot.fraction;
            const fx tall = player.ducked ? kCrouchedFeet : kStandingFeet;
            const fx mins[3] = {player.origin[0] - fxFromInt(16), player.origin[1] - fxFromInt(16),
                                player.origin[2] - tall};
            const fx maxs[3] = {player.origin[0] + fxFromInt(16), player.origin[1] + fxFromInt(16),
                                player.origin[2] + tall};
            std::int64_t enter;
            if (player.health > 0 && lineEntersBox(eye, end, mins, maxs, enter) && enter < reach)
            {
                reach = enter;
                // (Its round: BULLET_MONSTER_9MM, _MP5, _12MM, at the game's level.)
                const SkillData &s = skillOf(w);
                const int round = actor.kind == static_cast<std::uint8_t>(ActorKind::Turret) ? s.monster12mmBullet
                                  : actor.kind == static_cast<std::uint8_t>(ActorKind::Sentry)
                                      ? s.monster9mmARBullet
                                      : s.monster9mmBullet;
                playerHurt(player, round > 0 ? round : kind.damage, eye, kDmgBullet);
                a.got |= kGotHurt;
            }
            fx at[3];
            for (int i = 0; i < 3; ++i)
                at[i] = eye[i] + static_cast<fx>((static_cast<std::int64_t>(end[i] - eye[i]) * reach) >> kFractionShift);
            tracerAdd(a, eye, at);
            effectAdd(a, kEffectMuzzle, eye, nullptr, 0, 50);
            // (What misses marks the wall behind.)
            if (reach == shot.fraction && shot.fraction < kFractionOne)
                detail::bulletLands(w, eye, end);
        }

        /// Whether what a turret sets off is for when it is destroyed alone:
        /// Decay's turrets heed a TriggerCondition, the game's do not.
        inline bool turretFiresDead([[maybe_unused]] const ActorState &actor)
        {
#if HLDS_WITH(DECAY)
            return activeGame == kGameDecay && (actor.item >> kGruntTriggerShift) == 4;
#else
            return false;
#endif
        }

        inline void turretDeploy(LogicWorld &w, PlayerState &player, ActorState &actor, bool alarmed)
        {
            ActorWorld &a = *w.actors;
            actor.ai = kTurretDeploy;
            monsterClip(a, actor, "deploy", true);
            if (alarmed)
                turretMachineSound(w, actor, CommonSound::TurretAlert);
            turretMachineSound(w, actor, CommonSound::TurretDeploy);
            // What it sets off as it comes out (a tripped sentry wakes the
            // others of its name this way).
            if (actor.fires != 0 && !turretFiresDead(actor))
                logicFire(w, player, actor.fires, -1, kUseOn, 0);
        }

        inline void turretThink(LogicWorld &w, PlayerState &player, int index)
        {
            ActorWorld &a = *w.actors;
            ActorState &actor = a.states[index];
            const TurretKind &kind = turretKind(actor.kind);
            const bool ceiling = (actor.flags & kActorCeiling) != 0;
            fx eye[3];
            turretEye(actor, eye);
            // The big turret's eye (ActorState::reach, 0..255): lit at each
            // ping, it goes out again over the next second.
            actor.reach = actor.reach > 30 ? actor.reach - 30 : 0;

            // Switched by name: on if it is off, off if it is on (unless it
            // was told which, and is that already).
            if (actor.switched != 0)
            {
                const int how = actor.switched - 1;
                actor.switched = 0;
                const bool on = actor.ai != kTurretOff;
                if (how == kUseToggle || how == kUseSet || (how == kUseOn) != on)
                {
                    if (on && actor.ai != kTurretRetire)
                    {
                        actor.hasGoal = false; // told to stop: it does not come out by itself again
                        actor.ai = kTurretRetire;
                    }
                    else if (!on)
                    {
                        actor.hasGoal = (actor.flags & kActorAuto) != 0;
                        turretDeploy(w, player, actor, false);
                        return;
                    }
                }
            }

            switch (actor.ai)
            {
            case kTurretOff:
            {
                // One that looks out for itself comes out at the sight of
                // someone; a sentry at a touch.
                fx mins[3], maxs[3];
                turretBox(actor, mins, maxs);
                const bool touched = actor.kind == static_cast<std::uint8_t>(ActorKind::Sentry) &&
                                     player.health > 0 && playerTouchesBox(player, mins, maxs, fxFromInt(2));
                if (touched || (actor.hasGoal && turretSees(w, player, eye)))
                    turretDeploy(w, player, actor, true);
                break;
            }
            case kTurretDeploy:
                if (!actor.finished)
                    break;
                actor.aimYaw = actor.wantYaw = actor.yaw;
                actor.aimPitch = actor.wantPitch = 0;
                actor.turnRate = kTurretTurnRate;
                actor.stuckMs = kind.maxWaitMs;
                actor.goal[0] = kind.maxSpinMs;
                actor.moveMs = 0;
                actor.cooldownMs = 0;
                actor.ai = kTurretSearch;
                monsterClip(a, actor, "spin", false);
                break;
            case kTurretSearch:
                monsterClip(a, actor, "spin", false);
                actor.cooldownMs -= 100;
                if (actor.cooldownMs <= 0)
                {
                    actor.cooldownMs = 1000;
                    monsterSound(w, actor, CommonSound::TurretPing);
                    actor.reach = 255; // (the big one's eye lights with it)
                }
                if (turretSees(w, player, eye))
                {
                    actor.moveMs = 0;
                    actor.goal[0] = kind.maxSpinMs;
                    actor.ai = kTurretActive;
                    break;
                }
                if (kind.maxWaitMs != 0 && (actor.stuckMs -= 100) <= 0)
                {
                    actor.ai = kTurretRetire;
                    break;
                }
                if (kind.maxSpinMs != 0 && (actor.goal[0] -= 100) <= 0)
                    turretSpinDown(w, actor, kind);
                // Round and round, looking.
                actor.wantYaw = (actor.wantYaw + actor.turnRate * kDegree / 10) & 0xFFFF;
                turretTurn(actor);
                break;
            case kTurretActive:
            {
                const bool visible = turretSees(w, player, eye);
                if (!visible)
                {
                    // Half a second more of it, then back to looking.
                    if (actor.moveMs == 0)
                    {
                        actor.moveMs = 500;
                    }
                    else if ((actor.moveMs -= 100) <= 0)
                    {
                        actor.moveMs = 0;
                        actor.stuckMs = kind.maxWaitMs;
                        actor.ai = kTurretSearch;
                        break;
                    }
                }
                else
                {
                    actor.moveMs = 0;
                }
                fx forward[3];
                turretForward(actor, forward);
                fx to[3] = {player.origin[0] - eye[0], player.origin[1] - eye[1], player.origin[2] - eye[2]};
                const fx far = fxLength(to);
                // Within thirty degrees of where it points.
                const bool onTarget =
                    far > 0 && fxMul(to[0], forward[0]) + fxMul(to[1], forward[1]) + fxMul(to[2], forward[2]) >
                                   fxMul(far, fxFromDouble(0.866));
                if (actor.struck && (onTarget || actor.attack))
                {
                    monsterClip(a, actor, "fire", false);
                    // (From its muzzle, posed as the gun is turned -- and
                    // upside down under a ceiling: GetAttachment(0). It
                    // looks from its eye, as the game's does.)
                    fx muzzle[3];
                    turretShoot(w, player, actor, kind, actorAttachment(a, actor, 0, muzzle) ? muzzle : eye, forward);
                }
                else
                {
                    monsterClip(a, actor, "spin", false);
                }
                if (actor.attack)
                {
                    // Nearly done for, and wild: now and then it swings off
                    // somewhere, and it does not last.
                    if (chance(a) % 10 == 0)
                    {
                        actor.wantYaw = static_cast<std::int32_t>(chance(a) & 0xFFFF);
                        actor.wantPitch = static_cast<std::int32_t>(chance(a) % 90) * kDegree * (ceiling ? -1 : 1);
                        actor.health = static_cast<std::int16_t>(actor.health - 10);
                        if (actor.health <= 0)
                        {
                            actor.ai = kAiDying;
                            actor.switched = 0xFF;
                        }
                        break;
                    }
                }
                else if (visible)
                {
                    const fx flat[3] = {to[0], to[1], 0};
                    actor.wantYaw = fxAtan2Turns(to[1], to[0]);
                    std::int32_t pitch = static_cast<std::int16_t>(fxAtan2Turns(to[2], fxLength(flat)));
                    // As far up and down as it is built to point (upside
                    // down, the other way up).
                    const std::int32_t low = (ceiling ? -90 : kind.minPitch) * kDegree;
                    const std::int32_t high = (ceiling ? -kind.minPitch : 90) * kDegree;
                    actor.wantPitch = pitch < low ? low : (pitch > high ? high : pitch);
                }
                turretSpinUp(w, actor, kind);
                turretTurn(actor);
                break;
            }
            case kTurretRetire:
            {
                // Gun back to where it started; barrels stopped; then away.
                actor.wantPitch = 0;
                actor.wantYaw = actor.yaw;
                const ModelView *model = actorModel(a, actor);
                const int retire = model != nullptr ? model->findClip(nameHash("retire")) : -1;
                if (turretTurn(actor))
                {
                    monsterClip(a, actor, "spin", false);
                }
                else if (actor.struck || actor.speed != 0)
                {
                    turretSpinDown(w, actor, kind);
                }
                else if (retire >= 0 && actor.clip != retire)
                {
                    // (The game plays it backwards: turretTick runs it.)
                    actor.clip = static_cast<std::int16_t>(retire);
                    actor.frame = (model->clips[retire].frameCount - 1u) << 8;
                    actor.frozen = true;
                    actor.once = true;
                    actor.finished = false;
                    turretMachineSound(w, actor, CommonSound::TurretDeploy, 120); // (closing: higher)
                    if (actor.fires != 0 && !turretFiresDead(actor))
                        logicFire(w, player, actor.fires, -1, kUseOff, 0);
                }
                else if (retire < 0 || actor.frame == 0)
                {
                    actor.ai = kTurretOff;
                    actor.attack = 0;
                    monsterClip(a, actor, "idle_off", false);
                }
                break;
            }
            default:
                break;
            }
        }

        inline void turretTick(LogicWorld &w, PlayerState &player, int index, int ms)
        {
            ActorWorld &a = *w.actors;
            ActorState &actor = a.states[index];
            const TurretKind &kind = turretKind(actor.kind);
            if (actor.health == 0 && actor.ai == kTurretOff && actor.switched != 0xFF)
            {
                // Its first tick. (Health in tenths: see turretHurt.)
                actor.health = static_cast<std::int16_t>(skillHealth(skillOf(w), actor.kind, kind.health) * 10);
                actor.hasGoal = (actor.flags & kActorAuto) != 0;
                actor.aimYaw = actor.wantYaw = actor.yaw;
                actor.turnRate = kTurretTurnRate;
                actor.thinkMs = -200 - (index * 37) % 100;
            }
            if (actor.ai == kAiDead)
                return;
            if (actor.ai == kAiDying)
            {
                if (actor.switched == 0xFF)
                {
                    // Destroyed, a moment ago: the gun droops (a sentry's
                    // falls straight), and what it was to set off goes off.
                    actor.switched = 0;
                    actor.reach = 255; // (its eye, a last time)
                    monsterSound(w, actor, CommonSound::TurretDie);
                    monsterClip(a, actor, "die", true);
                    actor.struck = 0;
                    actor.speed = 0;
                    if (actor.kind == static_cast<std::uint8_t>(ActorKind::Sentry))
                    {
                        actor.aimYaw = actor.wantYaw = actor.yaw;
                        actor.aimPitch = actor.wantPitch = 0;
                        actor.flags &= static_cast<std::uint8_t>(~kActorSolid);
                    }
                    else
                    {
                        actor.wantPitch = ((actor.flags & kActorCeiling) ? -90 : -15) * kDegree;
                    }
                    if (actor.fires != 0)
                        logicFire(w, player, actor.fires, -1, kUseOn, 0);
                    return;
                }
                if ((actor.thinkMs += ms) >= 100)
                {
                    actor.thinkMs -= 100;
                    actor.reach = actor.reach > 30 ? actor.reach - 30 : 0;
                    actor.wantYaw = actor.aimYaw;
                    if (!turretTurn(actor) && actor.finished)
                        actor.ai = kAiDead;
                }
                return;
            }
            // Folding away is its coming out, run backwards.
            if (actor.ai == kTurretRetire && actor.frozen)
            {
                const ModelView *model = actorModel(a, actor);
                const std::uint32_t back =
                    model != nullptr && actor.clip >= 0
                        ? static_cast<std::uint32_t>(model->clips[actor.clip].fps) * static_cast<std::uint32_t>(ms) / 1000u
                        : actor.frame;
                actor.frame = actor.frame > back ? actor.frame - back : 0;
            }
            actor.thinkMs += ms;
            // (Not more than two thinks a tick, however long the tick.)
            for (int n = 0; n < 2 && actor.thinkMs >= 100 && actor.ai < kAiDying; ++n)
            {
                actor.thinkMs -= 100;
                turretThink(w, player, index);
            }
            if (actor.thinkMs > 200)
                actor.thinkMs = 200;
        }
    } // namespace detail

    /// Hurt the turret at `index`, with `damage` to a hit box of `group`.
    /// The game's rules: its plating turns a bullet (a tenth gets through);
    /// folded away it feels a tenth of anything (not a sentry, which is
    /// woken by it instead); nearly done for, and out, it goes wild. Its
    /// health is kept in tenths, for the tenths.
    inline void turretHurt(LogicWorld &w, int index, int damage, bool bullet, int group)
    {
        ActorState &actor = w.actors->states[index];
        if (!actor.active || actor.ai >= kAiDying)
            return;
        const TurretKind &kind = turretKind(actor.kind);
        int tenths = damage * 10;
        if (bullet && group == kHitArmour && kind.tough)
            tenths /= 10;
        if (kind.tough && actor.ai == kTurretOff)
            tenths /= 10;
        if (tenths <= 0)
            return;
        actor.health = static_cast<std::int16_t>(actor.health - tenths);
        if (actor.health <= 0)
        {
            actor.health = 0;
            actor.ai = kAiDying;
            actor.switched = 0xFF; // (turretTick says so, and sets off what it is to)
            actor.thinkMs = 0;
            return;
        }
        if (!kind.tough)
        {
            if (actor.ai == kTurretOff)
                actor.switched = static_cast<std::uint8_t>(1 + kUseOn);
        }
        else if (actor.health <= 100 && actor.ai != kTurretOff && actor.ai != kTurretDeploy)
        {
            actor.attack = 1;
            actor.ai = kTurretSearch;
        }
    }

    // ------------------------------------------------------------- tripmines
    //
    // The game's tripmine.cpp. A mine on a wall: a while after the map
    // starts (two and a half seconds; one, if the map says so) its beam
    // comes on, out along the way it points to the first thing in the way
    // within 2048 units. Ten times a second the beam is measured again --
    // against the world and what moves in it, the player, and anything that
    // fights -- and if it has got any shorter or longer, or the mine is hurt
    // by anything at all, the mine goes off a moment later: 150, to 375
    // units.

    inline constexpr std::uint8_t kMineArmed = 1; ///< ActorState::ai, between kAiIdle and kAiDying

    namespace detail
    {
        /// How far along its beam (Q30, of kMineRange) the first thing is.
        inline std::int32_t mineReach(const LogicWorld &w, const PlayerState &player, int index, const fx *end)
        {
            return beamReach(w, player, w.actors->states[index].pos, end, index);
        }

        /// What a mine is fixed to, 32 behind it (PowerupThink): a brush that
        /// moves or breaks sets it off; the world, or nothing (-3), never.
        HL_FULL_PART void mineFix(LogicWorld &w, ActorState &mine, const fx *forward)
#if HL_FULL_HAS_BODY
        {
            const fx behind[3] = {mine.pos[0] - forward[0] * 32, mine.pos[1] - forward[1] * 32,
                                  mine.pos[2] - forward[2] * 32};
            // (A line, as a shot meets a brush: by its own box, not its hull
            // a hand's breadth out, which it is within.)
            const Shot t = traceShot(*w.world, mine.pos, behind);
            mine.groundMover = static_cast<std::int16_t>(
                t.fraction <= 0 || t.fraction >= kFractionOne ? -3
                : t.mover >= 0 && t.mover < w.brushCount && w.brushStates != nullptr ? t.mover
                                                                                       : -1);
            for (int k = 0; k < 3 && mine.groundMover >= 0; ++k)
                mine.groundAt[k] = w.brushStates[mine.groundMover].pos[k];
        }
#else
        ;
#endif

        /// Its wall gone, moved or broken (BeamBreakThink's owner).
        HL_FULL_PART bool mineWallGone(const LogicWorld &w, const ActorState &mine)
#if HL_FULL_HAS_BODY
        {
            if (mine.groundMover < 0 || mine.groundMover >= w.brushCount || w.brushStates == nullptr ||
                w.movers == nullptr)
                return false;
            const BrushState &wall = w.brushStates[mine.groundMover];
            return !wall.active || !w.movers[mine.groundMover].solid || wall.pos[0] != mine.groundAt[0] ||
                   wall.pos[1] != mine.groundAt[1] || wall.pos[2] != mine.groundAt[2];
        }
#else
        ;
#endif

        inline void mineTick(LogicWorld &w, PlayerState &player, int index, int ms)
        {
            ActorWorld &a = *w.actors;
            ActorState &mine = a.states[index];
            if (mine.ai == kAiDead)
                return;
            fx forward[3];
            turretForward(mine, forward);
            if (mine.ai == kAiDying)
            {
                // Set off: it goes a moment after.
                if ((mine.thinkMs -= ms) > 0)
                    return;
                mine.ai = kAiDead;
                mine.active = false;
                actorPlaceBox(a, index);
                const fx at[3] = {mine.pos[0] + forward[0] * 8, mine.pos[1] + forward[1] * 8,
                                  mine.pos[2] + forward[2] * 8};
                // (Its scorch on its wall: 8 out from it to 64 behind,
                // CTripmineGrenade::DelayDeathThink.)
                const fx line[6] = {at[0], at[1], at[2], mine.pos[0] - forward[0] * 64, mine.pos[1] - forward[1] * 64,
                                    mine.pos[2] - forward[2] * 64};
                explodeAt(w, player, at, kMineBlast, true, true, true, grenadeSmoke(kMineBlast), true, nullptr, line);
                grenadeDebris(w, at);
                return;
            }
            const fx end[3] = {mine.pos[0] + forward[0] * kMineRange, mine.pos[1] + forward[1] * kMineRange,
                               mine.pos[2] + forward[2] * kMineRange};
            if (mine.ai != kMineArmed)
            {
                if (mine.health == 0)
                {
                    mine.health = 1;
                    mine.thinkMs = (mine.flags & kActorQuick) ? 1000 : 2500;
                }
                if ((mine.thinkMs -= ms) > 0)
                    return;
                // Its beam comes on: as long as it is now is as long as it
                // has to stay. (ActorState::reach: Q30 of the range, not
                // Q12; ::goal: where it ends.)
                mine.reach = mineReach(w, player, index, end);
                for (int k = 0; k < 3; ++k)
                    mine.goal[k] = mine.pos[k] + static_cast<fx>((static_cast<std::int64_t>(end[k] - mine.pos[k]) *
                                                                   mine.reach) >> kFractionShift);
                mine.ai = kMineArmed;
                mine.thinkMs = 0;
                // What it is fixed to. (Not on a DS sent the game: no map's
                // own mines in a match.)
                if (fullGuest())
                    mineFix(w, mine, forward);
                // (At half of full, low: tripmine.cpp's PowerupThink.)
                if (w.heard != nullptr)
                    w.heard->add(CommonSound::MineActivate, mine.pos, 64, kRadiusLarge, 75);
                return;
            }
            if ((mine.thinkMs += ms) < 100)
                return;
            mine.thinkMs = mine.thinkMs > 200 ? 0 : mine.thinkMs - 100;
            // (Its wall gone, moved or broken: BeamBreakThink's owner.)
            if (fullGuest() && mineWallGone(w, mine))
            {
                mineHurt(w, index);
                return;
            }
            const std::int32_t reach = mineReach(w, player, index, end);
            const std::int32_t off = reach > mine.reach ? reach - mine.reach : mine.reach - reach;
            // (A thousandth of the range, as the game: two units.)
            if (off > kFractionOne / 1000)
            {
#ifndef HLDS_CHILD
                // (One the player laid -- it comes after the map's own
                // actors -- whose beam the player is in: theirs to tell.)
                if (w.achievements != nullptr && index >= a.recordCount && player.health > 0)
                {
                    const fx tall = player.ducked ? kCrouchedFeet : kStandingFeet;
                    const fx mins[3] = {player.origin[0] - fxFromInt(16), player.origin[1] - fxFromInt(16),
                                        player.origin[2] - tall};
                    const fx maxs[3] = {player.origin[0] + fxFromInt(16), player.origin[1] + fxFromInt(16),
                                        player.origin[2] + tall};
                    std::int64_t enter = 0;
                    if (lineEntersBox(mine.pos, end, mins, maxs, enter) && enter < reach + kFractionOne / 1000)
                        w.achievements->push(AchEventType::Tripped, 0);
                }
#endif
                mineHurt(w, index);
            }
        }
    } // namespace detail

    /// Anything at all sets a mine off: a tenth to three tenths of a second
    /// later.
    inline void mineHurt(LogicWorld &w, int index)
    {
        ActorWorld &a = *w.actors;
        ActorState &mine = a.states[index];
        if (!mine.active || mine.ai >= kAiDying)
            return;
        mine.ai = kAiDying;
        mine.thinkMs = 100 + static_cast<int>(detail::chance(a) % 200);
    }

#if HLDS_WITH(OPFOR)
    // A spore plant (ammo_spore: the game's CSporeAmmo). Grown (`body` 1),
    // it gives the player who touches it a spore, as long as they have room
    // for one; shot, it throws one off -- either way it is snatched, rests
    // ten seconds bare, then grows again for four. ActorState::attack is its
    // stage, `cooldownMs` the time left in it, `health` 1 once started.
    namespace detail
    {
        enum : std::uint8_t
        {
            kPlantFull = 0,  ///< grown, still (idle1)
            kPlantGrowing,   ///< growing again (spawndn): grown already
            kPlantSnatched,  ///< its pod just gone (snatchdn)
            kPlantBare,      ///< resting bare (idle)
        };
        inline constexpr int kPlantGrowMs = 4000, kPlantSnatchMs = 660, kPlantBareMs = 10000;

        inline void sporePlantSnatched(ActorWorld &a, ActorState &plant)
        {
            plant.body = 0;
            plant.attack = kPlantSnatched;
            plant.cooldownMs = kPlantSnatchMs;
            actorPlay(a, plant, nameHash("snatchdn"), true);
        }

#ifndef HLDS_CHILD // (the campaign's: of6a4)
        /// Opposing Force's nuclear bomb (COFNuclearBomb, with its timer and
        /// button: the two actors after it). Switched -- by USE (personUse),
        /// or its name fired -- it goes on or off with its button's sound,
        /// its button lit or not, and fires its target; unless it is used
        /// once only and has been, or its wait is not over. On, its timer
        /// counts (its skins 0, 1, 2 a tenth of a second each, half a second
        /// after it is switched on) and ticks; off, it shows its last skin.
        /// Its own: `health` 1 once it has started, `mood` kNukeOn while on
        /// and 2 once it has been used, `cooldownMs` its wait, `thinkMs`
        /// until its timer's next step.
        inline void nuclearBombTick(LogicWorld &w, PlayerState &player, int index, int ms)
        {
            ActorWorld &a = *w.actors;
            ActorState &bomb = a.states[index];
            const std::uint32_t item = a.records != nullptr && index < a.recordCount ? a.records[index].item : 0;
            ActorState *timer = index + 1 < a.count ? &a.states[index + 1] : nullptr;
            ActorState *button = index + 2 < a.count ? &a.states[index + 2] : nullptr;
            const auto tag = static_cast<std::uint16_t>(kSoundTagActor | index);
            auto turn = [&](bool on)
            {
                bomb.mood = static_cast<std::uint8_t>(on ? bomb.mood | kNukeOn : bomb.mood & ~kNukeOn);
                if (button != nullptr)
                    button->skin = on ? 1 : 0;
                if (timer != nullptr && !on)
                    timer->skin = 3;
                bomb.thinkMs = 500;
                if (!on && w.heard != nullptr)
                    w.heard->add(kNoSound, nullptr, 0, 0, kSoundLoopOff, 100, tag);
            };
            if (bomb.health == 0)
            {
                bomb.health = 1;
                turn((item & kNukeOn) != 0);
            }
            if (bomb.cooldownMs > 0)
                bomb.cooldownMs -= ms;
            if (bomb.switched != 0)
            {
                const int how = bomb.switched - 1;
                bomb.switched = 0;
                const bool on = (bomb.mood & kNukeOn) != 0;
                const bool spent = (item & kNukeOnce) && (bomb.mood & 2);
                if (!spent && bomb.cooldownMs <= 0 && (how == kUseToggle || how == kUseSet || (how == kUseOn) != on))
                {
                    if (w.heard != nullptr)
                        w.heard->add(on ? CommonSound::NukeOff : CommonSound::NukeOn, bomb.pos, 127, kRadiusLarge);
                    turn(!on);
                    bomb.mood |= 2;
                    bomb.cooldownMs = static_cast<std::int32_t>((item >> kNukeWaitShift) & 0xFFFF) * 100;
                    if (bomb.fires != 0)
                        logicFire(w, player, bomb.fires, -1, kUseToggle, 0);
                }
            }
            if ((bomb.mood & kNukeOn) && (bomb.thinkMs -= ms) <= 0)
            {
                bomb.thinkMs += 100;
                if (timer != nullptr)
                    timer->skin = static_cast<std::uint8_t>(timer->skin <= 1 ? timer->skin + 1 : 0);
                // (Heard nearby only, a little quieter: ATTN_IDLE, 0.75.)
                if (w.heard != nullptr)
                    if (static_cast<std::uint16_t>(CommonSound::NukeTicking) < w.heard->commons)
                    w.heard->add(static_cast<std::uint16_t>(CommonSound::NukeTicking), bomb.pos, 95, kRadiusSmall,
                                 kSoundLoopOn, 100, tag);
            }
        }
#endif

        inline void sporePlantTick(LogicWorld &w, PlayerState &player, int index, int ms)
        {
            ActorWorld &a = *w.actors;
            ActorState &plant = a.states[index];
            if (plant.health == 0)
            {
                plant.health = 1;
                plant.body = 1;
                plant.attack = kPlantGrowing;
                plant.cooldownMs = kPlantGrowMs;
            }
            if (plant.cooldownMs > 0 && (plant.cooldownMs -= ms) <= 0)
            {
                if (plant.attack == kPlantGrowing)
                {
                    plant.attack = kPlantFull;
                    actorPlay(a, plant, nameHash("idle1"), false);
                }
                else if (plant.attack == kPlantSnatched)
                {
                    plant.attack = kPlantBare;
                    plant.cooldownMs = kPlantBareMs;
                    actorPlay(a, plant, nameHash("idle"), false);
                }
                else if (plant.attack == kPlantBare)
                {
                    plant.body = 1;
                    plant.attack = kPlantGrowing;
                    plant.cooldownMs = kPlantGrowMs;
                    actorPlay(a, plant, nameHash("spawndn"), true);
                }
            }
            // Touched, grown, by a player with room for a spore: theirs.
            Arsenal *ars = player.arsenal;
            if (plant.body == 0 || player.health <= 0 || ars == nullptr || ars->of[kOfSpores] >= kArsenalOfMost[kOfSpores])
                return;
            fx mins[3], maxs[3];
            for (int k = 0; k < 3; ++k)
            {
                mins[k] = plant.pos[k] - fxFromInt(16);
                maxs[k] = plant.pos[k] + fxFromInt(16);
            }
            if (!playerTouchesBox(player, mins, maxs, fxFromInt(1)))
                return;
            ++ars->of[kOfSpores];
            if (w.heard != nullptr)
                w.heard->add(CommonSound::SporeAmmo, plant.pos, 127, kRadiusLarge);
            sporePlantSnatched(a, plant);
        }
    } // namespace detail

    /// A spore plant shot (or struck, or caught in a blast): grown, it
    /// throws its spore off the way it grows, give or take 20 degrees each
    /// way, at 800 units a second.
    inline void sporePlantHurt(LogicWorld &w, int index)
    {
        ActorWorld &a = *w.actors;
        ActorState &plant = a.states[index];
        if (!plant.active || plant.body == 0)
            return;
        detail::sporePlantSnatched(a, plant);
        constexpr int kTwenty = 3641; // (20 degrees, in 65536ths of a turn)
        const int tip = plant.aimPitch + static_cast<int>(detail::chance(a) % (2 * kTwenty + 1)) - kTwenty;
        const int turn = plant.yaw + static_cast<int>(detail::chance(a) % (2 * kTwenty + 1)) - kTwenty;
        fx sp, cp, sy, cy;
        fxSinCos(static_cast<std::uint16_t>(tip), sp, cp);
        fxSinCos(static_cast<std::uint16_t>(turn), sy, cy);
        // (Its model's up: out of the floor, the wall, the ceiling.)
        const fx way[3] = {-fxMulShort(sp, cy), -fxMulShort(sp, sy), cp};
        fx from[3], velocity[3];
        for (int k = 0; k < 3; ++k)
        {
            // (Begun out of its own box, which it never strikes.)
            from[k] = plant.pos[k] + way[k] * 20;
            velocity[k] = way[k] * 800;
        }
        projectileAdd(a, kShotSporePlant, from, velocity, 2000); // (the launcher's grenade's fuse)
    }
#endif

    /// What can be shot, and stays destroyed: the monsters, the turrets,
    /// the soldiers and the mines.
    inline bool fights(std::uint8_t kind)
    {
        return isMonster(kind) || isTurret(kind) || isGrunt(kind) || isMine(kind) || isMachine(kind) ||
               isAssassin(kind);
    }
    inline bool canBeHurt(std::uint8_t kind)
    {
        // (The man in the suit takes a shot, and shrugs it off; whatever a
        // map makes of a monster_generic dies of a few.)
        // (A spore plant throws its spore.)
        return fights(kind) || isPerson(kind) || kind == static_cast<std::uint8_t>(ActorKind::Player) ||
               kind == static_cast<std::uint8_t>(ActorKind::Gman) || kind == static_cast<std::uint8_t>(ActorKind::Generic) ||
               isOpForIn(kind, kOpForPlants);
    }

    /// The lamp's line (CL_UpdateFlashlight's) is stopped by the monsters
    /// and the people, alive or dead, as a bullet is -- the game traces it
    /// through their hit boxes (PM_STUDIO_BOX): the first it strikes before
    /// `reach` (a fraction of the way from `eye` to `end`, Q30; made where
    /// it goes in), or -1. The game's light is then at its origin.
    inline int lampMeets(const ActorWorld &a, const fx *eye, const fx *end, std::int64_t &reach)
    {
        int met = -1;
        for (int i = 0; i < a.count; ++i)
        {
            const ActorState &actor = a.states[i];
            if (!actor.active || !canBeHurt(actor.kind))
                continue;
            // (Its box first, which is cheap: only one the line goes into
            // is posed and its hit boxes tried.)
            fx mins[3], maxs[3];
            targetBox(actor, mins, maxs);
            std::int64_t enter;
            int group;
            if (lineEntersBox(eye, end, mins, maxs, enter) && enter < reach &&
                lineHitsHitbox(a, actor, eye, end, enter, group) && enter < reach)
            {
                reach = enter;
                met = i;
            }
        }
        return met;
    }

    /// Where the lamp shines (lampAim), the monsters and the people in the
    /// way too: on one, its light is at its origin (CL_UpdateFlashlight),
    /// as strong as the line's length there says.
    inline LampAim lampAimAll(const MoveWorld &world, const ActorWorld &a, const fx *eye, const fx *forward)
    {
        LampAim aim = lampAim(world, eye, forward);
        fx end[3];
        for (int k = 0; k < 3; ++k)
            end[k] = eye[k] + forward[k] * kLampReach;
        std::int64_t reach = aim.hit ? (static_cast<std::int64_t>(aim.distance) << kFractionShift) / kLampReach : kFractionOne;
        const int met = lampMeets(a, eye, end, reach);
        if (met >= 0)
        {
            aim.hit = true;
            aim.actor = met;
            for (int k = 0; k < 3; ++k)
                aim.at[k] = a.states[met].pos[k];
            const int distance = static_cast<int>((reach * kLampReach) >> kFractionShift);
            aim.distance = distance < 8 ? 8 : distance;
        }
        return aim;
    }

    /// A wound of `damage` (after the hit's own multiplier, as the game's
    /// TraceBleed is given it) at `at`, by something going `dir` (null:
    /// down): its splash, and its blood on what is behind (markBlood). The
    /// game puts none on the floor under one that dies.
    inline void bleed(LogicWorld &w, int index, const fx *at, const fx *dir, int damage)
    {
        if (w.actors == nullptr || w.world == nullptr)
            return;
        const int blood = bloodOf(w.actors->states[index].kind);
        if (blood == kBloodNone)
            return;
        const bool alien = blood == kBloodYellow;
        effectAdd(*w.actors, kEffectBlood, at, nullptr, alien ? 1 : 0, 250);
        static const fx kDown[3] = {0, 0, -kFxOne};
        markBlood(*w.actors, *w.world, at, dir != nullptr ? dir : kDown, alien, damage);
    }

    /// The box a shot at the actor is first tried against.
    HL_WARM_HOST void targetBox(const ActorState &actor, fx *mins, fx *maxs)
    {
        if (isTurret(actor.kind))
        {
            turretBox(actor, mins, maxs);
            return;
        }
        if (isMine(actor.kind) || isOpForIn(actor.kind, kOpForPlants))
        {
            // (A mine 16 across; a spore plant 32, the game's.)
            const fx half = fxFromInt(isMine(actor.kind) ? 8 : 16);
            for (int i = 0; i < 3; ++i)
            {
                mins[i] = actor.pos[i] - half;
                maxs[i] = actor.pos[i] + half;
            }
            return;
        }
#if HLDS_WITH(OPFOR) && !defined(HLDS_CHILD)
        if (actor.kind == static_cast<std::uint8_t>(ActorKind::NuclearBomb))
        {
            // (A nuclear bomb's case: the game's 32 across and 32 high.)
            for (int i = 0; i < 3; ++i)
            {
                mins[i] = actor.pos[i] - (i < 2 ? fxFromInt(16) : 0);
                maxs[i] = actor.pos[i] + fxFromInt(i < 2 ? 16 : 32);
            }
            return;
        }
#endif
        if (actor.kind == static_cast<std::uint8_t>(ActorKind::Player))
        {
            // (The player's own size; `mood` says crouched.)
            for (int i = 0; i < 2; ++i)
            {
                mins[i] = actor.pos[i] - fxFromInt(16);
                maxs[i] = actor.pos[i] + fxFromInt(16);
            }
            // (Their origin is their middle: the game's player's box about it.)
            const fx half = fxFromInt(actor.mood != 0 ? 18 : 36);
            mins[2] = actor.pos[2] - half;
            maxs[2] = actor.pos[2] + half;
            return;
        }
        if (isPerson(actor.kind))
        {
            // (Seated, a scientist is half the height.)
            const bool seated = actor.kind == static_cast<std::uint8_t>(ActorKind::Sitter);
            for (int i = 0; i < 2; ++i)
            {
                mins[i] = actor.pos[i] - fxFromInt(14);
                maxs[i] = actor.pos[i] + fxFromInt(14);
            }
            mins[2] = actor.pos[2];
            maxs[2] = actor.pos[2] + fxFromInt(seated ? 48 : 70);
            return;
        }
        const MonsterKind &kind = monsterKind(actor.kind);
        if (actor.kind == static_cast<std::uint8_t>(ActorKind::Osprey))
        {
            for (int i = 0; i < 2; ++i)
            {
                mins[i] = actor.pos[i] - kind.half;
                maxs[i] = actor.pos[i] + kind.half;
            }
            mins[2] = actor.pos[2] - fxFromInt(100);
            maxs[2] = actor.pos[2] + fxFromInt(32);
            return;
        }
        if (actor.kind == static_cast<std::uint8_t>(ActorKind::Nihilanth))
        {
            for (int i = 0; i < 2; ++i)
            {
                mins[i] = actor.pos[i] - kind.half;
                maxs[i] = actor.pos[i] + kind.half;
            }
            mins[2] = actor.pos[2] - fxFromInt(720);
            maxs[2] = actor.pos[2] + fxFromInt(420);
            return;
        }
        if (actor.kind == static_cast<std::uint8_t>(ActorKind::Apache))
        {
            for (int i = 0; i < 2; ++i)
            {
                mins[i] = actor.pos[i] - kind.half;
                maxs[i] = actor.pos[i] + kind.half;
            }
            mins[2] = actor.pos[2] - kind.height;
            maxs[2] = actor.pos[2];
            return;
        }
        if (actor.kind == static_cast<std::uint8_t>(ActorKind::Ichthyosaur))
        {
            for (int i = 0; i < 3; ++i)
            {
                mins[i] = actor.pos[i] - kind.half;
                maxs[i] = actor.pos[i] + kind.half;
            }
            return;
        }
#if HLDS_WITH(OPFOR)
        if (actor.kind == static_cast<std::uint8_t>(ActorKind::GeneWorm))
        {
            // (The game's box, which turns not with it: made for the way it
            // faces in its map, its head and arms out to the south.)
            static constexpr std::int16_t kLo[3] = {-437, -720, -332}, kHi[3] = {425, 164, 355};
            for (int i = 0; i < 3; ++i)
            {
                mins[i] = actor.pos[i] + fxFromInt(kLo[i]);
                maxs[i] = actor.pos[i] + fxFromInt(kHi[i]);
            }
            return;
        }
#endif
#if HLDS_WITH(HUNGER)
        if (hungerOwnBox(actor))
        {
            // (They Hunger's megasquid, 320 across and 256 high, and Cyber
            // Franklin, a man's size: the game's boxes, as what touches
            // them and what is fired at them meet them.)
            int half = 0, height = 0;
            hungerBoxSize(actor, half, height);
            for (int i = 0; i < 2; ++i)
            {
                mins[i] = actor.pos[i] - fxFromInt(half);
                maxs[i] = actor.pos[i] + fxFromInt(half);
            }
            mins[2] = actor.pos[2];
            maxs[2] = actor.pos[2] + fxFromInt(height);
            return;
        }
#endif
        // (A barnacle hangs from its "feet", the mouth on the ceiling: its
        // body is below them, as the game's box is, -32 to 0.)
        const bool hangs = actor.kind == static_cast<std::uint8_t>(ActorKind::Barnacle);
        for (int i = 0; i < 2; ++i)
        {
            mins[i] = actor.pos[i] - kind.half;
            maxs[i] = actor.pos[i] + kind.half;
        }
        mins[2] = hangs ? actor.pos[2] - kind.height : actor.pos[2];
        maxs[2] = hangs ? actor.pos[2] : actor.pos[2] + kind.height;
#if HLDS_WITH(UNITS)
        // (A hologram's place is its middle: a lesson's is shot at.)
        if (actorCentred(actor))
        {
            mins[2] -= fxFromInt(36);
            maxs[2] -= fxFromInt(36);
        }
#endif
    }

    /// A body a round stops at, and hurts: one of those that think, dying
    /// or dead, until it fades -- the game's body stays solid, its hit
    /// boxes posed as it lies, until SUB_StartFadeOut makes it SOLID_NOT.
    inline bool roundBody(const ActorState &actor)
    {
        return actor.ai >= kAiDying && actorThinks(actor.kind) && corpseFadeLeft(actor) < 0;
    }

    /// Whether a round may meet the actor: what can be hurt, standing, or
    /// a body (roundBody).
    inline bool roundMeets(const ActorState &actor)
    {
#if HLDS_WITH(OPFOR)
        // (Opposing Force's gene worm, before the map calls it up: not there.)
        if (isOpForIn(actor.kind, kOpForBeasts) && (actor.light & kActorLightUnseen))
            return false;
#endif
        return actor.active && canBeHurt(actor.kind) && (actor.ai < kAiDying || roundBody(actor));
    }

    /// Whether a round from `eye` along to `end`, which the world stops at
    /// `fraction` of the way, comes near enough a body (roundBody) to be
    /// tried on its hit boxes: the engine's first test, the box about the
    /// round's way against the body's, each a unit larger. A body that has
    /// fallen (kAiDead) has the game's thin box, a unit high at its feet
    /// (TASK_DIE's end): a round that ends above them passes it by.
    [[gnu::noinline, gnu::noclone]] inline bool roundNearBody(const ActorState &actor, const fx *eye, const fx *end,
                                                              std::int64_t fraction)
    {
        fx mins[3], maxs[3];
        targetBox(actor, mins, maxs);
        if (actor.ai == kAiDead)
            maxs[2] = mins[2] + fxFromInt(1);
        for (int i = 0; i < 3; ++i)
        {
            const fx stop = eye[i] + static_cast<fx>((static_cast<std::int64_t>(end[i] - eye[i]) * fraction) >> kFractionShift);
            const fx lo = (eye[i] < stop ? eye[i] : stop) - fxFromInt(1);
            const fx hi = (eye[i] < stop ? stop : eye[i]) + fxFromInt(1);
            if (lo > maxs[i] + fxFromInt(1) || hi < mins[i] - fxFromInt(1))
                return false;
        }
        return true;
    }

#if HLDS_WITH(OPFOR)
    inline void clawStrikeHeard(LogicWorld &w, const fx *at)
    {
        if (w.heard == nullptr || w.actors == nullptr)
            return;
        const int which = aiRandomLong(*w.actors, 0, 2);
        w.heard->add(which == 0 ? CommonSound::ClawStrike : (which == 1 ? CommonSound::ClawStrike2 : CommonSound::ClawStrike3),
                     at, 127, kRadiusLarge, aiRandomLong(*w.actors, 95, 105));
    }
#endif

    /// Everything in this file that happens by itself, for `ms` more
    /// milliseconds. After logicTick (which moves the actors' clips on).
    namespace detail
    {
        /// One of the people and what is under them. They stand on brushes
        /// as on the world -- a lift's floor, a pane -- go where a brush
        /// they stand on goes, and FALL when it breaks or is no longer
        /// there, as far as there is to fall. (Someone the map stood where
        /// nothing at all is under them is left there, as before: only
        /// whoever had ground can lose it.)
        inline void peopleGround(LogicWorld &w, ActorState &actor, int ms)
        {
            const MoveWorld &world = *w.world;
            // (The middle of their box above their origin: 36, or none for a
            // monster_generic of the player's or the hologram's shape, whose
            // origin is its middle -- c.f. actorToFloorAs.)
            const fx middle = actorCentred(actor) ? 0 : fxFromInt(36);
            if (actor.groundMover == -2)
            {
                const fx from[3] = {actor.pos[0], actor.pos[1], actor.pos[2] + middle + fxFromInt(1)};
                const fx to[3] = {actor.pos[0], actor.pos[1], actor.pos[2] + middle - fxFromInt(24)};
                const Trace tr = traceAll(world, false, from, to);
                actor.groundMover = -1;
                if (!tr.startSolid && !tr.allSolid && tr.fraction < kFractionOne && tr.mover >= 0)
                {
                    actor.groundMover = tr.mover;
                    actor.pos[2] = tr.endPos[2] - middle;
                    for (int k = 0; k < 3; ++k)
                        actor.groundAt[k] = w.brushStates[tr.mover].pos[k];
                }
            }
            if (actor.airborne)
            {
                // (The game's gravity, 800 units a second each second.)
                actor.velocity[2] -= fxFromInt(800) * ms / 1000;
                const fx step[3] = {fxTimesMs(actor.velocity[0], ms), fxTimesMs(actor.velocity[1], ms),
                                    fxTimesMs(actor.velocity[2], ms)};
                const fx from[3] = {actor.pos[0], actor.pos[1], actor.pos[2] + middle};
                const fx to[3] = {from[0] + step[0], from[1] + step[1], from[2] + step[2]};
                const Trace tr = traceAll(world, false, from, to);
                if (tr.startSolid || tr.allSolid)
                {
                    actor.airborne = false; // (nowhere to fall: it stays)
                    actor.velocity[0] = actor.velocity[1] = actor.velocity[2] = 0;
                    actor.groundMover = -1;
                }
                else if (tr.fraction < kFractionOne && tr.normal[2] <= kNormalOne / 10 * 7)
                {
                    // Too steep to stand on (the game's step physics: ground
                    // is a plane whose normal is more than 0.7 up): it slides
                    // off, its way clipped along the plane, as the engine's
                    // fly move does -- hldemo1's Barney, off the catwalk's
                    // broken edge, down to the floor beside it.
                    for (int k = 0; k < 3; ++k)
                        actor.pos[k] = tr.endPos[k] - (k == 2 ? middle : 0);
                    const std::int64_t into = (static_cast<std::int64_t>(actor.velocity[0]) * tr.normal[0] +
                                               static_cast<std::int64_t>(actor.velocity[1]) * tr.normal[1] +
                                               static_cast<std::int64_t>(actor.velocity[2]) * tr.normal[2]) >>
                                              kNormalShift;
                    for (int k = 0; k < 3; ++k)
                        actor.velocity[k] -= static_cast<fx>((into * tr.normal[k]) >> kNormalShift);
                }
                else if (tr.fraction < kFractionOne)
                {
                    actor.pos[0] = tr.endPos[0];
                    actor.pos[1] = tr.endPos[1];
                    actor.pos[2] = tr.endPos[2] - middle;
                    actor.airborne = false;
                    // (Its fall clipped along the floor, as the engine's fly
                    // move clips it: on a slope, what is left goes on along it
                    // -- below, rubbed away by the ground.)
                    const std::int64_t into = (static_cast<std::int64_t>(actor.velocity[0]) * tr.normal[0] +
                                               static_cast<std::int64_t>(actor.velocity[1]) * tr.normal[1] +
                                               static_cast<std::int64_t>(actor.velocity[2]) * tr.normal[2]) >>
                                              kNormalShift;
                    for (int k = 0; k < 2; ++k)
                        actor.velocity[k] -= static_cast<fx>((into * tr.normal[k]) >> kNormalShift);
                    actor.velocity[2] = 0;
                    actor.groundMover = tr.mover;
                    if (tr.mover >= 0)
                    {
                        for (int k = 0; k < 3; ++k)
                            actor.groundAt[k] = w.brushStates[tr.mover].pos[k];
                    }
                }
                else
                {
                    for (int k = 0; k < 3; ++k)
                        actor.pos[k] += step[k];
                }
                return;
            }
            // Sliding on from a fall onto a slope (above): the game's step
            // physics keeps that speed on the ground and its friction rubs it
            // away (sv_friction 4; sv_stopspeed 100: never less than 100 a
            // second of it taken), along the floor as a step goes. hldemo1's
            // Barney, off the catwalk, comes to rest down the slope from where
            // he landed.
            if (actor.groundMover < 0 && (actor.velocity[0] != 0 || actor.velocity[1] != 0))
            {
                const fx flat[3] = {actor.velocity[0], actor.velocity[1], 0};
                const fx speed = fxLength(flat);
                const fx control = speed < fxFromInt(100) ? fxFromInt(100) : speed;
                const fx drop = fxTimesMs(control * 4, ms);
                if (speed <= drop)
                {
                    actor.velocity[0] = actor.velocity[1] = 0;
                }
                else
                {
                    const fx keep = speed - drop;
                    for (int k = 0; k < 2; ++k)
                        actor.velocity[k] =
                            static_cast<fx>((static_cast<std::int64_t>(actor.velocity[k]) * keep) / speed);
                    fx at[3] = {actor.pos[0], actor.pos[1], actor.pos[2]};
                    const int index = static_cast<int>(&actor - w.actors->states);
                    if (walkStep(world, w.actors, index, kWalkStanding, at, fxTimesMs(actor.velocity[0], ms),
                                 fxTimesMs(actor.velocity[1], ms)))
                    {
                        for (int k = 0; k < 3; ++k)
                            actor.pos[k] = at[k];
                    }
                    else
                    {
                        actor.velocity[0] = actor.velocity[1] = 0;
                    }
                }
                return;
            }
            if (actor.groundMover < 0 || actor.groundMover >= w.brushCount)
                return;
            const BrushState &under = w.brushStates[actor.groundMover];
            if (!under.active || !w.movers[actor.groundMover].solid)
            {
                // What they stood on is gone.
                actor.groundMover = -1;
                actor.airborne = true;
                actor.velocity[0] = actor.velocity[1] = actor.velocity[2] = 0;
                return;
            }
            // ... or has moved: so have they. (Unless it was put somewhere --
            // a train on a teleport corner, more than a brush ever moves in a
            // tick: then they stay, and look again for what is under them.)
            for (int k = 0; k < 3; ++k)
            {
                const fx moved = under.pos[k] - actor.groundAt[k];
                if (moved > fxFromInt(64) || moved < -fxFromInt(64))
                {
                    actor.groundMover = -2;
                    return;
                }
            }
            // (Only where the world has room for them, as the game's push
            // moves no one into a wall or a ceiling: one it cannot take along
            // is left where they are, for what comes into them to crush --
            // and falls from there, if there is anywhere to fall: never held
            // in the air. c1a1's scientists, killed in the car going down its
            // shaft, came to rest where they died, above it.)
            const fx moved[3] = {actor.pos[0] + under.pos[0] - actor.groundAt[0],
                                 actor.pos[1] + under.pos[1] - actor.groundAt[1],
                                 actor.pos[2] + under.pos[2] - actor.groundAt[2] + middle};
            if (!positionFree(world, false, moved))
            {
                actor.groundMover = -1;
                actor.airborne = true;
                actor.velocity[0] = actor.velocity[1] = actor.velocity[2] = 0;
                return;
            }
            for (int k = 0; k < 3; ++k)
            {
                actor.pos[k] += under.pos[k] - actor.groundAt[k];
                actor.groundAt[k] = under.pos[k];
            }
        }

        /// Something lying about on a brush -- a weapon, an item -- goes where
        /// the brush goes, as the game's push takes what lies on it:
        /// ba_security2's pistol, lifted to the player on its tray. What is
        /// under it is looked for once (groundMover -2, as a map starts it):
        /// a brush where it lies -- or a little above, one that has begun to
        /// rise this tick, which lifts it onto itself. (When the brush goes,
        /// or is put somewhere, it is left where it is.)
        /// Something tossed falling (MOVETYPE_TOSS: a soda can out of its
        /// machine), traced as a point, under the game's gravity of 800 a
        /// second each second, until it lands -- on a brush that moves, its
        /// ground, to go with it (itemGround).
        /// Something thrown that met a wall (facing `normal`, Q30): its
        /// way turned along it (ClipVelocity).
        HL_COLD __attribute__((noinline)) void itemSlide(ActorState &actor, const std::int32_t *normal)
        {
            std::int64_t into = 0;
            for (int k = 0; k < 3; ++k)
                into += static_cast<std::int64_t>(actor.velocity[k]) * normal[k];
            into >>= 30;
            for (int k = 0; k < 3; ++k)
                actor.velocity[k] -= static_cast<fx>((into * normal[k]) >> 30);
        }
        inline void itemFall(LogicWorld &w, ActorState &actor, int ms)
        {
            if (w.world == nullptr)
                return;
            actor.velocity[2] -= fxFromInt(800) * ms / 1000;
            // (Thrown, as a dead player's box is: MOVETYPE_TOSS, a wall
            // turning it along itself, a floor stopping it.)
            const bool thrown = actor.velocity[0] != 0 || actor.velocity[1] != 0;
            const fx to[3] = {actor.pos[0] + (thrown ? fxTimesMs(actor.velocity[0], ms) : 0),
                              actor.pos[1] + (thrown ? fxTimesMs(actor.velocity[1], ms) : 0),
                              actor.pos[2] + fxTimesMs(actor.velocity[2], ms)};
            const Trace tr = tracePoint(*w.world, actor.pos, to);
            if (tr.startSolid || tr.allSolid)
            {
                actor.airborne = false;
                actor.velocity[0] = actor.velocity[1] = actor.velocity[2] = 0;
                return;
            }
            for (int k = 0; k < 3; ++k)
                actor.pos[k] = tr.endPos[k];
            // (A floor is what faces up more than 0.7.)
            if (thrown && tr.fraction < kFractionOne && tr.hit && tr.normal[2] <= 751619276)
            {
                itemSlide(actor, tr.normal);
                return;
            }
            if (tr.fraction < kFractionOne)
            {
                actor.airborne = false;
                actor.velocity[0] = actor.velocity[1] = actor.velocity[2] = 0;
                actor.groundMover = -1;
                if (tr.mover >= 0 && tr.mover < w.brushCount && w.brushStates != nullptr)
                {
                    actor.groundMover = tr.mover;
                    for (int k = 0; k < 3; ++k)
                        actor.groundAt[k] = w.brushStates[tr.mover].pos[k];
                }
            }
        }

        inline void itemGround(LogicWorld &w, ActorState &actor)
        {
            if (actor.groundMover == -2)
            {
                actor.groundMover = -1;
                // (From 19 up: a brush is met as a crouching person's box.)
                const fx from[3] = {actor.pos[0], actor.pos[1], actor.pos[2] + fxFromInt(19)};
                const fx to[3] = {actor.pos[0], actor.pos[1], actor.pos[2] - fxFromInt(4)};
                const Trace t = tracePoint(*w.world, from, to);
                if (!t.startSolid && t.fraction < kFractionOne && t.mover >= 0 && t.mover < w.brushCount &&
                    t.endPos[2] >= actor.pos[2] - fxFromInt(4))
                {
                    actor.pos[2] = t.endPos[2] > actor.pos[2] ? t.endPos[2] : actor.pos[2];
                    actor.groundMover = t.mover;
                    for (int k = 0; k < 3; ++k)
                        actor.groundAt[k] = w.brushStates[t.mover].pos[k];
                }
                return;
            }
            if (actor.groundMover < 0 || actor.groundMover >= w.brushCount)
                return;
            const BrushState &under = w.brushStates[actor.groundMover];
            // (Gone -- broken, put away -- or gone from under it in one
            // leap, a train taken to its next corner: it falls, as the
            // game's tossed things do once their ground is not there.)
            auto fall = [&]()
            {
                actor.groundMover = -1;
                actor.airborne = true;
                actor.velocity[0] = actor.velocity[1] = actor.velocity[2] = 0;
            };
            if (!under.active || !w.movers[actor.groundMover].solid)
            {
                fall();
                return;
            }
            for (int k = 0; k < 3; ++k)
            {
                const fx moved = under.pos[k] - actor.groundAt[k];
                if (moved > fxFromInt(64) || moved < -fxFromInt(64))
                {
                    fall();
                    return;
                }
            }
            bool moved = false;
            for (int k = 0; k < 3; ++k)
            {
                moved = moved || under.pos[k] != actor.groundAt[k];
                actor.pos[k] += under.pos[k] - actor.groundAt[k];
                actor.groundAt[k] = under.pos[k];
            }
            // (Moved: still on it? A brush that slides away from under it
            // -- a door, a lift going sideways -- leaves it to fall; one it
            // is now over instead is its ground.)
            if (moved)
            {
                // (A line, as a shot meets a brush: by its own box.)
                const fx from[3] = {actor.pos[0], actor.pos[1], actor.pos[2] + fxFromInt(4)};
                const fx to[3] = {actor.pos[0], actor.pos[1], actor.pos[2] - fxFromInt(2)};
                const Shot t = traceShot(*w.world, from, to);
                if (t.fraction <= 0)
                    return;
                if (t.fraction >= kFractionOne)
                    fall();
                else if (t.mover != actor.groundMover)
                {
                    actor.groundMover = t.mover >= 0 && t.mover < w.brushCount ? t.mover : -1;
                    for (int k = 0; k < 3 && actor.groundMover >= 0; ++k)
                        actor.groundAt[k] = w.brushStates[actor.groundMover].pos[k];
                }
            }
        }

        /// The places that hurt (trigger_hurt) hurt whoever is in them, not
        /// the player alone: half a second's worth every half second.
        /// The most trigger volumes the monsters set off that a map may
        /// have looked at in a frame (c1a0e has eight).
#if !HLDS_WITH(DECAY)
        inline constexpr int kMonsterVolumes = 32;
#endif

        /// The triggers the monsters set off (kLogicMonsters): a teleport,
        /// a trigger_once or trigger_multiple, as they are now.
        HL_FULL_APART int monsterVolumesOf(const LogicWorld &w, std::int16_t *out)
#if HL_FULL_HAS_BODY
        {
            int count = 0;
            for (int r = 0; r < w.recordCount && count < kMonsterVolumes; ++r)
            {
                const LogicRecord &record = w.records[r];
                const auto kind = static_cast<LogicKind>(record.kind);
                if (!(record.flags & kLogicMonsters) || w.states[r].dead ||
                    (kind != LogicKind::TriggerTeleport && kind != LogicKind::TriggerOnce &&
                     kind != LogicKind::TriggerMultiple))
                    continue;
                out[count++] = static_cast<std::int16_t>(r);
            }
            return count;
        }
#else
        ;
#endif

        /// A monster that has moved from `from` to where it is now, through
        /// any of `volumes` (CBaseTrigger's touches, for a monster): a
        /// teleport sends it on, a trigger fires. Its box is a person's;
        /// the whole way it went is looked at, as one that falls is fast.
        HL_FULL_APART void monsterVolumes(LogicWorld &w, PlayerState &player, const std::int16_t *volumes, int count,
                                   int index, const fx *from)
#if HL_FULL_HAS_BODY
        {
            ActorState &actor = w.actors->states[index];
            if (!actor.active || actor.ai >= kAiDying)
                return;
            // (Only one that moved: the game's monster touches what it
            // moves into, and one that stands in a trigger, or against
            // it, never sets it off -- ba_power1's guard, by the one the
            // slave runs into to start his death. One a script walks has
            // moved already, in the logic's tick: where it is, it went.)
            if (from[0] == actor.pos[0] && from[1] == actor.pos[1] && from[2] == actor.pos[2] &&
                (actor.script < 0 || actor.scriptPhase != kActorMoving))
                return;
            int lo[3], hi[3];
            for (int k = 0; k < 3; ++k)
            {
                const int a = fxToInt(from[k]), b = fxToInt(actor.pos[k]);
                lo[k] = a < b ? a : b;
                hi[k] = a < b ? b : a;
            }
            lo[0] -= 16, lo[1] -= 16, hi[0] += 16, hi[1] += 16, hi[2] += 72;
            for (int n = 0; n < count; ++n)
            {
                const int r = volumes[n];
                const LogicRecord &record = w.records[r];
                LogicState &state = w.states[r];
                if (state.dead || hi[0] < record.mins[0] || lo[0] > record.maxs[0] || hi[1] < record.mins[1] ||
                    lo[1] > record.maxs[1] || hi[2] < record.mins[2] || lo[2] > record.maxs[2] ||
                    !logicMasterAllows(w, r))
                    continue;
                if (record.kind == static_cast<std::uint8_t>(LogicKind::TriggerTeleport))
                {
                    // (Its feet where the player's would be: the record has
                    // a standing player's middle.)
                    actor.pos[0] = record.move[0];
                    actor.pos[1] = record.move[1];
                    actor.pos[2] = record.move[2] - fxFromInt(36) + fxFromInt(1);
                    // (Where its box is free -- c1a0e's point is under a
                    // ledge -- a little lower if need be: the game's falls
                    // out of such a start, ours would not.)
                    {
                        const bool small = monsterKind(actor.kind).small;
                        const fx lift = small ? kCrouchedFeet : kStandingFeet;
                        for (int down = 0; down <= 64; down += 4)
                        {
                            // (Free there and a little above: what the next
                            // step and the ground check start from.)
                            const fx at[3] = {actor.pos[0], actor.pos[1], actor.pos[2] + lift - fxFromInt(down)};
                            const fx above[3] = {at[0], at[1], at[2] + fxFromInt(2)};
                            if (!traceAll(*w.world, small, at, at).startSolid &&
                                !traceAll(*w.world, small, above, above).startSolid)
                            {
                                actor.pos[2] -= fxFromInt(down);
                                break;
                            }
                        }
                    }
                    for (fx &v : actor.velocity)
                        v = 0;
                    actor.yaw = static_cast<std::uint16_t>(record.extra[0]);
                    // (Off the ground, as the game's teleport leaves it: it
                    // falls from there to whatever is under it.)
                    if (AiMonster *mind = aiFind(*w.actors, index))
                        mind->inAir = true;
                    return;
                }
                if (state.timer >= 0)
                    continue;
                logicUseTargets(w, player, r, kUseToggle, 0);
                if (record.kind == static_cast<std::uint8_t>(LogicKind::TriggerOnce) || record.waitMs < 0)
                    state.dead = true;
                else
                    state.timer = record.waitMs;
            }
        }
#else
        ;
#endif

        inline void hurtPlaces(LogicWorld &w, PlayerState &player)
        {
            ActorWorld &a = *w.actors;
            // (A match has nobody but the players: nobody to look for.)
            bool any = false;
            for (int i = 0; i < a.count && !any; ++i)
                any = a.states[i].active && canBeHurt(a.states[i].kind);
            if (!any)
                return;
            const RecordList hurts = recordsOf(w, kWalkHurts);
            for (int h = 0; h < hurts.count; ++h)
            {
                const int r = hurts[h];
                const LogicRecord &record = w.records[r];
                if (record.kind != static_cast<std::uint8_t>(LogicKind::TriggerHurt))
                    continue;
                LogicState &state = w.states[r];
                if (state.dead || state.running || !logicMasterAllows(w, r))
                    continue;
#if HLDS_WITH(OPFOR) && !defined(HLDS_CHILD) // (the campaign's end only)
                // (The gene worm's claw: its blow every two seconds.)
                const bool claw = (record.extra[2] & kGeneWormHit) != 0;
                const int damage = claw ? geneWormHit(w, record) : static_cast<std::int32_t>(record.extra[0]) / 2;
#else
                const int damage = static_cast<std::int32_t>(record.extra[0]) / 2;
#endif
                if (damage <= 0)
                    continue;
                for (int i = 0; i < a.count; ++i)
                {
                    ActorState &actor = a.states[i];
                    if (!actor.active || actor.hurtMs > 0 || actor.ai >= kAiDying || actor.script >= 0 ||
                        !canBeHurt(actor.kind))
                        continue;
#if HLDS_WITH(DECAY)
                    if (coopPlayerOf(a, i) >= 0)
                        continue; // (a player's own console sees to it)
#endif
#if HLDS_WITH(OPFOR) && !defined(HLDS_CHILD)
                    if (claw && isOpForIn(actor.kind, kOpForBeasts))
                        continue; // (not the worm itself)
#endif
                    // (Its box against the place's: about a person's.)
                    const int x = fxToInt(actor.pos[0]), y = fxToInt(actor.pos[1]), z = fxToInt(actor.pos[2]);
                    if (x + 16 < record.mins[0] || x - 16 > record.maxs[0] || y + 16 < record.mins[1] ||
                        y - 16 > record.maxs[1] || z + 72 < record.mins[2] || z > record.maxs[2])
                        continue;
                    // (... and, for a place that is not a box, in its brush:
                    // of1a2's fence's hurt is a thin L along two sides, whose
                    // box takes in where Otis waits. The game tests the
                    // middle of what touches against the brush's hull for its
                    // size: the crouched player's for what is no higher or
                    // wider than that, the standing one's for the rest --
                    // here for what is larger too.)
                    int half = 16, height = 72;
                    const bool small = actorGameSize(actor.kind, half, height) && half <= 18 && height <= 36;
                    const fx middle[3] = {actor.pos[0], actor.pos[1], actor.pos[2] + fxFromInt(small ? 18 : 36)};
                    if (!detail::inVolumeBrush(w, record, middle, small))
                        continue;
#if HLDS_WITH(OPFOR) && !defined(HLDS_CHILD)
                    if (claw)
                    {
                        actor.hurtMs = 2000;
                        monsterHurt(w, i, damage, false, kHitBody, kDmgCrush, kAiNone);
                        clawStrikeHeard(w, actor.pos);
                        continue;
                    }
#endif
                    actor.hurtMs = 500;
                    monsterHurt(w, i, damage, false);
                    // (What it sets off, they set off too -- of3a2's thump of
                    // the scientist landing -- unless it is the player's alone,
                    // the game's SF_TRIGGER_HURT_CLIENTONLYFIRE.)
                    if (record.target != 0 && !(record.flags & kLogicNoMonsters) && !(state.bits & 1))
                    {
                        state.bits |= 1;
                        logicUseTargets(w, player, r, kUseToggle, 0);
                    }
                }
            }
        }

        /// A door or a train that hurts (its "dmg") and is on the move hurts
        /// whoever it has come into -- not whoever rides it -- half a
        /// second's worth every half second: it does not push them, as the
        /// game's would, so it is never held up by them either.
        inline void crushPlaces(LogicWorld &w)
        {
            ActorWorld &a = *w.actors;
            const RecordList crushes = recordsOf(w, kWalkCrushes);
            for (int c = 0; c < crushes.count && w.movers != nullptr; ++c)
            {
                const int r = crushes[c];
                const LogicRecord &record = w.records[r];
                const LogicState &state = w.states[r];
                const auto kind = static_cast<LogicKind>(record.kind);
                if (record.damage == 0 || record.brush == kNoBrush || state.dead ||
                    (kind != LogicKind::Door && kind != LogicKind::DoorRotating && kind != LogicKind::Train) ||
                    (state.move != MoveState::GoingUp && state.move != MoveState::GoingDown))
                    continue;
                const MoverHull &mover = w.movers[record.brush];
                if (!mover.solid || !w.brushStates[record.brush].active)
                    continue;
                for (int i = 0; i < a.count; ++i)
                {
                    ActorState &actor = a.states[i];
                    if (!actor.active || actor.hurtMs > 0 || actor.ai >= kAiDying || !canBeHurt(actor.kind) ||
                        actor.groundMover == static_cast<std::int16_t>(record.brush))
                        continue;
#if HLDS_WITH(DECAY)
                    if (coopPlayerOf(a, i) >= 0)
                        continue; // (a player's own console sees to it)
#endif
                    const fx middle[3] = {actor.pos[0], actor.pos[1], actor.pos[2] + fxFromInt(36)};
                    if (!nearMover(mover, false, middle, middle))
                        continue;
                    fx local[3];
                    toMoverSpace(mover, middle, local);
                    if (hullPositionFree(mover.standing, local))
                        continue;
                    // Only a step's height into its floor: lifted onto it, and
                    // taken along, as the game's push lifts what stands in what
                    // rises under it -- ba_elevator's scientists, stood on the
                    // stand-in lift a little lower than the real one put round
                    // them. (The people and what stands like them ride it.)
                    bool lifted = false;
                    for (int up = 1; up <= 18 && !lifted; ++up)
                    {
                        const fx raised[3] = {local[0], local[1], local[2] + fxFromInt(up)};
                        const fx above[3] = {middle[0], middle[1], middle[2] + fxFromInt(up)};
                        // (Room for them there, in the world and among the
                        // other brushes: one the push would press into a ceiling
                        // or another brush is crushed -- c1a1's vat door, coming
                        // up into its lift car.)
                        if (!hullPositionFree(mover.standing, raised) || !positionFree(*w.world, false, above))
                            continue;
                        actor.pos[2] += fxFromInt(up);
                        actor.groundMover = static_cast<std::int16_t>(record.brush);
                        actor.airborne = false;
                        actor.velocity[2] = 0;
                        for (int k = 0; k < 3; ++k)
                            actor.groundAt[k] = w.brushStates[record.brush].pos[k];
                        lifted = true;
                    }
                    if (lifted)
                        continue;
                    actor.hurtMs = 500;
                    monsterHurt(w, i, record.damage, false, kHitGeneric, kDmgCrush, kAiNone);
                }
            }
        }

        /// What fights and comes into a trigger_monsterjump, on its feet, is
        /// thrown: the volume's velocity, as the AI's own leap does it.
        inline void monsterJumps(LogicWorld &w)
        {
            ActorWorld &a = *w.actors;
            const RecordList jumps = recordsOf(w, kWalkJumps);
            for (int j = 0; j < jumps.count; ++j)
            {
                const int r = jumps[j];
                const LogicRecord &record = w.records[r];
                if (record.kind != static_cast<std::uint8_t>(LogicKind::MonsterJump) || w.states[r].dead ||
                    !w.states[r].running)
                    continue;
                for (int i = 0; i < a.count; ++i)
                {
                    ActorState &actor = a.states[i];
                    if (!actor.active || actor.ai >= kAiDying || actor.script >= 0 || !actorThinks(actor.kind) ||
                        isPerson(actor.kind))
                        continue;
                    AiMonster *mind = aiOf(a, i);
                    if (mind == nullptr || mind->inAir)
                        continue;
                    const int x = fxToInt(actor.pos[0]), y = fxToInt(actor.pos[1]), z = fxToInt(actor.pos[2]);
                    if (x + 16 < record.mins[0] || x - 16 > record.maxs[0] || y + 16 < record.mins[1] ||
                        y - 16 > record.maxs[1] || z + 72 < record.mins[2] || z > record.maxs[2])
                        continue;
                    for (int k = 0; k < 3; ++k)
                        actor.velocity[k] = record.move[k];
                    mind->inAir = true;
                    actor.ai = kAiLeap;
                }
            }
        }
    } // namespace detail

    /// The player takes what lies at actor `index`, if it is of any use to
    /// them: it is theirs, it is heard, it is gone from where it lay, and
    /// what taking it sets off is set off. False if it was of no use.
    inline bool itemPickUp(LogicWorld &w, PlayerState &player, int index)
    {
        ActorWorld &a = *w.actors;
        ActorState &actor = a.states[index];
        // An air tank stays where it is: it gives the player all the air
        // there is (the game's twelve seconds), and again half a minute on.
        if (actor.item == static_cast<std::uint8_t>(ItemKind::Airtank))
        {
            if (actor.cooldownMs > 0)
                return false;
            player.underMs = 0;
            actor.cooldownMs = kAirtankRechargeMs;
            // (Its own sound, from where it is: airtank.cpp's TankTouch.)
            if (w.heard != nullptr)
                w.heard->add(CommonSound::AirTank, actor.pos, 127, kRadiusLarge);
            if (actor.fires != 0)
                logicFire(w, player, actor.fires, -1, kUseToggle, 0);
            return true;
        }
        if (!detail::itemTakeAt(w, player, index, a.got))
            return false;
        if (actor.item == static_cast<std::uint8_t>(ItemKind::SodaCan))
        {
            // Its machine may give another now (the can tells its owner,
            // CanTouch: frags 0); no sound of its own. Back to waiting,
            // dormant, for the machine to give again.
            for (int r = 0; r < w.recordCount; ++r)
            {
                if (w.records[r].kind == static_cast<std::uint8_t>(LogicKind::Beverage) &&
                    w.records[r].extra[1] == static_cast<std::uint32_t>(index) + 1)
                    w.states[r].phase = 0;
            }
            if (w.achievements != nullptr)
                w.achievements->push(AchEventType::Soda, 0);
            actor.flags |= kActorDormant;
            actor.active = false;
            actorPlaceBox(a, index);
            return true;
        }
        a.got |= kGotItem | gotPicture(actor.item);
        if (w.achievements != nullptr)
            w.achievements->push(AchEventType::Picked, 0, actor.item);
        if (actor.item == static_cast<std::uint8_t>(ItemKind::Suit))
        {
            // Not a sound of its own: the suit says it is on (CItemSuit's
            // EMIT_SOUND_SUIT, at the suit's volume), and has nothing else
            // to say until that is done (a hurt said now would cut it off).
            const std::uint32_t word = a.records != nullptr && index < a.recordCount ? a.records[index].item : 0;
            const int line = itemSuitLine(word);
            SuitVoice &suit = player.suit;
            if (line >= 0 && !suit.silent && w.heard != nullptr)
            {
                w.heard->add(static_cast<std::uint16_t>(line), nullptr, 32, kRadiusEverywhere,
                             kSoundSentence | kSoundOwn, 100);
                // (Its length, as the game's words say it: about 11 s, or 40.)
                suit.waitMs = (word & kItemSuitShort) ? 11000 : 40000;
            }
        }
        else if (w.heard != nullptr)
        {
            // (A weaponbox is a gun's sound, as CWeaponBox::Touch plays it.)
            const auto item = static_cast<ItemKind>(actor.item);
            w.heard->add(item == ItemKind::HealthKit ? CommonSound::MedKit
                         : (item == ItemKind::GlockClip || item == ItemKind::Buckshot ||
                            item == ItemKind::Mp5Clip || item == ItemKind::AmmoBox ||
                            item == ItemKind::ArGrenades || item == ItemKind::Ammo357 || item == ItemKind::Bolts ||
                            item == ItemKind::RpgClip || item == ItemKind::GaussClip ||
                            (HLDS_WITH(OPFOR) && (item == ItemKind::Ammo556 || item == ItemKind::Ammo762 ||
                                                  item == ItemKind::EagleClip)))
                             ? CommonSound::AmmoPickup
                             : CommonSound::GunPickup,
                         nullptr);
        }
        actor.active = false;
        actorPlaceBox(a, index);
        // What taking it sets off (the suit opens the way on).
        if (actor.fires != 0)
            logicFire(w, player, actor.fires, -1, kUseToggle, 0);
        return true;
    }

    namespace detail
    {
        inline void tankTick(LogicWorld &w, PlayerState &player, int index, int ms);
        inline void mortarTick(LogicWorld &w, PlayerState &player, int index, int ms);
    }

    inline void xenTick(LogicWorld &w, PlayerState &player, int ms); // (HlXen.hpp)

    namespace detail
    {
        /// The sentence of the map's that `line` of the suit's is: -1 for a
        /// power line in a map that has none (one with no battery, or cooked
        /// before it had them).
        inline int suitLineOf(const LogicWorld &w, int line)
        {
            if (line < kSuitPower0)
                return line;
            const int first = w.level != nullptr && w.level->header != nullptr ? w.level->header->powerLines : 0;
            return first != 0 ? first - 1 + line - kSuitPower0 : -1;
        }

        /// CheckSuitUpdate: the suit's next line, once the last has had its
        /// three and a half seconds (SUITUPDATETIME). The lines are the map's
        /// first sentences (SuitLine), but for its power's (suitLineOf).
        inline void suitTick(LogicWorld &w, PlayerState &player, int ms)
        {
            SuitVoice &suit = player.suit;
            for (std::int32_t &again : suit.againMs)
                again = again > ms ? again - ms : 0;
            for (std::uint16_t &again : player.powerMs.value)
                again = static_cast<std::uint16_t>(again > ms ? again - ms : 0);
            if (suit.waitMs > 0)
                suit.waitMs -= ms;
            if (suit.waitMs > 0 || suit.queue[0] < 0 || player.health <= 0)
                return;
            const int sentence = suitLineOf(w, suit.queue[0]);
            // (At the game's suitvolume, a quarter of full; half the time a
            // little higher, 98 to 104: EMIT_SOUND_SUIT. The chance is the
            // logic's, looked at and not drawn: what the logic does next
            // stays as it would have been.)
            if (sentence >= 0 && w.heard != nullptr)
            {
                const std::uint32_t roll = (w.effectSeed + static_cast<std::uint32_t>(suit.queue[0])) * 2654435761u >> 8;
                w.heard->add(static_cast<std::uint16_t>(sentence), nullptr, 32, kRadiusEverywhere,
                             kSoundSentence | kSoundOwn, (roll & 1) ? 98 + static_cast<int>((roll >> 1) % 7) : 100);
            }
            for (int i = 0; i < 3; ++i)
                suit.queue[i] = suit.queue[i + 1];
            suit.queue[3] = -1;
            suit.waitMs = sentence >= 0 ? 3500 : 0;
        }

        /// The player in pieces (GibMonster: CGib::SpawnRandomGibs from
        /// their box, a head among them), and the sound of it.
        inline void playerGibs(LogicWorld &w, PlayerState &player)
        {
            player.gib.value = 0;
            ActorWorld &a = *w.actors;
            if (w.heard != nullptr)
                w.heard->add(CommonSound::BodySplat, player.origin);
            const int pieces = gibPieces(a, a.humanGibs);
            if (pieces == 0)
                return;
            for (int n = 0; n < 4; ++n)
            {
                fx at[3], velocity[3];
                for (int k = 0; k < 3; ++k)
                {
                    const fx span = k == 2 ? fxFromInt(72) : fxFromInt(32);
                    at[k] = player.origin[k] - span / 2 + static_cast<fx>((static_cast<std::int64_t>(span) * (aiRandom(a) & 255)) >> 8);
                    velocity[k] = fxFromInt(aiRandomLong(a, -100, 100)) * 7 / 10;
                }
                velocity[2] = fxFromInt(aiRandomLong(a, 200, 300)) * 7 / 10;
                // (The first is the head: body 0 of the gibs.)
                Gib &gib = gibAdd(a, a.humanGibs, n == 0 ? 0 : 1 + aiRandomLong(a, 0, pieces > 2 ? pieces - 2 : 0), at,
                                  velocity, (6000 + aiRandomLong(a, 0, 2000)) * a.lifePercent / 100);
                gib.yaw = static_cast<std::uint16_t>(aiRandom(a));
                gib.spin = static_cast<std::int16_t>(40 + aiRandomLong(a, 0, 59));
                effectAdd(a, kEffectBlood, at, nullptr, 0, 300);
            }
        }

        /// CTriggerPush::Touch, for the monsters: a push that stays on
        /// carries whoever stands in it along the ground at its speed (their
        /// base velocity) -- c1a1c's crabs out from under the monstermakers
        /// that drop them. (Upwards, and the pushes that go once, are the
        /// player's.)
        /// A monster carried by a push (its basevelocity, in the engine's
        /// SV_FlyMove): along the push and along what it meets, but never
        /// up a step -- a lip of two units holds it. `feet` moved.
        inline void pushSlide(const MoveWorld &world, ActorWorld &a, int index, bool small, fx *feet, fx dx, fx dy)
        {
            const fx lift = small ? kCrouchedFeet : kStandingFeet;
            fx move[2] = {dx, dy};
            for (int bump = 0; bump < 2 && (move[0] != 0 || move[1] != 0); ++bump)
            {
                const fx from[3] = {feet[0], feet[1], feet[2] + lift};
                const fx to[3] = {from[0] + move[0], from[1] + move[1], from[2]};
                const Trace t = walkerTrace(world, &a, index, small, from, to);
                if (t.startSolid)
                    return;
                feet[0] = t.endPos[0];
                feet[1] = t.endPos[1];
                if (t.fraction >= kFractionOne)
                    return;
                // (What is left of it, along the plane met.)
                const std::int64_t rest = kFractionOne - t.fraction;
                fx left[2];
                for (int k = 0; k < 2; ++k)
                    left[k] = static_cast<fx>((static_cast<std::int64_t>(move[k]) * rest) >> kFractionShift);
                const std::int64_t into =
                    (static_cast<std::int64_t>(left[0]) * t.normal[0] + static_cast<std::int64_t>(left[1]) * t.normal[1]) >>
                    kNormalShift;
                for (int k = 0; k < 2; ++k)
                    move[k] = left[k] - static_cast<fx>((into * t.normal[k]) >> kNormalShift);
            }
        }

        inline void monsterPushes(LogicWorld &w, int ms)
        {
            ActorWorld &a = *w.actors;
            const RecordList pushes = recordsOf(w, kWalkPushes);
            for (int p = 0; p < pushes.count; ++p)
            {
                const int i = pushes[p];
                const LogicRecord &record = w.records[i];
                const LogicState &state = w.states[i];
                if (record.kind != static_cast<std::uint8_t>(LogicKind::TriggerPush) || state.running || state.dead ||
                    (record.flags & kLogicFireOnce) || !logicMasterAllows(w, i))
                    continue;
                const fx dx = fxTimesMs(record.move[0], ms);
                const fx dy = fxTimesMs(record.move[1], ms);
                if (dx == 0 && dy == 0)
                    continue;
                for (int n = 0; n < a.count; ++n)
                {
                    ActorState &actor = a.states[n];
                    if (!actor.active || !isMonster(actor.kind) || actor.ai >= kAiDying || actor.script >= 0 ||
                        isTurret(actor.kind))
                        continue;
                    fx lo[3], hi[3];
                    targetBox(actor, lo, hi);
                    if (hi[0] < fxFromInt(record.mins[0]) || lo[0] > fxFromInt(record.maxs[0]) ||
                        hi[1] < fxFromInt(record.mins[1]) || lo[1] > fxFromInt(record.maxs[1]) ||
                        hi[2] < fxFromInt(record.mins[2]) || lo[2] > fxFromInt(record.maxs[2]))
                        continue;
                    fx feet[3] = {actor.pos[0], actor.pos[1], actor.pos[2]};
                    const int hull = monsterHull(actor.kind);
                    // (One the size of a squid keeps to where its hull has room:
                    // walkStep's own test for it.)
                    if (hull == kWalkLarge ? walkStep(*w.world, &a, n, hull, feet, dx, dy) :
                                             (pushSlide(*w.world, a, n, hull == kWalkCrouched, feet, dx, dy), true))
                    {
                        for (int k = 0; k < 3; ++k)
                            actor.pos[k] = feet[k];
                        actorPlaceBox(a, n);
                    }
                }
            }
        }
    } // namespace detail

    /// Item `i`, if the player touches it: taken (or, in a match,
    /// wanted: whoever runs the game says who has it).
    inline void itemTouch(LogicWorld &w, PlayerState &player, int i)
    {
        ActorWorld &a = *w.actors;
        const ActorState &actor = a.states[i];
        // The game's boxes, as the engine touches them: an item's and
        // ammunition's 32 across and 16 high (CItem::Spawn's UTIL_SetSize)
        // with the unit the engine puts round every box; a weapon's 48
        // across and 16 high, with none (CBasePlayerItem's own
        // SetObjectCollisionBox); a weaponbox's 32 by 16. The player's box
        // has the engine's unit too. (A crouch in front of hldemo2's low
        // shelf of grenades reaches them.)
        const ItemKind kind = static_cast<ItemKind>(actor.item);
        // (A soda can, until it may be taken: CanThink, half a second on.)
        if (kind == ItemKind::SodaCan && actor.cooldownMs > 0)
            return;
        const bool weapon = itemIsWeapon(kind), box = kind == ItemKind::Weaponbox;
#if HLDS_WITH(DECAY)
        // (An alien slave takes nothing.)
        if (slavePlayers)
            return;
        // (A weapon put there for one of the two is theirs alone.)
        if (weapon && activeGame == kGameDecay && a.records != nullptr && i < a.recordCount &&
            !detail::isFor(w, player,
                           (a.records[i].flags & kItemForFirst)    ? kForFirst
                           : (a.records[i].flags & kItemForSecond) ? kForSecond
                                                                   : 0))
            return;
#endif
        // (A weaponbox only once it is down: CWeaponBox::Touch.)
        if (box && actor.airborne)
            return;
        const fx half = fxFromInt(weapon ? 24 : (box ? 16 : 17));
        const fx below = weapon || box ? 0 : fxFromInt(1);
        const fx height = fxFromInt(weapon || box ? 16 : 17);
        if (player.health <= 0 || !detail::touchesPlayer(player, actor.pos, half, height, below, fxFromInt(1)))
            return;
        if (a.shared)
        {
            // Everybody's: wanted, if it would be of any use (tried on a
            // copy), and whoever runs the game says who has it (itemPickUp,
            // then). (On a copy of what they carry, the Arsenal too.)
            PlayerState trial = player;
            Arsenal trialArsenal = player.arsenal != nullptr ? *player.arsenal : Arsenal();
            trial.arsenal = player.arsenal != nullptr ? &trialArsenal : nullptr;
            std::uint32_t got = 0;
            // (Weapons stay: a weapon only for who has not got it -- what is
            // with it is not taken by who has.) (A box a player left -- a
            // dormant one of the map's -- is taken whatever it holds:
            // HlNetGame.hpp's netBoxTake.)
            if (a.wanted == -1 &&
                ((box && a.records != nullptr && i < a.recordCount && (a.records[i].flags & kActorDormant)) ||
                 (detail::itemTakeAt(w, trial, i, got) && (!w.weaponsStay.value || !weapon || (got & kGotWeapon)))))
                a.wanted = static_cast<std::int16_t>(i);
        }
        else
            itemPickUp(w, player, i);
    }

    /// The items the player stands in, taken before the frame's triggers
    /// run: in the game a player's touches come one after another, and one
    /// put down on an item inside a teleport (ba_tram1's suit, under the
    /// start) has the item before the teleport takes them away. (monstersTick
    /// does the same again after the logic, for what the frame brought them to.)
    inline void itemsTouch(LogicWorld &w, PlayerState &player)
    {
        if (w.actors == nullptr)
            return;
        ActorWorld &a = *w.actors;
        for (int i = 0; i < a.count; ++i)
        {
            if (!a.states[i].active || a.states[i].kind != static_cast<std::uint8_t>(ActorKind::Item))
                continue;
            // (What it lies on, looked for before anything has moved this
            // tick: a brush that rises at once is under it, not over it.)
            if (a.states[i].groundMover == -2 && w.world != nullptr && w.brushStates != nullptr && w.movers != nullptr)
                detail::itemGround(w, a.states[i]);
            itemTouch(w, player, i);
        }
    }

#if HLDS_WITH(DECAY)
    namespace detail
    {
        inline void projectilesTick(LogicWorld &w, PlayerState &player, int ms);

        /// The partner's console: the monsters are the host's, and shown as
        /// it says (HlCoopSync.hpp). What is this console's is what its own
        /// player lets go, picks up and draws on, and what is only for show.
        inline void guestTick(LogicWorld &w, PlayerState &player, int ms)
        {
            ActorWorld &a = *w.actors;
            if (a.ai != nullptr)
            {
                a.ai->player = &player;
                a.ai->now += ms;
            }
            piecesTick(a, *w.world, ms);
            decalsTick(a, ms);
            const RecordList makers = recordsOf(w, kWalkMakers);
            for (int n = 0; n < makers.count; ++n)
            {
                const auto kind = static_cast<LogicKind>(w.records[makers[n]].kind);
                if (kind == LogicKind::HealthCharger || kind == LogicKind::SuitCharger)
                    chargerTick(w, player, makers[n], ms);
            }
            for (int i = 0; i < a.count; ++i)
                if (a.states[i].active && a.states[i].kind == static_cast<std::uint8_t>(ActorKind::Item))
                    itemTouch(w, player, i);
            projectilesTick(w, player, ms);
            effectsTick(w, player, ms);
        }
    } // namespace detail
#endif

    inline void monstersTick(LogicWorld &w, PlayerState &player, int ms)
    {
        if (w.actors == nullptr || w.world == nullptr)
            return;
        ActorWorld &a = *w.actors;
        // (The worker's questions' clock: how long their answers take.)
        if (a.think != nullptr)
            ++a.think->frame;
        {
            // (Each part timed in a build that measures it: HlProfileParts.hpp.)
            HL_LOGIC_PART(Hazards);
#if !defined(HLDS_CHILD) || HLDS_WITH(DECAY)
            // (Never in a match, which is all another console sent the game
            // plays: SuitVoice::silent.)
            detail::suitTick(w, player, ms);
#endif
            if (player.gib.value != 0)
                detail::playerGibs(w, player);
#if HLDS_WITH(DECAY)
            if (w.coop.value.guest)
            {
                detail::guestTick(w, player, ms);
                return;
            }
#endif
            if (w.records != nullptr && w.states != nullptr)
                detail::monsterPushes(w, ms);
            // (Looked at eight times a second: nothing stays in such a place
            // for less.)
            a.hurtLookMs -= ms;
            if (a.hurtLookMs <= 0 && w.records != nullptr && w.states != nullptr)
            {
                a.hurtLookMs = 125;
                detail::hurtPlaces(w, player);
                detail::monsterJumps(w);
            }
            // (Each frame: a door can be through someone in less than an
            // eighth of a second.)
            if (w.records != nullptr && w.states != nullptr)
                detail::crushPlaces(w);
            xenTick(w, player, ms);
            for (int k = 0; k < 3; ++k)
                a.foe[k] = player.origin[k];
            // The bodies that fade: on towards nothing, and gone at the end.
            for (int i = 0; i < a.count; ++i)
            {
                ActorState &body = a.states[i];
                const int left = body.active ? corpseFadeLeft(body) : -1;
                if (left < 0)
                    continue;
                if (left <= ms)
                {
                    body.active = false;
                    body.flags &= static_cast<std::uint8_t>(~kActorSolid);
                    actorPlaceBox(a, i);
                }
                else
                {
                    body.cooldownMs += ms;
                }
            }
        }
        {
            HL_LOGIC_PART(AiWorld);
            aiWorldTick(w, player, ms);
#if HLDS_WITH(DECAY)
            if (a.ai != nullptr && a.ai->coop != nullptr)
            {
                a.ai->coop->monsters = true;
                coopLook(w);
            }
#endif
            if (a.noiseMs > 0)
                a.noiseMs -= ms;
            if (a.speakMs > 0)
                a.speakMs -= ms;
        }
        {
            HL_LOGIC_PART(Pieces);
            // The small things in flight; a casing rings as it lands (brass, or
            // a shotgun's shell: TE_BOUNCE_SHELL and TE_BOUNCE_SHOTSHELL).
            int shard = -1;
            fx shardSpeed = 0;
            const int rang = piecesTick(a, *w.world, ms, &shard, &shardSpeed);
            if ((rang & 1) && w.heard != nullptr)
                w.heard->add(CommonSound::Shell, nullptr, 70, kRadiusSmall);
            if ((rang & 2) && w.heard != nullptr)
                w.heard->add(CommonSound::ShotShell, nullptr, 70, kRadiusSmall);
            // ... and a shard of something broken, one landing in six.
            if (shard >= 0)
                detail::shardHeard(w, pieceMaterial(a.pieces[shard]), a.pieces[shard].pos, shardSpeed, a.pieces[shard].spin);
            decalsTick(a, ms);
        }
        {
            HL_LOGIC_PART(Makers);
            const RecordList makers = recordsOf(w, kWalkMakers);
            for (int n = 0; n < makers.count; ++n)
            {
                const int i = makers[n];
                const auto kind = static_cast<LogicKind>(w.records[i].kind);
                if (kind == LogicKind::Maker)
                    detail::makerTick(w, player, i, ms);
                else if (kind == LogicKind::HealthCharger || kind == LogicKind::SuitCharger)
                    detail::chargerTick(w, player, i, ms);
                else if (kind == LogicKind::Tank)
#if HLDS_WITH(DECAY)
                    detail::tankTick(w, coopNearest(w, player, w.states[i].base), i, ms);
#else
                    detail::tankTick(w, player, i, ms);
#endif
                else if (kind == LogicKind::MortarField)
                    detail::mortarTick(w, player, i, ms);
                else if (kind == LogicKind::Repel)
                {
                    // (The soldiers' family's: without it, a map has none to send.)
                    aiFamiliesReady();
                    if (familyHooks.repelTick != nullptr)
                        familyHooks.repelTick(w, player, i, ms);
                }
            }
        }
        {
            HL_LOGIC_PART(Actors);
            // (The triggers the monsters set off, as they are this frame. Not on
            // a DS sent the game: a match has no monsters, and it has no room
            // to spare.)
            std::int16_t volumes[detail::kMonsterVolumes];
            const int volumeCount =
                fullGuest() && w.records != nullptr && w.states != nullptr ? detail::monsterVolumesOf(w, volumes) : 0;
#if HLDS_WITH(DECAY)
            PlayerState &host = player;
            const bool two = a.ai != nullptr && a.ai->coop != nullptr;
#endif
            for (int i = 0; i < a.count; ++i)
            {
                ActorState &actor = a.states[i];
                if (!actor.active)
                    continue;
#if HLDS_WITH(DECAY)
                // (Of two, whoever it minds. What lies about is nobody's.)
                PlayerState &player =
                    two && actor.kind != static_cast<std::uint8_t>(ActorKind::Item) ? coopTurnOf(w, i) : host;
#endif
                // (The places that hurt and the movers that crush wait this
                // long before they hurt them again: whoever they are.)
                if (actor.hurtMs > 0)
                    actor.hurtMs -= ms;
#if HLDS_WITH(OPFOR)
                // (A shock bolt's glow shell: as long as it was given, and
                // gone at once when it dies, as the game clears it then.)
                if (actor.shellMs.value != 0)
                    actor.shellMs.value = actor.ai >= kAiDying || actor.shellMs.value <= ms
                                              ? 0
                                              : static_cast<std::uint16_t>(actor.shellMs.value - ms);
#endif
                if (actor.kind == static_cast<std::uint8_t>(ActorKind::Item))
                {
                    if (actor.item == static_cast<std::uint8_t>(ItemKind::SodaCan))
                        actor.cooldownMs = actor.cooldownMs > ms ? actor.cooldownMs - ms : 0;
                    // (Any of them, its ground gone: a can out of its
                    // machine, ammo off a crate that broke.)
                    if (actor.airborne)
                    {
                        detail::itemFall(w, actor, ms);
                        actorPlaceBox(a, i);
                    }
                    if (w.brushStates != nullptr && w.movers != nullptr)
                        detail::itemGround(w, actor);
                    itemTouch(w, player, i);
                    continue;
                }
                if (isTurret(actor.kind))
                {
                    detail::turretTick(w, player, i, ms);
                    actor.lastFrame = actor.frame;
                    actorPlaceBox(a, i);
                    continue;
                }
                if (isMine(actor.kind))
                {
                    detail::mineTick(w, player, i, ms);
                    continue;
                }
#if HLDS_WITH(OPFOR)
                if (isOpForIn(actor.kind, kOpForPlants))
                {
                    detail::sporePlantTick(w, player, i, ms);
                    continue;
                }
#ifndef HLDS_CHILD
                if (actor.kind == static_cast<std::uint8_t>(ActorKind::NuclearBomb))
                {
                    detail::nuclearBombTick(w, player, i, ms);
                    continue;
                }
#endif
#endif
                // (Whoever a barnacle has hold of is where it has them.)
                if (aiHeld(a, i) && !actorThinks(actor.kind))
                {
                    actor.lastFrame = actor.frame;
                    actorPlaceBox(a, i);
                    continue;
                }
                // (A monster_generic too, as the game's MOVETYPE_STEP: ba_elevator's
                // two scientists ride the lift down -- left behind, they were hurt,
                // and that loses the game; ba_security2's cart worker, of the
                // hologram's shape, rides the platform that walks her beside it.)
                if (isPerson(actor.kind) || actor.kind == static_cast<std::uint8_t>(ActorKind::Gman) ||
                    actor.kind == static_cast<std::uint8_t>(ActorKind::Generic))
                {
                    // (They stand on what is under them -- a lift, a train -- and
                    // go where it goes, or fall: in a scene too, as the game's push
                    // takes whoever stands on it, unless the scene is walking them
                    // to its mark -- ba_elevator's scientists play theirs in the
                    // lift as it goes down.)
                    if ((actor.script < 0 || actor.scriptPhase != kActorMoving) &&
                        actor.kind != static_cast<std::uint8_t>(ActorKind::Sitter) &&
                        w.brushStates != nullptr && w.movers != nullptr && !aiHeld(a, i))
                    {
                        detail::peopleGround(w, actor, ms);
                        if (actor.airborne)
                        {
                            actorPlaceBox(a, i);
                            continue;
                        }
                    }
                }
                if (!actorThinks(actor.kind))
                    continue;
                // (Where it was before what carries it and its own legs moved
                // it: what it moved into, it touches.)
                const fx was[3] = {actor.pos[0], actor.pos[1], actor.pos[2]};
                // (Only one on a brush, or yet to look: one on the world has
                // nothing to ride.)
                if (actor.groundMover != -1)
                    aiRide(w, player, i);
                aiTick(w, player, i, ms);
                if (volumeCount > 0)
                    detail::monsterVolumes(w, player, volumes, volumeCount, i, was);
                actor.lastFrame = actor.frame;
                actorPlaceBox(a, i);
            }
#if HLDS_WITH(DECAY)
            if (two)
                coopTurn(w, 0);
#endif
        }
        {
            HL_LOGIC_PART(Shots);
            detail::projectilesTick(w, player, ms);
            effectsTick(w, player, ms);
        }
#if HLDS_WITH(DECAY)
        if (a.ai != nullptr && a.ai->coop != nullptr)
            a.ai->coop->monsters = false;
#endif
    }

    // ------------------------------------------------------------- weapons

    /// What each gun is, in numbers: the game's (its weapons' own source,
    /// dlls/*.cpp and cl_dll/ev_hldm.cpp).
    struct GunKind
    {
        int holds;     ///< rounds in a clip
        int reloadMs;  ///< (the shotgun's is by the shell: see weaponsTick)
        int refireMs;
        int damage;    ///< of a round, or of a pellet
        int pellets;
        int cone;      ///< how far a round may go off line, in 4096ths: the game's cone
        int range;
        bool wet;      ///< fires under water (the pistol alone does)
        int emptyMs;   ///< the wait after a click
        CommonSound fire[2]; ///< one or the other
        int pitch, pitchWide; ///< of the shot: from `pitch` percent, `pitchWide` steps up
        const char *shoot;    ///< the hand's clip for a shot
    };
    // The game's cones, in 4096ths: 0.01 and 0.1 (the pistol's two), one
    // degree, three, ten.
    inline constexpr int kConePistol = 41, kConePistolFast = 410, kCone1 = 36, kCone3 = 107, kCone10 = 357;
    inline const GunKind &gunKind(std::uint8_t weapon)
    {
        static const GunKind kGlock = {17,  1500, 300, 8, 1, kConePistol, 4096, true, 200,
                                       {CommonSound::Pistol, CommonSound::Pistol}, 98, 4, "shoot"};
        static const GunKind kShotgun = {8,   500, 750, 5, 6, kCone10, 2048, false, 150,
                                         {CommonSound::Shotgun, CommonSound::Shotgun}, 93, 32, "shoot"};
        static const GunKind kMp5 = {50,  1500, 100, 5, 1, kCone3, 4096, false, 150,
                                     {CommonSound::Mp5Fire1, CommonSound::Mp5Fire}, 94, 16, "shoot"};
        static const GunKind kPython = {6,   2000, 750, 40, 1, kCone1, 4096, false, 150,
                                        {CommonSound::PythonFire, CommonSound::PythonFire2}, 100, 1, "fire1"};
        // (A bolt, not a round: the damage is the bolt's, kBoltDamage. Under
        // water it flies, slower.)
        static const GunKind kCrossbow = {5,   4500, 750, 50, 1, 0, 8192, true, 150,
                                          {CommonSound::XbowFire, CommonSound::XbowFire}, 93, 16, "fire1"};
        return weapon == kWeaponShotgun    ? kShotgun
               : weapon == kWeaponMp5      ? kMp5
               : weapon == kWeaponPython   ? kPython
               : weapon == kWeaponCrossbow ? kCrossbow
                                           : kGlock;
    }
    /// The clip of the gun in hand, and what it is refilled from; null for
    /// what is not a gun.
    inline std::int16_t *gunClip(Inventory &inv)
    {
        return inv.current == kWeaponGlock ? &inv.clipGlock
               : inv.current == kWeaponShotgun ? &inv.clipShotgun
               : inv.current == kWeaponMp5 ? &inv.clipMp5
               : inv.current == kWeaponPython ? &inv.clipPython : nullptr;
    }
    inline std::int16_t *gunSpare(Inventory &inv)
    {
        return inv.current == kWeaponGlock || inv.current == kWeaponMp5 ? &inv.ammo9mm
               : inv.current == kWeaponShotgun ? &inv.ammoBuck
               : inv.current == kWeaponPython ? &inv.ammo357 : nullptr;
    }
    /// The same, of all the guns: the crossbow's are the Arsenal's, and
    /// so are Opposing Force's (Arsenal::of: none but in its own program),
    /// the Desert Eagle's spare the .357's rounds.
#if HLDS_WITH(HUNGER)
    /// They Hunger's guns' clip (`spare` false) or what is carried for one
    /// (true): its own (Arsenal::of), and the chaingun's spare the 9 mm.
    /// Null for none of them, or not its game.
    inline std::int16_t *hungerGunAmmo(PlayerState &player, int weapon, bool spare)
    {
        Arsenal *ars = player.arsenal;
        if (activeGame != kGameHunger || ars == nullptr)
            return nullptr;
        switch (weapon)
        {
        case kWeaponAp9: return &ars->of[spare ? kThAp9 : kThAp9Clip];
        case kWeaponTaurus: return &ars->of[spare ? kThTaurus : kThTaurusClip];
        case kWeaponHkg36: return &ars->of[spare ? kThRifle : kThHkg36Clip];
        case kWeaponEinar1: return &ars->of[spare ? kThRifle : kThEinar1Clip];
        case kWeaponHornetgun: return spare ? &player.inv.ammo9mm : &ars->of[kThChaingunClip];
        default: return nullptr;
        }
    }
#endif
    inline std::int16_t *gunClip(PlayerState &player)
    {
        if (player.inv.current == kWeaponCrossbow)
            return player.arsenal != nullptr ? &player.arsenal->boltsClip : nullptr;
#if HLDS_WITH(HUNGER)
        if (std::int16_t *own = hungerGunAmmo(player, player.inv.current, false))
            return own;
#endif
#if HLDS_WITH(OPFOR)
        if (player.inv.current == kWeaponEagle)
            return player.arsenal != nullptr ? &player.arsenal->of[kOfEagleClip] : nullptr;
        if (player.inv.current == kWeaponSpores)
            return player.arsenal != nullptr ? &player.arsenal->of[kOfSporeClip] : nullptr;
        if (player.inv.current == kWeaponM249)
            return player.arsenal != nullptr ? &player.arsenal->of[kOfM249Clip] : nullptr;
        if (player.inv.current == kWeaponSniper)
            return player.arsenal != nullptr ? &player.arsenal->of[kOfSniperClip] : nullptr;
#endif
        return gunClip(player.inv);
    }
    inline std::int16_t *gunSpare(PlayerState &player)
    {
        if (player.inv.current == kWeaponCrossbow)
            return player.arsenal != nullptr ? &player.arsenal->bolts : nullptr;
#if HLDS_WITH(HUNGER)
        if (std::int16_t *own = hungerGunAmmo(player, player.inv.current, true))
            return own;
#endif
#if HLDS_WITH(OPFOR)
        if (player.inv.current == kWeaponEagle)
            return player.arsenal != nullptr ? &player.inv.ammo357 : nullptr;
        // (The shock rifle: its charge, and no clip.)
        if (player.inv.current == kWeaponShock)
            return player.arsenal != nullptr ? &player.arsenal->of[kOfShocks] : nullptr;
        if (player.inv.current == kWeaponSpores)
            return player.arsenal != nullptr ? &player.arsenal->of[kOfSpores] : nullptr;
        if (player.inv.current == kWeaponM249)
            return player.arsenal != nullptr ? &player.arsenal->of[kOf556] : nullptr;
        if (player.inv.current == kWeaponSniper)
            return player.arsenal != nullptr ? &player.arsenal->of[kOf762] : nullptr;
#endif
        return gunSpare(player.inv);
    }
    /// Whether a weapon carried has nothing at all to fire (for the touch
    /// screen's list of a slot's weapons: such a one is shown grey). The
    /// crowbar and the hivehand, which grows its own, never.
    inline bool weaponDry(const PlayerState &player, int weapon)
    {
        const Inventory &inv = player.inv;
        const Arsenal *ars = player.arsenal;
#if HLDS_WITH(HUNGER)
        if (activeGame == kGameHunger && ars != nullptr)
        {
            PlayerState &them = const_cast<PlayerState &>(player);
            if (const std::int16_t *clip = hungerGunAmmo(them, weapon, false))
                return *clip + *hungerGunAmmo(them, weapon, true) <= 0;
            if (weapon == kWeaponMedkit)
                return ars->of[kThMedkit] <= 0;
        }
#endif
        switch (weapon)
        {
        case kWeaponGlock: return inv.clipGlock + inv.ammo9mm <= 0;
        case kWeaponMp5: return inv.clipMp5 + inv.ammo9mm <= 0;
        case kWeaponShotgun: return inv.clipShotgun + inv.ammoBuck <= 0;
        case kWeaponPython: return inv.clipPython + inv.ammo357 <= 0;
        case kWeaponGrenade: return inv.grenades <= 0;
        case kWeaponCrossbow: return ars != nullptr && ars->boltsClip + ars->bolts <= 0;
        case kWeaponRpg: return ars != nullptr && !(ars->have & kArsenalRpgLoaded) && ars->rockets <= 0;
        case kWeaponGauss:
        case kWeaponEgon: return ars != nullptr && ars->uranium <= 0;
        case kWeaponSatchel: return ars != nullptr && ars->satchels <= 0;
        case kWeaponTripmine: return ars != nullptr && ars->tripmines <= 0;
        case kWeaponSnark: return ars != nullptr && ars->snarks <= 0;
#if HLDS_WITH(OPFOR) || HLDS_WITH(DECAY)
        case kWeaponDisplacer: return ars != nullptr && ars->uranium < 20;
#endif
#if HLDS_WITH(OPFOR)
        case kWeaponEagle: return ars != nullptr && ars->of[kOfEagleClip] + inv.ammo357 <= 0;
        case kWeaponSpores: return ars != nullptr && ars->of[kOfSporeClip] + ars->of[kOfSpores] <= 0;
        case kWeaponM249: return ars != nullptr && ars->of[kOfM249Clip] + ars->of[kOf556] <= 0;
        case kWeaponSniper: return ars != nullptr && ars->of[kOfSniperClip] + ars->of[kOf762] <= 0;
        case kWeaponPenguin: return ars != nullptr && ars->of[kOfPenguins] <= 0;
#endif
        default: return false;
        }
    }

    /// What the weapon in hand that is not a gun has left: the grenades,
    /// satchels, tripmines, snarks, the uranium, the hornets, the shock
    /// rifle's charge (null: nothing counted).
    inline std::int16_t *weaponStock(PlayerState &player)
    {
        Arsenal *ars = player.arsenal;
#if HLDS_WITH(HUNGER)
        // (They Hunger's medkit: its charges. Its chaingun is a gun.)
        if (activeGame == kGameHunger && ars != nullptr)
        {
            if (player.inv.current == kWeaponMedkit)
                return &ars->of[kThMedkit];
            if (player.inv.current == kWeaponHornetgun)
                return nullptr;
        }
#endif
        switch (player.inv.current)
        {
        case kWeaponGrenade:
            return &player.inv.grenades;
        case kWeaponSatchel:
            return ars != nullptr ? &ars->satchels : nullptr;
        case kWeaponTripmine:
            return ars != nullptr ? &ars->tripmines : nullptr;
        case kWeaponSnark:
            return ars != nullptr ? &ars->snarks : nullptr;
        case kWeaponGauss:
        case kWeaponEgon:
#if HLDS_WITH(OPFOR) || HLDS_WITH(DECAY)
        case kWeaponDisplacer:
#endif
            return ars != nullptr ? &ars->uranium : nullptr;
        case kWeaponHornetgun:
            return ars != nullptr ? &ars->hornets : nullptr;
#if HLDS_WITH(OPFOR)
        case kWeaponShock: // (its charge: it grows its own, as the hivehand)
            return ars != nullptr ? &ars->of[kOfShocks] : nullptr;
        case kWeaponPenguin:
            return ars != nullptr ? &ars->of[kOfPenguins] : nullptr;
#endif
        default:
            return nullptr;
        }
    }
    inline constexpr std::uint32_t kWeaponSecondary = 16; ///< weaponsTick: its other fire (the launcher, both barrels)
    /// A spent case leaves the gun now (WeaponState::shells of them): at
    /// the shot for the pistol and the MP5, at the pump for the shotgun.
    inline constexpr std::uint32_t kWeaponShell = 32;
    /// weaponsTick: the egon's beam is on (every tick it is, not only those
    /// it hurts on): what the others in a match are told, to see it.
    inline constexpr std::uint32_t kWeaponBeam = 64;

    struct WeaponState
    {
        std::int32_t cooldownMs = 0; ///< until it can be used again
        std::int32_t secondMs = 0;   ///< ... and its other fire
        std::int32_t reloadMs = 0;   ///< left of a reload under way
        std::uint32_t seed = 777;    ///< the weapon's own chances (sounds, idles)
        /// The clip the hand should start, said by weaponsTick as it
        /// happens (null: none this tick). Whoever draws the hand plays it
        /// and sets this back to null.
        const char *anim = nullptr;
        // The crowbar, as the game keeps it:
        std::uint8_t swingMiss = 0;  ///< which of its three swings at the air is next
        std::uint8_t swingHit = 0;   ///< ... and of its two that land
        std::int32_t readyMs = 1000; ///< how long it has been ready: a blow after a second's rest is a whole one
        std::int32_t retryMs = 0;    ///< a swing that met nothing is tried again when this runs out
        std::uint8_t blow = 10;      ///< what the swing under way does
        std::int32_t dentMs = 0;     ///< until the mark of the last blow on a wall is made
        fx dentAt[3] = {0, 0, 0};
        fx dentNormal[3] = {0, 0, 0};
        std::int32_t holsterMs = 0;  ///< while it is being put away
        std::uint8_t taking = 0;     ///< ... for this weapon
        // The guns and the grenade, as the game keeps them:
        std::uint8_t shells = 0;     ///< how many spent cases kWeaponShell is for
        std::int32_t pumpMs = 0;     ///< the shotgun: until it is pumped after a shot
        std::uint8_t pumpShells = 0; ///< ... and how many cases come out then
        /// The shotgun's loading, a shell at a time: 0 not loading; 1
        /// between shells (the next goes in when `loadMs` runs out, or the
        /// pump ends it); 2 a shell is going in.
        std::uint8_t loading = 0;
        std::int32_t loadMs = 0;
        /// The grenade: how long ago its pin was pulled (-1: it is not).
        /// It goes off three seconds after, in the hand or out of it.
        std::int32_t pinMs = -1;
        bool redraw = false;         ///< the next grenade is to be taken out
        std::int32_t idleMs = 1000;  ///< until the hand next does something of its own
        bool clicked = false;        ///< the click has been heard for this pull of the trigger
        /// The weapon these belong to (a kWeapon*): another in hand, by
        /// whatever means, and they start afresh.
        std::uint8_t minded = 0;
        /// The hornetgun's fast hornets, each from one of eight places round
        /// its end in turn (m_iFirePhase). (Not in a save: it starts again.)
        Unsaved<std::uint8_t> hornetPhase;
    };
    inline constexpr int kGrenadeFuse = 3000;  ///< from the pin, as the game has it
    inline constexpr int kGrenadePull = 500;   ///< the pin takes this long: no throw sooner
    inline constexpr int kCrowbarReach = 32;  ///< the game's: units along the view
    inline constexpr int kCrowbarBlow = 10;   ///< a whole blow; a follow-up is half
    // What a swing of the crowbar met (detail::crowbarBlow).
    inline constexpr int kMetNothing = 0;
    inline constexpr int kMetFlesh = 1;   ///< something that bleeds
    inline constexpr int kMetThing = 2;   ///< a machine, or something that breaks
    inline constexpr int kMetWall = 3;
    inline constexpr int kMetKilled = 4;  ///< flesh, and that was the end of it

    /// Whether a line from `from` to `to` strikes the actor, as a bullet
    /// does (a point trace through a model: its hit boxes, the model posed
    /// as the actor stands, the line tried against each in its bone's own
    /// space). If so, how far along the line it goes in (`enter`, Q30 --
    /// the same along the world's line as along a box's, both ends being
    /// moved alike) and which part (`group`, kHit*). A line that goes
    /// between them all misses. An actor with no hit boxes to try (no
    /// model, or a model with none) is struck where the line enters its
    /// box, as the body. (One copy for all who call it: rounds, and a
    /// monster's look along its shot.)
    [[gnu::noinline, gnu::noclone]] inline bool lineHitsHitbox(const ActorWorld &a, const ActorState &actor,
                                                               const fx *from, const fx *to, std::int64_t &enter,
                                                               int &group)
    {
        const ModelView *model = actorModel(a, actor);
        group = kHitBody;
        if (model == nullptr || model->header->hitboxCount == 0 || actor.clip < 0)
        {
            fx mins[3], maxs[3];
            targetBox(actor, mins, maxs);
            return lineEntersBox(from, to, mins, maxs, enter);
        }
        static BoneMatrix bones[kModelMaxBones];
        std::int32_t controls[kModelControls];
        const bool controlled = actorControls(actor, controls);
        poseModel(*model, actor.clip, actor.frame, bones, controlled ? controls : nullptr, actor.blend.value);
        // Into the model's space: back through the way the actor is turned
        // (a turret under a ceiling is turned over as well: ModelDraw).
        fx sine, cosine;
        fxSinCos(actor.yaw, sine, cosine);
        const bool over = isTurret(actor.kind) && (actor.flags & kActorCeiling) != 0;
        fx ends[2][3];
        for (int e = 0; e < 2; ++e)
        {
            const fx *p = e == 0 ? from : to;
            const fx d[3] = {p[0] - actor.pos[0], p[1] - actor.pos[1], p[2] - actor.pos[2]};
            ends[e][0] = fxMul(d[0], cosine) + fxMul(d[1], sine);
            ends[e][1] = over ? fxMul(d[0], sine) - fxMul(d[1], cosine) : fxMul(d[1], cosine) - fxMul(d[0], sine);
            ends[e][2] = over ? -d[2] : d[2];
        }
        bool struck = false;
        std::int64_t nearest = kFractionOne + 1;
        for (int n = 0; n < model->header->hitboxCount; ++n)
        {
            const ModelHitbox &box = model->hitboxes[n];
            const BoneMatrix &bone = bones[box.bone];
            fx local[2][3];
            for (int e = 0; e < 2; ++e)
            {
                const fx d[3] = {ends[e][0] - bone.t[0], ends[e][1] - bone.t[1], ends[e][2] - bone.t[2]};
                for (int k = 0; k < 3; ++k)
                    local[e][k] = static_cast<fx>((static_cast<std::int64_t>(bone.r[k]) * d[0] +
                                                   static_cast<std::int64_t>(bone.r[3 + k]) * d[1] +
                                                   static_cast<std::int64_t>(bone.r[6 + k]) * d[2]) >>
                                                  kBoneRotShift);
            }
            fx mins[3], maxs[3];
            for (int k = 0; k < 3; ++k)
            {
                mins[k] = static_cast<fx>(box.mins[k]) << (kFxShift - kHitboxShift);
                maxs[k] = static_cast<fx>(box.maxs[k]) << (kFxShift - kHitboxShift);
            }
            std::int64_t in;
            if (lineEntersBox(local[0], local[1], mins, maxs, in) && in < nearest)
            {
                nearest = in;
                group = box.group;
                struck = true;
            }
        }
        enter = struck ? nearest : 0;
        return struck;
    }

    /// Which part of the actor a line from `from` to `to` strikes first
    /// (kHit*), by its hit boxes (lineHitsHitbox). A line that goes between
    /// them all is taken as a hit to the body: for what has already been
    /// judged to strike it (a blow, a beam).
    inline int hitGroup(const ActorWorld &a, const ActorState &actor, const fx *from, const fx *to)
    {
        std::int64_t enter;
        int group;
        return lineHitsHitbox(a, actor, from, to, enter, group) ? group : kHitBody;
    }

    /// Where the actor's model's attachment `which` is in the world, posed as
    /// it is drawn (the game's GetAttachment): a gun's muzzle, in the hand
    /// that holds it. False if its model has no such.
    /// ... in its model's own frame, posed as `actor` is: before it is put
    /// where the actor is and turned as it is (the gun in hand is turned
    /// as the view is: ModelDraw::heldMuzzle).
    /// (Where a pose is worked out, for what thinks: one, not one each.)
    inline BoneMatrix *attachmentBones()
    {
        static BoneMatrix bones[kModelMaxBones];
        return bones;
    }
    inline bool attachmentPosed(const ModelView &model, const ActorState &actor, int which, fx *at)
    {
        if (actor.clip < 0 || which >= model.header->attachmentCount)
            return false;
        BoneMatrix *bones = attachmentBones();
        std::int32_t controls[kModelControls];
        const bool controlled = actorControls(actor, controls);
        poseModel(model, actor.clip, actor.frame, bones, controlled ? controls : nullptr, actor.blend.value);
        return attachmentPoint(model, bones, which, at);
    }
    /// Several of them at once, the model posed the once: `count` of them,
    /// `which` each, into `out`. False (and `out` untouched) if its model
    /// has not every one. Turned as it is drawn (actorOrientation).
    inline bool actorAttachments(const ActorWorld &a, const ActorState &actor, const int *which, int count,
                                 fx (*out)[3])
    {
        const ModelView *model = actorModel(a, actor);
        if (model == nullptr || actor.clip < 0)
            return false;
        for (int n = 0; n < count; ++n)
        {
            if (which[n] < 0 || which[n] >= model->header->attachmentCount)
                return false;
        }
        BoneMatrix *bones = attachmentBones();
        std::int32_t controls[kModelControls];
        const bool controlled = actorControls(actor, controls);
        poseModel(*model, actor.clip, actor.frame, bones, controlled ? controls : nullptr, actor.blend.value);
        fx turn[9];
        actorOrientation(actor, turn);
        for (int n = 0; n < count; ++n)
        {
            fx at[3];
            if (!attachmentPoint(*model, bones, which[n], at))
                return false;
            for (int r = 0; r < 3; ++r)
                out[n][r] = actor.pos[r] + fxMul(turn[r * 3], at[0]) + fxMul(turn[r * 3 + 1], at[1]) +
                            fxMul(turn[r * 3 + 2], at[2]);
        }
        return true;
    }
    inline bool actorAttachment(const ActorWorld &a, const ActorState &actor, int which, fx *out)
    {
        fx at[1][3];
        if (!actorAttachments(a, actor, &which, 1, at))
            return false;
        for (int k = 0; k < 3; ++k)
            out[k] = at[0][k];
        return true;
    }

    /// An egon's wind-up and hum stopped (soundTagEgon): it is let go,
    /// put away, or its firer is gone.
    inline void egonQuiet(LogicWorld &w, int owner)
    {
        if (w.heard == nullptr)
            return;
        w.heard->add(kNoSound, nullptr, 0, kRadiusLarge, kSoundLoopOff, 100, soundTagEgon(owner, false));
        w.heard->add(kNoSound, nullptr, 0, kRadiusLarge, kSoundLoopOff, 100, soundTagEgon(owner, true));
    }

    /// Where a beam along `dir` (Q12, unit) from `eye` stops within `range`
    /// units: on the map, or on the first thing in the way that could be
    /// hurt (a monster, another player) -- but not on actor `from`, whose
    /// beam it is. It hurts nothing: it is for drawing it, every frame.
    inline void beamReach(const LogicWorld &w, const fx *eye, const fx *dir, int range, int from, fx *reached)
    {
        const fx end[3] = {eye[0] + dir[0] * range, eye[1] + dir[1] * range, eye[2] + dir[2] * range};
        const Shot shot = traceShot(*w.world, eye, end);
        std::int64_t nearest = shot.fraction;
        const ActorWorld *a = w.actors;
        for (int i = 0; a != nullptr && i < a->count; ++i)
        {
            const ActorState &actor = a->states[i];
            if (!roundMeets(actor) || i == from ||
                (actor.kind == static_cast<std::uint8_t>(ActorKind::Generic) && !(actor.flags & kActorSolid)))
                continue;
            std::int64_t enter = 0;
            int group = kHitBody;
            if (actor.ai >= kAiDying)
            {
                if (roundNearBody(actor, eye, end, shot.fraction) && lineHitsHitbox(*a, actor, eye, end, enter, group) &&
                    enter < nearest)
                    nearest = enter;
                continue;
            }
            fx mins[3], maxs[3];
            targetBox(actor, mins, maxs);
#if HLDS_WITH(OPFOR)
            if (!lineEntersBox(eye, end, mins, maxs, enter) || enter >= nearest)
                continue;
            // (Opposing Force's great beasts: only in their hit boxes, as
            // fireLine has them.)
            if (isOpForIn(actor.kind, kOpForBeasts) && (!lineHitsHitbox(*a, actor, eye, end, enter, group) || enter >= nearest))
                continue;
            nearest = enter;
#else
            if (lineEntersBox(eye, end, mins, maxs, enter) && enter < nearest)
                nearest = enter;
#endif
        }
        for (int i = 0; i < 3; ++i)
            reached[i] = eye[i] + static_cast<fx>((static_cast<std::int64_t>(end[i] - eye[i]) * nearest) >> kFractionShift);
    }

#if HLDS_WITH(OPFOR)
    /// fireLine's `from` for a shot that is nobody's: a gun on a mount's
    /// that goes for the player's allies (kTankAllies), which would turn
    /// them on the player if it were taken for his.
    inline constexpr int kFireNobody = -3;
#endif

    /// What a shot along `dir` (Q12, unit) from `eye` lands on within
    /// `range` units, and hurts: a monster, or something that breaks. True
    /// if it hurt anything. `pellet`: one of a shotgun's (bulletImpact).
    /// (`metKind`, in They Hunger's program: the kind of the monster it met.)
    inline bool fireLine(LogicWorld &w, PlayerState &player, const fx *eye, const fx *dir, int range,
                         int damage, bool bullet, bool mark = true, int *met = nullptr, int from = -1,
                         fx *reached = nullptr, std::uint32_t type = kDmgGeneric, bool pellet = false, bool hole = true
#if HLDS_WITH(HUNGER)
                         ,
                         std::uint8_t *metKind = nullptr
#endif
    )
    {
        if (type == kDmgGeneric && bullet)
            type = kDmgBullet;
        if (met != nullptr)
            *met = kMetNothing;
        const fx end[3] = {eye[0] + dir[0] * range, eye[1] + dir[1] * range, eye[2] + dir[2] * range};
        const Shot shot = traceShot(*w.world, eye, end);
        // The nearest monster the line goes through before that -- for a
        // bullet, through its hit boxes: one that passes between them goes
        // on, to what is behind.
        int struck = -1;
        int struckGroup = kHitBody;
#if HLDS_WITH(OPFOR)
        bool struckBoxed = false;
#else
        const bool struckBoxed = bullet;
#endif
        std::int64_t nearest = shot.fraction;
        const ActorWorld *a = w.actors;
        for (int i = 0; a != nullptr && i < a->count; ++i)
        {
            const ActorState &actor = a->states[i];
            // (`from`: the actor whose shot it is, if it is not the
            // player's -- who does not shoot himself. A body is met as it
            // lies, by its hit boxes, whatever the shot: roundNearBody.)
            if (!roundMeets(actor) || i == from ||
                (actor.kind == static_cast<std::uint8_t>(ActorKind::Generic) && !(actor.flags & kActorSolid)))
                continue;
            std::int64_t enter = 0;
            int group = kHitBody;
            // (Opposing Force's great beasts are met by anything only in
            // their hit boxes: their own boxes are mostly air.)
#if HLDS_WITH(OPFOR)
            const bool boxed = bullet || isOpForIn(actor.kind, kOpForBeasts);
#else
            const bool boxed = bullet;
#endif
            if (actor.ai >= kAiDying)
            {
                if (!roundNearBody(actor, eye, end, shot.fraction) || !lineHitsHitbox(*a, actor, eye, end, enter, group) ||
                    enter >= nearest)
                    continue;
            }
            else
            {
                fx mins[3], maxs[3];
                targetBox(actor, mins, maxs);
                if (!lineEntersBox(eye, end, mins, maxs, enter) || enter >= nearest)
                    continue;
                if (boxed && !lineHitsHitbox(*a, actor, eye, end, enter, group))
                    continue;
            }
            if (enter < nearest)
            {
                nearest = enter;
                struck = i;
                struckGroup = group;
#if HLDS_WITH(OPFOR)
                struckBoxed = boxed;
#endif
            }
        }
        // (The player's round, for the comparison with the real game: HlDiag.hpp.)
        HL_DIAG_ONLY(if (from < 0 && bullet) HL_DIAG(landed, diag::Landed{nearest, struck, struck >= 0 ? -1 : shot.mover});)
        // (Where it got to, for whoever draws it: a beam's end.)
        for (int i = 0; reached != nullptr && i < 3; ++i)
            reached[i] = eye[i] + static_cast<fx>((static_cast<std::int64_t>(end[i] - eye[i]) * nearest) >> kFractionShift);
        if (struck >= 0)
        {
            // (Whose shot it was, to what it hurt.)
#if HLDS_WITH(OPFOR)
            const std::int16_t by = from >= 0 ? static_cast<std::int16_t>(from) : from == kFireNobody ? kAiNone : kAiPlayer;
#else
            const std::int16_t by = from >= 0 ? static_cast<std::int16_t>(from) : kAiPlayer;
#endif
            // Where it landed, what bleeds bleeds (people red, the aliens
            // yellow) -- and on the wall or the floor behind it, if there
            // is one near: more of it for the blow that kills.
            const std::uint8_t kind = a->states[struck].kind;
            // (A body already lying is not killed again by it.)
            const bool standing = a->states[struck].ai < kAiDying;
            if (isFlesh(kind))
            {
                fx at[3];
                for (int i = 0; i < 3; ++i)
                    at[i] = eye[i] + static_cast<fx>((static_cast<std::int64_t>(end[i] - eye[i]) * nearest) >>
                                                     kFractionShift);
#if HLDS_WITH(HUNGER)
                // (A monster's round in one of They Hunger's skeletons: one
                // of its own two. The player's sounds as in anything.)
                if (bullet && w.heard != nullptr)
                    w.heard->add(from >= 0 && hungerSkeleton(kind)
                                     ? (detail::chance(*w.actors) & 1 ? CommonSound::KellyBullet2 : CommonSound::KellyBullet1)
                                     : CommonSound::BulletFlesh,
                                 at, 127, 1000);
                if (metKind != nullptr)
                    *metKind = kind;
#else
                if (bullet && w.heard != nullptr)
                    w.heard->add(CommonSound::BulletFlesh, at, 127, 1000); // (attn 1)
#endif
                const int group = struckBoxed ? struckGroup : hitGroup(*a, a->states[struck], eye, end);
                monsterHurt(w, struck, damage, bullet, group, kDmgUnset, by, from >= 0 ? a->states[from].pos : nullptr);
                const bool killed = standing && (a->states[struck].ai >= kAiDying || !a->states[struck].active);
                if (met != nullptr)
                    *met = killed ? kMetKilled : kMetFlesh;
                // (As monsterHurt has it: a bullet in the head three times.)
                bleed(w, struck, at, dir, bullet && group == kHitHead ? damage * 3 : damage);
                return true;
            }
            monsterHurt(w, struck, damage, bullet, struckBoxed ? struckGroup : hitGroup(*a, a->states[struck], eye, end),
                        kDmgUnset, by, from >= 0 ? a->states[from].pos : nullptr);
            if (met != nullptr)
                *met = kMetThing;
            return true;
        }
        const int taker = shot.mover >= 0 ? detail::blowTaker(w, shot.mover) : -1;
        if (taker >= 0)
        {
            w.struckFrom[0] = dir[0];
            w.struckFrom[1] = dir[1];
            w.struckFrom[2] = dir[2];
            logicStrike(w, player, taker, damage, type, from < 0);
            if (met != nullptr)
                *met = kMetThing;
            // Glass that takes it and stands (the marks are the brush's:
            // they go with it; and so with the rest, below): the game's
            // DamageDecal. Glass that will break takes one of its three
            // cracks where it was hit, from a round or a blow; glass that
            // never breaks, the small mark of a round that did not go
            // through. (The monsters' chances are drawn where they always
            // were: which picture is lookRoll's.)
            const std::uint32_t made = breakMaterial(w.records[taker]);
            // (A button a shot presses is no glass: a wall's hole, if it is
            // drawn as it is; none if it is see-through or unseen, as
            // ofboot4's in front of its targets.)
            const bool pressed = detail::shotPresses(w.records[taker]);
            fx at[3], normal[3];
            int on = -1;
            // (Where the round met its face: not a hand's breadth in front
            // of it, where its clip hull is.)
            const bool found = w.actors != nullptr && traceShotWall(*w.world, eye, end, at, normal, &on, true);
            fx local[3];
            const bool placed = found && on == shot.mover && markLocal(*w.world, on, at, local);
            if (found && on == shot.mover && !w.states[taker].dead && (made == 0 || made == 7) && !pressed)
            {
                if (placed && made == 0)
                {
                    const std::uint8_t picture = markPick(*w.actors, at, kDecalCrack, kDecalCracks, 6);
                    decalAdd(*w.actors, picture, local, normal, decalHalf(picture), kMarkCrack, shot.mover);
                }
                else if (placed)
                {
                    if (bullet)
                        (void)detail::chance(*w.actors);
                    decalAdd(*w.actors, kDecalProof, local, normal, decalHalf(kDecalProof), kMarkCrack, shot.mover);
                }
            }
            else if (placed && !w.states[taker].dead && (detail::isBreakable(w.records[taker]) || pressed))
            {
                // Anything else that breaks (or a shot button) takes the
                // marks a wall takes (the game's DamageDecal), and they go
                // with it: drawn as
                // it is, a hole (a round's or a blow's); drawn see-through,
                // the small mark of the glass that never breaks; drawn with
                // holes in it (a grate), none.
                const RenderClass drawn = w.brushes != nullptr ? static_cast<RenderClass>(w.brushes[shot.mover].renderClass)
                                                               : RenderClass::Opaque;
                const std::uint8_t hole = markPick(*w.actors, at, kDecalShot, kDecalShots, 7);
                if (drawn == RenderClass::Opaque && bullet)
                {
                    (void)detail::chance(*w.actors);
                    decalAdd(*w.actors, hole, local, normal, decalHalf(hole), kMarkShot, shot.mover);
                }
                else if (drawn == RenderClass::Opaque && (type & kDmgClub))
                {
                    decalAdd(*w.actors, hole, local, normal, decalHalf(hole), kMarkShot, shot.mover);
                }
                else if ((drawn == RenderClass::Blend || drawn == RenderClass::Colour) && (bullet || (type & kDmgClub)) &&
                         !pressed)
                {
                    (void)detail::chance(*w.actors);
                    decalAdd(*w.actors, kDecalProof, local, normal, decalHalf(kDecalProof), kMarkCrack, shot.mover);
                }
            }
            // (Its sound and its sparks, if it still stands there to be hit.)
            if (bullet && found && on == shot.mover)
                detail::bulletImpact(w, at, normal, on, pellet);
            return true;
        }
        // On the world, or on something that does not break: its mark, the
        // sound of what it is made of, and its sparks.
        if (met != nullptr && shot.fraction < kFractionOne)
            *met = kMetWall;
        fx at[3], normal[3];
        int on = -1;
        if (mark && w.actors != nullptr && shot.fraction < kFractionOne &&
            markShot(*w.actors, *w.world, eye, end, !bullet, at, normal, &on, hole) && bullet)
            detail::bulletImpact(w, at, normal, on, pellet);
        return false;
    }

    // ------------------------------------------------------- guns on mounts
    //
    // func_tank and its kinds (func_tank.cpp), the controls a player takes
    // them by, and func_mortar_field (mortar.cpp). The gun is a brush that
    // turns about its origin: LogicKind::Tank says what of the map's keys it
    // keeps where. Its state: `bits` how it is turned now (yaw, and pitch <<
    // 16, the brush's way: positive tipped down); `base` where it is;
    // `travel` where it last saw what it aims at (m_sightOrigin) -- or, at a
    // player's hands, the yaw and pitch they look at; `timer` the ms gathered
    // towards its next round (-1: not firing -- the game's m_fireLast 0);
    // `speed` the ms since it last saw its target (m_lastSightTime);
    // `running` whether it is on; `phase` 1 while a player has it; `move`
    // whether its turning sound is on. A TankControls' `bits` is the tank it
    // drives, plus one, while it is taken, and its `base` where the player
    // took it from.

    namespace detail
    {
        inline std::uint16_t tankYaw(const LogicState &state) { return static_cast<std::uint16_t>(state.bits); }
        inline std::uint16_t tankPitch(const LogicState &state) { return static_cast<std::uint16_t>(state.bits >> 16); }

        /// Its forward, right and up, as it is turned.
        inline void tankAxes(const LogicState &state, fx *forward, fx *right, fx *up)
        {
            fx sy, cy, sp, cp;
            fxSinCos(tankYaw(state), sy, cy);
            fxSinCos(tankPitch(state), sp, cp);
            forward[0] = fxMulShort(cp, cy); // (sines and cosines: 16-bit)
            forward[1] = fxMulShort(cp, sy);
            forward[2] = -sp; // (tipped down is positive)
            right[0] = sy;
            right[1] = -cy;
            right[2] = 0;
            up[0] = fxMulShort(sp, cy);
            up[1] = fxMulShort(sp, sy);
            up[2] = cp;
        }

        /// BarrelPosition: the end of its barrel, as it is turned.
        __attribute__((noipa)) inline void tankBarrel(const LogicWorld &w, int index, fx *at)
        {
            const LogicRecord &record = w.records[index];
            const LogicState &state = w.states[index];
            fx forward[3], right[3], up[3];
            tankAxes(state, forward, right, up);
            for (int a = 0; a < 3; ++a)
                at[a] = state.base[a] + fxMul(forward[a], record.move[0]) + fxMul(right[a], record.move[1]) +
                        fxMul(up[a], record.move[2]);
        }

        /// A round's damage by the kind of bullet (the game's monster
        /// rounds, at its level), unless the map gives its own.
        inline int tankDamage(const LogicWorld &w, const LogicRecord &record)
        {
            if (record.damage != 0)
                return record.damage;
            switch ((record.extra[2] >> 24) & 3)
            {
            case kTankBullet9mm: return skillOf(w).monster9mmBullet;
            case kTankBulletMp5: return skillOf(w).monster9mmARBullet;
            case kTankBullet12mm: return skillOf(w).monster12mmBullet;
            default: return 0;
            }
        }

#if HLDS_WITH(OPFOR)
        /// Who a tank that goes for the player's allies (kTankAllies) has
        /// in its sights, as its state keeps it (`hurt`: 0 nobody yet, 1 the
        /// player, 2 on an actor's index): kAiNone, kAiPlayer or the index.
        inline std::int16_t tankFoeId(const LogicState &state)
        {
            return state.hurt == 1 ? kAiPlayer : state.hurt >= 2 ? static_cast<std::int16_t>(state.hurt - 2) : kAiNone;
        }
        /// Its TrackTarget and FindTarget (HlAiCore.hpp): false if it has
        /// nobody to aim at, or they are out of its reach; else `seen` says
        /// whether it sees them now -- and its `travel` is then where they
        /// are.
        inline bool tankFoe(LogicWorld &w, PlayerState &player, int index, const fx *barrel, bool &seen);
#endif

        /// TankTrace's spread: the game's cones (none, then 0.025, 0.05,
        /// 0.1 and 0.25), two throws added either way. A throw is -1024 to
        /// 1024 for -0.5 to 0.5, so the two together reach the cone itself.
        inline void tankAim(ActorWorld &a, const LogicRecord &record, const LogicState &state, fx *dir)
        {
            static constexpr fx kCones[5] = {0, 102, 205, 410, 1024};
            const fx cone = kCones[((record.extra[2] >> 26) & 7) % 5];
            fx forward[3], right[3], up[3];
            tankAxes(state, forward, right, up);
            const int x = static_cast<int>(chance(a) % 2049) - 1024 + static_cast<int>(chance(a) % 2049) - 1024;
            const int y = static_cast<int>(chance(a) % 2049) - 1024 + static_cast<int>(chance(a) % 2049) - 1024;
            for (int k = 0; k < 3; ++k)
                dir[k] = forward[k] + static_cast<fx>((static_cast<std::int64_t>(right[k]) * x * cone +
                                                       static_cast<std::int64_t>(up[k]) * y * cone) >> 23);
            const fx length = fxLength(dir);
            for (int k = 0; length > 0 && k < 3; ++k)
                dir[k] = static_cast<fx>((static_cast<std::int64_t>(dir[k]) << kFxShift) / length);
        }

        /// One round of what it fires, from `barrel`, along where it points
        /// (by its spread): a player's at its controls (`manned`) hurts
        /// whatever it meets as the player's own shots do; one of its own
        /// is after the player.
        inline void tankShoot(LogicWorld &w, PlayerState &player, int index, const fx *barrel, bool manned)
        {
            const LogicRecord &record = w.records[index];
            const LogicState &state = w.states[index];
            ActorWorld &a = *w.actors;
            const int variant = static_cast<int>((record.extra[2] >> 29) & 3);
            fx dir[3];
            tankAim(a, record, state, dir);
            const fx far[3] = {barrel[0] + dir[0] * 4096, barrel[1] + dir[1] * 4096, barrel[2] + dir[2] * 4096};
            // (A player's, in a game between consoles: for the others to see.)
            auto told = [&](const fx *at)
            {
                if (!manned || !w.sharing)
                    return;
                w.tankShot.value.tank = static_cast<std::int16_t>(index);
                for (int k = 0; k < 3; ++k)
                    w.tankShot.value.at[k] = at[k];
            };
            if (variant == kTankRocket)
            {
                told(barrel);
                // rpg_rocket, as the gun points.
                fx forward[3], right[3], up[3];
                tankAxes(state, forward, right, up);
                const fx velocity[3] = {forward[0] * 250, forward[1] * 250, forward[2] * 250};
                projectileAdd(a, manned ? kShotRocket : kShotRocketFoe, barrel, velocity, 30000);
                if (w.heard != nullptr)
                    w.heard->add(CommonSound::RocketFire, barrel, 127, kRadiusLarge);
                return;
            }
            // Where the line stops: the world, or the player.
            const Shot wall = traceShot(*w.world, barrel, far);
            std::int64_t reach = wall.fraction;
            bool atPlayer = false;
            if (!manned && player.health > 0)
            {
                const fx tall = player.ducked ? kCrouchedFeet : kStandingFeet;
                const fx lo[3] = {player.origin[0] - fxFromInt(16), player.origin[1] - fxFromInt(16), player.origin[2] - tall};
                const fx hi[3] = {player.origin[0] + fxFromInt(16), player.origin[1] + fxFromInt(16), player.origin[2] + tall};
                std::int64_t enter;
                if (lineEntersBox(barrel, far, lo, hi, enter) && enter < reach)
                {
                    reach = enter;
                    atPlayer = true;
                }
            }
            fx end[3];
            for (int k = 0; k < 3; ++k)
                end[k] = barrel[k] + static_cast<fx>((static_cast<std::int64_t>(far[k] - barrel[k]) * reach) >> kFractionShift);
            const fx gone[3] = {end[0] - barrel[0], end[1] - barrel[1], end[2] - barrel[2]};
            const int range = fxToInt(fxLength(gone)) + 1;
            told(end);
            if (variant == kTankMortar)
            {
                // A shell where the line meets something: the map's blast.
                // (ExplosionCreate: an env_explosion's, and its smoke.)
                const int magnitude = record.mins[2] > 0 ? record.mins[2] : 100;
                explodeAt(w, player, end, magnitude, true, true, true, explosionSmoke(magnitude), true);
                return;
            }
            int damage = tankDamage(w, record);
            std::uint16_t colour = 0;
#if HLDS_WITH(OPFOR) && !defined(HLDS_CHILD) // (the gene worm's lasers: the campaign's end)
            Effect *laserBeam = nullptr;
#endif
            if (variant == kTankLaser)
            {
                // Its env_laser, fired at where the line stops: as much as
                // that does in a second, at once (FireAtPoint).
                damage = 0;
                for (int r = 0; r < w.recordCount && record.netName != 0; ++r)
                {
                    if (w.records[r].name == record.netName && w.records[r].kind == static_cast<std::uint8_t>(LogicKind::Beam))
                    {
                        damage = w.records[r].damage;
                        colour = static_cast<std::uint16_t>(w.records[r].extra[2] & 0x7FFF); // (effectColour)
                        break;
                    }
                }
                Effect &beam = effectAdd(a, kEffectBeam, barrel, end, 4, 150);
                beam.colour = colour != 0 ? colour : 0x7C1F;
#if HLDS_WITH(OPFOR) && !defined(HLDS_CHILD)
                laserBeam = &beam;
#endif
            }
            else
            {
                tracerAdd(a, barrel, end);
            }
            if (atPlayer)
            {
                if (damage > 0)
                {
                    playerHurt(player, damage, barrel, kDmgBullet);
                    a.got |= kGotHurt;
                }
                return;
            }
            // Short of the player: whatever is in the way, or the wall.
#if HLDS_WITH(OPFOR)
            // (One that goes for the player's allies shoots for nobody.)
            const int from = (record.maxs[0] & kTankAllies) != 0 && !manned ? kFireNobody : -1;
#else
            const int from = -1;
#endif
#if HLDS_WITH(OPFOR) && !defined(HLDS_CHILD)
            if (damage <= 0)
                return;
            // (Which of the map's lasers it is, to whatever it hurts; and its
            // beam stops at what stopped it -- if it is still the beam.)
            if (variant == kTankLaser)
                w.laserFiring.value = record.netName;
            fx reached[3];
            fireLine(w, player, barrel, dir, range + 8, damage, variant == kTankGun, true, nullptr, from, reached);
            w.laserFiring.value = 0;
            if (laserBeam != nullptr && laserBeam->kind == kEffectBeam && laserBeam->a[0] == barrel[0] &&
                laserBeam->a[1] == barrel[1] && laserBeam->a[2] == barrel[2])
            {
                for (int k = 0; k < 3; ++k)
                    laserBeam->b[k] = reached[k];
            }
#else
            if (damage > 0)
                fireLine(w, player, barrel, dir, range + 8, damage, variant == kTankGun, true, nullptr, from);
#endif
        }

        /// Fire: the rounds its rate has gathered since it began, each the
        /// map's target (its sound) with it. The first frame of firing is
        /// only a start (the game's m_fireLast 0).
        /// What a tank shows as it fires (CFuncTank::Fire): its flash, and a
        /// puff of smoke that rises, each the map's sprite at its scale. A
        /// tank with neither shows nothing.
        __attribute__((noinline)) inline void tankFlash(LogicWorld &w, int index, const fx *barrel)
        {
            const LogicRecord &record = w.records[index];
            const std::uint16_t flash = static_cast<std::uint16_t>(record.maxs[1]);
            const std::uint16_t smoke = static_cast<std::uint16_t>(record.maxs[2]);
            if ((flash & kTankSpriteNone) != kTankSpriteNone)
            {
                // (A frame or two, and the game keeps it a tenth longer.)
                Effect &e = effectAdd(*w.actors, kEffectSprite, barrel, nullptr, -4 * (flash >> 12), 133);
                e.sprite = flash & kTankSpriteNone;
            }
            if ((smoke & kTankSpriteNone) != kTankSpriteNone)
            {
                // Up at 40 to 80 units a second, for as long as its frames
                // take at 15 to 20 a second: about 0.9 of one.
                w.effectSeed = w.effectSeed * 1664525u + 1013904223u;
                const int up = 40 + static_cast<int>((w.effectSeed >> 8) % 41);
                const int lasts = 800 + static_cast<int>((w.effectSeed >> 16) % 270);
                const fx top[3] = {barrel[0], barrel[1], barrel[2] + fxFromInt(up * lasts / 1000)};
                Effect &e = effectAdd(*w.actors, kEffectSprite, barrel, top, -4 * (smoke >> 12), lasts);
                e.sprite = smoke & kTankSpriteNone;
            }
        }

        inline void tankFire(LogicWorld &w, PlayerState &player, int index, int ms)
        {
            const LogicRecord &record = w.records[index];
            LogicState &state = w.states[index];
            const int rate = static_cast<int>(record.extra[2] & 0xFFFF); // (sixteenths a second)
            if (state.timer < 0)
            {
                state.timer = 0;
                return;
            }
            state.timer += ms;
            const int each = rate > 0 ? 16000 / rate : 1000;
            if (state.timer < each)
                return;
            fx barrel[3];
            tankBarrel(w, index, barrel);
            for (; state.timer >= each; state.timer -= each)
                tankShoot(w, player, index, barrel, false);
            tankFlash(w, index, barrel);
            logicUseTargets(w, player, index, kUseToggle, 0);
        }

        /// AdjustAnglesForBarrel: a barrel off to one side or up aims for
        /// where its end will be.
        inline void tankBarrelAdjust(const LogicRecord &record, fx distance, int &yaw, int &pitchUp)
        {
            const fx by = record.move[1], bz = record.move[2];
            if (by == 0 && bz == 0)
                return;
            const fx d = distance - bz;
            if (by != 0 && d > (by < 0 ? -by : by))
            {
                const std::int64_t rest = static_cast<std::int64_t>(d) * d - static_cast<std::int64_t>(by) * by;
                yaw += static_cast<std::int16_t>(fxAtan2Turns(by, static_cast<fx>(isqrt64(static_cast<std::uint64_t>(rest)))));
            }
            if (bz != 0 && d > (bz < 0 ? -bz : bz))
            {
                const std::int64_t rest = static_cast<std::int64_t>(d) * d - static_cast<std::int64_t>(bz) * bz;
                pitchUp += static_cast<std::int16_t>(fxAtan2Turns(-bz, static_cast<fx>(isqrt64(static_cast<std::uint64_t>(rest)))));
            }
        }

        /// TrackTarget, each frame: turned towards the player while it is on
        /// (or where the player at its controls looks), within how far it
        /// goes and as fast as it turns; and, on target, firing.
        inline void tankTick(LogicWorld &w, PlayerState &player, int index, int ms)
        {
            const LogicRecord &record = w.records[index];
            LogicState &state = w.states[index];
            if (record.brush == kNoBrush || state.dead)
                return;
            const bool manned = state.phase == 1;
            auto rotSound = [&](bool on)
            {
                const bool was = state.move == MoveState::GoingUp;
                if (on == was)
                    return;
                state.move = on ? MoveState::GoingUp : MoveState::AtBottom;
                if (w.heard == nullptr || w.sounds == nullptr || w.sounds[index].move == kNoSound)
                    return;
                if (on)
                    w.heard->add(w.sounds[index].move, state.base, 108, kRadiusLarge, kSoundLoopOn, 100,
                                 static_cast<std::uint16_t>(index));
                else
                    w.heard->add(kNoSound, nullptr, 0, 0, kSoundLoopOff, 100, static_cast<std::uint16_t>(index));
            };
            if (!manned && !state.running)
            {
                rotSound(false);
                return;
            }
            const auto restYaw = static_cast<std::uint16_t>(record.extra[0]);
            const auto restPitch = static_cast<std::uint16_t>(record.extra[0] >> 16);
            auto degrees = [](std::uint32_t byte) { return static_cast<int>(byte & 255) * 65536 / 360; };
            const int yawRange = degrees(record.extra[1]), pitchRange = degrees(record.extra[1] >> 8);
            const int yawTolerance = degrees(record.extra[1] >> 16), pitchTolerance = degrees(record.extra[1] >> 24);
            const int yawRate = static_cast<int>((static_cast<std::int64_t>(record.speed) * 65536) / (360 * kFxOne));
            const int pitchRate = degrees(record.extra[2] >> 16);
            int wantYaw = 0, wantPitch = 0;
            bool updateTime = false;
            fx barrel[3];
            tankBarrel(w, index, barrel);
            fx distance = 0;
            if (manned)
            {
                wantYaw = static_cast<std::uint16_t>(state.travel[0]);
                wantPitch = static_cast<std::int16_t>(state.travel[1]);
            }
#if HLDS_WITH(OPFOR)
            else if (record.maxs[0] & kTankAllies)
            {
                // Its own target, the player or one of his allies (where it
                // last saw them in `travel`).
                bool seen = false;
                if (!tankFoe(w, player, index, barrel, seen))
                {
                    rotSound(false);
                    return;
                }
                updateTime = seen;
                const fx d[3] = {state.travel[0] - state.base[0], state.travel[1] - state.base[1],
                                 state.travel[2] - state.base[2]};
                const fx flat[3] = {d[0], d[1], 0};
                distance = fxLength(d);
                wantYaw = fxAtan2Turns(d[1], d[0]);
                int pitchUp = static_cast<std::int16_t>(fxAtan2Turns(d[2], fxLength(flat)));
                tankBarrelAdjust(record, distance, wantYaw, pitchUp);
                wantPitch = -pitchUp;
            }
#endif
            else
            {
                if (player.health <= 0 || unseen(player))
                {
                    rotSound(false);
                    state.timer = -1;
                    return;
                }
                const fx eye[3] = {player.origin[0], player.origin[1], player.origin[2] + player.viewHeight};
                const fx apart[3] = {eye[0] - barrel[0], eye[1] - barrel[1], eye[2] - barrel[2]};
                const fx range = fxLength(apart);
                if (range < fxFromInt(record.mins[0]) || (record.mins[1] > 0 && range > fxFromInt(record.mins[1])))
                {
                    rotSound(false);
                    return;
                }
                if (traceShot(*w.world, barrel, eye).fraction >= kFractionOne)
                {
                    updateTime = true;
                    for (int k = 0; k < 3; ++k)
                        state.travel[k] = player.origin[k];
                }
                const fx d[3] = {state.travel[0] - state.base[0], state.travel[1] - state.base[1],
                                 state.travel[2] - state.base[2]};
                const fx flat[3] = {d[0], d[1], 0};
                distance = fxLength(d);
                wantYaw = fxAtan2Turns(d[1], d[0]);
                int pitchUp = static_cast<std::int16_t>(fxAtan2Turns(d[2], fxLength(flat)));
                tankBarrelAdjust(record, distance, wantYaw, pitchUp);
                wantPitch = -pitchUp;
            }
            // Within its reach either way of how it rests.
            int fromRest = static_cast<std::int16_t>(wantYaw - restYaw);
            if (fromRest > yawRange || fromRest < -yawRange)
            {
                fromRest = fromRest > 0 ? yawRange : -yawRange;
                updateTime = false; // (seen, but out of its reach)
            }
            if (updateTime)
                state.speed = 0;
            else if (state.speed < fxFromInt(30000))
                state.speed += ms;
            int pitchFromRest = static_cast<std::int16_t>(wantPitch - restPitch);
            pitchFromRest = pitchFromRest > pitchRange ? pitchRange : (pitchFromRest < -pitchRange ? -pitchRange : pitchFromRest);
            // Ten times the way still to go, a second, up to its rates.
            const int distY = static_cast<std::int16_t>(restYaw + fromRest - tankYaw(state));
            const int distX = static_cast<std::int16_t>(restPitch + pitchFromRest - tankPitch(state));
            auto turn = [&](int dist, int rate)
            {
                std::int64_t v = static_cast<std::int64_t>(dist) * 10;
                v = v > rate ? rate : (v < -rate ? -rate : v);
                const std::int64_t step = v * ms / 1000;
                return static_cast<int>(step == 0 && dist != 0 ? (dist > 0 ? 1 : -1) * (std::abs(dist) < 2 ? std::abs(dist) : 1) : step);
            };
            const int turnY = turn(distY, yawRate), turnX = turn(distX, pitchRate);
            if (turnY != 0 || turnX != 0)
            {
                const std::uint16_t yaw = static_cast<std::uint16_t>(tankYaw(state) + turnY);
                const std::uint16_t pitch = static_cast<std::uint16_t>(tankPitch(state) + turnX);
                state.bits = yaw | (static_cast<std::uint32_t>(pitch) << 16);
                const std::uint16_t angles[3] = {pitch, yaw, 0};
                logicPlaceBrushTurned(w, record.brush, state.base, angles);
            }
            // (Its sound while it turns more than a degree a second.)
            rotSound(std::abs(turnY) * 1000 > 182 * ms || std::abs(turnX) * 1000 > 182 * ms);
            if (manned)
                return;
            // On target -- or, for one that fires at whatever it can see,
            // at it -- for as long as it has seen it lately.
            const bool canFire = state.speed < static_cast<fx>(record.extra[3]);
            const bool los = (record.maxs[0] & kTankLineOfSight) != 0;
            const bool onTarget = std::abs(distX) < pitchTolerance && std::abs(distY) < yawTolerance;
            if (!canFire || !(onTarget || los))
            {
                state.timer = -1;
                return;
            }
            bool fire = true;
            if (los)
            {
                fx forward[3], right[3], up[3];
                tankAxes(state, forward, right, up);
                const fx reach = distance + fxFromInt(16);
                const fx to[3] = {barrel[0] + fxMul(forward[0], reach), barrel[1] + fxMul(forward[1], reach),
                                  barrel[2] + fxMul(forward[2], reach)};
                const fx tall = player.ducked ? kCrouchedFeet : kStandingFeet;
                fx lo[3] = {player.origin[0] - fxFromInt(16), player.origin[1] - fxFromInt(16), player.origin[2] - tall};
                fx hi[3] = {player.origin[0] + fxFromInt(16), player.origin[1] + fxFromInt(16), player.origin[2] + tall};
#if HLDS_WITH(OPFOR)
                // (Or whichever of his allies it has in its sights.)
                const std::int16_t foe = (record.maxs[0] & kTankAllies) ? tankFoeId(state) : kAiPlayer;
                if (foe >= 0)
                    targetBox(w.actors->states[foe], lo, hi);
#endif
                std::int64_t enter;
                const Shot wall = traceShot(*w.world, barrel, to);
                fire = lineEntersBox(barrel, to, lo, hi, enter) && enter <= wall.fraction;
            }
            if (fire)
                tankFire(w, player, index, ms);
            else
                state.timer = -1;
        }

        /// A mortar field's shells, a frame on (CFuncMortarField::FieldUse
        /// and CMortar): called in, the spot is chosen and the whistle heard;
        /// two and a half seconds on, a shell at a time, each a moment after
        /// the one before, each about the spot as far as its spread.
        inline void mortarTick(LogicWorld &w, PlayerState &player, int index, int ms)
        {
            const LogicRecord &record = w.records[index];
            LogicState &state = w.states[index];
            ActorWorld &a = *w.actors;
            auto random = [&](int lo, int hi) { return hi <= lo ? lo : lo + static_cast<int>(chance(a) % static_cast<std::uint32_t>(hi - lo + 1)); };
            // Where a shell falls from `top`: straight down, 4096 at most.
            // The game's line goes through the sky and the solid it starts
            // in -- c2a5g's field has its top in the sky, over the map's
            // roof -- and stops where it first comes into something solid
            // (fallLine), or on a brush entity, as a shot does. 1: on the
            // world, facing `normal` (Q12); 2: on a brush entity; 0: on
            // nothing, at the line's end.
            auto fallTo = [&](const fx *top, fx *at, fx *normal) -> int
            {
                const MoveWorld &world = *w.world;
                const fx below[3] = {top[0], top[1], top[2] - fxFromInt(4096)};
                std::int32_t fraction = kFractionOne;
                int wall = -1;
                bool open = false;
                if (world.nodes != nullptr && world.leaves != nullptr)
                    detail::fallLine(world, world.headNode, 0, kFractionOne, top, below, fraction, wall, open, 0, -1);
                const Shot shot = traceShot(world, top, below, fraction);
                for (int k = 0; k < 3; ++k)
                    at[k] = top[k] + static_cast<fx>((static_cast<std::int64_t>(below[k] - top[k]) * shot.fraction) >> kFractionShift);
                if (shot.mover >= 0)
                    return 2;
                if (wall < 0 || shot.fraction >= kFractionOne)
                    return 0;
                const Plane &plane = world.standing.planes[wall >> 1];
                for (int k = 0; k < 3; ++k)
                    normal[k] = (wall & 1) ? -(plane.normal[k] >> 18) : (plane.normal[k] >> 18);
                return 1;
            };
            if (state.running)
            {
                state.running = false;
                // Where: by chance within it; on who called it; or by its
                // two wheels.
                fx spot[3] = {fxFromInt(random(record.mins[0], record.maxs[0])),
                              fxFromInt(random(record.mins[1], record.maxs[1])), fxFromInt(record.maxs[2])};
                if (record.extra[2] == 1)
                {
                    spot[0] = state.base[0];
                    spot[1] = state.base[1];
                }
                else if (record.extra[2] == 2)
                {
                    const std::uint16_t wheels[2] = {static_cast<std::uint16_t>(record.extra[3]),
                                                     static_cast<std::uint16_t>(record.extra[3] >> 16)};
                    for (int axis = 0; axis < 2; ++axis)
                    {
                        for (int r = 0; r < w.recordCount && wheels[axis] != 0; ++r)
                        {
                            if (w.records[r].name != wheels[axis])
                                continue;
                            const std::int64_t size = record.maxs[axis] - record.mins[axis];
                            spot[axis] = fxFromInt(record.mins[axis]) +
                                         static_cast<fx>((fxFromInt(1) * size * w.states[r].phase) >> 16);
                            break;
                        }
                    }
                }
                for (int k = 0; k < 3; ++k)
                    state.base[k] = spot[k];
                state.phase = static_cast<std::int32_t>(record.extra[0]);
                state.timer = 2500;
                if (w.heard != nullptr && w.sounds != nullptr && w.sounds[index].move != kNoSound)
                    w.heard->add(w.sounds[index].move, nullptr, 127, kRadiusEverywhere, 0, random(95, 124));
                fx landing[3], facing[3];
                fallTo(spot, landing, facing);
                aiSound(a, kSoundDanger, landing, 400, 300);
            }
            if (state.phase <= 0)
                return;
            state.timer -= ms;
            while (state.timer <= 0 && state.phase > 0)
            {
                const int spread = static_cast<int>(record.extra[1]);
                const fx from[3] = {state.base[0] + fxFromInt(random(-spread, spread)),
                                    state.base[1] + fxFromInt(random(-spread, spread)), state.base[2]};
                fx at[3], normal[3];
                int landed = fallTo(from, at, normal);
                // MortarExplode: its streak of light from the sky, and a
                // blast of 200 -- off what it fell on as a grenade's is,
                // along that face, by six tenths of 200 over 24 (105.6 up
                // from a floor); its scorch along the line to it.
                const fx sky[3] = {at[0], at[1], at[2] + fxFromInt(1024)};
                Effect &streak = effectAdd(a, kEffectBeam, at, sky, 4, 120);
                streak.colour = 0x3A9F; // (255, 160, 100)
                fx line[6] = {at[0], at[1], at[2] + fxFromInt(8), at[0], at[1], at[2] - fxFromInt(32)};
                if (landed == 2)
                {
                    // (On a brush entity: its face, if a short look finds
                    // it -- in the sky it does not, and the shell, falling
                    // straight down, came onto its top.)
                    const fx onIt = at[2];
                    blastSpot(*w.world, at, nullptr, 200, line);
                    if (at[2] == onIt)
                    {
                        normal[0] = normal[1] = 0;
                        normal[2] = kFxOne;
                        landed = 1;
                    }
                }
                if (landed == 1)
                {
                    const fx lift = fxFromInt(200 - 24) * 6 / 10;
                    for (int k = 0; k < 3; ++k)
                    {
                        line[k] = at[k] + fxMul(normal[k], fxFromInt(8));
                        line[3 + k] = at[k] - fxMul(normal[k], fxFromInt(32));
                        at[k] += fxMul(normal[k], lift);
                    }
                }
                explodeAt(w, player, at, 200, true, true, true, grenadeSmoke(200), true, nullptr, line);
                if (w.heard != nullptr && w.sounds != nullptr && w.sounds[index].stop != kNoSound)
                    w.heard->add(w.sounds[index].stop, at, 127, kRadiusLarge, 0, random(95, 124));
                --state.phase;
                state.timer += random(200, 500);
            }
        }
    } // namespace detail

    /// How squarely a tank's controls must be faced to be taken (VIEW_FIELD_NARROW).
    inline constexpr fx kTankMinFacing = 2867;

    /// The tank a player has at its controls, or -1.
    inline int tankManned(const LogicWorld &w)
    {
        for (int i = 0; i < w.recordCount; ++i)
        {
            if (w.records[i].kind == static_cast<std::uint8_t>(LogicKind::TankControls) && w.states[i].bits != 0)
                return static_cast<int>(w.states[i].bits) - 1;
        }
        return -1;
    }

    /// Let go of the controls, if a player has any.
    inline void tankRelease(LogicWorld &w)
    {
        for (int i = 0; i < w.recordCount; ++i)
        {
            LogicState &controls = w.states[i];
            if (w.records[i].kind != static_cast<std::uint8_t>(LogicKind::TankControls) || controls.bits == 0)
                continue;
            const int tank = static_cast<int>(controls.bits) - 1;
            controls.bits = 0;
            if (tank >= 0 && tank < w.recordCount)
            {
                w.states[tank].phase = 0;
                w.states[tank].timer = -1;
            }
        }
    }

    /// The controls of a gun the player would take with USE: their record,
    /// the gun's in `tankAt`, or -1 (tankUse).
    inline int tankToUse(const LogicWorld &w, const PlayerState &player, const fx *forward, int &tankAt)
    {
        for (int i = 0; i < w.recordCount; ++i)
        {
            const LogicRecord &record = w.records[i];
            if (record.kind != static_cast<std::uint8_t>(LogicKind::TankControls) || w.states[i].dead)
                continue;
            const fx mins[3] = {fxFromInt(record.mins[0]), fxFromInt(record.mins[1]), fxFromInt(record.mins[2])};
            const fx maxs[3] = {fxFromInt(record.maxs[0]), fxFromInt(record.maxs[1]), fxFromInt(record.maxs[2])};
            const fx eye[3] = {player.origin[0], player.origin[1], player.origin[2] + player.viewHeight};
            fx reach[3], to[3];
            for (int a = 0; a < 3; ++a)
            {
                const fx &from = player.origin[a];
                reach[a] = (from < mins[a] ? mins[a] : (from > maxs[a] ? maxs[a] : from)) - from;
                to[a] = (eye[a] < mins[a] ? mins[a] : (eye[a] > maxs[a] ? maxs[a] : eye[a])) - eye[a];
            }
            if (!fxLengthAtMost(reach, kUseRange))
                continue;
            const fx distance = fxLength(to);
            if (distance > 0 && (static_cast<std::int64_t>(to[0]) * forward[0] + static_cast<std::int64_t>(to[1]) * forward[1] +
                                 static_cast<std::int64_t>(to[2]) * forward[2]) /
                                        distance <
                                    kTankMinFacing)
                continue;
            for (int t = 0; t < w.recordCount && record.target != 0; ++t)
            {
                const LogicRecord &tank = w.records[t];
                // (Not one another player has: a game between consoles.)
                if (tank.name != record.target || tank.kind != static_cast<std::uint8_t>(LogicKind::Tank) ||
                    !(tank.maxs[0] & kTankCanControl) || w.states[t].dead || w.states[t].phase == 1 ||
                    !logicMasterAllows(w, t))
                    continue;
                tankAt = t;
                return i;
            }
        }
        return -1;
    }

    /// USE: at a tank's controls, take them (StartControl) -- or, having
    /// them, let go (StopControl). False if neither: USE is something
    /// else's. The controls are thin and nothing stops the player at them:
    /// as PlayerUse has it, they are within 64 units and in front of the view
    /// (`forward`, unit length), no nearer than that is asked.
    inline bool tankUse(LogicWorld &w, const PlayerState &player, const fx *forward)
    {
        if (tankManned(w) >= 0)
        {
            tankRelease(w);
            return true;
        }
        int t = -1;
        const int i = tankToUse(w, player, forward, t);
        if (i < 0)
            return false;
        w.states[i].bits = static_cast<std::uint32_t>(t) + 1;
        for (int a = 0; a < 3; ++a)
            w.states[i].base[a] = player.origin[a];
        LogicState &state = w.states[t];
        state.phase = 1;
        state.timer = 0;
        state.travel[0] = static_cast<fx>(detail::tankYaw(state));
        state.travel[1] = static_cast<std::int16_t>(detail::tankPitch(state));
        return true;
    }

    /// A frame of the player at a tank's controls (ControllerPostFrame,
    /// and TrackTarget's part of it): it turns to where they look, and fires
    /// while they hold fire, at its rate. They let go of it by going more
    /// than 30 units from where they took it, or by dying.
    inline void tankControl(LogicWorld &w, PlayerState &player, std::uint16_t viewYaw, std::int16_t viewPitch,
                            bool attack, int ms)
    {
        int controls = -1;
        for (int i = 0; i < w.recordCount && controls < 0; ++i)
        {
            if (w.records[i].kind == static_cast<std::uint8_t>(LogicKind::TankControls) && w.states[i].bits != 0)
                controls = i;
        }
        if (controls < 0)
            return;
        const int tank = static_cast<int>(w.states[controls].bits) - 1;
        const fx moved[3] = {player.origin[0] - w.states[controls].base[0], player.origin[1] - w.states[controls].base[1],
                             player.origin[2] - w.states[controls].base[2]};
        if (player.health <= 0 || !fxLengthBelow(moved, fxFromInt(30)) || tank < 0 || tank >= w.recordCount ||
            w.states[tank].dead)
        {
            tankRelease(w);
            return;
        }
        LogicState &state = w.states[tank];
        state.travel[0] = viewYaw;
        state.travel[1] = -viewPitch; // (the view looks up positive; the gun tips down positive)
        if (state.timer > 0)
            state.timer -= ms;
        if (!attack || state.timer > 0)
            return;
        const LogicRecord &record = w.records[tank];
        const int rate = static_cast<int>(record.extra[2] & 0xFFFF);
        state.timer = rate > 0 ? 16000 / rate : 1000;
        fx barrel[3];
        detail::tankBarrel(w, tank, barrel);
        detail::tankShoot(w, player, tank, barrel, true);
        detail::tankFlash(w, tank, barrel);
        aiWeaponVolume(w, kLoudGunVolume);
        logicUseTargets(w, player, tank, kUseToggle, 0);
    }

    /// A round another player fired from tank `index`, which stopped at
    /// `at`, as this console sees it (a game between consoles): its flash,
    /// its tracer, beam or shell, what the map has it set off (its sound) --
    /// and nothing hurt: whom it hurt, their console says.
    inline void tankShown(LogicWorld &w, PlayerState &player, int index, const fx *at)
    {
        const LogicRecord &record = w.records[index];
        ActorWorld &a = *w.actors;
        fx barrel[3];
        detail::tankBarrel(w, index, barrel);
        const int variant = static_cast<int>((record.extra[2] >> 29) & 3);
        if (variant == kTankRocket)
        {
            if (w.heard != nullptr)
                w.heard->add(CommonSound::RocketFire, barrel, 127, kRadiusLarge);
        }
        else if (variant == kTankMortar)
        {
            const int magnitude = record.mins[2] > 0 ? record.mins[2] : 100;
            explodeAt(w, player, at, magnitude, true, true, false, explosionSmoke(magnitude), true);
        }
        else
        {
            // (a laser's beam in its env_laser's colour, else a tracer)
            std::uint16_t colour = 0;
            for (int r = 0; r < w.recordCount && variant == kTankLaser && record.netName != 0; ++r)
            {
                if (w.records[r].name == record.netName && w.records[r].kind == static_cast<std::uint8_t>(LogicKind::Beam))
                    colour = static_cast<std::uint16_t>(w.records[r].extra[2] & 0x7FFF);
            }
            const fx d[3] = {at[0] - barrel[0], at[1] - barrel[1], at[2] - barrel[2]};
            const int flies = fxToInt(fxLength(d)) / 6; // (tracerAdd's)
            const bool laser = variant == kTankLaser;
            const int ms = laser ? 150 : (flies < 60 ? 60 : (flies > 2000 ? 2000 : flies));
            Effect &e = effectAdd(a, laser ? kEffectBeam : kEffectTracer, barrel, at, laser ? 4 : 0, ms);
            if (laser)
                e.colour = colour != 0 ? colour : 0x7C1F;
        }
        detail::tankFlash(w, index, barrel);
        logicUseTargets(w, player, index, kUseToggle, 0);
    }

    /// The next weapon the player has after the one in hand; kWeaponNone if
    /// they have none.
    inline std::uint8_t weaponAfter(const PlayerState &player)
    {
        for (int n = 1; n <= kWeaponCount; ++n)
        {
            const auto which = static_cast<std::uint8_t>((player.inv.current + n) % kWeaponCount);
            if (which != kWeaponNone && hasWeapon(player, which))
                return which;
        }
        return kWeaponNone;
    }
    inline std::uint8_t weaponAfter(const Inventory &inv)
    {
        PlayerState player;
        player.inv = inv;
        return weaponAfter(player);
    }

    /// What weapon `which` weighs in its game (ItemInfo::iWeight), which the
    /// one taken out when another runs out is chosen by: the heavier, the
    /// more it is taken out. By weapon, Half-Life's, Opposing Force's, They
    /// Hunger's; what is swung weighs nothing.
    inline constexpr std::int8_t kWeaponWeights[] = {
        0,  0,  10, 15, 5,  15, 15, 10, -10, -10, 5,  20, 20, 20, 10, // none .. hornetgun
#if HLDS_WITH(OPFOR) || HLDS_WITH(HUNGER)
        0,  2,  21, 15, 20, 10, 10, 20, 15,  5,                       // knife .. penguin
#elif HLDS_WITH(DECAY)
        0,  0,  0,  0,  0,  20,                                       // .. its aliens' hands, the displacer
#endif
#if HLDS_WITH(HUNGER)
        0,  0,  15, 15, 15, 15, 15,                                   // shovel .. medkit
#endif
    };
    inline int weaponWeight(int which)
    {
#if HLDS_WITH(HUNGER)
        if (which == kWeaponHornetgun && activeGame == kGameHunger)
            return 15; // (its chaingun)
#endif
        return static_cast<unsigned>(which) < sizeof kWeaponWeights ? kWeaponWeights[which] : 0;
    }

    /// What is taken out when the last of something thrown or put down
    /// (`spent`) is gone, as the game's GetNextBestWeapon chooses: the first
    /// other one of the same weight with something to fire, else the
    /// heaviest with something to fire -- never one lighter than nothing
    /// (the satchel, the tripmine) -- else nothing (kWeaponNone). Slot by
    /// slot, each slot's last first: the game looks at a slot's weapons as
    /// they were found, the last found first, and a slot's later weapons are
    /// the ones found later (weaponsOfCategory's slots, so read).
    [[gnu::noinline]] HL_COLD std::uint8_t weaponBest(const PlayerState &player, int spent)
    {
        static const std::uint8_t kHalfLife[] = {kWeaponCrowbar, kWeaponPython,  kWeaponGlock,     kWeaponCrossbow,
                                                 kWeaponShotgun, kWeaponMp5,     kWeaponHornetgun, kWeaponEgon,
                                                 kWeaponGauss,   kWeaponRpg,     kWeaponSnark,     kWeaponTripmine,
                                                 kWeaponSatchel, kWeaponGrenade, kWeaponNone};
        const std::uint8_t *order = kHalfLife;
#if HLDS_WITH(OPFOR)
        static const std::uint8_t kOpFor[] = {
            kWeaponGrapple, kWeaponKnife,   kWeaponPipeWrench, kWeaponCrowbar,   kWeaponEagle,     kWeaponPython,
            kWeaponGlock,   kWeaponCrossbow, kWeaponShotgun,   kWeaponMp5,       kWeaponHornetgun, kWeaponEgon,
            kWeaponGauss,   kWeaponRpg,     kWeaponPenguin,    kWeaponSnark,     kWeaponTripmine,  kWeaponSatchel,
            kWeaponGrenade, kWeaponSniper,  kWeaponDisplacer,  kWeaponM249,      kWeaponShock,     kWeaponSpores,
            kWeaponNone};
        if (activeGame == kGameOpFor)
            order = kOpFor;
#endif
#if HLDS_WITH(DECAY)
        static const std::uint8_t kDecay[] = {
            kWeaponVorti,   kWeaponCrowbar,  kWeaponPython,    kWeaponGlock,    kWeaponCrossbow, kWeaponShotgun,
            kWeaponMp5,     kWeaponHornetgun, kWeaponEgon,     kWeaponGauss,    kWeaponRpg,      kWeaponDisplacer,
            kWeaponSnark,   kWeaponTripmine, kWeaponSatchel,   kWeaponGrenade,  kWeaponNone};
        if (activeGame == kGameDecay)
            order = kDecay;
#endif
#if HLDS_WITH(HUNGER)
        static const std::uint8_t kHunger[] = {
            kWeaponSpanner, kWeaponShovel,   kWeaponCrowbar,  kWeaponTaurus,   kWeaponAp9,  kWeaponPython,
            kWeaponGlock,   kWeaponEinar1,   kWeaponHkg36,    kWeaponCrossbow, kWeaponShotgun, kWeaponMp5,
            kWeaponHornetgun, kWeaponEgon,   kWeaponGauss,    kWeaponRpg,      kWeaponMedkit, kWeaponSnark,
            kWeaponTripmine, kWeaponSatchel, kWeaponGrenade,  kWeaponNone};
        if (activeGame == kGameHunger)
            order = kHunger;
#endif
        const int weight = weaponWeight(spent);
        std::uint8_t best = kWeaponNone;
        int bestWeight = -1;
        for (; *order != kWeaponNone; ++order)
        {
            const std::uint8_t which = *order;
            if (which == spent || !hasWeapon(player, which) || weaponDry(player, which))
                continue;
            const int heavy = weaponWeight(which);
            if (heavy > -1 && heavy == weight)
                return which;
            if (heavy > bestWeight)
            {
                best = which;
                bestWeight = heavy;
            }
        }
        return best;
    }

    /// The weapon `step` places on from the one in hand (1 the next, -1 the
    /// one before), among those the player has, going round: what to ask
    /// weaponsTick to take out. kWeaponNone for no step, or nothing else to
    /// take.
    inline std::uint8_t weaponStepped(const PlayerState &player, int step)
    {
        if (step == 0)
            return kWeaponNone;
        for (int n = 1; n < kWeaponCount; ++n)
        {
            const int at = (player.inv.current + (step > 0 ? n : kWeaponCount - n)) % kWeaponCount;
            if (at != kWeaponNone && at != player.inv.current && hasWeapon(player, at))
                return static_cast<std::uint8_t>(at);
        }
        return kWeaponNone;
    }
    inline std::uint8_t weaponStepped(const Inventory &inv, int step)
    {
        PlayerState player;
        player.inv = inv;
        return weaponStepped(player, step);
    }

    namespace detail
    {
        /// The crowbar's blow, as the game makes it: along the view for
        /// kCrowbarReach units; and if that meets nothing, a box the size of
        /// someone crouching swept the same way, which is what lets a swing
        /// land on what is beside the line and not on it. Hurts what it
        /// meets by `damage`; sounds as what it met sounds; a wall's dent is
        /// left for a fifth of a second later (WeaponState::dentMs). Returns
        /// a kMet*.
        /// What a blow sounds of: one of `flesh` on flesh, one of `ring` off
        /// a wall (with the wall's own); and whether a wall keeps its mark.
        struct MeleeSounds
        {
            CommonSound flesh[3];
            std::uint8_t fleshCount;
            CommonSound ring[2];
            bool dent;
        };
        inline constexpr MeleeSounds kCrowbarSounds = {
            {CommonSound::CrowbarFlesh, CommonSound::CrowbarFlesh2, CommonSound::CrowbarFlesh3}, 3,
            {CommonSound::CrowbarHit, CommonSound::CrowbarHit2}, true};

        inline int crowbarBlow(LogicWorld &w, PlayerState &player, WeaponState &state, const fx *eye,
                               const fx *forward, int damage, const MeleeSounds &sounds = kCrowbarSounds)
        {
            int met = kMetNothing;
#if HLDS_WITH(HUNGER)
            std::uint8_t struckKind = 0; // (what it met: They Hunger's skeletons ring as bones)
            fireLine(w, player, eye, forward, kCrowbarReach, damage, false, false, &met, -1, nullptr, kDmgClub, false,
                     true, &struckKind);
#else
            fireLine(w, player, eye, forward, kCrowbarReach, damage, false, false, &met, -1, nullptr, kDmgClub);
#endif
            const fx end[3] = {eye[0] + forward[0] * kCrowbarReach, eye[1] + forward[1] * kCrowbarReach,
                               eye[2] + forward[2] * kCrowbarReach};
            fx probe[3] = {eye[0] + forward[0] * (kCrowbarReach + 16), eye[1] + forward[1] * (kCrowbarReach + 16),
                           eye[2] + forward[2] * (kCrowbarReach + 16)};
            bool breaks = false;
            if (met == kMetNothing && w.actors != nullptr)
            {
                // The box: whoever stands within half its width of the line.
                ActorWorld &a = *w.actors;
                int best = -1;
                std::int64_t nearest = kFractionOne;
                for (int i = 0; i < a.count; ++i)
                {
                    const ActorState &actor = a.states[i];
                    if (!roundMeets(actor))
                        continue;
                    fx mins[3], maxs[3];
                    targetBox(actor, mins, maxs);
                    // (A body that has fallen: the game's thin box at its
                    // feet, a unit high, that its hull trace meets.)
                    if (actor.ai == kAiDead)
                        maxs[2] = mins[2] + fxFromInt(1);
                    for (int k = 0; k < 3; ++k)
                    {
                        mins[k] -= fxFromInt(k == 2 ? 18 : 16);
                        maxs[k] += fxFromInt(k == 2 ? 18 : 16);
                    }
                    std::int64_t enter = 0;
                    if (lineEntersBox(eye, end, mins, maxs, enter) && enter < nearest)
                    {
                        nearest = enter;
                        best = i;
                    }
                }
                if (best >= 0)
                {
                    const bool standing = a.states[best].ai < kAiDying;
                    monsterHurt(w, best, damage, false);
                    const ActorState &struck = a.states[best];
                    fx mins[3], maxs[3];
                    targetBox(struck, mins, maxs);
                    const fx at[3] = {struck.pos[0], struck.pos[1], (mins[2] + maxs[2]) / 2};
                    const bool killed = standing && (struck.ai >= kAiDying || !struck.active);
                    bleed(w, best, at, forward, damage);
                    met = !isFlesh(struck.kind) ? kMetThing : (killed ? kMetKilled : kMetFlesh);
#if HLDS_WITH(HUNGER)
                    struckKind = struck.kind;
#endif
                }
            }
            if (met == kMetNothing)
            {
                // ... and the world, and what stands in it.
                const Trace sweep = traceAll(*w.world, true, eye, end);
                if (!sweep.startSolid && sweep.fraction < kFractionOne)
                {
                    met = kMetWall;
                    // (Where on it: on from where the box stopped, into
                    // what stopped it.)
                    for (int k = 0; k < 3; ++k)
                        probe[k] = sweep.endPos[k] - static_cast<fx>((static_cast<std::int64_t>(sweep.normal[k]) * 28) >> 18);
                    if (sweep.mover >= 0)
                    {
                        for (int i = 0; i < w.recordCount; ++i)
                        {
                            if (w.records[i].brush == static_cast<std::uint16_t>(sweep.mover) && !w.states[i].dead &&
                                takesBlows(w.records[i]))
                            {
                                w.struckFrom[0] = forward[0];
                                w.struckFrom[1] = forward[1];
                                w.struckFrom[2] = forward[2];
                                logicStrike(w, player, i, damage, kDmgClub, true);
                                met = kMetThing;
                            }
                        }
                    }
                }
            }
            else if (met == kMetThing)
            {
                breaks = true;
            }
            if (w.heard == nullptr || met == kMetNothing)
                return met;

            if (met == kMetFlesh || met == kMetKilled)
            {
#if HLDS_WITH(HUNGER)
                // (One of They Hunger's skeletons: one of its three.)
                if (hungerSkeleton(struckKind))
                {
                    const int which = w.actors != nullptr ? static_cast<int>(chance(*w.actors) % 3) : 0;
                    w.heard->add(static_cast<CommonSound>(static_cast<int>(CommonSound::KellyHit1) + which), nullptr, 127, 0);
                    return met;
                }
#endif
                // One of its thuds.
                w.heard->add(sounds.flesh[w.actors != nullptr ? chance(*w.actors) % sounds.fleshCount : 0], nullptr, 127, 0);
                return met;
            }
            // A wall, or a thing: where, and what it is made of. Each
            // material has its own sound, as loud as the game has it, and
            // lets the crowbar's own ring more or less.
            fx at[3] = {end[0], end[1], end[2]}, normal[3] = {0, 0, 0};
            int on = -1;
            const bool found = traceShotWall(*w.world, eye, probe, at, normal, &on);
            // (The world's by its texture there; a brush entity's -- a
            // door, a crate -- by its own.)
            const Material made = found ? detail::surfaceMaterial(w, at, normal, on) : Material::Concrete;
            const MaterialHit &struck = materialHit(made);
            std::uint32_t roll = w.actors != nullptr ? chance(*w.actors) : 0;
            // (On something that breaks, both are quieter. Flesh has
            // neither: the game's crowbar makes no sound on it.)
            const bool flesh = made == Material::Flesh;
            const int loud = flesh ? 0 : (breaks ? struck.loud * 2 / 3 : struck.loud);
            const int ring = flesh ? 0 : (breaks ? struck.ring / 2 : struck.ring);
            if (loud > 0)
                w.heard->add(materialHitSound(struck, roll), at, loud, kRadiusLarge, 0, 96 + static_cast<int>((roll >> 8) & 15));
            if (ring > 0)
                w.heard->add(sounds.ring[(roll >> 16) & 1 ? 0 : 1], nullptr, ring, 0);
            if (ring > 0 && w.heard->count > 0)
                w.heard->events[w.heard->count - 1].pitch = static_cast<std::uint8_t>(98 + ((roll >> 20) & 3));
            // The dent, a moment later -- on a wall; a thing that breaks has
            // its own marks.
            if (found && met == kMetWall && sounds.dent)
            {
                state.dentMs = 200;
                for (int k = 0; k < 3; ++k)
                {
                    state.dentAt[k] = at[k];
                    state.dentNormal[k] = normal[k];
                }
            }
            // Loud enough to turn a head.
            if (w.actors != nullptr)
            {
                for (int k = 0; k < 3; ++k)
                    w.actors->noise[k] = player.origin[k];
                w.actors->noiseMs = 600;
            }
            return met;
        }

        /// A swing of the crowbar has landed: the hand's other swing (the
        /// game has two for a blow that lands, turn about), and a quarter
        /// of a second -- unless it killed, which in the game ends the
        /// matter there and then.
        inline void crowbarLanded(WeaponState &state, int met)
        {
            static const char *const kHits[] = {"attack2hit", "attack3hit"};
            state.anim = kHits[state.swingHit++ % 2];
            state.retryMs = 0;
            if (met != kMetKilled)
                state.cooldownMs = 250;
        }
    } // namespace detail

    /// The weapon in hand, for `ms` more milliseconds: `attack` is the
    /// trigger held, `next` a press of "the other weapon", `second` the
    /// other button held: the MP5's launcher, and for any other gun
    /// "reload"; `pick` a weapon asked for by name (a kWeapon*; 0 none),
    /// taken if it is carried -- and if it is the one in hand already,
    /// reloaded; `reload` a reload asked for outright, of any gun (the
    /// MP5 too, which the other button cannot reload while it has
    /// grenades to launch). `forward`, `right` and `up` are the view's (Q12). Returns
    /// kWeapon* for what it did, for whoever draws it.
    /// Where the RPG's laser falls: the first thing along the view.
    inline void laserDot(const MoveWorld &world, const fx *eye, const fx *forward, fx *dot)
    {
        const fx end[3] = {eye[0] + forward[0] * 8192, eye[1] + forward[1] * 8192, eye[2] + forward[2] * 8192};
        const Shot shot = traceShot(world, eye, end);
        for (int i = 0; i < 3; ++i)
            dot[i] = eye[i] + static_cast<fx>((static_cast<std::int64_t>(end[i] - eye[i]) * shot.fraction) >> kFractionShift);
    }

    // ------------------------------------------------------------- autoaim
    //
    // The game's GetAutoaimVector and AutoaimDeflection (player.cpp): on
    // EASY and MEDIUM a gun's round goes to the monster nearest the line of
    // sight, within that gun's cone, instead of straight on -- a third of
    // the way there on EASY, nine tenths on MEDIUM (the game clears what it
    // kept every time: "always use non-sticky autoaim"), never more than 12
    // degrees across or 25 up and down; on DIFFICULT, straight on.

    /// The cone a gun aims within, as its sine (Q12): the pistol's first
    /// fire and the python 10 degrees, the MP5's first fire and the shotgun
    /// 5; 0 for what does not aim (the pistol's quick fire, the launcher,
    /// the crossbow, what is thrown).
    inline fx autoaimCone(std::uint8_t weapon, bool secondary)
    {
        switch (weapon)
        {
        case kWeaponGlock:   return secondary ? 0 : 711;  // (AUTOAIM_10DEGREES)
        case kWeaponPython:  return 711;
        case kWeaponMp5:     return secondary ? 0 : 357;  // (AUTOAIM_5DEGREES)
        case kWeaponShotgun: return 357;
#if HLDS_WITH(HUNGER)
        // (They Hunger's AP9 looks 5 degrees about it, its Taurus 10.)
        case kWeaponAp9:     return 357;
        case kWeaponTaurus:  return 711;
#endif
        default:             return 0;
        }
    }

    namespace detail
    {
        /// A direction's yaw and pitch, in turns (65536 a circle; up is
        /// positive).
        inline void autoaimAngles(const fx *dir, std::int32_t &yaw, std::int32_t &pitch)
        {
            const fx flat = static_cast<fx>(isqrt64(static_cast<std::uint64_t>(static_cast<std::int64_t>(dir[0]) * dir[0] +
                                                                              static_cast<std::int64_t>(dir[1]) * dir[1])));
            yaw = static_cast<std::int16_t>(fxAtan2Turns(dir[1], dir[0]));
            pitch = static_cast<std::int16_t>(fxAtan2Turns(dir[2], flat));
        }
    } // namespace detail

    namespace detail
    {
#if HLDS_WITH(UNITS)
        /// Whether actor `index` is what a shooting lesson of the disc's
        /// counts the hits of (LogicKind::HitCounter).
        inline bool hitsCounted(const LogicWorld &w, int index)
        {
            for (int i = 0; activeEdition == kEditionPs2 && i < w.recordCount; ++i)
                if (w.records[i].kind == static_cast<std::uint8_t>(LogicKind::HitCounter) &&
                    w.records[i].extra[2] == static_cast<std::uint32_t>(index) + 1)
                    return true;
            return false;
        }
#endif
        /// Of the monsters in sight of `eye`, the one that takes least
        /// turning to from `forward` (its `right` and `up`; all Q12): in
        /// front, within the cone (across, and half as much up and down), a
        /// little further for being further off -- and not a friend. Which
        /// (-1: none), and the way to its middle in `best`. `lock`: for
        /// Lock-On, which also holds on what a shooting lesson counts the
        /// hits of (HlUnits.hpp).
        inline int aimNearest(const LogicWorld &w, const fx *eye, const fx *forward, const fx *right, const fx *up,
                              fx cone, fx *best, [[maybe_unused]] bool lock = false)
        {
            const ActorWorld &a = *w.actors;
            std::int64_t bestDot = cone;
            int found = -1;
            for (int i = 0; i < a.count; ++i)
            {
                const ActorState &actor = a.states[i];
                // (A zombie cop is one of the people who is not a friend.)
                if (!actor.active || actor.ai >= kAiDying || !canBeHurt(actor.kind))
                    continue;
                if ((!fights(actor.kind) || isPerson(actor.kind)) && !zombieCop(actor))
                {
#if HLDS_WITH(UNITS)
                    if (!lock || !hitsCounted(w, i))
#endif
                        continue;
                }
                fx mins[3], maxs[3];
                targetBox(actor, mins, maxs);
                const fx center[3] = {(mins[0] + maxs[0]) / 2, (mins[1] + maxs[1]) / 2, (mins[2] + maxs[2]) / 2};
                const fx d[3] = {center[0] - eye[0], center[1] - eye[1], center[2] - eye[2]};
                const fx length = fxLength(d);
                if (length <= 0)
                    continue;
                fx dir[3];
                for (int k = 0; k < 3; ++k)
                    dir[k] = static_cast<fx>((static_cast<std::int64_t>(d[k]) << kFxShift) / length);
                if (fxMul(dir[0], forward[0]) + fxMul(dir[1], forward[1]) + fxMul(dir[2], forward[2]) < 0)
                    continue;
                const fx across = fxMul(dir[0], right[0]) + fxMul(dir[1], right[1]) + fxMul(dir[2], right[2]);
                const fx upward = fxMul(dir[0], up[0]) + fxMul(dir[1], up[1]) + fxMul(dir[2], up[2]);
                std::int64_t dot = (across < 0 ? -across : across) + (upward < 0 ? -upward : upward) / 2;
                dot += dot * fxToInt(length) / (5 * 8192); // (1 + 0.2 of how far, of 8192)
                if (dot > bestDot)
                    continue;
                if (traceShot(*w.world, eye, center).fraction < kFractionOne)
                    continue;
                bestDot = dot;
                found = i;
                for (int k = 0; k < 3; ++k)
                    best[k] = dir[k];
            }
            return found;
        }
    } // namespace detail

    /// Where a gun with `cone` (autoaimCone) fires, from `eye` looking along
    /// `forward` (with its `right` and `up`, Q12): into `aimed`. What it
    /// found is the player's `autoAim` (for the crosshair: where it is put,
    /// and whether it is on something).
    inline void autoaim(LogicWorld &w, PlayerState &player, const fx *eye, const fx *forward, const fx *right,
                        const fx *up, fx cone, fx *aimed)
    {
        for (int i = 0; i < 3; ++i)
            aimed[i] = forward[i];
        AutoAim &aim = player.autoAim.value;
        aim = AutoAim();
        const int level = skillLevelOf(w);
        if (level == kSkillHard || cone <= 0 || w.noAutoaim.value || w.actors == nullptr || w.world == nullptr)
            return;
        const ActorWorld &a = *w.actors;
        // Straight on already meets something that can be hurt: so be it
        // (and the crosshair is on target if it is a monster).
        const fx far[3] = {eye[0] + forward[0] * 8192, eye[1] + forward[1] * 8192, eye[2] + forward[2] * 8192};
        const Shot wall = traceShot(*w.world, eye, far);
        std::int64_t nearest = wall.fraction;
        bool onActor = false;
        for (int i = 0; i < a.count; ++i)
        {
            const ActorState &actor = a.states[i];
            if (!actor.active || actor.ai >= kAiDying || !canBeHurt(actor.kind))
                continue;
            fx mins[3], maxs[3];
            targetBox(actor, mins, maxs);
            std::int64_t enter = 0;
            if (lineEntersBox(eye, far, mins, maxs, enter) && enter < nearest)
            {
                nearest = enter;
                onActor = true;
            }
        }
        if (onActor || (wall.mover >= 0 && detail::blowTaker(w, wall.mover) >= 0))
        {
            aim.onTarget = onActor;
            return;
        }
        fx best[3];
        if (detail::aimNearest(w, eye, forward, right, up, cone, best) < 0)
            return;
        std::int32_t viewYaw, viewPitch, toYaw, toPitch;
        detail::autoaimAngles(forward, viewYaw, viewPitch);
        detail::autoaimAngles(best, toYaw, toPitch);
        std::int32_t yaw = static_cast<std::int16_t>(toYaw - viewYaw);
        std::int32_t pitch = static_cast<std::int16_t>(toPitch - viewPitch);
        constexpr std::int32_t kMostYaw = 12 * 65536 / 360, kMostPitch = 25 * 65536 / 360;
        yaw = yaw > kMostYaw ? kMostYaw : (yaw < -kMostYaw ? -kMostYaw : yaw);
        pitch = pitch > kMostPitch ? kMostPitch : (pitch < -kMostPitch ? -kMostPitch : pitch);
        // (EASY: a third of it; MEDIUM: nine tenths.)
        const int share = level == kSkillEasy ? 33 : 90;
        yaw = yaw * share / 100;
        pitch = pitch * share / 100;
        aim.yaw = static_cast<std::int16_t>(yaw);
        aim.pitch = static_cast<std::int16_t>(pitch);
        aim.onTarget = true;
        fx ys, yc, ps, pc;
        fxSinCos(static_cast<std::uint16_t>(viewYaw + yaw), ys, yc);
        fxSinCos(static_cast<std::uint16_t>(viewPitch + pitch), ps, pc);
        aimed[0] = fxMulShort(pc, yc); // (sines and cosines: 16-bit)
        aimed[1] = fxMulShort(pc, ys);
        aimed[2] = ps;
    }

    namespace detail
    {
        inline std::uint32_t weaponsTickBody(LogicWorld &w, PlayerState &player, WeaponState &state, std::uint32_t shotSeed,
                                             const fx *eye, const fx *forward, const fx *right, const fx *up,
                                             bool attack, bool next, int ms, bool second, int pick, bool reload);
    }

    /// How loud each gun is to the monsters when it fires (the game's
    /// m_iWeaponVolume, weapon by weapon); `secondary`: its other fire.
    inline int weaponVolume(std::uint8_t weapon, bool secondary)
    {
#if HLDS_WITH(DECAY)
        if (activeGame == kGameDecay && weapon == kWeaponVorti)
            return kGaussFireVolume;
#endif
        switch (weapon)
        {
        case kWeaponGlock:
        case kWeaponMp5:       return kNormalGunVolume;
        case kWeaponShotgun:
        case kWeaponPython:
        case kWeaponRpg:       return kLoudGunVolume;
        case kWeaponCrossbow:
        case kWeaponSnark:     return kQuietGunVolume;
        case kWeaponGauss:     return kGaussFireVolume;
        case kWeaponEgon:      return kEgonVolume;
        case kWeaponHornetgun: return secondary ? kNormalGunVolume : kQuietGunVolume;
        default:               return 0; // (the crowbar's is by what it hits; what is thrown, none)
        }
    }

#if HLDS_WITH(DECAY)
    // Decay's weapons (HlDecayWeapons.hpp).
    namespace decay
    {
        inline std::uint32_t weaponTick(LogicWorld &w, PlayerState &player, WeaponState &state, const fx *eye,
                                        const fx *forward, const fx *right, const fx *up, bool attack, bool second,
                                        int ms);
    } // namespace decay
#endif
#if HLDS_WITH(HUNGER)
    // They Hunger's weapons (HlHungerWeapons.hpp).
    namespace hunger
    {
        inline bool weaponOwns(int weapon);
        inline void chaingunPutAway(LogicWorld &w);
        inline bool silenced(const PlayerState &player);
        inline bool silencer(PlayerState &player, WeaponState &state, bool attack, bool second, int ms);
        inline std::uint32_t weaponTick(LogicWorld &w, PlayerState &player, WeaponState &state, const fx *eye,
                                        const fx *forward, const fx *right, const fx *up, bool attack, bool second,
                                        bool reload, int ms);
    } // namespace hunger
#endif

    /// The weapon in hand, a tick: `attack`, `second` the triggers, `next`
    /// the next weapon, `pick` one asked for by name, `reload` a reload.
    /// `shotSeed`: the tick's command's random_seed, as the game's engine
    /// gives each command one more -- its rounds' spread is drawn from it
    /// (HlSharedRandom.hpp); the console counts its ticks.
    inline std::uint32_t weaponsTick(LogicWorld &w, PlayerState &player, WeaponState &state,
                                     const fx *eye, const fx *forward, const fx *right, const fx *up,
                                     bool attack, bool next, int ms, bool second = false, int pick = 0,
                                     bool reload = false, std::uint32_t shotSeed = 0)
    {
        const std::uint8_t held = player.inv.current;
        w.laser.value.on = false; // (the RPG's, in hand, says it is there)
        const std::uint32_t did = detail::weaponsTickBody(w, player, state, shotSeed, eye, forward, right, up, attack,
                                                          next, ms, second, pick, reload);
        // (Not fired: where it would go, for the crosshair -- as the game's
        // guns look at each idle moment.)
        if (!(did & kWeaponFired))
        {
            fx aimed[3];
            autoaim(w, player, eye, forward, right, up, autoaimCone(player.inv.current, false), aimed);
        }
        if ((did & kWeaponFired) && w.achievements != nullptr)
            w.achievements->push(AchEventType::Used, 0, held);
        if ((did & kWeaponFired) && held != kWeaponCrowbar)
        {
#if HLDS_WITH(HUNGER)
            // (They Hunger's pistol with its silencer on is quiet.)
            const int volume = activeGame == kGameHunger && held == kWeaponGlock && hunger::silenced(player)
                                   ? kQuietGunVolume
                                   : weaponVolume(held, (did & kWeaponSecondary) != 0);
#else
            const int volume = weaponVolume(held, (did & kWeaponSecondary) != 0);
#endif
            if (volume > 0)
                aiWeaponVolume(w, volume);
        }
        return did;
    }

    inline std::uint32_t detail::weaponsTickBody(LogicWorld &w, PlayerState &player, WeaponState &state,
                                                 std::uint32_t shotSeed, const fx *eye, const fx *forward, const fx *right, const fx *up,
                                                 bool attack, bool next, int ms, bool second, int pick, bool reload)
    {
        Inventory &inv = player.inv;
        std::uint32_t did = 0;
        if (state.cooldownMs > 0)
            state.cooldownMs -= ms;
        else if (state.readyMs < 100000)
            state.readyMs += ms; // (how long it has been ready: the crowbar's whole blow)
        if (state.secondMs > 0)
            state.secondMs -= ms;
        // The mark of the crowbar's last blow on a wall, a moment after it.
        // (On what is there now, a hand's breadth across where it struck: a
        // door's, kept from the door and going with it; nothing, if what was
        // struck has gone.)
        if (state.dentMs > 0 && (state.dentMs -= ms) <= 0 && w.actors != nullptr && w.world != nullptr)
        {
            const fx *at = state.dentAt, *n = state.dentNormal;
            const fx from[3] = {at[0] + (n[0] << 2), at[1] + (n[1] << 2), at[2] + (n[2] << 2)};
            const fx to[3] = {at[0] - (n[0] << 2), at[1] - (n[1] << 2), at[2] - (n[2] << 2)};
            fx on[3], normal[3];
            int mover = -1;
            // (The game's: one of its holes, as a round's -- the crowbar's
            // Smack, DecalGunshot.)
            if (traceShotWall(*w.world, from, to, on, normal, &mover, true, true))
            {
                const std::uint8_t hole = markPick(*w.actors, on, kDecalShot, kDecalShots, 8);
                markOn(*w.actors, *w.world, mover, hole, on, normal, decalHalf(hole), kMarkShot);
            }
        }
        // A weapon being put away: when it is, the other is taken out.
        // (Nothing is now: what a save from before kept.)
        if (state.holsterMs > 0)
        {
            state.holsterMs -= ms;
            if (state.holsterMs > 0)
                return did;
            if (state.taking != kWeaponNone && hasWeapon(player, state.taking))
                inv.current = state.taking;
            state.taking = kWeaponNone;
            state.cooldownMs = 500;
            state.reloadMs = 0;
            return did | kWeaponDrawn;
        }
        // A swing of the crowbar that met nothing is made again a tenth of
        // a second on, without a sound: it may land then.
        if (state.retryMs > 0 && (state.retryMs -= ms) <= 0 && inv.current == kWeaponCrowbar)
        {
            const int met = detail::crowbarBlow(w, player, state, eye, forward, state.blow);
            if (met != kMetNothing)
            {
                detail::crowbarLanded(state, met);
                aiWeaponVolume(w, met == kMetFlesh || met == kMetKilled ? kCrowbarBodyHitVolume : kCrowbarWallHitVolume);
                did |= kWeaponHit;
            }
        }
        // Something not held is not in hand (a save from before it was).
        if (inv.current != kWeaponNone && !hasWeapon(player, inv.current))
            inv.current = weaponAfter(player);

        std::int16_t *clip = gunClip(player);
        std::int16_t *spare = gunSpare(player);
        Arsenal *ars = player.arsenal;
        const GunKind &gun = gunKind(inv.current);
        const int holds = gun.holds;
        const bool picked = pick > kWeaponNone && pick < kWeaponCount && pick != inv.current && hasWeapon(player, pick);
        reload = reload || (pick > kWeaponNone && pick == inv.current);

        if (state.reloadMs > 0)
        {
            state.reloadMs -= ms;
            if (state.reloadMs > 0 && !next && !picked)
                return did;
            if (state.reloadMs <= 0 && clip != nullptr)
            {
                const int take = holds - *clip < *spare ? holds - *clip : *spare;
                *clip = static_cast<std::int16_t>(*clip + take);
                *spare = static_cast<std::int16_t>(*spare - take);
            }
            state.reloadMs = 0;
        }
        // (A grenade with its pin out is not put down.)
        if ((next || picked) && state.pinMs < 0)
        {
            const std::uint8_t other = picked ? static_cast<std::uint8_t>(pick) : weaponAfter(player);
            if (other != inv.current)
            {
                state.retryMs = 0;
                // (The one put away goes at once, the crowbar too: the game
                // takes the other out as it puts it away, and waits only for
                // that, half a second.)
                inv.current = other;
                state.cooldownMs = 500;
                state.reloadMs = 0;
                return did | kWeaponDrawn;
            }
        }
        // ---- the guns and the grenade, as the game has them ----
        if (state.minded != inv.current)
        {
            // Another weapon in hand, however it got there. (An egon that
            // was firing is quiet now.)
            if (state.minded == kWeaponEgon && state.loading == 2)
                egonQuiet(w, kEgonMine);
#if HLDS_WITH(HUNGER)
            // (They Hunger's chaingun, spinning: heard spun down.)
            if (activeGame == kGameHunger && state.minded == kWeaponHornetgun && state.loading == 5)
                hunger::chaingunPutAway(w);
#endif
#if HLDS_WITH(OPFOR)
            // (A displacer put away wound up spends what it was wound up
            // for all the same: 20, or 60 to go away.)
            if (activeGame != kGameDecay && state.minded == kWeaponDisplacer && state.loading >= 2 && ars != nullptr)
                ars->uranium = static_cast<std::int16_t>(ars->uranium - (state.loading == 3 ? 60 : 20));
#endif
            state.minded = inv.current;
            state.pumpMs = 0;
            state.loading = 0;
            state.loadMs = 0;
            state.pinMs = -1;
            state.redraw = false;
            state.idleMs = 1000;
            state.clicked = false;
            if (ars != nullptr)
                ars->zoomed = 0; // (the crossbow's sight is down when it is put away)
        }
        auto chance = [&]() -> std::uint32_t
        {
            state.seed = state.seed * 1664525u + 1013904223u;
            return state.seed >> 8;
        };
#if HLDS_WITH(DECAY)
        // Decay's own, in its game.
        if (activeGame == kGameDecay && inv.current >= kWeaponFirstOpFor)
            return did | decay::weaponTick(w, player, state, eye, forward, right, up, attack, second, ms);
#endif
#if HLDS_WITH(HUNGER)
        // They Hunger's own, in its game.
        if (activeGame == kGameHunger && hunger::weaponOwns(inv.current))
            return did | hunger::weaponTick(w, player, state, eye, forward, right, up, attack, second, reload, ms);
#endif
#if HLDS_WITH(OPFOR)
        // Opposing Force's weapons: their family's (none in hand without it).
        if (inv.current >= kWeaponFirstOpFor)
            return familyHooks.weaponTick != nullptr
                       ? did | familyHooks.weaponTick(w, player, state, eye, forward, right, up, attack, second, reload, ms)
                       : did;
#endif
#if HLDS_WITH(HUNGER)
        // They Hunger's pistol: its other trigger is its silencer's (nothing
        // more is done with it while that goes on or comes off); without it,
        // its trigger fires the quick shot, the other's here.
        if (activeGame == kGameHunger && inv.current == kWeaponGlock)
        {
            if (hunger::silencer(player, state, attack, second, ms))
                return did;
            const bool quick = !hunger::silenced(player);
            second = attack && quick;
            attack = attack && !quick;
        }
#endif
        auto say = [&](CommonSound sound, int pitch = 100, int volume = 127)
        {
            if (w.heard != nullptr)
                w.heard->add(sound, nullptr, volume, kRadiusLarge, pitch);
        };
        // (Once for each pull of the trigger, as the game's is.)
        auto click = [&]()
        {
            if (!state.clicked)
                say(CommonSound::Click, 100, 100);
            state.clicked = true;
        };
        if (!attack && !second)
            state.clicked = false;
        const bool under = player.waterLevel == 3;
        const bool isGun = clip != nullptr;

        // The shotgun is pumped a moment after it fires: that is when the
        // spent case comes out.
        if (state.pumpMs > 0 && (state.pumpMs -= ms) <= 0)
        {
            state.pumpMs = 0;
            say(CommonSound::ShotgunPump, 95 + static_cast<int>(chance() % 32));
            state.shells = state.pumpShells;
            did |= kWeaponShell;
        }

        // A reload begun: the shotgun's a shell at a time, the others' all
        // at once when the hand has done.
        auto startReload = [&]() -> bool
        {
            if (!isGun || *clip >= holds || *spare <= 0 || state.cooldownMs > 0)
                return false;
            if (inv.current == kWeaponShotgun)
            {
                state.anim = "start_reload";
                state.loading = 1;
                state.loadMs = 600;
                state.cooldownMs = 1000;
            }
            else
            {
                // (The sounds of it are the hand's own: its clip has them
                // where the magazine comes out and goes in. The crossbow's
                // is heard as it begins, and its sight comes down.)
                state.anim = inv.current == kWeaponGlock && *clip > 0 ? "reload_noshot" : "reload";
                state.reloadMs = gun.reloadMs;
                if (inv.current == kWeaponCrossbow)
                {
                    if (ars != nullptr)
                        ars->zoomed = 0;
                    say(CommonSound::XbowReload, 93 + static_cast<int>(chance() % 16));
                }
            }
            state.idleMs = 3000;
            did |= kWeaponReload;
            return true;
        };

        // (The shotgun's loading, a shell at a time. `loading` is the RPG's,
        // the gauss's and the egon's own too, which are no guns here.)
        if (state.loading != 0 && inv.current == kWeaponShotgun && clip != nullptr)
        {
            // Firing breaks it off, with what is in it.
            if ((attack || second) && *clip > 0 && state.cooldownMs <= 0)
            {
                state.loading = 0;
            }
            else
            {
                state.loadMs -= ms;
                while (state.loading != 0 && state.loadMs <= 0)
                {
                    if (state.loading == 2)
                    {
                        *clip = static_cast<std::int16_t>(*clip + 1);
                        *spare = static_cast<std::int16_t>(*spare - 1);
                        state.loading = 1;
                    }
                    if (*clip < holds && *spare > 0)
                    {
                        state.anim = "reload";
                        say(chance() & 1 ? CommonSound::ShotgunReload : CommonSound::ShotgunReload3,
                            85 + static_cast<int>(chance() % 32));
                        state.loading = 2;
                        state.loadMs += 500;
                    }
                    else
                    {
                        // Full, or nothing more to put in: pumped, and done.
                        state.anim = "pump";
                        say(CommonSound::ShotgunPump, 95 + static_cast<int>(chance() % 32));
                        state.loading = 0;
                        state.loadMs = 0;
                        state.idleMs = 1500;
                    }
                }
                return did;
            }
        }

        if (inv.current == kWeaponGrenade)
        {
            if (state.pinMs < 0)
            {
                if (state.redraw && state.cooldownMs <= 0)
                {
                    // The next one out of the pocket.
                    state.redraw = false;
                    state.anim = "draw";
                    state.idleMs = 10000 + static_cast<int>(chance() % 5000);
                }
                if (attack && state.cooldownMs <= 0 && inv.grenades > 0 && w.actors != nullptr)
                {
                    state.pinMs = 0;
                    state.anim = "pinpull";
                    return did;
                }
            }
            else
            {
                state.pinMs += ms;
                const bool gone = state.pinMs >= kGrenadeFuse;
                if (gone || (!attack && state.pinMs >= kGrenadePull))
                {
                    // How it is thrown, by how high it is aimed: the
                    // game's own sum. (Looking down is a positive angle
                    // there; ten degrees are added upward, and the range
                    // above and below squeezed to fit.)
                    const fx flat[3] = {forward[0], forward[1], 0};
                    const fx along = fxLength(flat);
                    const int upTurns = static_cast<std::int16_t>(fxAtan2Turns(forward[2], along));
                    const int down = -upTurns * 360 * 16 / 65536; // sixteenths of a degree
                    const int aimed = -10 * 16 + (down < 0 ? down * 80 / 90 : down * 100 / 90);
                    int speed = (90 * 16 - aimed) * 13 / 32; // ... times six and a half
                    speed = speed > 1000 ? 1000 : speed;
                    fx sine = 0, cosine = 0;
                    fxSinCos(static_cast<std::uint16_t>(-aimed * 65536 / (360 * 16)), sine, cosine);
                    fx dir[3] = {0, 0, sine};
                    if (along > 0)
                    {
                        dir[0] = static_cast<fx>((static_cast<std::int64_t>(forward[0]) * cosine) / along);
                        dir[1] = static_cast<fx>((static_cast<std::int64_t>(forward[1]) * cosine) / along);
                    }
                    fx from[3], velocity[3];
                    for (int i = 0; i < 3; ++i)
                    {
                        from[i] = eye[i] + dir[i] * 16;
                        velocity[i] = gone ? 0 : dir[i] * speed + player.velocity[i];
                    }
                    const int left = kGrenadeFuse - state.pinMs;
                    state.pinMs = -1;
#if HLDS_WITH(HUNGER)
                    Projectile *const thrown =
                        w.actors != nullptr
                            ? projectileAdd(*w.actors, kShotGrenade, gone ? eye : from, velocity, left < 1 ? 1 : left)
                            : nullptr;
                    if (thrown == nullptr)
                        return did;
                    // (They Hunger's is its TNT.)
                    if (activeGame == kGameHunger)
                        thrown->sprite = kSpriteTnt;
#else
                    if (w.actors == nullptr || !projectileAdd(*w.actors, kShotGrenade, gone ? eye : from, velocity, left < 1 ? 1 : left))
                        return did;
#endif
                    inv.grenades = static_cast<std::int16_t>(inv.grenades - 1);
                    state.anim = speed < 500 ? "throw1" : (speed < 1000 ? "throw2" : "throw3");
                    state.cooldownMs = 500;
                    state.redraw = inv.grenades > 0;
                    did |= kWeaponFired;
                    if (inv.grenades == 0)
                    {
                        // The last one: nothing left to hold.
                        takeWeapon(player, kWeaponGrenade);
                        inv.current = weaponBest(player, kWeaponGrenade);
                        did |= kWeaponDrawn;
                    }
                    return did;
                }
                return did;
            }
            // Nothing doing: now and then it is turned over in the hand.
            if ((state.idleMs -= ms) <= 0 && state.cooldownMs <= 0 && !state.redraw)
            {
                const bool fidget = chance() % 4 == 3;
                state.anim = fidget ? "fidget" : "idle";
                state.idleMs = fidget ? 2500 : 10000 + static_cast<int>(chance() % 5000);
            }
            return did;
        }

        if (inv.current == kWeaponCrowbar)
        {
            if (!attack || state.cooldownMs > 0)
                return did;
            // A swing, in the game's order: the swish and one of the three
            // swings at the air, always; then the blow -- a whole one after
            // a second's rest, half of one on the heels of the last -- and
            // if it lands, one of the two swings that land takes the
            // other's place.
            static const char *const kMisses[] = {"attack1miss", "attack2", "attack3"};
            state.anim = kMisses[state.swingMiss++ % 3];
            state.blow = static_cast<std::uint8_t>(state.readyMs >= 1000 ? kCrowbarBlow : kCrowbarBlow / 2);
            state.readyMs = 0;
#if HLDS_WITH(HUNGER)
            // (They Hunger's swishes only at the air, at its own pitch.)
            const bool swish = activeGame != kGameHunger;
#else
            constexpr bool swish = true;
#endif
            if (swish && w.heard != nullptr)
                w.heard->add(CommonSound::CrowbarMiss, nullptr);
            did |= kWeaponFired;
            const int met = detail::crowbarBlow(w, player, state, eye, forward, state.blow);
            if (met == kMetNothing)
            {
#if HLDS_WITH(HUNGER)
                if (!swish && w.heard != nullptr)
                    w.heard->add(CommonSound::CrowbarMiss, nullptr, 127, 0, 94 + static_cast<int>(chance() % 16));
#endif
                state.cooldownMs = 500;
                state.retryMs = 100;
                return did;
            }
            detail::crowbarLanded(state, met);
            aiWeaponVolume(w, met == kMetFlesh || met == kMetKilled ? kCrowbarBodyHitVolume : kCrowbarWallHitVolume);
            return did | kWeaponHit;
        }

        // ---- the weapons that came after the first six (Arsenal) ----
        // Their projectiles keep their state in `sprite`, which starts at none.
        auto launch = [&](std::uint8_t kind, const fx *at, const fx *velocity, int lifeMs)
        {
            Projectile *shot = projectileAdd(*w.actors, kind, at, velocity, lifeMs);
            if (shot != nullptr)
                shot->sprite = 0;
            return shot != nullptr;
        };
        // The last of something thrown or put down: nothing left to hold.
        auto spent = [&](std::uint8_t which)
        {
            takeWeapon(player, which);
            inv.current = weaponBest(player, which);
            did |= kWeaponDrawn;
        };
        // (The hand now and then does something of its own: `a` or `b`.)
        auto idle = [&](const char *a, const char *b, int aMs, int bMs)
        {
            if (attack || second || state.cooldownMs > 0 || (state.idleMs -= ms) > 0)
                return;
            const bool other = chance() % 4 == 3;
            state.anim = other ? b : a;
            state.idleMs = other ? bMs : aMs;
        };
        if (inv.current == kWeaponSatchel && ars != nullptr)
        {
            // The game's satchel: thrown, then set off -- all of them at once
            // -- by the radio the hand holds while there are any out.
            int out = 0;
            for (int n = 0; w.actors != nullptr && n < kMaxProjectiles; ++n)
                out += w.actors->shots[n].active && w.actors->shots[n].kind == kShotSatchel;
            if (state.cooldownMs <= 0 && attack && out > 0)
            {
                for (Projectile &shot : w.actors->shots)
                {
                    if (shot.active && shot.kind == kShotSatchel)
                        shot.sprite = 1;
                }
                state.anim = "fire";
                state.cooldownMs = 500;
                state.idleMs = 3000;
                return did | kWeaponFired;
            }
            if (state.cooldownMs <= 0 && ((attack && out == 0) || second) && ars->satchels > 0 && w.actors != nullptr)
            {
                // (From where the player stands -- their middle -- as the
                // game's Throw does.)
                fx velocity[3];
                for (int i = 0; i < 3; ++i)
                    velocity[i] = forward[i] * 274 + player.velocity[i];
                if (!launch(kShotSatchel, player.origin, velocity, 0x3FFFFFFF))
                    return did;
                ars->satchels = static_cast<std::int16_t>(ars->satchels - 1);
                state.cooldownMs = 1000;
                state.idleMs = 3000;
                // (The radio comes out: Game, by what is out.)
                return did | kWeaponFired | kWeaponDrawn;
            }
            if (out == 0 && ars->satchels <= 0 && state.cooldownMs <= 0)
                spent(kWeaponSatchel);
            idle("idle1", "fidget1", 4000, 3000);
            return did;
        }
        if (inv.current == kWeaponTripmine && ars != nullptr)
        {
            // The game's tripmine: put on the wall in front, within 128 units.
            if (attack && state.cooldownMs <= 0 && ars->tripmines > 0 && w.actors != nullptr && w.world != nullptr)
            {
                state.cooldownMs = 300;
                const fx to[3] = {eye[0] + forward[0] * 128, eye[1] + forward[1] * 128, eye[2] + forward[2] * 128};
                // (A line, not the player's size: on the face itself.)
                fx at[3], dir[3];
                if (!traceShotWall(*w.world, eye, to, at, dir))
                    return did;
                // (8 out from it, and the 32nd the engine stops short of it.)
                for (int i = 0; i < 3; ++i)
                    at[i] += dir[i] * 8 + (dir[i] >> 5);
                if (!launch(kShotMine, at, dir, 2500))
                    return did;
                ars->tripmines = static_cast<std::int16_t>(ars->tripmines - 1);
                if (w.heard != nullptr)
                {
                    w.heard->add(CommonSound::MineDeploy, at, 127, kRadiusLarge);
                    // (... and its charging, quietly: a fifth of full.)
                    w.heard->add(CommonSound::MineCharge, at, 25, kRadiusLarge);
                }
                state.anim = "draw";
                state.idleMs = 3000;
                did |= kWeaponFired;
                if (ars->tripmines <= 0)
                    spent(kWeaponTripmine);
                return did;
            }
            idle("idle1", "fidget", 3000, 2000);
            return did;
        }
        if (inv.current == kWeaponSnark && ars != nullptr)
        {
            // The game's snark: let go a little way in front, at a fifth of a
            // throw, and off it goes after whatever it finds.
            if (attack && state.cooldownMs <= 0 && ars->snarks > 0 && w.actors != nullptr && w.world != nullptr)
            {
                state.cooldownMs = 300;
                // Where the game lets it go: along a line from 24 ahead of
                // where the player stands (their middle; crouched, higher) to
                // 60 ahead as they look, as far as that line goes. Ahead is
                // level, turned to the look the more they look down; and
                // that way it goes, at 200, and as the player went.
                const fx level[3] = {-right[1], right[0], 0};
                const fx flat[3] = {forward[0], forward[1], 0};
                const fx down = -forward[2];
                // (The level part: all of it looking level or up, else how
                // far down they look, of a right angle -- the game's sum.)
                const fx k = down <= 0 ? kFxOne : static_cast<fx>(fxAtan2Turns(down, fxLength(flat)) >> 2);
                fx ahead[3], from[3], to[3], velocity[3];
                for (int i = 0; i < 3; ++i)
                    ahead[i] = fxMul(level[i], k) + fxMul(forward[i], kFxOne - k);
                fx origin[3] = {player.origin[0], player.origin[1], player.origin[2]};
                if (player.ducked)
                    origin[2] += fxMul(fxFromInt(18), k + kFxOne);
                for (int i = 0; i < 3; ++i)
                {
                    from[i] = origin[i] + ahead[i] * 24;
                    to[i] = origin[i] + forward[i] * 60;
                    velocity[i] = ahead[i] * 200 + player.velocity[i];
                }
                const Trace line = tracePoint(*w.world, from, to);
                if (line.startSolid || line.fraction == 0)
                    return did; // (no room in front)
                // (It moves as a crouched person's box: its middle that high
                // over where it is let go, if there is room for it there.)
                const fx at[3] = {line.endPos[0], line.endPos[1], line.endPos[2] + kCrouchedFeet};
                if (traceAll(*w.world, true, at, at).startSolid)
                    return did;
                if (!launch(kShotSnark, at, velocity, 15000))
                    return did;
                ars->snarks = static_cast<std::int16_t>(ars->snarks - 1);
                say(CommonSound::SnarkHunt1, 105);
                state.anim = "throw";
                state.idleMs = 3000;
                did |= kWeaponFired;
                if (ars->snarks <= 0)
                    spent(kWeaponSnark);
                return did;
            }
            idle("idle1", "fidgetnip", 3000, 2500);
            return did;
        }
        // Where a beam starts: ahead of the eye, to the right and a little
        // down, where the gun's end is.
        fx muzzle[3];
        for (int i = 0; i < 3; ++i)
            muzzle[i] = eye[i] + forward[i] * 16 + right[i] * 5 - up[i] * 5;
        if (inv.current == kWeaponRpg && ars != nullptr)
        {
            // The game's RPG: one rocket in it, two seconds to put in the
            // next; the other trigger switches its laser, whose dot the
            // rocket steers for.
            const bool loaded = (ars->have & kArsenalRpgLoaded) != 0;
            if (second && state.secondMs <= 0)
            {
                ars->have = static_cast<std::uint16_t>(ars->have ^ kArsenalLaserOff);
                state.secondMs = 500;
                say(CommonSound::Click, 100, 80);
            }
            // Its laser's dot, while it is on: what the rockets in flight
            // steer for, at their thinks (projectilesTick).
            if ((ars->have & kArsenalLaserOff) == 0 && w.world != nullptr)
            {
                w.laser.value.on = true;
                laserDot(*w.world, eye, forward, w.laser.value.at);
            }
            // A rocket put in, when the hand has done.
            if (state.loading == 1)
            {
                if ((state.loadMs -= ms) > 0)
                    return did;
                state.loading = 0;
                ars->have = static_cast<std::uint16_t>(ars->have | kArsenalRpgLoaded);
                ars->rockets = static_cast<std::int16_t>(ars->rockets - 1);
                return did;
            }
            if (!loaded && ars->rockets > 0 && state.cooldownMs <= 0)
            {
                state.loading = 1;
                state.loadMs = 2000;
                state.anim = "reload";
                state.idleMs = 3000;
                return did | kWeaponReload;
            }
            if (attack && state.cooldownMs <= 0)
            {
                if (!loaded)
                {
                    click();
                    state.cooldownMs = 200;
                    return did;
                }
                if (w.actors == nullptr)
                    return did;
                // From the gun's end, 30 degrees above the aim at 250 (the
                // rocket's Spawn), and as fast as the player went that way.
                const std::int64_t along = (static_cast<std::int64_t>(player.velocity[0]) * forward[0] +
                                            static_cast<std::int64_t>(player.velocity[1]) * forward[1] +
                                            static_cast<std::int64_t>(player.velocity[2]) * forward[2]) >> kFxShift;
                fx from[3], velocity[3];
                for (int i = 0; i < 3; ++i)
                {
                    from[i] = eye[i] + forward[i] * 16 + right[i] * 8 - up[i] * 8;
                    const fx raised = static_cast<fx>((static_cast<std::int64_t>(forward[i]) * 3547 + static_cast<std::int64_t>(up[i]) * 2048) >> 12); // (cos and sin of 30)
                    velocity[i] = raised * 250 + static_cast<fx>((static_cast<std::int64_t>(forward[i]) * along) >> kFxShift);
                }
                if (!launch(kShotRocket, from, velocity, 30000))
                    return did;
                ars->have = static_cast<std::uint16_t>(ars->have & ~kArsenalRpgLoaded);
                say(CommonSound::RocketFire, 100, 114);
                state.anim = "fire";
                state.cooldownMs = 1500;
                state.idleMs = 5000;
                if (w.actors != nullptr)
                {
                    for (int i = 0; i < 3; ++i)
                        w.actors->noise[i] = eye[i];
                    w.actors->noiseMs = 400;
                }
                return did | kWeaponFired;
            }
            // (Empty, it is held as the game's empty one: idle2, fidget2.)
            idle(loaded ? "idle" : "idle2", loaded ? "fidget" : "fidget2", 4000, 3000);
            return did;
        }
        if (inv.current == kWeaponGauss && ars != nullptr)
        {
            // The game's gauss: a shot at the trigger; or, held on the other,
            // a charge -- up to four seconds of it, a uranium every third of
            // one -- let go as a beam through thin walls that throws the one
            // who fires it back. Held past ten seconds it goes off in the hand.
            auto beam = [&](const fx *from, const fx *to, std::uint16_t colour, int width)
            {
                if (w.actors == nullptr)
                    return;
                Effect &e = effectAdd(*w.actors, kEffectBeam, from, to, width, 200);
                e.colour = colour;
            };
            const bool charging = state.loading == 1;
            if (charging)
            {
                const int before = state.loadMs;
                state.loadMs += ms;
                // (A uranium a third of a second, until it is full.)
                if (before < 4000 && state.loadMs / 300 > before / 300 && ars->uranium > 0)
                    ars->uranium = static_cast<std::int16_t>(ars->uranium - 1);
                if (state.loadMs >= 10000)
                {
                    // Too long: it goes off in the hand.
                    state.loading = 0;
                    state.loadMs = 0;
                    playerHurt(player, 50, nullptr, kDmgBlast);
                    if (w.actors != nullptr)
                        w.actors->got |= kGotHurt;
                    say(static_cast<CommonSound>(static_cast<int>(CommonSound::Electro4) + static_cast<int>(chance() % 3)));
                    state.anim = "idle";
                    state.cooldownMs = 1000;
                    return did;
                }
                if (second && ars->uranium > 0)
                {
                    state.anim = state.loadMs < 500 ? nullptr : "spin";
                    // (Charging is heard: GAUSS_PRIMARY_CHARGE_VOLUME.)
                    aiWeaponVolume(w, kGaussChargeVolume);
                    return did;
                }
                // Let go (or nothing left to charge with): the beam.
                state.loading = 0;
                const int charge = state.loadMs > 4000 ? 4000 : state.loadMs;
                state.loadMs = 0;
                const int damage = 200 * charge / 4000 > 20 ? 200 * charge / 4000 : 20;
                fx reached[3];
                int met = kMetNothing;
                fireLine(w, player, eye, forward, 8192, damage, false, true, &met, -1, reached, kDmgEnergyBeam);
                beam(muzzle, reached, static_cast<std::uint16_t>(31 | 31 << 5 | 28 << 10), 6);
                // Through a wall no thicker than what is left of it: a blast
                // on the far side, the less for the thickness. (The game
                // leaves a glow where it goes in, the size of its hotglow,
                // and a tenth of that where it comes out, as bright as the
                // damage of 255, for six seconds.)
                if (met == kMetWall && w.world != nullptr)
                {
                    if (w.actors != nullptr)
                        glowAdd(*w.actors, reached, kGaussGlowHalf, damage * 31 / 255, kGaussGlowColour, 6000);
                    for (int depth = 8; depth < damage; depth += 8)
                    {
                        const fx at[3] = {reached[0] + forward[0] * depth, reached[1] + forward[1] * depth,
                                          reached[2] + forward[2] * depth};
                        if (pointContents(*w.world, at) == kContentsSolid)
                            continue;
                        if (w.actors != nullptr)
                        {
                            glowAdd(*w.actors, at, kGaussGlowHalf / 10, damage * 31 / 255, kGaussGlowColour, 6000);
                            radiusDamage(w, player, at, damage - depth, (damage - depth) * 5 / 2, -1);
                            // (Heard where the gun is, as the game has it.)
                            aiSound(w, kSoundCombat, eye, kNormalExplosionVolume, 3000);
                        }
                        break;
                    }
                }
                // ... and the gun's kick, which the player feels: up or
                // down only in a match (the game's deathmatch pops them up;
                // alone, it does not).
                for (int i = 0; i < (w.sharing ? 3 : 2); ++i)
                    player.velocity[i] -= forward[i] * damage * 5;
                // (As loud as it was charged: 0.5 + damage / 400 of full.)
                say(CommonSound::GaussFire, 85 + static_cast<int>(chance() % 30), 64 + damage * 127 / 400);
                state.anim = "fire";
                state.cooldownMs = 1000;
                state.idleMs = 5000;
                return did | kWeaponFired | kWeaponSecondary;
            }
            if (second && state.cooldownMs <= 0 && ars->uranium > 0)
            {
                state.loading = 1;
                state.loadMs = 0;
                ars->uranium = static_cast<std::int16_t>(ars->uranium - 1);
                say(CommonSound::GaussCharge, 110);
                state.anim = "spinup";
                return did;
            }
            if (attack && state.cooldownMs <= 0)
            {
                if (ars->uranium < 2)
                {
                    click();
                    state.cooldownMs = 500;
                    return did;
                }
                ars->uranium = static_cast<std::int16_t>(ars->uranium - 2);
                // A shot: off a wall met at a slant (the game's: within sixty
                // degrees of along it), what is left of it goes on.
                fx from[3] = {eye[0], eye[1], eye[2]}, dir[3] = {forward[0], forward[1], forward[2]};
                const fx *start = muzzle;
                int damage = 20;
                for (int bounce = 0; bounce < 3 && damage > 0; ++bounce)
                {
                    fx reached[3];
                    int met = kMetNothing;
                    fireLine(w, player, from, dir, 8192, damage, false, true, &met, -1, reached, kDmgEnergyBeam);
                    beam(start, reached, static_cast<std::uint16_t>(31 | 26 << 5 | 6 << 10), 3);
                    fx at[3], normal[3];
                    const fx past[3] = {reached[0] + dir[0] * 2, reached[1] + dir[1] * 2, reached[2] + dir[2] * 2};
                    if (met != kMetWall || w.world == nullptr || !traceShotWall(*w.world, from, past, at, normal))
                        break;
                    const fx along = static_cast<fx>((static_cast<std::int64_t>(dir[0]) * normal[0] +
                                                      static_cast<std::int64_t>(dir[1]) * normal[1] +
                                                      static_cast<std::int64_t>(dir[2]) * normal[2]) >> kFxShift);
                    // (The game's glow where it meets the wall, a fifth of
                    // its hotglow: met square on, a little glowing bit of
                    // 200 for 0.3 s; off at a slant, as bright as the damage
                    // times how square it met it, of 255, for a twentieth of
                    // a second of each.)
                    if (w.actors != nullptr)
                    {
                        const int square = static_cast<int>(-along * damage / kFxOne);
                        if (along < -kFxOne / 2)
                            glowAdd(*w.actors, at, kGaussGlowHalf / 5, 200 * 31 / 255, kGaussGlowColour, 300);
                        else
                            glowAdd(*w.actors, at, kGaussGlowHalf / 5, square * 31 / 255, kGaussGlowColour, square * 50);
                    }
                    if (along < -kFxOne / 2)
                        break; // (met square on: it stops there)
                    for (int i = 0; i < 3; ++i)
                    {
                        dir[i] = dir[i] - static_cast<fx>((static_cast<std::int64_t>(normal[i]) * along * 2) >> kFxShift);
                        from[i] = at[i] + normal[i] / 2;
                    }
                    damage = damage * (kFxOne + along) / kFxOne;
                    start = from;
                }
                say(CommonSound::GaussFire, 85 + static_cast<int>(chance() % 30), 70); // (0.5 + 20 / 400)
                state.anim = "fire2";
                state.cooldownMs = 200;
                state.idleMs = 5000;
                if (w.actors != nullptr)
                {
                    for (int i = 0; i < 3; ++i)
                        w.actors->noise[i] = eye[i];
                    w.actors->noiseMs = 400;
                }
                return did | kWeaponFired;
            }
            idle("idle", "fidget", 4000, 3000);
            return did;
        }
        if (inv.current == kWeaponEgon && ars != nullptr)
        {
            // The game's egon: a beam for as long as the trigger is held and
            // there is uranium -- its wide beam's damage to what it meets
            // and a uranium every tenth of a second. It winds up as it
            // starts, hums from two seconds on, and winds down let go.
            const bool running = state.loading == 2;
            if (attack && ars->uranium > 0 && state.cooldownMs <= 0)
            {
                if (!running)
                {
                    state.loading = 2;
                    state.loadMs = 0;
                    state.secondMs = 2000; // (until the hum)
                    // (As a loop, which it is not: so that a let-go stops it.)
                    if (w.heard != nullptr)
                        w.heard->add(static_cast<std::uint16_t>(CommonSound::EgonWindup), nullptr, 127, kRadiusLarge,
                                     kSoundLoopOn, 100, soundTagEgon(kEgonMine, false));
                    static const char *const kFire[] = {"fire1", "fire2", "fire3", "fire4"};
                    state.anim = kFire[chance() % 4];
                }
                // (Said again each second: a loop already going round is
                // not started twice, and one lost to a full queue is.)
                if (state.secondMs <= 0)
                {
                    if (w.heard != nullptr)
                        w.heard->add(static_cast<std::uint16_t>(CommonSound::EgonRun), nullptr, 124, kRadiusLarge,
                                     kSoundLoopOn, 125, soundTagEgon(kEgonMine, true));
                    state.secondMs = 1000;
                }
                fx reached[3];
                if ((state.loadMs -= ms) <= 0)
                {
                    state.loadMs += 100;
                    if (state.loadMs <= 0)
                        state.loadMs = 100;
                    ars->uranium = static_cast<std::int16_t>(ars->uranium - 1);
                    fireLine(w, player, eye, forward, 2048, skillOf(w).plrEgonWide, false, false, nullptr, -1, reached,
                             kDmgEnergyBeam);
                    if (w.actors != nullptr)
                    {
                        for (int i = 0; i < 3; ++i)
                            w.actors->noise[i] = eye[i];
                        w.actors->noiseMs = 200;
                    }
                    did |= kWeaponFired;
                }
                else
                {
                    // (Between its blows, only where it lands: it follows
                    // the aim every frame.)
                    beamReach(w, eye, forward, 2048, -1, reached);
                }
                if (w.actors != nullptr)
                    egonBeam(*w.actors, kEgonMine, muzzle, reached, ms);
                return did | kWeaponBeam;
            }
            if (running)
            {
                // Let go, or empty: off.
                state.loading = 0;
                state.loadMs = 0;
                egonQuiet(w, kEgonMine);
                say(CommonSound::EgonOff, 100);
                state.anim = "idle1";
                state.cooldownMs = 500;
                state.idleMs = 3000;
                return did;
            }
            if (attack && ars->uranium <= 0 && state.cooldownMs <= 0)
            {
                click();
                state.cooldownMs = 500;
            }
            idle("idle1", "fidget1", 4000, 3000);
            return did;
        }
        if (inv.current == kWeaponHornetgun && ars != nullptr)
        {
            // The game's hornetgun: it grows its own hornets, one each half
            // second up to eight; a homing one four times a second, or the
            // fast straight kind ten times a second.
            if (ars->hornets < 8)
            {
                if ((state.loadMs -= ms) <= 0)
                {
                    ars->hornets = static_cast<std::int16_t>(ars->hornets + 1);
                    state.loadMs += 500; // (what the tick ran over by counts towards the next)
                }
            }
            else
            {
                state.loadMs = 500;
            }
            if ((attack || second) && state.cooldownMs <= 0 && ars->hornets > 0 && w.actors != nullptr)
            {
                const bool fast = !attack;
                // (A fast one 8 off, round the gun's end in turn: up, up and
                // right, right, ... up and left.)
                static constexpr std::int8_t kRound[8][2] = {{1, 0}, {1, 1}, {0, 1}, {-1, 1}, {-1, 0}, {-1, -1}, {0, -1}, {1, -1}};
                int offUp = 0, offRight = 0;
                if (fast)
                {
                    const int phase = state.hornetPhase.value & 7;
                    offUp = kRound[phase][0] * 8;
                    offRight = kRound[phase][1] * 8;
                    state.hornetPhase.value = static_cast<std::uint8_t>((phase + 1) & 7);
                }
                fx from[3], velocity[3];
                for (int i = 0; i < 3; ++i)
                {
                    from[i] = eye[i] + forward[i] * 16 + right[i] * (8 + offRight) + up[i] * (offUp - 12);
                    velocity[i] = forward[i] * (fast ? 1200 : 300);
                }
                Projectile *shot = projectileAdd(*w.actors, kShotHornet, from, velocity, 4000);
                if (shot == nullptr)
                    return did;
                shot->sprite = fast ? 1 : 0;
                ars->hornets = static_cast<std::int16_t>(ars->hornets - 1);
                state.loadMs = 500;
                say(static_cast<CommonSound>(static_cast<int>(CommonSound::HornetFire1) + static_cast<int>(chance() % 3)),
                    100, 127);
                state.anim = "shoot";
                state.cooldownMs = fast ? 100 : 250;
                state.idleMs = 3000;
                return did | kWeaponFired | (fast ? kWeaponSecondary : 0u);
            }
            idle("idle1", "fidgetsway", 4000, 3000);
            return did;
        }
        if (!isGun)
            return did;

        // The crossbow's sight: up, and down, with the other trigger.
        if (inv.current == kWeaponCrossbow && second && ars != nullptr)
        {
            if (state.secondMs <= 0)
            {
                ars->zoomed = ars->zoomed ? 0 : 1;
                state.secondMs = 1000;
            }
            if (!attack)
                return did;
        }

        // A reload asked for outright. (The other button too, for the .357,
        // which has nothing else to do with it.)
        if ((reload || (second && inv.current == kWeaponPython)) && startReload())
            return did;

        // Rounds out of the gun: `rounds` of them, `pellets` in all, each
        // off line by the game's cone -- the sum of two draws either way,
        // so that most go near the middle.
        auto fire = [&](int rounds, int pellets, int cone, int wait, CommonSound sound, int pitch, const char *anim)
        {
            *clip = static_cast<std::int16_t>(*clip - rounds);
            // (The .357's shot is a little under full: 0.8 to 0.9.)
#if HLDS_WITH(HUNGER)
            // (... and They Hunger's pistol's with its silencer on a little
            // under half: 0.46 to 0.5.)
            const bool hushed = sound == CommonSound::AssassinShot1 || sound == CommonSound::AssassinShot2;
            say(sound, pitch,
                inv.current == kWeaponPython ? 102 + static_cast<int>(chance() % 13)
                : hushed                     ? 58 + static_cast<int>(chance() % 7)
                                             : 127);
#else
            say(sound, pitch, inv.current == kWeaponPython ? 102 + static_cast<int>(chance() % 13) : 127);
#endif
            if (inv.current == kWeaponCrossbow)
            {
                // A bolt, not a round: from 2 under the eye, at 2000 (half
                // that under water). No flash.
                state.cooldownMs = wait + (state.cooldownMs > -ms ? state.cooldownMs : -ms);
                state.anim = *clip > 0 ? anim : "fire3";
                state.idleMs = 10000 + static_cast<int>(chance() % 5000);
                if (w.actors != nullptr)
                {
                    fx from[3], velocity[3];
                    const int speed = under ? 1000 : 2000;
                    for (int i = 0; i < 3; ++i)
                    {
                        from[i] = eye[i] - up[i] * 2;
                        velocity[i] = forward[i] * speed;
                    }
                    launch(kShotBolt, from, velocity, 10000);
                    for (int i = 0; i < 3; ++i)
                        w.actors->noise[i] = eye[i];
                    w.actors->noiseMs = 200;
                }
                did |= kWeaponFired;
                return;
            }
            if (w.actors != nullptr)
            {
                // (Loud enough to turn a head.)
                for (int i = 0; i < 3; ++i)
                    w.actors->noise[i] = eye[i];
                w.actors->noiseMs = 400;
                // The flash at the gun's end: ahead of the eye, to the
                // right and a little down, where the gun is held.
                fx at[3];
                for (int i = 0; i < 3; ++i)
                    at[i] = eye[i] + forward[i] * 30 + right[i] * 6 - up[i] * 5;
                effectAdd(*w.actors, kEffectMuzzle, at, nullptr, 0, 50);
            }
            // Where it goes: as aimed -- or bent, on EASY and MEDIUM, to the
            // monster nearest that (the pistol's quick fire is not).
            fx aimed[3];
            autoaim(w, player, eye, forward, right, up,
                    autoaimCone(inv.current, inv.current == kWeaponGlock && second && !attack), aimed);
            bool hit = false;
            // (The game's MP5 fires a tracer every other round, and a tracer
            // leaves no hole -- its sparks and its sound, yes: EV_HLDM's
            // tracer count. The first of a full clip is one.)
            const bool hole = inv.current != kWeaponMp5 || clip == nullptr || (*clip & 1) != 0;
            for (int n = 0; n < pellets; ++n)
            {
                fx dir[3] = {aimed[0], aimed[1], aimed[2]};
                // (The game's draws for this round of this command: each
                // way -65536..65534, as much as the cone either side.)
                HL_DIAG_ONLY(std::int32_t drawX = 0, drawY = 0;)
                if (cone != 0)
                {
                    std::int32_t rx, ry;
                    sharedSpread(shotSeed, n + 1, rx, ry);
                    HL_DIAG_ONLY(drawX = rx, drawY = ry;)
                    const int x = (rx * cone) >> 16;
                    const int y = (ry * cone) >> 16;
                    for (int i = 0; i < 3; ++i)
                        dir[i] = aimed[i] + ((right[i] * x + up[i] * y) >> kFxShift);
                }
                HL_DIAG(shot, diag::Shot{eye, aimed, dir, gun.range, n + 1, drawX, drawY, cone});
                hit = fireLine(w, player, eye, dir, gun.range, gun.damage, true, true, nullptr, -1, nullptr, kDmgGeneric,
                               pellets > 1, hole) ||
                      hit;
            }
            // (What the wait ran over by comes off the next: a gun that
            // fires ten times a second does, whatever the length of a tick.)
            state.cooldownMs = wait + (state.cooldownMs > -ms ? state.cooldownMs : -ms);
            state.anim = anim;
            state.idleMs = 10000 + static_cast<int>(chance() % 5000);
            did |= kWeaponFired | (hit ? kWeaponHit : 0);
#if HLDS_WITH(DECAY)
            // (However many pellets: it is one shot, and one that hit.)
            if (player.coop.value.tally != nullptr)
                player.coop.value.tally->fired(hit);
#endif
        };

        const bool fires = attack || (second && (inv.current == kWeaponGlock || inv.current == kWeaponShotgun ||
                                                 inv.current == kWeaponMp5));
        if (fires && state.cooldownMs <= 0 && !(second && inv.current == kWeaponMp5 && !attack && state.secondMs > 0))
        {
            // Under water all but the pistol only click.
            if (under && !gun.wet)
            {
                click();
                state.cooldownMs = gun.emptyMs;
                return did;
            }
            // The other trigger first, as the game looks at it first.
            if (second && inv.current == kWeaponMp5)
            {
                // The launcher: a grenade that goes off at what it touches,
                // once a second.
                if (state.secondMs > 0)
                    return did;
                if (inv.ammoAr <= 0)
                {
                    click();
                    return did;
                }
                if (w.actors == nullptr)
                    return did;
                fx from[3], velocity[3];
                for (int i = 0; i < 3; ++i)
                {
                    from[i] = eye[i] + forward[i] * 16;
                    velocity[i] = forward[i] * 800;
                }
                if (!projectileAdd(*w.actors, kShotContact, from, velocity, 10000))
                    return did;
                // (The monsters hear it as danger a moment: m_iExtraSoundTypes.)
                aiPlayerExtraSound(w, kSoundDanger, 200);
                inv.ammoAr = static_cast<std::int16_t>(inv.ammoAr - 1);
                state.secondMs = 1000;
                state.cooldownMs = state.cooldownMs > 1000 ? state.cooldownMs : 1000;
#if HLDS_WITH(HUNGER)
                // (They Hunger's at 0.8, its own pitch.)
                if (activeGame == kGameHunger)
                    say(chance() & 1 ? CommonSound::Launcher : CommonSound::Launcher2, 100, 102);
                else
#endif
                say(chance() & 1 ? CommonSound::Launcher : CommonSound::Launcher2, 94 + static_cast<int>(chance() % 16));
                state.anim = "grenade";
                state.idleMs = 5000;
                return did | kWeaponSecondary;
            }
            if (second && inv.current == kWeaponShotgun)
            {
                // Both barrels: two shells, twelve pellets -- or, with one
                // shell or none, more shells first.
                if (*clip <= 1)
                {
                    if (!startReload())
                    {
                        click();
                        state.cooldownMs = gun.emptyMs;
                    }
                    return did;
                }
                fire(2, gun.pellets * 2, gun.cone, 1500, CommonSound::ShotgunDouble, 85 + static_cast<int>(chance() % 32),
                     "shoot_big");
                state.pumpMs = 950;
                state.pumpShells = 2;
                state.idleMs = *clip > 0 ? 6000 : 1500;
                return did | kWeaponSecondary;
            }
            if (*clip <= 0)
            {
                // Nothing in it: more put in, if there is more; or the click.
                if (!startReload())
                {
                    click();
                    state.cooldownMs = gun.emptyMs;
                }
                return did;
            }
            const bool fast = second && !attack && inv.current == kWeaponGlock;
            const char *anim = inv.current == kWeaponGlock && *clip == 1 && !fast ? "shoot_empty" : gun.shoot;
#if HLDS_WITH(HUNGER)
            // (They Hunger's pistol with its silencer on: an assassin's
            // shot, at its own pitch.)
            if (activeGame == kGameHunger && inv.current == kWeaponGlock && hunger::silenced(player))
                fire(1, gun.pellets, gun.cone, gun.refireMs,
                     chance() & 1 ? CommonSound::AssassinShot2 : CommonSound::AssassinShot1, 100, anim);
            else
#endif
            fire(1, gun.pellets, fast ? kConePistolFast : gun.cone, fast ? 200 : gun.refireMs,
                 gun.fire[chance() & 1], gun.pitch + static_cast<int>(chance() % gun.pitchWide), anim);
            if (inv.current == kWeaponShotgun)
            {
                state.pumpMs = 500;
                state.pumpShells = 1;
                state.idleMs = *clip > 0 ? 5000 : 750;
            }
            else if (inv.current != kWeaponPython && inv.current != kWeaponCrossbow)
            {
                state.shells = 1;
                did |= kWeaponShell;
            }
            return did;
        }

        // Nothing doing: the hand does something of its own now and then,
        // each weapon by its own odds (the game's).
        if (!attack && !second && state.cooldownMs <= 0 && (state.idleMs -= ms) <= 0)
        {
            const int roll = static_cast<int>(chance() % 100);
            switch (inv.current)
            {
            case kWeaponGlock:
                // (Not with nothing in it: its slide is back.)
                if (*clip != 0)
                {
                    state.anim = roll < 30 ? "idle3" : (roll < 60 ? "idle1" : "idle2");
                    state.idleMs = roll < 30 ? 3060 : (roll < 60 ? 3750 : 2500);
                }
                else
                {
                    state.idleMs = 1000;
                }
                break;
            case kWeaponPython:
                state.anim = roll < 50 ? "idle1" : (roll < 70 ? "idle2" : (roll < 90 ? "idle3" : "fidget1"));
                state.idleMs = roll < 50 ? 2330 : (roll < 70 ? 2000 : (roll < 90 ? 2930 : 5670));
                break;
            case kWeaponShotgun:
                state.anim = roll < 80 ? "deepidle" : (roll < 95 ? "sm_idle" : "idle4");
                state.idleMs = roll < 80 ? 5000 : 2220;
                break;
            case kWeaponCrossbow:
                // (Loaded, or not: the bolt in it shows.)
                state.anim = roll < 75 ? (*clip != 0 ? "idle1" : "idle2") : (*clip != 0 ? "fidget1" : "fidget2");
                state.idleMs = roll < 75 ? 3000 : 3000;
                break;
            default: // the MP5
                state.anim = roll < 50 ? "longidle" : "idle1";
                state.idleMs = 10000 + static_cast<int>(chance() % 5000);
                break;
            }
        }
        return did;
    }

    /// The weapon in hand's own clip moved on by `ms`, and the sounds its
    /// clip has in it played as they are passed: the game keeps a reload's
    /// sounds in the animation, where the magazine comes out and goes in.
    inline void weaponHandTick(LogicWorld &w, ActorState &held, int ms)
    {
        if (w.actors == nullptr || !held.active)
            return;
        const std::int16_t clipBefore = held.clip;
        const std::uint32_t before = actorAdvance(*w.actors, held, ms);
        const ModelView *model = actorModel(*w.actors, held);
        if (model == nullptr || held.clip < 0 || held.clip != clipBefore || w.heard == nullptr || w.modelSounds == nullptr)
            return;
        const ModelClip &clip = model->clips[held.clip];
        const bool wrapped = held.frame < before;
        for (int e = 0; e < clip.eventCount; ++e)
        {
            const ModelEvent &event = model->events[clip.firstEvent + e];
            if (event.kind != kEventSound)
                continue;
            const std::uint32_t at = static_cast<std::uint32_t>(event.frame) << 8;
            const bool passed = wrapped ? (at > before || at <= held.frame)
                                        : ((before < at && at <= held.frame) || (at == 0 && before == 0 && held.frame > 0));
            if (!passed)
                continue;
            for (std::uint32_t n = 0; n < w.modelSoundCount; ++n)
            {
                if (w.modelSounds[n].hash == event.target)
                {
                    w.heard->add(w.modelSounds[n].sound, nullptr, 127, kRadiusLarge);
                    break;
                }
            }
        }
    }
} // namespace hldata

#include "HlEffects.hpp"
#include "HlAiCore.hpp"
#include "HlAiMonsters.hpp"
#include "HlGrunt.hpp"
#include "HlAiTalk.hpp"
#include "HlAiPeople.hpp"
#include "HlAliens.hpp"
#include "HlMilitary.hpp"
#include "HlPeople.hpp"
#include "HlXen.hpp"
// (The expansions' families: only in their own games' programs.)
#if HLDS_WITH(SHIFT)
#include "HlShift.hpp"
#endif
#if HLDS_WITH(OPFOR)
#include "HlOpfor.hpp"
#include "HlOpforBoss.hpp"
#endif
#if HLDS_WITH(HUNGER)
#include "HlHungerWeapons.hpp"
#endif
#if HLDS_WITH(DECAY)
#include "HlDecayWeapons.hpp"
#endif
#if HLDS_WITH(DECAY)
#include "HlDecay.hpp"
#elif HLDS_WITH(UNITS)
#include "HlPs2.hpp"
#endif

namespace hldata
{
    /// The families built into this program, set up before the first look
    /// (HlAi.hpp: aiFamiliesReady). A build that has them as libraries of
    /// their own (HL_FAMILIES_APART) sets up none here: each does it as it
    /// is loaded.
    inline void aiRegisterLinkedFamilies()
    {
#ifndef HL_FAMILIES_APART
        boss::familyRegister(true);
        military::familyRegister(true);
#if HLDS_WITH(SHIFT)
        shift::familyRegister(true);
#endif
#if HLDS_WITH(OPFOR)
        opfor::familyRegister(true);
        opforboss::familyRegister(true);
#endif
#elif defined(HL_OPFOR_LINKED) && HLDS_WITH(OPFOR)
        // (Opposing Force's Download Play child: its family's weapons in
        // every match, linked in.)
        opfor::familyRegister(true);
#endif
    }
} // namespace hldata
