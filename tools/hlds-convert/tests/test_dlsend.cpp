// A demo's files sent to consoles that keep them (shared/HlDlSend.hpp): three
// guests, a radio that loses frames, and what is on each one's card after.

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <map>
#include <memory>
#include <random>
#include <set>
#include <string>
#include <vector>

#include "HlDlSaves.hpp"
#include "HlDlShelf.hpp"
#include "HlDlStore.hpp"

using namespace hldata;

namespace
{
    int g_failures = 0;
    void check(bool ok, const char *what)
    {
        if (!ok)
        {
            std::printf("FAIL: %s\n", what);
            ++g_failures;
        }
    }
    using Bytes = std::vector<std::uint8_t>;
    std::mt19937 g_dice(8);
    std::uint32_t roll(std::uint32_t below) { return static_cast<std::uint32_t>(g_dice() % below); }
    Bytes made(std::size_t size)
    {
        Bytes out(size);
        for (std::uint8_t &b : out)
            b = static_cast<std::uint8_t>(g_dice());
        return out;
    }
    std::uint32_t sum(const Bytes &bytes) { return crc32(bytes.data(), bytes.size()); }
    DlRandom &chance()
    {
        static DlRandom random;
        while (!random.ready())
        {
            const std::uint32_t some = g_dice();
            random.stir(&some, sizeof(some));
        }
        return random;
    }

    /// The host: its files, and what it sends of them as NetGame does.
    struct Host
    {
        std::vector<Bytes> files;
        DlOffer offer;
        FetchHost fetch;
        int pieces = 0;

        void add(DlContent content, const char *path, std::size_t size)
        {
            Bytes bytes = made(size);
            check(offer.add(content, path, static_cast<std::uint32_t>(bytes.size()), sum(bytes)), "offered");
            files.push_back(std::move(bytes));
        }
        /// A frame's sendings.
        std::vector<Bytes> frame()
        {
            fetch.frame();
            int who = 0;
            FetchHost::Asked asked;
            while (fetch.nextAsked(who, asked))
            {
                if (asked.from == FetchFrom::SetFile && asked.what < files.size())
                {
                    const DlOffered &file = offer.files[asked.what];
                    fetch.begin(who, asked, 0, file.bytes, file.bytes, file.crc, 0);
                }
            }
            std::vector<Bytes> out;
            for (int n = 0; n < 2; ++n)
            {
                FetchHost::Sending *s = nullptr;
                std::uint32_t index = 0;
                if (!fetch.next(s, index))
                    break;
                const Bytes &file = files[s->head.what];
                const std::uint32_t at = index * kFetchPiece;
                FetchHead head = s->head;
                head.index = static_cast<std::uint16_t>(index);
                head.count = static_cast<int>(std::min<std::size_t>(kFetchPiece, file.size() - at));
                Bytes bytes(kNetCmdBytes);
                bytes.resize(static_cast<std::size_t>(fetchWrite(head, file.data() + at, bytes.data())));
                check(!bytes.empty(), "a piece fits a frame");
                out.push_back(std::move(bytes));
                ++pieces;
            }
            return out;
        }
    };

    /// A guest's card, which may lose its power: after `left` more bytes (or
    /// doings) nothing more is done, though it is not said.
    struct Card
    {
        std::map<std::string, Bytes> files;
        std::set<std::string> folders;
        long left = -1;       ///< -1: it does not
        std::size_t most = 0; ///< what it has room for; 0: all
        std::string open;

        bool power(long cost)
        {
            if (left < 0)
                return true;
            const bool on = left >= cost;
            left = on ? left - cost : 0;
            return on;
        }
        std::size_t used() const
        {
            std::size_t all = 0;
            for (const auto &[name, bytes] : files)
                all += bytes.size();
            return all;
        }
        int read(const char *path, std::uint8_t *to, int size)
        {
            const auto at = files.find(path);
            if (at == files.end() || static_cast<int>(at->second.size()) > size)
                return -1;
            std::copy(at->second.begin(), at->second.end(), to);
            return static_cast<int>(at->second.size());
        }
        bool put(const std::string &path, const std::uint8_t *from, std::size_t size)
        {
            check(folders.count(path.substr(0, path.rfind('/'))) == 1, "in a folder that is there");
            if (most != 0 && used() + size > most)
                return false;
            const std::size_t some = left < 0 ? size : std::min(size, static_cast<std::size_t>(left));
            files[path].insert(files[path].end(), from, from + some);
            power(static_cast<long>(size));
            return true;
        }
        bool write(const char *path, const std::uint8_t *from, int size)
        {
            if (!power(1))
                return true;
            files[path].clear();
            return put(path, from, static_cast<std::size_t>(size));
        }
        void remove(const char *path)
        {
            if (power(1))
                files.erase(path);
        }
        void folder(const char *path)
        {
            if (power(1))
                folders.insert(path);
        }
        bool create(const char *path)
        {
            check(open.empty(), "one file at a time");
            open = path;
            if (power(1))
                files[path].clear();
            return true;
        }
        bool append(const std::uint8_t *from, std::uint32_t size) { return put(open, from, size); }
        bool close()
        {
            check(!open.empty(), "a file to close");
            // (A card that has kept a byte of it wrong.)
            if (rots > 0 && !files[open].empty())
            {
                --rots;
                files[open][roll(static_cast<std::uint32_t>(files[open].size()))] ^= 0x10;
            }
            open.clear();
            return true;
        }
        int rots = 0; ///< files it is to get wrong
        std::string backOf;
        std::size_t backAt = 0;
        bool again(const char *path)
        {
            check(open.empty() && backOf.empty(), "one file at a time, to read back");
            backOf = path;
            backAt = 0;
            return true;
        }
        bool back(std::uint8_t *to, std::uint32_t size)
        {
            // (Its power off, it is gone with the rest: nothing more is written.)
            const Bytes &bytes = files[backOf];
            if (bytes.size() - backAt < size)
                return false;
            std::copy_n(bytes.begin() + static_cast<std::ptrdiff_t>(backAt), size, to);
            backAt += size;
            return true;
        }
        void backDone()
        {
            check(!backOf.empty(), "a file read back");
            backOf.clear();
        }
        int size(const char *path)
        {
            const auto at = files.find(path);
            return at == files.end() ? -1 : static_cast<int>(at->second.size());
        }
        bool rename(const char *from, const char *to)
        {
            if (!power(1))
                return true;
            check(files.count(from) == 1 && files.count(to) == 0, "a name for a file that is there");
            files[to] = files[from];
            files.erase(from);
            return true;
        }
        template <class Name>
        void each(const char *folder, Name &&name)
        {
            const std::string in = std::string(folder) + "/";
            const auto one = [&](const std::string &path)
            {
                return path.compare(0, in.size(), in) != 0 || path.find('/', in.size()) != std::string::npos ||
                       name(path.c_str() + in.size());
            };
            for (const std::string &path : folders)
            {
                if (!one(path))
                    return;
            }
            for (const auto &[path, bytes] : files)
            {
                if (!one(path))
                    return;
            }
        }
        void removeFolder(const char *folder)
        {
            bool empty = true;
            each(folder, [&](const char *) { return empty = false; });
            if (empty && power(1))
                folders.erase(folder);
        }
    };

    /// A guest, its card, and its radio.
    struct Guest
    {
        int seat = 1;
        Card card;
        DlGuestKeys keys;
        std::unique_ptr<DlStore<Card>> store;
        DlOffer offer;
        Bytes room = Bytes(DlTaking::kRoom);
        int quiet = 0;
        std::uint32_t day = 100;
        bool failed = false;
        int wrong = 0, filesCame = 0;

        void start(std::uint8_t contents = kDlContentsMask)
        {
            card.left = -1;
            card.open.clear();
            card.backOf.clear();
            store = std::make_unique<DlStore<Card>>();
            check(store->open(card, keys, contents, day, chance(), room.data()), "its folder");
        }
        int wanted() const
        {
            DlSets sets;
            store->view(sets);
            return dlNextWanted(offer, sets);
        }
        void frame(FetchHost &host, bool lossy)
        {
            if (store == nullptr || failed)
                return;
            if (store->index < 0)
            {
                const int next = wanted();
                if (next < 0)
                    return;
                if (!store->begin(offer.files[next], next))
                {
                    failed = true;
                    return;
                }
                host.ask(seat, FetchFrom::SetFile, static_cast<std::uint32_t>(next));
                quiet = 0;
            }
            const int file = store->index;
            const DlTaking::Step step = store->step();
            const FetchTaking &take = store->taking.take;
            if (step == DlTaking::Step::NoCard)
                failed = true;
            else if (step == DlTaking::Step::Wrong)
            {
                ++wrong;
                host.ask(seat, FetchFrom::SetFile, static_cast<std::uint32_t>(file));
                quiet = 0;
            }
            else if (take.known && !(lossy && roll(5) == 0))
            {
                std::uint8_t reply[kNetReplyBytes];
                const int size = fetchHaveWrite(take.id, take.base, take.have, reply);
                std::uint8_t id = 0;
                std::uint32_t base = 0;
                std::uint64_t bits = 0;
                check(fetchHaveRead(reply, size, id, base, bits), "its answer");
                host.have(seat, id, base, bits);
            }
            if (step == DlTaking::Step::Whole)
                ++filesCame;
            else if (step == DlTaking::Step::Written || step == DlTaking::Step::Checking)
                quiet = 0;
            else if (++quiet > 180)
            {
                quiet = 0;
                host.ask(seat, FetchFrom::SetFile, static_cast<std::uint32_t>(file));
            }
        }
        void heard(const Bytes &bytes)
        {
            FetchHead head;
            if (store == nullptr || failed || store->index < 0 || !fetchRead(bytes.data(), static_cast<int>(bytes.size()), head))
                return;
            if (store->taking.take.isFor(head))
                quiet = 0;
            check(store->taking.heard(head), "the file offered");
        }
        bool done() const { return store != nullptr && wanted() < 0; }
        /// A file as the game would read it.
        bool read(DlContent content, const char *path, Bytes &bytes)
        {
            char at[DlStore<Card>::kPath];
            DlCipher cipher;
            std::uint32_t size = 0;
            if (!store->where(content, path, at, sizeof(at), cipher, size) || card.files.count(at) == 0)
                return false;
            bytes = card.files[at];
            if (bytes.size() != size)
                return false;
            cipher.crypt(0, bytes.data(), bytes.size());
            return true;
        }
        /// What its card has, once it is switched on again.
        bool right(const Host &host)
        {
            start();
            std::size_t bins = 0;
            for (const auto &[name, bytes] : card.files)
                bins += name.find(".bin") != std::string::npos ? 1 : 0;
            bool all = bins == static_cast<std::size_t>(host.offer.count);
            for (int n = 0; n < host.offer.count; ++n)
            {
                Bytes bytes;
                all = all && read(host.offer.files[n].content, host.offer.files[n].path, bytes) &&
                      bytes == host.files[static_cast<std::size_t>(n)];
                for (const auto &[name, kept] : card.files)
                    all = all && kept != host.files[static_cast<std::size_t>(n)];
            }
            return all;
        }
    };

    void fill(Host &host)
    {
        host.add(kDlCommon, "common.npac", 260001);
        host.add(kDlUplink, "maps/hldemo1.npac", 180000);
        host.add(kDlUplink, "maps/hldemo2.npac", 16384);
        host.add(kDlUplink, "dlplay/boss.dsl", 599);
        host.add(kDlUplink, "music/track03.hsd", 600);
        host.add(kDlHazard, "maps/t0a0.npac", 65536);
        host.add(kDlHazard, "maps/t0a0a.npac", 90011);
    }

    void threeGuests(bool lossy, int *pieces)
    {
        Host host;
        fill(host);
        std::uint32_t all = 0;
        for (const Bytes &file : host.files)
            all += static_cast<std::uint32_t>(fetchPieces(static_cast<std::uint32_t>(file.size())));
        std::vector<std::unique_ptr<Guest>> guests;
        for (int n = 0; n < 3; ++n)
        {
            auto guest = std::make_unique<Guest>();
            guest->seat = 1 + n;
            guest->keys.make(chance());
            guest->offer = host.offer;
            guest->start();
            guests.push_back(std::move(guest));
        }
        int cuts = 0, frames = 0;
        for (; frames < 200000; ++frames)
        {
            for (const Bytes &bytes : host.frame())
            {
                for (auto &guest : guests)
                {
                    if (!lossy || roll(5) != 0)
                        guest->heard(bytes);
                }
            }
            bool done = true;
            for (auto &guest : guests)
            {
                guest->frame(host.fetch, lossy);
                done = done && guest->done();
            }
            // The second is switched off now and then -- in the middle of
            // whatever its card was doing -- and comes back.
            Guest &second = *guests[1];
            if (lossy && cuts < 6 && second.store != nullptr && second.card.left < 0 && roll(700) == 0)
                second.card.left = static_cast<long>(roll(40000));
            else if (second.store != nullptr && (second.card.left == 0 || (second.card.left > 0 && second.done())))
            {
                second.store.reset();
                host.fetch.forget(2);
                ++cuts;
            }
            else if (second.store == nullptr && roll(100) == 0)
            {
                second.start();
                for (int n = 0; n < host.offer.count; ++n)
                {
                    Bytes bytes;
                    if (second.read(host.offer.files[n].content, host.offer.files[n].path, bytes))
                        check(bytes == host.files[static_cast<std::size_t>(n)], "what it says is whole, is");
                }
            }
            done = done && second.card.left < 0;
            if (done)
                break;
        }
        check(frames < 200000, "all of it came");
        for (auto &guest : guests)
        {
            check(guest->wrong == 0, "nothing came wrong");
            check(guest->right(host), "each has every file, encrypted, and right");
        }
        // Whole files are not sent again for a console switched off.
        check(guests[0]->filesCame == host.offer.count, "each file once");
        // (One more a time it went off, at most: the one it was at.)
        check(guests[1]->filesCame <= host.offer.count + cuts, "what was whole when it went off was kept");
        if (!lossy)
            check(host.pieces < static_cast<int>(all) * 3 / 2, "sent once for all three");
        *pieces = host.pieces;
        std::printf("  %s: %d frames, %d pieces for %u, %d switched off\n", lossy ? "one in five lost" : "nothing lost", frames,
                    host.pieces, static_cast<unsigned>(all), cuts);
        // No two alike: the same file, for two guests.
        auto first = [](Guest &guest)
        {
            char at[DlStore<Card>::kPath];
            DlCipher cipher;
            std::uint32_t size = 0;
            check(guest.store->where(kDlCommon, "common.npac", at, sizeof(at), cipher, size), "there");
            return guest.card.files[at];
        };
        check(first(*guests[0]) != first(*guests[2]), "each its own key");
        DlSets view;
        guests[0]->store->view(view);
        check(guests[0]->done() && dlCardRoom(host.offer, view) == 0, "nothing more wanted");
    }

    void theCardRefuses()
    {
        Host host;
        fill(host);
        Guest guest;
        guest.keys.make(chance());
        guest.offer = host.offer;
        guest.card.most = 100000;
        guest.start();
        for (int frame = 0; frame < 5000 && !guest.failed; ++frame)
        {
            for (const Bytes &bytes : host.frame())
                guest.heard(bytes);
            guest.frame(host.fetch, false);
        }
        check(guest.failed && guest.filesCame == 0, "a full card is said to be one");
        check(guest.card.used() == 0, "and nothing is left of what did not fit");
    }

    void aPieceWrong()
    {
        // Whatever goes wrong on the way: seen when all of it is there.
        Host host;
        host.add(kDlCommon, "common.npac", 50000);
        const Bytes good = host.files[0];
        host.files[0][33333] ^= 4;
        Guest guest;
        guest.keys.make(chance());
        guest.offer = host.offer;
        guest.start();
        for (int frame = 0; frame < 20000 && !guest.done(); ++frame)
        {
            if (guest.wrong > 0)
                host.files[0] = good;
            for (const Bytes &bytes : host.frame())
                guest.heard(bytes);
            guest.frame(host.fetch, false);
        }
        check(guest.wrong >= 1 && guest.done() && guest.right(host), "had again, and right");

        // The host's file changed: told, not taken.
        DlTaking &taking = guest.store->taking;
        taking.begin(host.offer.files[0], 0, guest.keys.keys[0], guest.store->nonces.next(), guest.room.data());
        FetchHead head;
        head.id = 9;
        head.from = FetchFrom::SetFile;
        head.packed = head.raw = 50000;
        head.crc = host.offer.files[0].crc + 1;
        head.count = kFetchPiece;
        head.data = good.data();
        check(!taking.heard(head) && !taking.take.known, "another version is not this one");
        // Far ahead of what is written: not taken, so it comes again.
        head.crc = host.offer.files[0].crc;
        check(taking.heard(head) && taking.take.base == 1, "the first");
        check(taking.heard(head) && taking.take.base == 1, "twice is once");
        head.index = 66;
        taking.heard(head);
        check(taking.take.have == 0, "past the window");
    }

    void theHostBeginsAgain()
    {
        // The host lets go of what it sends (a guest too long unheard), and is
        // asked again: on from where it was, not from the start.
        Host host;
        host.add(kDlCommon, "common.npac", 600 * 600);
        Guest guest;
        guest.keys.make(chance());
        guest.offer = host.offer;
        guest.start();
        int frame = 0;
        for (; frame < 5000 && !guest.done(); ++frame)
        {
            if (frame == 150 || frame == 500)
                host.fetch.stop(), host.fetch.nextId = static_cast<std::uint8_t>(40 + frame / 50);
            for (const Bytes &bytes : host.frame())
                guest.heard(bytes);
            guest.frame(host.fetch, false);
        }
        check(guest.done() && guest.right(host) && host.pieces < 800, "on from where it was");
    }

    void cardSlow()
    {
        // A card that takes nothing for a while: nothing of what is held is
        // written over.
        const Bytes file = made(300000);
        DlOffered one;
        std::strcpy(one.path, "common.npac");
        one.bytes = static_cast<std::uint32_t>(file.size());
        one.crc = sum(file);
        auto taking = std::make_unique<DlTaking>();
        Bytes room(DlTaking::kRoom + 64, 0xEE), out;
        taking->begin(one, 0, DlKey(), DlNonce(), room.data());
        DlTaking::Step step = DlTaking::Step::Waiting;
        for (int frame = 0; frame < 100000 && step != DlTaking::Step::Whole && step != DlTaking::Step::Wrong; ++frame)
        {
            for (int n = 0; n < 8; ++n)
            {
                const std::uint32_t index = taking->take.base + roll(66), at = index * kFetchPiece;
                if (at >= file.size())
                    continue;
                FetchHead head;
                head.id = 1;
                head.from = FetchFrom::SetFile;
                head.packed = head.raw = one.bytes;
                head.crc = one.crc;
                head.index = static_cast<std::uint16_t>(index);
                head.count = static_cast<int>(std::min<std::size_t>(kFetchPiece, file.size() - at));
                head.data = file.data() + at;
                taking->heard(head);
            }
            if (roll(12) == 0)
                step = taking->step([&](const std::uint8_t *data, std::uint32_t size)
                                    { return out.insert(out.end(), data, data + size), true; });
        }
        DlCipher cipher;
        cipher.begin(DlKey(), DlNonce());
        cipher.crypt(0, out.data(), out.size());
        check(step == DlTaking::Step::Whole && out == file, "however late the card is");
        check(std::count(room.end() - 64, room.end(), 0xEE) == 64, "within its room");
    }

    /// Every file of a host's, given to a guest with no radio between them.
    void give(Guest &guest, const Host &host)
    {
        for (int n = guest.wanted(); n >= 0 && !guest.failed; n = guest.wanted())
        {
            const DlOffered &one = host.offer.files[n];
            if (!guest.store->begin(one, n))
            {
                guest.failed = true;
                return;
            }
            DlTaking::Step step = DlTaking::Step::Waiting;
            while (step != DlTaking::Step::Whole && step != DlTaking::Step::NoCard)
            {
                const FetchTaking &take = guest.store->taking.take;
                const std::uint32_t at = take.base * kFetchPiece;
                if (at < one.bytes)
                {
                    FetchHead head;
                    head.id = 1;
                    head.from = FetchFrom::SetFile;
                    head.what = static_cast<std::uint32_t>(n);
                    head.packed = head.raw = one.bytes;
                    head.crc = one.crc;
                    head.index = static_cast<std::uint16_t>(take.base);
                    head.count = static_cast<int>(std::min<std::uint32_t>(kFetchPiece, one.bytes - at));
                    head.data = host.files[static_cast<std::size_t>(n)].data() + at;
                    guest.store->taking.heard(head);
                }
                step = guest.store->step();
                if (guest.card.left == 0)
                    return; // (switched off: nothing more is done)
            }
            guest.failed = step != DlTaking::Step::Whole;
        }
    }

    void theCardSpoils()
    {
        // What the radio brought was right; what the card has of it is not.
        Host host;
        host.add(kDlCommon, "common.npac", 3000);
        host.add(kDlMatch, "maps/crossfire.npac", 90000);
        Guest guest;
        guest.keys.make(chance());
        guest.offer = host.offer;
        guest.start();
        guest.card.rots = 2;
        give(guest, host);
        check(!guest.failed && guest.done() && guest.right(host) && guest.card.rots == 0, "copied again until the card has it right");
        // Found wrong later: let go of, and it alone is had again.
        Bytes bytes;
        guest.store->forgetFile(kDlMatch, "maps/crossfire.npac");
        check(!guest.read(kDlMatch, "maps/crossfire.npac", bytes) && guest.read(kDlCommon, "common.npac", bytes), "that file let go of");
        guest.start();
        check(guest.wanted() == 1, "at the next start too");
        give(guest, host);
        check(guest.done() && guest.right(host), "had again");
        // A card that never has it right is said to be one, and lists none of it.
        guest.store->forgetFile(kDlMatch, "maps/crossfire.npac");
        guest.card.rots = 100;
        give(guest, host);
        check(guest.failed && guest.card.rots == 97, "a bad card is not written to for ever");
        guest.failed = false;
        guest.card.rots = 0;
        guest.start();
        check(guest.wanted() == 1, "and has not the file");
    }

    void cutAnywhere()
    {
        // The host's files change from one time to the next, and the guest is
        // switched off at any doing of any of them.
        Host host;
        host.add(kDlCommon, "common.npac", 3000);
        host.add(kDlUplink, "maps/hldemo1.npac", 20000);
        host.add(kDlUplink, "maps/hldemo2.npac", 100);
        Guest guest;
        guest.keys.make(chance());
        int cuts = 0;
        for (int run = 0; run < 1500; ++run)
        {
            // What it has now.
            Bytes had[3];
            bool has[3];
            guest.offer = host.offer;
            guest.start();
            for (int f = 0; f < 3; ++f)
                has[f] = guest.read(host.offer.files[f].content, host.offer.files[f].path, had[f]);
            const std::uint32_t changed = 1 + roll(7); // (a bit a file)
            for (std::size_t n = 0; n < 3; ++n)
            {
                if ((changed >> n & 1) == 0)
                    continue;
                host.files[n] = made(1 + roll(20000));
                host.offer.files[n].bytes = static_cast<std::uint32_t>(host.files[n].size());
                host.offer.files[n].crc = sum(host.files[n]);
            }
            guest.offer = host.offer;
            guest.day = 100 + static_cast<std::uint32_t>(run);
            guest.start();
            guest.card.left = roll(3) == 0 ? -1 : static_cast<long>(roll(roll(2) == 0 ? 40 : 30000));
            guest.store->seen();
            give(guest, host);
            check(!guest.failed, "its card has room");
            const bool cut = guest.card.left == 0;
            cuts += cut ? 1 : 0;
            guest.start();
            // Each file as it was, or as the host has it now; never one of
            // them gone, nor half of one.
            for (int f = 0; f < 3; ++f)
            {
                Bytes bytes;
                const bool still = guest.read(host.offer.files[f].content, host.offer.files[f].path, bytes);
                check(still || (cut && !has[f]), "what it had it still has");
                check(!still || bytes == host.files[static_cast<std::size_t>(f)] || (cut && has[f] && bytes == had[f]),
                      "whole, one or the other");
            }
            check(cut || guest.done(), "all of it had");
            std::size_t bins = 0, held = 0;
            for (const auto &[name, kept] : guest.card.files)
                bins += name.find(".bin") != std::string::npos ? 1 : 0;
            for (const DlSet &set : guest.store->sets)
            {
                std::uint32_t all = 0;
                for (int f = 0; f < kDlFilesMost; ++f)
                {
                    if (!set.head.holds(f))
                        continue;
                    ++held;
                    all += set.files[f].bytes;
                    Bytes one;
                    check(guest.read(set.head.content, set.files[f].path, one) && sum(one) == set.files[f].crc, "a listed file is right");
                }
                check(all == set.head.bytes, "and their sum");
            }
            check(bins == held, "nothing is left of what was cut short");
        }
        check(cuts > 500, "switched off");
    }

    void keysAndFolders()
    {
        Host host;
        fill(host);
        Guest guest;
        guest.keys.make(chance());
        guest.offer = host.offer;
        guest.start();
        give(guest, host);
        check(guest.done(), "all of it");
        const auto kept = guest.card.files;
        const std::size_t all = kept.size();
        // A session that gives one key: the others' files stay, unread.
        guest.start(1 << kDlCommon | 1 << kDlUplink);
        check(guest.store->have[kDlHazard] == DlStore<Card>::Have::Closed && guest.card.files == kept, "what no key was sent for stays");
        Bytes bytes;
        check(guest.read(kDlUplink, "maps/hldemo1.npac", bytes) && !guest.read(kDlHazard, "maps/t0a0.npac", bytes), "and is not read");
        // The host has made new keys: said, nothing touched, until let go of.
        DlGuestKeys other;
        other.make(chance());
        std::memcpy(other.id, guest.keys.id, kDlIdBytes);
        const DlGuestKeys mine = guest.keys;
        guest.keys = other;
        guest.start();
        check(guest.store->have[kDlUplink] == DlStore<Card>::Have::WrongKey && guest.card.files == kept &&
                  !guest.store->begin(host.offer.files[1], 1),
              "another key's: neither used nor written over");
        guest.store->forget(kDlUplink);
        check(guest.store->have[kDlUplink] == DlStore<Card>::Have::Open && guest.store->begin(host.offer.files[1], 1), "let go of, begun again");
        guest.store->stop();
        guest.keys = mine;
        guest.start();
        check(guest.read(kDlHazard, "maps/t0a0.npac", bytes) && !guest.read(kDlUplink, "maps/hldemo1.npac", bytes), "that one alone");
        // Another version of one: the first goes at once, not at the next start.
        host.files[0] = made(777);
        host.offer.files[0].bytes = 777;
        host.offer.files[0].crc = sum(host.files[0]);
        guest.offer = host.offer;
        const std::size_t before = guest.card.files.size();
        check(guest.store->begin(host.offer.files[0], 0), "another version");
        guest.store->stop();
        guest.store->forget(kDlHazard);
        guest.start();
        const std::size_t bare = guest.card.files.size();
        check(bare < before, "one content less");
        give(guest, host);
        const std::size_t full = guest.card.files.size();
        guest.start();
        check(guest.done() && guest.card.files.size() == full, "nothing was left for the next start to find");
        // Let go of all: nothing is left, and nothing but ours goes.
        std::string folder = kept.begin()->first;
        folder = folder.substr(0, folder.rfind('/'));
        guest.card.files[folder + "/holiday.jpg"] = Bytes(5);
        for (int c = 0; c < kDlContents; ++c)
            guest.store->forget(static_cast<DlContent>(c));
        check(guest.card.files.size() == 1 && all > 1, "what is not ours is left");
        // Another host has another folder.
        guest.keys.make(chance());
        guest.start();
        give(guest, host);
        check(guest.done() && guest.card.files.size() > 1, "another host's");
        std::set<std::string> folders;
        for (const auto &[path, some] : guest.card.files)
            folders.insert(path.substr(0, path.rfind('/')));
        check(folders.size() == 2, "each in its own");
        // The host seen: its lists say so, once a day.
        const auto then = guest.card.files;
        guest.start();
        check(guest.store->seen() && guest.card.files == then, "the same day");
        guest.day += 7;
        guest.start();
        check(guest.store->seen() && guest.card.files != then, "another");
        guest.start();
        check(guest.store->sets[kDlUplink].head.day == guest.day && guest.done(), "and all still there");
        // A later version's list, both its files.
        for (auto &[path, some] : guest.card.files)
        {
            if (path.find("/1.s") == std::string::npos)
                continue;
            some[4] = kDlSetVersion + 1;
            detail::dlPutWord(some.data() + some.size() - 4, crc32(some.data(), some.size() - 4));
        }
        const auto later = guest.card.files;
        guest.start();
        check(guest.store->have[kDlUplink] == DlStore<Card>::Have::Newer && guest.card.files == later, "a later version's is left alone");
    }

    void offers()
    {
        DlOffer offer, back;
        check(offer.add(kDlCommon, "common.npac", 5, 1) && offer.add(kDlUplink, "maps/hldemo1.npac", 6, 2) &&
                  offer.add(kDlUplink, "music/track03.hsd", 7, 3) && offer.add(kDlHazard, "music/track03.hsd", 7, 3) &&
                  offer.add(kDlHazard, "maps/t0a0.npac", 8, 4),
              "a list made");
        check(offer.count == 4 && offer.files[offer.find("music/track03.hsd")].content == kDlUplink, "a track once");
        check(!offer.add(kDlUplink, "maps/hldemo2.npac", 1, 1) && !offer.add(kDlHazard, "maps/hldemo2.npac", 1, 1) &&
                  !offer.add(kDlHazard, "maps/t0a0a.npac", 0, 1) && !offer.add(kDlHazard, "maps/t0a0a.npac", 0xFFFFFFFF, 1),
              "not out of order, nor another's, nor of no length, nor too long");
        std::uint8_t bytes[kDlOfferMostBytes + 1];
        const int size = dlOfferWrite(offer, bytes, sizeof(bytes));
        check(size > 0 && dlOfferRead(bytes, size, back) && back.count == 4, "read back");
        for (int n = 0; n < 4; ++n)
            check(std::memcmp(&offer.files[n], &back.files[n], sizeof(DlOffered)) == 0, "the same");
        for (int n = 0; n < size; ++n)
            check(!dlOfferRead(bytes, n, back) && !dlOfferWrite(offer, bytes, n), "cut short, it is none");
        dlOfferWrite(offer, bytes, sizeof(bytes));
        check(!dlOfferRead(bytes, size + 1, back), "nor with more after it");
        for (int n = 0; n < 30000; ++n)
        {
            std::uint8_t bad[kDlOfferMostBytes + 1];
            std::memcpy(bad, bytes, sizeof(bad));
            for (int times = 1 + static_cast<int>(roll(4)); times > 0; --times)
                bad[6 + roll(static_cast<std::uint32_t>(size - 6))] = static_cast<std::uint8_t>(roll(256));
            if (dlOfferRead(bad, size, back))
            {
                for (int f = 0; f < back.count; ++f)
                    check(dlPathAllowed(back.files[f].content, back.files[f].path) && back.files[f].bytes != 0, "only what may be");
            }
        }
        // The same file said twice.
        DlOffer two;
        two.add(kDlCommon, "common.npac", 5, 1);
        two.files[two.count++] = two.files[0];
        const int doubled = dlOfferWrite(two, bytes, sizeof(bytes));
        check(!dlOfferRead(bytes, doubled, back), "a file twice");
        // As long as there can be.
        DlOffer most;
        for (int n = 0; n < DlOffer::kMost + 1; ++n)
        {
            char path[kDlPathMost];
            std::snprintf(path, sizeof(path), "maps/%037d.npac", n);
            check(most.add(kDlMatch, path, 1, 1) == (n < DlOffer::kMost), "as many as there is room for");
        }
        check(dlOfferWrite(most, bytes, kDlOfferMostBytes) > 0, "the longest fits");

        // What can be played as it comes.
        auto common = std::make_unique<DlSet>(), uplink = std::make_unique<DlSet>(), hazard = std::make_unique<DlSet>();
        uplink->head.content = kDlUplink, hazard->head.content = kDlHazard;
        DlSets sets = {common.get(), uplink.get(), hazard.get(), nullptr, nullptr};
        auto have = [&](DlSet &set, int n)
        {
            DlFile file;
            std::strcpy(file.path, offer.files[n].path);
            file.bytes = offer.files[n].bytes, file.crc = offer.files[n].crc;
            check(set.add(set.freeSlot(), file), "had");
        };
        std::uint32_t had = 0;
        check(dlNextWanted(offer, sets) == 0 && dlToCome(offer, sets, kDlUplink) == 18 && dlToCome(offer, sets, kDlHazard) == 26,
              "all of it");
        check(dlCardRoom(offer, sets) == 4 * 65536 + 2 * 1024 * 1024, "in whole clusters, and some");
        have(*common, 0), have(*uplink, 1);
        check(!dlReady(offer, sets, kDlUplink) && dlToCome(offer, sets, kDlUplink, &had) == 7 && had == 11, "nearly");
        have(*uplink, 2);
        check(dlReady(offer, sets, kDlUplink) && !dlReady(offer, sets, kDlHazard) && !dlReady(offer, sets, kDlBootCamp),
              "the first can be played before the second is there");
        have(*hazard, 3);
        check(dlReady(offer, sets, kDlHazard) && dlNextWanted(offer, sets) == -1, "and the second");
        // The host's own changed since: that one alone is wanted.
        offer.files[1].crc ^= 1;
        check(dlNextWanted(offer, sets) == 1 && !dlReady(offer, sets, kDlUplink), "a new version of one");
    }

    void sums()
    {
        auto sums = std::make_unique<DlSums>(), back = std::make_unique<DlSums>();
        std::uint32_t crc = 0;
        for (int n = 0; n < 80; ++n)
            sums->put(("maps/" + std::to_string(n)).c_str(), 10u + static_cast<std::uint32_t>(n), 7, 100u + static_cast<std::uint32_t>(n));
        sums->put("maps/79", 90, 8, 1);
        check(sums->find("maps/79", 90, 8, crc) && crc == 1 && !sums->find("maps/79", 89, 7, crc) && !sums->find("maps/0", 10, 7, crc) &&
                  sums->find("maps/40", 50, 7, crc) && crc == 140,
              "what each came to, for that length and date");
        check(!sums->find("maps/40", 51, 7, crc) && !sums->find("maps/40", 50, 9, crc), "and no other");
        static std::uint8_t bytes[kDlSumsBytes];
        dlSumsWrite(*sums, bytes);
        check(dlSumsRead(bytes, sizeof(bytes), *back) && std::memcmp(back.get(), sums.get(), sizeof(DlSums)) == 0, "kept");
        bool caught = true;
        for (int n = 0; n < kDlSumsBytes; ++n)
        {
            bytes[n] ^= 1;
            caught = caught && !dlSumsRead(bytes, sizeof(bytes), *back) && !dlSumsRead(bytes, n, *back);
            bytes[n] ^= 1;
        }
        check(caught, "damaged, it is not believed");
    }
    /// Who has got how far, and when the host may close.
    void giving()
    {
        DlOffer offer;
        check(offer.add(kDlCommon, "common.npac", 5000000, 1) && offer.add(kDlUplink, "maps/hldemo1.npac", 6000000, 2) &&
                  offer.add(kDlUplink, "music/track03.hsd", 9000001, 3) && offer.add(kDlHazard, "maps/t0a0.npac", 5000000, 4),
              "an offer");
        const int playable = dlPermilleOf(offer, kDlUplink);
        check(playable == 800 && dlPermille(20000001, 25000001) == 800 && dlPermille(19974999, 25000001) == 798 &&
                  dlPermilleOf(offer, kDlHazard) == 1000 && dlPermille(25000001, 25000001) == 1000 && dlPermilleOf(offer, kDlCommon) == 200,
              "how far each demo is");
        DlGiving all;
        std::uint32_t now = 0xFFFFFF00u; // (the count goes round)
        all.begin(now);
        const auto pass = [&](unsigned present, std::uint32_t frames)
        {
            for (std::uint32_t n = 0; n < frames; ++n)
                all.frame(present, playable, ++now);
        };
        pass(1, 5000);
        check(!all.done(now), "nobody has come: it waits for them");
        pass(1 | 2 | 4, 10);
        all.heard(1, kMapHaveGetting, 300);
        all.heard(2, kMapHaveGetting, playable);
        all.heard(0, kMapHaveYes, 0);
        all.heard(kNetPlayers, kMapHaveYes, 0);
        pass(1 | 2, 5000);
        check(all.given == 1 && !all.done(now), "one gone with a demo, one still being sent it");
        pass(1, 5000);
        check(all.given == 1 && all.done(now), "the other gone without: over");
        all.begin(now);
        pass(1 | 2, 10);
        all.heard(1, kMapHaveCannot, 0);
        pass(1, 5000);
        check(all.given == 0 && !all.done(now), "gone with nothing: more may come");
        pass(1 | 2, 1);
        check(all.says[1] == DlGiving::kUnheard, "back again: nothing said yet");
        all.heard(1, kMapHaveYes, 0);
        pass(1, DlGiving::kLastVblanks - 1);
        check(!all.done(now), "a moment for another");
        pass(1 | 8, 1);
        pass(1, DlGiving::kLastVblanks + 1);
        check(all.done(now) && all.given == 1, "then over");
    }
    /// A demo's progress on the guest's own card.
    void progress()
    {
        Card card;
        card.folders.insert(kDlFolder);
        DlSaves<Card> saves;
        saves.begin(card, kDemoUplink);
        const auto put = [&](std::uint32_t what, const Bytes &bytes)
        {
            bool good = false;
            int frames = 1;
            while (!saves.step(what, bytes.data(), static_cast<std::uint32_t>(bytes.size()), good))
                ++frames;
            check(frames <= static_cast<int>(bytes.size() / DlSaves<Card>::kBlock) + 2 + kDemoMapsMost, "a block a frame");
            return good;
        };
        const auto has = [&](std::uint32_t what, const Bytes &bytes)
        {
            Bytes back(bytes.size());
            return saves.size(what) == static_cast<int>(bytes.size()) && saves.read(what, back.data(), static_cast<int>(back.size())) && back == bytes;
        };
        const auto save = [](const char *map, std::uint32_t seconds)
        {
            SaveData data;
            SaveHeading heading;
            std::snprintf(heading.map, sizeof(heading.map), "%s", map);
            heading.playSeconds = seconds;
            Bytes bytes = writeSave(data, heading);
            bytes.resize(bytes.size() + 40000 + roll(3000)); // (as long as one is)
            return bytes;
        };
        const std::uint32_t one = nameHash("hldemo1"), two = nameHash("hldemo2"), three = nameHash("hldemo3");
        const Bytes a = made(70000), b = made(1), automatic = save("hldemo2", 60), slot = save("hldemo2", 754);
        check(saves.size(kDemoFileAuto) < 0 && saves.word(0) == 0, "nothing kept yet");
        check(put(one, a) && put(two, b) && put(kDemoFileAuto, automatic) && put(kDemoFileSlot1 + 1, slot), "kept");
        check(has(one, a) && has(two, b) && has(kDemoFileAuto, automatic) && has(kDemoFileSlot1 + 1, slot), "as they were");
        const std::uint16_t word = saves.word(1);
        check((word & kDemoSlotHeld) != 0 && demoSlotPlace(word) == 2 && demoSlotMinutes(word) == 12 && saves.word(0) == 0, "what a slot holds");
        check(!put(nameHash("t0a0"), a) && !put(nameHash("c1a0"), a), "another game's map is not kept");
        // On, past where the slot was made.
        const Bytes a2 = made(80000), c = made(500);
        check(put(one, a2) && put(three, c) && put(kDemoFileArrival, automatic), "further on");
        check(!saves.back(0) && has(one, a2), "a slot with nothing in it changes nothing");
        check(saves.back(1) && has(one, a) && has(two, b) && saves.size(three) < 0 && has(kDemoFileAuto, slot) &&
                  saves.size(kDemoFileArrival) < 0,
              "gone back to: the maps as they were then");
        saves.again();
        check(saves.size(one) < 0 && saves.size(kDemoFileAuto) < 0 && has(kDemoFileSlot1 + 1, slot) && saves.back(1) && has(one, a),
              "begun again: the slots stay");
        for (const auto &[name, bytes] : card.files)
            check(name.find(".new") == std::string::npos, "nothing half-written is left");
        // The other demo's are its own.
        DlSaves<Card> other;
        other.begin(card, kDemoHazard);
        check(other.size(kDemoFileAuto) < 0 && other.word(1) == 0, "the other demo has none of it");
        // A card that is full: what was there stays.
        card.most = card.used() + 20000;
        check(!put(one, a2) && has(one, a), "no room: the last is kept");
        card.most = 0;
        // The power gone, anywhere: a file is the last or the new one, whole
        // -- or, between the two, gone; never a part of one.
        for (int run = 0; run < 400; ++run)
        {
            check(put(kDemoFileAuto, automatic), "again");
            card.left = static_cast<long>(roll(static_cast<std::uint32_t>(slot.size()) + 6));
            put(kDemoFileAuto, slot);
            card.left = -1;
            card.open.clear();
            saves.begin(card, kDemoUplink);
            check(has(kDemoFileAuto, automatic) || has(kDemoFileAuto, slot) || saves.size(kDemoFileAuto) < 0, "whole, or not there");
        }
    }

    /// What a card has of many hosts, with no key: read, cleaned, let go of.
    void shelf()
    {
        Host host;
        fill(host);
        Guest guest;
        guest.offer = host.offer;
        const auto from = [&](std::uint32_t day)
        {
            guest.keys.make(chance());
            guest.day = day;
            guest.start();
            give(guest, host);
            check(guest.done(), "a host's files");
            return guest.keys;
        };
        const DlGuestKeys old = from(60), last = from(80), mine = from(100);
        std::uint8_t room[kDlSetMost];
        DlShelf shelf;
        const auto read = [&]() { shelf.read(guest.card, room); };
        const auto find = [&](const DlGuestKeys &keys)
        {
            for (int n = 0; n < shelf.count; ++n)
            {
                if (shelf.hosts[n].is(keys.id))
                    return n;
            }
            return -1;
        };
        std::uint32_t all = 0, common = 0;
        for (const DlOffered &file : host.offer.files)
        {
            all += file.bytes;
            common += file.content == kDlCommon ? file.bytes : 0;
        }
        guest.card.folder("_nds/dl_hl_nds/saves");
        guest.card.folder("_nds/dl_hl_nds/saves/uplink");
        guest.card.files["_nds/dl_hl_nds/saves/uplink/00000001"] = Bytes(9);
        read();
        check(shelf.count == 3 && find(old) >= 0 && find(last) >= 0 && find(mine) >= 0, "each of the hosts, and no other folder");
        const DlShelfHost &one = shelf.hosts[find(last)];
        check(one.day() == 80 && one.bytes() == all && one.there == (1 << kDlCommon | 1 << kDlUplink | 1 << kDlHazard) && one.later == 0,
              "when, how much, and what");
        check(shelf.others(mine.id) == 2 * all && shelf.others(mine.id, 1 << kDlCommon) == 2 * common, "the others'");
        // Room: the oldest first, no more than it takes, and none for nothing.
        check(shelf.roomFrom(50, 50, mine.id) < 0 && shelf.roomFrom(all, 10, mine.id) == find(old) &&
                  shelf.roomFrom(all * 2 + 11, 10, mine.id) < 0,
              "room made");
        // A month: seen the thirtieth day, gone the day after.
        auto kept = guest.card.files;
        shelf.clean(guest.card, 90, mine.id);
        check(shelf.count == 3 && guest.card.files == kept, "nothing of a month old");
        shelf.clean(guest.card, 91, mine.id);
        check(shelf.count == 2 && find(old) < 0 && guest.card.files.size() < kept.size(), "a host not seen for longer");
        read();
        check(shelf.count == 2 && find(old) < 0, "its folder too");
        shelf.clean(guest.card, 5000, mine.id);
        read();
        check(shelf.count == 1 && find(mine) == 0, "but not the one that is there");
        const auto whole = [&](const DlGuestKeys &keys, DlContent content, const char *path)
        {
            Bytes bytes;
            guest.keys = keys;
            guest.start();
            return guest.read(content, path, bytes);
        };
        check(whole(mine, kDlUplink, "maps/hldemo1.npac"), "whose files are read as before");
        // A demo let go of: the other plays. Both: what they share goes too.
        from(100);
        const DlGuestKeys other = guest.keys;
        read();
        shelf.forget(guest.card, find(other), 1 << kDlUplink, mine.id);
        read();
        check(shelf.count == 2 && shelf.hosts[find(other)].there == (1 << kDlCommon | 1 << kDlHazard), "one demo");
        check(whole(other, kDlHazard, "maps/t0a0.npac") && whole(other, kDlCommon, "common.npac") &&
                  !whole(other, kDlUplink, "maps/hldemo1.npac"),
              "the other left whole");
        read();
        shelf.forget(guest.card, find(other), 1 << kDlHazard, mine.id);
        read();
        check(shelf.count == 1 && find(other) < 0, "both");
        shelf.forget(guest.card, find(mine), kDlContentsMask, mine.id);
        char folder[kDlNameMost];
        dlFolderName(mine.id, folder);
        check(shelf.count == 0 && guest.card.files.size() == 1 && guest.card.folders.count(std::string(kDlFolder) + "/" + folder) == 1,
              "all of it but the saves, and the folder in use");
        // Files cut short in a host's that is not there, and what is not ours.
        const DlGuestKeys cut = from(100);
        kept = guest.card.files;
        dlFolderName(cut.id, folder);
        const std::string in = std::string(kDlFolder) + "/" + folder + "/";
        guest.card.files[in + "105.bin"] = Bytes(50);
        guest.card.files[in + "43f.bin"] = Bytes(50);
        read();
        shelf.clean(guest.card, 100, mine.id);
        check(guest.card.files == kept, "what was cut short");
        guest.card.files[in + "holiday.jpg"] = Bytes(5);
        shelf.clean(guest.card, 200, mine.id);
        check(find(cut) < 0 && guest.card.files.size() == 2 && guest.card.folders.count(in.substr(0, in.size() - 1)) == 1,
              "what is not ours stays, in its folder");
        // A later version's: not for its age, nor for room; if it is asked.
        const DlGuestKeys later = from(100);
        for (auto &[path, some] : guest.card.files)
        {
            if (path.find(".se") == std::string::npos)
                continue;
            some[4] = kDlSetVersion + 1;
            detail::dlPutWord(some.data() + some.size() - 4, crc32(some.data(), some.size() - 4));
        }
        read();
        kept = guest.card.files;
        shelf.clean(guest.card, 5000, mine.id);
        check(find(later) >= 0 && shelf.hosts[find(later)].later == shelf.hosts[find(later)].there && guest.card.files == kept &&
                  shelf.roomFrom(100, 0, mine.id) < 0,
              "a later version's is left alone");
        shelf.forget(guest.card, find(later), kDlContentsMask, mine.id);
        check(guest.card.files.size() == 2, "until it is let go of");
        // More hosts than it can say, and the power gone at any doing.
        for (int n = 0; n < DlShelf::kMost + 3; ++n)
            from(100);
        read();
        check(shelf.count == DlShelf::kMost, "as many as it has places for");
        for (int run = 0; run < 200; ++run)
        {
            from(100);
            const DlGuestKeys keys = guest.keys;
            guest.card.left = static_cast<long>(roll(30));
            DlShelf now;
            now.read(guest.card, room);
            for (int n = 0; n < now.count; ++n)
            {
                if (now.hosts[n].is(keys.id))
                {
                    now.forget(guest.card, n, 1 << kDlUplink, nullptr);
                    break;
                }
            }
            guest.card.left = -1;
            guest.keys = keys;
            guest.start();
            Bytes bytes;
            for (int f = 0; f < host.offer.count; ++f)
            {
                const DlOffered &file = host.offer.files[f];
                const bool there = guest.read(file.content, file.path, bytes);
                check(there ? bytes == host.files[static_cast<std::size_t>(f)] : file.content == kDlUplink, "all of a file or none, the others whole");
            }
            for (int c = 0; c < kDlContents; ++c)
                guest.store->forget(static_cast<DlContent>(c));
            dlFolderName(keys.id, folder);
            guest.card.removeFolder((std::string(kDlFolder) + "/" + folder).c_str());
        }
    }
} // namespace

int main()
{
    shelf();
    progress();
    giving();
    offers();
    sums();
    cardSlow();
    theCardSpoils();
    cutAnywhere();
    keysAndFolders();
    theCardRefuses();
    theHostBeginsAgain();
    aPieceWrong();
    int pieces = 0;
    threeGuests(false, &pieces);
    for (int run = 0; run < 12; ++run)
        threeGuests(true, &pieces);
    if (g_failures == 0)
        std::printf("dlsend: all good\n");
    return g_failures == 0 ? 0 : 1;
}
