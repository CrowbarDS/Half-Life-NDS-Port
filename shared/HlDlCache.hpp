#pragma once

// What a console sent the game by Download Play keeps of it on its own SD
// card, so that it is sent once: the archives, the music and the families of
// a demo, or of the maps it played a match in. DSi mode alone (a DS guest has
// no card).
//
// In dl_hl_nds/<the host's name for this console>/, for each content
// (DlContent) a set: its files, encrypted (HlDlCrypt.hpp), by a number that
// says nothing of what they are, and its list. The list says which file is
// which, how long, what it comes to, and its nonce; it is encrypted too,
// after a head that is not (DlSetHead): what is needed with no host there --
// which files are whole, how big they are together, when the host was last
// seen.
//
//  - A file is in the list once it is whole and checked, not before. One that
//    is not in it was cut short: let go of at the next start (dlStrayFile).
//  - The list is two files written in turn, as a save is (HlSaveFiles.hpp):
//    switched off in the middle of one, the other is there (dlNewer).
//  - A key for each content, so that a session gives only the ones it needs.
//
// Here is the form of it, and what is decided from it; the files themselves
// are opened elsewhere. std-only, no heap: the host tests run it. Nothing
// read is trusted.

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "HlDemo.hpp"
#include "HlDlCrypt.hpp"
#include "HlLevel.hpp"
#include "HlNet.hpp"

namespace hldata
{
    enum DlContent : std::uint8_t
    {
        kDlCommon, ///< what every map shares
        kDlUplink,
        kDlHazard,
        kDlBootCamp,
        kDlMatch, ///< the matches' maps
        kDlContents
    };
    /// A demo's (HlDemo.hpp's group).
    inline DlContent dlContentOfDemo(int group)
    {
        return group == kDemoUplink ? kDlUplink : (group == kDemoBootCamp ? kDlBootCamp : kDlHazard);
    }

    // ---------------------------------------------------------- what may be sent
    inline constexpr int kDlPathMost = 48; ///< with its 0: "maps/<31>.npac" and more

    namespace detail
    {
        /// `path` is `before`, a name (returned, `length` long), `after`.
        HL_DL_CODE inline const char *dlNameIn(const char *path, const char *before, const char *after, std::size_t &length)
        {
            const std::size_t all = std::strlen(path), head = std::strlen(before), tail = std::strlen(after);
            if (all <= head + tail || std::memcmp(path, before, head) != 0 ||
                std::memcmp(path + all - tail, after, tail) != 0)
                return nullptr;
            length = all - head - tail;
            return path + head;
        }
    } // namespace detail

    /// Whether a host may give `path` (from its data folder) as one of a
    /// content's files: the ones the game asks for, and no other. (It is not
    /// written by that name, so it could put nothing out of its place.)
    HL_DL_CODE inline bool dlPathAllowed(DlContent content, const char *path)
    {
        if (std::strlen(path) >= static_cast<std::size_t>(kDlPathMost))
            return false;
        if (content == kDlCommon)
            return std::strcmp(path, "common.npac") == 0;
        if (content >= kDlContents)
            return false;
        std::size_t length = 0;
        if (const char *track = detail::dlNameIn(path, "music/track", ".hsd", length))
            return length == 2 && track[0] >= '0' && track[0] <= '9' && track[1] >= '0' && track[1] <= '9';
        if (std::strcmp(path, "dlplay/boss.dsl") == 0 || std::strcmp(path, "dlplay/military.dsl") == 0)
            return content != kDlMatch;
        const char *map = detail::dlNameIn(path, "maps/", ".npac", length);
        if (map == nullptr)
            return false;
        if (content == kDlMatch)
        {
            for (std::size_t n = 0; n < length; ++n)
            {
                const char c = map[n];
                if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-'))
                    return false;
            }
            return true;
        }
        const char *const *maps = netDemoMaps(content == kDlUplink     ? kDemoUplink
                                              : content == kDlBootCamp ? kDemoBootCamp
                                                                       : kDemoHazard);
        for (int n = 0; n < kDemoMapsMost && maps[n] != nullptr; ++n)
        {
            if (std::strlen(maps[n]) == length && std::memcmp(maps[n], map, length) == 0)
                return true;
        }
        return false;
    }

    // ----------------------------------------------------------- names on the card
    inline constexpr const char *kDlFolder = "_nds/dl_hl_nds";
    inline constexpr int kDlIdBytes = 8;
    inline constexpr int kDlFilesMost = 64;
    inline constexpr int kDlNameMost = 20;

    /// A host's folder on a guest's card: its name for that guest.
    HL_DL_CODE inline void dlFolderName(const std::uint8_t id[kDlIdBytes], char (&out)[kDlNameMost])
    {
        for (int n = 0; n < kDlIdBytes; ++n)
            std::snprintf(out + 2 * n, 3, "%02x", static_cast<unsigned>(id[n]));
    }
    HL_DL_CODE inline void dlFileName(DlContent content, int slot, char (&out)[kDlNameMost])
    {
        std::snprintf(out, sizeof(out), "%d%02x.bin", static_cast<int>(content), static_cast<unsigned>(slot & 0xFF));
    }
    /// A content's list: one of its two files.
    HL_DL_CODE inline void dlSetName(DlContent content, int half, char (&out)[kDlNameMost])
    {
        std::snprintf(out, sizeof(out), "%d.%s", static_cast<int>(content), half == 0 ? "set" : "se2");
    }

    // ------------------------------------------------------------------- a set
    /// What a set's files are encrypted with. (The list, always the first.)
    enum DlCipherKind : std::uint8_t
    {
        kDlChaCha20,
        kDlAesUnit, ///< the DSi's own, in counter mode
        kDlCipherKinds
    };
    struct DlFile
    {
        char path[kDlPathMost] = {}; ///< "": none
        std::uint32_t bytes = 0;
        std::uint32_t crc = 0; ///< crc32 of the file as its host has it
        DlNonce nonce;
    };
    /// What of a set is not encrypted.
    struct DlSetHead
    {
        DlContent content = kDlCommon;
        DlCipherKind cipher = kDlChaCha20;
        std::uint8_t id[kDlIdBytes] = {};
        std::uint8_t check[kDlCheckBytes] = {}; ///< dlKeyCheck of its key
        std::uint32_t serial = 0;               ///< of the two lists, the later
        std::uint32_t day = 0;                  ///< its host last seen (dlDay)
        std::uint64_t held = 0;                 ///< a bit a file: whole, on the card
        std::uint32_t bytes = 0;                ///< of them all

        bool holds(int slot) const { return slot >= 0 && slot < kDlFilesMost && (held >> slot & 1) != 0; }
    };
    struct DlSet
    {
        DlSetHead head;
        DlFile files[kDlFilesMost];

        HL_DL_CODE int find(const char *path) const
        {
            for (int n = 0; n < kDlFilesMost; ++n)
            {
                if (head.holds(n) && std::strcmp(files[n].path, path) == 0)
                    return n;
            }
            return -1;
        }
        /// Whether it has the host's own version of a file.
        HL_DL_CODE bool has(const char *path, std::uint32_t bytes, std::uint32_t crc) const
        {
            const int n = find(path);
            return n >= 0 && files[n].bytes == bytes && files[n].crc == crc;
        }
        /// A number for a file to be written under; -1: none left.
        HL_DL_CODE int freeSlot() const
        {
            for (int n = 0; n < kDlFilesMost; ++n)
            {
                if (!head.holds(n))
                    return n;
            }
            return -1;
        }
        /// Written whole under `slot`, and checked. (Another version of it
        /// under another number is let go of.) False: no file for this set.
        HL_DL_CODE bool add(int slot, const DlFile &file)
        {
            if (slot < 0 || slot >= kDlFilesMost || head.holds(slot) || !dlPathAllowed(head.content, file.path) ||
                file.bytes > 0xFFFFFFFFu - head.bytes)
                return false;
            drop(find(file.path));
            files[slot] = file;
            head.held |= std::uint64_t{1} << slot;
            head.bytes += file.bytes;
            return true;
        }
        HL_DL_CODE void drop(int slot)
        {
            if (!head.holds(slot))
                return;
            head.held &= ~(std::uint64_t{1} << slot);
            head.bytes -= files[slot].bytes;
            files[slot] = DlFile();
        }
    };

    // Its list's file: the head; the list, encrypted, an entry a file held, in
    // order; the crc32 of both.
    inline constexpr std::uint8_t kDlSetVersion = 1;
    inline constexpr int kDlSetHeadBytes = 4 + 4 + kDlIdBytes + kDlCheckBytes + 4 + 4 + 8 + 4 + kDlNonceBytes;
    inline constexpr int kDlFileBytes = kDlPathMost + 4 + 4 + kDlNonceBytes;
    inline constexpr int kDlSetMost = kDlSetHeadBytes + kDlFilesMost * kDlFileBytes + 4;

    enum class DlRead : std::uint8_t
    {
        Good,
        Damaged,  ///< cut short, or not a list at all
        Newer,    ///< a later version's: left alone
        WrongKey, ///< another key's: another host's, or its host has made new ones
    };

    /// The set's list, as its next file: its serial is raised. Its length; 0
    /// if there is no room. `nonce`: a new one each time.
    HL_DL_CODE inline int dlSetWrite(DlSet &set, const DlKey &key, const DlNonce &nonce, std::uint8_t *bytes, int size)
    {
        ++set.head.serial;
        dlKeyCheck(key, set.head.check);
        detail::NetOut out{bytes, bytes + size};
        out.bytes("HLDC", 4);
        out.u8(kDlSetVersion);
        out.u8(set.head.content);
        out.u8(set.head.cipher);
        out.u8(0);
        out.bytes(set.head.id, kDlIdBytes);
        out.bytes(set.head.check, kDlCheckBytes);
        out.u32(set.head.serial);
        out.u32(set.head.day);
        out.u32(static_cast<std::uint32_t>(set.head.held));
        out.u32(static_cast<std::uint32_t>(set.head.held >> 32));
        out.u32(set.head.bytes);
        out.bytes(nonce.bytes, kDlNonceBytes);
        std::uint8_t *list = out.at;
        for (int n = 0; n < kDlFilesMost; ++n)
        {
            if (!set.head.holds(n))
                continue;
            out.bytes(set.files[n].path, kDlPathMost);
            out.u32(set.files[n].bytes);
            out.u32(set.files[n].crc);
            out.bytes(set.files[n].nonce.bytes, kDlNonceBytes);
        }
        if (!out.ok)
            return 0;
        DlCipher cipher;
        cipher.begin(key, nonce);
        cipher.crypt(0, list, static_cast<std::size_t>(out.at - list));
        out.u32(crc32Finish(crc32Update(kCrcStart, bytes, static_cast<std::size_t>(out.at - bytes))));
        return out.ok ? static_cast<int>(out.at - bytes) : 0;
    }

    /// A list's head, without its key.
    HL_DL_CODE inline DlRead dlSetHeadRead(const std::uint8_t *bytes, int size, DlSetHead &head)
    {
        if (size < kDlSetHeadBytes + 4 || size > kDlSetMost || std::memcmp(bytes, "HLDC", 4) != 0)
            return DlRead::Damaged;
        if (crc32Finish(crc32Update(kCrcStart, bytes, static_cast<std::size_t>(size - 4))) !=
            detail::dlWord(bytes + size - 4))
            return DlRead::Damaged;
        detail::NetIn in{bytes + 4, bytes + size - 4};
        if (in.u8() != kDlSetVersion)
        {
            // (Which files are its own can't be told: all of them, so that
            // dlStrayFile lets go of none.)
            head = DlSetHead();
            head.held = ~std::uint64_t{0};
            return DlRead::Newer;
        }
        const std::uint32_t content = in.u8(), cipher = in.u8();
        in.u8();
        if (content >= kDlContents || cipher >= kDlCipherKinds)
            return DlRead::Damaged;
        head.content = static_cast<DlContent>(content);
        head.cipher = static_cast<DlCipherKind>(cipher);
        std::memcpy(head.id, in.at, kDlIdBytes);
        in.at += kDlIdBytes;
        std::memcpy(head.check, in.at, kDlCheckBytes);
        in.at += kDlCheckBytes;
        head.serial = in.u32();
        head.day = in.u32();
        head.held = in.u32();
        head.held |= static_cast<std::uint64_t>(in.u32()) << 32;
        head.bytes = in.u32();
        int files = 0;
        for (int n = 0; n < kDlFilesMost; ++n)
            files += head.holds(n) ? 1 : 0;
        return size == kDlSetHeadBytes + files * kDlFileBytes + 4 ? DlRead::Good : DlRead::Damaged;
    }

    /// All of a list. The set is only what was read if it is Good.
    HL_DL_CODE inline DlRead dlSetRead(const std::uint8_t *bytes, int size, const DlKey &key, DlSet &set)
    {
        const DlRead head = dlSetHeadRead(bytes, size, set.head);
        if (head != DlRead::Good)
            return head;
        std::uint8_t check[kDlCheckBytes];
        dlKeyCheck(key, check);
        if (std::memcmp(check, set.head.check, kDlCheckBytes) != 0)
            return DlRead::WrongKey;
        DlNonce nonce;
        std::memcpy(nonce.bytes, bytes + kDlSetHeadBytes - kDlNonceBytes, kDlNonceBytes);
        DlCipher cipher;
        cipher.begin(key, nonce);
        const std::uint8_t *from = bytes + kDlSetHeadBytes;
        std::uint32_t at = 0;
        std::uint64_t total = 0;
        for (int n = 0; n < kDlFilesMost; ++n)
        {
            set.files[n] = DlFile();
            if (!set.head.holds(n))
                continue;
            std::uint8_t entry[kDlFileBytes];
            std::memcpy(entry, from + at, kDlFileBytes);
            cipher.crypt(at, entry, kDlFileBytes);
            at += kDlFileBytes;
            DlFile &file = set.files[n];
            std::memcpy(file.path, entry, kDlPathMost);
            file.bytes = detail::dlWord(entry + kDlPathMost);
            file.crc = detail::dlWord(entry + kDlPathMost + 4);
            std::memcpy(file.nonce.bytes, entry + kDlPathMost + 8, kDlNonceBytes);
            total += file.bytes;
            if (file.path[kDlPathMost - 1] != 0 || !dlPathAllowed(set.head.content, file.path) || set.find(file.path) != n)
                return DlRead::Damaged;
        }
        return total == set.head.bytes ? DlRead::Good : DlRead::Damaged;
    }

    /// Of a list's two files, the later (0 or 1; -1: neither can be read).
    /// The next is written in the other.
    HL_DL_CODE inline int dlNewer(DlRead first, const DlSetHead &a, DlRead second, const DlSetHead &b)
    {
        if (first != DlRead::Good || second != DlRead::Good)
            return first == DlRead::Good ? 0 : (second == DlRead::Good ? 1 : -1);
        return static_cast<std::int32_t>(b.serial - a.serial) > 0 ? 1 : 0;
    }

    // ---------------------------------------------------------- what is let go of
    /// Days since 2000 (month and day from 1), as the console's clock has it.
    HL_DL_CODE inline std::uint32_t dlDay(int year, int month, int day)
    {
        const int y = month <= 2 ? year - 1 : year, m = month <= 2 ? month + 9 : month - 3;
        return static_cast<std::uint32_t>(365 * y + y / 4 - y / 100 + y / 400 + (153 * m + 2) / 5 + day - 1 - 730425);
    }
    inline constexpr std::uint32_t kDlStaleDays = 30;
    /// Its host not seen for so long that it goes. (A clock put back says
    /// nothing.)
    HL_DL_CODE inline bool dlStale(const DlSetHead &head, std::uint32_t today)
    {
        return today > head.day && today - head.day > kDlStaleDays;
    }
    /// The set to let go of next, for `need` bytes on a card with `free`: the
    /// one whose host was seen longest ago, but none of `keep` (a bit a set:
    /// those in use). -1: there is room, or letting go of all of them would
    /// not make it.
    HL_DL_CODE inline int dlRoomFrom(const DlSetHead *sets, int count, std::uint64_t need, std::uint64_t free,
                                     std::uint32_t keep)
    {
        if (free >= need)
            return -1;
        std::uint64_t could = free;
        int oldest = -1;
        for (int n = 0; n < count && n < 32; ++n)
        {
            if ((keep >> n & 1) != 0 || sets[n].bytes == 0)
                continue;
            could += sets[n].bytes;
            if (oldest < 0 || sets[n].day < sets[oldest].day)
                oldest = n;
        }
        return could >= need ? oldest : -1;
    }
    /// A file in a host's folder that is one of ours and that no list holds:
    /// it was cut short. `lists`: by content, the head read (a Newer one's
    /// too), null where both its files are missing or Damaged. What is not named as ours is left alone.
    HL_DL_CODE inline bool dlStrayFile(const char *name, const DlSetHead *const (&lists)[kDlContents])
    {
        for (int content = 0; content < kDlContents; ++content)
        {
            if (name[0] != '0' + content)
                continue;
            for (int slot = 0; slot < kDlFilesMost; ++slot)
            {
                char ours[kDlNameMost];
                dlFileName(static_cast<DlContent>(content), slot, ours);
                if (std::strcmp(name, ours) == 0)
                    return lists[content] == nullptr || !lists[content]->holds(slot);
            }
        }
        return false;
    }

    // ---------------------------------------------------------------- the host's
    /// What a host keeps for a guest, on its own card: its name for it, and
    /// its keys.
    struct DlGuestKeys
    {
        std::uint8_t id[kDlIdBytes] = {};
        DlKey keys[kDlContents];

        HL_DL_CODE bool make(DlRandom &random)
        {
            bool good = random.take(id, sizeof(id));
            for (DlKey &key : keys)
                good = good && random.take(key.bytes, sizeof(key.bytes));
            return good;
        }
    };
    inline constexpr std::uint8_t kDlKeysVersion = 1;
    inline constexpr int kDlKeysBytes = 4 + 4 + kDlIdBytes + kDlContents * kDlKeyBytes + 4;

    /// The file it is kept in.
    HL_DL_CODE inline void dlKeysWrite(const DlGuestKeys &keys, std::uint8_t (&bytes)[kDlKeysBytes])
    {
        detail::NetOut out{bytes, bytes + sizeof(bytes)};
        out.bytes("HLDK", 4);
        out.u8(kDlKeysVersion);
        out.u8(kDlContents);
        out.u16(0);
        out.bytes(keys.id, kDlIdBytes);
        for (const DlKey &key : keys.keys)
            out.bytes(key.bytes, kDlKeyBytes);
        out.u32(crc32Finish(crc32Update(kCrcStart, bytes, sizeof(bytes) - 4)));
    }
    HL_DL_CODE inline bool dlKeysRead(const std::uint8_t *bytes, int size, DlGuestKeys &keys)
    {
        if (size != kDlKeysBytes || std::memcmp(bytes, "HLDK", 4) != 0 || bytes[4] != kDlKeysVersion ||
            bytes[5] != kDlContents ||
            crc32Finish(crc32Update(kCrcStart, bytes, kDlKeysBytes - 4)) != detail::dlWord(bytes + kDlKeysBytes - 4))
            return false;
        std::memcpy(keys.id, bytes + 8, kDlIdBytes);
        for (int n = 0; n < kDlContents; ++n)
            std::memcpy(keys.keys[n].bytes, bytes + 8 + kDlIdBytes + n * kDlKeyBytes, kDlKeyBytes);
        return true;
    }

    // The keys, sent. A guest asks for the contents it is to play until it has
    // them; the host answers the one that asked, known by its address (the
    // four bytes a demo's progress is kept by).
    inline constexpr std::uint8_t kNetFrameDlAsk = 10; ///< a guest: the keys of these contents
    inline constexpr std::uint8_t kNetFrameDlKey = 11; ///< the host: a guest's keys
    inline constexpr std::uint8_t kDlContentsMask = (1 << kDlContents) - 1;

    /// Its length; 0 if it does not fit.
    HL_DL_CODE inline int dlAskWrite(std::uint8_t contents, std::uint8_t *bytes, int size)
    {
        detail::NetOut out{bytes, bytes + size};
        out.u16(kNetMagic);
        out.u8(kNetVersion);
        out.u8(kNetFrameDlAsk);
        out.u8(contents);
        return out.ok ? static_cast<int>(out.at - bytes) : 0;
    }
    HL_DL_CODE inline bool dlAskRead(const std::uint8_t *bytes, int size, std::uint8_t &contents)
    {
        detail::NetIn in{bytes, bytes + size};
        if (in.u16() != kNetMagic || in.u8() != kNetVersion || in.u8() != kNetFrameDlAsk)
            return false;
        const std::uint32_t asked = in.u8();
        if (!in.ok || asked == 0 || (asked & ~static_cast<std::uint32_t>(kDlContentsMask)) != 0)
            return false;
        contents = static_cast<std::uint8_t>(asked);
        return true;
    }
    HL_DL_CODE inline int dlKeyWrite(std::uint32_t guest, std::uint8_t contents, const DlGuestKeys &keys, std::uint8_t *bytes,
                                     int size)
    {
        detail::NetOut out{bytes, bytes + size};
        out.u16(kNetMagic);
        out.u8(kNetVersion);
        out.u8(kNetFrameDlKey);
        out.u32(guest);
        out.u8(contents);
        out.bytes(keys.id, kDlIdBytes);
        for (int n = 0; n < kDlContents; ++n)
        {
            if ((contents >> n & 1) != 0)
                out.bytes(keys.keys[n].bytes, kDlKeyBytes);
        }
        return out.ok ? static_cast<int>(out.at - bytes) : 0;
    }
    /// The keys sent to `guest`: those of `contents`, the others left as they
    /// were. False if the frame is not one, or is another guest's.
    HL_DL_CODE inline bool dlKeyRead(const std::uint8_t *bytes, int size, std::uint32_t guest, std::uint8_t &contents,
                                     DlGuestKeys &keys)
    {
        detail::NetIn in{bytes, bytes + size};
        if (in.u16() != kNetMagic || in.u8() != kNetVersion || in.u8() != kNetFrameDlKey || in.u32() != guest)
            return false;
        const std::uint32_t sent = in.u8();
        int count = 0;
        for (int n = 0; n < kDlContents; ++n)
            count += static_cast<int>(sent >> n & 1);
        if (!in.ok || sent == 0 || (sent & ~static_cast<std::uint32_t>(kDlContentsMask)) != 0 ||
            in.end - in.at < kDlIdBytes + count * kDlKeyBytes)
            return false;
        contents = static_cast<std::uint8_t>(sent);
        std::memcpy(keys.id, in.at, kDlIdBytes);
        in.at += kDlIdBytes;
        for (int n = 0; n < kDlContents; ++n)
        {
            if ((sent >> n & 1) == 0)
                continue;
            std::memcpy(keys.keys[n].bytes, in.at, kDlKeyBytes);
            in.at += kDlKeyBytes;
        }
        return true;
    }
} // namespace hldata
