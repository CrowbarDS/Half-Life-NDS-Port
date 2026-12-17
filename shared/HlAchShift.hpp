#pragma once

// Blue Shift's achievements: nineteen of RetroAchievements' set for the
// game (made for its PlayStation 2 port), each given a rule in the game's
// maps. Three of that set are left out: the PC's maps have no crossbow, no
// Hivehand and no such cheat as they ask for (docs/TECHNICAL.md). Read
// through HlAchievements.hpp, which includes this after the rules' kinds;
// built only into Blue Shift's program.

#include <cstdint>

namespace hldata
{
    /// In the order of the set. A number is what the file keeps: new ones
    /// go at the end, and none is ever taken away.
    enum AchShift : std::uint8_t
    {
        kAchBsTraining,          ///< the Hazard Course finished
        kAchBsOneOfThoseDays,    ///< Living Quarters Outbound finished
        kAchBsNoHevSuit,         ///< the helmet and the vest taken
        kAchBsStandardIssue,     ///< the pistol taken
        kAchBsDischarged,        ///< sacked in Insecurity (one of the player's own side killed)
        kAchBsInjuryLawyers,     ///< a fall to death in Insecurity's first map
        kAchBsChum,              ///< the chumtoad's locker broken open
        kAchBsRiseAndShine,      ///< Insecurity finished
        kAchBsWorkingOvertime,   ///< Duty Calls finished
        kAchBsGraveyardShift,    ///< ... on Hard
        kAchBsGuyWithTheGuns,    ///< ... on Hard, without the crowbar
        kAchBsLiveCargo,         ///< Captive Freight finished
        kAchBsSteelCoffin,       ///< ... on Hard
        kAchBsSpaceOddity,       ///< sent to Xen's end of the line, in Focal Point
        kAchBsFragmentedReality, ///< Focal Point finished
        kAchBsSpaceRanger,       ///< ... on Hard
        kAchBsClockingOut,       ///< A Leap of Faith finished: the game's end
        kAchBsOnlyFreeMen,       ///< ... on Hard
        kAchBsBeer,              ///< ... on Hard, within an hour's play of NEW GAME
        kAchShiftCount
    };

    inline constexpr AchievementInfo kAchShiftInfos[kAchShiftCount] = {
        {false, 0}, // kAchBsTraining
        {false, 0}, // kAchBsOneOfThoseDays
        {false, 0}, // kAchBsNoHevSuit
        {false, 0}, // kAchBsStandardIssue
        {false, 0}, // kAchBsDischarged
        {false, 0}, // kAchBsInjuryLawyers
        {false, 0}, // kAchBsChum
        {false, 0}, // kAchBsRiseAndShine
        {false, 0}, // kAchBsWorkingOvertime
        {false, 0}, // kAchBsGraveyardShift
        {false, 0}, // kAchBsGuyWithTheGuns
        {false, 0}, // kAchBsLiveCargo
        {false, 0}, // kAchBsSteelCoffin
        {false, 0}, // kAchBsSpaceOddity
        {false, 0}, // kAchBsFragmentedReality
        {false, 0}, // kAchBsSpaceRanger
        {false, 0}, // kAchBsClockingOut
        {false, 0}, // kAchBsOnlyFreeMen
        {false, 0}, // kAchBsBeer
    };

    // The sheet's chapters (text/ui/ach_bs_chapters.txt): the Hazard
    // Course, the game's chapters that have one of their own (Power
    // Struggle has none), then the general one.
    inline constexpr int kAchShiftChapterCount = 8;
    inline constexpr std::uint8_t kAchShiftByChapter[kAchShiftCount] = {
        kAchBsTraining,
        kAchBsOneOfThoseDays,
        kAchBsNoHevSuit, kAchBsStandardIssue, kAchBsDischarged, kAchBsInjuryLawyers, kAchBsChum, kAchBsRiseAndShine,
        kAchBsWorkingOvertime, kAchBsGraveyardShift, kAchBsGuyWithTheGuns,
        kAchBsLiveCargo, kAchBsSteelCoffin,
        kAchBsSpaceOddity, kAchBsFragmentedReality, kAchBsSpaceRanger,
        kAchBsClockingOut, kAchBsOnlyFreeMen,
        kAchBsBeer,
    };
    inline constexpr std::uint8_t kAchShiftChapterStart[kAchShiftChapterCount + 1] = {0, 1, 2, 8, 11, 13, 16, 18, 19};

    namespace achbs
    {
        // The chapters' ends, by the ways into the next chapter's first map
        // (worldspawn's chaptertitle; A Leap of Faith's is said in
        // ba_teleport2, come back to from ba_power1). Each chapter's on
        // Hard is the same way with kEndHard; Duty Calls' without the
        // crowbar with kEndUnused besides.
        inline constexpr ach::ChapterEnd kChapterEnds[] = {
            {nameHash("ba_tram3"), nameHash("ba_security1"), kAchBsOneOfThoseDays},
            {nameHash("ba_elevator"), nameHash("ba_canal1"), kAchBsRiseAndShine},
            {nameHash("ba_canal2"), nameHash("ba_yard1"), kAchBsWorkingOvertime},
            {nameHash("ba_canal2"), nameHash("ba_yard1"), kAchBsGraveyardShift, ach::kEndHard},
            {nameHash("ba_canal2"), nameHash("ba_yard1"), kAchBsGuyWithTheGuns, ach::kEndHard | ach::kEndUnused},
            {nameHash("ba_teleport1"), nameHash("ba_xen1"), kAchBsLiveCargo},
            {nameHash("ba_teleport1"), nameHash("ba_xen1"), kAchBsSteelCoffin, ach::kEndHard},
            {nameHash("ba_xen6"), nameHash("ba_teleport2"), kAchBsFragmentedReality},
            {nameHash("ba_xen6"), nameHash("ba_teleport2"), kAchBsSpaceRanger, ach::kEndHard},
            {nameHash("ba_teleport2"), nameHash("ba_power1"), kAchNone},
            {nameHash("ba_power1"), nameHash("ba_teleport2"), kAchNone},
            {nameHash("ba_teleport2"), nameHash("ba_outro"), kAchBsClockingOut},
            {nameHash("ba_teleport2"), nameHash("ba_outro"), kAchBsOnlyFreeMen, ach::kEndHard},
            {nameHash("ba_teleport2"), nameHash("ba_outro"), kAchBsBeer, ach::kEndHard, 60},
        };

        inline constexpr ach::FireRule kFireRules[] = {
            // The Hazard Course's end: its trigger_endsection.
            {nameHash("ba_hazard6"), nameHash("tr_endchange"), kAchBsTraining},
            // GAME OVER: one of the player's own side killed, in each of
            // Insecurity's maps that has it.
            {nameHash("ba_security2"), nameHash("reload_game"), kAchBsDischarged},
            {nameHash("ba_maint"), nameHash("reload_game"), kAchBsDischarged},
            {nameHash("ba_elevator"), nameHash("reload_game"), kAchBsDischarged},
            // The locker broken: its chumtoad's scene begins.
            {nameHash("ba_security2"), nameHash("whats_in_the_box"), kAchBsChum},
            // Sent back from Xen's last island the wrong way.
            {nameHash("ba_xen6"), nameHash("failure_1_loadsaved"), kAchBsSpaceOddity},
        };

        inline constexpr ach::PickRule kPickRules[] = {
            {0, ItemKind::Glock, kAchBsStandardIssue},
        };

        inline constexpr ach::PickBothRule kPickBoth[] = {
            {ItemKind::Helmet, ItemKind::ArmorVest, kAchBsNoHevSuit},
        };

        inline constexpr ach::DeathRule kDeaths[] = {
            {nameHash("ba_security1"), kDmgFall, kAchBsInjuryLawyers},
        };
    } // namespace achbs

    inline constexpr AchSet kShiftAchievements = {
        kAchShiftInfos, kAchShiftCount, kAchShiftByChapter, kAchShiftChapterStart, kAchShiftChapterCount,
        AchList<ach::ChapterEnd>(achbs::kChapterEnds), AchList<ach::FireRule>(achbs::kFireRules), {}, {}, {},
        AchList<ach::PickRule>(achbs::kPickRules), {}, nullptr, 0,
        /*broken*/ kAchNone, /*soda*/ kAchNone, /*cheater*/ kAchNone, /*started*/ kAchNone,
        /*liftMap*/ 0, /*kinds*/ false, AchList<ach::PickBothRule>(achbs::kPickBoth),
        AchList<ach::DeathRule>(achbs::kDeaths), {}, {}, /*tripped*/ kAchNone, /*unusedWeapon*/ kWeaponCrowbar,
        /*cleanChapter*/ kAchNone, 0, {}, /*displaced*/ kAchNone, {'B', 'S', 'A', 'C'}};
} // namespace hldata
