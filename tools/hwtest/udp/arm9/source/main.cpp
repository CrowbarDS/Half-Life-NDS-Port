// The UDP probe: what the console's Wi-Fi carries through the IP stack the
// online game uses (the dswifi fork's, the same library), against
// udp_echo.py on a computer of the same network.
//
//   game   30 s as a match would be: 1200 bytes 20 times a second down, 100
//          bytes 30 times a second up, the ARM9 busy most of each frame and
//          the socket read once a frame. Under 2% lost is what is looked for.
//   echo   packets sent, sent back, and timed: sizes and rates
//   down   as the computer sends it, slow to fast
//   up     as fast as the console sends, counted by the computer
//   parts  datagrams over one Ethernet frame, which come in IP fragments
//
// "busy" is a frame of the game's: two screens long, its first 25 ms worked
// through without letting any other thread run. "cpu" is the share of the
// ARM9 the traffic took, by how much less often an idle loop went round than
// with no traffic (not told when busy).
//
// The network: the game's own connections (_nds/hl_nds/data/wifi.ini), else
// the console's saved ones. The computer: asked for by a broadcast, or its
// address alone in _nds/hl_nds/udpprobe.txt. The results go to
// _nds/hl_nds/udpspeed.txt (appended). No network's name or address is
// written there.

#include <algorithm>
#include <cerrno>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include <unistd.h>

#include <fat.h>
#include <nds.h>
#include <nds/cothread.h>
#include <nds/system_counter.h>

#include <dswifi9.h>
#include <dswifi_lwip.h>
#include <netinet/in.h>
#include <sys/socket.h>

#include "HlWifiSlots.hpp"

namespace
{
    using namespace hldata;

#ifndef PROBE_PORT
#define PROBE_PORT 27099
#endif
    constexpr std::uint16_t kPort = PROBE_PORT;
    constexpr std::uint32_t kMagic = 0x31505548; // "HUP1"
    constexpr int kMostPackets = 2048;
    constexpr int kMostBytes = 4096;

    enum Kind : std::uint16_t
    {
        kHello = 1,
        kHelloBack = 2,
        kEcho = 3,    ///< sent back as it is
        kAskDown = 4, ///< a: packets a second, b: how many; `size` each
        kDown = 5,
        kUp = 6,      ///< counted
        kAskUp = 7,
        kUpSays = 8,  ///< a: how many came, b: ms from the first to the last
    };

    struct Head
    {
        std::uint32_t magic, run, seq, time;
        std::uint16_t kind, size;
        std::uint32_t a, b;
    };
    static_assert(sizeof(Head) == 28);

    alignas(4) std::uint8_t packet[kMostBytes];
    alignas(4) std::uint8_t outgoing[kMostBytes];
    std::uint8_t seen[kMostPackets];
    std::uint32_t trips[kMostPackets]; ///< microseconds
    int sock = -1;
    sockaddr_in computer = {};
    std::uint32_t runNumber = 0;
    int refusedSends = 0, refusedWhy = 0; ///< sendto()'s failures, and the last one's errno
    std::FILE *report = nullptr;

    /// A line to the card, and a shorter one to the screen.
    void write(const char *format, ...)
    {
        if (report == nullptr)
            return;
        va_list args;
        va_start(args, format);
        std::vfprintf(report, format, args);
        va_end(args);
        std::fputc('\n', report);
        // (At once: the console may be switched off before the end.)
        std::fflush(report);
        fsync(fileno(report));
    }

    /// The seconds the ARM7's loop has run, by its own count.
    std::uint32_t arm7Seconds()
    {
        static std::uint32_t last = 0;
        while (fifoCheckValue32(FIFO_USER_01))
            last = fifoGetValue32(FIFO_USER_01);
        return last;
    }

    std::uint64_t now()
    {
        return systemCounterGetTicks() * 1000000 / (BUS_CLOCK / 64);
    }

    [[noreturn]] void stop(const char *why)
    {
        std::printf("\n%s\n\nSTART: leave\n", why);
        if (report != nullptr)
            std::fclose(report);
        for (;;)
        {
            cothread_yield_irq(IRQ_VBLANK);
            scanKeys();
            if (keysDown() & KEY_START)
                std::exit(0);
        }
    }

    // ------------------------------------------------------------ the network

    bool joinOwn()
    {
        WifiSlot slots[kWifiSlots];
        std::FILE *file = std::fopen("/_nds/hl_nds/data/wifi.ini", "rb");
        if (file == nullptr)
            return false;
        char text[2048];
        const std::size_t size = std::fread(text, 1, sizeof(text), file);
        std::fclose(file);
        wifiSlotsRead(text, size, slots);
        Wifi_InternetMode();
        for (int f = 0; f < 600 && !Wifi_LibraryModeReady(); ++f)
            cothread_yield_irq(IRQ_VBLANK);
        Wifi_ScanMode();
        for (int f = 0; f < 180; ++f)
            cothread_yield_irq(IRQ_VBLANK);
        for (const WifiSlot &slot : slots)
        {
            const std::size_t length = std::strlen(slot.ssid);
            for (int i = 0; length != 0 && i < Wifi_GetNumAP(); ++i)
            {
                Wifi_AccessPoint ap;
                Wifi_GetAPData(i, &ap);
                std::uint8_t key[64];
                const int keyBytes = wifiKeyBytes(slot, key);
                if (ap.ssid_len != length || std::memcmp(ap.ssid, slot.ssid, length) != 0 || keyBytes < 0)
                    continue;
                if (slot.manualIp)
                    Wifi_SetIP(slot.ip, slot.gateway, slot.mask, slot.dns1, slot.dns2);
                else
                    Wifi_SetIP(0, 0, 0, 0, 0);
                if (Wifi_ConnectSecureAP(&ap, keyBytes > 0 ? key : nullptr, static_cast<std::size_t>(keyBytes)) == 0)
                    return true;
            }
        }
        return false;
    }

    void join()
    {
        Wifi_LwipInstall();
        if (!Wifi_InitDefault(INIT_ONLY | WIFI_ATTEMPT_DSI_MODE))
            stop("The Wi-Fi did not start.");
        std::printf("Joining the Wi-Fi...\n");
        if (!joinOwn())
            Wifi_AutoConnect();
        for (int f = 0; f < 60 * 60; ++f)
        {
            cothread_yield_irq(IRQ_VBLANK);
            const int status = Wifi_AssocStatus();
            if (status == ASSOCSTATUS_ASSOCIATED)
                return;
            if (status == ASSOCSTATUS_CANNOTCONNECT)
                break;
        }
        stop("No Wi-Fi network joined.");
    }

    // ------------------------------------------------------------ the packets

    bool send(Kind kind, int size, std::uint32_t seq, std::uint32_t a = 0, std::uint32_t b = 0)
    {
        Head head = {kMagic, runNumber, seq, static_cast<std::uint32_t>(now()), kind, static_cast<std::uint16_t>(size), a, b};
        std::memcpy(outgoing, &head, sizeof(head));
        const int bytes = kind == kAskDown || kind == kAskUp ? static_cast<int>(sizeof(head)) : size;
        if (sendto(sock, outgoing, static_cast<std::size_t>(bytes), 0, reinterpret_cast<const sockaddr *>(&computer),
                   sizeof(computer)) == bytes)
            return true;
        ++refusedSends;
        refusedWhy = errno;
        return false;
    }

    /// One packet of this run's taken, if there is one: its size, or 0.
    int take(Head &head, sockaddr_in *who = nullptr)
    {
        for (;;)
        {
            sockaddr_in from = {};
            socklen_t room = sizeof(from);
            const int size =
                recvfrom(sock, packet, sizeof(packet), MSG_DONTWAIT, reinterpret_cast<sockaddr *>(&from), &room);
            if (size <= 0)
                return 0;
            if (size < static_cast<int>(sizeof(head)))
                continue;
            std::memcpy(&head, packet, sizeof(head));
            if (head.magic != kMagic || head.run != runNumber)
                continue;
            if (who != nullptr)
                *who = from;
            return size;
        }
    }

    void findComputer()
    {
        sock = socket(AF_INET, SOCK_DGRAM, 0);
        if (sock < 0)
            stop("No socket.");
        computer.sin_len = sizeof(computer);
        computer.sin_family = AF_INET;
        computer.sin_port = htons(kPort);
        computer.sin_addr.s_addr = 0xFFFFFFFF;
        if (std::FILE *file = std::fopen("/_nds/hl_nds/udpprobe.txt", "rb"))
        {
            char text[32] = {};
            std::uint32_t address = 0;
            if (std::fgets(text, sizeof(text), file) != nullptr)
            {
                text[std::strcspn(text, " \r\n")] = 0;
                if (wifiParseIp(text, address))
                    computer.sin_addr.s_addr = address;
            }
            std::fclose(file);
        }
        const int on = 1;
        setsockopt(sock, SOL_SOCKET, SO_BROADCAST, &on, sizeof(on));
        char own[16], other[16];
        wifiFormatIp(Wifi_GetIP(), own);
        wifiFormatIp(computer.sin_addr.s_addr, other);
        std::printf("This console: %s\nAsking %s\nfor udp_echo.py...\n", own, other);
        runNumber = static_cast<std::uint32_t>(now()) | 1;
        for (int tries = 0; tries < 40; ++tries)
        {
            send(kHello, 64, static_cast<std::uint32_t>(tries));
            for (int f = 0; f < 30; ++f)
            {
                cothread_yield_irq(IRQ_VBLANK);
                Head head;
                sockaddr_in from = {};
                while (take(head, &from) > 0)
                {
                    if (head.kind == kHelloBack)
                    {
                        computer.sin_addr = from.sin_addr;
                        wifiFormatIp(from.sin_addr.s_addr, other);
                        std::printf("Found it: %s\n", other);
                        return;
                    }
                }
            }
        }
        stop("udp_echo.py did not answer.\nIs it running, on the same\nnetwork, and let through\nthe firewall?");
    }

    // ---------------------------------------------------------------- the runs

    /// Lets the other threads run: on and on, or as the game does. Counts how
    /// often the idle loop goes round.
    struct Pace
    {
        bool busy;
        std::uint32_t turns = 0;

        void turn()
        {
            ++turns;
            if (!busy)
            {
                cothread_yield();
                return;
            }
            // (The work runs past one screen: the next is the second.)
            cothread_yield_irq(IRQ_VBLANK);
            const std::uint64_t from = now();
            while (now() - from < 25000)
            {
            }
            cothread_yield();
            cothread_yield();
        }
    };

    std::uint32_t idleTurns = 1; ///< the idle loop's turns a second with no traffic

    void measureIdle()
    {
        Pace pace{false};
        const std::uint64_t from = now();
        Head head;
        while (now() - from < 2000000)
        {
            pace.turn();
            take(head);
        }
        idleTurns = std::max<std::uint32_t>(pace.turns / 2, 1);
        write("idle turns/s %lu", static_cast<unsigned long>(idleTurns));
    }

    /// Permille of the ARM9 taken over `us`.
    int taken(const Pace &pace, std::uint64_t us)
    {
        if (pace.busy || us == 0)
            return -1;
        const std::uint64_t would = idleTurns * us / 1000000;
        return would == 0 || pace.turns >= would ? 0 : static_cast<int>(1000 - pace.turns * 1000 / would);
    }

    void tell(const char *name, const char *text, int cpu)
    {
        if (cpu >= 0)
            write("%-5s %s cpu %d.%d%%", name, text, cpu / 10, cpu % 10);
        else
            write("%-5s %s", name, text);
    }

    void echo(int size, int rate, int seconds, bool busy)
    {
        ++runNumber;
        std::memset(seen, 0, sizeof(seen));
        const int count = std::min(rate * seconds, kMostPackets);
        Pace pace{busy};
        int sent = 0, refused = 0, came = 0, twice = 0;
        const std::uint64_t from = now(), end = static_cast<std::uint64_t>(seconds) * 1000000;
        std::uint64_t at = 0;
        while (at < end + 800000)
        {
            pace.turn();
            at = now() - from;
            Head head;
            while (take(head) > 0)
            {
                if (head.kind != kEcho || head.seq >= static_cast<std::uint32_t>(count))
                    continue;
                if (seen[head.seq]++ != 0)
                    ++twice;
                else
                    trips[came++] = static_cast<std::uint32_t>(now()) - head.time;
            }
            while (sent < count && at >= static_cast<std::uint64_t>(sent) * 1000000 / static_cast<unsigned>(rate))
                refused += !send(kEcho, size, static_cast<std::uint32_t>(sent++));
        }
        std::sort(trips, trips + came);
        const auto ms = [&](int permille) -> unsigned long
        { return came == 0 ? 0 : trips[std::min(came - 1, came * permille / 1000)] / 100; };
        const int lost = sent - came, permille = sent == 0 ? 0 : lost * 1000 / sent;
        char text[160];
        std::snprintf(text, sizeof(text),
                      "%4d B x %3d/s %s lost %d/%d (%d.%d%%) refused %d twice %d trip ms mid %lu.%lu 95%% %lu.%lu most %lu.%lu",
                      size, rate, busy ? "busy" : "idle", lost, sent, permille / 10, permille % 10, refused, twice,
                      ms(500) / 10, ms(500) % 10, ms(950) / 10, ms(950) % 10, ms(1000) / 10, ms(1000) % 10);
        tell("echo", text, taken(pace, at));
        std::printf("echo %4dx%2d%c lost %d.%d%% %lums\n", size, rate, busy ? 'b' : ' ', permille / 10, permille % 10,
                    ms(500) / 10);
    }

    /// `rate` packets of `size` a second asked for; with `up`, 100 bytes 30
    /// times a second sent meanwhile.
    void down(const char *name, int size, int rate, int seconds, bool busy, bool up)
    {
        ++runNumber;
        std::memset(seen, 0, sizeof(seen));
        const int count = std::min(rate * seconds, kMostPackets);
        Pace pace{busy};
        int came = 0, twice = 0, late = 0, asks = 0, ups = 0;
        std::uint32_t most = 0;
        std::uint64_t first = 0, last = 0, gap = 0, at = 0, askAt = 0;
        const std::uint64_t from = now();
        const std::uint64_t end = static_cast<std::uint64_t>(count) * 1000000 / static_cast<unsigned>(rate) + 1500000;
        while (at < end && !(came == count))
        {
            pace.turn();
            at = now() - from;
            if (came == 0 && at >= askAt && asks < 5)
            {
                send(kAskDown, size, static_cast<std::uint32_t>(asks++), static_cast<std::uint32_t>(rate),
                     static_cast<std::uint32_t>(count));
                askAt = at + 300000;
            }
            Head head;
            int bytes;
            while ((bytes = take(head)) > 0)
            {
                if (head.kind != kDown || bytes != size || head.seq >= static_cast<std::uint32_t>(count))
                    continue;
                const std::uint64_t when = now() - from;
                if (seen[head.seq]++ != 0)
                {
                    ++twice;
                    continue;
                }
                if (came++ == 0)
                    first = when;
                else
                    gap = std::max(gap, when - last);
                last = when;
                late += head.seq < most;
                most = std::max(most, head.seq);
            }
            while (up && at >= static_cast<std::uint64_t>(ups) * 1000000 / 30)
                send(kUp, 100, static_cast<std::uint32_t>(ups++));
        }
        const std::uint64_t us = last > first ? last - first : 1;
        const int lost = count - came, permille = lost * 1000 / count;
        const unsigned long kb =
            came < 2 ? 0 : static_cast<unsigned long>(static_cast<std::uint64_t>(came - 1) * static_cast<unsigned>(size) * 10000 / 1024 * 1000 / us);
        char text[160];
        std::snprintf(text, sizeof(text),
                      "%4d B x %3d/s %s lost %d/%d (%d.%d%%) twice %d out of order %d  %lu.%lu KB/s  longest wait %lu ms", size,
                      rate, busy ? "busy" : "idle", lost, count, permille / 10, permille % 10, twice, late, kb / 10, kb % 10,
                      static_cast<unsigned long>(gap / 1000));
        tell(name, text, taken(pace, at));
        std::printf("%s %4dx%d%c lost %d.%d%% %luK\n", name, size, rate, busy ? 'b' : ' ', permille / 10, permille % 10, kb / 10);
    }

    void up(int size)
    {
        ++runNumber;
        Pace pace{false};
        std::uint32_t sent = 0, refused = 0;
        const std::uint64_t from = now();
        std::uint64_t at = 0;
        while (at < 3000000)
        {
            pace.turn();
            at = now() - from;
            if (send(kUp, size, sent))
                ++sent;
            else
                ++refused;
        }
        std::uint32_t got = 0, ms = 0;
        bool told = false;
        for (int tries = 0; tries < 10 && !told; ++tries)
        {
            // (What is still queued goes out first.)
            for (int f = 0; f < 20; ++f)
                cothread_yield_irq(IRQ_VBLANK);
            send(kAskUp, size, static_cast<std::uint32_t>(tries));
            for (int f = 0; f < 20 && !told; ++f)
            {
                cothread_yield_irq(IRQ_VBLANK);
                Head head;
                while (take(head) > 0)
                {
                    if (head.kind == kUpSays)
                    {
                        got = head.a;
                        ms = head.b;
                        told = true;
                    }
                }
            }
        }
        const unsigned long kb = ms == 0 ? 0
                                         : static_cast<unsigned long>(static_cast<std::uint64_t>(got) *
                                                                      static_cast<unsigned>(size) * 10000 / 1024 / ms);
        char text[160];
        std::snprintf(text, sizeof(text), "%4d B flat out: sent %lu refused %lu %s %lu  %lu.%lu KB/s  %lu packets/s", size,
                      static_cast<unsigned long>(sent), static_cast<unsigned long>(refused), told ? "came" : "NO ANSWER",
                      static_cast<unsigned long>(got), kb / 10, kb % 10,
                      static_cast<unsigned long>(ms == 0 ? 0 : static_cast<std::uint64_t>(got) * 1000 / ms));
        tell("up", text, -1);
        std::printf("up   %4d %luK %lu/%lu\n", size, kb / 10, static_cast<unsigned long>(got), static_cast<unsigned long>(sent));
    }

    /// What came and went, and was thrown away for want of room, by the
    /// library's own count.
    void counts(const char *name)
    {
        const unsigned long in = Wifi_GetStats(WSTAT_RXQUEUEDPACKETS), out = Wifi_GetStats(WSTAT_TXQUEUEDPACKETS);
        const unsigned long arm7 = arm7Seconds();
        std::printf(" in %lu out %lu state %d arm7 %lu\n", in, out, Wifi_AssocStatus(), arm7);
        if (refusedSends != 0)
            std::printf(" sends refused %d (%d)\n", refusedSends, refusedWhy);
        write("sends refused %d, last errno %d", refusedSends, refusedWhy);
        write("state %d, ARM7 %lu s", Wifi_AssocStatus(), arm7);
        write("%s: queued in %lu, lost there %lu; queued out %lu, refused there %lu", name,
              in,
              static_cast<unsigned long>(Wifi_GetStats(WSTAT_RXQUEUEDLOST)),
              out,
              static_cast<unsigned long>(Wifi_GetStats(WSTAT_TXQUEUEDREJECTED)));
    }

    /// More than two datagrams between two reads: what the IP stack keeps
    /// of them.
    void bunches()
    {
        for (const int rate : {60, 120})
            down("down", 1200, rate, 4, true, false);
        echo(1200, 120, 4, true);
        counts("bunches");
    }

    void all(bool whole)
    {
        measureIdle();
        counts("start");
        down("game", 1200, 20, 30, true, true);
        counts("game");
        if (!whole)
            return;
        for (const int size : {64, 508, 1200, 1400})
            for (const int rate : {20, 30, 60})
                echo(size, rate, 4, false);
        for (const int size : {64, 1200})
            for (const int rate : {20, 30, 60})
                echo(size, rate, 4, true);
        counts("echo");
        for (const int rate : {20, 40, 80, 160, 240})
            down("down", 1200, rate, 3, false, false);
        for (const int size : {508, 1400})
            down("down", size, 160, 3, false, false);
        for (const int rate : {20, 40, 80})
            down("down", 1200, rate, 3, true, false);
        counts("down");
        for (const int size : {64, 508, 1200, 1400})
            up(size);
        counts("up");
        for (const int size : {1472, 1500, 2900, 4000})
            down("parts", size, 20, 3, false, false);
        counts("parts");
    }
} // namespace

int main()
{
    consoleDemoInit();
    systemCounterSetup();
    std::printf("UDP probe 3 (%s)\n\n", isDSiMode() ? "DSi mode" : "DS mode");
#ifdef PROBE_ARGV
    // (For an emulator, which says nothing of where it was started from.)
    static char from[] = PROBE_ARGV;
    static char *given[] = {from, nullptr};
    __system_argv->argvMagic = ARGV_MAGIC;
    __system_argv->argc = 1;
    __system_argv->argv = given;
#endif
    if (fatInitDefault())
        report = std::fopen("/_nds/hl_nds/udpspeed.txt", "ab");
    if (report == nullptr)
        std::printf("No card (%s): screen only.\n", fatGetDefaultDrive());
    join();
    findComputer();
    write("\n--- udp probe, %s", isDSiMode() ? "DSi mode" : "DS mode");
    std::printf("\nA: everything (4 minutes)\nB: the match only (30 s)\nX: bunched packets (20 s)\nSTART: leave\n\n");
    for (;;)
    {
        cothread_yield_irq(IRQ_VBLANK);
        scanKeys();
        const int keys = keysDown();
        if (keys & KEY_START)
            break;
        if (keys & KEY_X)
        {
            bunches();
            std::printf("Done: udpspeed.txt\n");
        }
        if (keys & (KEY_A | KEY_B))
        {
            all((keys & KEY_A) != 0);
            std::printf("Done: udpspeed.txt\n");
        }
    }
    if (report != nullptr)
        std::fclose(report);
    return 0;
}
