// What a console asks the host for over the radio (HlAirBank.hpp): that it
// comes, whole and right, whatever is lost on the way -- and that one who
// goes away, or is sent something wrong, costs nobody else anything.

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "HlAirBank.hpp"
#include "HlNetGame.hpp"
#include "HlLevel.hpp"
#include "HlLevelReader.hpp"
#include "TestGame.hpp"

using namespace hldata;
using namespace hldstest;

namespace
{
    using Bytes = std::vector<std::uint8_t>;

    Bytes made(std::size_t size, unsigned seed)
    {
        Bytes out(size);
        for (std::size_t i = 0; i < size; ++i)
            out[i] = static_cast<std::uint8_t>((i * 31 + seed * 17 + (i >> 7)) & 0xFF);
        return out;
    }

    struct Guest
    {
        FetchTaking taking;
        Bytes room;
        bool done = false, tooBad = false;
    };

    /// One thing, sent to `count` guests: each frame some pieces, each lost
    /// to each guest `loss` times in a hundred; bad ones are `bad` in a
    /// hundred. How many frames it took (-1: it never came).
    int send(const Bytes &file, int count, int loss, int bad, int leaver, std::vector<Guest> &guests, FetchHost &host)
    {
        const std::uint32_t crc = crc32(file.data(), static_cast<std::uint32_t>(file.size()));
        guests.assign(static_cast<std::size_t>(count), Guest());
        for (int g = 0; g < count; ++g)
        {
            guests[static_cast<std::size_t>(g)].taking.want(FetchFrom::Picture, 77);
            check(host.ask(g + 1, FetchFrom::Picture, 77), "asked");
        }
        int who = 0;
        FetchHost::Asked asked;
        if (host.nextAsked(who, asked))
            host.begin(who, asked, 77, static_cast<std::uint32_t>(file.size()), static_cast<std::uint32_t>(file.size()), crc, 0);
        for (int frame = 0; frame < 20000; ++frame)
        {
            bool all = true;
            for (int g = 0; g < count; ++g)
                all = all && (guests[static_cast<std::size_t>(g)].done || g == leaver);
            if (all)
                return frame;
            for (int n = 0; n < 3; ++n)
            {
                FetchHost::Sending *s = nullptr;
                std::uint32_t index = 0;
                if (!host.next(s, index))
                    break;
                const std::uint32_t at = index * kFetchPiece;
                const int size = file.size() - at < kFetchPiece ? static_cast<int>(file.size() - at) : kFetchPiece;
                FetchHead head = s->head;
                head.index = static_cast<std::uint16_t>(index);
                head.count = size;
                std::uint8_t bytes[kNetCmdBytes];
                Bytes piece(file.begin() + at, file.begin() + at + size);
                const int length = fetchWrite(head, piece.data(), bytes);
                check(length > 0 && length <= kNetCmdBytes, "a piece fits a frame");
                for (int g = 0; g < count; ++g)
                {
                    Guest &guest = guests[static_cast<std::size_t>(g)];
                    if (guest.done || g == leaver || std::rand() % 100 < loss)
                        continue;
                    Bytes heard(bytes, bytes + length);
                    if (std::rand() % 100 < bad)
                        heard[kFetchHeadBytes + 1] = static_cast<std::uint8_t>(heard[kFetchHeadBytes + 1] ^ 0x55);
                    FetchHead read;
                    if (!fetchRead(heard.data(), length, read))
                        continue;
                    if (guest.taking.needsRoom(read))
                    {
                        guest.taking.begin(read);
                        guest.room.assign(read.packed, 0);
                    }
                    guest.taking.piece(read, guest.room.data());
                }
            }
            for (int g = 0; g < count; ++g)
            {
                Guest &guest = guests[static_cast<std::size_t>(g)];
                if (guest.done || g == leaver)
                    continue;
                if (guest.taking.whole())
                {
                    if (crc32(guest.room.data(), static_cast<std::uint32_t>(guest.room.size())) == guest.taking.crc)
                    {
                        guest.done = true;
                        host.have(g + 1, guest.taking.id, guest.taking.base, 0);
                        continue;
                    }
                    // Bad: all of it again, from nothing.
                    guest.taking.base = 0;
                    guest.taking.have = 0;
                    host.again(g + 1, guest.taking.id);
                }
                // (A few times a second, its word may be lost too.)
                else if (guest.taking.known && frame % 12 == 0 && std::rand() % 100 >= loss)
                    host.have(g + 1, guest.taking.id, guest.taking.base, guest.taking.have);
            }
            if (leaver >= 0 && frame == 40)
                host.forget(leaver + 1);
            host.frame();
        }
        return -1;
    }

    /// A map's archive over the Internet, as NetGame sends and takes it: four
    /// pieces a frame, `away` blanks each way, `loss` in a hundred lost each
    /// way. `paced`: FetchPace, else the fixed time of before v0.8.1; `far`:
    /// the guest says of all it can (one of before does not). `takes`: the
    /// pieces it can write a frame, 24 waiting and the rest lost. `gap`: the
    /// frame its network goes at, for `gone` frames. `late`: some of what
    /// comes, comes a few blanks later than what was sent after it.
    struct Line
    {
        int away = 3, loss = 0;
        bool paced = true, far = true;
        int takes = 99, gap = -1, gone = 0;
        bool late = false;
    };
    struct Went
    {
        int frames = -1; ///< -1: it never came whole
        std::uint32_t sent = 0;
        int longest = 0; ///< with nothing new come (blanks)
        int kbs(int pieces) const { return frames > 0 ? pieces * kFetchPiece / 1024 * 60 / frames : 0; }
        int percent(int pieces) const { return static_cast<int>(sent * 100 / static_cast<std::uint32_t>(pieces)); }
    };
    Went overInternet(int pieces, const Line &line)
    {
        struct Coming
        {
            int at;
            std::uint8_t id;
            std::uint32_t index;
        };
        struct Saying
        {
            int at;
            std::uint8_t bytes[kNetReplyBytes];
            int size;
        };
        FetchHost host;
        static FetchPace paces[FetchHost::kSending];
        for (FetchPace &pace : paces)
            pace = FetchPace();
        std::vector<Coming> down;
        std::vector<Saying> up;
        std::vector<std::uint32_t> queue;
        std::vector<bool> has(static_cast<std::size_t>(pieces) + 400, false);
        Went went;
        std::uint32_t base = 0;
        std::uint8_t id = 0;
        int lastCame = 0;
        const std::uint32_t bytes = static_cast<std::uint32_t>(pieces) * kFetchPiece;
        host.ask(1, FetchFrom::MapCard, 5);
        for (int frame = 1; frame < 60 * 60 * 20; ++frame)
        {
            const std::uint32_t now = static_cast<std::uint32_t>(frame) + 65000; // (sixteen bits go round)
            const bool cut = line.gap >= 0 && frame >= line.gap && frame < line.gap + line.gone;
            // The host.
            for (std::size_t i = 0; i < up.size();)
            {
                if (up[i].at > frame)
                {
                    ++i;
                    continue;
                }
                std::uint8_t of = 0;
                std::uint32_t from = 0, more[kFetchMoreWords];
                std::uint64_t bits = 0;
                bool far = false;
                if (fetchHaveRead(up[i].bytes, up[i].size, of, from, bits, more, &far))
                {
                    host.have(1, of, from, bits);
                    if (line.paced)
                        host.paceHave(paces, 1, of, from, far ? more : nullptr, now);
                }
                up.erase(up.begin() + static_cast<std::ptrdiff_t>(i));
            }
            host.frame(15);
            if (line.paced)
                host.pace(paces, now);
            int who = 0;
            FetchHost::Asked asked;
            while (host.nextAsked(who, asked))
                host.begin(who, asked, 5, bytes, bytes, 0, 0);
            for (int n = 0; n < 4; ++n)
            {
                FetchHost::Sending *s = nullptr;
                std::uint32_t index = 0;
                if (!host.next(s, index, line.paced ? paces : nullptr, now))
                    break;
                ++went.sent;
                if (!cut && std::rand() % 100 >= line.loss)
                    down.push_back({frame + line.away + (line.late && std::rand() % 10 == 0 ? 2 : 0), s->head.id, index});
            }
            // The guest.
            for (std::size_t i = 0; i < down.size();)
            {
                if (down[i].at > frame)
                {
                    ++i;
                    continue;
                }
                if (!cut && queue.size() < 24)
                {
                    id = down[i].id;
                    queue.push_back(down[i].index);
                }
                down.erase(down.begin() + static_cast<std::ptrdiff_t>(i));
            }
            for (int n = 0; n < line.takes && !queue.empty(); ++n)
            {
                if (!has[queue.front()])
                {
                    went.longest = frame - lastCame > went.longest ? frame - lastCame : went.longest;
                    lastCame = frame;
                }
                has[queue.front()] = true;
                queue.erase(queue.begin());
            }
            while (base < static_cast<std::uint32_t>(pieces) && has[base])
                ++base;
            if (base >= static_cast<std::uint32_t>(pieces))
            {
                went.frames = frame;
                return went;
            }
            // (Nothing for three seconds: asked again, as fetchTick does.)
            if (frame - lastCame > 180 && (frame - lastCame) % 180 == 1 && !cut)
                host.ask(1, FetchFrom::MapCard, 5);
            if ((frame & 7) != 0 && id != 0 && !cut && std::rand() % 100 >= line.loss)
            {
                Saying said{frame + line.away, {}, 0};
                std::uint64_t bits = 0;
                std::uint32_t more[kFetchMoreWords] = {};
                for (std::uint32_t k = 0; k < static_cast<std::uint32_t>(kFetchWindow); ++k)
                    bits |= static_cast<std::uint64_t>(base + 1 + k >= static_cast<std::uint32_t>(pieces) || has[base + 1 + k]) << k;
                for (std::uint32_t k = 0; k < 32u * kFetchMoreWords; ++k)
                {
                    const std::uint32_t p = base + 1 + kFetchWindow + k;
                    more[k >> 5] |= static_cast<std::uint32_t>(p >= static_cast<std::uint32_t>(pieces) || has[p]) << (k & 31);
                }
                said.size = fetchHaveWrite(id, base, bits, said.bytes, kNetReplyBytes, line.far ? more : nullptr);
                up.push_back(said);
            }
        }
        return went;
    }

    void testOnline()
    {
        constexpr int kPieces = 2500; // (a map and a half's megabyte)
        std::printf("  a round trip, lost: before, KB/s and sent of a hundred; now\n");
        for (const int trip : {40, 120, 250, 400, 600, 900})
        {
            for (const int loss : {0, 2, 5, 10})
            {
                Line line;
                line.away = trip * 60 / 2000 > 0 ? trip * 60 / 2000 : 1;
                line.loss = loss;
                line.late = true;
                const Went now = overInternet(kPieces, line);
                line.paced = line.far = false;
                const Went was = overInternet(kPieces, line);
                std::printf("  %4d ms %3d%%: %4d %4d; %4d %4d\n", trip, loss, was.kbs(kPieces), was.percent(kPieces), now.kbs(kPieces),
                            now.percent(kPieces));
                char what[96];
                std::snprintf(what, sizeof(what), "online, %d ms and %d%% lost: it comes, and no slower than before", trip, loss);
                check(now.frames > 0 && now.kbs(kPieces) * 20 >= was.kbs(kPieces) * 19, what);
                std::snprintf(what, sizeof(what), "online, %d ms and %d%% lost: hardly any sent for nothing", trip, loss);
                check(now.percent(kPieces) <= 104 + loss * 2, what);
            }
        }
        Line line;
        line.away = 7;
        line.far = false;
        check(overInternet(kPieces, line).kbs(kPieces) >= 60, "online, to a guest of before: it says of 64, and gets it");
        line.far = true;
        line.takes = 1;
        const Went slow = overInternet(kPieces, line);
        std::printf("  a guest that takes one a frame: %d KB/s, %d sent of a hundred\n", slow.kbs(kPieces), slow.percent(kPieces));
        check(slow.frames > 0 && slow.kbs(kPieces) >= 28 && slow.percent(kPieces) <= 130, "online, a guest slow to write is not drowned");
        line.takes = 99;
        for (const int gone : {120, 400, 1200})
        {
            line.gap = 300;
            line.gone = gone;
            const Went back = overInternet(kPieces, line);
            char what[96];
            std::snprintf(what, sizeof(what), "online, the network gone %d s: it goes on within four seconds", gone / 60);
            check(back.frames > 0 && back.longest <= gone + 240, what);
        }
    }

    /// The radio as it is: `rate` pieces a frame, an answer heard five frames
    /// after the piece it speaks of went, `loss` pieces in a thousand lost.
    /// What went for `pieces` of them (0: it never came).
    int sentFor(int pieces, int rate, int loss)
    {
        struct Said
        {
            std::uint32_t base = 0;
            std::uint64_t have = 0;
        };
        FetchHost host;
        FetchTaking taking;
        Bytes room(static_cast<std::size_t>(pieces * kFetchPiece));
        taking.want(FetchFrom::Picture, 1);
        FetchHost::Asked asked;
        int who = 0;
        check(host.ask(1, FetchFrom::Picture, 1) && host.nextAsked(who, asked), "asked");
        host.begin(who, asked, 1, static_cast<std::uint32_t>(room.size()), static_cast<std::uint32_t>(room.size()), 1, 0);
        Said said[5];
        int went = 0;
        const Bytes data(kFetchPiece);
        for (int frame = 0; frame < 20000; ++frame)
        {
            host.frame();
            if (taking.known)
                host.have(1, taking.id, said[frame % 5].base, said[frame % 5].have);
            FetchHost::Sending *s = nullptr;
            std::uint32_t index = 0;
            for (int n = 0; n < rate && host.next(s, index); ++n)
            {
                ++went;
                if (std::rand() % 1000 < loss)
                    continue;
                FetchHead head = s->head;
                head.index = static_cast<std::uint16_t>(index);
                head.count = kFetchPiece;
                head.data = data.data();
                if (taking.needsRoom(head))
                    taking.begin(head);
                taking.piece(head, room.data());
            }
            said[frame % 5] = {taking.base, taking.have};
            if (!host.busy())
                return went;
        }
        return 0;
    }
} // namespace

int main()
{
    // Nothing that is still on its way goes again: only what was lost, and
    // little else.
    for (const int rate : {1, 4, 5, 8})
    {
        const int clean = sentFor(3000, rate, 0), lossy = sentFor(3000, rate, 20);
        std::printf("%d a frame: %d pieces for 3000, %d with one in fifty lost\n", rate, clean, lossy);
        check(clean == 3000, "none lost: none goes twice");
        check(lossy >= 3000 && lossy < 3000 + 3000 / 50 * 2, "some lost: little else goes twice");
    }
    std::srand(7);
    const Bytes file = made(90000, 3); // (150 pieces: more than a window)

    {
        FetchHost host;
        std::vector<Guest> guests;
        const int clean = send(file, 1, 0, 0, -1, guests, host);
        check(clean > 0 && guests[0].room == file, "one console gets it, whole");
        check(clean < 90, "... with hardly a frame over what it takes to send");
        check(!host.busy(), "and the host has let it go");
    }
    for (const int loss : {5, 20, 50})
    {
        FetchHost host;
        std::vector<Guest> guests;
        const int frames = send(file, 3, loss, 0, -1, guests, host);
        bool right = frames > 0;
        for (const Guest &guest : guests)
            right = right && guest.room == file;
        check(right, "three share it, whatever is lost");
        check(!host.busy(), "... and it is let go of once all have it");
    }
    {
        FetchHost host;
        std::vector<Guest> guests;
        const int frames = send(file, 3, 10, 0, 1, guests, host);
        check(frames > 0 && guests[0].room == file && guests[2].room == file, "one who goes away costs the others nothing");
    }
    {
        FetchHost host;
        std::vector<Guest> guests;
        const int frames = send(made(3000, 4), 1, 0, 1, -1, guests, host);
        const Bytes small = made(3000, 4);
        check(frames > 0 && guests[0].room == small, "a piece that came wrong is found out, and it is sent again");
    }
    {
        // Silent: let go of, and nothing goes on being sent.
        FetchHost host;
        check(host.ask(1, FetchFrom::People, 5), "asks");
        int who = 0;
        FetchHost::Asked asked;
        check(host.nextAsked(who, asked) && who == 1, "its turn");
        host.begin(who, asked, 5, 6000, 6000, 0, 0);
        check(host.busy(), "sent");
        for (int n = 0; n <= kFetchSilentFrames + 1; ++n)
            host.frame();
        check(!host.busy(), "one who says nothing for long enough is let go of");
    }
    {
        // Turn by turn: one console's long list doesn't keep another waiting.
        FetchHost host;
        for (std::uint32_t t = 1; t <= 4; ++t)
            host.ask(1, FetchFrom::Picture, t);
        host.ask(2, FetchFrom::Picture, 100);
        int who = 0;
        FetchHost::Asked asked;
        check(host.nextAsked(who, asked) && who == 1, "the first");
        host.begin(who, asked, 1, 600, 600, 0, 0);
        check(host.nextAsked(who, asked) && who == 2, "then the other's, before the first's next");
        host.begin(who, asked, 100, 600, 600, 0, 0);
        check(!host.nextAsked(who, asked), "two at once at most");
    }
    {
        std::uint8_t bytes[kNetCmdBytes];
        std::uint8_t data[kFetchPiece] = {1, 2, 3};
        FetchHead head;
        head.id = 9;
        head.from = FetchFrom::PictureFull;
        head.what = 3;
        head.name = 0x12345678;
        head.packed = 24588;
        head.raw = 24588;
        head.crc = 99;
        head.index = 40;
        head.count = kFetchPiece;
        const int size = fetchWrite(head, data, bytes);
        check(size == kFetchHeadBytes + kFetchPiece && size <= kNetCmdBytes, "the whole of a piece fits a frame");
        FetchHead back;
        check(fetchRead(bytes, size, back) && back.id == 9 && back.from == FetchFrom::PictureFull && back.what == 3 &&
                  back.name == 0x12345678 && back.index == 40 && back.data[2] == 3,
              "and reads back");
        bytes[3] = 1;
        check(!fetchRead(bytes, size, back), "a frame of another kind is not one");
    }
    {
        // A client with much to say: a frame the radio carries (a larger one
        // is lost whole, and the next the same, for ever), the rest after.
        NetClient client;
        NetPlayer mine;
        for (int n = 0; n < 40; ++n)
            client.out.add(netEvent(NetEventType::Room));
        std::uint8_t reply[kNetReplyBytes];
        const int size = netClientWrite(client, mine, reply);
        check(size > 0 && size <= 193, "what a client says goes in frames the radio carries");
        NetHost host;
        netHostJoin(host, 1);
        check(netHostRead(host, 1, reply, size) && host.clients[1].in.count == kNetClientEvents, "and all of it is heard");
    }
    {
        // A map's archive, as a card has it (FetchFrom::MapCard): its name
        // first, then the file -- each piece put where it goes as it comes
        // (a file on the card, here a buffer written at offsets), pieces lost,
        // late, and heard twice.
        const Bytes archive = made(50000, 9);
        std::uint8_t named[kMapCardHeadBytes];
        mapCardHead("boot_camp", named);
        Bytes sent(named, named + kMapCardHeadBytes);
        sent.insert(sent.end(), archive.begin(), archive.end());
        const std::uint32_t crc = crc32(sent.data(), static_cast<std::uint32_t>(sent.size()));
        FetchHead head;
        head.id = 3;
        head.from = FetchFrom::MapCard;
        head.what = nameHash("boot_camp");
        head.packed = head.raw = static_cast<std::uint32_t>(sent.size());
        head.crc = crc;
        FetchTaking taking;
        taking.want(FetchFrom::MapCard, head.what);
        check(taking.needsRoom(head), "a map's first piece begins it");
        taking.begin(head);
        std::uint8_t name[kMapCardHeadBytes] = {};
        Bytes file(archive.size(), 0);
        const int pieces = fetchPieces(head.packed);
        for (int round = 0; round < 40 && !taking.whole(); ++round)
        {
            for (int i = 0; i < pieces; ++i)
            {
                if (std::rand() % 100 < 30)
                    continue;
                const std::uint32_t at = static_cast<std::uint32_t>(i) * kFetchPiece;
                head.index = static_cast<std::uint16_t>(i);
                head.count = head.packed - at < kFetchPiece ? static_cast<int>(head.packed - at) : kFetchPiece;
                head.data = sent.data() + at;
                for (int twice = 0; twice < 2; ++twice)
                {
                    std::uint32_t where = 0;
                    if (!taking.fits(head, where))
                        continue;
                    check(where == at, "a piece goes where it was sent from");
                    for (int b = 0; b < head.count; ++b)
                    {
                        const std::uint32_t to = where + static_cast<std::uint32_t>(b);
                        if (to < kMapCardHeadBytes)
                            name[to] = head.data[b];
                        else
                            file[to - kMapCardHeadBytes] = head.data[b];
                    }
                    taking.mark(head);
                }
            }
        }
        check(taking.whole() && file == archive, "the archive comes whole, in its file");
        char got[kMapCardHeadBytes];
        check(mapCardName(name, got) && std::string(got) == "boot_camp", "and the name it is to be kept as");
        std::uint32_t running = crc32Update(kCrcStart, name, kMapCardHeadBytes);
        running = crc32Update(running, file.data(), file.size());
        check(crc32Finish(running) == crc, "what it came to is what the host said");
        const std::uint8_t bad[kMapCardHeadBytes] = {'.', '.', '/', 'x'};
        const std::uint8_t upper[kMapCardHeadBytes] = {'M', 'a', 'p'};
        std::uint8_t unended[kMapCardHeadBytes];
        std::memset(unended, 'a', sizeof(unended));
        const std::uint8_t empty[kMapCardHeadBytes] = {};
        check(!mapCardName(bad, got) && !mapCardName(upper, got) && !mapCardName(unended, got) && !mapCardName(empty, got),
              "a name no card file may have is refused");
    }
    {
        // One that begins again part-way (it gave up waiting, and asks anew):
        // sent its start again, not left waiting for it for ever.
        FetchHost host;
        check(host.ask(1, FetchFrom::MapCard, 9), "asks");
        int who = 0;
        FetchHost::Asked asked;
        check(host.nextAsked(who, asked), "its turn");
        host.begin(who, asked, 9, 60000, 60000, 0, 0);
        host.have(1, host.sending[0].head.id, 50, 0);
        check(host.ask(1, FetchFrom::MapCard, 9), "asks again");
        FetchHost::Sending *s = nullptr;
        std::uint32_t index = 99;
        check(host.next(s, index) && index == 0, "and is sent it from its start");
    }
    {
        std::uint8_t bytes[kNetReplyBytes];
        const int size = fetchHaveWrite(7, 4000, 0x8000000000000001ull, bytes);
        std::uint8_t id = 0;
        std::uint32_t base = 0;
        std::uint64_t bits = 0;
        check(size > 0 && size <= 32 && fetchHaveRead(bytes, size, id, base, bits) && id == 7 && base == 4000 &&
                  bits == 0x8000000000000001ull,
              "what a client has of a map's archive: a small frame, read back");
        bytes[3] = kNetFrameFetchData;
        check(!fetchHaveRead(bytes, size, id, base, bits), "a frame of another kind is not one");
    }
    testOnline();
    if (g_failures == 0)
        std::printf("test_airfetch: ok\n");
    return g_failures == 0 ? 0 : 1;
}
