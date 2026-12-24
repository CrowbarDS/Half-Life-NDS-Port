// (Games between consoles: only in a program that has them, HlGameBuild.hpp.)
#include "HlGameBuild.hpp"
#if HLDS_WITH(NET)
#include "net/NetLink.hpp"

#include <cstdio>
#include <cstdlib>
#include <cstring>

#include <nds.h>

#include <dswifi9.h>
#include <dswifi_dlplay.h>

#include "DebugLog.hpp"
#include "Global.hpp"
#include "Overlay.hpp"
#include "HlIcon.hpp"
#include "HlNet.hpp"
#include "net/NetRelay.hpp"

// All of dswifi is in this file. What it took Skyjo-DS to find out, kept:
//
//   - A mode change is asked for and happens later (the other processor does
//     it): nothing that depends on it is done before Wifi_LibraryModeReady().
//   - Going idle alone leaves the frame sizes of the last session set: a
//     second session as host then says the wrong ones in its beacon, and
//     nobody can join. Hence the pass through client mode in shutdown().
//   - Entering scan mode forgets the handler for the host's frames: it is
//     set again at every join.
//   - Asking how the association stands is what keeps one going.

namespace hlrt::netlink
{
    namespace
    {
        using hldata::kNetCmdBytes;
        using hldata::kNetPlayers;
        using hldata::kNetReplyBytes;
        using hldata::kNetShortReplyBytes;

        constexpr int kModeWaitFrames = 90;
#if HLDS_WITH(OPFOR)
        constexpr const char *kSsid = "OPFOR";
#else
        constexpr const char *kSsid = "HALFLIFE";
#endif

#ifndef HLDS_CHILD
        bool relay = false; ///< online: NetRelay's, not the radio's
#else
        constexpr bool relay = false; ///< (a console sent the game is never online)
#endif
        bool started = false;
        bool hosting = false;
        bool client = false;
        bool apScanning = false; ///< ONLINE SETTINGS' (apScan)
        bool offering = false;

        // What has come, and has not been read: a ring that the interrupt
        // fills and the frame empties. (One writer, one reader: the indices
        // are each written by one side only.) One pool, in slots as big as
        // what comes: a client's, twenty-four of the host's frames (four a
        // frame while a map is sent, and a loader busy for a few); a host's,
        // the clients' smaller ones -- seventy-seven of them. On the heap
        // while the radio is on: a console sent the game has not 17 KB to
        // keep for it.
        struct Frame
        {
            std::uint16_t size;
            std::uint8_t from;
            std::uint8_t bytes[1]; ///< (as many as the slot has room for)
        };
        constexpr int kSlotHead = 4;
        constexpr int kPoolBytes = 24 * (kSlotHead + kNetCmdBytes);
        std::uint8_t *pool = nullptr;
        int slotBytes = kSlotHead + kNetCmdBytes;
        int slotCount = kPoolBytes / (kSlotHead + kNetCmdBytes);
        volatile int ringHead = 0; ///< the next to read
        volatile int ringTail = 0; ///< the next to write
        volatile unsigned ringDropped = 0;
        Frame &slot(int n) { return *reinterpret_cast<Frame *>(pool + n * slotBytes); }

        void keep(int from, int base, int len)
        {
            const int next = (ringTail + 1) % slotCount;
            if (pool == nullptr || len <= 0 || len > slotBytes - kSlotHead || next == ringHead)
            {
                if (next == ringHead)
                    ++ringDropped;
                return;
            }
            Frame &frame = slot(ringTail);
            Wifi_RxRawReadPacket(base, len, frame.bytes);
            frame.size = static_cast<std::uint16_t>(len);
            frame.from = static_cast<std::uint8_t>(from);
            ringTail = next;
        }
        // (In an interrupt: nothing here may allocate or print.)
        void fromClient(Wifi_MPPacketType type, int aid, int base, int len)
        {
            if (type == WIFI_MPTYPE_REPLY && aid >= 1 && aid < kNetPlayers)
                keep(aid, base, len);
        }
        volatile Sink sink = nullptr;

        // The host's queue, the library's: kept with more than the radio can
        // send in a video frame (four or five), so that it is never without,
        // and no more than that, as what waits there is answered late.
        constexpr int kQueueKept = 8;
        constexpr int kQueueMost = 40; ///< (it has room for some thirty)
        constexpr int kQueueStuck = 30; ///< frames none has left it for
        std::uint16_t queued = 0, queueSeen = 0;
        int queueStill = 0;
        bool answersShort = false;
        void fromHost(Wifi_MPPacketType type, int base, int len)
        {
            if (type != WIFI_MPTYPE_CMD)
                return;
            const Sink take = sink;
            if (take != nullptr && len > 0 &&
                take(static_cast<const std::uint8_t *>(Wifi_RxRawReadPacketPointer(static_cast<u32>(base))), len))
                return;
            keep(0, base, len);
        }

        void waitForMode()
        {
            for (int i = 0; i < kModeWaitFrames && !Wifi_LibraryModeReady(); ++i)
                Global::waitVBlank();
        }
        bool start()
        {
            if (started)
                return true;
            // (Online before, this time the program runs: the library is in
            // the DSi's mode for good, and has no local play.)
#ifndef HLDS_CHILD
            if (netrelay::holdsWifi())
                return false;
#endif
            if (pool == nullptr)
                pool = static_cast<std::uint8_t *>(std::malloc(kPoolBytes));
            // (The library's own thread brings what the radio has, local play
            // or online: its Wifi_Update, woken by the ARM7's word.)
            if (pool == nullptr || !Wifi_InitDefault(INIT_ONLY | WIFI_LOCAL_ONLY))
                return false;
            started = true;
            return true;
        }
        void forget()
        {
            ringHead = ringTail = 0;
        }
        /// The pool in slots for frames of `bytes` (before the radio is
        /// told to give any).
        void shape(int bytes)
        {
            forget();
            slotBytes = (kSlotHead + bytes + 3) & ~3;
            slotCount = kPoolBytes / slotBytes;
        }
        Wifi_AccessPoint hostNamed(const std::uint8_t address[6])
        {
            Wifi_AccessPoint ap = {};
            std::memcpy(ap.bssid, address, sizeof(ap.bssid));
            ap.channel = static_cast<u8>(kChannel);
            std::strncpy(ap.ssid, kSsid, sizeof(ap.ssid) - 1);
            ap.ssid_len = static_cast<u8>(std::strlen(kSsid));
            return ap;
        }

        u16 dlTitle[DSWIFI_DLPLAY_TITLE_LEN];
        u16 dlDescription[DSWIFI_DLPLAY_DESC_LEN];
        std::uint8_t dlParam[DSWIFI_DLPLAY_USER_PARAM_SIZE];
    } // namespace

    void useRelay(bool on)
    {
#ifndef HLDS_CHILD
        if (on == relay)
            return;
        // (The two are never on at once: a DSi's Internet is not in the
        // mode the radio's local play needs.)
        powerDown();
        relay = on;
#else
        (void)on;
#endif
    }

    bool usingRelay()
    {
        return relay;
    }

    bool radioOn()
    {
#ifndef HLDS_CHILD
        if (relay || netrelay::holdsWifi())
            return true;
#endif
        return started;
    }

    int failStage()
    {
        if (relay)
            return netrelay::failStage();
        return Wifi_GetInitFailStage();
    }

    void shutdown()
    {
        if (relay)
            return netrelay::shutdown();
        dlStop();
        if (started)
        {
            Wifi_MultiplayerFromClientSetPacketHandler(nullptr);
            Wifi_MultiplayerFromHostSetPacketHandler(nullptr);
            Wifi_DisconnectAP();
            Wifi_MultiplayerClientMode(8);
            Wifi_IdleMode();
            waitForMode();
        }
        hosting = client = apScanning = false;
        forget();
    }

    void powerDown()
    {
        if (relay)
            return netrelay::powerDown();
        if (!started)
            return;
        shutdown();
        Wifi_DisableWifi();
        for (int i = 0; i < kModeWaitFrames; ++i)
        {
            if (Wifi_Deinit())
                break;
            Global::waitVBlank();
        }
        started = false;
        // (Nothing comes in now: the handlers are gone with the library.)
        const int ime = enterCriticalSection();
        std::free(pool);
        pool = nullptr;
        forget();
        leaveCriticalSection(ime);
    }

    bool host(const char *name, int most)
    {
        if (relay)
            return netrelay::host(name, most);
        if (!start())
            return false;
        if (hosting)
        {
            Wifi_MultiplayerAllowNewClients(true);
            return true;
        }
        shape(kNetReplyBytes);
        // (As many clients as the match lets play: the radio refuses the rest.)
        most = most < 2 ? 2 : (most > kNetPlayers ? kNetPlayers : most);
        if (Wifi_MultiplayerHostMode(most - 1, kNetCmdBytes, kNetReplyBytes) != 0)
            return false;
        answersShort = false;
        Wifi_MultiplayerFromClientSetPacketHandler(fromClient);
        waitForMode();
        Wifi_SetChannel(kChannel);
        // (The beacon's name is UTF-16, a whole field of it: what clients
        // see in their list.)
        u16 wide[DSWIFI_BEACON_NAME_SIZE / sizeof(u16)] = {};
        int length = 0;
        for (; name[length] != 0 && length < static_cast<int>(sizeof(wide) / sizeof(wide[0])); ++length)
            wide[length] = static_cast<u8>(name[length]);
        Wifi_MultiplayerHostName(wide, static_cast<u8>(length));
        Wifi_MultiplayerAllowNewClients(true);
        Wifi_BeaconStart(kSsid, kGameId);
        hosting = true;
        client = false;
        return true;
    }

    unsigned clients()
    {
        if (relay)
            return netrelay::clients();
        return hosting ? (Wifi_MultiplayerGetClientMask() & (((1u << kNetPlayers) - 1) & ~1u)) : 0;
    }

    void hostRoom(const std::uint8_t *bytes, int size)
    {
        if (relay)
            return netrelay::hostRoom(bytes, size);
        if (!hosting)
            return;
        // (The beacon made again with it: what is looking for a game sees
        // it at the next one.)
        Wifi_MultiplayerHostGameData(bytes, static_cast<size_t>(size));
        Wifi_BeaconStart(kSsid, kGameId);
    }

    bool hostRoomAt(int index, std::uint8_t *bytes, int &size, int &rssi)
    {
        if (relay)
            return netrelay::hostRoomAt(index, bytes, size, rssi);
        size = 0;
        rssi = 0;
        if (!client || index < 0 || index >= Wifi_GetNumAP())
            return false;
        Wifi_AccessPoint ap;
        Wifi_GetAPData(index, &ap);
        if (ap.nintendo.game_id != kGameId)
            return false;
        size = ap.nintendo.game_data_len;
        std::memcpy(bytes, ap.nintendo.game_data, static_cast<std::size_t>(size));
        rssi = ap.rssi;
        return true;
    }

    int strength()
    {
        if (relay)
            return netrelay::strength();
        if (!client || !joined())
            return 0;
        // (The value is the answer: no buffer.)
        const int rssi = Wifi_GetData(WIFIGETDATA_RSSI, 0, nullptr);
        return rssi > 0 ? rssi : 0;
    }

    void admit(bool allow)
    {
        if (relay)
            return netrelay::admit(allow);
        if (hosting)
            Wifi_MultiplayerAllowNewClients(allow);
    }

    void kick(int c)
    {
        if (relay)
            return netrelay::kick(c);
        if (hosting && c >= 1 && c < kNetPlayers)
            Wifi_MultiplayerKickClientByAID(c);
    }

#ifndef HLDS_CHILD
    bool clientAddress(int c, std::uint8_t out[6])
    {
        if (relay || !hosting || c < 1 || c >= kNetPlayers)
            return false;
        Wifi_ConnectedClient clients[WIFI_MAX_MULTIPLAYER_CLIENTS];
        const int count = Wifi_MultiplayerGetClients(WIFI_MAX_MULTIPLAYER_CLIENTS, clients);
        for (int n = 0; n < count; ++n)
        {
            if (clients[n].association_id != c || clients[n].state != WIFI_CLIENT_ASSOCIATED)
                continue;
            // (Each half-word low byte first, as the radio's own address is.)
            for (int i = 0; i < 3; ++i)
            {
                out[i * 2] = static_cast<std::uint8_t>(clients[n].macaddr[i]);
                out[i * 2 + 1] = static_cast<std::uint8_t>(clients[n].macaddr[i] >> 8);
            }
            return true;
        }
        return false;
    }
#endif

    bool scan()
    {
        if (relay)
            return netrelay::scan();
        if (!start())
            return false;
        shape(kNetCmdBytes);
        if (Wifi_MultiplayerClientMode(kNetReplyBytes) != 0)
            return false;
        Wifi_MultiplayerFromHostSetPacketHandler(fromHost);
        waitForMode();
        Wifi_ScanMode();
        client = true;
        hosting = false;
        return true;
    }

    bool apScan()
    {
        if (relay || !start())
            return false;
        client = false;
        hosting = false;
        Wifi_ScanModeFilter(WSCAN_LIST_AP_ALL);
        apScanning = true;
        return true;
    }

    bool apAt(int index, AccessPoint &out)
    {
        if (!apScanning || index < 0 || index >= Wifi_GetNumAP())
            return false;
        Wifi_AccessPoint ap;
        Wifi_GetAPData(index, &ap);
        // (A network that does not say its name, or a console's game: none
        // to keep.)
        if (ap.ssid_len == 0 || ap.ssid[0] == 0 || (ap.flags & WFLAG_APDATA_NINTENDO_TAG))
            return false;
        std::memcpy(out.ssid, ap.ssid, sizeof(out.ssid));
        out.ssid[32] = 0;
        out.security = ap.security_type == AP_SECURITY_OPEN  ? 0
                       : ap.security_type == AP_SECURITY_WEP ? 1
                                                             : 2;
        out.rssi = ap.rssi;
        return true;
    }

    int found()
    {
        if (relay)
            return netrelay::found();
        return client || apScanning ? Wifi_GetNumAP() : 0;
    }

    bool hostAt(int index, char *name, int room, int *players, int *most)
    {
        if (relay)
            return netrelay::hostAt(index, name, room, players, most);
        if (!client || index < 0 || index >= Wifi_GetNumAP())
            return false;
        Wifi_AccessPoint ap;
        Wifi_GetAPData(index, &ap);
        if (ap.nintendo.game_id != kGameId || !ap.nintendo.allows_connections)
            return false;
        if (name != nullptr && room > 0)
        {
            // (The host's own name, as its beacon gives it: eight-bit here,
            // as Wifi_MultiplayerHostName was given it.)
            int n = 0;
            for (; n < room - 1 && n < static_cast<int>(ap.nintendo.name_len); ++n)
                name[n] = static_cast<char>(ap.nintendo.name[n]);
            name[n] = 0;
        }
        if (players != nullptr)
            *players = ap.nintendo.players_current;
        if (most != nullptr)
            *most = ap.nintendo.players_max;
        return true;
    }

    bool join(int index)
    {
        if (relay)
            return netrelay::join(index);
        if (!client || index < 0 || index >= Wifi_GetNumAP())
            return false;
        Wifi_AccessPoint ap;
        Wifi_GetAPData(index, &ap);
        Wifi_MultiplayerFromHostSetPacketHandler(fromHost);
        Wifi_ConnectOpenAP(&ap);
        return true;
    }

    bool joinDirect(const std::uint8_t address[6], bool again)
    {
        if (!again)
        {
            if (!start())
                return false;
            shape(kNetCmdBytes);
            if (Wifi_MultiplayerClientMode(kNetReplyBytes) != 0)
                return false;
            Wifi_MultiplayerFromHostSetPacketHandler(fromHost);
            waitForMode();
            client = true;
            hosting = false;
        }
        else if (!client)
            return false;
        Wifi_AccessPoint ap = hostNamed(address);
        Wifi_ConnectOpenAP(&ap);
        return true;
    }

    bool reconnecting()
    {
        return relay && netrelay::reconnecting();
    }

    bool joined()
    {
        if (relay)
            return netrelay::joined();
        return client && Wifi_AssocStatus() == ASSOCSTATUS_ASSOCIATED;
    }

    bool refused()
    {
        if (relay)
            return netrelay::refused();
        return client && Wifi_AssocStatus() == ASSOCSTATUS_CANNOTCONNECT;
    }

    void send(const void *bytes, int size)
    {
        if (relay)
            return netrelay::send(bytes, size);
        if (size <= 0)
            return;
        if (hosting)
        {
            if (Wifi_MultiplayerHostCmdTxFrame(bytes, static_cast<std::size_t>(size)) == 0)
                ++queued;
        }
        // (More than the host has left room for would be said over the next
        // guest's: let go of. Whoever writes it asks answerBytes() first.)
        else if (client && size <= answerBytes())
            Wifi_MultiplayerClientReplyTxFrame(bytes, static_cast<std::size_t>(size));
    }

    int answerBytes()
    {
        const int room = relay || hosting ? -1 : Wifi_MultiplayerClientGetReplySize();
        return room > 0 && room < kNetReplyBytes ? room : kNetReplyBytes;
    }

#ifndef HLDS_CHILD
    int sendRoom(int online)
    {
        if (relay || !hosting)
            return online;
        // (Those given to the library, less those it has begun to send: both
        // wrap. Out of step -- it sent frames of its own, for Download Play,
        // or let go of some as its mode changed, and none leaves a queue that
        // is said to have some -- they are put back together.)
        Wifi_MultiplayerHostCounters counts = {};
        Wifi_MultiplayerGetHostCounters(&counts);
        const int waiting = static_cast<std::int16_t>(static_cast<std::uint16_t>(queued - counts.cmd_armed));
        queueStill = counts.cmd_armed == queueSeen ? queueStill + 1 : 0;
        queueSeen = counts.cmd_armed;
        if (waiting < 0 || waiting > kQueueMost || queueStill > kQueueStuck)
        {
            queued = counts.cmd_armed;
            queueStill = 0;
            return kQueueKept;
        }
        return waiting < kQueueKept ? kQueueKept - waiting : 0;
    }

    void shortAnswers(bool on)
    {
        if (relay || !hosting || on == answersShort)
            return;
        if (Wifi_MultiplayerHostSetReplySize(on ? kNetShortReplyBytes : kNetReplyBytes) == 0)
            answersShort = on;
    }
#endif

    int take(std::uint8_t *into, int &from)
    {
        if (relay)
            return netrelay::take(into, from);
        if (ringHead == ringTail)
            return 0;
        const Frame &frame = slot(ringHead);
        const int size = frame.size;
        std::memcpy(into, frame.bytes, static_cast<std::size_t>(size));
        from = frame.from;
        ringHead = (ringHead + 1) % slotCount;
        return size;
    }

    unsigned dropped()
    {
        if (relay)
            return netrelay::dropped();
        return ringDropped;
    }

    void setSink(Sink take)
    {
        sink = take;
    }

    void address(std::uint8_t out[6])
    {
        if (relay)
            return netrelay::address(out);
        std::memset(out, 0, 6);
        if (start())
            Wifi_GetData(WIFIGETDATA_MACADDRESS, 6, out);
    }

    void ownerName(char *out, int room)
    {
        // The name the console's owner gave it; plain letters of it.
        int n = 0;
        for (int i = 0; i < PersonalData->nameLen && n < room - 1; ++i)
        {
            const u16 c = static_cast<u16>(PersonalData->name[i]);
            out[n++] = c >= 32 && c < 127 ? static_cast<char>(c) : '?';
        }
        if (n == 0 && room > 6)
        {
            std::strcpy(out, "Player");
            n = 6;
        }
        out[n] = 0;
    }

    // ----------------------------------------------------------- Download Play
    // (The library's Download Play is an overlay of its own, dlplay: read in
    // when an offer begins, and kept there while it lasts -- its leave check
    // ends one, GameDll.arm.cpp -- so each call below that reaches it does so
    // only while offering, checked.)

    /// `text`'s plain letters into `out`, a field of `room` the menus read
    /// as UTF-16, the rest of it zeros; how many it took.
    static u8 dlText(u16 *out, std::size_t room, const char *text)
    {
        const std::size_t length = std::strlen(text) > room ? room : std::strlen(text);
        for (std::size_t i = 0; i < room; ++i)
            out[i] = i < length ? static_cast<u16>(static_cast<unsigned char>(text[i])) : 0;
        return static_cast<u8>(length);
    }

    HL_OVL_GATED bool dlStart(const void *rom, std::size_t size, const char *title, const char *description,
                              const void *param, const void *icon)
    {
        if (!start())
            return false;
        if (offering)
            return true;
        shutdown();
        HL_OVL_BRING(Dlplay);
        Wifi_DlPlaySetSmallFrame(false);
        std::memcpy(dlParam, param, sizeof(dlParam));
        Wifi_DlPlayInfo info = {};
        // (Its title given, or the menus show none: with `info`, the
        // library takes nothing from the program's banner.)
        info.title = dlTitle;
        info.title_len = dlText(dlTitle, DSWIFI_DLPLAY_TITLE_LEN, title);
        info.description = dlDescription;
        info.description_len = dlText(dlDescription, DSWIFI_DLPLAY_DESC_LEN, description);
        info.max_players = kNetPlayers;
        info.user_param = dlParam;
        // (Copied as it starts: `icon` need only last the call.)
        info.icon_bitmap = icon;
        info.icon_palette = icon != nullptr ? static_cast<const std::uint8_t *>(icon) + hldata::kIconPixelBytes : nullptr;
        if (Wifi_DlPlayStart(rom, size, &info) != 0)
            return false;
        // (After the start, which sets both back.) Nobody is started until
        // all are: the host cannot offer the program and run the game's own
        // radio at once. And nobody is sent it until all who are coming
        // have come (dlGather).
        Wifi_DlPlaySetBootMode(WIFI_DLPLAY_BOOT_MANUAL);
        Wifi_DlPlaySetGather(true);
        offering = true;
        return true;
    }

    HL_OVL_GATED void dlGather(bool hold)
    {
        if (!offering)
            return;
        HL_OVL_GATE(Dlplay);
        Wifi_DlPlaySetGather(hold);
    }

    HL_OVL_GATED void dlUpdate()
    {
        if (!offering)
            return;
        HL_OVL_GATE(Dlplay);
        Wifi_DlPlayUpdate();
    }

    HL_OVL_GATED void dlStop()
    {
        if (!offering)
            return;
        HL_OVL_GATE(Dlplay);
        Wifi_DlPlayStop();
        offering = false;
    }

    bool dlActive()
    {
        return offering;
    }

    HL_OVL_GATED unsigned dlGuests()
    {
        if (!offering)
            return 0;
        HL_OVL_GATE(Dlplay);
        return Wifi_DlPlayGetClientMask();
    }

    namespace
    {
        // (Guest n's state, and how far it has got: only while offering.)
        HL_OVL_GATED int dlState(int n)
        {
            if (!offering)
                return -1;
            HL_OVL_GATE(Dlplay);
            return Wifi_DlPlayGetClientState(n);
        }

        HL_OVL_GATED void dlBlocks(int n, int &current, int &total)
        {
            current = total = 0;
            if (!offering)
                return;
            HL_OVL_GATE(Dlplay);
            Wifi_DlPlayGetClientProgress(n, &current, &total);
        }
    } // namespace

    int dlProgress(int n)
    {
        if (!(dlGuests() & (1u << n)))
            return -1;
        if (dlState(n) == WIFI_DLPLAY_BOOTING)
            return 100;
        int current = 0, total = 0;
        dlBlocks(n, current, total);
        return total <= 0 ? 0 : (current >= total ? 99 : (current * 100) / total);
    }

    bool dlChecking(int n)
    {
        return (dlGuests() & (1u << n)) && dlState(n) == WIFI_DLPLAY_VERIFYING;
    }

    bool dlFailed(int n)
    {
        return (dlGuests() & (1u << n)) && dlState(n) == WIFI_DLPLAY_ERROR;
    }

    HL_OVL_GATED const char *dlName(int n)
    {
        if (!(dlGuests() & (1u << n)))
            return "";
        HL_OVL_GATE(Dlplay);
        const char *name = Wifi_DlPlayGetClientNameByAID(n);
        return name != nullptr ? name : "";
    }

    bool dlAllReady()
    {
        int guests = 0;
        for (int n = 1; n < 16; ++n)
        {
            // (One that failed is not waited for.)
            if (!(dlGuests() & (1u << n)) || dlState(n) == WIFI_DLPLAY_ERROR)
                continue;
            if (dlState(n) != WIFI_DLPLAY_BOOTING)
                return false;
            ++guests;
        }
        return guests > 0;
    }

    HL_OVL_GATED DlCounts dlCounts()
    {
        DlCounts counts;
        Wifi_MultiplayerHostCounters host = {};
        Wifi_MultiplayerGetHostCounters(&host);
        counts.armed = host.cmd_armed;
        counts.done = host.cmd_done;
        counts.retried = host.cmd_retry;
        if (!offering)
            return counts; // (the rest is the offer's)
        HL_OVL_GATE(Dlplay);
        counts.refused = Wifi_DlPlayGetDiag()->cmd_tx_failures;
        for (int n = 1; n < 16; ++n)
        {
            int current = 0, total = 0;
            if (dlGuests() & (1u << n))
                Wifi_DlPlayGetClientProgress(n, &current, &total);
            if (current > 0 && static_cast<unsigned>(current) > counts.blocks)
                counts.blocks = static_cast<unsigned>(current);
        }
        return counts;
    }

    unsigned txRefused()
    {
        if (relay)
            return 0;
        return started ? Wifi_GetStats(WSTAT_TXQUEUEDREJECTED) : 0;
    }

    HL_OVL_GATED void dlFast(bool fast)
    {
        if (!offering)
            return;
        HL_OVL_GATE(Dlplay);
        Wifi_DlPlaySetPace(4, fast ? 64 : 6);
    }

    HL_OVL_GATED void dlLock(bool locked)
    {
        if (!offering)
            return;
        HL_OVL_GATE(Dlplay);
        Wifi_DlPlayLockRoom(locked);
    }

    HL_OVL_GATED bool dlBootAll()
    {
        if (!offering)
            return false;
        HL_OVL_GATE(Dlplay);
        return Wifi_DlPlayBootAll();
    }
} // namespace hlrt::netlink
#endif // HLDS_WITH(NET)
