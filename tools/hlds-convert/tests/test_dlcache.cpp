// What a console sent the game keeps of it on its card (shared/HlDlCache.hpp),
// and what it is encrypted with (shared/HlDlCrypt.hpp).

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <map>
#include <memory>
#include <random>
#include <set>
#include <string>
#include <vector>

#include "HlDlCache.hpp"
#include "HlDlCrypt.hpp"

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
    std::mt19937 g_dice(20261223);
    std::uint32_t roll(std::uint32_t below) { return static_cast<std::uint32_t>(g_dice() % below); }
    Bytes made(std::size_t size)
    {
        Bytes out(size);
        for (std::uint8_t &b : out)
            b = static_cast<std::uint8_t>(g_dice());
        return out;
    }
    Bytes hex(const char *text)
    {
        Bytes out;
        for (const char *c = text; c[0] != 0 && c[1] != 0; c += c[2] == ' ' ? 3 : 2)
        {
            unsigned value = 0;
            std::sscanf(c, "%2x", &value);
            out.push_back(static_cast<std::uint8_t>(value));
        }
        return out;
    }
    std::uint32_t sum(const Bytes &bytes) { return crc32(bytes.data(), bytes.size()); }
    DlKey keyOf(int from)
    {
        DlKey key;
        for (int n = 0; n < kDlKeyBytes; ++n)
            key.bytes[n] = static_cast<std::uint8_t>(from + n);
        return key;
    }
    DlRandom stirred(int seed)
    {
        DlRandom random;
        for (int n = 0; n < DlRandom::kStirsLeast; ++n)
        {
            const int what[2] = {seed, n};
            random.stir(what, sizeof(what));
        }
        return random;
    }

    void cipherIsTheStandards()
    {
        // RFC 8439, 2.4.2: its text is from block 1 on.
        const DlKey key = keyOf(0);
        DlNonce nonce;
        nonce.bytes[7] = 0x4A;
        const char *text = "Ladies and Gentlemen of the class of '99: If I could offer you only one tip for the future, "
                           "sunscreen would be it.";
        const Bytes want = hex("6e 2e 35 9a 25 68 f9 80 41 ba 07 28 dd 0d 69 81 e9 7e 7a ec 1d 43 60 c2 0a 27 af cc fd 9f ae 0b "
                               "f9 1b 65 c5 52 47 33 ab 8f 59 3d ab cd 62 b3 57 16 39 d6 24 e6 51 52 ab 8f 53 0c 35 9f 08 61 d8 "
                               "07 ca 0d bf 50 0d 6a 61 56 a3 8e 08 8a 22 b6 5e 52 bc 51 4d 16 cc f8 06 81 8c e9 1a b7 79 37 36 "
                               "5a f9 0b bf 74 a3 5b e6 b4 0b 8e ed f2 78 5e 42 87 4d");
        Bytes data(text, text + std::strlen(text));
        DlCipher cipher;
        cipher.begin(key, nonce);
        cipher.crypt(kDlBlockBytes, data.data(), data.size());
        check(data == want, "the RFC's text encrypts to the RFC's bytes");
        cipher.crypt(kDlBlockBytes, data.data(), data.size());
        check(std::memcmp(data.data(), text, data.size()) == 0, "and back");
        // A.1, test 1: the first block of a key and a nonce of nothing.
        Bytes zero(64, 0);
        cipher.begin(DlKey(), DlNonce());
        cipher.crypt(0, zero.data(), zero.size());
        check(zero == hex("76 b8 e0 ad a0 f1 3d 90 40 5d 6a e5 53 86 bd 28 bd d2 19 b8 a0 8d ed 1a a8 36 ef cc 8b 77 0d c7 "
                          "da 41 59 7c 51 57 48 8d 77 24 e0 3f b8 d8 4a 37 6a 43 b8 f4 15 18 a1 1c c3 87 b6 69 b2 ee 65 86"),
              "the RFC's block of a zero key");
    }

    void cipherFromAnyByte()
    {
        const Bytes plain = made(100000);
        DlCipher cipher;
        cipher.begin(keyOf(9), stirred(1).ready() ? DlNonce{{1, 2, 3}} : DlNonce());
        Bytes whole = plain;
        cipher.crypt(0, whole.data(), whole.size());
        check(whole != plain, "encrypted");
        // In pieces of every size, in no order.
        std::vector<std::pair<std::uint32_t, std::uint32_t>> pieces;
        for (std::uint32_t at = 0; at < plain.size();)
        {
            const std::uint32_t some = std::min<std::uint32_t>(1 + roll(700), static_cast<std::uint32_t>(plain.size()) - at);
            pieces.push_back({at, some});
            at += some;
        }
        std::shuffle(pieces.begin(), pieces.end(), g_dice);
        Bytes apart = plain;
        for (const auto &[at, some] : pieces)
            cipher.crypt(at, apart.data() + at, some);
        check(apart == whole, "pieces in any order encrypt as the whole does");
        for (int n = 0; n < 2000; ++n)
        {
            const std::uint32_t at = roll(99000), some = roll(1000);
            Bytes part(whole.begin() + at, whole.begin() + at + some);
            cipher.crypt(at, part.data(), part.size());
            if (!std::equal(part.begin(), part.end(), plain.begin() + at))
            {
                check(false, "read back from any byte");
                return;
            }
        }
    }

    void randomAndNonces()
    {
        DlRandom few;
        std::uint8_t out[40] = {};
        for (int n = 0; n < DlRandom::kStirsLeast - 1; ++n)
            few.stir(&n, sizeof(n));
        check(!few.take(out, sizeof(out)) && std::count(out, out + 40, 0) == 40, "nothing given before enough was stirred in");
        few.stir("x", 1);
        check(few.take(out, sizeof(out)), "then it is");
        DlRandom a = stirred(1), b = stirred(1), c = stirred(2);
        std::uint8_t x[32], y[32], z[32], again[32];
        a.take(x, 32), b.take(y, 32), c.take(z, 32), a.take(again, 32);
        check(std::memcmp(x, y, 32) == 0 && std::memcmp(x, z, 32) != 0, "what was stirred in is what tells");
        check(std::memcmp(x, again, 32) != 0, "never twice the same");
        DlRandom ab = stirred(1), a_b = stirred(1);
        ab.stir("ab", 2), a_b.stir("a", 1), a_b.stir("b", 1);
        ab.take(x, 32), a_b.take(y, 32);
        check(std::memcmp(x, y, 32) != 0, "a then b is not ab");
        DlRandom one = stirred(1), two = stirred(1);
        one.stir("a", 1), two.stir("a\0", 2);
        one.take(x, 32), two.take(y, 32);
        check(std::memcmp(x, y, 32) != 0, "nor is a, a then nothing");
        check(std::memcmp(x, one.pool.bytes, 32) != 0, "what is given is not what is left");
        // Each byte of a long one counts.
        Bytes longer = made(200);
        DlRandom first = stirred(3);
        first.stir(longer.data(), longer.size());
        first.take(x, 32);
        bool all = true;
        for (std::size_t n = 0; n < longer.size(); ++n)
        {
            Bytes other = longer;
            other[n] ^= 1;
            DlRandom second = stirred(3);
            second.stir(other.data(), other.size());
            second.take(y, 32);
            all = all && std::memcmp(x, y, 32) != 0;
        }
        check(all, "every byte stirred in counts");

        std::set<std::string> seen;
        DlRandom random = stirred(4);
        for (int session = 0; session < 50; ++session)
        {
            DlNonces nonces;
            nonces.begin(random);
            for (int n = 0; n < 200; ++n)
            {
                const DlNonce nonce = nonces.next();
                seen.insert(std::string(reinterpret_cast<const char *>(nonce.bytes), kDlNonceBytes));
            }
        }
        check(seen.size() == 50 * 200, "no nonce twice");
        check(seen.count(std::string(kDlNonceBytes, '\0')) == 0, "nor the key check's");
        DlNonces none;
        DlRandom empty;
        check(!none.begin(empty), "no nonces without chance");
    }

    void paths()
    {
        const struct
        {
            DlContent content;
            const char *path;
            bool ok;
        } all[] = {
            {kDlCommon, "common.npac", true},
            {kDlCommon, "maps/hldemo1.npac", false},
            {kDlUplink, "maps/hldemo1.npac", true},
            {kDlUplink, "maps/hldemo3.npac", true},
            {kDlUplink, "maps/hldemo.npac", false},
            {kDlUplink, "maps/hldemo11.npac", false},
            {kDlUplink, "maps/t0a0.npac", false},
            {kDlUplink, "music/track03.hsd", true},
            {kDlUplink, "music/track3.hsd", false},
            {kDlUplink, "music/track0x.hsd", false},
            {kDlUplink, "dlplay/military.dsl", true},
            {kDlUplink, "dlplay/other.dsl", false},
            {kDlHazard, "maps/t0a0b2.npac", true},
            {kDlHazard, "maps/hldemo1.npac", false},
            {kDlBootCamp, "maps/ofboot4.npac", true},
            {kDlMatch, "maps/rocket_frenzy.npac", true},
            {kDlMatch, "music/track15.hsd", true},
            {kDlMatch, "music/track1.hsd", false},
            {kDlMatch, "maps/op4ctf_power.npac", true},
            {kDlMatch, "maps/de-Dust2.npac", true},
            {kDlMatch, "dlplay/boss.dsl", false},
            {kDlMatch, "common.npac", false},
            {kDlMatch, "maps/.npac", false},
            {kDlMatch, "maps/../x.npac", false},
            {kDlMatch, "maps/a/b.npac", false},
            {kDlMatch, "maps/a\\b.npac", false},
            {kDlMatch, "maps/a:b.npac", false},
            {kDlMatch, "maps/a.npac.npac", false},
            {kDlMatch, "/maps/a.npac", false},
            {kDlMatch, "saves/auto.sav", false},
            {kDlMatch, "", false},
            {kDlMatch, "maps/aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa.npac", true},
            {kDlMatch, "maps/aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa.npac", false},
            {kDlContents, "maps/a.npac", false},
        };
        for (const auto &one : all)
        {
            if (dlPathAllowed(one.content, one.path) != one.ok)
            {
                std::printf("  content %d, \"%s\"\n", one.content, one.path);
                check(false, "the paths a host may send");
            }
        }
    }

    DlFile fileOf(const char *path, std::uint32_t bytes, std::uint32_t crc, DlNonces &nonces)
    {
        DlFile file;
        std::snprintf(file.path, sizeof(file.path), "%s", path);
        file.bytes = bytes;
        file.crc = crc;
        file.nonce = nonces.next();
        return file;
    }

    void lists()
    {
        DlRandom random = stirred(5);
        DlNonces nonces;
        nonces.begin(random);
        const DlKey key = keyOf(50), other = keyOf(51);
        auto set = std::make_unique<DlSet>(), back = std::make_unique<DlSet>();
        set->head.content = kDlMatch;
        set->head.day = 9853;
        for (int n = 0; n < kDlIdBytes; ++n)
            set->head.id[n] = static_cast<std::uint8_t>(0xA0 + n);
        Bytes file(kDlSetMost);
        // Empty, then with a file more each time, up to all there can be.
        for (int n = 0; n <= kDlFilesMost; ++n)
        {
            const int size = dlSetWrite(*set, key, nonces.next(), file.data(), kDlSetMost);
            check(size == kDlSetHeadBytes + n * kDlFileBytes + 4, "a list's length");
            check(dlSetRead(file.data(), size, key, *back) == DlRead::Good, "a list read back");
            bool same = back->head.serial == set->head.serial && back->head.day == 9853 && back->head.held == set->head.held &&
                        back->head.bytes == set->head.bytes && std::memcmp(back->head.id, set->head.id, kDlIdBytes) == 0;
            for (int f = 0; f < kDlFilesMost; ++f)
                same = same && std::strcmp(back->files[f].path, set->files[f].path) == 0 &&
                       back->files[f].bytes == set->files[f].bytes && back->files[f].crc == set->files[f].crc &&
                       std::memcmp(back->files[f].nonce.bytes, set->files[f].nonce.bytes, kDlNonceBytes) == 0;
            check(same, "the same list");
            // Nothing of what the files are can be read on the card.
            check(std::search(file.begin(), file.begin() + size, "maps/", "maps/" + 5) == file.begin() + size,
                  "no name in clear");
            DlSetHead head;
            check(dlSetHeadRead(file.data(), size, head) == DlRead::Good && head.bytes == set->head.bytes &&
                      head.held == set->head.held && head.content == kDlMatch,
                  "the head without its key");
            check(dlSetRead(file.data(), size, other, *back) == DlRead::WrongKey, "another key is said to be one");
            char path[kDlPathMost];
            std::snprintf(path, sizeof(path), "maps/map%d.npac", n);
            const int slot = set->freeSlot();
            check((slot < 0) == (n == kDlFilesMost), "a number for each file, and no more");
            check(set->add(slot, fileOf(path, 1000u + n, 7u * n, nonces)) == (n < kDlFilesMost), "a file added");
        }
        const int size = dlSetWrite(*set, key, nonces.next(), file.data(), kDlSetMost);
        check(size == kDlSetMost, "the longest list");
        check(dlSetWrite(*set, key, nonces.next(), file.data(), kDlSetMost - 1) == 0, "no room, no list");

        // Let go of, and another version of one.
        auto few = std::make_unique<DlSet>();
        few->head.content = kDlUplink;
        few->add(0, fileOf("maps/hldemo1.npac", 100, 1, nonces));
        few->add(1, fileOf("maps/hldemo2.npac", 200, 2, nonces));
        check(few->has("maps/hldemo1.npac", 100, 1) && !few->has("maps/hldemo1.npac", 100, 9) &&
                  !few->has("maps/hldemo3.npac", 100, 1),
              "the host's version, or not");
        check(!few->add(1, fileOf("maps/hldemo3.npac", 1, 1, nonces)), "not over another");
        check(!few->add(2, fileOf("maps/t0a0.npac", 1, 1, nonces)), "not another content's");
        check(!few->add(2, fileOf("maps/hldemo3.npac", 0xFFFFFFFF, 1, nonces)), "not more than can be counted");
        check(few->add(2, fileOf("maps/hldemo1.npac", 150, 3, nonces)) && few->find("maps/hldemo1.npac") == 2 &&
                  !few->head.holds(0) && few->head.bytes == 350,
              "a new version takes the old one's place");
        few->drop(1), few->drop(1), few->drop(-1), few->drop(99);
        check(few->head.bytes == 150 && few->head.held == 4 && few->files[1].path[0] == 0, "let go of once");

        // Any byte of it damaged, or any of it missing.
        const int length = dlSetWrite(*few, key, nonces.next(), file.data(), kDlSetMost);
        bool caught = true;
        for (int n = 0; n < length; ++n)
        {
            for (int bit = 0; bit < 8; ++bit)
            {
                file[n] ^= static_cast<std::uint8_t>(1 << bit);
                caught = caught && dlSetRead(file.data(), length, key, *back) == DlRead::Damaged;
                file[n] ^= static_cast<std::uint8_t>(1 << bit);
            }
            caught = caught && dlSetRead(file.data(), n, key, *back) == DlRead::Damaged;
        }
        check(caught, "damage anywhere in it is seen");
        check(dlSetRead(file.data(), length, key, *back) == DlRead::Good, "and whole again it reads");

        // Made to look right, by someone with the key: still not believed.
        auto forged = [&](auto change, const char *what)
        {
            auto bad = std::make_unique<DlSet>(*few);
            change(*bad);
            const int made = dlSetWrite(*bad, key, nonces.next(), file.data(), kDlSetMost);
            check(dlSetRead(file.data(), made, key, *back) == DlRead::Damaged, what);
        };
        forged([](DlSet &s) { std::strcpy(s.files[2].path, "../../boot.nds"); }, "a path out of its place");
        forged([](DlSet &s) { std::memset(s.files[2].path, 'a', kDlPathMost); }, "a path with no end");
        forged([](DlSet &s) { s.head.bytes += 1; }, "a sum that is not the files'");
        forged([](DlSet &s) { s.files[3] = s.files[2], s.head.held |= 8, s.head.bytes *= 2; }, "a file twice");
        forged([](DlSet &s) { s.head.content = static_cast<DlContent>(9); }, "no such content");
        forged([](DlSet &s) { s.head.cipher = static_cast<DlCipherKind>(7); }, "no such cipher");
        for (int n = 0; n < 20000; ++n)
        {
            const Bytes junk = made(roll(300));
            check(dlSetRead(junk.data(), static_cast<int>(junk.size()), key, *back) == DlRead::Damaged, "chance is no list");
        }
        // A later version's.
        const int later = dlSetWrite(*few, key, nonces.next(), file.data(), kDlSetMost);
        file[4] = kDlSetVersion + 1;
        detail::dlPutWord(file.data() + later - 4, crc32(file.data(), static_cast<std::size_t>(later - 4)));
        check(dlSetRead(file.data(), later, key, *back) == DlRead::Newer, "a later version's is left alone");
        const DlSetHead *lists[kDlContents] = {nullptr, &back->head, nullptr, nullptr, nullptr};
        check(!dlStrayFile("100.bin", lists) && !dlStrayFile("13f.bin", lists), "and its files with it");

        DlSetHead a, b;
        a.serial = 7, b.serial = 8;
        const DlRead good = DlRead::Good, bad = DlRead::Damaged;
        check(dlNewer(good, a, good, b) == 1 && dlNewer(good, b, good, a) == 0 && dlNewer(good, a, bad, b) == 0 &&
                  dlNewer(bad, b, good, a) == 1 && dlNewer(bad, a, bad, b) == -1,
              "the later of the two");
        a.serial = 0xFFFFFFFF, b.serial = 0;
        check(dlNewer(good, a, good, b) == 1, "and past the last number");
    }

    void lettingGo()
    {
        check(dlDay(2000, 1, 1) == 0 && dlDay(2000, 2, 29) == 59 && dlDay(2000, 3, 1) == 60 && dlDay(2001, 1, 1) == 366 &&
                  dlDay(2026, 12, 23) == 9853,
              "days since 2000");
        std::uint32_t day = 0;
        bool each = true;
        for (int year = 2000; year < 2100; ++year)
        {
            for (int month = 1; month <= 12; ++month)
            {
                const bool leap = year % 4 == 0;
                const int days = month == 2 ? (leap ? 29 : 28) : (month == 4 || month == 6 || month == 9 || month == 11 ? 30 : 31);
                for (int d = 1; d <= days; ++d)
                    each = each && dlDay(year, month, d) == day++;
            }
        }
        check(each, "a day after another, to 2099");
        DlSetHead head;
        head.day = 1000;
        check(!dlStale(head, 1000) && !dlStale(head, 1030) && dlStale(head, 1031), "thirty days");
        check(!dlStale(head, 5), "a clock put back");

        DlSetHead sets[4];
        const std::uint32_t days[4] = {40, 10, 30, 20}, bytes[4] = {500, 300, 200, 0};
        for (int n = 0; n < 4; ++n)
            sets[n].day = days[n], sets[n].bytes = bytes[n];
        check(dlRoomFrom(sets, 4, 100, 100, 0) == -1, "room as it is");
        check(dlRoomFrom(sets, 4, 100, 0, 0) == 1, "the oldest goes first");
        check(dlRoomFrom(sets, 4, 100, 0, 1 << 1) == 2, "not one in use; nor one with nothing");
        check(dlRoomFrom(sets, 4, 1001, 0, 0) == -1, "none for nothing: it would not be enough");
        check(dlRoomFrom(sets, 4, 1000, 0, 0) == 1 && dlRoomFrom(sets, 4, 1000, 0, 1) == -1, "nor without those kept");

        DlSetHead held;
        held.held = 1u << 3;
        const DlSetHead *lists[kDlContents] = {nullptr, &held, nullptr, nullptr, nullptr};
        check(!dlStrayFile("103.bin", lists) && dlStrayFile("104.bin", lists), "whole, or cut short");
        check(dlStrayFile("003.bin", lists), "nothing says it is whole");
        check(!dlStrayFile("1.set", lists) && !dlStrayFile("holiday.jpg", lists) && !dlStrayFile("103.bin.txt", lists) &&
                  !dlStrayFile("", lists) && !dlStrayFile("903.bin", lists) && !dlStrayFile("140.bin", lists),
              "what is not ours is left alone");
    }

    void keys()
    {
        DlRandom random = stirred(6);
        DlGuestKeys mine, back;
        check(mine.make(random), "keys made");
        std::set<std::string> each;
        for (const DlKey &key : mine.keys)
            each.insert(std::string(reinterpret_cast<const char *>(key.bytes), kDlKeyBytes));
        check(each.size() == kDlContents, "a key for each content");
        DlRandom none;
        check(!DlGuestKeys().make(none), "none without chance");
        auto same = [](const DlGuestKeys &a, const DlGuestKeys &b, int contents)
        {
            bool all = std::memcmp(a.id, b.id, kDlIdBytes) == 0;
            for (int n = 0; n < kDlContents; ++n)
                all = all && ((contents >> n & 1) != 0) == (std::memcmp(a.keys[n].bytes, b.keys[n].bytes, kDlKeyBytes) == 0);
            return all;
        };
        std::uint8_t file[kDlKeysBytes];
        dlKeysWrite(mine, file);
        check(dlKeysRead(file, sizeof(file), back) && same(mine, back, kDlContentsMask), "the host's file");
        bool caught = true;
        for (int n = 0; n < kDlKeysBytes; ++n)
        {
            file[n] ^= 0x10;
            caught = caught && !dlKeysRead(file, sizeof(file), back) && !dlKeysRead(file, n, back);
            file[n] ^= 0x10;
        }
        check(caught, "damaged, it is no key");

        std::uint8_t frame[kNetCmdBytes];
        for (int contents = 1; contents <= kDlContentsMask; ++contents)
        {
            std::uint8_t asked = 0, sent = 0;
            const int ask = dlAskWrite(static_cast<std::uint8_t>(contents), frame, kNetReplyBytes);
            check(ask > 0 && dlAskRead(frame, ask, asked) && asked == contents, "the asking");
            for (int n = 0; n < ask; ++n)
                check(!dlAskRead(frame, n, asked), "cut short, it asks nothing");
            const int size = dlKeyWrite(0x12345678, static_cast<std::uint8_t>(contents), mine, frame, kNetCmdBytes);
            DlGuestKeys got;
            check(size > 0 && dlKeyRead(frame, size, 0x12345678, sent, got) && sent == contents && same(mine, got, contents),
                  "the keys asked for, and no other");
            DlGuestKeys nothing;
            check(!dlKeyRead(frame, size, 0x12345679, sent, nothing), "not another guest's");
            for (int n = 0; n < size; ++n)
                check(!dlKeyRead(frame, n, 0x12345678, sent, nothing), "cut short, it gives nothing");
            check(same(nothing, DlGuestKeys(), kDlContentsMask), "and leaves them as they were");
        }
        std::uint8_t sent = 0;
        const int none0 = dlAskWrite(0, frame, kNetReplyBytes);
        check(!dlAskRead(frame, none0, sent), "asking for nothing");
        const int past = dlAskWrite(0x80, frame, kNetReplyBytes);
        check(!dlAskRead(frame, past, sent), "asking for what there is not");
    }

    // A guest's card switched off at any moment: a file and its list written
    // as the program does, cut at a byte, and what the next start makes of it.
    void switchedOff()
    {
        using Card = std::map<std::string, Bytes>;
        const DlKey key = keyOf(77);
        DlRandom random = stirred(8);
        struct Start
        {
            std::unique_ptr<DlSet> set = std::make_unique<DlSet>();
            int half = -1; ///< the list that was read
        };
        auto start = [&](Card &card)
        {
            Start now;
            auto other = std::make_unique<DlSet>();
            DlRead read[2] = {DlRead::Damaged, DlRead::Damaged};
            DlSet *halves[2] = {now.set.get(), other.get()};
            for (int half = 0; half < 2; ++half)
            {
                char name[kDlNameMost];
                dlSetName(kDlMatch, half, name);
                if (card.count(name) != 0)
                    read[half] = dlSetRead(card[name].data(), static_cast<int>(card[name].size()), key, *halves[half]);
            }
            now.half = dlNewer(read[0], now.set->head, read[1], other->head);
            if (now.half == 1)
                *now.set = *other;
            if (now.half < 0)
                *now.set = DlSet();
            now.set->head.content = kDlMatch;
            const DlSetHead *lists[kDlContents] = {};
            lists[kDlMatch] = now.half < 0 ? nullptr : &now.set->head;
            for (auto at = card.begin(); at != card.end();)
                at = dlStrayFile(at->first.c_str(), lists) ? card.erase(at) : std::next(at);
            return now;
        };

        Card card;
        std::map<std::string, Bytes> had; // what was said to be whole
        int cuts = 0, whole = 0;
        for (int run = 0; run < 400; ++run)
        {
            Start now = start(card);
            DlNonces nonces;
            nonces.begin(random);
            // Every file its list holds is there, and is what was sent.
            for (int n = 0; n < kDlFilesMost; ++n)
            {
                if (!now.set->head.holds(n))
                    continue;
                char name[kDlNameMost];
                dlFileName(kDlMatch, n, name);
                Bytes bytes = card[name];
                DlCipher cipher;
                cipher.begin(key, now.set->files[n].nonce);
                cipher.crypt(0, bytes.data(), bytes.size());
                check(bytes.size() == now.set->files[n].bytes && sum(bytes) == now.set->files[n].crc, "a listed file is whole");
            }
            for (const auto &[path, bytes] : had)
                check(now.set->has(path.c_str(), static_cast<std::uint32_t>(bytes.size()), sum(bytes)), "what was whole is still there");
            std::size_t on = 0;
            for (const auto &[name, bytes] : card)
                on += name.find(".bin") != std::string::npos ? 1 : 0;
            check(on == had.size(), "and nothing else is");

            // A map more (or another version of one), switched off somewhere.
            char path[kDlPathMost];
            std::snprintf(path, sizeof(path), "maps/m%u.npac", roll(12));
            const Bytes plain = made(1 + roll(3000));
            const int slot = now.set->freeSlot();
            const DlFile file = fileOf(path, static_cast<std::uint32_t>(plain.size()), sum(plain), nonces);
            Bytes kept = plain;
            DlCipher cipher;
            cipher.begin(key, file.nonce);
            cipher.crypt(0, kept.data(), kept.size());
            char name[kDlNameMost], list[kDlNameMost];
            dlFileName(kDlMatch, slot, name);
            const int was = now.set->find(path);
            check(now.set->add(slot, file), "added");
            Bytes bytes(kDlSetMost);
            bytes.resize(static_cast<std::size_t>(dlSetWrite(*now.set, key, nonces.next(), bytes.data(), kDlSetMost)));
            dlSetName(kDlMatch, now.half == 0 ? 1 : 0, list);
            const std::size_t all = kept.size() + bytes.size();
            const std::size_t cut = roll(2) == 0 ? all : roll(static_cast<std::uint32_t>(all));
            card[name] = Bytes(kept.begin(), kept.begin() + static_cast<std::ptrdiff_t>(std::min(cut, kept.size())));
            if (cut > kept.size())
                card[list] = Bytes(bytes.begin(), bytes.begin() + static_cast<std::ptrdiff_t>(cut - kept.size()));
            if (cut < all)
            {
                ++cuts;
                continue;
            }
            ++whole;
            had[path] = plain;
            // (The version before it, let go of once the list is written; or
            // at the next start, if that is where it was switched off.)
            if (was >= 0 && roll(2) == 0)
            {
                dlFileName(kDlMatch, was, name);
                card.erase(name);
            }
        }
        check(cuts > 100 && whole > 100, "switched off, and not");
    }
} // namespace

int main()
{
    cipherIsTheStandards();
    cipherFromAnyByte();
    randomAndNonces();
    paths();
    lists();
    lettingGo();
    keys();
    switchedOff();
    if (g_failures == 0)
        std::printf("dlcache: all good\n");
    return g_failures == 0 ? 0 : 1;
}
