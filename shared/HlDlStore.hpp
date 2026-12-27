#pragma once

// A guest's files on its card (HlDlCache.hpp), kept: a host's folder opened
// with the keys it sent, what was cut short let go of, and a file put there
// as it comes (HlDlSend.hpp's DlTaking), in its list once it is whole.
//
// The card is `Card`, the caller's (paths from the card's root, no drive):
//
//    int read(const char *path, std::uint8_t *to, int most);  // its length; -1: none, or too long
//    bool write(const char *path, const std::uint8_t *from, int size);  // whole, over what was there
//    void remove(const char *path);
//    void folder(const char *path);                           // made, if it is not there
//    bool create(const char *path);                           // the file being taken: one at a time
//    bool append(const std::uint8_t *from, std::uint32_t size);
//    bool close();                                            // all of it on the card
//    bool again(const char *path);                            // the file just closed, to be read back: one at a time
//    bool back(std::uint8_t *to, std::uint32_t size);         // its next bytes
//    void backDone();
//    template <class Name> void each(const char *folder, Name &&name);  // name(const char *): false to stop
//
// The order it is done in is what makes it safe to be switched off at any
// moment: the file, then the list that has it, then the file it takes the
// place of let go of.
//
// A file is read back before it is in the list: what the radio brought is
// known to be right, but not that the card has kept it so, and a map with a
// wrong block in it would fail each time it is played.
//
// std-only, no heap: the host tests run it, on a card cut off at any byte.

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "HlDlSend.hpp"

namespace hldata
{
    namespace detail
    {
        inline constexpr int kDlStorePath = 64;
        using DlStorePath = char[kDlStorePath];

        /// `name` in a host's folder.
        HL_DL_CODE inline const char *dlIn(const char *folder, const char *name, DlStorePath &out)
        {
            std::snprintf(out, sizeof(out), "%.40s/%.20s", folder, name);
            return out;
        }

        /// A set let go of: its lists first, so that nothing says its files
        /// are whole when some are gone. `held`: a bit a file there may be.
        template <class Card>
        HL_DL_CODE void dlSetGoes(Card &card, const char *folder, DlContent content, std::uint64_t held)
        {
            DlStorePath path;
            char name[kDlNameMost];
            for (int which = 0; which < 2; ++which)
            {
                dlSetName(content, which, name);
                card.remove(dlIn(folder, name, path));
            }
            for (int n = 0; n < kDlFilesMost; ++n)
            {
                if ((held >> n & 1) == 0)
                    continue;
                dlFileName(content, n, name);
                card.remove(dlIn(folder, name, path));
            }
        }

        /// What was cut short, let go of: one at a time, as a folder is not
        /// to be changed while it is gone through.
        template <class Card>
        HL_DL_CODE void dlStraysGo(Card &card, const char *folder, const DlSetHead *const (&lists)[kDlContents])
        {
            for (int n = 0; n < kDlContents * kDlFilesMost; ++n)
            {
                char found[kDlNameMost] = {};
                card.each(folder,
                          [&](const char *name)
                          {
                              if (!dlStrayFile(name, lists))
                                  return true;
                              // (One of ours: no longer than there is room for.)
                              std::memcpy(found, name, std::strlen(name) + 1);
                              return false;
                          });
                if (found[0] == 0)
                    return;
                DlStorePath path;
                card.remove(dlIn(folder, found, path));
            }
        }
    } // namespace detail

    template <class Card>
    struct DlStore
    {
        enum class Have : std::uint8_t
        {
            Closed,   ///< its key was not sent
            Open,     ///< `sets` has it (nothing in it, maybe)
            WrongKey, ///< files another key was used for: forget() them first
            Newer,    ///< a later version's: not to be used, nor written over
        };

        Card *card = nullptr;
        DlGuestKeys keys;
        DlSet sets[kDlContents];
        Have have[kDlContents] = {};
        std::int8_t half[kDlContents] = {}; ///< which of its two lists is the later; -1: none
        DlNonces nonces;
        std::uint32_t today = 0;
        std::uint8_t list[kDlSetMost];
        // The file being taken.
        DlTaking taking;
        std::uint8_t *room = nullptr; ///< DlTaking::kRoom bytes, the caller's
        DlOffered offered;
        int index = -1, slot = -1;
        // ... and read back, once all of it is written.
        static constexpr int kChecks = 3; ///< a card that gets it wrong as often will not take it
        bool checking = false;
        std::uint8_t wrongs = 0; ///< times the card has had it wrong
        std::uint32_t checked = 0, checkSum = 0;

        /// The folder of the host whose keys these are, and the contents it
        /// sent keys for (a bit each). False: no chance to make nonces of.
        HL_DL_CODE bool open(Card &on, const DlGuestKeys &sent, std::uint8_t contents, std::uint32_t day, DlRandom &random,
                             std::uint8_t *into)
        {
            card = &on;
            keys = sent;
            today = day;
            room = into;
            index = slot = -1;
            if (!nonces.begin(random))
                return false;
            char path[kPath];
            // (Each folder of the way there.)
            std::snprintf(path, sizeof(path), "%s", kDlFolder);
            if (char *slash = std::strchr(path, '/'))
            {
                *slash = 0;
                card->folder(path);
                *slash = '/';
            }
            card->folder(path);
            in("", path);
            card->folder(path);
            for (int c = 0; c < kDlContents; ++c)
                load(static_cast<DlContent>(c), (contents >> c & 1) != 0);
            strays();
            return true;
        }

        /// What a list of the offer's files is asked of (HlDlSend.hpp).
        HL_DL_CODE void view(DlSets &out) const
        {
            for (int c = 0; c < kDlContents; ++c)
                out[c] = have[c] == Have::Open ? &sets[c] : nullptr;
        }

        /// The host was seen today. False: the card would not take it.
        HL_DL_CODE bool seen()
        {
            bool good = true;
            for (int c = 0; c < kDlContents; ++c)
            {
                if (have[c] != Have::Open || sets[c].head.held == 0 || sets[c].head.day == today)
                    continue;
                good = save(static_cast<DlContent>(c)) && good;
            }
            return good;
        }

        /// The `which`-th file of the offer is to come: a new file for it.
        /// False: no place for it, or the card would not make it.
        HL_DL_CODE bool begin(const DlOffered &file, int which)
        {
            stop();
            const int c = file.content;
            if (c >= kDlContents || have[c] != Have::Open)
                return false;
            slot = sets[c].freeSlot();
            if (slot < 0)
                return false;
            offered = file;
            char path[kPath];
            slotPath(path);
            if (!card->create(path))
                return false;
            if (which != tried)
                wrongs = 0;
            index = tried = which;
            taking.begin(file, which, keys.keys[c], nonces.next(), room);
            return true;
        }
        /// Once a frame: a block of it written; or, all of it there and right,
        /// its list. (Written: the host may be told it has come. Wrong: begun
        /// again, for the caller to ask for again. NoCard: stopped.)
        HL_DL_CODE DlTaking::Step step()
        {
            if (index < 0)
                return DlTaking::Step::Waiting;
            if (checking)
                return check();
            const DlTaking::Step went =
                taking.step([this](const std::uint8_t *data, std::uint32_t size) { return card->append(data, size); });
            if (went == DlTaking::Step::Wrong)
            {
                const DlOffered again = offered;
                return begin(again, index) ? went : DlTaking::Step::NoCard;
            }
            if (went == DlTaking::Step::NoCard)
            {
                stop();
                return went;
            }
            if (went != DlTaking::Step::Whole)
                return went;
            if (!card->close())
            {
                closed_ = true;
                stop();
                return DlTaking::Step::NoCard;
            }
            char path[kPath];
            slotPath(path);
            if (!card->again(path))
            {
                closed_ = true;
                stop();
                return DlTaking::Step::NoCard;
            }
            checking = true;
            checked = 0;
            checkSum = kCrcStart;
            return DlTaking::Step::Written;
        }
        /// The next of what is read back; or, all of it right, its list.
        HL_DL_CODE DlTaking::Step check()
        {
            const std::uint32_t left = taking.file.bytes - checked;
            const std::uint32_t some = left < DlTaking::kRoom / 2 ? left : DlTaking::kRoom / 2;
            if (card->back(room, some))
            {
                taking.cipher.crypt(checked, room, some);
                checkSum = crc32Update(checkSum, room, some);
                checked += some;
                if (checked < taking.file.bytes)
                    return DlTaking::Step::Checking;
            }
            const bool good = checked == taking.file.bytes && crc32Finish(checkSum) == taking.file.crc;
            card->backDone();
            checking = false;
            closed_ = true;
            if (!good)
            {
                const DlOffered again = offered;
                const int which = index;
                if (++wrongs >= kChecks)
                {
                    stop();
                    return DlTaking::Step::NoCard;
                }
                return begin(again, which) ? DlTaking::Step::Wrong : DlTaking::Step::NoCard;
            }
            closed_ = false;
            const DlContent content = offered.content;
            DlSet &set = sets[content];
            const int was = set.find(offered.path), now = slot;
            index = tried = -1;
            if (!set.add(now, taking.file) || !save(content))
            {
                // (The list on the card has not got it: let go of at the next
                // start, if not here.)
                load(content, true);
                return DlTaking::Step::NoCard;
            }
            if (was >= 0)
            {
                char path[kPath], name[kDlNameMost];
                dlFileName(content, was, name);
                in(name, path);
                card->remove(path);
            }
            return DlTaking::Step::Whole;
        }
        /// No more of the file being taken.
        HL_DL_CODE void stop()
        {
            if (index < 0)
                return;
            if (checking)
                card->backDone();
            else if (!closed_)
                card->close();
            checking = closed_ = false;
            index = -1;
            char path[kPath];
            slotPath(path);
            card->remove(path);
        }

        /// One file let go of, found wrong: out of its list, then off the
        /// card. (To be copied again, as one it never had.)
        HL_DL_CODE void forgetFile(DlContent content, const char *name)
        {
            const int n = content < kDlContents && have[content] == Have::Open ? sets[content].find(name) : -1;
            if (n < 0)
                return;
            sets[content].drop(n);
            if (!save(content))
                return;
            char path[kPath], file[kDlNameMost];
            dlFileName(content, n, file);
            in(file, path);
            card->remove(path);
        }

        /// A content let go of: its lists first, so that nothing says its
        /// files are whole when some are gone.
        HL_DL_CODE void forget(DlContent content)
        {
            if (index >= 0 && offered.content == content)
                stop();
            char folder[kPath];
            in("", folder);
            detail::dlSetGoes(*card, folder, content, have[content] == Have::Open ? sets[content].head.held : ~std::uint64_t{0});
            sets[content] = DlSet();
            sets[content].head.content = content;
            half[content] = -1;
            if (have[content] != Have::Closed)
                have[content] = Have::Open;
        }

        /// Where a file of a set is on the card, and its cipher begun. False:
        /// it has it not.
        HL_DL_CODE bool where(DlContent content, const char *name, char *path, int size, DlCipher &cipher,
                              std::uint32_t &bytes) const
        {
            if (content >= kDlContents || have[content] != Have::Open)
                return false;
            const int n = sets[content].find(name);
            if (n < 0)
                return false;
            char file[kDlNameMost], whole[kPath];
            dlFileName(content, n, file);
            in(file, whole);
            std::snprintf(path, static_cast<std::size_t>(size), "%s", whole);
            cipher.begin(keys.keys[content], sets[content].files[n].nonce);
            bytes = sets[content].files[n].bytes;
            return true;
        }

        static constexpr int kPath = detail::kDlStorePath;

    private:
        bool closed_ = false;
        int tried = -1; ///< the file `wrongs` is of

        /// `name` in the host's folder ("": the folder).
        HL_DL_CODE void in(const char *name, char (&out)[kPath]) const
        {
            char host[kDlNameMost];
            dlFolderName(keys.id, host);
            std::snprintf(out, sizeof(out), name[0] != 0 ? "%s/%s/%s" : "%s/%s", kDlFolder, host, name);
        }
        HL_DL_CODE void slotPath(char (&out)[kPath]) const
        {
            char name[kDlNameMost];
            dlFileName(offered.content, slot, name);
            in(name, out);
        }

        /// A content's list as the card has it: the later of the two.
        HL_DL_CODE void load(DlContent content, bool key)
        {
            DlRead read[2];
            DlSetHead heads[2];
            char path[kPath], name[kDlNameMost];
            for (int which = 0; which < 2; ++which)
            {
                dlSetName(content, which, name);
                in(name, path);
                const int size = card->read(path, list, sizeof(list));
                read[which] = size < 0 ? DlRead::Damaged
                              : key    ? dlSetRead(list, size, keys.keys[content], sets[content])
                                       : dlSetHeadRead(list, size, sets[content].head);
                heads[which] = sets[content].head;
            }
            DlSet &set = sets[content];
            half[content] = static_cast<std::int8_t>(dlNewer(read[0], heads[0], read[1], heads[1]));
            const int later = half[content];
            have[content] = key ? Have::Open : Have::Closed;
            if (later < 0)
            {
                set = DlSet();
                for (int which = 0; which < 2; ++which)
                {
                    if (read[which] != DlRead::Newer && read[which] != DlRead::WrongKey)
                        continue;
                    // (Its files are its own: strays() lets go of none.)
                    set.head = heads[which];
                    if (key)
                        have[content] = read[which] == DlRead::Newer ? Have::Newer : Have::WrongKey;
                }
            }
            else if (later == 0)
            {
                // (Read over by the other: again.)
                dlSetName(content, 0, name);
                in(name, path);
                const int size = card->read(path, list, sizeof(list));
                const DlRead again = size < 0 ? DlRead::Damaged
                                     : key    ? dlSetRead(list, size, keys.keys[content], set)
                                              : dlSetHeadRead(list, size, set.head);
                if (again != DlRead::Good)
                {
                    set = DlSet();
                    half[content] = -1;
                }
            }
            set.head.content = content;
        }

        /// A content's list written, over the earlier of its two.
        HL_DL_CODE bool save(DlContent content)
        {
            DlSet &set = sets[content];
            std::memcpy(set.head.id, keys.id, kDlIdBytes);
            set.head.day = today;
            const int size = dlSetWrite(set, keys.keys[content], nonces.next(), list, sizeof(list));
            const int into = half[content] == 0 ? 1 : 0;
            char path[kPath], name[kDlNameMost];
            dlSetName(content, into, name);
            in(name, path);
            if (size <= 0 || !card->write(path, list, size))
                return false;
            half[content] = static_cast<std::int8_t>(into);
            return true;
        }

        HL_DL_CODE void strays()
        {
            const DlSetHead *lists[kDlContents];
            for (int c = 0; c < kDlContents; ++c)
                lists[c] = sets[c].head.held != 0 ? &sets[c].head : nullptr;
            char folder[kPath];
            in("", folder);
            detail::dlStraysGo(*card, folder, lists);
        }
    };
} // namespace hldata
