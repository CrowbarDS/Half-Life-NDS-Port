#pragma once

// Who is whose enemy: the game's classes and how each feels about each
// (dlls/cbase.h CLASS_*, dlls/monsters.h R_*, and the table in
// dlls/monsters.cpp, CBaseMonster::IRelationship), kept as the game has them.
// A monster goes for the player AND for whatever else it hates or dislikes:
// a bullsquid for a headcrab, the aliens for the soldiers and the people.
//
// std-only and inline: the host tests run it.

#include "HlGameBuild.hpp"
#include <cstdint>

#include "HlLevel.hpp"

namespace hldata
{
    // The classes (CLASS_*).
    inline constexpr std::uint8_t kClassNone = 0;
    inline constexpr std::uint8_t kClassMachine = 1;
    inline constexpr std::uint8_t kClassPlayer = 2;
    inline constexpr std::uint8_t kClassHumanPassive = 3;
    inline constexpr std::uint8_t kClassHumanMilitary = 4;
    inline constexpr std::uint8_t kClassAlienMilitary = 5;
    inline constexpr std::uint8_t kClassAlienPassive = 6;
    inline constexpr std::uint8_t kClassAlienMonster = 7;
    inline constexpr std::uint8_t kClassAlienPrey = 8;
    inline constexpr std::uint8_t kClassAlienPredator = 9;
    inline constexpr std::uint8_t kClassInsect = 10;
    inline constexpr std::uint8_t kClassPlayerAlly = 11;
    inline constexpr std::uint8_t kClassPlayerBioweapon = 12; ///< a snark the player let go
    inline constexpr std::uint8_t kClassAlienBioweapon = 13;  ///< a hornet
    inline constexpr std::uint8_t kClassHumanMilitaryAlly = 14; ///< Opposing Force's soldiers of the player's side
    inline constexpr std::uint8_t kClassRaceXPredator = 15; ///< ... Race X's beasts
    inline constexpr std::uint8_t kClassRaceXShock = 16;    ///< ... and its soldiers
    /// They Hunger's fifteenth: its skeletons (its alien slaves, its baby
    /// kelly), in Opposing Force's place -- the two never meet.
    inline constexpr std::uint8_t kClassSkeleton = 14;
    inline constexpr std::uint8_t kClassBarnacle = 99;        ///< (not in the table: special-cased)

    // How one feels about another (R_*): the higher, the more it wants it
    // dead; below none, it runs from it or is on its side.
    inline constexpr int kRelAlly = -2;    ///< R_AL
    inline constexpr int kRelFear = -1;    ///< R_FR
    inline constexpr int kRelNone = 0;     ///< R_NO
    inline constexpr int kRelDislike = 1;  ///< R_DL
    inline constexpr int kRelHate = 2;     ///< R_HT
    inline constexpr int kRelNemesis = 3;  ///< R_NM

    /// The game's table: [self][target], over the first fourteen classes;
    /// the fifteenth, its last row and column, Opposing Force's -- and, in
    /// Opposing Force's program (HlGameBuild.hpp), Race X's two after it.
    inline int classRelationship(std::uint8_t self, std::uint8_t target)
    {
        constexpr int AL = kRelAlly, FR = kRelFear, NO = kRelNone, DL = kRelDislike, HT = kRelHate;
#if HLDS_WITH(HUNGER)
        // (They Hunger's: its fifteenth class its skeletons', whom the people
        // hate and the soldiers dislike, and who dislike them back -- none
        // of the aliens' side.)
        if (activeGame == kGameHunger)
        {
            static const std::int8_t kHunger[15][15] = {
                //      NONE MACH PLYR HPASS HMIL AMIL APASS AMONST APREY APRED INSECT PLRALY PBWPN ABWPN SKEL
                /*NONE*/ {NO, NO, NO, NO, NO, NO, NO, NO, NO, NO, NO, NO, NO, NO, NO},
                /*MACH*/ {NO, NO, DL, DL, NO, DL, DL, DL, DL, DL, NO, DL, DL, DL, DL},
                /*PLYR*/ {NO, DL, NO, NO, DL, DL, DL, DL, DL, DL, NO, NO, DL, DL, DL},
                /*HPAS*/ {NO, NO, AL, AL, HT, FR, NO, HT, DL, FR, NO, AL, NO, NO, HT},
                /*HMIL*/ {NO, NO, HT, DL, NO, HT, DL, DL, DL, DL, NO, HT, NO, NO, DL},
                /*AMIL*/ {NO, DL, HT, DL, HT, NO, NO, NO, NO, NO, NO, DL, NO, NO, NO},
                /*APAS*/ {NO, NO, NO, NO, NO, NO, NO, NO, NO, NO, NO, NO, NO, NO, NO},
                /*AMON*/ {NO, DL, DL, DL, DL, NO, NO, NO, NO, NO, NO, DL, NO, NO, NO},
                /*APRY*/ {NO, NO, DL, DL, DL, NO, NO, NO, NO, FR, NO, DL, NO, NO, NO},
                /*APRD*/ {NO, NO, DL, DL, DL, NO, NO, NO, HT, DL, NO, DL, NO, NO, NO},
                /*INSC*/ {FR, FR, FR, FR, FR, NO, FR, FR, FR, FR, NO, FR, NO, NO, FR},
                /*PALY*/ {NO, DL, AL, AL, DL, DL, DL, DL, DL, DL, NO, NO, NO, NO, DL},
                /*PBWP*/ {NO, NO, DL, DL, DL, DL, DL, DL, DL, DL, NO, DL, NO, DL, DL},
                /*ABWP*/ {NO, NO, DL, DL, DL, AL, NO, DL, DL, NO, NO, DL, DL, NO, DL},
                /*SKEL*/ {NO, DL, DL, DL, DL, NO, NO, NO, NO, NO, NO, DL, NO, NO, NO},
            };
            if (self >= 15 || target >= 15)
                return kRelNone;
            return kHunger[self][target];
        }
#endif
#if HLDS_WITH(OPFOR)
        // (Opposing Force's: Race X's two classes last, as its table has
        // them -- after the soldiers of the player's side here.)
        static const std::int8_t kTable[17][17] = {
            //      NONE MACH PLYR HPASS HMIL AMIL APASS AMONST APREY APRED INSECT PLRALY PBWPN ABWPN HMALLY XPRED XSHOCK
            /*NONE*/ {NO, NO, NO, NO, NO, NO, NO, NO, NO, NO, NO, NO, NO, NO, NO, NO, NO},
            /*MACH*/ {NO, NO, DL, DL, NO, DL, DL, DL, DL, DL, NO, DL, DL, DL, DL, DL, DL},
            /*PLYR*/ {NO, DL, NO, NO, DL, DL, DL, DL, DL, DL, NO, NO, DL, DL, NO, DL, DL},
            /*HPAS*/ {NO, NO, AL, AL, HT, FR, NO, HT, DL, FR, NO, AL, NO, NO, DL, DL, DL},
            /*HMIL*/ {NO, NO, HT, DL, NO, HT, DL, DL, DL, DL, NO, HT, NO, NO, HT, HT, HT},
            /*AMIL*/ {NO, DL, HT, DL, HT, NO, NO, NO, NO, NO, NO, DL, NO, NO, DL, NO, NO},
            /*APAS*/ {NO, NO, NO, NO, NO, NO, NO, NO, NO, NO, NO, NO, NO, NO, NO, NO, NO},
            /*AMON*/ {NO, DL, DL, DL, DL, NO, NO, NO, NO, NO, NO, DL, NO, NO, DL, NO, NO},
            /*APRY*/ {NO, NO, DL, DL, DL, NO, NO, NO, NO, FR, NO, DL, NO, NO, DL, FR, NO},
            /*APRD*/ {NO, NO, DL, DL, DL, NO, NO, NO, HT, DL, NO, DL, NO, NO, DL, DL, NO},
            /*INSC*/ {FR, FR, FR, FR, FR, NO, FR, FR, FR, FR, NO, FR, NO, NO, FR, NO, NO},
            /*PALY*/ {NO, DL, AL, AL, DL, DL, DL, DL, DL, DL, NO, NO, NO, NO, DL, DL, DL},
            /*PBWP*/ {NO, NO, DL, DL, DL, DL, DL, DL, DL, DL, NO, DL, NO, DL, DL, DL, DL},
            /*ABWP*/ {NO, NO, DL, DL, DL, AL, NO, DL, DL, NO, NO, DL, DL, NO, DL, DL, DL},
            /*HMAL*/ {NO, DL, AL, HT, DL, DL, DL, DL, DL, DL, NO, DL, NO, NO, AL, DL, HT},
            /*XPRD*/ {NO, DL, DL, DL, DL, NO, NO, NO, DL, DL, NO, DL, NO, NO, DL, AL, AL},
            /*XSHK*/ {NO, DL, HT, DL, HT, NO, NO, NO, NO, NO, NO, DL, NO, NO, HT, AL, AL},
        };
        if (self >= 17 || target >= 17)
            return kRelNone;
        (void)FR;
        return kTable[self][target];
#else
        static const std::int8_t kTable[15][15] = {
            //      NONE MACH PLYR HPASS HMIL AMIL APASS AMONST APREY APRED INSECT PLRALY PBWPN ABWPN HMALLY
            /*NONE*/ {NO, NO, NO, NO, NO, NO, NO, NO, NO, NO, NO, NO, NO, NO, NO},
            /*MACH*/ {NO, NO, DL, DL, NO, DL, DL, DL, DL, DL, NO, DL, DL, DL, DL},
            /*PLYR*/ {NO, DL, NO, NO, DL, DL, DL, DL, DL, DL, NO, NO, DL, DL, NO},
            /*HPAS*/ {NO, NO, AL, AL, HT, FR, NO, HT, DL, FR, NO, AL, NO, NO, DL},
            /*HMIL*/ {NO, NO, HT, DL, NO, HT, DL, DL, DL, DL, NO, HT, NO, NO, HT},
            /*AMIL*/ {NO, DL, HT, DL, HT, NO, NO, NO, NO, NO, NO, DL, NO, NO, DL},
            /*APAS*/ {NO, NO, NO, NO, NO, NO, NO, NO, NO, NO, NO, NO, NO, NO, NO},
            /*AMON*/ {NO, DL, DL, DL, DL, NO, NO, NO, NO, NO, NO, DL, NO, NO, DL},
            /*APRY*/ {NO, NO, DL, DL, DL, NO, NO, NO, NO, FR, NO, DL, NO, NO, DL},
            /*APRD*/ {NO, NO, DL, DL, DL, NO, NO, NO, HT, DL, NO, DL, NO, NO, DL},
            /*INSC*/ {FR, FR, FR, FR, FR, NO, FR, FR, FR, FR, NO, FR, NO, NO, FR},
            /*PALY*/ {NO, DL, AL, AL, DL, DL, DL, DL, DL, DL, NO, NO, NO, NO, DL},
            /*PBWP*/ {NO, NO, DL, DL, DL, DL, DL, DL, DL, DL, NO, DL, NO, DL, DL},
            /*ABWP*/ {NO, NO, DL, DL, DL, AL, NO, DL, DL, NO, NO, DL, DL, NO, DL},
            /*HMAL*/ {NO, DL, AL, HT, DL, DL, DL, DL, DL, DL, NO, DL, NO, NO, AL},
        };
        // (The game reads the table with the barnacle's class too, past its
        // end: a barnacle looks to the table as nothing at all, and nothing
        // is anything to it -- what it eats it finds by its own rule.)
        if (self >= 15 || target >= 15)
            return kRelNone;
        (void)FR;
        return kTable[self][target];
#endif
    }

    /// The class of each kind as its own code has it (Classify), before
    /// anything about the one actor: a turret that is off is nothing, and
    /// the barnacle's own: classOf in HlAi.hpp has those.
    inline std::uint8_t kindClass(std::uint8_t kind)
    {
        // (Ahead of the switch, which their kinds' numbers would stretch.)
        // (The boot camp's too: a guard's ways, but the soldiers' side.)
        if (isOpForIn(kind, kOpForSoldiers | opForBit(ActorKind::DrillSergeant) | opForBit(ActorKind::Recruit)))
            return kClassHumanMilitaryAlly;
        if (isOpForIn(kind, kOpForRaceX))
            return kClassRaceXShock;
        if (isOpForIn(kind, kOpForMilitary))
            return kClassHumanMilitary;
#if HLDS_WITH(HUNGER)
        // (They Hunger's alien slaves are its skeletons, its baby kelly too.)
        if (activeGame == kGameHunger && kind == static_cast<std::uint8_t>(ActorKind::Slave))
            return kClassSkeleton;
#endif
        switch (static_cast<ActorKind>(kind))
        {
        case ActorKind::Scientist:
        case ActorKind::Sitter:
            return kClassHumanPassive;
        case ActorKind::Guard:
#if HLDS_WITH(OPFOR)
        case ActorKind::Otis:
#endif
        case ActorKind::Generic: // (monster_generic: the game's PLAYER_ALLY)
            return kClassPlayerAlly;
        case ActorKind::Headcrab:
        case ActorKind::BabyCrab:
#if HLDS_WITH(OPFOR)
        case ActorKind::ShockRoach: // (Opposing Force's: "alien_prey")
#endif
            return kClassAlienPrey;
        case ActorKind::Zombie:
#if HLDS_WITH(OPFOR)
        case ActorKind::Gonome: // (Opposing Force's: a zombie's "alien_monster")
#endif
        case ActorKind::Houndeye:
        case ActorKind::Barnacle:
        case ActorKind::Gargantua:
        case ActorKind::Ichthyosaur:
        case ActorKind::Tentacle:
        case ActorKind::BigMomma:
#if HLDS_WITH(OPFOR)
        case ActorKind::GeneWorm: // (Opposing Force's: "alien_monster")
#endif
#if HLDS_WITH(HUNGER)
        case ActorKind::ZombieBull: // (They Hunger's: "alien_monster")
#endif
            return kClassAlienMonster;
        case ActorKind::Slave:
        case ActorKind::AlienGrunt:
        case ActorKind::Controller:
        case ActorKind::Nihilanth:
#if HLDS_WITH(OPFOR)
        case ActorKind::Voltigore: // (Opposing Force's: "alien_military")
        case ActorKind::BabyVoltigore:
        case ActorKind::PitWorm:   // (... and its pit worm's)
#endif
            return kClassAlienMilitary;
        case ActorKind::Cockroach:
        case ActorKind::Rat:
        case ActorKind::Leech:
        case ActorKind::Boid:
            return kClassInsect;
        case ActorKind::Snark: // (a maker's: the player's own is a shot, not an actor)
            return kClassAlienBioweapon;
        case ActorKind::Bullsquid:
#if HLDS_WITH(OPFOR)
        case ActorKind::PitDrone: // (Opposing Force's: "alien_predator")
#endif
            return kClassAlienPredator;
        case ActorKind::Grunt:
        case ActorKind::Assassin:
        case ActorKind::Apache: // (one of the soldiers, as the game has it; the Osprey is a machine)
            return kClassHumanMilitary;
        case ActorKind::Miniturret:
        case ActorKind::Sentry:
        case ActorKind::Turret:
        case ActorKind::Osprey:
            return kClassMachine;
        case ActorKind::Player:
            return kClassPlayer;
        default:
            return kClassNone; // the man in the suit, furniture, poses, items
        }
    }

    /// The class of one actor (an ActorState): its kind's, but for They
    /// Hunger's zombie cop, a guard on the monsters' side, its chicken and
    /// hand, headcrabs that are no one's prey, and its megasquid, a
    /// bullsquid that hunts none.
    template <class Actor>
    [[gnu::always_inline]] inline std::uint8_t actorClass(const Actor &actor)
    {
#if HLDS_WITH(HUNGER)
        if (zombieCop(actor) || hungerCrab(actor) != 0 || megaSquid(actor))
            return kClassAlienMonster;
#endif
        if (alienFlyer(actor))
            return kClassAlienMonster;
        return kindClass(actor.kind);
    }
} // namespace hldata
