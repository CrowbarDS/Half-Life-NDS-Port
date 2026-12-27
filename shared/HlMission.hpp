#pragma once

// A mission of Decay's as its host keeps it for the other player: the map as
// it stands (an ordinary save's bytes, HlSave.hpp), and that player -- where
// they are, how they are and what they carry. What a partner whose link was
// lost comes back to, whole; and, kept on both consoles' cards, what the two
// go back to when the mission is lost (its checkpoints).

#include <cstdint>
#include <cstring>
#include <vector>

#include "HlLevel.hpp"
#include "HlMissionGrade.hpp"
#include "HlPlayerMove.hpp"

#if HLDS_WITH(DECAY)
namespace hldata
{
    /// What the partner carries, as words: their console tells the host, a
    /// group of them in an event (NetEventType::CoopCarry), those that change.
    struct CoopCarry
    {
        static constexpr int kGroup = 6, kGroups = 5, kWords = kGroup * kGroups;
        static constexpr int kOwn = 22;   ///< Decay's own weapons (Arsenal::haveOf)
        static constexpr int kTally = 24; ///< where the last of them are: what they have done (MissionTally)
        std::int16_t words[kWords] = {};
    };
    static_assert(sizeof(CoopCarry) == 60);

    namespace detail
    {
        /// Each of them in turn, either way: `word` is handed the place and
        /// gives the field.
        template <class Word>
        void coopCarryWords(Inventory &inv, Arsenal &arsenal, Word &&word)
        {
            word(inv.clipGlock), word(inv.clipShotgun), word(inv.ammo9mm), word(inv.ammoBuck), word(inv.grenades);
            word(inv.clipMp5), word(inv.clipPython), word(inv.ammo357), word(inv.ammoAr);
            word(arsenal.boltsClip), word(arsenal.bolts), word(arsenal.satchels), word(arsenal.tripmines);
            word(arsenal.snarks), word(arsenal.rockets), word(arsenal.uranium), word(arsenal.hornets);
            word(arsenal.antidotes), word(arsenal.securityCards);
        }
    } // namespace detail

    /// (`lampCharge`: 0..100000.)
    inline CoopCarry coopCarryOf(const PlayerState &player, bool lampOn, std::int32_t lampCharge, const MissionTally &did = MissionTally())
    {
        CoopCarry carry;
        Inventory inv = player.inv;
        Arsenal arsenal = player.arsenal != nullptr ? *player.arsenal : Arsenal();
        int n = 0;
        carry.words[n++] = static_cast<std::int16_t>(inv.have | inv.current << 8);
        carry.words[n++] = static_cast<std::int16_t>(arsenal.have);
        carry.words[n++] = static_cast<std::int16_t>((lampCharge < 0 ? 0 : lampCharge > 100000 ? 100000 : lampCharge) / 8 * 2 | (lampOn ? 1 : 0));
        detail::coopCarryWords(inv, arsenal, [&](std::int16_t &field) { carry.words[n++] = field; });
        static_assert(3 + 19 == CoopCarry::kOwn && CoopCarry::kTally + 3 <= CoopCarry::kWords);
        carry.words[CoopCarry::kOwn] = static_cast<std::int16_t>(arsenal.haveOf);
        carry.words[CoopCarry::kTally] = static_cast<std::int16_t>(did.damage);
        carry.words[CoopCarry::kTally + 1] = static_cast<std::int16_t>(did.shots);
        carry.words[CoopCarry::kTally + 2] = static_cast<std::int16_t>(did.hits);
        return carry;
    }
    inline MissionTally coopCarryTally(const CoopCarry &carry)
    {
        const std::int16_t *at = carry.words + CoopCarry::kTally;
        const auto word = [](std::int16_t v) { return static_cast<std::uint16_t>(v < 0 ? 0 : v); };
        return MissionTally{word(at[0]), word(at[1]), word(at[2])};
    }
    inline void coopCarryPut(const CoopCarry &carry, PlayerState &player, bool &lampOn, std::int32_t &lampCharge)
    {
        int n = 0;
        const int hands = static_cast<std::uint16_t>(carry.words[n++]);
        player.inv.have = static_cast<std::uint8_t>(hands & 0xFF);
        player.inv.current = static_cast<std::uint8_t>((hands >> 8) < kWeaponCount ? hands >> 8 : kWeaponNone);
        Arsenal none;
        Arsenal &arsenal = player.arsenal != nullptr ? *player.arsenal : none;
        arsenal = Arsenal();
        arsenal.have = static_cast<std::uint16_t>(static_cast<std::uint16_t>(carry.words[n++]) & kArsenalKept);
        arsenal.haveOf = static_cast<std::uint16_t>(static_cast<std::uint16_t>(carry.words[CoopCarry::kOwn]) & kArsenalOfWeapons);
        const int lamp = static_cast<std::uint16_t>(carry.words[n++]);
        lampOn = (lamp & 1) != 0;
        lampCharge = (lamp >> 1) * 8;
        detail::coopCarryWords(player.inv, arsenal, [&](std::int16_t &field) {
            const std::int16_t held = carry.words[n++];
            field = held < 0 ? std::int16_t(0) : held;
        });
    }

    inline constexpr char kMissionMagic[4] = {'H', 'L', 'D', 'M'};
    inline constexpr std::uint16_t kMissionVersion = 4;
    /// MissionHead::carried: what the partner carries is known (else: what
    /// the map gives whoever comes in); and the host played Colette.
    inline constexpr std::uint8_t kMissionCarried = 1, kMissionSwapped = 2;
    /// What the mission starts with; the save's bytes follow it.
    struct MissionHead
    {
        char magic[4] = {'H', 'L', 'D', 'M'};
        std::uint16_t version = kMissionVersion;
        std::uint8_t ducked = 0;
        std::uint8_t carried = 0;  ///< kMissionCarried, kMissionSwapped
        std::uint32_t secret = 0;  ///< whose mission it is: the host's, told the partner alone
        std::uint32_t map = 0;     ///< its map's name (nameHash)
        std::uint32_t level = 0;   ///< the cooked map's crc32
        std::uint32_t digest = 0;  ///< of the map's state, as it is laid (missionDigest)
        std::uint32_t bytes = 0;   ///< of the save
        std::int32_t origin[3] = {0, 0, 0}, velocity[3] = {0, 0, 0};
        std::uint16_t yaw = 0;
        std::int16_t pitch = 0;
        std::int16_t health = 0, armor = 0;
        std::int16_t number = 0;   ///< it is the mission's so-many-th, 1 the first
        std::uint16_t kills[2] = {0, 0}; ///< of the two
        MissionTally host;         ///< what the host's player had done (the partner's: in what they carry)
        std::uint32_t made = 0;    ///< when, by the clock of the console it was made on (0: not known)
        CoopCarry carry;
        std::uint32_t crc = 0;     ///< of all this before it, and of the save
    };
    static_assert(sizeof(MissionHead) == 140);
    /// More than any of them is: one that says so is not one.
    inline constexpr std::uint32_t kMissionMost = 512 * 1024;

    namespace detail
    {
        inline std::uint32_t missionCrc(const MissionHead &head, const std::uint8_t *save)
        {
            std::uint8_t bytes[sizeof(MissionHead) - 4];
            std::memcpy(bytes, &head, sizeof(bytes));
            return crc32Finish(crc32Update(crc32Update(kCrcStart, bytes, sizeof(bytes)), save, head.bytes));
        }
    } // namespace detail

    /// The head finished, for the save that will follow it.
    inline void missionSeal(MissionHead &head, const std::vector<std::uint8_t> &save)
    {
        head.bytes = static_cast<std::uint32_t>(save.size());
        head.crc = detail::missionCrc(head, save.data());
    }
    /// Whether these bytes are a whole one; its head, and its save after it.
    inline bool missionRead(const std::uint8_t *bytes, std::size_t size, MissionHead &head)
    {
        if (bytes == nullptr || size < sizeof(MissionHead) || size > kMissionMost)
            return false;
        MissionHead read;
        std::memcpy(&read, bytes, sizeof(read));
        if (std::memcmp(read.magic, kMissionMagic, sizeof(read.magic)) != 0 || read.version != kMissionVersion ||
            read.bytes != size - sizeof(read) || detail::missionCrc(read, bytes + sizeof(read)) != read.crc)
            return false;
        head = read;
        return true;
    }

    // ------------------------------------------------------- checkpoints
    //
    // Two files on each console's card, written in turn: a console switched
    // off in the middle of one still has the other. Each is this, and then
    // the mission as above, which knows itself whether it is whole.

    inline constexpr const char *kMissionFiles[2] = {"mission.0", "mission.1"};
    struct MissionFile
    {
        char magic[4] = {'H', 'L', 'D', 'C'};
        std::uint32_t stamp = 0; ///< goes up with each one this card is given: the highest is the latest
        std::uint32_t check = 0; ///< the stamp's other half: it is what was written
    };
    static_assert(sizeof(MissionFile) == 12);
    inline MissionFile missionFile(std::uint32_t stamp)
    {
        MissionFile file;
        file.stamp = stamp;
        file.check = ~stamp;
        return file;
    }

    /// What a card has of them, by their beginnings.
    struct MissionSlots
    {
        struct One
        {
            bool good = false;
            std::uint32_t stamp = 0, secret = 0, map = 0, made = 0;
            std::int16_t number = 0;
            bool swapped = false; ///< its host played Colette
        };
        One one[2];
        int at = -1; ///< the one the mission goes on from: written last, or gone back to (-1: neither yet)

        /// As the first bytes of file `n` say (`size`: how many there are).
        void read(int n, const std::uint8_t *bytes, std::size_t size)
        {
            one[n] = One();
            MissionFile file;
            MissionHead head;
            if (size < sizeof(file) + sizeof(head))
                return;
            std::memcpy(&file, bytes, sizeof(file));
            std::memcpy(&head, bytes + sizeof(file), sizeof(head));
            const MissionFile right = missionFile(file.stamp);
            if (std::memcmp(&file, &right, sizeof(file)) != 0 || std::memcmp(head.magic, kMissionMagic, 4) != 0 ||
                head.version != kMissionVersion)
                return;
            one[n] = One{true, file.stamp, head.secret, head.map, head.made, head.number, (head.carried & kMissionSwapped) != 0};
        }
        /// Where the next goes: never over the one gone on from.
        int next() const
        {
            if (at >= 0)
                return 1 - at;
            return !one[0].good ? 0 : !one[1].good ? 1 : one[0].stamp < one[1].stamp ? 0 : 1;
        }
        std::uint32_t stamp() const
        {
            std::uint32_t most = 0;
            for (const One &o : one)
                most = o.good && o.stamp > most ? o.stamp : most;
            return most + 1;
        }
        void wrote(int n, const MissionHead &head, std::uint32_t stamp)
        {
            one[n] = One{true, stamp, head.secret, head.map, head.made, head.number, (head.carried & kMissionSwapped) != 0};
            at = n;
        }
        /// The one this card was given last, of whatever mission, or -1.
        int latest() const
        {
            return one[0].good && (!one[1].good || one[0].stamp > one[1].stamp) ? 0 : one[1].good ? 1 : -1;
        }
        /// Mission `secret`'s made at `made`, or -1.
        int madeAt(std::uint32_t secret, std::uint32_t made) const
        {
            for (int n = 0; n < 2; ++n)
                if (one[n].good && one[n].secret == secret && one[n].made == made)
                    return n;
            return -1;
        }
        /// It was not written after all.
        void failed(int n)
        {
            one[n] = One();
            if (at == n)
                at = one[1 - n].good ? 1 - n : -1;
        }
        /// The mission's `number`-th, or -1. (Both may say so, the mission
        /// having gone back and on again: the later is meant.)
        int find(std::uint32_t secret, int number) const
        {
            int found = -1;
            for (int n = 0; n < 2; ++n)
                if (one[n].good && one[n].secret == secret && one[n].number == number && (found < 0 || one[n].stamp > one[found].stamp))
                    found = n;
            return found;
        }
        /// The one a lost mission goes back to, or -1: the last; `before`:
        /// the one before it.
        int back(std::uint32_t secret, bool before) const
        {
            int last = -1;
            for (int n = 0; n < 2; ++n)
                if (one[n].good && one[n].secret == secret && (last < 0 || one[n].stamp > one[last].stamp))
                    last = n;
            if (at >= 0 && one[at].good && one[at].secret == secret)
                last = at;
            if (!before || last < 0)
                return last;
            const One &other = one[1 - last];
            return other.good && other.secret == secret && other.number < one[last].number ? 1 - last : -1;
        }
    };

    // In the lobby, before a mission: what it may go on from. The latest on
    // the host's own card; or on the partner's, if that was made after it
    // (the two were made by whichever console hosted them).

    inline constexpr std::uint32_t kMissionUpFile = 0x4D495353u; ///< (HlDemoSave.hpp's `what`) one the partner sends
    struct MissionOffer
    {
        bool on = false;
        std::uint32_t secret = 0, map = 0, made = 0;
        bool swapped = false;
    };
    inline bool missionNewer(const MissionSlots &mine, const MissionOffer &theirs)
    {
        if (!theirs.on)
            return false;
        const int last = mine.latest();
        return last < 0 || (theirs.made > mine.one[last].made && mine.madeAt(theirs.secret, theirs.made) < 0);
    }

    /// The partner put in the map as the host had them. False if what they
    /// carried is not known: they are placed, and are to be equipped.
    inline bool missionPlace(const MissionHead &head, PlayerState &player, bool &lampOn, std::int32_t &lampCharge)
    {
        Arsenal *const arsenal = player.arsenal;
        const Cheats *const cheats = player.cheats;
        player = PlayerState();
        player.arsenal = arsenal;
        player.cheats = cheats;
        for (int k = 0; k < 3; ++k)
        {
            player.origin[k] = head.origin[k];
            player.velocity[k] = head.velocity[k];
        }
        player.ducked = head.ducked != 0;
        player.viewHeight = player.ducked ? kDuckViewHeight : kViewHeight;
        player.health = head.health;
        const bool known = (head.carried & kMissionCarried) != 0;
        if (known)
            coopCarryPut(head.carry, player, lampOn, lampCharge);
        player.inv.armor = head.armor;
        return known;
    }
} // namespace hldata
#endif
