#pragma once

// All that a guest's card has of the hosts that sent it the game, looked over
// with no key (HlDlCache.hpp's heads): whose, how much, when each host was
// last seen. For its page, where the player lets go of what they will; and
// for what goes by itself: what a cut transfer left, what a host not seen
// for a month sent, and the oldest when there is no room for more.
//
// The card is DlStore's, with one more:
//
//    void removeFolder(const char *path);  // if it is empty
//
// (`each` gives folders too, by name.) std-only, no heap: the host tests run
// it.

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "HlDlStore.hpp"

namespace hldata
{
    /// What is there of a host's. (`sets`: Good ones' heads; of a later
    /// version's, only that it is there is known.)
    struct DlShelfHost
    {
        std::uint8_t id[kDlIdBytes] = {};
        DlSetHead sets[kDlContents];
        std::uint8_t there = 0; ///< a bit a content
        std::uint8_t later = 0; ///< ... of a later version's

        HL_DL_CODE bool is(const std::uint8_t *other) const { return other != nullptr && std::memcmp(id, other, kDlIdBytes) == 0; }
        HL_DL_CODE std::uint32_t bytes(std::uint8_t contents = kDlContentsMask) const
        {
            std::uint32_t all = 0;
            for (int c = 0; c < kDlContents; ++c)
                all += (there & contents & ~later) >> c & 1 ? sets[c].bytes : 0;
            return all;
        }
        /// When it was last seen: by what it was seen for last.
        HL_DL_CODE std::uint32_t day() const
        {
            std::uint32_t last = 0;
            for (int c = 0; c < kDlContents; ++c)
            {
                if (((there & ~later) >> c & 1) != 0 && sets[c].day > last)
                    last = sets[c].day;
            }
            return last;
        }
        /// What goes with `contents`: what the maps share too, when none of
        /// its maps are left.
        HL_DL_CODE std::uint8_t with(std::uint8_t contents) const
        {
            contents &= there;
            const bool none = (there & ~contents & ~(1u << kDlCommon)) == 0;
            return static_cast<std::uint8_t>(contents | (none ? there & 1u << kDlCommon : 0));
        }
    };

    struct DlShelf
    {
        static constexpr int kMost = 12; ///< (more hosts than that: seen once there are fewer)
        DlShelfHost hosts[kMost];
        int count = 0;

        /// `room`: kDlSetMost bytes, for a list to be read into.
        template <class Card>
        HL_DL_CODE void read(Card &card, std::uint8_t *room)
        {
            count = 0;
            card.each(kDlFolder,
                      [this](const char *name)
                      {
                          if (hostOf(name, hosts[count].id))
                              ++count;
                          return count < kMost;
                      });
            for (int n = 0; n < count; ++n)
                readHost(card, hosts[n], room);
        }

        /// What goes by itself: files cut short; hosts not seen for a month;
        /// folders with nothing in them. `mine`: the host that is there now,
        /// whose folder is not touched (DlStore has it).
        template <class Card>
        HL_DL_CODE void clean(Card &card, std::uint32_t today, const std::uint8_t *mine)
        {
            for (int n = count - 1; n >= 0; --n)
            {
                DlShelfHost &host = hosts[n];
                if (host.is(mine))
                    continue;
                const DlSetHead *lists[kDlContents];
                for (int c = 0; c < kDlContents; ++c)
                    lists[c] = (host.there >> c & 1) != 0 ? &host.sets[c] : nullptr;
                detail::DlStorePath folder;
                folderOf(host, folder);
                detail::dlStraysGo(card, folder, lists);
                DlSetHead seen;
                seen.day = host.day();
                const bool stale = host.later == 0 && dlStale(seen, today);
                if (stale || host.there == 0)
                    forget(card, n, host.there, mine);
            }
        }

        /// Contents of the n-th host's let go of; the last of them, its
        /// folder and its place here too. (Not `mine`'s folder: more may come.)
        template <class Card>
        HL_DL_CODE void forget(Card &card, int n, std::uint8_t contents, const std::uint8_t *mine)
        {
            if (n < 0 || n >= count)
                return;
            DlShelfHost &host = hosts[n];
            contents = host.with(contents);
            detail::DlStorePath folder;
            folderOf(host, folder);
            for (int c = 0; c < kDlContents; ++c)
            {
                if ((contents >> c & 1) != 0)
                    detail::dlSetGoes(card, folder, static_cast<DlContent>(c), host.sets[c].held);
            }
            host.there = static_cast<std::uint8_t>(host.there & ~contents);
            host.later = static_cast<std::uint8_t>(host.later & ~contents);
            if (host.there != 0)
                return;
            if (!host.is(mine))
                card.removeFolder(folder);
            for (int next = n + 1; next < count; ++next)
                hosts[next - 1] = hosts[next];
            --count;
        }

        /// What the hosts but `mine` have there, of `contents`.
        HL_DL_CODE std::uint32_t others(const std::uint8_t *mine, std::uint8_t contents = kDlContentsMask) const
        {
            std::uint32_t all = 0;
            for (int n = 0; n < count; ++n)
                all += hosts[n].is(mine) ? 0 : hosts[n].bytes(contents);
            return all;
        }
        /// The host to let go of next to make room for `need` bytes on a card
        /// with `free` (dlRoomFrom's); -1: none, or none of any use.
        HL_DL_CODE int roomFrom(std::uint64_t need, std::uint64_t free, const std::uint8_t *mine) const
        {
            DlSetHead whole[kMost];
            std::uint32_t keep = 0;
            for (int n = 0; n < count; ++n)
            {
                whole[n].bytes = hosts[n].bytes();
                whole[n].day = hosts[n].day();
                keep |= hosts[n].is(mine) || hosts[n].later != 0 ? 1u << n : 0;
            }
            return dlRoomFrom(whole, count, need, free, keep);
        }

    private:
        /// A folder of a host's, by its name (dlFolderName's).
        HL_DL_CODE static bool hostOf(const char *name, std::uint8_t (&id)[kDlIdBytes])
        {
            if (std::strlen(name) != 2 * kDlIdBytes)
                return false;
            for (int n = 0; n < kDlIdBytes; ++n)
            {
                int whole = 0;
                for (int k = 0; k < 2; ++k)
                {
                    const char c = name[2 * n + k];
                    const int digit = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
                    if (digit < 0)
                        return false;
                    whole = whole * 16 + digit;
                }
                id[n] = static_cast<std::uint8_t>(whole);
            }
            return true;
        }
        HL_DL_CODE static void folderOf(const DlShelfHost &host, detail::DlStorePath &out)
        {
            char name[kDlNameMost];
            dlFolderName(host.id, name);
            std::snprintf(out, sizeof(out), "%s/%s", kDlFolder, name);
        }
        template <class Card>
        HL_DL_CODE static void readHost(Card &card, DlShelfHost &host, std::uint8_t *room)
        {
            detail::DlStorePath folder, path;
            folderOf(host, folder);
            host.there = host.later = 0;
            for (int c = 0; c < kDlContents; ++c)
            {
                DlSetHead heads[2];
                DlRead read[2];
                for (int which = 0; which < 2; ++which)
                {
                    char name[kDlNameMost];
                    dlSetName(static_cast<DlContent>(c), which, name);
                    const int size = card.read(detail::dlIn(folder, name, path), room, kDlSetMost);
                    read[which] = size < 0 ? DlRead::Damaged : dlSetHeadRead(room, size, heads[which]);
                }
                const int good = dlNewer(read[0], heads[0], read[1], heads[1]);
                const int later = read[0] == DlRead::Newer ? 0 : read[1] == DlRead::Newer ? 1 : -1;
                host.sets[c] = good >= 0 ? heads[good] : later >= 0 ? heads[later] : DlSetHead();
                host.sets[c].content = static_cast<DlContent>(c);
                if (host.sets[c].held != 0)
                    host.there = static_cast<std::uint8_t>(host.there | 1u << c);
                if (good < 0 && later >= 0)
                    host.later = static_cast<std::uint8_t>(host.later | 1u << c);
            }
        }
    };
} // namespace hldata
