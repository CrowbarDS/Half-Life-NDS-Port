#pragma once

// Opposing Force's achievements: the seventeen of a player's own list
// (TheLazyPotato's Steam guide "Half-Life Achievements", its Opposing Force
// part), each given a rule in the game's maps where the list gives none
// (docs/TECHNICAL.md has which). Read through HlAchievements.hpp, which
// includes this after the rules' kinds; built only into Opposing Force's
// program.

#include <cstdint>

namespace hldata
{
    /// In the order of the list. A number is what the file keeps: new ones
    /// go at the end, and none is ever taken away.
    enum AchOpfor : std::uint8_t
    {
        kAchOfNotDead,         ///< Boot Camp finished
        kAchOfUnstoppable,     ///< the M249 taken
        kAchOfWrench,          ///< a scientist killed with the pipe wrench
        kAchOfOneShot,         ///< fifteen killed with the Desert Eagle, in the head
        kAchOfOpposingForce,   ///< a fellow marine killed
        kAchOfOneAndOnly,      ///< Otis alive at the end of We Are Pulling Out
        kAchOfForeseen,        ///< the nuke set off, in Friendly Fire
        kAchOfFriendlyFire,    ///< a map left with every Black Ops in it dead
        kAchOfBlueLaser,       ///< the player's own tripmine set off by them
        kAchOfFollowFreeman,   ///< into Freeman's portal
        kAchOfNotAlone,        ///< sent away by the displacer's other fire
        kAchOfDeathFromAbove,  ///< the sniper rifle taken
        kAchOfAlienKiller,     ///< one of every alien killed, but the bosses
        kAchOfForgottenHero,   ///< the Gene Worm killed
        kAchOfGoodShepherd,    ///< a chapter with no ally dead
        kAchOfBadShepherd,     ///< a map left with every ally in it killed by the player
        kAchOfInAndOut,        ///< the end within two hours
        kAchOpforCount
    };

    inline constexpr AchievementInfo kAchOpforInfos[kAchOpforCount] = {
        {false, 0},  // kAchOfNotDead
        {false, 0},  // kAchOfUnstoppable
        {false, 0},  // kAchOfWrench
        {false, 15}, // kAchOfOneShot
        {false, 0},  // kAchOfOpposingForce
        {false, 0},  // kAchOfOneAndOnly
        {false, 0},  // kAchOfForeseen
        {false, 0},  // kAchOfFriendlyFire
        {false, 0},  // kAchOfBlueLaser
        {false, 0},  // kAchOfFollowFreeman
        {false, 0},  // kAchOfNotAlone
        {false, 0},  // kAchOfDeathFromAbove
        {false, 0},  // kAchOfAlienKiller
        {false, 0},  // kAchOfForgottenHero
        {false, 0},  // kAchOfGoodShepherd
        {false, 0},  // kAchOfBadShepherd
        {false, 0},  // kAchOfInAndOut
    };

    // The sheet's chapters (text/ui/ach_of_chapters.txt): Boot Camp, the
    // chapters that have one of their own, then the general ones.
    inline constexpr int kAchOpforChapterCount = 6;
    inline constexpr std::uint8_t kAchOpforByChapter[kAchOpforCount] = {
        kAchOfNotDead,
        kAchOfOneAndOnly,
        kAchOfForeseen,
        kAchOfFollowFreeman,
        kAchOfForgottenHero,
        kAchOfUnstoppable, kAchOfWrench, kAchOfOneShot, kAchOfOpposingForce, kAchOfFriendlyFire, kAchOfBlueLaser,
        kAchOfNotAlone, kAchOfDeathFromAbove, kAchOfAlienKiller, kAchOfGoodShepherd, kAchOfBadShepherd, kAchOfInAndOut,
    };
    inline constexpr std::uint8_t kAchOpforChapterStart[kAchOpforChapterCount + 1] = {0, 1, 2, 3, 4, 5, 17};

    inline constexpr std::uint8_t kAchOpforCounters[1] = {kAchOfOneShot};

    namespace achof
    {
        using ach::kindBit;

        /// The people on the player's side: scientists, guards, marines.
        inline constexpr std::uint64_t kAllies =
            kindBit(ActorKind::Scientist) | kindBit(ActorKind::Guard) | kindBit(ActorKind::Otis) |
            kindBit(ActorKind::GruntAlly) | kindBit(ActorKind::MedicAlly) | kindBit(ActorKind::TorchAlly);
        /// The Black Ops: the men and the women.
        inline constexpr std::uint64_t kBlackOps = kindBit(ActorKind::MaleAssassin) | kindBit(ActorKind::Assassin);
        /// Every alien the maps hold but the bosses (the pit worm, the
        /// Gene Worm, the Gargantua), the tentacles (which nothing kills)
        /// and what is born of another (shock roaches, snarks).
        inline constexpr std::uint64_t kAliens =
            kindBit(ActorKind::Headcrab) | kindBit(ActorKind::Zombie) | kindBit(ActorKind::Barnacle) |
            kindBit(ActorKind::Slave) | kindBit(ActorKind::Bullsquid) | kindBit(ActorKind::Houndeye) |
            kindBit(ActorKind::AlienGrunt) | kindBit(ActorKind::Controller) | kindBit(ActorKind::Leech) |
            kindBit(ActorKind::Ichthyosaur) | kindBit(ActorKind::ShockTrooper) | kindBit(ActorKind::PitDrone) |
            kindBit(ActorKind::Gonome) | kindBit(ActorKind::Voltigore) | kindBit(ActorKind::BabyVoltigore);

        // The chapters' ends, by the ways into the next chapter's first map
        // (worldspawn's chaptertitle): kAchNone where finishing one earns
        // nothing of itself (the Good Shepherd may). The way into of3a1b
        // is Freeman's portal, off the game's way.
        inline constexpr ach::ChapterEnd kChapterEnds[] = {
            {nameHash("of0a0"), nameHash("of1a1"), kAchNone},
            {nameHash("of1a4b"), nameHash("of1a5"), kAchNone},
            {nameHash("of1a6"), nameHash("of2a1"), kAchNone},
            {nameHash("of2a3"), nameHash("of2a4"), kAchNone},
            {nameHash("of2a6"), nameHash("of3a1"), kAchNone},
            {nameHash("of3a2"), nameHash("of3a4"), kAchNone},
            {nameHash("of3a6"), nameHash("of4a1"), kAchNone},
            {nameHash("of4a3"), nameHash("of4a4"), kAchNone},
            {nameHash("of4a4"), nameHash("of5a1"), kAchNone},
            {nameHash("of5a4"), nameHash("of6a1"), kAchNone},
            {nameHash("of6a4"), nameHash("of6a4b"), kAchNone},
            {nameHash("of6a5"), nameHash("of7a0"), kAchOfInAndOut, 0, 120},
            {nameHash("of3a1"), nameHash("of3a1b"), kAchOfFollowFreeman, ach::kEndWay},
        };

        inline constexpr ach::FireRule kFireRules[] = {
            // Boot Camp's end: its trigger_endsection.
            {nameHash("ofboot4"), nameHash("end"), kAchOfNotDead},
            // The nuke's casing broken.
            {nameHash("of2a5"), nameHash("nukeblastmm"), kAchOfForeseen},
        };

        inline constexpr ach::KillRule kKillRules[] = {
            {0, ActorKind::Scientist, 0, true, kAchOfWrench, kWeaponPipeWrench, kAchClub},
            {0, ActorKind::GruntAlly, 0, true, kAchOfOpposingForce},
            {0, ActorKind::MedicAlly, 0, true, kAchOfOpposingForce},
            {0, ActorKind::TorchAlly, 0, true, kAchOfOpposingForce},
            {0, ActorKind::GeneWorm, 0, false, kAchOfForgottenHero},
        };

        inline constexpr ach::CountRule kCountRules[] = {
            {ach::kAnyKind, 0, kWeaponEagle, kAchHead},
        };

        inline constexpr ach::PickRule kPickRules[] = {
            {0, ItemKind::M249, kAchOfUnstoppable},
            {0, ItemKind::Sniper, kAchOfDeathFromAbove},
        };

        inline constexpr ach::KindsRule kKindRules[] = {{kAliens, kAchOfAlienKiller}};

        inline constexpr ach::MapClearRule kMapClears[] = {
            {kBlackOps, 5, false, kAchOfFriendlyFire},
            {kAllies, 4, true, kAchOfBadShepherd},
        };

        // Otis (gleason), in the last stand of We Are Pulling Out, alive as
        // the player goes on.
        inline constexpr ach::SurviveRule kSurvivors[] = {
            {nameHash("of1a5b"), nameHash("of1a6"), nameHash("gleason"), kAchOfOneAndOnly},
        };
    } // namespace achof

    inline constexpr AchSet kOpforAchievements = {
        kAchOpforInfos, kAchOpforCount, kAchOpforByChapter, kAchOpforChapterStart, kAchOpforChapterCount,
        AchList<ach::ChapterEnd>(achof::kChapterEnds), AchList<ach::FireRule>(achof::kFireRules),
        AchList<ach::KillRule>(achof::kKillRules), AchList<ach::CountRule>(achof::kCountRules), {},
        AchList<ach::PickRule>(achof::kPickRules), {}, kAchOpforCounters, 1,
        /*broken*/ kAchNone, /*soda*/ kAchNone, /*cheater*/ kAchNone, /*started*/ kAchNone,
        /*liftMap*/ 0, /*kinds*/ true, {}, {}, AchList<ach::KindsRule>(achof::kKindRules),
        AchList<ach::MapClearRule>(achof::kMapClears), /*tripped*/ kAchOfBlueLaser, /*unusedWeapon*/ 0,
        /*cleanChapter*/ kAchOfGoodShepherd, achof::kAllies, AchList<ach::SurviveRule>(achof::kSurvivors),
        /*displaced*/ kAchOfNotAlone, {'O', 'F', 'A', 'C'}};
} // namespace hldata
