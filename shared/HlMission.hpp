#pragma once

// A mission of Decay's as its host keeps it for the other player: the map as
// it stands (an ordinary save's bytes, HlSave.hpp), and that player -- where
// they are, how they are and what they carry. What a partner whose link was
// lost comes back to, whole.

#include <cstdint>
#include <cstring>
#include <vector>

#include "HlLevel.hpp"
#include "HlPlayerMove.hpp"

#if HLDS_WITH(DECAY)
namespace hldata
{
    /// What the partner carries, as words: their console tells the host, a
    /// group of them in an event (NetEventType::CoopCarry), those that change.
    struct CoopCarry
    {
        static constexpr int kGroup = 6, kGroups = 4, kWords = kGroup * kGroups;
        std::int16_t words[kWords] = {};
    };
    static_assert(sizeof(CoopCarry) == 48);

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
    inline CoopCarry coopCarryOf(const PlayerState &player, bool lampOn, std::int32_t lampCharge)
    {
        CoopCarry carry;
        Inventory inv = player.inv;
        Arsenal arsenal = player.arsenal != nullptr ? *player.arsenal : Arsenal();
        int n = 0;
        carry.words[n++] = static_cast<std::int16_t>(inv.have | inv.current << 8);
        carry.words[n++] = static_cast<std::int16_t>(arsenal.have);
        carry.words[n++] = static_cast<std::int16_t>((lampCharge < 0 ? 0 : lampCharge > 100000 ? 100000 : lampCharge) / 8 * 2 | (lampOn ? 1 : 0));
        detail::coopCarryWords(inv, arsenal, [&](std::int16_t &field) { carry.words[n++] = field; });
        return carry;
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
        const int lamp = static_cast<std::uint16_t>(carry.words[n++]);
        lampOn = (lamp & 1) != 0;
        lampCharge = (lamp >> 1) * 8;
        detail::coopCarryWords(player.inv, arsenal, [&](std::int16_t &field) {
            const std::int16_t held = carry.words[n++];
            field = held < 0 ? std::int16_t(0) : held;
        });
    }

    inline constexpr char kMissionMagic[4] = {'H', 'L', 'D', 'M'};
    inline constexpr std::uint16_t kMissionVersion = 1;
    /// What the mission starts with; the save's bytes follow it.
    struct MissionHead
    {
        char magic[4] = {'H', 'L', 'D', 'M'};
        std::uint16_t version = kMissionVersion;
        std::uint8_t ducked = 0;
        std::uint8_t carried = 0;  ///< what they carry is known (else: what the map gives whoever comes in)
        std::uint32_t secret = 0;  ///< whose mission it is: the host's, told the partner alone
        std::uint32_t level = 0;   ///< the cooked map's crc32
        std::uint32_t digest = 0;  ///< of the map's state, as it is laid (missionDigest)
        std::uint32_t bytes = 0;   ///< of the save
        std::int32_t origin[3] = {0, 0, 0}, velocity[3] = {0, 0, 0};
        std::uint16_t yaw = 0;
        std::int16_t pitch = 0;
        std::int16_t health = 0, armor = 0;
        CoopCarry carry;
        std::uint32_t crc = 0;     ///< of all this before it, and of the save
    };
    static_assert(sizeof(MissionHead) == 108);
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
        if (head.carried != 0)
            coopCarryPut(head.carry, player, lampOn, lampCharge);
        player.inv.armor = head.armor;
        return head.carried != 0;
    }
} // namespace hldata
#endif
