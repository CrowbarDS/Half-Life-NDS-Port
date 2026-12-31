// Online play's relay client (tools/relay), in the library loaded the first
// time the console goes online (dsl/online.dsl: source/net/OnlineApi.hpp,
// source/net/OnlineDll.cpp), with the IP stack it talks through (dswifi's,
// apart: dswifi_lwip.h). The program's NetRelay.hpp functions hand each call
// here (source/net/NetRelay.cpp); what this calls of the program is the
// program's (build.py links it against the program's ELF).

#include "net/NetRelay.hpp"
#include "net/OnlineApi.hpp"
#include "game/FamilyApi.hpp"

#include <cstdio>
#include <cstring>

#include <nds.h>
#include <nds/cothread.h>

#include <arpa/inet.h>
#include <dswifi9.h>
#include <dswifi_lwip.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include "Global.hpp"
// (Its own copies of these: the program's are in its front end's overlay.)
#define HL_INI_LINKAGE static inline
#include "HlIni.hpp"
#include "HlNet.hpp"
#include "HlRelay.hpp"
#include "HlSeek.hpp"
// (Its own copies of these: the program's are in its front end's overlay.)
#define HL_WIFI_SLOTS_LINKAGE static inline
#include "HlWifiSlots.hpp"
#include "HlWpaKey.hpp"

// What is learnt of dswifi's Internet side, kept:
//
//   - The IP stack is a cooperative thread (dswifi's own): it only runs when
//     the program yields. swiWaitForVBlank does not -- it halts -- so the
//     frame yields here (pump), and every wait here is cothread_yield_irq.
//   - Local multiplayer is not there in DSi mode: the radio (NetLink) and
//     this are never on at once; NetLink powers one down for the other.

namespace hlrt::relay
{
    using netrelay::Connect;

    // (NetRelay.hpp's, here in this library's own namespace: the program has
    // its own of each, which hand their calls here.)
    const char *unavailable();
    bool holdsWifi();
    const char *why();
    int failStage();
    void connectBegin();
    Connect connectStep();
    const char *connectText();
    void connectCancel();
    bool ready();
    void keepAlive();
    void shutdown();
    void powerDown();
    bool host(const char *name, int most);
    unsigned clients();
    void hostRoom(const std::uint8_t *bytes, int size);
    bool hostRoomAt(int index, std::uint8_t *bytes, int &size, int &rssi);
    int strength();
    void admit(bool allow);
    void kick(int c);
    bool scan();
    int found();
    bool hostAt(int index, char *name, int room, int *players, int *most);
    bool join(int index);
    bool joined();
    bool reconnecting();
    bool refused();
    void send(const void *bytes, int size);
    int take(std::uint8_t *into, int &from);
    unsigned dropped();
    void address(std::uint8_t out[6]);
    void setName(const char *name);
    const char *refusedText();
    const char *letGo();
    bool knock(int &ticket, char *name);
    void answer(int ticket, bool yes);
    void allowVoice(bool allow);
    void sendVoice(int player, int number, int rate, const std::uint8_t *packet);
    bool takeVoice(int &player, int &number, int &rate, std::uint8_t *packet);
    void radioCounts(char *out, int room);
    void connectAgain();
    bool seek(const char *name);
    std::uint8_t seekStep(int &online);
    bool seekNews(char *name, bool &match);
    std::uint8_t link(int &pingMs, int &lost);

    namespace
    {
        using namespace hldata;

#define HL_TWL_TEXT(name, text) const char name[] = text
        HL_TWL_TEXT(kIniName, "server.ini");
        HL_TWL_TEXT(kIniHost, "host");
        HL_TWL_TEXT(kIniPort, "port");
        HL_TWL_TEXT(kOldHost, HL_RELAY_OLD_HOST);
        HL_TWL_TEXT(kNewHost, HL_RELAY_HOST);
        HL_TWL_TEXT(kText, "%s");
        HL_TWL_TEXT(kNoIni, "No server.ini on the card (_nds/hl_nds/data)");
        HL_TWL_TEXT(kNoStart, "The wireless would not start (%d)");
        HL_TWL_TEXT(kNoNetwork, "No saved Wi-Fi connection would connect");
        HL_TWL_TEXT(kSlotNoConnect, "Slot %d (%s) would not connect: is its key right?");
        HL_TWL_TEXT(kSlotBadKey, "Slot %d's key is not one a %s network takes");
        HL_TWL_TEXT(kNeedsDsi, "%s needs WPA: a DSi's, in its own mode");
        HL_TWL_TEXT(kNoName, "The relay's name was not found");
        HL_TWL_TEXT(kNoSocket, "No socket for the relay");
        HL_TWL_TEXT(kNoAnswer, "The relay did not answer (%s:%d)");
        HL_TWL_TEXT(kGameOlder, "Update the game: the relay is v%d, the game v%d");
        HL_TWL_TEXT(kRelayOlder, "The relay is older than the game (v%d, game v%d)");
#undef HL_TWL_TEXT

        constexpr std::uint32_t kConnectFrames = 20 * 60; ///< to join a saved network
        constexpr std::uint32_t kAnswerFrames = 5 * 60; ///< for the relay to answer
        /// For the network's DNS to say where the relay is: lwIP's four
        /// tries at the first server, 1, 1, 2 and 3 s apart.
        constexpr std::uint32_t kFindFrames = 8 * 60;
        constexpr int kRingSlots = 24;
        constexpr int kHeardSlots = 12; ///< voice packets come, not yet read
        /// Nothing from the relay for this long, while listening (it answers
        /// a Ping each second): the session is taken up again, as from
        /// another address (the network dropped a moment, or the router gave
        /// another port).
        constexpr std::uint32_t kRelayQuietFrames = 3 * 60;
        /// Coming in, not answered for this long: given up.
        constexpr std::uint32_t kEnterFrames = 10 * 60;
        /// Taking a session up again, not answered for this long: given up.
        /// A minute: a home network drops for longer than a few seconds (8,
        /// before -- "The relay stopped answering" on a DSi in a lobby), and
        /// the relay keeps the console and its room 3.5 minutes. NetGame does
        /// not count the host's silence meanwhile (reconnecting()).
        constexpr std::uint32_t kResumeFrames = 60 * 60;
        /// The console's own Wi-Fi not associated, looked at each second, this
        /// many times in a row: the connection is taken for gone, and joined
        /// again (rejoin). Looking for players while playing alone, it is only
        /// said to be lost: the Seeker goes online again in its own time.
        constexpr int kWifiDownLooks = 2, kSeekDownLooks = 5;
        /// The relay not answering for this long, whatever the Wi-Fi says of
        /// itself: the network joined again. (The library up to 94858f0 said
        /// "associated" for ever once it had been; and an access point that
        /// was turned off and on has forgotten the console without a word.)
        constexpr std::uint32_t kUnansweredFrames = 10 * 60;
        /// Joining one of the console's own saved networks again: the list of
        /// networks in range is the one from before until a scan has begun.
        constexpr std::uint32_t kStaleFrames = 60;
        // Why it was let go, apart from the relay's own reasons (RelayBye).
        constexpr std::uint8_t kByeForgotten = 250; ///< the relay does not know it (Unknown)
        constexpr std::uint8_t kByeNoAnswer = 251;  ///< nothing heard from the relay
        constexpr std::uint8_t kByeWifi = 252;      ///< the console's Wi-Fi connection went

        enum class Role : std::uint8_t
        {
            None,
            Host,
            Scan,
            Client,
            Seek, ///< playing alone, looking for others (netrelay::seek)
        };

        // (Plain variables, a few bytes on a DS too: what is read before it
        // is known to be a DSi.)
        bool started = false;
        /// The library is up with its IP stack: it stays so until the
        /// program ends. (This dswifi cannot be stopped once lwIP has begun:
        /// its wifi_lwip_deinit is a crash, "DSWifi can't be disabled if lwIP
        /// is active" -- seen on a DSi, 2026-11-09.)
        bool wifiUp = false;
        bool iniRead = false;
        bool iniThere = false;
        int failCode = 0;
        char whyText[128] = "";

        struct State
        {
            char host[64];
            int port;
            int sock;
            sockaddr_in server;
            /// What it says carries: the session the relay gave it -- or,
            /// coming in, its nonce.
            std::uint32_t session;
            // Coming in (HlRelay.hpp): the relay knows it only once it has
            // sent back the cookie it was given. `in`: it has (Welcome).
            bool in;
            std::uint8_t entering; ///< 0: not coming in; 1: saying Hello; 2: Enter
            std::uint8_t enterTries;
            std::uint32_t lastEnter;
            std::uint32_t enterSince;
            /// Taking its session up again (Enter with its token): the
            /// session it had, which the Welcome must give back.
            bool resuming;
            std::uint32_t oldSession;
            /// When the relay was last heard (in its session), and when the
            /// Wi-Fi was last looked at, and how many times in a row it was down.
            std::uint32_t lastHeard;
            std::uint32_t lastPing;
            std::uint32_t lastWifiLook;
            std::uint8_t wifiDown;
            /// The Wi-Fi being joined again (rejoin); and since when the relay
            /// has not been reached, for whatever reason (0: it is reached).
            bool rejoining;
            std::uint32_t lostSince;
            /// How long the last Ping took to be answered (blanks), and the
            /// last 32 of them, newest first: a bit for each answered.
            std::uint8_t ping;
            bool pinged;
            std::uint32_t pings;
            std::uint8_t pingCount;
            std::uint8_t cookie[kRelayCookieBytes];
            std::uint8_t token[kRelayTokenBytes];
            /// The relay's version, if it answered that it speaks another; 0: not.
            std::uint8_t relayVersion;
            /// Why the relay let it go (RelayBye; 255: it did not say); 0: it has not.
            std::uint8_t byeWhy;
            Role role;
            std::uint32_t lastPump;
            std::uint32_t lastSent;
            // a host
            RelayOpen open;
            std::uint32_t roomId;
            bool admitting;
            unsigned clientMask;
            std::uint32_t lastOpen;
            // looking
            RelayRoom rooms[kRelayListMost];
            int roomCount;
            bool listed; ///< the relay has answered: roomCount is what there is
            std::uint32_t lastList;
            // a client
            std::uint32_t joinId;
            int slot;
            bool refusedNow;
            std::uint8_t refuseWhy; ///< RelayRefuse
            bool byeNow;
            std::uint32_t lastJoin;
            char name[kNetTextBytes]; ///< who asks to come in, as the host is shown
            // a host: those at the door, and what it answered last (said
            // again if the relay asks again: the answer may have been lost)
            struct Knocker
            {
                std::uint8_t ticket; ///< 0: none
                char name[kNetTextBytes];
            } knocks[kRelayKnocksMost];
            struct Answered
            {
                std::uint8_t ticket;
                bool yes;
            } answered[kRelayKnocksMost];
            int answeredNext;
            // what has come, not yet read
            struct Slot
            {
                std::uint16_t size;
                std::uint8_t from;
                std::uint8_t bytes[kNetCmdBytes];
            } ring[kRingSlots];
            int ringHead, ringTail;
            unsigned ringDropped;
            // what is said aloud, come, not yet read (apart from the game's
            // frames: a voice never takes their room); and whether a host
            // lets them talk
            struct Heard
            {
                std::uint8_t player, number;
                std::uint16_t rate;
                std::uint8_t packet[kVoiceAdpcmBytes];
            } heard[kHeardSlots];
            int heardHead, heardTail;
            bool voice;
            std::uint8_t datagram[kRelayMostBytes + 16];
        };
        // (In a union with nothing to do at start-up: the program's
        // constructors run on a DS too, and a DS has none of this memory.
        // On a DSi it is cleared before main, as all of is.)
        union Holder
        {
            constexpr Holder() {}
            State state;
        };
        Holder holder;
        State &s = holder.state;

        // Playing alone, looking for others. Its Pings are further apart than
        // a match's (nothing hangs on a second here), and so is the silence
        // that says the relay is gone -- well within the time after which
        // the relay forgets it (kRelaySeekGoneMs).
        constexpr std::uint32_t kSeekFrames = kRelaySeekMs * 60 / 1000;
        constexpr std::uint32_t kSeekPingFrames = 2 * 60;
        constexpr std::uint32_t kSeekQuietFrames = 8 * 60;
        /// Asked this many times, its Pings answered but not that: the relay
        /// is an older one, with no search.
        constexpr int kSeekUnanswered = 4;
        char seekName[kNetTextBytes] = "";
        int seekOnline = -1; ///< others there, as the relay last said; -1: it has not
        int seeksAsked = 0;  ///< since it last did
        std::uint32_t lastSeek = 0;
        std::uint32_t stepped = 0; ///< the last step of going online (seekStep's, or its beginning)
        /// What the player is told of them: kept while the console is off
        /// the network, not to be told again.
        constinit SeekNews news;
        /// In play the frame lets the other threads run where it waits for
        /// the screen, and not here: the actors' thinking is one of them.
        bool yields = true;
        void letRun()
        {
            if (yields)
                cothread_yield();
        }

        void fail(int code, const char *text)
        {
            failCode = code;
            std::snprintf(whyText, sizeof(whyText), kText, text);
        }

        void readIni()
        {
            if (iniRead)
                return;
            iniRead = true;
            iniThere = false; // (whatever it said the last time)
            static const char kRead[] = "rb";
            std::FILE *file = std::fopen(global.dataPath(kIniName).c_str(), kRead);
            if (file == nullptr)
                return;
            char text[512];
            const std::size_t size = std::fread(text, 1, sizeof(text), file);
            std::fclose(file);
            iniThere = iniValue(text, size, kIniHost, s.host, sizeof(s.host)) && s.host[0] != 0;
            // (The project's relay moved: a card that still says where it was
            // goes where it is.)
            if (std::strcmp(s.host, kOldHost) == 0)
                std::snprintf(s.host, sizeof(s.host), kText, kNewHost);
            s.port = iniNumber(text, size, kIniPort, kRelayPort, 1, 65535);
        }

        void sendRaw(const std::uint8_t *bytes, int size)
        {
            if (s.sock < 0 || size <= kRelayHeadBytes - 1)
                return;
            // (Not known to the relay yet: it would only let it fall.)
            if (!s.in && bytes[3] != static_cast<std::uint8_t>(RelayKind::Hello) &&
                bytes[3] != static_cast<std::uint8_t>(RelayKind::Enter))
                return;
            sendto(s.sock, bytes, static_cast<std::size_t>(size), 0, reinterpret_cast<const sockaddr *>(&s.server),
                   sizeof(s.server));
            s.lastSent = Global::vblanks();
        }

        void sendSmall(RelayKind kind, int value = -1)
        {
            std::uint8_t bytes[kRelayHeadBytes + 1];
            sendRaw(bytes, relaySmallWrite(bytes, kind, s.session, value));
        }

        void sendAdmit()
        {
            sendSmall(RelayKind::Admit, (s.admitting ? kRelayAdmitIn : 0) | (s.voice ? kRelayAdmitVoice : 0));
        }

        void sendOpen()
        {
            std::uint8_t bytes[kRelayHeadBytes + kRelayOpenBytes];
            sendRaw(bytes, relayOpenWrite(bytes, s.session, s.open));
            sendAdmit();
            s.lastOpen = Global::vblanks();
        }

        void sendJoin()
        {
            std::uint8_t bytes[kRelayHeadBytes + 4 + kNetTextBytes + 1];
            sendRaw(bytes, relayJoinWrite(bytes, s.session, s.joinId, s.name, hldata::activeGame));
            s.lastJoin = Global::vblanks();
        }

        void sendSeek()
        {
            std::uint8_t bytes[kRelaySeekBytes];
            sendRaw(bytes, relaySeekWrite(bytes, s.session, hldata::activeGame, seekName));
            lastSeek = Global::vblanks();
            if (seeksAsked < kSeekUnanswered)
                ++seeksAsked;
        }

        /// Hello, or Enter with the cookie: whichever it is at.
        void sendEntering()
        {
            std::uint8_t bytes[kRelayEnterBytes > kRelayHelloBytes ? kRelayEnterBytes : kRelayHelloBytes];
            if (s.entering == 1)
                sendRaw(bytes, relayHelloWrite(bytes, s.session));
            else
                sendRaw(bytes, relayEnterWrite(bytes, s.session, s.cookie, s.resuming ? s.token : nullptr));
            s.lastEnter = Global::vblanks();
        }

        std::uint32_t stampNow();

        /// Coming in afresh, with a new nonce: the relay knows nothing of
        /// this console until it is answered.
        void beginEnter()
        {
            s.session = (s.session * 1664525u + 1013904223u) ^ Global::vblanks();
            if (s.session == 0)
                s.session = 1;
            s.in = false;
            s.entering = 1;
            s.enterTries = 0;
            s.enterSince = Global::vblanks();
            sendEntering();
        }

        /// No longer known to the relay, or no longer reaching it: `why`
        /// kept for the menu (letGo).
        void sayGoodbye()
        {
            // Said whether or not it is heard (twice, as a Bye always is):
            // the relay lets the console and its room go now, not after its
            // 3.5 minutes -- a room left behind was still listed beside the
            // host's next one. With the session the relay knows: the one
            // before, while taking it up again.
            if (s.sock < 0 || (!s.in && !s.resuming))
                return;
            std::uint8_t bytes[kRelayHeadBytes + 1];
            const int size = relaySmallWrite(bytes, RelayKind::Bye, s.resuming ? s.oldSession : s.session, -1);
            for (int i = 0; i < 2; ++i)
                sendto(s.sock, bytes, static_cast<std::size_t>(size), 0, reinterpret_cast<const sockaddr *>(&s.server),
                       sizeof(s.server));
        }

        void letGoNow(std::uint8_t why)
        {
            sayGoodbye();
            s.byeWhy = why;
            s.in = false;
            s.entering = 0;
            s.resuming = false;
            s.lostSince = 0;
            if (s.role == Role::Client)
                s.byeNow = true;
        }

        /// Its session taken up again, its role and place kept: the relay
        /// gave it a token for this. (Until answered, nothing else is sent.)
        void resume()
        {
            if (s.resuming)
                return;
            s.resuming = true;
            s.oldSession = s.session;
            if (s.lostSince == 0)
                s.lostSince = stampNow();
            beginEnter();
        }

        /// Now, as a time that is never 0.
        std::uint32_t stampNow()
        {
            const std::uint32_t now = Global::vblanks();
            return now != 0 ? now : 1;
        }

        /// Coming in: said again until answered (each half a second). An Enter
        /// not answered a few times (its cookie gone stale, or lost): Hello
        /// again.
        /// How long since `at`, at `now` (vblanks); 0 if `at` is later. The
        /// stamps are taken as things happen -- a datagram heard while drain()
        /// lets the IP stack run, after the frame's `now` was read -- and one
        /// a vblank after `now` was, unsigned, four billion vblanks ago: "the
        /// relay silent", a resume begun, and it given up at once ("The relay
        /// stopped answering", seconds after joining: a burst of datagrams
        /// makes a drain long).
        std::uint32_t since(std::uint32_t now, std::uint32_t at)
        {
            return static_cast<std::int32_t>(now - at) > 0 ? now - at : 0;
        }

        void stepEnter(std::uint32_t now)
        {
            if (s.in || s.entering == 0 || since(now, s.lastEnter) < 30)
                return;
            if (s.entering == 2 && ++s.enterTries >= 4)
            {
                s.entering = 1;
                s.enterTries = 0;
            }
            sendEntering();
        }

        /// Come in: what the role it has says first, said now.
        void sayRole()
        {
            switch (s.role)
            {
            case Role::Host:
                sendOpen();
                break;
            case Role::Scan:
                sendSmall(RelayKind::List, hldata::activeGame);
                s.lastList = Global::vblanks();
                break;
            case Role::Client:
                if (s.slot < 0 && !s.refusedNow)
                    sendJoin();
                break;
            case Role::Seek:
                seeksAsked = 0;
                sendSeek();
                break;
            default:
                break;
            }
        }

        void keep(int from, const std::uint8_t *frame, int size)
        {
            const int next = (s.ringTail + 1) % kRingSlots;
            if (size <= 0 || size > kNetCmdBytes || next == s.ringHead)
            {
                if (next == s.ringHead)
                    ++s.ringDropped;
                return;
            }
            State::Slot &slot = s.ring[s.ringTail];
            std::memcpy(slot.bytes, frame, static_cast<std::size_t>(size));
            slot.size = static_cast<std::uint16_t>(size);
            slot.from = static_cast<std::uint8_t>(from);
            s.ringTail = next;
        }

        /// One datagram of the relay's. True if it was its answer to Ping.
        bool heard(const std::uint8_t *bytes, int size)
        {
            // (The relay speaks another version: kept, for the menu to say.)
            int version = 0;
            std::uint32_t echoed = 0;
            if (relayVersionRead(bytes, size, version, echoed))
            {
                if (echoed == s.session && version != kRelayVersion)
                    s.relayVersion = static_cast<std::uint8_t>(version);
                return false;
            }
            RelayHead head;
            if (!relayHeadRead(bytes, size, head) || head.session != s.session)
                return false;
            if (!s.in && head.kind != RelayKind::Challenge && head.kind != RelayKind::Welcome)
                return false;
            s.lastHeard = Global::vblanks();
            switch (head.kind)
            {
            case RelayKind::Challenge:
                if (s.entering == 1 && relayChallengeRead(bytes, size, s.cookie))
                {
                    s.entering = 2;
                    s.enterTries = 0;
                    sendEntering();
                }
                break;
            case RelayKind::Welcome:
            {
                std::uint32_t session = 0;
                if (s.entering == 2 && relayWelcomeRead(bytes, size, session, s.token))
                {
                    const bool resumed = s.resuming;
                    s.resuming = false;
                    s.session = session;
                    s.entering = 0;
                    s.in = true;
                    s.wifiDown = 0;
                    s.lostSince = 0;
                    s.pinged = false;
                    s.pings = 0;
                    s.pingCount = 0;
                    if (!resumed)
                        sayRole();
                    else if (session != s.oldSession)
                    {
                        // (Another session: the relay did not know its token
                        // -- started again since. What it was is gone.)
                        sendSmall(RelayKind::Bye);
                        letGoNow(kByeForgotten);
                    }
                }
                break;
            }
            case RelayKind::Pong:
                if (s.pinged)
                {
                    const std::uint32_t took = since(Global::vblanks(), s.lastPing);
                    s.ping = static_cast<std::uint8_t>(took < 255 ? took : 255);
                    s.pings |= 1;
                    s.pinged = false;
                }
                return true;
            case RelayKind::Opened:
                if (s.role == Role::Host)
                    relayRoomIdRead(bytes, size, s.roomId);
                break;
            case RelayKind::Rooms:
                if (s.role == Role::Scan)
                {
                    const int count = relayRoomsRead(bytes, size, s.rooms, kRelayListMost);
                    if (count >= 0)
                    {
                        s.roomCount = count;
                        s.listed = true;
                    }
                }
                break;
            case RelayKind::Around:
                if (s.role == Role::Seek)
                {
                    int online = 0;
                    RelayPerson people[kRelayAroundMost];
                    const int count = relayAroundRead(bytes, size, online, people);
                    if (count < 0)
                        break;
                    seekOnline = online;
                    seeksAsked = 0;
                    news.heard(people, count, seekName, Global::vblanks());
                }
                break;
            case RelayKind::Joined:
                if (s.role == Role::Client && s.slot < 0)
                {
                    const int slot = relaySmallRead(bytes, size);
                    if (slot >= 1 && slot < kNetPlayers)
                        s.slot = slot;
                }
                break;
            case RelayKind::Refused:
                if (s.role == Role::Client && s.slot < 0)
                {
                    s.refusedNow = true;
                    s.refuseWhy = static_cast<std::uint8_t>(relaySmallRead(bytes, size));
                }
                break;
            case RelayKind::Knock:
            {
                int ticket = 0;
                char name[kNetTextBytes];
                if (s.role != Role::Host || !relayKnockRead(bytes, size, ticket, name) || ticket == 0)
                    break;
                // (Answered already: the answer again.)
                for (const State::Answered &done : s.answered)
                {
                    if (done.ticket == ticket)
                    {
                        std::uint8_t again[kRelayHeadBytes + 2];
                        sendRaw(again, relayAnswerWrite(again, s.session, ticket, done.yes));
                        return false;
                    }
                }
                State::Knocker *free = nullptr;
                for (State::Knocker &k : s.knocks)
                {
                    if (k.ticket == ticket)
                        return false; // (asked already: waiting for the host)
                    if (k.ticket == 0 && free == nullptr)
                        free = &k;
                }
                if (free != nullptr)
                {
                    free->ticket = static_cast<std::uint8_t>(ticket);
                    std::memcpy(free->name, name, kNetTextBytes);
                }
                break;
            }
            case RelayKind::Status:
                if (s.role == Role::Host)
                {
                    const int mask = relaySmallRead(bytes, size);
                    if (mask >= 0)
                        s.clientMask = static_cast<unsigned>(mask) & (((1u << kNetPlayers) - 1) & ~1u);
                }
                break;
            case RelayKind::Data:
            {
                int who = 0;
                const std::uint8_t *frame = nullptr;
                const int length = relayDataRead(bytes, size, who, frame);
                if (s.role == Role::Host && who >= 1 && who < kNetPlayers)
                    keep(who, frame, length);
                else if (s.role == Role::Client && s.slot > 0 && who == 0)
                    keep(0, frame, length);
                break;
            }
            case RelayKind::Voice:
            {
                RelayVoice voice;
                const int next = (s.heardTail + 1) % kHeardSlots;
                if ((s.role != Role::Host && !(s.role == Role::Client && s.slot > 0)) ||
                    !relayVoiceRead(bytes, size, voice) || next == s.heardHead)
                    break;
                State::Heard &h = s.heard[s.heardTail];
                h.player = voice.player;
                h.number = voice.number;
                h.rate = voice.rate;
                std::memcpy(h.packet, voice.packet, kVoiceAdpcmBytes);
                s.heardTail = next;
                break;
            }
            case RelayKind::Unknown:
                // The relay does not know it here: from another address (its
                // router gave it another port), or the relay was started
                // again, or let it go without its hearing. Its session is
                // taken up again if it can be (the Welcome says).
                resume();
                break;
            case RelayKind::Bye:
            {
                // Let go: no longer known to the relay (whatever it does
                // next, it comes in again), and why kept for the menu (letGo).
                const int why = relaySmallRead(bytes, size);
                s.byeWhy = static_cast<std::uint8_t>(why > 0 && why < 255 ? why : 255);
                s.in = false;
                s.entering = 0;
                if (s.role == Role::Client)
                    s.byeNow = true;
                break;
            }
            default:
                break;
            }
            return false;
        }

        /// What has come, read; the IP stack let run; and what is said again
        /// until it is answered, said. True if the relay answered a Ping.
        bool drain()
        {
            // (Twice: once for what has come in, once for what was sent.)
            letRun();
            letRun();
            bool pong = false;
            for (;;)
            {
                sockaddr_in from = {};
                socklen_t fromSize = sizeof(from);
                const int size = recvfrom(s.sock, s.datagram, sizeof(s.datagram), MSG_DONTWAIT,
                                          reinterpret_cast<sockaddr *>(&from), &fromSize);
                if (size <= 0)
                    break;
                if (from.sin_addr.s_addr != s.server.sin_addr.s_addr || from.sin_port != s.server.sin_port)
                    continue;
                pong = heard(s.datagram, size) || pong;
            }
            return pong;
        }

        void rejoin(std::uint32_t now);
        void stepRejoin(std::uint32_t now);

        void pump()
        {
            if (!started)
                return;
            std::uint32_t now = Global::vblanks();
            if (now == s.lastPump)
                return;
            // (Not listening for a while -- a map loading, nothing asked of
            // the relay: the relay's silence meanwhile is not counted; nor
            // the time a coming in or a taking up again has had to be
            // answered, which ended at once after a long load.)
            if (since(now, s.lastPump) > 60)
            {
                s.lastHeard = now;
                s.enterSince = now;
                s.lastEnter = now - 30;
                s.lastWifiLook = now;
                if (s.lostSince != 0)
                    s.lostSince = stampNow();
            }
            s.lastPump = now;
            if (s.rejoining)
            {
                stepRejoin(now);
                return;
            }
            drain();
            // (What drain() heard was stamped as it came: the time read again.)
            now = Global::vblanks();
            if (s.in)
            {
                // The relay answers a Ping each second: nothing for long
                // while listening, it is gone.
                if (since(now, s.lastHeard) >= (s.role == Role::Seek ? kSeekQuietFrames : kRelayQuietFrames))
                    resume();
            }
            // And the console's own Wi-Fi -- most of all while the relay is
            // silent: that is what a lost network looks like from here.
            if (since(now, s.lastWifiLook) >= 60 && (s.in || s.role != Role::Seek))
            {
                s.lastWifiLook = now;
                s.wifiDown = Wifi_AssocStatus() == ASSOCSTATUS_ASSOCIATED ? 0 : s.wifiDown + 1;
                if (s.role == Role::Seek && s.wifiDown >= kSeekDownLooks)
                    letGoNow(kByeWifi);
                else if (s.role != Role::Seek && s.wifiDown >= kWifiDownLooks)
                {
                    rejoin(now);
                    return;
                }
            }
            // (Looking for games: let go, it looks again -- a relay started
            // again is back in the list once it is there.)
            if (!s.in && s.role == Role::Scan && s.byeWhy != 0)
            {
                s.byeWhy = 0;
                s.roomCount = 0;
                s.listed = false;
                beginEnter();
            }
            // (... and for players, the same: but with the network gone, or
            // the relay silent for long, seekStep says so, and it is left at
            // that.)
            if (!s.in && s.role == Role::Seek && s.byeWhy != 0 && s.byeWhy != kByeWifi && s.byeWhy != kByeNoAnswer)
            {
                s.byeWhy = 0;
                beginEnter();
            }
            if (!s.in)
            {
                // Coming in not answered for long: given up (a host, a client;
                // anyone taking its session up again).
                // (Since it was lost: the network joined again meanwhile, it
                // begins to come in once more.)
                if (s.entering != 0 && (s.role != Role::Scan || s.resuming) &&
                    (s.lostSince != 0 ? since(now, s.lostSince) >= kResumeFrames : since(now, s.enterSince) >= kEnterFrames))
                    letGoNow(kByeNoAnswer);
                else if (s.entering != 0 && s.role != Role::Seek && (s.resuming || s.role == Role::Scan) &&
                         since(now, s.enterSince) >= kUnansweredFrames)
                {
                    rejoin(now);
                    return;
                }
                stepEnter(now);
                return;
            }
            switch (s.role)
            {
            case Role::Host:
                // (Its room, said again now and then: to be sure the relay
                // has it, and that it is still there.)
                if (since(now, s.lastOpen) >= (s.roomId == 0 ? 30u : 60u))
                    sendOpen();
                break;
            case Role::Scan:
                if (since(now, s.lastList) >= 60)
                {
                    sendSmall(RelayKind::List, hldata::activeGame);
                    s.lastList = now;
                }
                break;
            case Role::Client:
                if (s.slot < 0 && !s.refusedNow && since(now, s.lastJoin) >= 30)
                    sendJoin();
                break;
            case Role::Seek:
                if (since(now, lastSeek) >= kSeekFrames)
                    sendSeek();
                break;
            default:
                break;
            }
            // (A Ping each second, whatever else is sent: the relay lets go
            // of a console it does not hear, and its Pong is what says the
            // relay is there -- a client hears nothing else while its host
            // loads a map.)
            if (since(now, s.lastPing) >= (s.role == Role::Seek ? kSeekPingFrames : 60))
            {
                sendSmall(RelayKind::Ping);
                s.lastPing = now;
                s.pinged = true;
                s.pings <<= 1;
                if (s.pingCount < 32)
                    ++s.pingCount;
            }
        }

        void closeSocket()
        {
            if (s.sock >= 0)
            {
                closesocket(s.sock);
                s.sock = -1;
            }
        }

        /// Off the network; the library itself stays (wifiUp).
        void wifiOff()
        {
            Wifi_DisconnectAP();
        }

        // Going online, a step a frame (connectStep): the menu shows how far
        // it has got, and can be left, instead of a frozen screen for as long
        // as a network takes to join and the relay to answer.
        Connect phase = Connect::Off;
        std::uint32_t phaseAt = 0;
        /// Finding: the relay's name asked of the network's DNS.
        bool asked = false;

        // ONLINE SETTINGS' own connections (shared/HlWifiSlots.hpp, the
        // card's wifi.ini): looked for first, a scan's worth, and the first
        // in range joined; else the console's own saved ones.
        constexpr std::uint32_t kScanFrames = 2 * 60;
        WifiSlot slots[kWifiSlots];
        enum class Look : std::uint8_t
        {
            None,     ///< the console's own (Wifi_AutoConnect)
            Mode,     ///< the library asked into its Internet mode, to scan
            Scanning, ///< the networks in range being heard
            Key,      ///< one is there: its key being worked out (wpaKey)
        };
        Look look = Look::None;
        std::uint32_t lookAt = 0;
        int slotTried = -1;   ///< the slot joined, -1: the console's own
        int wpaSkipped = -1;  ///< a WPA slot in range a DS could not join
        int badKey = -1;      ///< a slot in range whose key is not its kind's
        /// Going online again in play (connectAgain): the card is not read,
        /// what it said the last time holds.
        bool again = false;

        bool anySlot()
        {
            for (const WifiSlot &slot : slots)
            {
                if (slot.used())
                    return true;
            }
            return false;
        }

        bool readSlots()
        {
            for (WifiSlot &slot : slots)
                slot = WifiSlot{};
            static const char kRead[] = "rb";
            std::FILE *file = std::fopen(global.dataPath(kWifiFile).c_str(), kRead);
            if (file == nullptr)
                return false;
            char text[2048];
            const std::size_t size = std::fread(text, 1, sizeof(text), file);
            std::fclose(file);
            wifiSlotsRead(text, size, slots);
            return anySlot();
        }

        // A WPA slot's key, a few rounds a step (HlWpaKey.hpp), and kept for
        // the next join, with the slot it is for. (Left to the library, the
        // ARM7 works it out at each join: the sound stuck for seconds.)
        constexpr int kKeyRounds = 128;
        WpaKey wpaKey;
        char keySsid[sizeof(WifiSlot::ssid)] = {}, keyPass[sizeof(WifiSlot::key)] = {};

        /// The slot's password in `key` made the network's key; false while
        /// it is being worked out.
        bool keyReady(const WifiSlot &slot, std::uint8_t *key, int &keyBytes)
        {
            if (slot.security != WifiSecurity::Wpa || keyBytes >= 64)
                return true;
            if (std::strcmp(keySsid, slot.ssid) != 0 || std::strcmp(keyPass, slot.key) != 0)
            {
                std::memcpy(keySsid, slot.ssid, sizeof(keySsid));
                std::memcpy(keyPass, slot.key, sizeof(keyPass));
                wpaKey.begin(slot.ssid, std::strlen(slot.ssid), slot.key, static_cast<std::size_t>(keyBytes));
            }
            if (!wpaKey.ready())
                return false;
            wpaKey.hex(reinterpret_cast<char *>(key));
            keyBytes = 64;
            return true;
        }

        /// The first of the slots heard in the scan joined (or its key begun:
        /// Look::Key, then asked again): false if none.
        bool joinSlot()
        {
            const int count = Wifi_GetNumAP();
            for (int n = 0; n < kWifiSlots; ++n)
            {
                const WifiSlot &slot = slots[n];
                if (!slot.used())
                    continue;
                const std::size_t length = std::strlen(slot.ssid);
                for (int i = 0; i < count; ++i)
                {
                    Wifi_AccessPoint ap;
                    Wifi_GetAPData(i, &ap);
                    if (ap.ssid_len != length || std::memcmp(ap.ssid, slot.ssid, length) != 0)
                        continue;
                    if (slot.security == WifiSecurity::Wpa && !isDSiMode())
                    {
                        wpaSkipped = n;
                        break;
                    }
                    std::uint8_t key[64];
                    int keyBytes = wifiKeyBytes(slot, key);
                    if (keyBytes < 0)
                    {
                        badKey = n;
                        break;
                    }
                    if (!keyReady(slot, key, keyBytes))
                    {
                        look = Look::Key;
                        return true;
                    }
                    if (slot.manualIp)
                        Wifi_SetIP(slot.ip, slot.gateway, slot.mask, slot.dns1, slot.dns2);
                    else
                        Wifi_SetIP(0, 0, 0, 0, 0);
                    if (Wifi_ConnectSecureAP(&ap, keyBytes > 0 ? key : nullptr, static_cast<std::size_t>(keyBytes)) != 0)
                        break;
                    slotTried = n;
                    return true;
                }
            }
            return false;
        }


        void failConnect(int code, const char *text)
        {
            Wifi_LwipResolveCancel();
            fail(code, text);
            closeSocket();
            wifiOff();
            phase = Connect::Failed;
        }

        void failJoining()
        {
            char text[96];
            if (slotTried >= 0)
                std::snprintf(text, sizeof(text), kSlotNoConnect, slotTried + 1, slots[slotTried].ssid);
            else if (badKey >= 0)
                std::snprintf(text, sizeof(text), kSlotBadKey, badKey + 1,
                              slots[badKey].security == WifiSecurity::Wep ? "WEP" : "WPA");
            else if (wpaSkipped >= 0)
                std::snprintf(text, sizeof(text), kNeedsDsi, slots[wpaSkipped].ssid);
            else
                std::snprintf(text, sizeof(text), kText, kNoNetwork);
            failConnect(3, text);
        }

        /// A network joined: the game's own connections (`own`: there are
        /// some) looked for first, in the library's Internet mode, where it
        /// scans for networks; with none, the console's own saved ones.
        void beginJoining(std::uint32_t now, bool own)
        {
            slotTried = wpaSkipped = badKey = -1;
            if (own)
            {
                Wifi_InternetMode();
                look = Look::Mode;
            }
            else
            {
                look = Look::None;
                Wifi_AutoConnect();
            }
            lookAt = phaseAt = now;
        }

        /// A step of it a frame. Above 0: joined, with an address; below: not
        /// to be joined.
        int stepJoining(std::uint32_t now)
        {
            // (The IP stack's thread gets its address meanwhile.)
            letRun();
            if (look == Look::Mode)
            {
                if (Wifi_LibraryModeReady())
                {
                    Wifi_ScanMode();
                    look = Look::Scanning;
                    lookAt = now;
                }
                return since(now, lookAt) >= kAnswerFrames ? -1 : 0;
            }
            if (look == Look::Scanning || look == Look::Key)
            {
                if (look == Look::Key ? !wpaKey.step(kKeyRounds) : since(now, lookAt) < kScanFrames)
                    return 0;
                look = Look::None;
                phaseAt = now;
                if (!joinSlot())
                    Wifi_AutoConnect();
                return 0;
            }
            if (s.rejoining && slotTried < 0 && since(now, phaseAt) < kStaleFrames)
                return 0;
            const int status = Wifi_AssocStatus();
            if (status == ASSOCSTATUS_ASSOCIATED)
                return 1;
            return status == ASSOCSTATUS_CANNOTCONNECT || since(now, phaseAt) >= kConnectFrames ? -1 : 0;
        }

        bool openSocket()
        {
            // (Never waited on: every read is MSG_DONTWAIT, and a datagram is
            // sent at once.)
            s.sock = socket(AF_INET, SOCK_DGRAM, 0);
            return s.sock >= 0;
        }

        /// The network lost, or the relay silent for long: joined again from
        /// the start, whatever this console was at -- the relay keeps its
        /// session, and with it its room or its place, for 3.5 minutes. The
        /// card is not read, and a password's key is not worked out again.
        void rejoin(std::uint32_t now)
        {
            if (s.lostSince == 0)
                s.lostSince = stampNow();
            if (s.in && !s.resuming)
            {
                s.resuming = true;
                s.oldSession = s.session;
            }
            s.in = false;
            s.entering = 0;
            s.wifiDown = 0;
            s.rejoining = true;
            Wifi_DisconnectAP();
            beginJoining(now, anySlot());
        }

        void stepRejoin(std::uint32_t now)
        {
            const int joined = stepJoining(now);
            if (joined > 0)
            {
                // (Its address may be another: a socket of its own.)
                closeSocket();
                if (openSocket())
                {
                    s.rejoining = false;
                    s.lastHeard = s.lastWifiLook = now;
                    if (s.resuming || s.role != Role::None)
                        beginEnter();
                    return;
                }
            }
            if (since(now, s.lostSince) >= kResumeFrames)
            {
                // (Looking for games, it goes on: pump comes in afresh, and
                // joins again if that is not answered.)
                s.rejoining = false;
                letGoNow(kByeWifi);
            }
            else if (joined != 0)
                beginJoining(now, anySlot());
        }

        void stepConnect()
        {
            const std::uint32_t now = Global::vblanks();
            switch (phase)
            {
            case Connect::Starting:
                std::memset(s.ring, 0, sizeof(s.ring));
                s.ringHead = s.ringTail = 0;
                s.sock = -1;
                s.role = Role::None;
                s.in = false;
                s.entering = 0;
                s.relayVersion = 0;
                s.byeWhy = 0;
                s.resuming = s.rejoining = false;
                s.lostSince = 0;
                // (The IP stack, which is this library's, handed to the
                // wireless library first: it starts it with the radio.)
                if (!wifiUp)
                    Wifi_LwipInstall();
                if (!wifiUp && !Wifi_InitDefault(INIT_ONLY | WIFI_ATTEMPT_DSI_MODE))
                {
                    char text[48];
                    std::snprintf(text, sizeof(text), kNoStart, Wifi_GetInitFailStage());
                    fail(2, text);
                    phase = Connect::Failed;
                    return;
                }
                wifiUp = true;
                beginJoining(now, again ? anySlot() : readSlots());
                phase = Connect::Joining;
                return;
            case Connect::Joining:
            {
                const int joined = stepJoining(now);
                if (joined > 0)
                {
                    phase = Connect::Finding;
                    phaseAt = now;
                    asked = false;
                }
                else if (joined < 0)
                    failJoining();
                return;
            }
            case Connect::Finding:
            {
                // Where the relay is: asked of the network's DNS, and its
                // answer looked at once a frame. (Waited for, a name no
                // server knows held the screen and Cancel some seconds a
                // server: that long before lwIP gives up on it.)
                if (!asked)
                {
                    asked = true;
                    Wifi_LwipResolveBegin(s.host);
                }
                std::uint32_t address = 0;
                const int found = Wifi_LwipResolvePoll(&address);
                if (found < 0 || (found == 0 && now - phaseAt >= kFindFrames))
                {
                    failConnect(4, kNoName);
                    return;
                }
                if (found == 0)
                    return;
                s.server = {};
                s.server.sin_len = sizeof(s.server);
                s.server.sin_family = AF_INET;
                s.server.sin_addr.s_addr = address;
                s.server.sin_port = htons(static_cast<std::uint16_t>(s.port));
                if (!openSocket())
                {
                    failConnect(5, kNoSocket);
                    return;
                }
                // (The first nonce's seed: a console started again is
                // another one.)
                std::uint8_t mac[6] = {};
                Wifi_GetData(WIFIGETDATA_MACADDRESS, 6, mac);
                s.session = (now * 2654435761u) ^
                            (static_cast<std::uint32_t>(mac[2]) << 24 | mac[3] << 16 | mac[4] << 8 | mac[5]) ^
                            Wifi_GetIP();
                if (s.session == 0)
                    s.session = 1;
                phase = Connect::Waiting;
                phaseAt = now;
                beginEnter();
                return;
            }
            case Connect::Waiting:
                // ... and the relay is there, and lets it in.
                drain();
                stepEnter(now);
                if (s.relayVersion != 0)
                {
                    char text[64];
                    std::snprintf(text, sizeof(text), s.relayVersion > kRelayVersion ? kGameOlder : kRelayOlder,
                                  s.relayVersion, kRelayVersion);
                    failConnect(7, text);
                }
                else if (s.in)
                {
                    started = true;
                    s.lastPump = s.lastSent = s.lastHeard = s.lastPing = s.lastWifiLook = now;
                    failCode = 0;
                    whyText[0] = 0;
                    phase = Connect::Ready;
                }
                else if (now - phaseAt >= kAnswerFrames)
                {
                    char text[64];
                    std::snprintf(text, sizeof(text), kNoAnswer, s.host, s.port);
                    failConnect(6, text);
                }
                return;
            default:
                return;
            }
        }
    } // namespace

    void connectBegin()
    {
        if (started)
        {
            phase = Connect::Ready;
            return;
        }
        // (On its way already -- the search for players was going online: it
        // goes on.)
        if (phase == Connect::Starting || phase == Connect::Joining || phase == Connect::Finding ||
            phase == Connect::Waiting)
            return;
        again = false;
        // (server.ini read again at each going online: SERVER SETTINGS may
        // have changed it since.)
        iniRead = false;
        if (const char *no = unavailable())
        {
            fail(1, no);
            phase = Connect::Failed;
            return;
        }
        phase = Connect::Starting;
        phaseAt = stepped = Global::vblanks();
    }

    void connectAgain()
    {
        if (started || !wifiUp || !iniThere)
        {
            phase = started ? Connect::Ready : Connect::Failed;
            return;
        }
        again = true;
        phase = Connect::Starting;
        phaseAt = stepped = Global::vblanks();
    }

    Connect connectStep()
    {
        stepConnect();
        return phase;
    }

    const char *connectText()
    {
        static const char kStarting[] = "Starting the wireless...";
        static const char kLooking[] = "Looking for your networks...";
        static const char kJoining[] = "Joining a saved network...";
        static const char kFinding[] = "Finding the relay...";
        static const char kWaiting[] = "Waiting for the relay...";
        return phase == Connect::Starting  ? kStarting
               : phase == Connect::Joining ? (look != Look::None ? kLooking : kJoining)
               : phase == Connect::Finding ? kFinding
                                           : kWaiting;
    }

    void connectCancel()
    {
        if (started || phase == Connect::Off)
            return;
        Wifi_LwipResolveCancel();
        closeSocket();
        if (wifiUp)
            wifiOff();
        phase = Connect::Off;
    }

    bool ready()
    {
        return started;
    }

    void keepAlive()
    {
        if (started)
            pump();
    }

    const char *unavailable()
    {
        readIni();
        return iniThere ? nullptr : kNoIni;
    }

    bool holdsWifi()
    {
        return wifiUp;
    }

    const char *why()
    {
        return whyText;
    }

    int failStage()
    {
        return failCode;
    }

    void shutdown()
    {
        if (!started)
            return;
        // (Said twice: there is no waiting to hear it arrived.)
        if (s.in)
        {
            sendSmall(RelayKind::Bye);
            sendSmall(RelayKind::Bye);
            drain();
        }
        // (What the relay knew of it is gone with it: whatever it does next,
        // it comes in again first.)
        s.in = false;
        s.entering = 0;
        s.byeWhy = 0;
        s.resuming = false;
        // (The network still being joined again goes on.)
        s.lostSince = s.rejoining ? stampNow() : 0;
        s.role = Role::None;
        s.roomId = 0;
        s.clientMask = 0;
        s.slot = -1;
        s.ringHead = s.ringTail = 0;
        s.heardHead = s.heardTail = 0;
        s.voice = false;
    }

    void powerDown()
    {
        if (!started)
            return;
        shutdown();
        s.rejoining = false;
        closeSocket();
        wifiOff();
        started = false;
        phase = Connect::Off;
    }

    bool host(const char *name, int most)
    {
        // (Online first: connectBegin, connectStep.)
        if (!started)
            return false;
        if (s.role == Role::Host)
        {
            admit(true);
            return true;
        }
        shutdown();
        s.role = Role::Host;
        s.open = RelayOpen();
        std::snprintf(s.open.name, sizeof(s.open.name), "%s", name);
        s.open.most = static_cast<std::uint8_t>(most < 2 ? 2 : (most > kNetPlayers ? kNetPlayers : most));
        s.roomId = 0;
        s.clientMask = 0;
        s.admitting = true;
        std::memset(s.knocks, 0, sizeof(s.knocks));
        std::memset(s.answered, 0, sizeof(s.answered));
        s.answeredNext = 0;
        s.lastOpen = Global::vblanks();
        beginEnter(); // (its room said once it is in: sayRole)
        return true;
    }

    unsigned clients()
    {
        pump();
        return started && s.role == Role::Host ? s.clientMask : 0;
    }

    void hostRoom(const std::uint8_t *bytes, int size)
    {
        if (!started || s.role != Role::Host)
            return;
        std::memset(s.open.room, 0, sizeof(s.open.room));
        std::memcpy(s.open.room, bytes, static_cast<std::size_t>(size < kNetRoomBytes ? size : kNetRoomBytes));
        sendOpen();
    }

    bool hostRoomAt(int index, std::uint8_t *bytes, int &size, int &rssi)
    {
        size = 0;
        rssi = 0;
        if (!started || s.role != Role::Scan || index < 0 || index >= s.roomCount)
            return false;
        std::memcpy(bytes, s.rooms[index].room, kNetRoomBytes);
        size = kNetRoomBytes;
        rssi = 255; // (four bars: there is no signal to speak of)
        return true;
    }

    int strength()
    {
        return joined() ? 255 : 0;
    }

    void admit(bool allow)
    {
        if (!started || s.role != Role::Host)
            return;
        s.admitting = allow;
        sendAdmit();
    }

    void allowVoice(bool allow)
    {
        if (!started || s.role != Role::Host || s.voice == allow)
            return;
        s.voice = allow;
        sendAdmit();
    }

    void sendVoice(int player, int number, int rate, const std::uint8_t *packet)
    {
        if (!started || !((s.role == Role::Host && s.roomId != 0) || (s.role == Role::Client && s.slot > 0 && !s.byeNow)))
            return;
        std::uint8_t datagram[kRelayVoiceBytes];
        sendRaw(datagram, relayVoiceWrite(datagram, s.session, player, number, rate, packet));
    }

    bool takeVoice(int &player, int &number, int &rate, std::uint8_t *packet)
    {
        pump();
        if (!started || s.heardHead == s.heardTail)
            return false;
        const State::Heard &h = s.heard[s.heardHead];
        player = h.player;
        number = h.number;
        rate = h.rate;
        std::memcpy(packet, h.packet, kVoiceAdpcmBytes);
        s.heardHead = (s.heardHead + 1) % kHeardSlots;
        return true;
    }

    void kick(int c)
    {
        if (started && s.role == Role::Host && c >= 1 && c < kNetPlayers)
            sendSmall(RelayKind::Kick, c);
    }

    bool scan()
    {
        if (!started)
            return false;
        shutdown();
        s.role = Role::Scan;
        s.roomCount = 0;
        s.listed = false;
        s.lastList = Global::vblanks();
        beginEnter(); // (the list asked once it is in: sayRole)
        return true;
    }

    bool seek(const char *name)
    {
        if (!started)
            return false;
        if (s.role == Role::Seek)
            return true;
        // (Just come in, and nothing asked of the relay yet: it is known
        // there already.)
        const bool fresh = s.in && s.role == Role::None;
        if (!fresh)
            shutdown();
        s.role = Role::Seek;
        s.byeWhy = 0;
        std::snprintf(seekName, sizeof(seekName), kText, name);
        seekOnline = -1;
        seeksAsked = 0;
        if (fresh)
            sayRole();
        else
            beginEnter();
        return true;
    }

    std::uint8_t seekStep(int &online)
    {
        using netrelay::Seek;
        online = -1;
        if (!started)
        {
            // (Going online: a step of it. A map loaded since the last one is
            // no time the network or the relay had to answer in.)
            const std::uint32_t now = Global::vblanks(), gap = since(now, stepped);
            if (gap > 60)
            {
                phaseAt += gap;
                lookAt += gap;
            }
            stepped = now;
            yields = false;
            stepConnect();
            yields = true;
            return static_cast<std::uint8_t>(phase == Connect::Failed || phase == Connect::Off ? Seek::Lost : Seek::Coming);
        }
        if (s.role != Role::Seek)
            return static_cast<std::uint8_t>(Seek::Coming);
        yields = false;
        pump();
        yields = true;
        if (!s.in && (s.byeWhy == kByeWifi || s.byeWhy == kByeNoAnswer))
            return static_cast<std::uint8_t>(Seek::Lost);
        if (seekOnline < 0 && seeksAsked >= kSeekUnanswered)
            return static_cast<std::uint8_t>(Seek::NoSearch);
        online = seekOnline;
        return static_cast<std::uint8_t>(seekOnline < 0 ? Seek::Coming : Seek::On);
    }

    bool seekNews(char *name, bool &match)
    {
        return news.take(Global::vblanks(), name, match);
    }

    int found()
    {
        pump();
        return started && s.role == Role::Scan ? s.roomCount : 0;
    }

    bool hostAt(int index, char *name, int room, int *players, int *most)
    {
        if (!started || s.role != Role::Scan || index < 0 || index >= s.roomCount || !s.rooms[index].open)
            return false;
        if (name != nullptr && room > 0)
            std::snprintf(name, static_cast<std::size_t>(room), "%s", s.rooms[index].name);
        if (players != nullptr)
            *players = s.rooms[index].players;
        if (most != nullptr)
            *most = s.rooms[index].most;
        return true;
    }

    bool join(int index)
    {
        if (!started || s.role != Role::Scan || index < 0 || index >= s.roomCount)
            return false;
        s.joinId = s.rooms[index].id;
        s.role = Role::Client;
        s.slot = -1;
        s.refusedNow = s.byeNow = false;
        s.refuseWhy = 0;
        s.ringHead = s.ringTail = 0;
        sendJoin();
        return true;
    }

    void setName(const char *name)
    {
        std::memset(s.name, 0, sizeof(s.name));
        std::snprintf(s.name, sizeof(s.name), "%s", name);
    }

    const char *refusedText()
    {
        static const char kDeclined[] = "The host did not let you in.";
        static const char kNoAnswer[] = "The host did not answer.";
        static const char kGone[] = "That game is no longer there.";
        static const char kFull[] = "That game is full, or a match is on.";
        static const char kBusy[] = "Too many on your network are asking to join.";
        static const char kOtherGame[] = "That room is another game's.";
        switch (static_cast<RelayRefuse>(s.refuseWhy))
        {
        case RelayRefuse::OtherGame: return kOtherGame;
        case RelayRefuse::Declined: return kDeclined;
        case RelayRefuse::NoAnswer: return kNoAnswer;
        case RelayRefuse::NoRoom: return kGone;
        case RelayRefuse::Busy: return kBusy;
        default: return kFull;
        }
    }

    const char *letGo()
    {
        static const char kHostLeft[] = "The host has left.";
        static const char kHostSilent[] = "The host stopped answering.";
        static const char kKicked[] = "The host has let you go.";
        static const char kSilent[] = "The relay heard nothing from this console for too long.";
        static const char kExpired[] = "The room closed: nobody joined it for a long time.";
        static const char kStopping[] = "The relay was stopped (restarted or updated).";
        static const char kTimeUp[] = "The room had been open as long as the relay allows.";
        static const char kOther[] = "The relay let this console go.";
        static const char kForgot[] = "The relay was restarted, or lost this console.";
        static const char kQuiet[] = "The relay stopped answering.";
        static const char kWifi[] = "The Wi-Fi connection was lost.";
        if (!started || s.byeWhy == 0)
            return nullptr;
        switch (static_cast<RelayBye>(s.byeWhy))
        {
        case RelayBye::HostLeft: return kHostLeft;
        case RelayBye::HostSilent: return kHostSilent;
        case RelayBye::Kicked: return kKicked;
        case RelayBye::Silent: return kSilent;
        case RelayBye::RoomExpired: return kExpired;
        case RelayBye::RelayStopping: return kStopping;
        case RelayBye::RoomTimeUp: return kTimeUp;
        default: break;
        }
        switch (s.byeWhy)
        {
        case kByeForgotten: return kForgot;
        case kByeNoAnswer: return kQuiet;
        case kByeWifi: return kWifi;
        default: return kOther;
        }
    }

    bool knock(int &ticket, char *name)
    {
        pump();
        if (!started || s.role != Role::Host)
            return false;
        for (const State::Knocker &k : s.knocks)
        {
            if (k.ticket != 0)
            {
                ticket = k.ticket;
                std::memcpy(name, k.name, kNetTextBytes);
                return true;
            }
        }
        return false;
    }

    void answer(int ticket, bool yes)
    {
        if (!started || s.role != Role::Host)
            return;
        for (State::Knocker &k : s.knocks)
            if (k.ticket == ticket)
                k.ticket = 0;
        s.answered[s.answeredNext].ticket = static_cast<std::uint8_t>(ticket);
        s.answered[s.answeredNext].yes = yes;
        s.answeredNext = (s.answeredNext + 1) % kRelayKnocksMost;
        std::uint8_t bytes[kRelayHeadBytes + 2];
        sendRaw(bytes, relayAnswerWrite(bytes, s.session, ticket, yes));
    }

    void radioCounts(char *out, int room)
    {
        static const char kFormat[] = "rx %lu lost %lu tx %lu rej %lu a7 %lu";
        std::snprintf(out, static_cast<std::size_t>(room), kFormat,
                      static_cast<unsigned long>(Wifi_GetStats(WSTAT_RXQUEUEDPACKETS)),
                      static_cast<unsigned long>(Wifi_GetStats(WSTAT_RXQUEUEDLOST)),
                      static_cast<unsigned long>(Wifi_GetStats(WSTAT_TXQUEUEDPACKETS)),
                      static_cast<unsigned long>(Wifi_GetStats(WSTAT_TXQUEUEDREJECTED)),
                      static_cast<unsigned long>(Wifi_GetStats(WSTAT_ARM7_UPDATES)));
    }

    bool joined()
    {
        pump();
        return started && s.role == Role::Client && s.slot > 0 && !s.byeNow;
    }

    bool reconnecting()
    {
        return started && (s.rejoining || (s.resuming && s.entering != 0));
    }

    std::uint8_t link(int &pingMs, int &lost)
    {
        using netrelay::Link;
        // (Of the last pings: not the one still on its way.)
        pingMs = s.ping * 1000 / 60;
        lost = 0;
        if (!started)
            return static_cast<std::uint8_t>(Link::Asking);
        const int whole = s.pingCount - (s.pinged ? 1 : 0);
        std::uint32_t bits = s.pinged ? s.pings >> 1 : s.pings;
        int came = 0;
        for (int i = 0; i < whole; ++i, bits >>= 1)
            came += bits & 1;
        lost = whole > 0 ? (whole - came) * 100 / whole : 0;
        if (s.rejoining)
            return static_cast<std::uint8_t>(Link::NoWifi);
        if (!s.in)
        {
            const std::uint32_t at = s.lostSince != 0 ? s.lostSince : s.enterSince;
            return static_cast<std::uint8_t>(since(Global::vblanks(), at) >= kRelayQuietFrames ? Link::NoAnswer : Link::Asking);
        }
        return static_cast<std::uint8_t>((s.role == Role::Scan && !s.listed) || (s.role == Role::Host && s.roomId == 0) ? Link::Asking
                                                                                                                    : Link::Good);
    }

    bool refused()
    {
        return started && s.role == Role::Client && s.refusedNow;
    }

    void send(const void *bytes, int size)
    {
        if (!started || size <= 0)
            return;
        std::uint8_t datagram[kRelayMostBytes];
        if (s.role == Role::Host)
            sendRaw(datagram, relayDataWrite(datagram, s.session, 0, bytes, size));
        else if (s.role == Role::Client && s.slot > 0 && !s.byeNow)
            sendRaw(datagram, relayDataWrite(datagram, s.session, s.slot, bytes, size));
    }

    int take(std::uint8_t *into, int &from)
    {
        pump();
        if (!started || s.ringHead == s.ringTail)
            return 0;
        const State::Slot &slot = s.ring[s.ringHead];
        const int size = slot.size;
        std::memcpy(into, slot.bytes, static_cast<std::size_t>(size));
        from = slot.from;
        s.ringHead = (s.ringHead + 1) % kRingSlots;
        return size;
    }

    unsigned dropped()
    {
        return started ? s.ringDropped : 0;
    }

    void address(std::uint8_t out[6])
    {
        std::memset(out, 0, 6);
        if (started)
            Wifi_GetData(WIFIGETDATA_MACADDRESS, 6, out);
    }
} // namespace hlrt::relay

/// The ID of the program this library is for: tools/dsl_family.py writes it
/// over this placeholder (tools/program_id.py's).
extern "C" __attribute__((visibility("default"), used)) const unsigned char hlFamilyProgramId[hlrt::kProgramIdBytes] = {
    'H', 'L', 'P', 'R', 'O', 'G', 'I', 'D'};

extern "C" __attribute__((visibility("default"))) bool GetOnlineAPI(std::uint32_t version, hlrt::OnlineFuncs *out)
{
    using namespace hlrt::relay;
    if (version != hlrt::kOnlineApiVersion || out == nullptr)
        return false;
    *out = hlrt::OnlineFuncs{};
    out->unavailable = unavailable;
    out->holdsWifi = holdsWifi;
    out->why = why;
    out->failStage = failStage;
    out->connectBegin = connectBegin;
    out->connectStep = []() { return static_cast<std::uint8_t>(connectStep()); };
    out->connectText = connectText;
    out->connectCancel = connectCancel;
    out->ready = ready;
    out->keepAlive = keepAlive;
    out->shutdown = shutdown;
    out->powerDown = powerDown;
    out->host = host;
    out->clients = clients;
    out->hostRoom = hostRoom;
    out->hostRoomAt = hostRoomAt;
    out->strength = strength;
    out->admit = admit;
    out->kick = kick;
    out->scan = scan;
    out->found = found;
    out->hostAt = hostAt;
    out->join = join;
    out->joined = joined;
    out->reconnecting = reconnecting;
    out->refused = refused;
    out->send = send;
    out->take = take;
    out->dropped = dropped;
    out->address = address;
    out->setName = setName;
    out->refusedText = refusedText;
    out->letGo = letGo;
    out->knock = knock;
    out->answer = answer;
    out->allowVoice = allowVoice;
    out->sendVoice = sendVoice;
    out->takeVoice = takeVoice;
    out->radioCounts = radioCounts;
    out->connectAgain = connectAgain;
    out->seek = seek;
    out->seekStep = seekStep;
    out->seekNews = seekNews;
    out->link = link;
    return true;
}
