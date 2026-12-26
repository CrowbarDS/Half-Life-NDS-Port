#pragma once

// How well the two played a mission of Decay's: what is counted of each, the
// marks it earns, and what a card keeps of it -- the missions done, the best
// each of the two ever did in each, and so which missions may be played.

#include <cstdint>
#include <cstring>

#include "HlGameBuild.hpp"

#if HLDS_WITH(DECAY)
namespace hldata
{
    /// What one player has done in a mission. Their own console counts all
    /// but the kills, which are the host's to know.
    struct MissionTally
    {
        std::uint16_t damage = 0; ///< taken, before their armour's share
        std::uint16_t shots = 0;  ///< rounds fired, and those that struck something
        std::uint16_t hits = 0;

        static void add(std::uint16_t &what, int amount)
        {
            const int now = what + (amount > 0 ? amount : 0);
            what = static_cast<std::uint16_t>(now > 0x7FFF ? 0x7FFF : now); // (carried as an int16)
        }
        void fired(bool hit)
        {
            // (Neither goes past what both have room for.)
            if (shots >= 0x7FFF)
                return;
            ++shots;
            hits = static_cast<std::uint16_t>(hits + (hit ? 1 : 0));
        }
    };

    /// 0 is an A, 3 a D; 4: never played.
    inline constexpr std::uint8_t kGradeA = 0, kGradeD = 3, kGradeNone = 4;
    inline char gradeLetter(int grade) { return grade < kGradeA || grade > kGradeD ? '-' : static_cast<char>('A' + grade); }

    struct MissionGrades
    {
        std::uint8_t damage = kGradeD, kills = kGradeD, aim = kGradeD, whole = kGradeD;
    };
    /// The marks of a map (LogicKind::MissionEnd's list): the most damage,
    /// the least kills, the least in a hundred shots that hit; ten bits each
    /// for an A, a B and a C from the lowest.
    struct MissionMarks
    {
        std::uint32_t damage = 0, kills = 0, aim = 0;
        static int of(std::uint32_t mark, int grade) { return static_cast<int>(mark >> (10 * grade) & 0x3FF); }
    };
    inline MissionGrades missionGrade(const MissionMarks &marks, const MissionTally &did, int kills)
    {
        MissionGrades got;
        for (int grade = kGradeD - 1; grade >= kGradeA; --grade)
        {
            const auto as = static_cast<std::uint8_t>(grade);
            if (did.damage <= MissionMarks::of(marks.damage, grade))
                got.damage = as;
            if (kills >= MissionMarks::of(marks.kills, grade))
                got.kills = as;
            // (Nothing hit is a D, whatever the marks.)
            if (did.hits > 0 && did.hits * 100 >= did.shots * MissionMarks::of(marks.aim, grade))
                got.aim = as;
        }
        got.whole = static_cast<std::uint8_t>((got.damage + got.kills + got.aim) / 3);
        return got;
    }

    namespace decay
    {
        /// The missions, in order. The last of the list is the bonus, which
        /// nothing leads to.
        inline constexpr const char *kMissions[] = {"dy_accident1", "dy_accident2", "dy_hazard", "dy_uplink",
                                                    "dy_dampen",    "dy_dorms",     "dy_signal", "dy_focus",
                                                    "dy_lasers",    "dy_fubar",     "dy_outro",  "dy_alien"};
        inline constexpr int kMissionCount = static_cast<int>(sizeof(kMissions) / sizeof(kMissions[0]));
        inline constexpr int kMissionBonus = kMissionCount - 1;
        /// What they are called. (The first two are one, in two maps; the
        /// last of the story has no name of its own.)
        inline constexpr const char *kMissionNames[kMissionCount] = {
            "Dual Access", "Dual Access, part 2", "Hazardous Course", "Surface Call", "Resonance", "Domestic Violence",
            "Code Green",  "Crossfire",           "Intensity",        "Rift",         "Epilogue",  "Xen Attacks"};

        /// The colour of each of the two, as the console's own (five bits
        /// each of red, green, blue): Gina's silver, Colette's yellow. Their
        /// display is in it, and its dim half in the darker one.
        inline constexpr std::uint16_t kSeatColour[2] = {26 | 26 << 5 | 26 << 10, 31 | 20 << 5};
        inline constexpr std::uint16_t kSeatDim[2] = {12 | 12 << 5 | 12 << 10, 14 | 9 << 5 | 1 << 10};

        /// The track a mission plays; 0: none. (What a console sent the game
        /// is to be given with the map: test_decay holds it to the maps.)
        inline int missionTrack(const char *map)
        {
            return std::strcmp(map, "dy_outro") == 0                                             ? 15
                   : std::strcmp(map, "dy_accident1") == 0 || std::strcmp(map, "dy_fubar") == 0 ? 30
                                                                                                 : 0;
        }

        /// Which of them `map` is; -1: none.
        inline int missionOf(const char *map)
        {
            for (int i = 0; i < kMissionCount; ++i)
                if (std::strcmp(kMissions[i], map) == 0)
                    return i;
            return -1;
        }
        /// The mission after `map`; null after the last of the story, for the
        /// bonus, and for a map that is no mission.
        inline const char *missionAfter(const char *map)
        {
            const int i = missionOf(map);
            return i >= 0 && i + 2 < kMissionCount ? kMissions[i + 1] : nullptr;
        }
        /// Whether a grade is given for it: not for the way down before the
        /// accident, nor for the end of the story. (The bonus has one, which
        /// opens nothing.)
        inline constexpr bool missionGraded(int mission) { return mission > 0 && mission != kMissionBonus - 1; }
    } // namespace decay

    /// What a card keeps of the missions, as it is in the file.
    struct MissionBook
    {
        char magic[4] = {'H', 'L', 'D', 'B'};
        std::uint16_t version = 1;
        std::uint16_t done = 0; ///< a bit for each that was won
        std::uint8_t best[decay::kMissionCount][2]; ///< the first player's, the second's
        std::uint32_t crc = 0;                      ///< of all this before it (whoever writes it)

        MissionBook() { std::memset(best, kGradeNone, sizeof(best)); }

        /// Every graded mission of the story an A, by both. (Not in one go,
        /// nor with the same two.)
        bool bonus() const
        {
            for (int i = 0; i < decay::kMissionBonus; ++i)
                if (decay::missionGraded(i) && (best[i][0] != kGradeA || best[i][1] != kGradeA))
                    return false;
            return true;
        }
        /// Whether it may be played: the first two from the start, then
        /// each after the one before it.
        bool open(int mission) const
        {
            if (mission < 0 || mission >= decay::kMissionCount)
                return false;
            return mission == decay::kMissionBonus ? bonus() : mission < 2 || (done & 1u << (mission - 1)) != 0;
        }
        /// A mission won (`grades`: the two players', null: it has none).
        /// True: that opened the bonus.
        bool won(int mission, const MissionGrades *grades)
        {
            if (mission < 0 || mission >= decay::kMissionCount)
                return false;
            const bool had = bonus();
            done = static_cast<std::uint16_t>(done | 1u << mission);
            for (int p = 0; grades != nullptr && p < 2; ++p)
                best[mission][p] = grades[p].whole < best[mission][p] ? grades[p].whole : best[mission][p];
            return !had && bonus();
        }
    };
    static_assert(sizeof(MissionBook) == 36);
} // namespace hldata
#endif
