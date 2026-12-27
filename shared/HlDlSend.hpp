#pragma once

// The files a console sent the game is given to keep (HlDlCache.hpp), as they
// go by radio: what the host has to give (DlOffer), which of it a guest wants
// next, and a file as it comes (DlTaking). The pieces themselves, and who
// wants which, are HlAirBank.hpp's FetchHost and FetchTaking, as a map sent to
// a console with the game is.
//
//  - The host sends each piece as it is on its own card, once for all who
//    want it. Each guest encrypts it for itself as it writes it.
//  - Pieces come in any order, a window of them at a time, and are written in
//    order, a block a frame: the card is never sought in, and a write takes
//    no more than a frame can spare.
//  - A file is a guest's once all of it is written and comes to what the host
//    said: then it goes in the list, and not before.
//
// std-only, no heap: the host tests run it, over a radio that loses frames.

#include <cstddef>
#include <cstdint>
#include <cstring>

#include "HlAirBank.hpp"
#include "HlDlCache.hpp"

namespace hldata
{
    // ------------------------------------------------------------- what is offered
    struct DlOffered
    {
        DlContent content = kDlCommon;
        char path[kDlPathMost] = {};
        std::uint32_t bytes = 0;
        std::uint32_t crc = 0;
    };
    /// The host's files, in the order they are to be had: what every map
    /// shares, then a demo whole, then the next. A file two demos want is in
    /// the first alone.
    struct DlOffer
    {
        static constexpr int kMost = 32;
        DlOffered files[kMost];
        int count = 0;

        HL_DL_CODE int find(const char *path) const
        {
            for (int n = 0; n < count; ++n)
            {
                if (std::strcmp(files[n].path, path) == 0)
                    return n;
            }
            return -1;
        }
        /// One more, after the others. True if it is there already. False:
        /// not one that may be sent, no room, or out of order.
        HL_DL_CODE bool add(DlContent content, const char *path, std::uint32_t bytes, std::uint32_t crc)
        {
            // (A piece's number is 16 bits.)
            constexpr std::uint32_t kLongest = 0xFFFFu * static_cast<std::uint32_t>(kFetchPiece);
            if (!dlPathAllowed(content, path) || bytes == 0 || bytes > kLongest)
                return false;
            if (find(path) >= 0)
                return true;
            if (count >= kMost || (count > 0 && content < files[count - 1].content))
                return false;
            DlOffered &file = files[count++];
            file = DlOffered();
            file.content = content;
            std::memcpy(file.path, path, std::strlen(path));
            file.bytes = bytes;
            file.crc = crc;
            return true;
        }
    };
    inline constexpr std::uint8_t kDlOfferVersion = 1;
    inline constexpr int kDlOfferMostBytes = 6 + DlOffer::kMost * (2 + kDlPathMost + 8);

    /// Its length; 0 if there is no room.
    HL_DL_CODE inline int dlOfferWrite(const DlOffer &offer, std::uint8_t *bytes, int size)
    {
        detail::NetOut out{bytes, bytes + size};
        out.bytes("HLDO", 4);
        out.u8(kDlOfferVersion);
        out.u8(static_cast<std::uint32_t>(offer.count));
        for (int n = 0; n < offer.count; ++n)
        {
            const DlOffered &file = offer.files[n];
            const int length = static_cast<int>(std::strlen(file.path));
            out.u8(file.content);
            out.u8(static_cast<std::uint32_t>(length));
            out.bytes(file.path, length);
            out.u32(file.bytes);
            out.u32(file.crc);
        }
        return out.ok ? static_cast<int>(out.at - bytes) : 0;
    }
    /// False: not one, or it offers what may not be. (What was read of it is
    /// then of no use.)
    HL_DL_CODE inline bool dlOfferRead(const std::uint8_t *bytes, int size, DlOffer &offer)
    {
        offer.count = 0;
        if (size < 6 || std::memcmp(bytes, "HLDO", 4) != 0 || bytes[4] != kDlOfferVersion || bytes[5] > DlOffer::kMost)
            return false;
        const int count = bytes[5];
        detail::NetIn in{bytes + 6, bytes + size};
        for (int n = 0; n < count; ++n)
        {
            const std::uint32_t content = in.u8();
            const int length = static_cast<int>(in.u8());
            if (!in.ok || content >= kDlContents || length >= kDlPathMost || in.end - in.at < length)
                return false;
            char path[kDlPathMost] = {};
            std::memcpy(path, in.at, static_cast<std::size_t>(length));
            in.at += length;
            const std::uint32_t whole = in.u32(), crc = in.u32();
            if (!in.ok || !offer.add(static_cast<DlContent>(content), path, whole, crc) || offer.count != n + 1)
                return false;
        }
        return in.at == in.end;
    }

    // --------------------------------------------------------------- what is wanted
    /// A guest's sets, by content; null: none of it.
    using DlSets = const DlSet *[kDlContents];

    HL_DL_CODE inline bool dlHolds(const DlOffered &file, const DlSets &sets)
    {
        const DlSet *set = sets[file.content];
        return set != nullptr && set->has(file.path, file.bytes, file.crc);
    }
    /// The first file of the offer it has not; -1: it has them all.
    HL_DL_CODE inline int dlNextWanted(const DlOffer &offer, const DlSets &sets)
    {
        for (int n = 0; n < offer.count; ++n)
        {
            if (!dlHolds(offer.files[n], sets))
                return n;
        }
        return -1;
    }
    /// Whether a content can be played: all of it, and all that was to come
    /// before it (it may share those).
    HL_DL_CODE inline bool dlReady(const DlOffer &offer, const DlSets &sets, DlContent content)
    {
        const int next = dlNextWanted(offer, sets);
        bool any = false;
        for (int n = 0; n < offer.count; ++n)
            any = any || offer.files[n].content == content;
        return any && (next < 0 || offer.files[next].content > content);
    }
    /// What is still to come (`have`: what is there), up to `last`.
    HL_DL_CODE inline std::uint32_t dlToCome(const DlOffer &offer, const DlSets &sets, DlContent last, std::uint32_t *have = nullptr)
    {
        std::uint32_t lacks = 0, had = 0;
        for (int n = 0; n < offer.count; ++n)
        {
            if (offer.files[n].content > last)
                break;
            (dlHolds(offer.files[n], sets) ? had : lacks) += offer.files[n].bytes;
        }
        if (have != nullptr)
            *have = had;
        return lacks;
    }
    /// The room it wants on a card: each file in whole clusters, the largest a
    /// card has; the lists; and some to spare, as saves are written there too.
    HL_DL_CODE inline std::uint64_t dlCardRoom(const DlOffer &offer, const DlSets &sets)
    {
        constexpr std::uint64_t kCluster = 64 * 1024, kSpare = 2 * 1024 * 1024;
        std::uint64_t room = 0;
        for (int n = 0; n < offer.count; ++n)
        {
            if (!dlHolds(offer.files[n], sets))
                room += (offer.files[n].bytes + kCluster - 1) / kCluster * kCluster;
        }
        return room == 0 ? 0 : room + kSpare;
    }

    // ---------------------------------------------------------------- a file, coming
    struct DlTaking
    {
        /// What is held of it: all a window of pieces can reach past the
        /// block being filled.
        static constexpr std::uint32_t kBlock = 16 * 1024, kRoom = 64 * 1024;
        static_assert(kBlock + (kFetchWindow + 2) * kFetchPiece <= kRoom);
        enum class Step : std::uint8_t
        {
            Waiting, ///< for more of it
            Wrote,   ///< a block (one a call)
            Written, ///< all of it is on the card, to be read back (DlStore's)
            Checking, ///< ... and is being (DlStore's)
            Whole,   ///< all of it, and right: `file` goes in the list
            Wrong,   ///< all of it, but not what was offered: begin again
            NoCard,  ///< the card would not take it
        };

        FetchTaking take;
        DlFile file;
        DlCipher cipher;
        std::uint8_t *room = nullptr; ///< kRoom bytes, the caller's
        std::uint32_t written = 0;
        std::uint32_t sum = 0;

        /// File `index` of the offer, from its start, into a new file on the
        /// card. (`nonce`: a new one each time, one begun again too.)
        HL_DL_CODE void begin(const DlOffered &offered, int index, const DlKey &key, const DlNonce &nonce, std::uint8_t *into)
        {
            take.want(FetchFrom::SetFile, static_cast<std::uint32_t>(index));
            file = DlFile();
            std::memcpy(file.path, offered.path, kDlPathMost);
            file.bytes = offered.bytes;
            file.crc = offered.crc;
            file.nonce = nonce;
            cipher.begin(key, nonce);
            room = into;
            written = 0;
            sum = kCrcStart;
        }
        /// A piece heard. False: the host's file is no longer the one it
        /// offered (what it has to give is to be asked for again).
        HL_DL_CODE bool heard(const FetchHead &head)
        {
            if (!take.isFor(head))
                return true;
            if (head.packed != file.bytes || head.crc != file.crc)
                return false;
            if (!take.known)
                take.begin(head);
            // (The host let go of it and began it again: what has come is
            // still good, and the answer says so.)
            take.id = head.id;
            std::uint32_t at = 0;
            if (!take.fits(head, at) || at + static_cast<std::uint32_t>(head.count) > written + kRoom)
                return true;
            const std::uint32_t into = at % kRoom;
            const std::uint32_t count = static_cast<std::uint32_t>(head.count);
            const std::uint32_t first = count < kRoom - into ? count : kRoom - into;
            std::memcpy(room + into, head.data, first);
            std::memcpy(room, head.data + first, count - first);
            take.mark(head);
            return true;
        }
        /// Once a frame: a block of it, encrypted, to `write(data, size)`,
        /// which says whether the card took it. In order, from its start.
        template <class Write>
        HL_DL_CODE Step step(Write &&write)
        {
            if (!take.known)
                return Step::Waiting;
            const std::uint32_t come = take.whole() ? file.bytes : take.base * static_cast<std::uint32_t>(kFetchPiece);
            const std::uint32_t ready = come - written;
            if (ready >= kBlock || (take.whole() && ready > 0))
            {
                const std::uint32_t some = ready < kBlock ? ready : kBlock;
                std::uint8_t *data = room + written % kRoom;
                sum = crc32Update(sum, data, some);
                cipher.crypt(written, data, some);
                if (!write(static_cast<const std::uint8_t *>(data), some))
                    return Step::NoCard;
                written += some;
                return Step::Wrote;
            }
            if (!take.whole())
                return Step::Waiting;
            return crc32Finish(sum) == file.crc ? Step::Whole : Step::Wrong;
        }
    };

    /// How far `had` of `all` is, as a guest says it and the host reads it.
    HL_DL_CODE inline int dlPermille(std::uint32_t had, std::uint32_t all)
    {
        const std::uint32_t part = all / 1000;
        const std::uint32_t mille = had >= all || part == 0 ? 1000 : had / part;
        return mille < 1000 ? static_cast<int>(mille) : 1000;
    }
    /// How far a content is through the offer, in a thousandth of it all: a
    /// console that says it has so much can play it.
    HL_DL_CODE inline int dlPermilleOf(const DlOffer &offer, DlContent content)
    {
        std::uint32_t all = 0, to = 0;
        for (int n = 0; n < offer.count; ++n)
        {
            all += offer.files[n].bytes;
            to = offer.files[n].content <= content ? all : to;
        }
        return dlPermille(to, all);
    }

    // ----------------------------------------------- the host: who has got how far
    /// What each console says of its copy (NetEventType::MapHave's words), and
    /// when there is nobody left to send to.
    struct DlGiving
    {
        static constexpr std::uint8_t kUnheard = 0xFF;
        /// Nobody left for this long (vblanks), one of them with a demo: done.
        static constexpr std::uint32_t kLastVblanks = 4 * 60;
        std::uint8_t says[kNetPlayers] = {};
        std::uint16_t permille[kNetPlayers] = {};
        unsigned here = 0;
        int given = 0; ///< left with a demo they can play
        std::uint32_t emptyAt = 0;

        HL_DL_CODE void begin(std::uint32_t now)
        {
            *this = DlGiving();
            emptyAt = now;
        }
        HL_DL_CODE void heard(int c, std::uint8_t what, int mille)
        {
            if (c < 1 || c >= kNetPlayers)
                return;
            says[c] = what;
            permille[c] = static_cast<std::uint16_t>(what == kMapHaveYes ? 1000 : mille < 0 ? 0 : mille > 1000 ? 1000 : mille);
        }
        /// Once a frame: who is there. `playable`: how far the first demo is.
        HL_DL_CODE void frame(unsigned present, int playable, std::uint32_t now)
        {
            for (int c = 1; c < kNetPlayers; ++c)
            {
                const unsigned bit = 1u << c;
                if ((present & bit) != 0 && (here & bit) == 0)
                {
                    says[c] = kUnheard;
                    permille[c] = 0;
                }
                else if ((present & bit) == 0 && (here & bit) != 0 && says[c] != kUnheard && permille[c] >= playable)
                    ++given;
            }
            here = present;
            if ((present & ~1u) != 0)
                emptyAt = now;
        }
        HL_DL_CODE bool done(std::uint32_t now) const { return given > 0 && now - emptyAt >= kLastVblanks; }
    };

    // ------------------------------------------------------- the host: what each comes to
    /// What the host's files come to, kept on its card: thirty megabytes take
    /// ten seconds to read. Good for a file of the same length and date.
    struct DlSums
    {
        static constexpr int kMost = 64;
        struct One
        {
            std::uint32_t path = 0, bytes = 0, when = 0, crc = 0;
        };
        One all[kMost];
        int next = 0; ///< the one a new one takes the place of

        HL_DL_CODE bool find(const char *path, std::uint32_t bytes, std::uint32_t when, std::uint32_t &crc) const
        {
            const std::uint32_t name = nameHash(path);
            for (const One &one : all)
            {
                if (one.bytes != 0 && one.path == name && one.bytes == bytes && one.when == when)
                {
                    crc = one.crc;
                    return true;
                }
            }
            return false;
        }
        HL_DL_CODE void put(const char *path, std::uint32_t bytes, std::uint32_t when, std::uint32_t crc)
        {
            const One now{nameHash(path), bytes, when, crc};
            for (One &one : all)
            {
                if (one.bytes != 0 && one.path == now.path)
                {
                    one = now;
                    return;
                }
            }
            all[next] = now;
            next = (next + 1) % kMost;
        }
    };
    inline constexpr int kDlSumsBytes = 8 + DlSums::kMost * 16 + 4;
    HL_DL_CODE inline void dlSumsWrite(const DlSums &sums, std::uint8_t (&bytes)[kDlSumsBytes])
    {
        detail::NetOut out{bytes, bytes + sizeof(bytes)};
        out.bytes("HLDS", 4);
        out.u8(1);
        out.u8(static_cast<std::uint32_t>(sums.next));
        out.u16(0);
        for (const DlSums::One &one : sums.all)
        {
            out.u32(one.path);
            out.u32(one.bytes);
            out.u32(one.when);
            out.u32(one.crc);
        }
        out.u32(crc32Finish(crc32Update(kCrcStart, bytes, sizeof(bytes) - 4)));
    }
    /// False: not one, or damaged (the files are read again).
    HL_DL_CODE inline bool dlSumsRead(const std::uint8_t *bytes, int size, DlSums &sums)
    {
        if (size != kDlSumsBytes || std::memcmp(bytes, "HLDS", 4) != 0 || bytes[4] != 1 || bytes[5] >= DlSums::kMost ||
            crc32Finish(crc32Update(kCrcStart, bytes, kDlSumsBytes - 4)) != detail::dlWord(bytes + kDlSumsBytes - 4))
            return false;
        sums.next = bytes[5];
        detail::NetIn in{bytes + 8, bytes + size - 4};
        for (DlSums::One &one : sums.all)
        {
            one.path = in.u32();
            one.bytes = in.u32();
            one.when = in.u32();
            one.crc = in.u32();
        }
        return true;
    }
} // namespace hldata
