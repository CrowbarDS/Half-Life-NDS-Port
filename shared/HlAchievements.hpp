#pragma once

// The achievements: a set for each game, earned in its maps (Half-Life's:
// HlAchHalfLife.hpp). This is what every set shares: the kinds of rule,
// the file, and the tracker that applies the game being played's set.
//
// Kept on the card as achievements.dat, one for the console and not one per
// save (as Steam keeps them, for the player): written by the game, behind
// the same kind of fixed header as the settings (HlSettings.hpp), and for
// the same reason.
//
// How they are earned is all here, for the tests to try: the game reports
// what happens (HlAchEvents.hpp) and AchievementTracker decides.

#include <cstdint>
#include <cstring>
#include <vector>

#include "HlYas.hpp"

#include "HlAchEvents.hpp"
#include "HlGame.hpp"
#include "HlGameBuild.hpp"
#include "HlLevel.hpp"
#include "HlPlayerMove.hpp"

namespace hldata
{
    /// One achievement's rules. Its name and what it asks are its game's UI
    /// text, by its id.
    struct AchievementInfo
    {
        bool hidden;        ///< not described until it is earned
        std::uint16_t goal; ///< how many, for one that counts; 0: once is enough
    };

    /// No achievement (a rule's spare place).
    inline constexpr std::uint8_t kAchNone = 0xFF;

    /// A set's table of rules of one kind.
    template <class T>
    struct AchList
    {
        const T *items = nullptr;
        int count = 0;

        constexpr AchList() = default;
        template <int N>
        constexpr AchList(const T (&list)[N]) : items(list), count(N)
        {
        }
        constexpr const T *begin() const { return items; }
        constexpr const T *end() const { return items + count; }
    };

    namespace ach
    {
        /// A chapter is done when the way out of its last map is taken into
        /// the next chapter's first (worldspawn's chaptertitle says which
        /// maps begin one; its message is wrong in places).
        /// kAchNone: a chapter's end that earns nothing, only begins the
        /// next (where AchievementTracker's chapter tallies start again).
        struct ChapterEnd
        {
            std::uint32_t left, entered;
            std::uint8_t id;
            std::uint8_t flags = 0;    ///< kEnd*
            std::uint16_t minutes = 0; ///< within that many minutes of the game's play; 0: any
        };
        /// On Hard as the chapter began and as it ends (a load: the save's).
        inline constexpr std::uint8_t kEndHard = 1;
        /// The set's `unusedWeapon` not used since the chapter began, with no
        /// save loaded in between.
        inline constexpr std::uint8_t kEndUnused = 2;
        /// A way out of a map that ends no chapter (one off the game's own
        /// way): the chapter's tallies go on.
        inline constexpr std::uint8_t kEndWay = 4;

        /// Something in a map is used: a button, the relay behind it, a
        /// trigger. Only when something there by that name is still there
        /// to answer (the hook is in logicFire).
        struct FireRule
        {
            std::uint32_t map, name;
            std::uint8_t id;
        };

        /// Any kind of monster, for a rule that names one.
        inline constexpr ActorKind kAnyKind = ActorKind::Count;

        /// A monster dies. `map` 0: anywhere; `name` 0: any of that kind.
        struct KillRule
        {
            std::uint32_t map;
            ActorKind kind;
            std::uint32_t name;
            bool byPlayer;          ///< only if the player did it
            std::uint8_t id;
            std::uint8_t weapon = 0; ///< only with the player holding it (kWeapon*); 0: any
            std::uint8_t need = 0;   ///< and only with these of its flags (kAchHead, kAchClub)
        };

        /// What the player's kills count towards (as KillRule's weapon and
        /// need say).
        struct CountRule
        {
            ActorKind kind;
            std::uint8_t counter;
            std::uint8_t weapon = 0;
            std::uint8_t need = 0;
        };

        /// The player is in a place: a secret, a hidden cache. A box in the
        /// map's units, which the player's own (32 wide, 72 high) has only
        /// to touch.
        struct BoxRule
        {
            std::uint32_t map;
            std::int16_t mins[3], maxs[3];
            std::uint8_t id;
        };

        /// The player takes an item, in a map (0: any).
        struct PickRule
        {
            std::uint32_t map;
            ItemKind item;
            std::uint8_t id;
        };

        /// The player has taken both, in this sitting.
        struct PickBothRule
        {
            ItemKind first, second;
            std::uint8_t id;
        };

        /// The player dies, in a map (0: any), of a hurt with these kinds
        /// (kDmg*; 0: any).
        struct DeathRule
        {
            std::uint32_t map;
            std::uint32_t hurt;
            std::uint8_t id;
        };

        /// The player has killed one of each of these kinds (a bit each, by
        /// ActorKind), in any game: AchievementData::kinds.
        struct KindsRule
        {
            std::uint64_t kinds;
            std::uint8_t id;
        };

        /// A map is left with none of these kinds standing, and at least
        /// `least` of them dead there (all by the player, if `byPlayer`).
        struct MapClearRule
        {
            std::uint64_t kinds;
            std::uint8_t least;
            bool byPlayer;
            std::uint8_t id;
        };

        /// The way out of `left` is taken into `entered` with the one named
        /// `name` still alive in `left`.
        struct SurviveRule
        {
            std::uint32_t left, entered, name;
            std::uint8_t id;
        };

        constexpr std::uint64_t kindBit(ActorKind kind)
        {
            return std::uint64_t{1} << static_cast<int>(kind);
        }
        static_assert(static_cast<int>(ActorKind::Count) <= 64, "a kind a bit");
    } // namespace ach

    /// Earned once each of `need` is (or, in its place, `orNeed`'s, where
    /// that is not kAchNone).
    struct AllOfRule
    {
        std::uint8_t id;
        std::uint8_t need[3];
        std::uint8_t orNeed[3];
    };

    /// The most a set counts towards (AchievementData::counts).
    inline constexpr int kAchCountersMost = 8;

    /// A game's achievements: their table, the order its ACHIEVEMENTS sheet
    /// lists them in (a chapter at a time, the general ones last), and its
    /// rules. kAchNone where a set has no such one.
    struct AchSet
    {
        const AchievementInfo *infos;
        int count;
        const std::uint8_t *byChapter;    ///< every achievement once, chapter by chapter ...
        const std::uint8_t *chapterStart; ///< ... where each chapter's begin in it (and, last, the end)
        int chapterCount;
        AchList<ach::ChapterEnd> chapterEnds;
        AchList<ach::FireRule> fires;
        AchList<ach::KillRule> kills;
        AchList<ach::CountRule> counts;
        AchList<ach::BoxRule> boxes;
        AchList<ach::PickRule> picks;
        AchList<AllOfRule> allOf;
        const std::uint8_t *counterAchievement; ///< what each counter counts towards
        int counterCount;
        std::uint8_t brokenCounter; ///< what a break counts towards
        std::uint8_t soda;          ///< a soda can's health
        std::uint8_t cheater;       ///< the COMMAND line's cheats
        std::uint8_t started;       ///< the game started (the title)
        std::uint32_t liftMap;      ///< whose rules want AchContext::minesIntact; 0: none
        bool kinds;                 ///< its file keeps a kind bit set (AchievementData::kinds)
        AchList<ach::PickBothRule> pickBoth = {};
        AchList<ach::DeathRule> deaths = {};
        AchList<ach::KindsRule> kindRules = {};
        AchList<ach::MapClearRule> mapClears = {};
        std::uint8_t tripped = kAchNone;   ///< a tripmine the player laid, set off by them
        std::uint8_t unusedWeapon = 0;     ///< ach::kEndUnused's (kWeapon*); 0: none
        /// A chapter ended, begun from its start without a load, with none
        /// of `allies` dying in it (a death in a scene is not one).
        std::uint8_t cleanChapter = kAchNone;
        std::uint64_t allies = 0;
        AchList<ach::SurviveRule> survivors = {};
        std::uint8_t displaced = kAchNone; ///< the player sent away by their own displacer
        /// Its file's first four bytes: one set's is never read as another's.
        char magic[4] = {'H', 'L', 'A', 'C'};
    };
} // namespace hldata

#if HLDS_WITH(HALFLIFE)
#include "HlAchHalfLife.hpp"
#endif
#if HLDS_WITH(SHIFT)
#include "HlAchShift.hpp"
#endif
#if HLDS_WITH(OPFOR)
#include "HlAchOpfor.hpp"
#endif

namespace hldata
{
    /// The set of the game being played (in a game's own program, its own
    /// alone: the others are not built into it).
    inline const AchSet &achSet()
    {
#if HLDS_WITH(SHIFT)
        if (activeGame == kGameBlueShift)
            return kShiftAchievements;
#endif
#if HLDS_WITH(OPFOR)
        if (activeGame == kGameOpFor)
            return kOpforAchievements;
#endif
#if HLDS_WITH(HALFLIFE)
        return kHalfLifeAchievements;
#elif HLDS_WITH(SHIFT)
        return kShiftAchievements;
#elif HLDS_WITH(OPFOR)
        return kOpforAchievements;
#else
        // (A game with no set: They Hunger's.)
        static const AchSet none{};
        return none;
#endif
    }

    struct AchievementData
    {
        /// A bit for each one earned (by its id).
        std::uint32_t unlocked[3] = {};
        std::uint16_t counts[kAchCountersMost] = {};
        /// A bit for each kind of monster killed, for a set that asks for
        /// one of each (AchSet::kinds).
        std::uint32_t kinds[2] = {};
    };

    inline constexpr std::uint16_t kAchievementsVersion = 1;
    /// The most an achievements file can be (what the console reads it into).
    inline constexpr std::size_t kAchievementsMostBytes = 64;

    struct AchievementsHeader
    {
        char magic[4];
        std::uint16_t version;
        std::uint16_t payloadBytes;
        std::uint32_t crc32;
    };
    static_assert(sizeof(AchievementsHeader) == 12);

    /// What `set`'s file holds after its header: the earned bits, its own
    /// counters, and the kinds if it asks for them.
    inline constexpr std::size_t achievementsPayload(const AchSet &set)
    {
        return 3 * 4 + static_cast<std::size_t>(set.counterCount) * 2 + (set.kinds ? 2 * 4 : 0);
    }

    inline std::vector<std::uint8_t> writeAchievements(const AchievementData &data, const AchSet &set = achSet())
    {
        constexpr std::size_t flags = yas::mem | yas::binary | yas::no_header;
        yas::mem_ostream os;
        yas::binary_oarchive<yas::mem_ostream, flags> oa(os);
        AchievementData copy = data;
        for (std::uint32_t &bits : copy.unlocked)
            oa &bits;
        for (int c = 0; c < set.counterCount; ++c)
            oa &copy.counts[c];
        if (set.kinds)
        {
            for (std::uint32_t &bits : copy.kinds)
                oa &bits;
        }
        const auto buf = os.get_intrusive_buffer();

        AchievementsHeader header{};
        std::memcpy(header.magic, set.magic, sizeof(header.magic));
        header.version = kAchievementsVersion;
        header.payloadBytes = static_cast<std::uint16_t>(buf.size);
        header.crc32 = crc32(reinterpret_cast<const std::uint8_t *>(buf.data),
                             static_cast<std::uint32_t>(buf.size));
        std::vector<std::uint8_t> out(sizeof(header) + buf.size);
        std::memcpy(out.data(), &header, sizeof(header));
        std::memcpy(out.data() + sizeof(header), buf.data, buf.size);
        return out;
    }

    /// False -- leaving `out` as it was -- for anything that is not an
    /// achievements file of this version and set. Bits past the last
    /// achievement there is are dropped.
    inline bool readAchievements(const std::uint8_t *bytes, std::size_t size, AchievementData &out,
                                 const AchSet &set = achSet())
    {
        constexpr std::size_t flags = yas::mem | yas::binary | yas::no_header;
        AchievementsHeader header;
        if (size < sizeof(header))
            return false;
        std::memcpy(&header, bytes, sizeof(header));
        if (std::memcmp(header.magic, set.magic, sizeof(header.magic)) != 0 ||
            header.version != kAchievementsVersion || header.payloadBytes != size - sizeof(header) ||
            header.payloadBytes != achievementsPayload(set) ||
            crc32(bytes + sizeof(header), header.payloadBytes) != header.crc32)
            return false;
        AchievementData read;
        yas::mem_istream is(bytes + sizeof(header), header.payloadBytes);
        yas::binary_iarchive<yas::mem_istream, flags> ia(is);
        for (std::uint32_t &bits : read.unlocked)
            ia &bits;
        for (int c = 0; c < set.counterCount; ++c)
            ia &read.counts[c];
        if (set.kinds)
        {
            for (std::uint32_t &bits : read.kinds)
                ia &bits;
        }
        for (int bit = set.count; bit < 3 * 32; ++bit)
            read.unlocked[bit / 32] &= ~(1u << (bit % 32));
        out = read;
        return true;
    }

    /// What the engine knows that the rules need.
    struct AchContext
    {
        /// In the set's liftMap (Half-Life's c2a5d): every tripmine the map
        /// laid is still on its wall.
        bool minesIntact = false;
        /// The weapon the player holds (kWeapon*).
        std::uint8_t weapon = 0;
    };

    /// ... and at a way from one map into the next.
    struct AchJourney
    {
        bool hard = false;       ///< the game is on Hard
        std::uint64_t playMs = 0; ///< how long the game has been played, from NEW GAME
        /// For each of the set's MapClearRule: how many of its kinds stand
        /// in the map being left.
        std::uint8_t standing[4] = {};
        /// A bit for each of the set's SurviveRule whose one is alive in the
        /// map being left.
        std::uint8_t alive = 0;
    };
    inline constexpr int kAchMapClearsMost = 4;

    /// The names `map`'s rules listen for; how many (at most `most`).
    inline int achievementsWatched(std::uint32_t map, std::uint32_t *out, int most, const AchSet &set = achSet())
    {
        int n = 0;
        for (const ach::FireRule &rule : set.fires)
        {
            if (rule.map == map && n < most)
                out[n++] = rule.name;
        }
        return n;
    }

    class AchievementTracker
    {
    public:
        AchievementData data;

        explicit AchievementTracker(const AchSet &set = achSet()) : set_(&set) {}

        const AchSet &set() const { return *set_; }

        bool has(int id) const
        {
            return id >= 0 && id < set_->count && (data.unlocked[id / 32] >> (id % 32) & 1u) != 0;
        }
        int earned() const
        {
            int n = 0;
            for (int i = 0; i < set_->count; ++i)
                n += has(i) ? 1 : 0;
            return n;
        }
        /// How far along one that counts is (0 for the rest).
        int progress(int id) const
        {
            for (int c = 0; c < set_->counterCount; ++c)
            {
                if (set_->counterAchievement[c] == id)
                    return data.counts[c];
            }
            return 0;
        }

        /// Earn it. True if it is new: it is then waiting to be shown
        /// (next()), and the file is due to be written (unsaved).
        bool unlock(int id)
        {
            if (id < 0 || id >= set_->count || has(id))
                return false;
            data.unlocked[id / 32] |= 1u << (id % 32);
            unsaved = true;
            if (freshCount_ < kFreshMost)
                fresh_[freshCount_++] = static_cast<std::uint8_t>(id);
            for (const AllOfRule &rule : set_->allOf)
            {
                bool all = true;
                for (int k = 0; k < 3 && all; ++k)
                    all = rule.need[k] == kAchNone || has(rule.need[k]) ||
                          (rule.orNeed[k] != kAchNone && has(rule.orNeed[k]));
                if (all)
                    unlock(rule.id);
            }
            return true;
        }
        /// The next one earned and not yet shown; -1: none.
        int next()
        {
            if (freshCount_ == 0)
                return -1;
            const int id = fresh_[0];
            --freshCount_;
            for (int i = 0; i < freshCount_; ++i)
                fresh_[i] = fresh_[i + 1];
            return id;
        }

        /// `id` (from next()) could not be shown yet: it is first again.
        void showLater(int id)
        {
            if (freshCount_ >= kFreshMost)
                --freshCount_;
            for (int i = freshCount_; i > 0; --i)
                fresh_[i] = fresh_[i - 1];
            fresh_[0] = static_cast<std::uint8_t>(id);
            ++freshCount_;
        }

        /// A map is in play: come to from another (`loaded` false), or from
        /// a save or a new game (`loaded`), the game `hard` or not then. A
        /// save loaded spoils the chapter's tallies (but for Hard, which
        /// goes by the save); a new game begins them.
        void entered(bool loaded, bool newGame, bool hard)
        {
            for (int r = 0; r < kAchMapClearsMost; ++r)
                killed_[r] = killedByPlayer_[r] = 0;
            if (newGame)
                chapterBegins(hard);
            else if (loaded)
            {
                unbroken_ = false;
                hardSince_ = hard;
            }
        }

        /// The way out of `left` was taken into `entered`.
        void travelled(std::uint32_t left, std::uint32_t entered, const AchJourney &journey = {})
        {
            int r = 0;
            for (const ach::MapClearRule &rule : set_->mapClears)
            {
                if (r < kAchMapClearsMost && journey.standing[r] == 0 && killed_[r] >= rule.least &&
                    (!rule.byPlayer || killedByPlayer_[r] == killed_[r]))
                    unlock(rule.id);
                ++r;
            }
            r = 0;
            for (const ach::SurviveRule &rule : set_->survivors)
            {
                if (rule.left == left && rule.entered == entered && r < 8 && (journey.alive >> r & 1u))
                    unlock(rule.id);
                ++r;
            }
            bool ended = false;
            for (const ach::ChapterEnd &end : set_->chapterEnds)
            {
                if (end.left != left || end.entered != entered)
                    continue;
                ended = ended || !(end.flags & ach::kEndWay);
                if ((end.flags & ach::kEndHard) && !(hardSince_ && journey.hard))
                    continue;
                if ((end.flags & ach::kEndUnused) && !(unbroken_ && !weaponUsed_))
                    continue;
                if (end.minutes != 0 && journey.playMs > std::uint64_t{end.minutes} * 60000)
                    continue;
                unlock(end.id);
            }
            if (!ended)
                return;
            if (unbroken_ && clean_)
                unlock(set_->cleanChapter);
            chapterBegins(journey.hard);
        }

        /// The player used `weapon` (kWeapon*): swung or fired it.
        void used(int weapon)
        {
            if (weapon != 0 && weapon == set_->unusedWeapon)
                weaponUsed_ = true;
        }

        /// The player died in `map`, of a hurt of these kinds (kDmg*).
        void died(std::uint32_t map, std::uint32_t hurt)
        {
            for (const ach::DeathRule &rule : set_->deaths)
            {
                if ((rule.map == 0 || rule.map == map) && (rule.hurt == 0 || (hurt & rule.hurt) != 0))
                    unlock(rule.id);
            }
        }

        /// What happened in `map` this frame.
        void apply(std::uint32_t map, const AchEvents &events, const AchContext &context)
        {
            for (int i = 0; i < events.count; ++i)
            {
                const AchEvent &e = events.list[i];
                switch (e.type)
                {
                case AchEventType::Fired:
                    for (const ach::FireRule &rule : set_->fires)
                    {
                        if (rule.map == map && rule.name == e.hash && (map != set_->liftMap || context.minesIntact))
                            unlock(rule.id);
                    }
                    break;
                case AchEventType::Killed:
                {
                    const bool byPlayer = (e.flags & kAchByPlayer) != 0;
                    // (By what the player holds as it dies, and how it was
                    // hit.)
                    auto how = [&](std::uint8_t weapon, std::uint8_t need)
                    { return (weapon == 0 || weapon == context.weapon) && (e.flags & need) == need; };
                    auto kindIs = [&](ActorKind kind)
                    { return kind == ach::kAnyKind || static_cast<std::uint8_t>(kind) == e.kind; };
                    for (const ach::KillRule &rule : set_->kills)
                    {
                        if (kindIs(rule.kind) && (rule.map == 0 || rule.map == map) &&
                            (rule.name == 0 || rule.name == e.hash) && (byPlayer || !rule.byPlayer) &&
                            (!rule.byPlayer || how(rule.weapon, rule.need)))
                            unlock(rule.id);
                    }
                    for (const ach::CountRule &rule : set_->counts)
                    {
                        if (byPlayer && kindIs(rule.kind) && how(rule.weapon, rule.need))
                            count(rule.counter);
                    }
                    if (e.kind >= 64)
                        break;
                    const std::uint64_t bit = std::uint64_t{1} << e.kind;
                    if (set_->allies & bit)
                        clean_ = false;
                    int r = 0;
                    for (const ach::MapClearRule &rule : set_->mapClears)
                    {
                        if (r < kAchMapClearsMost && (rule.kinds & bit))
                        {
                            killed_[r] = static_cast<std::uint8_t>(killed_[r] < 255 ? killed_[r] + 1 : 255);
                            if (byPlayer)
                                killedByPlayer_[r] = static_cast<std::uint8_t>(
                                    killedByPlayer_[r] < 255 ? killedByPlayer_[r] + 1 : 255);
                        }
                        ++r;
                    }
                    if (byPlayer && set_->kinds)
                    {
                        const bool fresh = (data.kinds[e.kind / 32] >> (e.kind % 32) & 1u) == 0;
                        data.kinds[e.kind / 32] |= 1u << (e.kind % 32);
                        counted = counted || fresh;
                        const std::uint64_t have = data.kinds[0] | std::uint64_t{data.kinds[1]} << 32;
                        for (const ach::KindsRule &rule : set_->kindRules)
                        {
                            if ((have & rule.kinds) == rule.kinds)
                                unlock(rule.id);
                        }
                    }
                    break;
                }
                case AchEventType::Broke:
                    if (set_->brokenCounter != kAchNone)
                        count(set_->brokenCounter);
                    break;
                case AchEventType::Soda:
                    if (set_->soda != kAchNone)
                        unlock(set_->soda);
                    break;
                case AchEventType::Picked:
                    for (const ach::PickRule &rule : set_->picks)
                    {
                        if ((rule.map == 0 || rule.map == map) && static_cast<std::uint8_t>(rule.item) == e.kind)
                            unlock(rule.id);
                    }
                    if (e.kind < 64)
                        picked_ |= std::uint64_t{1} << e.kind;
                    for (const ach::PickBothRule &rule : set_->pickBoth)
                    {
                        const std::uint64_t both = std::uint64_t{1} << static_cast<int>(rule.first) |
                                                   std::uint64_t{1} << static_cast<int>(rule.second);
                        if ((picked_ & both) == both)
                            unlock(rule.id);
                    }
                    break;
                case AchEventType::Tripped:
                    unlock(set_->tripped);
                    break;
                case AchEventType::Used:
                    used(e.kind);
                    break;
                case AchEventType::Displaced:
                    unlock(set_->displaced);
                    break;
                }
            }
        }

        /// Where the player stands in `map` (their origin, the middle of
        /// them).
        void standing(std::uint32_t map, const fx origin[3])
        {
            static constexpr int kHalf[3] = {16, 16, 36};
            for (const ach::BoxRule &rule : set_->boxes)
            {
                if (rule.map != map || has(rule.id))
                    continue;
                bool inside = true;
                for (int k = 0; k < 3 && inside; ++k)
                {
                    inside = origin[k] + fxFromInt(kHalf[k]) >= fxFromInt(rule.mins[k]) &&
                             origin[k] - fxFromInt(kHalf[k]) <= fxFromInt(rule.maxs[k]);
                }
                if (inside)
                    unlock(rule.id);
            }
        }

        /// True while a count has moved since the file was last written
        /// (unsaved, for an achievement earned, is more urgent).
        bool counted = false;
        bool unsaved = false;

    private:
        /// A chapter begins: what is tallied over one starts again.
        void chapterBegins(bool hard)
        {
            unbroken_ = clean_ = true;
            weaponUsed_ = false;
            hardSince_ = hard;
        }

        void count(int counter)
        {
            if (counter < 0 || counter >= set_->counterCount)
                return;
            std::uint16_t &n = data.counts[counter];
            if (n < 0xFFFF)
                ++n;
            counted = true;
            const int id = set_->counterAchievement[counter];
            if (n >= set_->infos[id].goal)
                unlock(id);
        }

        const AchSet *set_;
        // In this sitting: the chapter's tallies (a load spoils them), the
        // map's kills, the items taken.
        bool unbroken_ = false;  ///< the chapter played from its start, no save loaded since
        bool clean_ = false;     ///< none of the set's allies has died in it
        bool weaponUsed_ = false; ///< the set's unusedWeapon has been
        bool hardSince_ = false; ///< on Hard since it began (or the save loaded was)
        std::uint8_t killed_[kAchMapClearsMost] = {};
        std::uint8_t killedByPlayer_[kAchMapClearsMost] = {};
        std::uint64_t picked_ = 0;
        static constexpr int kFreshMost = 8;
        std::uint8_t fresh_[kFreshMost] = {};
        int freshCount_ = 0;
    };
} // namespace hldata
