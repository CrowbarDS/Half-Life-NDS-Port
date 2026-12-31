// (Games between consoles: only in a program that has them, HlGameBuild.hpp.)
#include "HlGameBuild.hpp"
#if HLDS_WITH(NET)
#ifndef HLDS_CHILD
// (The paces of what is sent online: a DSi's alone, as the maps sent are.)
#include <nds/ndstypes.h>
#define HL_PACE_CODE TWL_CODE __attribute__((noinline))
#define HL_PACE_INNER TWL_CODE
#endif
#include "net/NetGame.hpp"
#include "HlNetNext.hpp"
#include "net/AirDevice.hpp"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>

#include <nds.h>

#include "Global.hpp"
#include "Overlay.hpp"
#include "Settings.hpp"
#include "data/LevelFile.hpp"
#include "game/Game.hpp"
#include "game/Families.hpp"
#include "game/GameApi.hpp"
#include "game/Input.hpp"
#include "Guard.hpp"
#include "game/Player.hpp"
#include "render/BottomScreen.hpp"
#include "ui/TouchCanvas.hpp"
#include "ui/UiText.hpp"
#include "render/Camera.hpp"
#include "net/NetLink.hpp"
#include "net/NetLog.hpp"
#include "net/NetRelay.hpp"
#include "net/OnlineDll.hpp"
#include "net/DlHost.hpp"
#include "HlManifest.hpp"
#include "HlUi.hpp"
#include "audio/Sound.hpp"
#include "data/ModelCache.hpp"
#include "render/EffectDraw.hpp"
#include "render/MapCard.hpp"
#include "HlPreview.hpp"
#include "HlAirBank.hpp"
#include "HlLz77Stream.hpp"
#ifndef HLDS_CHILD
#define HL_NPAC_CODE TWL_CODE __attribute__((noinline))
#endif
#include "HlNpacIndex.hpp"
#include <dirent.h>
#include <malloc.h>
#include <sys/stat.h>
#ifndef HLDS_CHILD
// (Its slots' files, the front end's alone: in its overlay.)
#define HL_DEMO_SLOTS_CODE HL_OVL_CODE(front)
#include "HlDemoSlots.hpp"
#endif
#ifdef HLDS_CHILD
#include "net/GuestFiles.hpp"
#include "net/GuestLoad.hpp"
#endif

// A match's own work -- its vote, its end, what comes next -- is in the match
// overlay, with its screens (BottomScreen.cpp): each gate here reads it in.
#if HL_OVL_COUNT > 0
#define HL_MATCH_WORK()                                                                                                \
    do                                                                                                                 \
    {                                                                                                                  \
        ::hlrt::ovl::load(::hlrt::ovl::Id::Match);                                                                     \
        HL_OVL_GATE(Match);                                                                                            \
    } while (0)
#else
#define HL_MATCH_WORK() ((void)0)
#endif

namespace hlrt
{
    using namespace hldata;

    NetGame netGame;

    namespace
    {
        /// The match's rules (gameApi.net*), a family of the game's of their
        /// own: loaded the first time they are asked for. Without them
        /// (a ROM's file missing, or not of this build) nothing can go on.
        GameFuncs &rules()
        {
            const char *why = nullptr;
            if (!families::need(kFamilyNet, &why))
                guard::crash(why);
            return gameApi;
        }

        /// The pieces of a stream sent a frame while a match waits for it,
        /// online (else as many as the radio takes: netlink::sendRoom).
        constexpr int kAirServeFrames = 4;
        /// ... and during a match, to a console come into it: after the
        /// game's own frame, which must not wait behind them.
        constexpr int kAirMatchFrames = 2;
        constexpr int kAirMatchKept = 5; ///< (of netlink::sendRoom's, left free)
        /// What is asked for (HlAirBank.hpp), the pieces a frame online:
        /// a datagram each, through the relay to every client of the room.
        constexpr int kOnlineFetchPieces = 4;
        /// ... and the frames an answer may take (NetSentLately).
        constexpr int kOnlineAnswerFrames = 15;
        /// A client that has said nothing of the host's map for this long
        /// (ten seconds) is not waited for: it has it, or it never will.
        constexpr std::uint32_t kMapQuietVblanks = 600;
        /// ... online: one whose network dropped has a minute to come back
        /// (netlink::reconnecting), and goes on from where it was.
        constexpr std::uint32_t kMapQuietOnline = 70 * 60;
        /// What is being sent not to be read from the card for this long: it
        /// is said that there is none (a read is tried again meanwhile).
        constexpr std::uint32_t kFetchBadVblanks = 5 * 60;
        /// (mapHave_: nothing heard yet of this map.)
        constexpr std::uint8_t kMapUnheard = 0xFF;
#ifndef HLDS_CHILD
        /// What was said (CHAT): the DSi's memory (a DS keeps none).
        TWL_BSS NetChatLog chatLogTwl;
        /// The host: a block of each map's archive being sent (fetchPiece).
        struct MapReadBlock
        {
            bool valid;
            std::uint32_t start, bytes;
            std::uint8_t data[16384];
        };
        TWL_BSS MapReadBlock mapReadBlocks[hldata::FetchHost::kSending];
        /// How fast each sending goes, online.
        TWL_BSS hldata::FetchPace fetchPaces[hldata::FetchHost::kSending];
        /// ... since when, and the pieces sent of it (NetLog.hpp).
        struct FetchTally
        {
            std::uint32_t began, pieces;
        };
        TWL_BSS FetchTally fetchTallies[hldata::FetchHost::kSending];
        /// Pieces sent in all, for how fast they go (radioLine).
        std::uint32_t fetchPiecesSent;
        /// Going online: since when (0: not on the way).
        std::uint32_t connectSince;
        // (What the lobby says of the host's map: the DSi's memory too.)
        TWL_DATA const char kMapText[] = "%s";
        TWL_DATA const char kMapNoRoom[] = "There is not enough room on the card for the host's map.";
        TWL_DATA const char kMapCannot[] = "The host's map could not be had.";
        TWL_DATA const char kMapGetting[] = "Getting the host's map: %d%%. The match begins when it is here.";
        TWL_DATA const char kMapAsking[] = "Asking the host for its map...";
        TWL_DATA const char kMapChecking[] = "Checking the map...";
        TWL_DATA const char kMapLater[] = "This card has not the host's map: it is sent when the match begins.";
#endif
        /// Frames a client may be out of touch with its host before it is
        /// taken for lost: two seconds. (A console loading a map says
        /// nothing for longer than that, but stays the host's client all
        /// the while: it is the radio that is asked, not the frames.)
        constexpr int kLostFrames = 120;
        /// The host's frames that do not count a client in, before it takes
        /// itself to have been let go (three seconds or so of them).
        constexpr int kUnplacedFrames = 90;

        std::uint16_t tokenOfThisConsole()
        {
            std::uint8_t mac[6];
            netlink::address(mac);
            const std::uint16_t token =
                static_cast<std::uint16_t>((mac[4] << 8 | mac[5]) ^ (mac[2] << 8 | mac[3]) ^ (Global::vblanks() * 40503u));
            return token != 0 ? token : 1;
        }

#if !HLDS_WITH(DECAY)
        /// This console's spray: the profile's logo of the card's (HlUi.hpp:
        /// ui/logos.hic), its rows as they are (kNetSprayBytes). False if
        /// the card has none.
        bool ownSpray(std::uint8_t *out)
        {
            std::FILE *file = std::fopen(global.commonPath(kLogosFile).c_str(), "rb");
            if (file == nullptr)
                return false;
            std::fseek(file, 0, SEEK_END);
            const long size = std::ftell(file);
            std::fseek(file, 0, SEEK_SET);
            const long most = static_cast<long>(sizeof(IconsHeader) +
                                                kLogosMost * (kLogoSize * iconRowWords(kLogoSize) * 4 + kLogoNameBytes));
            auto *words = size > 0 && size <= most ? static_cast<std::uint32_t *>(std::malloc(static_cast<std::size_t>(size)))
                                                   : nullptr;
            const bool got = words != nullptr &&
                             std::fread(words, 1, static_cast<std::size_t>(size), file) == static_cast<std::size_t>(size);
            std::fclose(file);
            LogosView logos;
            const bool ok = got && logos.open(reinterpret_cast<const std::uint8_t *>(words), static_cast<std::size_t>(size));
            static_assert(kLogoSize * iconRowWords(kLogoSize) * 4 == kNetSprayBytes, "a spray is a logo's rows");
            if (ok)
            {
                const int logo = settings.spray % logos.count();
                std::memcpy(out, logos.icons.rows + static_cast<std::size_t>(logo) * kLogoSize * iconRowWords(kLogoSize),
                            kNetSprayBytes);
            }
            std::free(words);
            return ok;
        }
#endif

        /// The settings' map, if a match can be played on it; else the first.
        const std::string *hostedMap(const std::vector<std::string> &maps)
        {
            for (const std::string &map : maps)
            {
                if (map == settings.hostMap)
                    return &map;
            }
            return maps.empty() ? nullptr : &maps[0];
        }
    } // namespace

    // (The settings' modes and the match's: the same numbers.)
    static_assert(kModeDeathmatch == kNetModeDeathmatch && kModeTeamplay == kNetModeTeamplay);

    void NetGame::sayProfile()
    {
        NetProfile profile;
        profile.model = settings.playerModel;
        profile.top = settings.topColour;
        profile.bottom = settings.bottomColour;
        profile.asked = match_.myProfile.asked;
        profile.sprayColour = settings.sprayColour;
#if HLDS_WITH(DECAY) // (no spray in a mission)
        netSetProfile(match_, profile, nullptr);
#else
        std::uint8_t spray[kNetSprayBytes];
        netSetProfile(match_, profile, ownSpray(spray) ? spray : nullptr);
#endif
    }

    void NetGame::sayRules()
    {
        NetRules rules;
        // (Co-op is not played yet: a free-for-all.)
        rules.mode = settings.hostMode == kModeTeamplay ? kNetModeTeamplay : kNetModeDeathmatch;
        rules.flags = static_cast<std::uint16_t>(
            (settings.weaponsStay ? kRuleWeaponsStay : 0) | (settings.fallDamage != 0 ? kRuleRealisticFall : 0) |
            (settings.friendlyFire ? kRuleFriendlyFire : 0) | (settings.flashlight ? kRuleFlashlight : 0) |
            (settings.hostAutoaim ? kRuleAutoaim : 0) | (guestsOffered() ? kRuleGuests : 0) |
            (isDSiMode() && !online() ? kRuleCopies : 0) |
            (settings.hostVoice != kHostVoiceOff && online() ? kRuleVoice : 0) |
            (settings.hostVoice == kHostVoiceOpenMic && online() ? kRuleOpenMic : 0) |
            (activeEdition == kEditionPs2 ? kRulePs2 : 0));
        rules.most = settings.maxPlayers;
        rules.frags = static_cast<std::uint8_t>(settings.fragLimit);
        rules.minutes = static_cast<std::uint8_t>(settings.minuteLimit);
        rules.chatSeconds = settings.chatSeconds;
#if HLDS_WITH(DECAY)
        // (A mission: its two, no frags to reach and no time to do it in.)
        rules.mode = kNetModeDeathmatch;
        rules.flags = static_cast<std::uint16_t>((rules.flags & ~(kRuleWeaponsStay | kRuleFriendlyFire | kRuleGuests)) |
                                                 kRuleRealisticFall | kRuleFlashlight);
#ifndef HLDS_CHILD
        rules.flags = static_cast<std::uint16_t>(rules.flags | (missionSwapped() ? kRuleSwapped : 0) |
                                                 (missionChoice_ != kMissionNew ? kRuleSeatsSet : 0));
#endif
        rules.most = hldata::kCoopPlayers;
        rules.frags = 0;
        rules.minutes = 0;
#endif
        rules.nextMode = HLDS_WITH(DECAY) ? kNextHost : settings.nextMode;
        rules.totals = settings.sessionTotals != 0;
        rules.voteSeconds = settings.voteSeconds;
        rules.demo = match_.rules.demo;
        rules.demoLongest = match_.rules.demoLongest;
        rules.demoMusic = match_.rules.demoMusic;
        const std::string *hosted = hostedMap(maps_);
        // (The map coming next, chosen when the last match ended, is not the
        // settings': they keep the host's own choice.)
#ifndef HLDS_CHILD
        if (!nextMap_.empty())
            hosted = &nextMap_;
#endif
        rules.mapHash = hosted != nullptr ? nameHash(hosted->c_str()) : 0;
#if HLDS_WITH(OPFOR)
        // (A map for Capture the Flag decides the mode: nothing else is
        // played on it, and it is played nowhere else.)
        if (hosted != nullptr && netMapCtf(hosted->c_str()))
            rules.mode = kNetModeCtf;
#endif
        netSetRules(match_, rules);
        sayCard();
    }

    void NetGame::sayCard()
    {
        // What the beacon says of it.
        const NetRules &rules = match_.rules;
        NetRoomInfo room;
        room.mode = rules.mode;
#if HLDS_WITH(OPFOR)
        // (The card's modes from 2 on are the demos': Capture the Flag says
        // teamplay there, and its map says the rest.)
        if (rules.ctf())
            room.mode = kNetModeTeamplay;
#endif
        room.most = match_.rules.most;
        room.guests = guestsOffered();
        room.game = static_cast<std::uint8_t>(hldata::activeGame);
#ifndef HLDS_CHILD
        room.door = match_.doorOpen;
#endif
        if (match_.rules.demo != 0)
        {
            room.mode = static_cast<std::uint8_t>(kNetModeDemoBase + match_.rules.demo - kDemoHazard);
            room.guests = true;
        }
        // (A demo: nothing of the host's to show, which plays nothing.)
        room.mapHash = 0;
        if (match_.rules.demo == 0)
        {
            const std::string *map = hostedMap(maps_);
            room.mapHash = room.door ? rules.mapHash : map != nullptr ? nameHash(map->c_str()) : 0;
        }
        std::uint8_t bytes[kNetRoomBytes];
        netRoomWrite(room, bytes);
        netlink::hostRoom(bytes, kNetRoomBytes);
    }

    void NetGame::hostChanged()
    {
        if (phase_ == Phase::Hosting)
            sayRules();
    }

    void NetGame::askTeam(int team)
    {
        if (on())
            netAskTeam(match_, team);
    }

#ifdef HLDS_CHILD
    namespace
    {
        // (Sent the game, it plays nothing but matches: kept where they were,
        // in its program, as the guest's allowance has them.)
        hldata::NetLinks childLinks;
    } // namespace
#endif

    bool NetGame::takeLinks()
    {
        // (A match's exchanges: memory taken when one begins -- in the front
        // end, before any map -- and given back when it is let go.)
#ifdef HLDS_CHILD
        links_ = &childLinks;
#else
        if (links_ == nullptr)
            links_ = new (std::nothrow) hldata::NetLinks;
#endif
#if HLDS_WITH(DECAY)
        if (coop_ == nullptr)
            coop_ = new (std::nothrow) hldata::CoopGame;
        if (coop_ == nullptr)
            return false;
#endif
        return links_ != nullptr;
    }

    void NetGame::dropLinks()
    {
#ifndef HLDS_CHILD
        delete links_;
#endif
#if HLDS_WITH(DECAY)
        missionUpStop();
        missionDrop();
        missionWait_ = missionResumes_ = false;
        knockAt_ = againAt_ = 0;
        player.state.coop.value.tally = nullptr; // (which it had)
        delete coop_;
        coop_ = nullptr;
#ifndef HLDS_CHILD
        delete solo_;
        solo_ = nullptr;
#endif
        match_.coop = nullptr;
#endif
        links_ = nullptr;
    }

    int NetGame::bars(int p) const
    {
        if (p < 0 || p >= kNetPlayers || !on())
            return -1;
        if (isHost())
            return p == 0 ? 4 : netShareBars(netLinkShare(match_.host(), p));
        return p == 0 ? netBars(netlink::strength()) : -1;
    }

    /// (For the menu, which says why hosting could not begin.)
    int netlinkFailStage()
    {
        return netlink::failStage();
    }

    // (The profile's name is a match's: the same room.)
    static_assert(hldata::kProfileNameBytes == static_cast<std::size_t>(kNetTextBytes));

    void NetGame::setOnline(bool on)
    {
        netlink::useRelay(on);
    }

#ifndef HLDS_CHILD
    bool NetGame::online() const
    {
        return netlink::usingRelay();
    }
#endif

    const char *NetGame::onlineUnavailable() const
    {
        return netrelay::unavailable();
    }

    const char *NetGame::onlineWhy() const
    {
        return netrelay::why();
    }

#ifndef HLDS_CHILD
    void NetGame::connectBegin()
    {
        netrelay::connectBegin();
        connectSince = Global::vblanks() | 1;
        // A DS with the online library loaded (it stays until the game is
        // turned off): no map it then has not the heap for -- the library
        // and its IP stack's own, about as much again (OnlineDll.cpp) --
        // is offered or chosen from here on. (Maps whose room the card does
        // not say are kept.)
        const std::size_t online = online::heapBytes();
        if (online != 0 && !isDSiMode())
        {
            std::vector<hldata::NetMapInfo> kept;
            for (const hldata::NetMapInfo &map : mapInfo_)
            {
                if (map.dsSpareKb == 0xFFFF || static_cast<std::size_t>(map.dsSpareKb) * 1024 >= 2 * online)
                    kept.push_back(map);
            }
            if (kept.size() != mapInfo_.size() && !kept.empty())
                setMaps(std::move(kept));
        }
    }

    int NetGame::connectStep(const char *&step)
    {
        using netrelay::Connect;
        const Connect phase = netrelay::connectStep();
        step = netrelay::connectText();
        if (connectSince != 0 && (phase == Connect::Ready || phase == Connect::Failed))
        {
            if (phase == Connect::Ready)
                netlog::note(netlog::What::Online, (Global::vblanks() - connectSince) / 60);
            else
            {
                netlog::note(netlog::What::Failed, static_cast<std::uint32_t>(netrelay::failStage()));
                netlog::save();
            }
            connectSince = 0;
        }
        return phase == Connect::Ready ? 1 : (phase == Connect::Failed || phase == Connect::Off ? -1 : 0);
    }

    void NetGame::connectCancel()
    {
        netrelay::connectCancel();
    }

    bool NetGame::onlineReady() const
    {
        return netrelay::ready();
    }

    bool NetGame::knock(int &ticket, char *name)
    {
        // (A match on: one at the door, a second after it said who it is -- a
        // console sent the game says that it is one by then, and is asked
        // about once it has what it needs: doorFrame.)
        for (int c = 1; c < kNetPlayers && matchOn() && isHost(); ++c)
        {
            if (((match_.knocking >> c) & 1) && doorTicket_[c] != 0 && Global::vblanks() - doorAt_[c] >= 60)
            {
                ticket = doorTicket_[c];
                std::memcpy(name, match_.knockNames[c], kNetTextBytes);
                return true;
            }
        }
        return online() && netrelay::knock(ticket, name);
    }

    void NetGame::answerKnock(int ticket, bool yes)
    {
        if (ticket < kDoorTickets)
        {
            netrelay::answer(ticket, yes);
            return;
        }
        const int c = ticket & 7;
        if (doorTicket_[c] != ticket || !((match_.knocking >> c) & 1))
            return; // (gone meanwhile)
        if (yes)
            letIn(c);
        else
            turnAway(c, kNetRefuseNo);
    }
#endif

    bool NetGame::guestsOffered() const
    {
        // (Decay's host is not asked: whoever comes, the game is sent to.)
        return (HLDS_WITH(DECAY) || settings.allowGuests) && !online() && !solo();
    }

    bool NetGame::localBlocked() const
    {
        return netrelay::holdsWifi();
    }

    HL_OVL_GATED bool NetGame::host()
    {
#if HL_OVL_COUNT > 0
        ovl::load(ovl::Id::Front); // (HOST, JOIN, the demo: the front end's)
#endif
        HL_OVL_GATE(Front);
        return hostBody();
    }

    HL_OVL_CODE(front) bool NetGame::hostBody()
    {
#ifndef HLDS_CHILD
        turn_ = -1;
#endif
        char name[kNetTextBytes];
        std::snprintf(name, sizeof(name), "%s", settings.playerName());
        // (The radio for as many as a match can have: how many may play is the
        // rules', which can change in the lobby, and the host refuses the
        // rest -- the radio's own count could not change without everyone
        // being let go.)
        // (Starting the radio keeps the ARM7 busy: what it plays again would
        // run dry, and go round and round.)
        sound.holdPipeline(true);
        const bool up = netlink::host(name, kNetPlayers);
        sound.holdPipeline(false);
        if (!up)
            return false;
        if (!takeLinks())
        {
            netlink::powerDown();
            return false;
        }
        hostBegun(name);
        netlog::note(netlog::What::Hosting);
        return true;
    }

    HL_OVL_CODE(front) void NetGame::hostBegun(const char *name)
    {
        netBegin(match_, *links_, NetMatch::Role::Host, 0, name);
#ifndef HLDS_CHILD
        airEnd();
        guests_ = 0;
#endif
        sayRules();
        sayProfile();
        profilesSeen_ = 0;
        phase_ = Phase::Hosting;
        clientsWere_ = 0;
        starting_ = goAsked_ = cancelled_ = false;
        for (std::uint32_t &room : rooms_)
            room = 0;
        ended_ = "";
        startPending_ = false;
    }

    bool NetGame::scan()
    {
        sound.holdPipeline(true);
        const bool up = netlink::scan();
        sound.holdPipeline(false);
        if (!up)
            return false;
        hldata::renew(match_);
        dropLinks();
        phase_ = Phase::Scanning;
        ended_ = "";
        startPending_ = false;
        netlog::note(netlog::What::Looking);
        return true;
    }

    HL_OVL_GATED int NetGame::found(Found *out, int most)
    {
#if HL_OVL_COUNT > 0
        ovl::load(ovl::Id::Front); // (HOST, JOIN, the demo: the front end's)
#endif
        HL_OVL_GATE(Front);
        return foundBody(out, most);
    }

    HL_OVL_CODE(front) int NetGame::foundBody(Found *out, int most)
    {
        int count = 0;
        const int all = phase_ == Phase::Scanning ? netlink::found() : 0;
#ifndef HLDS_CHILD
        if (phase_ == Phase::Scanning && online())
            netlog::watch();
#endif
        for (int i = 0; i < all && count < most; ++i)
        {
            Found &one = out[count];
            int players = 0, room = 0;
            if (!netlink::hostAt(i, one.name, sizeof(one.name), &players, &room))
                continue;
            std::uint8_t bytes[16]; // (the radio's most: DSWIFI_BEACON_GAME_DATA_MAX)
            int size = 0, rssi = 0;
            netlink::hostRoomAt(i, bytes, size, rssi);
            // (Online, every game's rooms come in one list: another game's is
            // not shown. The radio's hosts are only this game's.)
            if (netRoomRead(bytes, size, one.room) && one.room.game != hldata::activeGame)
                continue;
            one.map = nullptr;
            for (const std::string &map : maps_)
            {
                if (one.room.mapHash != 0 && nameHash(map.c_str()) == one.room.mapHash)
                    one.map = map.c_str();
            }
            one.players = players;
            one.most = room;
            one.bars = netBars(rssi);
            std::snprintf(one.line, sizeof(one.line), "%s  %d/%d", one.name[0] ? one.name : "A game", players, room);
            if (!one.name[0])
                std::snprintf(one.name, sizeof(one.name), "A game");
            one.index = i;
            ++count;
        }
        return count;
    }

    const char *NetGame::lobbyMap() const
    {
        if (isHost())
        {
            const std::string *map = hostedMap(maps_);
            return map != nullptr ? map->c_str() : "";
        }
        // (What the host's rules say now; else what its beacon said; else,
        // a map this card has not got, what the host's picture of it said.)
        for (const std::string &map : maps_)
        {
            if (match_.rules.mapHash != 0 && nameHash(map.c_str()) == match_.rules.mapHash)
                return map.c_str();
        }
#ifndef HLDS_CHILD
        if (mapKnown_ && mapHash_ == match_.rules.mapHash && mapName_[0] != 0)
            return mapName_;
#endif
        if (const char *pictured = mapCard.pictureName(match_.rules.mapHash))
            return pictured;
        return lobbyMap_.c_str();
    }

    // ---------------------------------------------- what is asked for (HlAirBank.hpp)

    void NetGame::fetchDrop()
    {
        std::free(takingRoom_);
        takingRoom_ = nullptr;
        takingOn_ = false;
    }

    void NetGame::fetchAsk(FetchFrom from, std::uint32_t what)
    {
        fetchDrop();
        taking_.want(from, what);
        takingOn_ = true;
        takingAskedAt_ = takingSaidAt_ = Global::vblanks();
        takingTries_ = 0;
        netSay(match_, netEvent(NetEventType::Fetch, static_cast<int>(from), static_cast<std::int16_t>(what & 0xFFFF),
                                static_cast<std::int16_t>(what >> 16)));
    }

    void NetGame::fetchSayHave()
    {
        takingSaidAt_ = Global::vblanks();
        const std::uint64_t bits = taking_.have;
        netSay(match_, netEvent(NetEventType::FetchHave, taking_.id, static_cast<std::int16_t>(taking_.base),
                                static_cast<std::int16_t>(bits & 0xFFFF), static_cast<std::int16_t>((bits >> 16) & 0xFFFF),
                                static_cast<std::int16_t>((bits >> 32) & 0xFFFF), static_cast<std::int16_t>(bits >> 48)));
    }

    /// Nothing of it to be had, or it would not come: on with the next.
    void NetGame::fetchGaveUp(bool none)
    {
        const FetchFrom from = taking_.from;
        fetchDrop();
#ifdef HLDS_CHILD
        if (from == FetchFrom::DemoSave)
        {
            guest::demoFileCame(nullptr, 0);
            return;
        }
#else
        // (The host has not got it: nothing to be had. No answer: asked again.)
        if (from == FetchFrom::MapCard || from == FetchFrom::MapIndex)
        {
            // (No answer: its index asked for again; or the rest, from where
            // it had got to -- MapBuild keeps it.)
            if (mapStage_ == MapStage::Getting || mapStage_ == MapStage::Index)
                mapStage_ = none ? MapStage::None : mapStage_ == MapStage::Index ? MapStage::Want : MapStage::Build;
            if (none)
            {
                mapBuild_.stop();
                mapSay(kMapHaveCannot);
            }
            return;
        }
#endif
#if HLDS_WITH(DECAY)
        // (Asked for again, in a while: the host lets go of who takes too long.)
        if (from == FetchFrom::Mission)
        {
            missionAskAt_ = Global::vblanks() + 60;
            if (none)
                missionKeep_ = 0; // (that one is gone: the next, then)
            return;
        }
#endif
        if (from == FetchFrom::VotePicture)
        {
            // (None there is a card with its name alone; no answer: asked again.)
            if (none && taking_.what < NetVote::kMost)
                voteNone_ |= 1u << taking_.what;
        }
        else if (from == FetchFrom::Picture || from == FetchFrom::PictureFull)
            pictureNext_ = -1;
        else
        {
#ifdef HLDS_CHILD
            // (Not to be had: not asked for again, unless chosen again.)
            if (personWanted_ == personTaking_)
                personWanted_ = 0;
            personTaking_ = 0;
#endif
        }
    }

    void NetGame::fetchFrame(const FetchHead &head)
    {
        if (!takingOn_ || !taking_.isFor(head))
            return;
        takingAskedAt_ = Global::vblanks();
#ifndef HLDS_CHILD
        if (head.from == FetchFrom::MapCard)
        {
            mapFetchFrame(head);
            return;
        }
#endif
        if (taking_.needsRoom(head))
        {
            std::free(takingRoom_);
            takingRoom_ = static_cast<std::uint8_t *>(std::malloc(head.packed > 0 ? head.packed : 1));
            if (takingRoom_ == nullptr)
            {
                fetchGaveUp();
                return;
            }
            taking_.begin(head);
#ifndef HLDS_CHILD
            // (A console with a card keeps its own: only what it has not.)
            if (head.from == FetchFrom::PictureFull)
            {
                for (const std::string &map : maps_)
                {
                    if (nameHash(map.c_str()) == head.name && mapPictured(map))
                    {
                        taking_.base = static_cast<std::uint32_t>(taking_.pieces);
                        fetchSayHave();
                        fetchDrop();
                        ++pictureNext_;
                        return;
                    }
                }
            }
#endif
        }
        taking_.piece(head, takingRoom_);
        if (!taking_.whole())
            return;
        if (crc32(takingRoom_, taking_.packed) != taking_.crc)
        {
            taking_.base = 0;
            taking_.have = 0;
            netSay(match_, netEvent(NetEventType::FetchAgain, taking_.id));
            return;
        }
        fetchSayHave();
        fetchDeliver();
    }

    void NetGame::fetchDeliver()
    {
        // What it comes to, undone. (It was sent as it is if that is no longer.)
        std::uint8_t *data = takingRoom_;
        takingRoom_ = nullptr;
        const std::uint32_t raw = taking_.raw;
        if (raw != taking_.packed)
        {
            auto *undone = static_cast<std::uint8_t *>(std::malloc(raw > 0 ? raw : 1));
            // (Its history is 4 KB: not on the stack, and only for now.)
            void *room = std::malloc(sizeof(Lz77Stream));
            bool good = undone != nullptr && room != nullptr;
            if (good)
            {
                auto *lz = new (room) Lz77Stream();
                lz->begin(raw);
                const std::uint8_t *in = data;
                std::size_t left = taking_.packed;
                good = lz->pump(in, left, undone, raw) == raw && !lz->failed();
            }
            std::free(room);
            std::free(data);
            if (!good)
            {
                std::free(undone);
                fetchGaveUp();
                return;
            }
            data = undone;
        }
        const FetchFrom from = taking_.from;
        takingOn_ = false;
#ifdef HLDS_CHILD
        if (from == FetchFrom::DemoSave)
        {
            guest::demoFileCame(data, raw);
            return;
        }
#else
        if (from == FetchFrom::MapIndex)
        {
            if (isDSiMode())
                mapIndexCame(data, raw);
            std::free(data);
            return;
        }
#endif
#if HLDS_WITH(DECAY)
        if (from == FetchFrom::Mission)
        {
            missionCame(data, raw);
            return;
        }
#endif
        if (from == FetchFrom::VotePicture)
        {
            const std::uint32_t slot = taking_.what;
            if (slot < NetVote::kMost && match_.vote.count > 1)
                voteKeep(static_cast<int>(slot), data, raw > kAirNameBytes ? raw - kAirNameBytes : 0);
            else
                std::free(data);
            return;
        }
        if (from == FetchFrom::Picture || from == FetchFrom::PictureFull)
        {
            ++pictureNext_;
            // A picture, then the name of its map (kAirNameBytes).
            const std::size_t bytes = raw > kAirNameBytes ? raw - kAirNameBytes : 0;
            char name[kAirNameBytes] = {};
            if (raw > kAirNameBytes)
                std::memcpy(name, data + bytes, kAirNameBytes - 1);
#ifdef HLDS_CHILD
            mapCard.givePicture(name, data, bytes);
#else
            if (previewWidthOf(data, bytes) == kPreviewWidth && name[0] != 0)
            {
                const std::string folder = global.savesDir() + kPreviewFolder;
                mkdir(folder.c_str(), 0777);
                if (std::FILE *file = std::fopen((folder + name + ".hpv").c_str(), "wb"))
                {
                    std::fwrite(data, 1, bytes, file);
                    std::fclose(file);
                }
                mapCard.hide();
            }
            std::free(data);
#endif
            return;
        }
#ifdef HLDS_CHILD
        // Who a player chose to be: a file now, as a console with a card has it.
        // (Named after who was asked for: the choice may have changed since.)
        const std::string base = std::string("chr/") + characterFile(personTaking_);
        const bool model = personStage_ == 0;
        if (!air::putMapFile((base + (model ? ".hmd" : ".htx")).c_str(), data, raw))
            std::free(data);
        if (model)
        {
            personStage_ = 1;
            fetchAsk(taking_.from, nameHash((base + ".htx").c_str()));
            return;
        }
        // (Both places taken: the later goes. Its files stay till they all do.)
        personsHad_[personsHad_[0] == 0 ? 0 : 1] = personTaking_;
        if (personWanted_ == personTaking_)
            personWanted_ = 0;
        personTaking_ = 0;
        personStage_ = 0;
#else
        std::free(data);
#endif
    }

    void NetGame::fetchTick()
    {
        // In its lobby, what it has asked for there; not with a map (loaded,
        // and waiting to begin, or in play).
        // (A demo stays in its lobby, and its map is played from there.)
#ifdef HLDS_CHILD
        const bool played = starting_ || (match_.rules.demo != 0 && !guest::demoLoading());
#else
        const bool played = starting_;
#endif
        const bool lobby = phase_ == Phase::Lobby && !played;
        const bool map = phase_ == Phase::Playing || (phase_ == Phase::Lobby && played);
        // (The vote's pictures are had with or without a map.)
        if ((!lobby && !map) || (takingOn_ && taking_.from != FetchFrom::VotePicture && taking_.from != FetchFrom::DemoSave &&
                                 taking_.from != FetchFrom::MapCard && taking_.from != FetchFrom::MapIndex &&
                                 taking_.from != FetchFrom::Mission && map))
        {
            fetchDrop();
            if (!lobby && !map)
                return;
        }
        if (map && !takingOn_)
        {
#ifndef HLDS_CHILD
            // The match begun, and this card without the host's map: sent now,
            // before it is loaded (the host waits: serveNext).
            if (mapStage_ == MapStage::Want && phase_ == Phase::Lobby)
            {
                mapAsk();
                return;
            }
#endif
#if HLDS_WITH(DECAY)
            // A mission come back to: as it stands, before its map is loaded.
            if (missionWait_ && phase_ == Phase::Lobby && static_cast<std::int32_t>(Global::vblanks() - missionAskAt_) >= 0)
                fetchAsk(FetchFrom::Mission, static_cast<std::uint32_t>(missionSerial_));
            // ... or its last checkpoint, for this card.
            if (missionKeep_ != 0 && phase_ == Phase::Playing && static_cast<std::int32_t>(Global::vblanks() - missionAskAt_) >= 0)
                fetchAsk(FetchFrom::Mission, static_cast<std::uint32_t>(missionKeep_));
#endif
            return;
        }
        const std::uint32_t now = Global::vblanks();
        if (takingOn_)
        {
            // (A map's archive: also in frames of its own, each frame -- frame().)
            if (taking_.known && now - takingSaidAt_ >= 12)
                fetchSayHave();
#ifndef HLDS_CHILD
            if (taking_.from == FetchFrom::MapCard && now - mapSaidAt_ >= 30)
                mapSay(kMapHaveGetting);
#endif
            // (Nothing can come while the network is being joined again.)
            if (netlink::reconnecting())
                takingAskedAt_ = now;
            // (Nothing for a while: asked again; then not.)
            if (now - takingAskedAt_ > 180)
            {
                if (++takingTries_ > 3)
                {
                    fetchGaveUp();
                    return;
                }
                takingAskedAt_ = now;
#ifndef HLDS_CHILD
                if (taking_.from == FetchFrom::MapCard)
                    netlog::note(netlog::What::MapStops, mapBuild_.come() / 1024);
#endif
                netSay(match_, netEvent(NetEventType::Fetch, static_cast<int>(taking_.from),
                                        static_cast<std::int16_t>(taking_.what & 0xFFFF),
                                        static_cast<std::int16_t>(taking_.what >> 16)));
            }
            return;
        }
        // (The vote's own, in its place: voteFrame.)
        if (match_.vote.count > 1)
            return;
#ifdef HLDS_CHILD
        if (match_.rules.demo != 0)
            return; // (nothing but the map's own)
        const bool full = global.twlChild;
        // Who is looked at, first: it is on the screen.
        if (personWanted_ > 0)
        {
            const std::string file = std::string("chr/") + characterFile(personWanted_) + ".hmd";
            personTaking_ = personWanted_;
            personStage_ = 0;
            fetchAsk(FetchFrom::People, nameHash(file.c_str()));
            return;
        }
        // Then every picture of the host's maps, while there is room.
        if (pictureNext_ >= 0 && global.heapHeadroom() > (full ? 2048u : 512u) * 1024u)
            fetchAsk(full ? FetchFrom::PictureFull : FetchFrom::Picture, static_cast<std::uint32_t>(pictureNext_));
#else
        if (pictureNext_ >= 0)
            fetchAsk(FetchFrom::PictureFull, static_cast<std::uint32_t>(pictureNext_));
#endif
    }

    bool NetGame::personHere(int id) const
    {
#ifdef HLDS_CHILD
        for (const int have : personsHad_)
        {
            if (have == id)
                return true;
        }
#else
        (void)id;
#endif
        return false;
    }

    void NetGame::wantPerson(int id)
    {
#ifdef HLDS_CHILD
        if (personWanted_ == id)
            return;
        // (Room for the last two: then they go. Their memory is little, but it
        // is not the lobby's alone.)
        // (Not while one is being read: its model, if that came first, would
        // go. It finishes, under its own name, and they go when next chosen.)
        const bool reading = takingOn_ && taking_.from == FetchFrom::People;
        if (personsHad_[0] != 0 && personsHad_[1] != 0 && !reading)
            dropPeople();
        personWanted_ = id;
        // What it is doing makes way for who is looked at, if it is a picture.
        if (takingOn_ && (taking_.from == FetchFrom::Picture || taking_.from == FetchFrom::PictureFull))
            fetchDrop();
#else
        (void)id;
#endif
    }

    void NetGame::dropPeople()
    {
#ifdef HLDS_CHILD
        air::dropCharacters();
        personsHad_[0] = personsHad_[1] = 0;
#endif
    }

    void NetGame::forMapLoad()
    {
        fetchDrop();
        dropPeople();
        personWanted_ = personTaking_ = 0;
        mapCard.dropPicture();
        voteLetGo();
    }

#ifndef HLDS_CHILD
    /// The bytes of what is asked for, from wherever it is: false if there is
    /// no such thing.
    bool NetGame::fetchFind(const FetchHost::Asked &asked, std::uint8_t *&data, std::uint32_t &packed, std::uint32_t &raw,
                            std::uint32_t &name)
    {
        if (asked.from == FetchFrom::Picture || asked.from == FetchFrom::PictureFull || asked.from == FetchFrom::VotePicture)
        {
            // The `what`-th map that has one, or of the vote.
            const bool vote = asked.from == FetchFrom::VotePicture;
            if (vote && asked.what >= match_.vote.count)
                return false;
            std::uint32_t n = 0;
            for (const std::string &map : maps_)
            {
                if (vote ? map != voteMaps_[asked.what] : (!mapPictured(map) || n++ != asked.what))
                    continue;
                std::FILE *file = std::fopen((global.savesDir() + kPreviewFolder + map + ".hpv").c_str(), "rb");
                if (file == nullptr)
                    return false;
                const bool small = asked.from != FetchFrom::PictureFull;
                const std::size_t pictureBytes = small ? kPreviewSmallBytes : kPreviewBytes;
                data = static_cast<std::uint8_t *>(std::malloc(pictureBytes + kAirNameBytes));
                auto *whole = data != nullptr ? static_cast<std::uint8_t *>(small ? std::malloc(kPreviewBytes) : data) : nullptr;
                const bool got = whole != nullptr && std::fread(whole, 1, kPreviewBytes, file) == kPreviewBytes &&
                                 previewValid(whole, kPreviewBytes);
                std::fclose(file);
                if (!got)
                {
                    if (small)
                        std::free(whole);
                    std::free(data);
                    data = nullptr;
                    return false;
                }
                if (small)
                {
                    PreviewHeader header;
                    previewHeader(header);
                    header.width = kPreviewSmallWidth;
                    header.height = kPreviewSmallHeight;
                    std::memcpy(data, &header, sizeof(header));
                    const auto *from = reinterpret_cast<const std::uint16_t *>(whole + sizeof(PreviewHeader));
                    auto *to = reinterpret_cast<std::uint16_t *>(data + sizeof(PreviewHeader));
                    for (int y = 0; y < kPreviewSmallHeight; ++y)
                    {
                        for (int x = 0; x < kPreviewSmallWidth; ++x)
                        {
                            const std::uint32_t a = from[y * 2 * kPreviewWidth + x * 2], b = from[y * 2 * kPreviewWidth + x * 2 + 1],
                                                c = from[(y * 2 + 1) * kPreviewWidth + x * 2],
                                                d = from[(y * 2 + 1) * kPreviewWidth + x * 2 + 1];
                            to[y * kPreviewSmallWidth + x] = static_cast<std::uint16_t>(
                                0x8000 | ((((a & 31) + (b & 31) + (c & 31) + (d & 31)) / 4)) |
                                ((((a >> 5 & 31) + (b >> 5 & 31) + (c >> 5 & 31) + (d >> 5 & 31)) / 4) << 5) |
                                ((((a >> 10 & 31) + (b >> 10 & 31) + (c >> 10 & 31) + (d >> 10 & 31)) / 4) << 10));
                        }
                    }
                    std::free(whole);
                }
                std::memset(data + pictureBytes, 0, kAirNameBytes);
                std::memcpy(data + pictureBytes, map.c_str(), map.size() < kAirNameBytes - 1 ? map.size() : kAirNameBytes - 1);
                packed = raw = static_cast<std::uint32_t>(pictureBytes + kAirNameBytes);
                name = nameHash(map.c_str());
                return true;
            }
            return false;
        }
#if HLDS_WITH(DECAY)
        if (asked.from == FetchFrom::Mission)
        {
            if (missionData_ == nullptr || asked.what != static_cast<std::uint32_t>(missionSerial_) ||
                (data = static_cast<std::uint8_t *>(std::malloc(missionBytes_))) == nullptr)
                return false;
            std::memcpy(data, missionData_, missionBytes_);
            packed = raw = missionBytes_;
            name = asked.what;
            return true;
        }
#endif
        if (asked.from == FetchFrom::DemoSave)
        {
            if (!demoFileAllowed(match_.rules.demo, asked.what))
                return false;
            std::FILE *file = std::fopen(demoFilePath(fetchWho_, asked.what).c_str(), "rb");
            if (file == nullptr)
                return false;
            std::fseek(file, 0, SEEK_END);
            const long length = std::ftell(file);
            std::fseek(file, 0, SEEK_SET);
            data = length > 0 && static_cast<unsigned long>(length) <= kDemoFileMost
                       ? static_cast<std::uint8_t *>(std::malloc(static_cast<std::size_t>(length)))
                       : nullptr;
            const bool got = data != nullptr && std::fread(data, 1, static_cast<std::size_t>(length), file) ==
                                                    static_cast<std::size_t>(length);
            std::fclose(file);
            if (!got)
            {
                std::free(data);
                data = nullptr;
                return false;
            }
            packed = raw = static_cast<std::uint32_t>(length);
            name = asked.what;
            return true;
        }
        // A member of a bank.
        if (asked.from != FetchFrom::People)
            return false;
        const std::string bank = "air/chr.bank";
        std::FILE *file = std::fopen(global.gamePath(bank).c_str(), "rb");
        if (file == nullptr)
            return false;
        AirBankHeader header;
        bool found = false;
        AirBankEntry entry{};
        if (std::fread(&header, sizeof(header), 1, file) == 1 && std::memcmp(header.magic, kAirBankMagic, 4) == 0 &&
            header.version == kAirBankVersion)
        {
            for (int i = 0; i < header.count && !found; ++i)
            {
                if (std::fread(&entry, sizeof(entry), 1, file) != 1)
                    break;
                found = entry.name == asked.what;
            }
        }
        data = found ? static_cast<std::uint8_t *>(std::malloc(entry.packed > 0 ? entry.packed : 1)) : nullptr;
        found = data != nullptr && std::fseek(file, static_cast<long>(entry.offset), SEEK_SET) == 0 &&
                std::fread(data, 1, entry.packed, file) == entry.packed;
        std::fclose(file);
        if (!found)
        {
            std::free(data);
            data = nullptr;
            return false;
        }
        packed = entry.packed;
        raw = entry.raw;
        name = entry.name;
        return true;
    }

    int NetGame::fetchHostFrame(int most)
    {
        fetch_.frame(online() ? kOnlineAnswerFrames : NetSentLately::kFrames);
        // (Online, each sending at the pace the way there is found to take:
        // in the DSi's memory. A DS sends no maps, and keeps the fixed one.)
        FetchPace *const paces = online() && isDSiMode() ? fetchPaces : nullptr;
        const std::uint32_t now = Global::vblanks();
        if (paces != nullptr)
            fetch_.pace(paces, now);
        // Let go of what nobody wants any more.
        for (int k = 0; k < FetchHost::kSending; ++k)
        {
            if (!fetch_.sending[k].on && fetchData_[k] != nullptr)
            {
                std::free(fetchData_[k]);
                fetchData_[k] = nullptr;
            }
            if (!fetch_.sending[k].on)
                fetchBadAt_[k] = 0;
            if (!fetch_.sending[k].on && fetchFile_[k] != nullptr)
            {
                netlog::note(netlog::What::MapSent, fetchTallies[k].pieces * kFetchPiece / 1024,
                             (now - fetchTallies[k].began) / 60, paces != nullptr ? fetchPaces[k].resent : 0);
                std::fclose(fetchFile_[k]);
                fetchFile_[k] = nullptr;
            }
        }
        // Not while a stream is sent. (A demo's, that someone is waiting for;
        // the guests' while a match waits -- the map's archive comes after.)
        if ((phase_ != Phase::Hosting && phase_ != Phase::Playing && phase_ != Phase::Serving) || demoLiveNow_ ||
            (phase_ == Phase::Serving && air_.sending()))
            return 0;
        int who = 0;
        FetchHost::Asked asked;
        while (fetch_.nextAsked(who, asked))
        {
            std::uint8_t *data = nullptr;
            std::uint32_t packed = 0, raw = 0, name = 0;
            fetchWho_ = who;
            // (The map's archive: from its file, as it is wanted -- a DSi's.)
            const bool mapCard = asked.from == FetchFrom::MapCard || asked.from == FetchFrom::SetFile;
            if (asked.from == FetchFrom::SetList && isDSiMode() && match_.rules.demo == 0)
                setMatch();
            // (What the files come to is still being found: it asks again.)
            if (asked.from == FetchFrom::SetList && dlhost::on() && !dlhost::ready())
                continue;
            const bool found = asked.from == FetchFrom::SetFile ? isDSiMode() && setServe(who, asked)
                               : asked.from == FetchFrom::SetList ? isDSiMode() && (raw = packed = dlhost::list(data)) != 0
                               : mapCard ? isDSiMode() && mapServe(who, asked)
                               : asked.from == FetchFrom::MapIndex ? isDSiMode() && mapIndexFind(asked, data, packed, raw, name)
                                                                   : fetchFind(asked, data, packed, raw, name);
            if (!found)
            {
                netSay(match_, netEvent(NetEventType::FetchNone, static_cast<int>(asked.from),
                                        static_cast<std::int16_t>(asked.what & 0xFFFF),
                                        static_cast<std::int16_t>(asked.what >> 16)));
                continue;
            }
            if (mapCard)
                continue;
            const std::uint32_t crc = crc32(data, packed);
            fetch_.begin(who, asked, name, packed, raw, crc, 0);
            for (int k = 0; k < FetchHost::kSending; ++k)
            {
                if (fetch_.sending[k].on && fetch_.sending[k].head.what == asked.what &&
                    fetch_.sending[k].head.from == asked.from && fetchData_[k] == nullptr)
                {
                    fetchData_[k] = data;
                    data = nullptr;
                }
            }
            std::free(data);
        }
        // As the air has room for, after the game's own frame.
        const unsigned present = netlink::clients();
        int clients = 0;
        for (unsigned bits = present; bits != 0; bits &= bits - 1)
            ++clients;
        // (Online, nothing shares the air: as many as the link is found to
        // take -- each is a datagram of its own.)
        // (Serving -- a match waiting for a map -- as fast as the guests' streams.)
        const int pieces = online() ? kOnlineFetchPieces : most >= 0 ? most : clients <= 1 ? 3 : (clients <= 3 ? 2 : 1);
        int sent = 0;
        for (int n = 0; n < pieces; ++n)
        {
            FetchHost::Sending *s = nullptr;
            std::uint32_t index = 0;
            if (!fetch_.next(s, index, paces, now))
                break;
            const int k = static_cast<int>(s - fetch_.sending);
            const std::uint32_t at = index * kFetchPiece;
            FetchHead head = s->head;
            head.index = static_cast<std::uint16_t>(index);
            head.count = s->head.packed - at < kFetchPiece ? static_cast<int>(s->head.packed - at) : kFetchPiece;
            static TWL_BSS std::uint8_t piece[kFetchPiece];
            const std::uint8_t *data = fetchData_[k] != nullptr ? fetchData_[k] + at
                                       : fetchFile_[k] != nullptr && fetchPiece(k, at, piece, head.count) ? piece
                                                                              : nullptr;
            if (data == nullptr)
            {
                // (The card would not give it: tried again, and those waiting
                // for it told if it never does.)
                if (fetchBadAt_[k] == 0)
                    fetchBadAt_[k] = now != 0 ? now : 1;
                else if (now - fetchBadAt_[k] >= kFetchBadVblanks)
                {
                    netlog::note(netlog::What::CardBad, at / 1024);
                    netSay(match_, netEvent(NetEventType::FetchNone, static_cast<int>(head.from),
                                            static_cast<std::int16_t>(head.what & 0xFFFF),
                                            static_cast<std::int16_t>(head.what >> 16)));
                    fetch_.drop(k);
                }
                break;
            }
            fetchBadAt_[k] = 0;
            std::uint8_t bytes[kNetCmdBytes];
            const int size = fetchWrite(head, data, bytes);
            if (size > 0)
            {
                netlink::send(bytes, size);
                ++sent_;
                ++sent;
                ++fetchPiecesSent;
                if (fetchFile_[k] != nullptr)
                    ++fetchTallies[k].pieces;
            }
        }
        return sent;
    }

    void NetGame::fetchHostStop()
    {
        fetch_.stop();
        for (std::uint8_t *&data : fetchData_)
        {
            std::free(data);
            data = nullptr;
        }
        for (std::FILE *&file : fetchFile_)
        {
            if (file != nullptr)
                std::fclose(file);
            file = nullptr;
        }
    }

    /// `count` bytes from `at` of what a map's archive sends as: its head,
    /// then its file. (A file of the demos': no head.)
    HL_TWL_CODE bool NetGame::fetchPiece(int k, std::uint32_t at, std::uint8_t *to, int count)
    {
        std::FILE *file = fetchFile_[k];
        if (file == nullptr)
            return false;
        const std::uint32_t head = fetch_.sending[k].head.from == FetchFrom::SetFile ? 0 : kMapCardHeadBytes;
        int done = 0;
        for (; done < count && at + static_cast<std::uint32_t>(done) < head; ++done)
            to[done] = static_cast<std::uint8_t>(fetchName_[k][at + static_cast<std::uint32_t>(done)]);
        if (done == count)
            return true;
        // From the file through a block of it kept here: a read of the card
        // costs far more than its length, and the pieces go mostly in order.
        // (A piece across the block's end: the next block, and the rest.)
        std::uint32_t from = at + static_cast<std::uint32_t>(done) - head;
        while (done < count)
        {
            MapReadBlock &block = mapReadBlocks[k];
            if (!block.valid || from < block.start || from >= block.start + block.bytes)
            {
                block.valid = false;
                block.start = from - from % sizeof(block.data);
                std::clearerr(file);
                if (std::fseek(file, static_cast<long>(block.start), SEEK_SET) != 0)
                    return false;
                block.bytes = static_cast<std::uint32_t>(std::fread(block.data, 1, sizeof(block.data), file));
                if (block.bytes == 0 || from >= block.start + block.bytes)
                    return false;
                block.valid = true;
            }
            const std::uint32_t inBlock = from - block.start;
            const std::uint32_t take = block.bytes - inBlock < static_cast<std::uint32_t>(count - done)
                                           ? block.bytes - inBlock
                                           : static_cast<std::uint32_t>(count - done);
            std::memcpy(to + done, block.data + inBlock, take);
            done += static_cast<int>(take);
            from += take;
        }
        return true;
    }

    // ------------------------------------------- the host's map, sent (MapShare.hpp)

    /// The host's map's archive, asked for: begun, from its file. False: not
    /// this lobby's map, or not on the card.
    HL_TWL_CODE bool NetGame::mapServe(int who, const FetchHost::Asked &asked)
    {
        const char *name = nullptr;
        for (const std::string &map : maps_)
        {
            if (nameHash(map.c_str()) == asked.what)
                name = map.c_str();
        }
        if ((phase_ != Phase::Serving && phase_ != Phase::Hosting) || !mapKnown_ || asked.what != mapHash_ || name == nullptr)
            return false;
        char path[160];
        static TWL_DATA const char kArchive[] = "%smaps/%s.npac";
        static TWL_DATA const char kRead[] = "rb";
        std::snprintf(path, sizeof(path), kArchive, global.gameDir().c_str(), name);
        std::FILE *file = std::fopen(path, kRead);
        if (file == nullptr)
            return false;
        std::setvbuf(file, nullptr, _IONBF, 0);
        serveFile(who, asked, file, asked.what, mapBytes_, mapCrc_, name);
        return true;
    }

    /// `file` (its owner now this) sent as what `who` asked for; `head`: the
    /// name before it, if one goes.
    HL_TWL_CODE void NetGame::serveFile(int who, const FetchHost::Asked &asked, std::FILE *file, std::uint32_t name,
                                        std::uint32_t bytes, std::uint32_t crc, const char *head)
    {
        fetch_.begin(who, asked, name, bytes, bytes, crc, 0);
        for (int k = 0; k < FetchHost::kSending && file != nullptr; ++k)
        {
            if (fetch_.sending[k].on && fetch_.sending[k].head.what == asked.what && fetch_.sending[k].head.from == asked.from &&
                fetchData_[k] == nullptr && fetchFile_[k] == nullptr)
            {
                fetchFile_[k] = file;
                file = nullptr;
                mapReadBlocks[k].valid = false;
                fetchTallies[k] = {Global::vblanks(), 0};
                netlog::note(netlog::What::MapSends, bytes / 1024);
                if (head != nullptr)
                    mapCardHead(head, reinterpret_cast<std::uint8_t *>(fetchName_[k]));
            }
        }
        if (file != nullptr)
            std::fclose(file);
    }

    /// A file of the demos' (DlHost.hpp), asked for: begun. False: no such.
    HL_TWL_CODE bool NetGame::setServe(int who, const FetchHost::Asked &asked)
    {
        const DlOffered *offered = nullptr;
        std::FILE *file = dlhost::file(asked.what, offered);
        if (file == nullptr)
            return false;
        serveFile(who, asked, file, asked.what, offered->bytes, offered->crc, nullptr);
        return true;
    }

    /// The lobby's map offered to the consoles sent the game, for their SD
    /// cards, with what every map shares: again, when it is another.
    HL_TWL_CODE void NetGame::setMatch()
    {
        static TWL_DATA const char kMap[] = "maps/%s.npac";
        const std::uint32_t hash = match_.rules.mapHash;
        if ((phase_ != Phase::Hosting && phase_ != Phase::Serving) || (dlhost::on() && setMap_ == hash) || !dlhost::begin())
            return;
        setMap_ = hash;
        for (const std::string &map : maps_)
        {
            char path[kDlPathMost];
            if (nameHash(map.c_str()) != hash || std::snprintf(path, sizeof(path), kMap, map.c_str()) >= kDlPathMost)
                continue;
            dlhost::add(kDlMatch, path);
#if HLDS_WITH(DECAY)
            // (And its music, if this card has it.)
            if (const int track = decay::missionTrack(map.c_str()))
            {
                char name[16];
                musicFileName(track, name, sizeof(name));
                std::snprintf(path, sizeof(path), "music/%s", name);
                dlhost::add(kDlMatch, path);
            }
#endif
        }
    }

    /// The four bytes of `c`'s address its progress, and its keys, are kept
    /// by: as the radio heard it. 0: not known.
    std::uint32_t NetGame::consoleId(int c)
    {
        std::uint8_t mac[6];
        return netlink::clientAddress(c, mac) ? mac[2] | mac[3] << 8 | mac[4] << 16 | static_cast<std::uint32_t>(mac[5]) << 24 : 0;
    }

    /// A console asks for its files' keys: said to it, by its address.
    HL_TWL_CODE void NetGame::keysAsked(int from, const std::uint8_t *bytes, int size)
    {
        std::uint8_t contents = 0;
        if (from < 1 || from >= kNetPlayers || !dlAskRead(bytes, size, contents))
            return;
        std::uint8_t frame[kNetCmdBytes];
        const int length = dlhost::keys(consoleId(from), contents, frame, sizeof(frame));
        if (length > 0)
            netlink::send(frame, length);
    }

    /// The host's map's index, asked for: its name, then the archive up to
    /// its members' data.
    HL_TWL_CODE bool NetGame::mapIndexFind(const FetchHost::Asked &asked, std::uint8_t *&data, std::uint32_t &packed,
                                           std::uint32_t &raw, std::uint32_t &name)
    {
        const char *map = nullptr;
        for (const std::string &one : maps_)
        {
            if (nameHash(one.c_str()) == asked.what)
                map = one.c_str();
        }
        if ((phase_ != Phase::Serving && phase_ != Phase::Hosting) || !mapKnown_ || asked.what != mapHash_ || map == nullptr ||
            !mapshare::indexFor(mapHash_))
            return false;
        constexpr std::uint32_t kMost = 64 * 1024;
        data = static_cast<std::uint8_t *>(std::malloc(kMost));
        const std::uint32_t bytes = data != nullptr ? mapshare::indexBlob(data, kMost, map) : 0;
        if (bytes == 0)
        {
            std::free(data);
            data = nullptr;
            return false;
        }
        packed = raw = bytes;
        name = asked.what;
        return true;
    }

    /// A client's word of a map's archive coming (kNetFrameFetchHave).
    HL_TWL_CODE void NetGame::mapHaveHeard(int from, const std::uint8_t *bytes, int size)
    {
        std::uint8_t id = 0;
        std::uint32_t base = 0;
        std::uint64_t bits = 0;
        std::uint32_t more[kFetchMoreWords];
        bool far = false;
        if (!fetchHaveRead(bytes, size, id, base, bits, more, &far))
            return;
        fetch_.have(from, id, base, bits);
        if (online())
            fetch_.paceHave(fetchPaces, from, id, base, far ? more : nullptr, Global::vblanks());
    }

    /// ... and a client's, in place of the game's frame (0: none yet).
    HL_TWL_CODE int NetGame::mapHaveReply(std::uint8_t *reply)
    {
        if (!taking_.known)
            return 0;
        if (!online())
            return fetchHaveWrite(taking_.id, taking_.base, taking_.have, reply);
        // (Online, of more: a long way holds more pieces than 64. And said
        // every frame, so that no event need say it too: fetchTick.)
        std::uint32_t more[kFetchMoreWords];
        mapBuild_.have(taking_.base, taking_.have, more);
        takingSaidAt_ = Global::vblanks();
        return fetchHaveWrite(taking_.id, taking_.base, taking_.have, reply, kNetReplyBytes, more);
    }

    HL_TWL_CODE void NetGame::mapHeard(const NetEvent &event)
    {
        if (event.type == NetEventType::MapHave && isHost() && match_.rules.demo != 0)
        {
            // (Of its copy of the demos' files.)
            dlhost::heard(event.from, event.a, event.v[0]);
            return;
        }
        if (event.type == NetEventType::MapHave && isHost() && event.from > 0 && event.from < kNetPlayers)
        {
            // (Sent the game: whether its maps go to its SD card.)
            const unsigned bit = 1u << event.from;
            if (event.a == kMapHaveYes || event.a == kMapHaveGetting)
                cardTakers_ |= bit & guests_;
            else
                cardTakers_ &= ~bit;
            // (Of the map the lobby is for, not one before it.)
            if ((static_cast<std::uint16_t>(event.v[1]) | static_cast<std::uint32_t>(static_cast<std::uint16_t>(event.v[2])) << 16) ==
                mapHash_)
            {
                mapHave_[event.from] = event.a;
                mapPermille_[event.from] = static_cast<std::uint16_t>(event.v[0]);
                mapHeardAt_[event.from] = Global::vblanks();
            }
            return;
        }
        if (event.type == NetEventType::MapSum && !isHost())
        {
            // (Heard whenever; seen to in the lobby: mapClientFrame.)
            for (int k = 0; k < 3; ++k)
                mapOffer_[k] = static_cast<std::uint16_t>(event.v[2 * k]) |
                               static_cast<std::uint32_t>(static_cast<std::uint16_t>(event.v[2 * k + 1])) << 16;
            mapOfferNew_ = true;
        }
    }

    /// A match begins on the map of `hash`: as the host said it was, the
    /// card's own or one it sent (played from where it was put) -- in
    /// pendingMap_. 0: the host said nothing of it; 1: there; 2: not had;
    /// 3: not had, for want of room.
    HL_TWL_CODE int NetGame::mapForStart(std::uint32_t hash)
    {
        if (!mapKnown_ || mapHash_ != hash)
            return 0;
        // (Still finding out, or still to be sent: when it has it.)
        if (mapStage_ != MapStage::None)
            return 4;
        if (mapSays_ != kMapHaveYes || mapName_[0] == 0)
            return mapSays_ == kMapHaveNoRoom ? 3 : 2;
        pendingMap_ = mapName_;
        if (mapSent_)
        {
            char path[160];
            mapshare::receivedPath(path, sizeof(path), mapName_, mapCrc_);
            global.setMapFile(mapName_, path);
        }
        return 1;
    }

    HL_TWL_CODE void NetGame::mapHostFrame()
    {
        if (solo())
            return; // (nobody to send it to)
        const std::uint32_t now = Global::vblanks();
        // (The guests' copies of it: once one has asked.)
        if (match_.rules.demo == 0 && dlhost::on())
        {
            setMatch();
            dlhost::frame();
        }
        // The lobby's map: what it comes to, found once, then said.
        const std::uint32_t hash = match_.rules.demo == 0 ? match_.rules.mapHash : 0;
        if (hash != mapHash_)
        {
            mapSum_.stop();
            mapHash_ = hash;
            mapKnown_ = false;
            mapSaidTo_ = 0;
            for (int c = 0; c < kNetPlayers; ++c)
            {
                mapHave_[c] = kMapUnheard;
                mapPermille_[c] = 0;
                mapHeardAt_[c] = now;
            }
            for (const std::string &map : maps_)
            {
                if (hash == 0 || nameHash(map.c_str()) != hash)
                    continue;
                const std::string path = global.gameDir() + "maps/" + map + ".npac";
                const std::uint32_t bytes = mapshare::fileBytes(path.c_str());
                std::uint32_t crc = 0;
                // (Known already, with what each member comes to -- what its
                // index is sent with: else read again.)
                if (bytes != 0 && mapshare::knownSum(hash, bytes, crc) && mapshare::indexFor(hash))
                {
                    mapCrc_ = crc;
                    mapBytes_ = bytes + kMapCardHeadBytes;
                    mapKnown_ = true;
                }
                else if (bytes != 0)
                    mapSum_.begin(path.c_str(), map.c_str(), hash);
            }
        }
        if (mapSum_.busy() && mapSum_.step() && mapSum_.good)
        {
            mapCrc_ = mapSum_.crc;
            mapBytes_ = mapSum_.bytes;
            mapKnown_ = true;
            mapshare::rememberSum(mapHash_, mapBytes_ - kMapCardHeadBytes, mapCrc_);
        }
        if (!mapKnown_)
            return;
        // Said to whoever has not heard it -- of those in the match's own
        // account (clientsWere_: netHostJoin'd), not the link's: online, the
        // relay's word of a newcomer can come in the middle of a frame, and
        // an event said before its stream begins is never seen by it. And
        // again every two seconds, whatever: one lost costs a transfer, a
        // repeat nothing (mapOffered knows it). (Those sent the game have no
        // card: it is nothing to them.)
        const unsigned here = clientsWere_;
        mapSaidTo_ &= here;
        if ((here & ~mapSaidTo_) != 0 || (here != 0 && now - mapSumAt_ >= 120))
        {
            mapSumAt_ = now;
            netSay(match_, netEvent(NetEventType::MapSum, 0, static_cast<std::int16_t>(mapHash_ & 0xFFFF),
                                    static_cast<std::int16_t>(mapHash_ >> 16), static_cast<std::int16_t>(mapCrc_ & 0xFFFF),
                                    static_cast<std::int16_t>(mapCrc_ >> 16), static_cast<std::int16_t>(mapBytes_ & 0xFFFF),
                                    static_cast<std::int16_t>(mapBytes_ >> 16)));
            mapSaidTo_ = here;
        }
    }

    HL_TWL_CODE void NetGame::mapSay(std::uint8_t state)
    {
        mapSays_ = state;
        mapSaidAt_ = Global::vblanks();
        // (How far: of what comes from the host.)
        const int permille = state == kMapHaveGetting && mapStage_ == MapStage::Getting ? mapBuild_.percent() * 10 : 0;
        netSay(match_, netEvent(NetEventType::MapHave, state, static_cast<std::int16_t>(permille),
                                static_cast<std::int16_t>(mapHash_ & 0xFFFF), static_cast<std::int16_t>(mapHash_ >> 16)));
    }

    HL_TWL_CODE void NetGame::mapForget()
    {
        mapSum_.stop();
        if (takingOn_ && (taking_.from == FetchFrom::MapCard || taking_.from == FetchFrom::MapIndex))
            fetchDrop();
        mapBuild_.stop();
        mapWhole_ = false;
        mapStage_ = MapStage::None;
        mapHash_ = mapCrc_ = mapBytes_ = 0;
        mapKnown_ = false;
        mapSaidTo_ = 0;
        mapSays_ = kMapHaveYes;
        mapName_[0] = 0;
        mapSent_ = false;
        mapTries_ = 0;
        mapStartWait_ = false;
    }

    HL_TWL_CODE void NetGame::mapOffered(std::uint32_t hash, std::uint32_t crc, std::uint32_t bytes)
    {
        // (Said again for someone who came since: as it was.)
        if (mapKnown_ && hash == mapHash_ && crc == mapCrc_ && bytes == mapBytes_)
            return;
        mapForget();
        mapHash_ = hash;
        mapCrc_ = crc;
        mapBytes_ = bytes;
        mapKnown_ = true;
        // Sent before: that one.
        if (mapshare::received(hash, crc, mapName_))
        {
            mapSent_ = true;
            mapSay(kMapHaveYes);
            return;
        }
        mapName_[0] = 0;
        // The card's own, if it is the host's: what it comes to, to be sure.
        for (const std::string &map : maps_)
        {
            if (nameHash(map.c_str()) != hash || map.size() >= sizeof(mapName_))
                continue;
            const std::string path = global.gameDir() + "maps/" + map + ".npac";
            const std::uint32_t own = mapshare::fileBytes(path.c_str());
            if (own == 0 || own + kMapCardHeadBytes != bytes)
                break; // (another length: another map)
            std::snprintf(mapName_, sizeof(mapName_), "%s", map.c_str());
            std::uint32_t known = 0;
            if (mapshare::knownSum(hash, own, known))
            {
                if (known == crc)
                {
                    mapSay(kMapHaveYes);
                    return;
                }
                break;
            }
            if (mapSum_.begin(path.c_str(), map.c_str()))
            {
                mapStage_ = MapStage::Own;
                mapSay(kMapHaveChecking);
                return;
            }
            break;
        }
        mapName_[0] = 0;
        // Else, sent when the match begins.
        mapNeed();
    }

    HL_TWL_CODE void NetGame::mapClientFrame()
    {
        if (mapOfferNew_ && !starting_)
        {
            mapOfferNew_ = false;
            mapOffered(mapOffer_[0], mapOffer_[1], mapOffer_[2]);
        }
        // Its own, found to be the host's or not.
        if (mapStage_ == MapStage::Own && mapSum_.step())
        {
            const bool same = mapSum_.good && mapSum_.crc == mapCrc_ && mapSum_.bytes == mapBytes_;
            if (mapSum_.good)
                mapshare::rememberSum(mapHash_, mapSum_.bytes - kMapCardHeadBytes, mapSum_.crc);
            mapStage_ = MapStage::None;
            if (same)
                mapSay(kMapHaveYes);
            else
            {
                // (Another version of it: the host's is sent when the match
                // begins, and kept apart.)
                mapName_[0] = 0;
                mapNeed();
            }
        }
        // What this card has of it, found and copied; then the rest asked for.
        if (mapStage_ == MapStage::Build)
        {
            const MapBuild::Stage build = mapBuild_.step();
            if (build == MapBuild::Stage::Failed)
            {
                mapBuild_.stop();
                mapStage_ = MapStage::None;
                mapSay(kMapHaveNoRoom);
            }
            else if (build == MapBuild::Stage::Fetching && !takingOn_)
            {
                if (mapBuild_.complete())
                    mapCheck();
                else
                {
                    fetchAsk(FetchFrom::MapCard, mapHash_);
                    mapStage_ = MapStage::Getting;
                    mapGotAt_ = Global::vblanks();
                    netlog::note(netlog::What::MapComes, mapBuild_.toCome() / 1024);
                }
            }
        }
        // All of it here, and what it comes to found: kept -- or, wrong, all
        // of it from the host (what was copied may have been another version).
        if (mapStage_ == MapStage::Check && mapSum_.step())
        {
            const bool same = mapSum_.good && mapSum_.crc == mapCrc_ && mapSum_.bytes == mapBytes_;
            mapStage_ = MapStage::None;
            if (same && mapshare::keep(mapName_, mapCrc_))
            {
                mapSent_ = true;
                mapSay(kMapHaveYes);
            }
            else
            {
                mapBuild_.stop();
                mapName_[0] = 0;
                if (!mapWhole_)
                {
                    mapWhole_ = true;
                    mapNeed();
                }
                else if (++mapTries_ < 3)
                    mapNeed();
                else
                    mapSay(kMapHaveCannot);
            }
        }
        // The match begun, waiting for this: on with it, or out.
        if (mapStartWait_ && starting_ && mapStage_ == MapStage::None)
        {
            mapStartWait_ = false;
            const int said = mapForStart(mapHash_);
            if (said == 1)
                startPending_ = true;
            else if (said == 2 || said == 3)
            {
                match_.passedCount = 0;
                leave();
                ended_ = said == 3 ? kMapNoRoom : kMapCannot;
                return;
            }
        }
        // (What it says, again now and then -- every second until it has it,
        // every two once it has: the host may have missed it in a change of
        // map, or (online) before this console was in its account.)
        if (mapKnown_ && mapStage_ != MapStage::Getting &&
            Global::vblanks() - mapSaidAt_ >= (mapSays_ == kMapHaveYes ? 120u : 60u))
            mapSay(mapSays_);
    }

    /// The host's map is not on this card as the host has it: sent when the
    /// match begins, if there is room for it.
    HL_TWL_CODE void NetGame::mapNeed()
    {
        if (!mapshare::room(mapBytes_))
        {
            mapStage_ = MapStage::None;
            mapSay(kMapHaveNoRoom);
            return;
        }
        mapStage_ = MapStage::Want;
        mapSay(kMapHaveGetting);
    }

    /// The host, a match begun: how many consoles with cards are still being
    /// sent its map (or not yet heard from of it), and how far the slowest is.
    HL_TWL_CODE bool NetGame::mapWaiting(int &consoles, int &percent) const
    {
        consoles = 0;
        percent = 100;
        if (match_.rules.demo != 0 || mapHash_ == 0)
            return false;
        const unsigned here = netlink::clients() & ~(guests_ & ~cardGuests_);
        const std::uint32_t now = Global::vblanks();
        for (int c = 1; c < kNetPlayers; ++c)
        {
            if (!((here >> c) & 1) || now - mapHeardAt_[c] >= (online() ? kMapQuietOnline : kMapQuietVblanks))
                continue;
            const std::uint8_t has = mapHave_[c];
            if (!mapKnown_ || has == kMapHaveGetting || has == kMapHaveChecking || has == kMapUnheard)
            {
                ++consoles;
                const int at = has == kMapHaveGetting ? mapPermille_[c] / 10 : 0;
                percent = at < percent ? at : percent;
            }
        }
        return consoles > 0;
    }

    HL_TWL_CODE void NetGame::mapFetchFrame(const FetchHead &head)
    {
        if (mapStage_ != MapStage::Getting)
            return;
        if (taking_.needsRoom(head))
        {
            // (Of another map than the one said: not this.)
            if (head.packed != mapBytes_ || head.crc != mapCrc_)
                return;
            taking_.begin(head);
        }
        if (head.id != taking_.id)
            return;
        // Where it goes; then what the host is told it has (what was copied,
        // and what has come).
        if (!mapBuild_.piece(head.index, head.data, head.count))
        {
            fetchDrop();
            mapBuild_.stop();
            mapStage_ = MapStage::None;
            mapSay(kMapHaveNoRoom);
            return;
        }
        mapBuild_.have(taking_.base, taking_.have);
        if (!mapBuild_.complete())
            return;
        fetchSayHave();
        takingOn_ = false;
        netlog::note(netlog::What::MapCame, mapBuild_.come() / 1024, (Global::vblanks() - mapGotAt_) / 60, mapBuild_.writingMs());
        mapCheck();
    }

    /// The match begun: its index asked for (what of it this card has is
    /// copied, the rest sent) -- or, what was copied having been found
    /// wrong, all of it.
    HL_TWL_CODE void NetGame::mapAsk()
    {
        if (!mapWhole_)
        {
            fetchAsk(FetchFrom::MapIndex, mapHash_);
            mapStage_ = MapStage::Index;
            return;
        }
        if (!mapBuild_.beginWhole(mapBytes_))
        {
            mapStage_ = MapStage::None;
            mapSay(kMapHaveCannot);
            return;
        }
        mapStage_ = MapStage::Build;
    }

    HL_TWL_CODE void NetGame::mapIndexCame(std::uint8_t *data, std::uint32_t bytes)
    {
        if (mapStage_ != MapStage::Index)
            return;
        char name[kMapCardHeadBytes];
        if (!mapCardName(data, name) || nameHash(name) != mapHash_ || !mapBuild_.begin(data, bytes, mapBytes_))
        {
            // (Not an archive to be read: all of it sent, as it is.)
            mapWhole_ = true;
            mapAsk();
            return;
        }
        mapStage_ = MapStage::Build;
    }

    /// All of it here: closed, and what it comes to found.
    HL_TWL_CODE void NetGame::mapCheck()
    {
        char part[160];
        mapshare::partPath(part, sizeof(part));
        if (!mapBuild_.close() || !mapBuild_.name(mapName_) || nameHash(mapName_) != mapHash_ || !mapSum_.begin(part, mapName_))
        {
            mapBuild_.stop();
            mapName_[0] = 0;
            mapStage_ = MapStage::None;
            mapSay(kMapHaveCannot);
            return;
        }
        mapStage_ = MapStage::Check;
        mapSay(kMapHaveChecking);
    }

    HL_TWL_CODE bool NetGame::mapReceivingTwl(int &percent, char *step, char *note) const
    {
        if (!mapStartWait_ || !starting_ || mapStage_ == MapStage::None)
            return false;
        static TWL_DATA const char kAsking[] = "Asking the host for its map", kOwn[] = "Checking this card's map",
                                   kFinding[] = "Looking for %s on this card", kCopying[] = "Copying %s from this card",
                                   kReceiving[] = "Receiving %s", kChecking[] = "Checking %s", kFrom[] = "%lu KB from the host",
                                   kFromRate[] = "%lu KB from the host, %d KB a second", kHosts[] = "the host's map";
        char name[kMapCardHeadBytes];
        const char *named = mapBuild_.name(name) ? name : kHosts;
        percent = 0;
        note[0] = 0;
        const MapBuild::Stage build = mapBuild_.stage();
        if (mapStage_ == MapStage::Own)
            std::snprintf(step, 64, kOwn);
        else if (mapStage_ == MapStage::Want || mapStage_ == MapStage::Index)
            std::snprintf(step, 64, kAsking);
        else if (mapStage_ == MapStage::Check)
        {
            std::snprintf(step, 64, kChecking, named);
            percent = mapBytes_ == 0 ? 0 : static_cast<int>(static_cast<std::uint64_t>(mapSum_.bytes) * 100u / mapBytes_);
        }
        else if (mapStage_ == MapStage::Build && build == MapBuild::Stage::Finding)
        {
            std::snprintf(step, 64, kFinding, named);
            percent = mapBuild_.percent();
        }
        else if (mapStage_ == MapStage::Build && build == MapBuild::Stage::Copying)
        {
            std::snprintf(step, 64, kCopying, named);
            percent = mapBuild_.percent();
        }
        else
        {
            std::snprintf(step, 64, kReceiving, named);
            percent = mapBuild_.percent();
        }
        // What comes from the host, and how fast.
        if (mapStage_ == MapStage::Getting || (mapStage_ == MapStage::Build && build != MapBuild::Stage::Finding))
        {
            const unsigned long kb = (mapBuild_.toCome() + 1023) / 1024;
            const std::uint32_t frames = Global::vblanks() - mapGotAt_;
            const int rate = mapStage_ == MapStage::Getting && frames >= 60
                                 ? static_cast<int>(static_cast<std::uint64_t>(mapBuild_.come()) * 60u / 1024u / frames)
                                 : 0;
            if (rate > 0)
                std::snprintf(note, 64, kFromRate, kb, rate);
            else
                std::snprintf(note, 64, kFrom, kb);
        }
        return true;
    }

    HL_TWL_CODE int NetGame::chat(const char *text)
    {
        match_.chatLog = &chatLogTwl;
        const std::uint32_t now = Global::vblanks();
        if (chatSaidAt_ != 0 && now - chatSaidAt_ < 120)
            return 1;
        if (!netSayChat(match_, text))
            return 2;
        chatSaidAt_ = now == 0 ? 1 : now;
        return 0;
    }

    HL_TWL_CODE int NetGame::chatLines(char *out, int room, int most, std::uint32_t &stamp) const
    {
        out[0] = 0;
        stamp = 0;
        const NetChatLog *log = match_.chatLog;
        if (log == nullptr)
            return 0;
        stamp = log->stamp;
        const int had = log->stamp < static_cast<std::uint32_t>(NetChatLog::kLines) ? static_cast<int>(log->stamp)
                                                                                     : NetChatLog::kLines;
        const int count = most < had ? most : had;
        int used = 0;
        for (int k = count; k > 0; --k)
        {
            const NetChatLine &line = log->lines[(log->next + NetChatLog::kLines - k) % NetChatLog::kLines];
            const char *name = line.who < kNetPlayers && match_.names[line.who][0] != 0 ? match_.names[line.who]
                               : line.who == match_.me                                   ? match_.myName
                                                                                         : "Someone";
            static TWL_DATA const char kLine[] = "%s%.11s: %s", kBreak[] = "\n", kNone[] = "";
            const int wrote = std::snprintf(out + used, static_cast<std::size_t>(room - used), kLine, used > 0 ? kBreak : kNone,
                                            name, line.text);
            if (wrote < 0 || used + wrote >= room)
                break;
            used += wrote;
        }
        return count;
    }

    bool NetGame::mapLine(char *line, int room) const
    {
        return isDSiMode() && mapLineTwl(line, room);
    }

    bool NetGame::mapReceiving(int &percent, char *step, char *note) const
    {
        return isDSiMode() && mapReceivingTwl(percent, step, note);
    }

    HL_TWL_CODE bool NetGame::mapLineTwl(char *line, int room) const
    {
        // (A client's: the host says what it is sending on its STARTING page.)
        if (phase_ != Phase::Lobby || !mapKnown_ || mapSays_ == kMapHaveYes)
            return false;
        if (mapSays_ == kMapHaveNoRoom)
            std::snprintf(line, static_cast<std::size_t>(room), kMapText, kMapNoRoom);
        else if (mapSays_ == kMapHaveCannot)
            std::snprintf(line, static_cast<std::size_t>(room), kMapText, kMapCannot);
        else if (mapStage_ == MapStage::Getting)
            std::snprintf(line, static_cast<std::size_t>(room), kMapGetting, mapBuild_.percent());
        else if (mapStage_ == MapStage::Index || mapStage_ == MapStage::Build || (mapStage_ == MapStage::Want && starting_))
            std::snprintf(line, static_cast<std::size_t>(room), kMapText, kMapAsking);
        else if (mapStage_ == MapStage::Want)
            std::snprintf(line, static_cast<std::size_t>(room), kMapText, kMapLater);
        else
            std::snprintf(line, static_cast<std::size_t>(room), kMapText, kMapChecking);
        return true;
    }
#endif

    bool NetGame::join(int index)
    {
        // (What its beacon says of its map, kept for the lobby's card.)
        lobbyMap_.clear();
        {
            std::uint8_t bytes[16];
            int size = 0, rssi = 0;
            NetRoomInfo room;
            if (phase_ == Phase::Scanning && netlink::hostRoomAt(index, bytes, size, rssi) && netRoomRead(bytes, size, room))
            {
                for (const std::string &map : maps_)
                {
                    if (room.mapHash != 0 && nameHash(map.c_str()) == room.mapHash)
                        lobbyMap_ = map;
                }
            }
        }
        char name[kNetTextBytes];
        std::snprintf(name, sizeof(name), "%s", settings.playerName());
#ifndef HLDS_CHILD
        // (Online, the host is asked: by this name.)
        if (online())
            netrelay::setName(name);
#endif
        if (phase_ != Phase::Scanning || !netlink::join(index))
            return false;
        if (!takeLinks())
        {
            netlink::powerDown();
            return false;
        }
        netBegin(match_, *links_, NetMatch::Role::Client, tokenOfThisConsole(), name);
        sayProfile();
#if HLDS_WITH(DECAY)
        {
            const std::uint32_t key = missionKeyRead();
            netSay(match_, netEvent(NetEventType::CoopKey, 0, static_cast<std::int16_t>(key & 0xFFFF), static_cast<std::int16_t>(key >> 16)));
        }
#endif
        profilesSeen_ = 0;
        phase_ = Phase::Joining;
        lostFrames_ = 0;
        joinFrames_ = 0;
        netlog::note(netlog::What::Joining);
        return true;
    }

    bool NetGame::joinStarter()
    {
        // What the loader that started this program left: who sent it.
        std::uint8_t address[6];
        // (Said by the host itself where its word got here; else the loader's.)
        NetDlParam param;
#ifdef HLDS_CHILD
        if (guest::bootParam(param))
            std::memcpy(address, param.host, sizeof(address));
        else
#endif
            std::memcpy(address, reinterpret_cast<const void *>(0x027FFC46), sizeof(address));
        if (!netlink::joinDirect(address, phase_ == Phase::Joining))
            return false;
        if (phase_ != Phase::Joining)
        {
            char name[kNetTextBytes];
            std::snprintf(name, sizeof(name), "%s", settings.playerName());
            if (!takeLinks())
                return false;
            netBegin(match_, *links_, NetMatch::Role::Client, tokenOfThisConsole(), name);
            sayProfile();
            profilesSeen_ = 0;
        }
        phase_ = Phase::Joining;
        lostFrames_ = 0;
        joinFrames_ = 0;
        return true;
    }

    void NetGame::leave()
    {
        silentSince_ = silentLooked_ = Global::vblanks();
        if (phase_ == Phase::Off)
            return;
        // A goodbye, said a few times over: there is no waiting to hear
        // that it arrived.
        if (netPlaced(match_) && (phase_ == Phase::Hosting || phase_ == Phase::Serving || phase_ == Phase::Lobby ||
                                  phase_ == Phase::Playing))
        {
            netSay(match_, netEvent(NetEventType::Bye));
            for (int n = 0; n < 8; ++n)
            {
                send(true);
                Global::waitVBlank();
            }
        }
        netlink::powerDown();
        effectDraw.dropSprays();
        // (A vote left part-way: its pictures and the screen's tint go.)
        voteLetGo();
        hldata::renew(match_);
        dropLinks();
        phase_ = Phase::Off;
        startPending_ = false;
        starting_ = goAsked_ = cancelled_ = false;
        forgetGuest();
#ifndef HLDS_CHILD
        airEnd();
        guests_ = 0;
        demoStop();
        if (isDSiMode())
            dlhost::end();
#else
        guest::demoEnd();
        demoKnown_ = -1;
        demoChoice_ = 0;
        alone_ = false;
        if (global.guestCard)
            files::setForget();
#ifdef HLDS_CHILD
        demoSlots_[0] = demoSlots_[1] = demoSlots_[2] = 0;
#endif
#endif
#ifndef HLDS_CHILD
        netlog::note(netlog::What::Left);
        netlog::save();
#endif
    }

    void NetGame::forgetGuest()
    {
        forMapLoad();
        pictureNext_ = 0;
#ifdef HLDS_CHILD
        if (global.guestCard)
            files::matchEnd();
#else
        fetchHostStop();
        cardGuests_ = cardTakers_ = 0;
        // (Out of the game: the host's map, and where a map sent was played from.)
        if (isDSiMode())
            mapForget();
        mapOfferNew_ = false;
        global.clearMapFile();
#endif
        for (std::uint32_t &at : kickAt_)
            at = 0;
#ifndef HLDS_CHILD
        away_ = sentAway_ = 0;
        lateMask_ = lateSent_ = lateReady_ = lateOut_ = 0;
        for (std::uint8_t &stage : backStage_)
            stage = 0;
#endif
#if HLDS_COMES_BACK
        cameBack_ = false;
        seeking_ = false; // (lostLink's says otherwise after)
#endif
#ifdef HLDS_CHILD
        airPending_ = false;
        airReplySize_ = 0;
        guest::forgetTaken();
#endif
    }

#ifndef HLDS_CHILD
    void NetGame::idleCheck()
    {
        const std::uint32_t now = Global::vblanks();
        const std::uint32_t most = static_cast<std::uint32_t>(settings.hostIdleMinutes) * 60 * 60;
        // (Counted only in a match, for a player whose map is loaded: not
        // in the lobby, nor while the scores are shown, nor while it loads.)
        const bool counting = most != 0 && phase_ == Phase::Playing && match_.playing && !match_.over && !match_.isCoop();
        for (int c = 1; c < kNetPlayers; ++c)
        {
            const bool in = counting && ((ready_ >> c) & 1) && netPlays(match_, c);
            if (idle_[c].step(match_.host().players[c], in, now, most) && kickAt_[c] == 0)
            {
                // (As a late one: not banned -- it may come back.)
                match_.host().out.add(netEvent(NetEventType::Bye, c, kNetRefuseIdle));
                kickAt_[c] = now + 60;
            }
        }
    }
#endif

#ifndef HLDS_CHILD
    void NetGame::holdPlace(int c)
    {
        const unsigned bit = 1u << c;
        away_ |= bit;
        awayConsole_[c] = match_.host().clients[c].console;
#if HLDS_WITH(DECAY)
        // (A mission stands still until they are back, whoever else comes.)
        if (match_.isCoop())
        {
            coop_->hold.waiting = true;
            knockAt_ = againAt_ = 0;
        }
#endif
        // (Its body leaves the world; its name and its score stay.)
        netHostLeave(match_.host(), c);
        if (match_.noticeCount < NetMatch::kMostNotices)
        {
            match_.notices[match_.noticeCount].type = NetEventType::Bye;
            match_.notices[match_.noticeCount].who = static_cast<std::uint8_t>(c);
            match_.notices[match_.noticeCount++].other = 1; // (lost, not gone)
        }
        // (So that it can come back.)
        doorSet();
    }

    /// The host: consoles let link to this one during a match or not -- one
    /// whose place is kept, always; anyone, if they are to be asked about --
    /// and the room's card says so.
    void NetGame::doorSet()
    {
        const bool open = matchOn() && settings.hostJoin == kHostJoinAsk && match_.rules.demo == 0 && !match_.isCoop();
        // (First: the card made below says whether anyone may come, and the
        // radio does not look at it again.)
        if (matchOn())
            netlink::admit(open || away_ != 0);
        if (open != match_.doorOpen)
        {
            match_.doorOpen = open;
            sayCard();
        }
    }

    // (Small rather than fast, to the end of hostLinks: a few tests a frame.)
#pragma GCC push_options
#pragma GCC optimize("Os")
    /// The host: who is at the door (NetMatch::strangers), looked at every frame.
    void NetGame::doorFrame()
    {
        const std::uint32_t now = Global::vblanks();
        for (int c = 1; c < kNetPlayers; ++c)
        {
            const unsigned bit = 1u << c;
            // (One sent the game, still taking its letters and its pictures:
            // asked about once it says what room it has.)
            if (!(match_.strangers & bit) || !(match_.knocking & bit) ||
                ((guests_ & bit) && matchOn() && match_.doorOpen && (rooms_[c] == 0 || match_.host().clients[c].waitless)))
            {
                doorTicket_[c] = 0;
                continue;
            }
            if (doorTicket_[c] == 0)
            {
                doorTicket_[c] = kDoorTickets | (++doorCount_ & 0xFFFF) << 3 | c;
                doorAt_[c] = now;
            }
            if (matchOn() && !match_.doorOpen)
                turnAway(c, kNetRefuseMatchOn);
            else if (matchOn() && (guests_ & bit) && !guestFits(c))
                turnAway(c, kNetRefuseNoRoom);
            else if (doorFull_ & bit)
                turnAway(c, kNetRefuseFull);
            // (The match over meanwhile: in, to play the next. Online, the
            // host has been asked already, before the relay let it link.)
            else if (!matchOn() || online())
                letIn(c);
            else if (now - doorAt_[c] >= kDoorVblanks)
                turnAway(c, kNetRefuseNo);
        }
        // Said on the screen, once for each who asks.
        int ticket = 0;
        char name[kNetTextBytes];
        if (matchOn() && knock(ticket, name) && ticket != doorSaid_)
        {
            doorSaid_ = ticket;
            std::memcpy(doorName_, name, sizeof(doorName_));
            doorLine_ = true;
        }
        lateIn_ &= match_.watching; // (who has played since is as the rest)
    }

    void NetGame::turnAway(int c, int why)
    {
        match_.knocking = static_cast<std::uint8_t>(match_.knocking & ~(1u << c));
        doorTicket_[c] = 0;
        match_.host().out.add(netEvent(NetEventType::Bye, c, why));
        kickAt_[c] = Global::vblanks() + 90;
    }

    void NetGame::letIn(int c)
    {
        const bool on = matchOn();
        doorTicket_[c] = 0;
        // (The match over: to play, unless as many do as may.)
        netLetIn(match_, c, on || netPlayerCount(match_) >= match_.rules.most);
        lateIn_ |= 1u << c;
        if (on)
            tellMap(c);
    }

    /// The host: a console come into the match under way told its map: it
    /// loads it, and says Ready.
    void NetGame::tellMap(int c)
    {
        backStage_[c] = 1;
        ready_ &= ~(1u << c);
        lateSent_ &= ~(1u << c);
        lateReady_ &= ~(1u << c);
        startAt_[c] = match_.host().out.next();
        match_.host().out.add(netEvent(NetEventType::Start, c, static_cast<std::int16_t>(matchHash_ & 0xFFFF),
                                       static_cast<std::int16_t>(matchHash_ >> 16), match_.fragLimit, match_.minuteLimit,
                                       pendingSkill_,
#if HLDS_WITH(DECAY)
                                       missionSerial_));
#else
                                       0));
#endif
    }

    /// The place held at `from` kept at `to` instead, with whose it is; what
    /// was held at `to`, at `from`.
    void NetGame::moveHeld(int from, int to)
    {
        const unsigned a = (away_ >> from) & 1, b = (away_ >> to) & 1;
        netSwapSeats(match_, from, to);
        std::swap(awayConsole_[from], awayConsole_[to]);
        away_ = (away_ & ~(1u << from | 1u << to)) | b << from | a << to;
    }

    void NetGame::comeBack(int c)
    {
#if HLDS_WITH(DECAY)
        if (match_.isCoop())
        {
            missionKnock(c);
            return;
        }
#endif
        const unsigned bit = 1u << c;
        const std::uint32_t console = match_.host().clients[c].console;
        int held = -1;
        for (int h = 1; h < kNetPlayers; ++h)
        {
            if (((away_ >> h) & 1) && console != 0 && awayConsole_[h] == console)
                held = h;
        }
        if (held < 0)
        {
            // Nobody's place: the host is asked about it, once it has said
            // who it is (doorFrame) -- or it is told a match is on, and the
            // link goes. (A place held under the number the radio gave it
            // goes to a free one: with none, there is no room for it.)
            match_.strangers |= bit;
            match_.knocking = static_cast<std::uint8_t>(match_.knocking & ~bit);
            doorTicket_[c] = 0;
            doorFull_ &= ~bit;
            if (away_ & bit)
            {
                int free = 0;
                for (int f = 1; f < kNetPlayers; ++f)
                    free = f != c && !(((away_ | netlink::clients()) >> f) & 1) ? f : free;
                if (free != 0)
                    moveHeld(c, free);
                else
                    doorFull_ |= bit;
            }
            if (!match_.doorOpen)
                kickAt_[c] = Global::vblanks() + 90;
            return;
        }
        // (The radio may give it another number: its place goes there, and
        // whoever's was held there goes to its old one.)
        if (held != c)
            moveHeld(held, c);
        away_ &= ~bit;
        tellMap(c);
        doorSet();
    }

    void NetGame::releaseHeld()
    {
        for (int c = 1; c < kNetPlayers; ++c)
        {
            if (!((away_ >> c) & 1))
                continue;
            match_.names[c][0] = 0;
            netSeatEmpty(match_, c);
            NetEvent gone;
            gone.type = NetEventType::Roster;
            gone.a = static_cast<std::uint8_t>(c);
            match_.host().out.add(gone);
        }
        away_ = 0;
#if HLDS_WITH(DECAY)
        missionDrop();
        knockAt_ = againAt_ = 0;
#endif
        match_.strangers = 0;
        lateStop();
    }

    /// Everyone told that a player is not heard any more, or is again.
    void NetGame::sayQuiet(int c, bool quiet)
    {
        match_.host().out.add(netEvent(NetEventType::Quiet, c, quiet ? 1 : 0));
        if (match_.noticeCount < NetMatch::kMostNotices)
        {
            NetNotice &notice = match_.notices[match_.noticeCount++];
            notice.type = NetEventType::Quiet;
            notice.who = static_cast<std::uint8_t>(c);
            notice.other = quiet ? 1 : 0;
        }
    }

    void NetGame::hostLinks()
    {
        NetHost &host = match_.host();
        const std::uint32_t now = Global::vblanks();
        // (This console busy a while itself -- a load, the card: nobody could
        // be heard meanwhile.)
        const std::uint32_t away = now - linksLooked_;
        linksLooked_ = now;
        const bool match = matchOn(), wasMatch = linksMatch_;
        linksMatch_ = match;
        // (A lobby with files going to someone has its own limits for them.)
        const bool lobby = phase_ == Phase::Hosting && !match_.playing && !starting_ && match_.rules.demo == 0 &&
                           !air_.sending() && !fetch_.busy() && !dlhost::on();
        const auto letGo = [&](int c)
        {
            host.clients[c].here = false;
            netlink::kick(c);
            kickAgainAt_ = now + 60;
        };
        int lagging = -1;
        std::uint16_t lag = 0;
        const bool again = static_cast<std::int32_t>(now - kickAgainAt_) >= 0;
        for (int c = 1; c < kNetPlayers; ++c)
        {
            NetHost::Client &client = host.clients[c];
            NetQuietWatch &quiet = quiet_[c];
            if (!client.here)
            {
                // (Let go, and the link still there: told again.)
                if (again && ((clientsWere_ >> c) & 1))
                    letGo(c);
                continue;
            }
            // (... nor while this console's own network is being joined again.)
            if (away > 60 || netlink::reconnecting())
                quiet.excuse(now, away);
            if (!match && !lobby)
            {
                // (The match over with one of them out of it: it has missed
                // the end, and what follows.)
                if (wasMatch && quiet.out)
                    letGo(c);
                quiet.reset(now);
                continue;
            }
            if (match != wasMatch)
                quiet.reset(now);
            // (At the door: nobody the others know of.)
            if ((match_.strangers >> c) & 1u)
            {
                if (quiet.step(now, kNetQuietLocal) == NetQuiet::Gone && kickAt_[c] == 0)
                    letGo(c);
                // (Taking the game's pictures, it does not follow the stream.)
                client.waitless = client.waitless || client.heard >= 30;
                continue;
            }
            switch (quiet.step(now, !match                ? (online() ? kNetQuietLobbyOnline : kNetQuietLobby)
                                    : backStage_[c] == 1 ? kNetQuietLoading
                                    : online()           ? kNetQuietOnline
                                    : (guests_ >> c) & 1 ? kNetQuietGuest
                                                         : kNetQuietLocal))
            {
            case NetQuiet::Silent:
                if (match)
                    sayQuiet(c, true);
                break;
            case NetQuiet::Out:
                // (A mission stands still, and nothing of it is passed over.)
                if (match_.isCoop())
                    break;
                // (Its body leaves the world; its name and its score stay.
                // Heard again, it is where it says it is.)
                host.players[c] = NetPlayer();
                host.players[c].flags = kNetHere;
                client.waitless = true;
                break;
            case NetQuiet::Returned:
                if (!match_.isCoop())
                    netCatchUp(match_);
                [[fallthrough]];
            case NetQuiet::Back:
                if (match)
                    sayQuiet(c, false);
                break;
            case NetQuiet::Gone:
                // (By local wireless in a match, and with the game: held.)
                if (kickAt_[c] == 0)
                {
                    letGo(c);
                    continue;
                }
                break;
            default:
                break;
            }
            // One come back, told the map and gone quiet to load it: the stream
            // goes on without it (and takes it up when it is heard again).
            if (backStage_[c] == 1 && !client.waitless && client.heard >= 30 &&
                static_cast<std::int16_t>(client.acked - startAt_[c]) > 0)
                client.waitless = true;
            if (client.waitless)
                continue;
            const std::uint16_t behind = static_cast<std::uint16_t>(host.out.next() - client.acked);
            if (behind > lag)
            {
                lag = behind;
                lagging = c;
            }
        }
        // The stream full for one that has stopped taking it: that one is let
        // go (and held), not everyone's events lost. (Not online, where it
        // could not come back.)
        if (match && !online() && lagging > 0 && host.out.count >= NetOutbox::kMost - 4)
            letGo(lagging);
    }
#pragma GCC pop_options
#endif

#if HLDS_COMES_BACK
    void NetGame::lostLink(const char *why)
    {
        // (A console with the game, its link to the host lost in a match --
        // or lost again while it tries to come back: looked for again, and
        // joined -- to its own place.)
        const bool again = seeking_;
        if ((matchOn() || again) && !isHost() && !online() && (again || match_.names[0][0] != 0))
        {
            if (!again)
                std::memcpy(seekHost_, match_.names[0], sizeof(seekHost_));
            seekHost_[kNetTextBytes - 1] = 0;
            lost("The link to the host was lost: looking for it again.");
            std::snprintf(backSoon_, sizeof(backSoon_), "%s", seekHost_);
            backSoonAt_ = Global::vblanks();
            seeking_ = true;
            return;
        }
        lost(why);
    }
#else
    void NetGame::lostLink(const char *why)
    {
        lost(why);
    }
#endif

    void NetGame::dropLate(int p)
    {
        if (!isHost() || p < 1 || p >= kNetPlayers || !netHere(match_, p) || kickAt_[p] != 0)
            return;
        match_.host().out.add(netEvent(NetEventType::Bye, p, kNetRefuseLate));
        kickAt_[p] = Global::vblanks() + 60;
    }

    void NetGame::kick(int p)
    {
        if (!isHost() || p < 1 || p >= kNetPlayers || !netHere(match_, p) || kickAt_[p] != 0)
            return;
        netBan(match_, p);
        match_.host().out.add(netEvent(NetEventType::Bye, p, kNetRefuseKicked));
        // (A second for it to hear why, then the link.)
        kickAt_[p] = Global::vblanks() + 60;
    }

    void NetGame::abortMatch()
    {
        if (!isHost())
            return;
        NetEvent over = netEvent(NetEventType::End);
        over.v[0] = 1;
        netSay(match_, over);
        netSay(match_, netEvent(NetEventType::Cancel));
        match_.over = true;
        starting_ = goAsked_ = false;
        lobbyAsked_ = true;
    }

    HL_OVL_GATED void NetGame::endMatch()
    {
        if (phase_ != Phase::Playing)
            return;
        HL_MATCH_WORK();
        endMatchBody();
    }

    HL_OVL_CODE(match) void NetGame::endMatchBody()
    {
        netEndMatch(match_);
    }

    void NetGame::toLobbyFromLoad()
    {
        match_.over = false;
        lobbyAsked_ = false;
        phase_ = Phase::Hosting;
        netlink::admit(true);
    }

    void NetGame::sayBackSoon()
    {
        if (!isHost())
            return;
        match_.host().out.add(netEvent(NetEventType::Bye, 0, kNetByeBackSoon));
        for (int n = 0; n < 30; ++n)
        {
            send();
            Global::waitVBlank();
        }
    }

    const char *NetGame::backSoon()
    {
        // (Three minutes is long enough to send the game to anyone.)
        if (backSoon_[0] != 0 && Global::vblanks() - backSoonAt_ > 3 * 60 * 60)
            backSoon_[0] = 0;
        return backSoon_;
    }

    void NetGame::lost(const char *why)
    {
#ifndef HLDS_CHILD
        airEnd();
        guests_ = 0;
#endif
        netlink::powerDown();
        effectDraw.dropSprays();
        voteLetGo();
        hldata::renew(match_);
        dropLinks();
        phase_ = Phase::Off;
        startPending_ = false;
        starting_ = goAsked_ = cancelled_ = false;
        forgetGuest();
        silentSince_ = silentLooked_ = Global::vblanks();
        ended_ = why;
#ifndef HLDS_CHILD
        netlog::note(netlog::What::Ended, 0, 0, 0, why);
        netlog::save();
#endif
    }

#ifndef HLDS_CHILD
    void NetGame::start(const std::string &map, int fragLimit, int minuteLimit, int skill)
    {
        if (phase_ != Phase::Hosting)
            return;
        // Every console told at once, and each loads its map now -- those
        // with the game from their cards, those without it as this one sends
        // it -- and says when it has (Ready). This one loads its own last:
        // it cannot send and load at once. (Nobody new meanwhile.)
        // (The rules as they are now, before the start: in that order on
        // every console.)
        sayRules();
        if (HLDS_WITH(DECAY))
            fragLimit = minuteLimit = 0;
        const std::uint32_t hash = nameHash(map.c_str());
        // (How hard: every console runs its own monsters and chargers.)
        // (And who loads it from their SD cards, of those sent the game.)
        cardGuests_ = cardTakers_ & guests_ & netlink::clients();
        // (In a mission: which of its checkpoints it goes on from.)
#if HLDS_WITH(DECAY)
        const int last = missionStart(hash);
#else
        const int last = static_cast<int>(cardGuests_);
#endif
        netSay(match_, netEvent(NetEventType::Start, 0, static_cast<std::int16_t>(hash & 0xFFFF),
                                static_cast<std::int16_t>(hash >> 16), fragLimit, minuteLimit, skill, last));
        pendingSkill_ = skill;
        matchHash_ = hash;
        match_.fragLimit = fragLimit;
        match_.minuteLimit = minuteLimit;
        netlink::admit(false);
        pendingMap_ = map;
        serveSkill_ = skill;
        serveStage_ = 0;
        serveCharacter_ = 1;
        fetchHostStop();
        serveCharacters_ = 0;
        starting_ = true;
        aloneSay_ = false;
        ready_ = 0;
        goAsked_ = false;
        phase_ = Phase::Serving;
        // (Still on its way out of the last match: it would not hear this.)
        for (int c = 1; c < kNetPlayers; ++c)
        {
            if ((lateOut_ >> c) & 1)
                netlink::kick(c);
        }
        lateOut_ = 0;
        // (Said before anything else: a console sent the game is told before
        // its stream begins, and the others load at once.)
        for (int n = 0; n < 6; ++n)
        {
            frame();
            Global::waitVBlank();
        }
        // (A console still being sent the game itself: that first. A map's
        // picture is given up.)
        if (air_.sending() && air_.stream == AirStream::Preview)
            airEnd();
        if (!air_.sending())
            serveNext();
    }

    void NetGame::cancelStart()
    {
        if (!starting_ || !isHost() || phase_ == Phase::Playing)
            return;
        netSay(match_, netEvent(NetEventType::Cancel));
        airEnd();
        starting_ = false;
        startPending_ = false;
        phase_ = Phase::Hosting;
        netlink::admit(true);
    }

    HL_OVL_GATED void NetGame::serveNext()
    {
#if HL_OVL_COUNT > 0
        // (Only while serving, with no map up: start's and frame's.)
        if (!ovl::tryLoad(ovl::Id::Front))
            return;
#endif
        HL_OVL_GATE(Front);
        serveNextBody();
    }

    HL_OVL_CODE(front) void NetGame::serveNextBody()
    {
        if (serveStep(guests_ & netlink::clients() & ~cardGuests_))
            return;
        // Sent (or nobody to send it to): those with cards that have not the
        // map are sent it next (the frame sees to it), then this console's own.
        serveStage_ = 3;
        serveCards();
    }

    /// The next of what the consoles of `mask`, sent the game, need for the
    /// map: begun. False: there is no more. (Part of both that call it, each
    /// in an overlay of its own.)
    inline __attribute__((always_inline)) bool NetGame::serveStep(unsigned mask)
    {
        const NetMapInfo *info = nullptr;
        for (const NetMapInfo &one : mapInfo_)
        {
            if (one.name == pendingMap_)
                info = &one;
        }
        // The group's base (those who have it say so at once), then the map.
        if (serveStage_ == 0 && mask != 0)
        {
            serveStage_ = 1;
            const int group = info != nullptr ? info->airGroup : 0;
            if (group > 0 && group < static_cast<int>(sizeof(kAirGroupNames) / sizeof(kAirGroupNames[0])) &&
                airBegin(AirStream::Base, kAirGroupNames[group], std::string("air/") + kAirGroupNames[group] + ".base.hgs",
                         mask))
                return true;
        }
        if (serveStage_ <= 1 && mask != 0)
        {
            serveStage_ = 2;
            if (airBegin(AirStream::Map, pendingMap_, "air/" + pendingMap_ + ".hgs", mask, serveSkill_))
                return true;
            // (Not on this card to be sent: they cannot play it.)
            for (int c = 1; c < kNetPlayers; ++c)
            {
                if ((mask >> c) & 1)
                    netlink::kick(c);
            }
        }
        // Who they chose to be, for those sent the game (a guest takes what it
        // has room for: HlCharacters.hpp).
        for (; mask != 0 && serveCharacter_ < characterTotal() && serveCharacters_ < kCharacterSlots; ++serveCharacter_)
        {
            bool wanted = false;
            for (int p = 0; p < kNetPlayers; ++p)
                wanted = wanted || (netHere(match_, p) && match_.profiles[p].known && netCharacter(match_, p) == serveCharacter_);
            const std::string name = characterFile(serveCharacter_);
            if (wanted && airBegin(AirStream::Character, name, "air/chr_" + name + ".hgs", mask))
            {
                ++serveCharacter_;
                ++serveCharacters_;
                return true;
            }
            serveCharacters_ += wanted ? 1 : 0;
        }
        return false;
    }

    // ---------------------------- a console sent the game, come into a match

#pragma GCC push_options
#pragma GCC optimize("Os")

    /// Whether the match's map fits console `c`, as START asks of each.
    bool NetGame::guestFits(int c) const
    {
        for (const NetMapInfo &one : mapInfo_)
        {
            if (one.name == pendingMap_)
                return netMapOffered(one, true, rooms_[c]);
        }
        return false;
    }

    /// Its map up: told to go, with the match's time.
    void NetGame::lateGo(int c)
    {
        match_.host().out.add(netEvent(NetEventType::Go, c, static_cast<std::int16_t>(match_.playedMs & 0xFFFF),
                                       static_cast<std::int16_t>(match_.playedMs >> 16)));
        backStage_[c] = 2;
    }

    /// The host, once a frame of a match: those told the map who were sent the
    /// game are sent it, all that wait at once, a stream at a time.
    void NetGame::lateFrame()
    {
        if (air_.sending() || !matchOn() || match_.isCoop() || online())
            return;
        if (lateMask_ == 0)
        {
            for (int c = 1; c < kNetPlayers; ++c)
            {
                const unsigned bit = 1u << c;
                if (backStage_[c] == 1 && (guests_ & bit) && rooms_[c] != 0 && !(lateSent_ & bit))
                    lateMask_ |= bit;
            }
            if (lateMask_ == 0)
                return;
            serveStage_ = 0;
            serveCharacter_ = 1;
            serveCharacters_ = 0;
        }
        lateMask_ &= netlink::clients();
        if (lateMask_ != 0 && lateNext())
            return;
        lateSent_ |= lateMask_;
        for (int c = 1; c < kNetPlayers; ++c)
        {
            if ((lateMask_ & lateReady_) >> c & 1)
                lateGo(c);
        }
        lateMask_ = lateReady_ = 0;
    }

    HL_OVL_GATED bool NetGame::lateNext()
    {
        HL_MATCH_WORK();
        return lateNextBody();
    }

    HL_OVL_CODE(match) bool NetGame::lateNextBody()
    {
        return serveStep(lateMask_);
    }

    /// The match is left with some still on their way into it: what they were
    /// being sent stops, and they wait in the lobby with the others.
    void NetGame::lateStop()
    {
        for (int c = 1; c < kNetPlayers; ++c)
        {
            if (backStage_[c] != 0)
            {
                lateOut_ |= 1u << c;
                lateOutAt_ = Global::vblanks();
            }
            backStage_[c] = 0;
        }
        if (lateMask_ != 0)
            airEnd();
        lateMask_ = lateSent_ = lateReady_ = 0;
    }

    /// The host: those left on the way told so. (One that is loading does not
    /// follow the stream, which has gone on without it: said when it does.)
    void NetGame::lateOutFrame()
    {
        lateOut_ &= netlink::clients();
        const bool enough = Global::vblanks() - lateOutAt_ >= kLateOutVblanks;
        for (int c = 1; c < kNetPlayers; ++c)
        {
            const unsigned bit = 1u << c;
            if (!(lateOut_ & bit))
                continue;
            const NetHost::Client &client = match_.host().clients[c];
            if (enough)
                netlink::kick(c); // (it never got out of it)
            else if (client.waitless || client.heard >= 30)
                continue;
            else
            {
                // (And who is who now, which it did not hear either.)
                match_.host().out.add(netEvent(NetEventType::Cancel, c));
                detail::netTellAll(match_);
            }
            lateOut_ &= ~bit;
        }
    }

#pragma GCC pop_options

    void NetGame::serveCards()
    {
        int consoles = 0, percent = 0;
        if (phase_ != Phase::Serving || serveStage_ != 3 || air_.sending() || (isDSiMode() && mapWaiting(consoles, percent)))
            return;
        serveStage_ = 4;
        phase_ = Phase::Hosting;
        startPending_ = true;
        if (isDSiMode())
            dlhost::end();
    }

    bool NetGame::airBegin(AirStream stream, const std::string &name, const std::string &path, unsigned mask, int skill)
    {
        airEnd();
        airFile_ = std::fopen(global.gamePath(path).c_str(), "rb");
        if (airFile_ == nullptr)
            return false;
        std::fseek(airFile_, 0, SEEK_END);
        const long length = std::ftell(airFile_);
        if (length <= 0)
        {
            airEnd();
            return false;
        }
        serves_ = static_cast<std::uint16_t>(serves_ + 1 == 0 ? 1 : serves_ + 1);
        air_.begin(stream, name.c_str(), static_cast<std::uint32_t>(length), serves_, mask,
                   static_cast<std::uint8_t>(skill));
        return true;
    }

    void NetGame::airEnd()
    {
        if (airFile_ != nullptr)
            std::fclose(airFile_);
        airFile_ = nullptr;
        air_.stop();
    }

    int NetGame::airSend(int frames)
    {
        std::uint8_t piece[kAirPiece];
        std::uint8_t bytes[kNetCmdBytes];
        std::uint32_t index;
        int n = 0;
        for (; n < frames && airFile_ != nullptr && air_.next(index); ++n)
        {
            const int count = air_.pieceBytes(index);
            if (std::fseek(airFile_, static_cast<long>(index) * kAirPiece, SEEK_SET) != 0 ||
                std::fread(piece, 1, static_cast<std::size_t>(count), airFile_) != static_cast<std::size_t>(count))
                break;
            const int size = air_.piece(index, piece, count, bytes);
            if (size > 0)
            {
                netlink::send(bytes, size);
                ++sent_;
            }
        }
        return n;
    }

    void NetGame::airAsk(int from, const std::uint8_t *bytes, int size)
    {
        AirStream stream;
        std::uint16_t serve;
        if (!airAskOf(bytes, size, stream, serve) || from < 1 || from >= kNetPlayers)
            return;
        // (A console that asks for any of the game is one sent it; asking
        // for a map's picture, any console does.)
        if (stream != AirStream::Preview)
            guests_ |= 1u << from;
        if (air_.asked(from, bytes, size))
            return;
        if (demoServerHears(match_.rules.demo, stream))
        {
            demoServer_.heard(from, bytes, size);
            return;
        }
        // A console that has just come asks for the game itself.
        if (stream == AirStream::Common && serve == 0)
        {
            // (At the door of a match nobody may come into: it is told so.)
            if (matchOn() && ((match_.strangers >> from) & 1) && !match_.doorOpen)
                return;
            if (air_.sending() && air_.stream == AirStream::Common)
                air_.add(from);
            else if (!air_.sending())
                airBegin(AirStream::Common, "common", "air/common.hgs", 1u << from);
            // (Else it waits: what is being sent is sent first. It asks again.)
        }
    }

    bool NetGame::sending(const char *&what, int &consoles, int &percent) const
    {
        // (The host's map, to the consoles with cards that have not got it.)
        if (!air_.sending() && phase_ == Phase::Serving && serveStage_ == 3 && isDSiMode() && mapWaiting(consoles, percent))
        {
            what = pendingMap_.c_str();
            return true;
        }
        if (!air_.sending())
            return false;
        // (A map's picture is not worth saying: it is a second's.)
        if (air_.stream == AirStream::Preview)
            return false;
        what = air_.stream == AirStream::Common ? "the game" : air_.name;
        consoles = air_.waiting();
        percent = air_.percent();
        return true;
    }

    void NetGame::radioLine(char *line, int room)
    {
        // (Online there is no such radio to count: how long the way is, what
        // is lost on it, and how much goes.)
        if (online())
        {
            static std::uint32_t since = 0, sentWas = 0, rate = 0;
            const std::uint32_t now = Global::vblanks();
            if (now - since >= 60)
            {
                rate = now - since < 180 ? (fetchPiecesSent - sentWas) * kFetchPiece * 60 / (now - since) / 1024 : 0;
                sentWas = fetchPiecesSent;
                since = now;
            }
            int ms = 0, lost = 0;
            const netrelay::Link link = netrelay::link(ms, lost);
            if (link == netrelay::Link::NoWifi)
                std::snprintf(line, static_cast<std::size_t>(room), "The Wi-Fi was lost: joining it again.");
            else if (link == netrelay::Link::NoAnswer)
                std::snprintf(line, static_cast<std::size_t>(room), "The relay is not answering.");
            else
                std::snprintf(line, static_cast<std::size_t>(room), "%lu KB/s, round trip %d ms, %d%% lost",
                              static_cast<unsigned long>(rate), ms, lost);
            return;
        }
        // (Counted once a second; the counts wrap.)
        static netlink::DlCounts was;
        static unsigned refusedWas = 0;
        static std::uint32_t at = 0;
        static char said[64] = "";
        if (Global::vblanks() - at >= 60)
        {
            const netlink::DlCounts now = netlink::dlCounts();
            const unsigned refused = netlink::txRefused();
            std::snprintf(said, sizeof(said), "sent %u/s, done %u, again %u, full %u",
                          static_cast<unsigned>(static_cast<std::uint16_t>(now.armed - was.armed)),
                          static_cast<unsigned>(static_cast<std::uint16_t>(now.done - was.done)),
                          static_cast<unsigned>(static_cast<std::uint16_t>(now.retried - was.retried)),
                          refused - refusedWas);
            was = now;
            refusedWas = refused;
            at = Global::vblanks();
        }
        std::snprintf(line, static_cast<std::size_t>(room), "%s", said);
    }

    int NetGame::guests() const
    {
        int n = 0;
        for (int c = 1; c < kNetPlayers; ++c)
            n += ((guests_ & netlink::clients()) >> c) & 1;
        return n;
    }

    int NetGame::startStatus(int p, char *line, int room) const
    {
        // 0: nothing to say of p (not there); 1: still on its way; 2: ready.
        if (p < 0 || p >= kNetPlayers || !netHere(match_, p))
            return 0;
        if (p == 0)
        {
            std::snprintf(line, static_cast<std::size_t>(room), "%s", air_.sending() ? "sending" : "loading");
            return 1;
        }
        if ((ready_ >> p) & 1)
        {
            std::snprintf(line, static_cast<std::size_t>(room), "ready");
            return 2;
        }
        const AirSender::Want &want = air_.wants[p];
        if (phase_ == Phase::Serving && !air_.sending() && mapHave_[p] == kMapHaveGetting)
            std::snprintf(line, static_cast<std::size_t>(room), "receiving %d%%", mapPermille_[p] / 10);
        else if (air_.sending() && want.on && !want.done)
            std::snprintf(line, static_cast<std::size_t>(room), "receiving %d%%",
                          air_.pieces() == 0 ? 0 : static_cast<int>(want.base * 100 / air_.pieces()));
        else
            std::snprintf(line, static_cast<std::size_t>(room), "loading");
        return 1;
    }
#else
    // (A console that was sent the game is never a host.)
    void NetGame::start(const std::string &, int, int, int) {}
    void NetGame::cancelStart() {}
    int NetGame::startStatus(int, char *, int) const { return 0; }
    bool NetGame::mapLine(char *line, int room) const { return global.guestCard && files::matchLine(line, room); }
    bool NetGame::mapReceiving(int &, char *, char *) const { return false; }
    bool NetGame::sending(const char *&, int &, int &) const { return false; }
    int NetGame::guests() const { return 0; }
    void NetGame::radioLine(char *line, int room) { std::snprintf(line, static_cast<std::size_t>(room), "%s", ""); }

    bool NetGame::airAsked(AirHead &head)
    {
#if HLDS_WITH(DECAY)
        // (A mission: from the SD card, once it is all there -- and, one come
        // back to, once the host has sent it as it stands; then loaded as the
        // card's game loads it.)
        if (startPending_ || (starting_ && missionWait_) || !global.guestCard || !files::matchTurn(head))
            return false;
        pendingMap_ = head.name;
        pendingSkill_ = head.skill;
        startPending_ = true;
        return false;
#else
        if (global.guestCard && files::matchTurn(head))
            return true;
        if (!airPending_)
            return false;
        airPending_ = false;
        head = airAsked_;
        return true;
#endif
    }
#endif

    std::uint32_t NetGame::guestRoom() const
    {
        std::uint32_t least = 0;
        for (int c = 1; c < kNetPlayers; ++c)
        {
            if (rooms_[c] != 0 && netHere(match_, c) && (least == 0 || rooms_[c] < least))
                least = rooms_[c];
        }
        return least;
    }

    std::uint32_t NetGame::roomOf(int p) const
    {
        return p > 0 && p < kNetPlayers && netHere(match_, p) ? rooms_[p] : 0;
    }

    std::uint32_t NetGame::freeOf(int p) const
    {
        return roomOf(p) != 0 ? frees_[p] : 0;
    }

    void NetGame::sayRoom(std::uint32_t top, std::uint32_t free)
    {
        int is = global.twlChild ? kRoomDsi : 0;
#ifdef HLDS_CHILD
        if (global.guestCard && !files::cardAnswered())
            is |= kRoomAsking;
#endif
        if (on() && !isHost())
            netSay(match_, netEvent(NetEventType::Room, 0, static_cast<std::int16_t>(top & 0xFFFF),
                                    static_cast<std::int16_t>(top >> 16), static_cast<std::int16_t>(free & 0xFFFF),
                                    static_cast<std::int16_t>(free >> 16), is));
    }

    void NetGame::loadedMap()
    {
        // A client says so; the host gives the others a while from now.
        if (isHost())
            loadedAt_ = Global::vblanks();
        else
            netSay(match_, netEvent(NetEventType::Ready, 0,
#if HLDS_WITH(DECAY)
                                    static_cast<std::int16_t>(missionDigest_ & 0xFFFF), static_cast<std::int16_t>(missionDigest_ >> 16)));
#else
                                    0));
#endif
    }

    bool NetGame::goAsked()
    {
        if (!starting_)
            return false;
        if (isHost())
        {
            // Everyone there ready -- or thirty seconds since this console
            // was: those not yet are let go, and the rest begin.
            const unsigned here = netlink::clients();
#if HLDS_WITH(DECAY)
            // (... or alone, at once.)
            if (solo())
            {
                starting_ = goAsked_ = false;
                netSay(match_, netEvent(NetEventType::Go));
                return true;
            }
            // (A mission begins with both or not at all: a heavy map's load is
            // waited for longer, and a partner who is gone is not.)
            if (!(ready_ & here & 2u))
            {
                const std::uint32_t waited = Global::vblanks() - loadedAt_;
                if (waited < ((here & 2u) ? 90u : 5u) * 60u)
                    return false;
                abortMatch();
                toLobbyFromLoad();
                cancelled_ = true;
                return false;
            }
#ifndef HLDS_CHILD
            if (missionUnlike())
                return false;
#endif
#endif
            if ((ready_ & here) != here && Global::vblanks() - loadedAt_ < kReadyVblanks)
                return false;
            for (int c = 1; c < kNetPlayers; ++c)
            {
                if ((here >> c) & 1 && !((ready_ >> c) & 1))
                    dropLate(c);
            }
            netSay(match_, netEvent(NetEventType::Go));
            goAsked_ = true;
        }
        if (!goAsked_)
            return false;
        starting_ = false;
        goAsked_ = false;
        return true;
    }

    bool NetGame::cancelled()
    {
        const bool was = cancelled_;
        cancelled_ = false;
        return was;
    }

    bool NetGame::startAsked(std::string &map, int &skill)
    {
        if (!startDue())
            return false;
        startPending_ = false;
        map = pendingMap_;
        skill = pendingSkill_;
        return true;
    }

    void NetGame::mapGone()
    {
        // (Kept, the list sat where the map had been, above the rest of the
        // heap, and the next map's level had to go over it.)
        match_.spawnCount = 0;
        std::vector<NetSpawn>().swap(spawns_);
    }

#ifdef HLDS_DEV
    namespace
    {
        /// The link cut, to see what is made of it: debug_cut.txt, "player
        /// from for", in seconds from the map's load -- that console then
        /// neither hears nor is heard.
        int cutPlayer = -1, cutFrom = 0, cutFor = 0;
        std::uint32_t cutLoaded = 0;
        bool cut(int me)
        {
            const std::uint32_t second = (Global::vblanks() - cutLoaded) / 60;
            return me == cutPlayer && second >= static_cast<std::uint32_t>(cutFrom) &&
                   second < static_cast<std::uint32_t>(cutFrom + cutFor);
        }
    } // namespace
#endif

    void NetGame::mapLoaded()
    {
        profilesSeen_ = 0; // (who they chose to be: what the map has now loaded)
        if (match_.minuteLimit >= 2)
            sound.loadMatchWarning();
        const LevelView &view = level.view;
        spawns_.clear();
        for (std::uint32_t e = 0; e < view.entityCount; ++e)
        {
            const EntityRecord &entity = view.entities[e];
            // (Decay's: where its two start, in their order.)
            if (entity.classId != static_cast<std::uint16_t>(HLDS_WITH(DECAY) ? EntityClass::InfoPlayerStart
                                                                              : EntityClass::InfoPlayerDeathmatch))
                continue;
            NetSpawn spawn;
            for (int i = 0; i < 3; ++i)
                spawn.pos[i] = entity.origin[i];
            spawn.yaw = entity.angles[1];
#if HLDS_WITH(OPFOR)
            spawn.team = kNetSpawnAny;
#endif
            spawns_.push_back(spawn);
        }
#if HLDS_WITH(OPFOR)
        // (Capture the Flag's own, each its team's or either's: netSpot.)
        for (std::uint32_t e = 0; e < view.entityCount; ++e)
        {
            const EntityRecord &entity = view.entities[e];
            if (entity.classId != static_cast<std::uint16_t>(EntityClass::CtfSpawn))
                continue;
            NetSpawn spawn;
            for (int i = 0; i < 3; ++i)
                spawn.pos[i] = entity.origin[i];
            spawn.yaw = entity.angles[1];
            spawn.team = static_cast<std::uint8_t>(entity.flags <= 2 ? entity.flags : 0);
            spawns_.push_back(spawn);
        }
#endif
        // (A map with none: where a game alone starts.)
        if (spawns_.empty())
        {
            NetSpawn spawn;
            for (int i = 0; i < 3; ++i)
                spawn.pos[i] = player.state.origin[i];
            spawn.yaw = 0;
#if HLDS_WITH(OPFOR)
            spawn.team = kNetSpawnAny;
#endif
            spawns_.push_back(spawn);
        }
        int model = -1;
        for (std::uint32_t m = 0; m < view.modelRefCount; ++m)
        {
            if (std::strcmp(view.modelRefs[m].name, "player") == 0)
                model = static_cast<int>(m);
        }
#if HLDS_WITH(DECAY)
        match_.coop = coop_;
        const bool resumes = missionResumes_;
        match_.resumes = resumes;
#endif
        rules().netStart(match_, game.logic, player.state, static_cast<int>(view.actorCount), model, spawns_.data(),
                 static_cast<int>(spawns_.size()), tokenOfThisConsole());
#if HLDS_WITH(OPFOR)
        // Capture the Flag: the flags, the power-ups, the map's rules.
        detail::netCtfStart(match_, view);
#endif
#if HLDS_WITH(DECAY)
        missionBegun(resumes);
#endif
        phase_ = Phase::Playing;
        netlog::note(netlog::What::Playing);
#ifndef HLDS_CHILD
        if (isHost())
        {
            lateIn_ = 0;
            doorSet();
        }
#endif
        // Everyone's spray, made into its picture now, while the map is
        // being put up (one who comes during the match: with the next map).
        effectDraw.loadSprays(match_);
        profilesSeen_ = 0;
        overMs_ = 0;
        lobbyAsked_ = false;
#if HLDS_COMES_BACK
        seeking_ = false; // (in a match again)
        // (Come back mid-match: the match's time, and the host told the map
        // is up, for the scores and what has been taken.)
        if (cameBack_)
        {
            cameBack_ = false;
            match_.playedMs = cameBackMs_;
            netSay(match_, netEvent(NetEventType::Ready));
        }
#endif

#ifdef HLDS_DEV
        // (Another, below: the link cut, for a while.)
        cutPlayer = -1;
        if (std::FILE *file = std::fopen(global.dataPath("debug_cut.txt").c_str(), "r"))
        {
            if (std::fscanf(file, "%d %d %d", &cutPlayer, &cutFrom, &cutFor) != 3)
                cutPlayer = -1;
            std::fclose(file);
            cutLoaded = Global::vblanks();
        }
#endif
        // A development aid (tools/emu/play.sh with two consoles; HLDS_DEV):
        // "x y z yaw" in debug_net.txt, whole units and degrees, puts the host
        // there and every client 160 units in front of it, facing it -- so
        // that the two see each other from the first frame.
#ifdef HLDS_DEV
#if HLDS_WITH(DECAY)
        if (resumes)
            return; // (they are where they were)
#endif
        if (std::FILE *file = std::fopen(global.dataPath("debug_net.txt").c_str(), "r"))
        {
            int x, y, z, yaw;
            if (std::fscanf(file, "%d %d %d %d", &x, &y, &z, &yaw) == 4)
            {
                const std::uint16_t turn = static_cast<std::uint16_t>(yaw * 65536 / 360);
                fx sine, cosine;
                fxSinCos(turn, sine, cosine);
                const int far = match_.me == 0 ? 0 : 160 * match_.me;
                player.state.origin[0] = fxFromInt(x) + far * cosine;
                player.state.origin[1] = fxFromInt(y) + far * sine;
                player.state.origin[2] = fxFromInt(z);
                match_.respawned = false;
                camera.yaw = static_cast<std::uint16_t>(match_.me == 0 ? turn : turn + 32768);
                camera.pitch = 0;
            }
            std::fclose(file);
        }
#endif
    }

    void NetGame::send(bool always)
    {
#ifdef HLDS_DEV
        if (cut(match_.me))
            return;
#endif
        // A client answers the host's frames, one for each it has heard: a
        // client running faster than its host would queue more than the
        // radio can carry away, until nothing moves at all.
        if (!isHost() && !always)
        {
            if (heard_ == answered_)
                return;
            answered_ = heard_;
        }
        std::uint8_t bytes[kNetCmdBytes];
        const int size = netWrite(match_, bytes, netlink::answerBytes());
        if (size > 0)
        {
            netlink::send(bytes, size);
            ++sent_;
        }
    }

    void NetGame::frame()
    {
        if (phase_ == Phase::Off || phase_ == Phase::Scanning)
            return;
#ifdef HLDS_CHILD
        if (alone_)
            return guest::aloneFrame();
#endif
#ifndef HLDS_CHILD
        // (What is said, kept on a DSi: renew() lets go of it with the match,
        // and a new one begins with nothing said.)
        if (match_.chatLog == nullptr && isDSiMode())
        {
            std::memset(&chatLogTwl, 0, sizeof(chatLogTwl));
            match_.chatLog = &chatLogTwl;
        }
#endif
#ifndef HLDS_CHILD
        // Let go by the relay (its host gone, sent away, quiet too long, the
        // relay stopping): back to the menu, saying why.
        if (online())
        {
            netlog::watch();
            if (const char *why = netrelay::letGo())
            {
                lost(why);
                return;
            }
        }
#endif
        if (phase_ == Phase::Joining)
        {
            if (netlink::joined())
            {
                phase_ = Phase::Lobby;
                lostFrames_ = 0;
                netlog::note(netlog::What::InLobby);
            }
            else if (netlink::refused())
            {
#ifndef HLDS_CHILD
                if (online())
                {
                    lost(netrelay::refusedText());
                    return;
                }
#endif
                lost("That game is full, or a match is on.");
                return;
            }
            else
            {
                // (Online, the host is asked first, and may take its time: the
                // relay gives up on it after half a minute.)
                if (++joinFrames_ >= (online() ? 35 : 10) * 60)
                    lost("That game did not answer.");
                return;
            }
        }

        // Who is there.
        if (isHost())
        {
            for (int c = 1; c < kNetPlayers; ++c)
            {
                if (kickAt_[c] != 0 && static_cast<std::int32_t>(Global::vblanks() - kickAt_[c]) >= 0)
                {
                    kickAt_[c] = 0;
                    netlink::kick(c);
#ifndef HLDS_CHILD
                    sentAway_ |= 1u << c; // (on purpose: no place held)
#endif
                }
            }
            const unsigned now = netlink::clients();
#ifndef HLDS_CHILD
            // (Not who is only at the door.)
            const unsigned others = clientsWere_ & ~match_.strangers;
#endif
            for (int c = 1; c < kNetPlayers; ++c)
            {
                const unsigned bit = 1u << c;
                if ((now & bit) && !(clientsWere_ & bit))
                {
                    netHostJoin(match_.host(), c);
#ifndef HLDS_CHILD
                    // (Who it is, by the radio, for a host that sent it away.)
                    std::uint8_t mac[6];
                    if (netlink::clientAddress(c, mac))
                        match_.host().clients[c].console =
                            mac[2] | mac[3] << 8 | mac[4] << 16 | static_cast<std::uint32_t>(mac[5]) << 24;
                    mapHave_[c] = kMapUnheard;
                    mapHeardAt_[c] = Global::vblanks();
                    quiet_[c].reset(Global::vblanks());
                    // (A match on: a player back to their place, or nobody.)
                    if (matchOn())
                        comeBack(c);
#endif
                }
                else if (!(now & bit) && (clientsWere_ & bit))
                {
#ifndef HLDS_CHILD
                    // (Its link lost in a match, not sent away: its place
                    // kept for it, as it was.)
                    const bool stranger = (match_.strangers & bit) != 0;
                    // (A mission's partner's always: it does not go on without.)
                    const bool hold = matchOn() && !stranger &&
                                      (match_.isCoop() || (!(sentAway_ & bit) && !online() &&
                                                           match_.host().clients[c].console != 0 && match_.names[c][0] != 0));
                    sentAway_ &= ~bit;
                    backStage_[c] = 0;
                    if (!hold)
                        netSeatEmpty(match_, c);
                    air_.drop(c);
                    fetch_.forget(c);
                    guests_ &= ~bit;
                    cardTakers_ &= ~bit;
                    lateMask_ &= ~bit;
                    lateReady_ &= ~bit;
                    if (hold || stranger)
                    {
                        rooms_[c] = 0;
                        tiers_[c] = 0;
                        if (hold)
                            holdPlace(c);
                        else
                            netHostLeave(match_.host(), c); // (nobody anyone knew of)
                        continue;
                    }
#endif
                    rooms_[c] = 0;
                    tiers_[c] = 0;
                    netHostLeave(match_.host(), c);
                    match_.names[c][0] = 0;
                    NetEvent gone;
                    gone.type = NetEventType::Roster;
                    gone.a = static_cast<std::uint8_t>(c);
                    match_.host().out.add(gone);
                    if (match_.noticeCount < NetMatch::kMostNotices)
                    {
                        match_.notices[match_.noticeCount].type = NetEventType::Bye;
                        match_.notices[match_.noticeCount].who = static_cast<std::uint8_t>(c);
                        match_.notices[match_.noticeCount++].other = 0;
                    }
                }
            }
#ifndef HLDS_CHILD
            // (The last of them gone, of a match or of one about to begin.)
            if (others != 0 && (now & ~match_.strangers) == 0 && (starting_ || matchOn()) && !HLDS_WITH(DECAY))
                aloneSay_ = true;
#endif
            clientsWere_ = now;
#ifndef HLDS_CHILD
            idleCheck();
            hostLinks();
            doorFrame();
#if HLDS_WITH(DECAY)
            missionFrame();
            missionLobby();
#endif
#endif
        }
        else if (!netlink::joined())
        {
            if (++lostFrames_ >= kLostFrames)
            {
                lostLink("The link to the host was lost.");
                return;
            }
        }
        else
        {
            lostFrames_ = 0;
            // (The radio can go on saying it is joined to a console switched
            // off. Nothing heard: ten seconds in a match; online, where the
            // host's network may come back, and while the host
            // may be loading, a minute. In seconds, not frames -- a slow frame
            // rate stretched them; and not while the relay session is taken
            // up again, which gives up on its own, nor across a long load of
            // this console's.)
            const std::uint32_t now = Global::vblanks();
            if (heard_ != heardWas_ || netlink::reconnecting() || now - silentLooked_ > 60)
            {
                heardWas_ = heard_;
                silentSince_ = now;
            }
            silentLooked_ = now;
            // (Heard, but its place not this console's any more, for some
            // seconds: let go while it could not hear that it was.)
            if (phase_ == Phase::Playing && match_.playing && match_.client().unplaced >= kUnplacedFrames)
            {
                lostLink("The link to the host was lost.");
                return;
            }
            if (now - silentSince_ >= (online() ? 65u : phase_ != Phase::Playing ? 60u : 10u) * 60u)
            {
                lostLink("The host has gone quiet.");
                return;
            }
        }

        // What has come: the game's, and what is said of the streams sent
        // to consoles that were given the game (HlNetAir.hpp).
        std::uint8_t bytes[kNetCmdBytes];
        int from = 0;
        for (int size; (size = netlink::take(bytes, from)) > 0;)
        {
#ifdef HLDS_DEV
            if (cut(match_.me))
                continue;
#endif
            ++heard_;
#ifndef HLDS_CHILD
            if (isHost() && from > 0 && from < kNetPlayers)
                quiet_[from].heard(Global::vblanks());
#endif
#ifndef HLDS_CHILD
            if (size > 3 && bytes[3] == kNetFrameAirAsk)
            {
                if (isHost())
                    airAsk(from, bytes, size);
                continue;
            }
#endif
#ifndef HLDS_CHILD
            if (size > 3 && bytes[3] == kNetFrameDemoUp)
            {
#if HLDS_WITH(DECAY)
                if (isHost())
                    missionUpHeard(from, bytes, size);
#else
                if (isHost())
                    demoUpHeard(from, bytes, size);
#endif
                continue;
            }
#if HLDS_WITH(DECAY)
            if (size > 3 && bytes[3] == kNetFrameDemoAck)
            {
                if (!isHost() && missionUp_.heard(bytes, size, match_.me))
                    missionUpStop();
                continue;
            }
#endif
            if (size > 3 && bytes[3] == kNetFrameDlAsk)
            {
                if (isHost() && dlhost::on())
                    keysAsked(from, bytes, size);
                continue;
            }
#else
            // (A DS plays no demo, and has no card.)
            if (size > 3 && bytes[3] == kNetFrameDemoAck)
            {
                if (fullGuest())
                    guest::demoAck(bytes, size);
                continue;
            }
            if (global.guestCard && files::netFrame(bytes, size))
                continue;
#endif
#ifndef HLDS_CHILD
            if (size > 3 && bytes[3] == kNetFrameFetchHave)
            {
                if (isHost() && isDSiMode())
                    mapHaveHeard(from, bytes, size);
                continue;
            }
#endif
            if (size > 3 && bytes[3] == kNetFrameFetchData)
            {
                FetchHead head;
                if (!isHost() && fetchRead(bytes, size, head))
                    fetchFrame(head);
                continue;
            }
            if (size > 3 && bytes[3] == kNetFrameAirData)
            {
                AirHead head;
#ifndef HLDS_CHILD
                continue;
#else
                // (Another console's, come into a match under way: not for
                // those in it, nor for one that has not been told the map.)
                if (match_.rules.demo == 0 && !starting_)
                    continue;
                int reply = 0;
                if (guest::airFrame(bytes, size, airReply_, reply, head))
                {
                    airAsked_ = head;
                    airPending_ = true;
                }
                if (reply > 0)
                    airReplySize_ = reply;
                continue;
#endif
            }
            rules().netRead(match_, bytes, size, from);
        }
#ifndef HLDS_CHILD
        // Who is left out of a stream for saying nothing is let go; a
        // stream that all have is done with, and the next sent.
        if (air_.sending())
        {
            // (Not a console that stopped asking for a picture: only one
            // the match, or the game itself, is waiting for.)
            const unsigned out = air_.frame();
            for (int c = 1; c < kNetPlayers && air_.stream != AirStream::Preview; ++c)
            {
                if ((out >> c) & 1)
                {
                    netlink::kick(c);
                    guests_ &= ~(1u << c);
                    cardTakers_ &= ~(1u << c);
                }
            }
            if (air_.done())
            {
                airEnd();
                if (phase_ == Phase::Serving)
                    serveNext();
            }
        }
        if (isHost())
        {
            lateOutFrame();
            lateFrame();
        }
#endif

        // The lobby's part of it; with a map loaded, the game's tick does
        // the rest.
        [[maybe_unused]] bool brief = false; ///< only files going: the guests say little
        if (!match_.playing)
        {
            static LogicWorld none;
            static PlayerState nobody;
            rules().netLobby(match_, none, nobody);
            voteFrame(17); // (a vote before the first match)
            if (isHost())
            {
#ifndef HLDS_CHILD
                // A stream being sent: as fast as the air takes it while a
                // match waits for it (the game's frames now and then, for
                // those who have the game), every other frame in the lobby.
                // (A frame of some kind every frame, whatever: a client
                // answers only a frame of the host's -- one that has nothing
                // to say for itself would wait for nothing.)
                // (A console just come, waiting for the game itself: the same.)
                if (match_.rules.demo != 0 && !air_.sending())
                {
                    // (A frame of the game's now and then, as below; and one
                    // every frame with nothing else to send, to be answered.)
                    if ((++ticks_ & 7) == 0)
                        send();
                    int sent = demoFrame();
                    // (The demos' files, to consoles that keep them: as fast.)
                    const int room = netlink::sendRoom(kAirServeFrames);
                    if (dlhost::on())
                    {
                        dlhost::frame();
                        dlhost::present(netlink::clients());
                        sent += fetchHostFrame(room);
                        // (A console that plays from here has its saves to
                        // send, which want all the room there is.)
                        brief = fetch_.busy();
                        for (const std::uint16_t token : demoTokens_)
                            brief = brief && token == 0;
                    }
                    if (sent == 0 && room > 0 && (ticks_ & 7) != 0)
                        send();
                }
                else if ((phase_ == Phase::Serving || air_.stream == AirStream::Common) && air_.sending())
                {
                    // (Queued, they go back to back -- the radio starts the
                    // next as each exchange ends.)
                    if ((++ticks_ & 7) == 0)
                        send();
                    const int room = netlink::sendRoom(kAirServeFrames);
                    if (airSend(room) == 0 && room > 0 && (ticks_ & 7) != 0)
                        send();
                    // (One with a card may have an older game, that says as
                    // much as it likes.)
                    brief = (netlink::clients() & ~guests_) == 0;
                }
                else if (phase_ == Phase::Serving && serveStage_ == 3)
                {
                    // The map's archive, to cards without it, as the guests'
                    // streams are sent: the game's frame now and then, and
                    // one whenever there is nothing else, to be answered.
                    if ((++ticks_ & 7) == 0)
                        send();
                    const int room = netlink::sendRoom(kAirServeFrames);
                    if (fetchHostFrame(room) == 0 && room > 0 && (ticks_ & 7) != 0)
                        send();
                }
                else if (!(air_.sending() && (++ticks_ & 1) && airSend(1) > 0))
                    send();
                if (!(phase_ == Phase::Serving && serveStage_ == 3) && !(match_.rules.demo != 0 && dlhost::on()))
                    fetchHostFrame();
                if ((phase_ == Phase::Hosting || phase_ == Phase::Serving) && isDSiMode())
                    mapHostFrame();
                serveCards();
#endif
            }
            else
            {
                // A client: what a stream's frame asked to be answered, in
                // place of the game's; and on with what it asks for.
#ifndef HLDS_CHILD
                if (phase_ == Phase::Lobby && isDSiMode())
                    mapClientFrame();
#endif
                fetchTick();
                std::uint8_t reply[kNetReplyBytes];
                int size = 0;
#ifdef HLDS_CHILD
                if (airReplySize_ > 0)
                {
                    std::memcpy(reply, airReply_, static_cast<std::size_t>(airReplySize_));
                    size = airReplySize_;
                    airReplySize_ = 0;
                }
                // (A demo's map: how far it has got, and now and then what the
                // game says -- which is how what is asked for gets through.)
                // (Its files coming to an SD card, a match's too: the same.)
                else if ((match_.rules.demo != 0 ? fullGuest() : global.guestCard) && (++ticks_ & 7) != 0)
                {
                    if (global.guestCard)
                        size = files::netAnswer(reply);
                    if (size == 0 && match_.rules.demo != 0)
                        size = guest::demoAnswer(reply);
                }
#endif
#ifndef HLDS_CHILD
                // A map's archive coming: what it has, a frame of its own (the
                // game's every eighth frame, for its events).
                if (takingOn_ && taking_.from == FetchFrom::MapCard && (++ticks_ & 7) != 0)
                    size = mapHaveReply(reply);
#endif
#if HLDS_WITH(DECAY)
                missionLobby();
                // (A checkpoint for the host: the game's every fourth frame.)
                if (missionUp_.on && (++ticks_ & 3) != 0)
                    size = missionUpFrame(reply);
#endif
                if (size > 0)
                    netlink::send(reply, size);
                else
                    send();
            }
        }

#ifndef HLDS_CHILD
        netlink::shortAnswers(brief);
#endif

        // Everyone in their own colours, as their profiles say.
        if (match_.profileStamp != profilesSeen_)
        {
            profilesSeen_ = match_.profileStamp;
            for (int p = 0; p < kNetPlayers; ++p)
            {
                const NetProfile &profile = match_.profiles[p];
                if (!profile.known)
                    continue;
                const int slot = modelCache.characterSlot(netCharacter(match_, p));
                match_.characterModel[p] = static_cast<std::uint16_t>(slot >= 0 ? slot : 0);
                modelCache.setPlayerCharacter(p, slot);
                modelCache.setPlayerColours(p, profile.top, profile.bottom);
            }
        }
        if (match_.refused)
        {
            match_.passedCount = 0;
            lost(match_.refused == kNetRefuseKicked ? "The host has let you go."
                 : match_.refused == kNetRefuseIdle ? "The host sent you away: idle too long."
                 : match_.refused == kNetRefuseLate ? "This console took too long to load the map."
                 : match_.refused == kNetRefuseNoRoom && match_.rules.demo != 0 ? netDemoRefusal(false)
                 : match_.refused == kNetRefuseNoRoom ? "The match's map is too big for this console."
                 : match_.refused == kNetRefuseMatchOn ? "A match is on: try again when it is over."
                 : match_.refused == kNetRefuseNo   ? "The host did not let you in."
#if HLDS_WITH(DECAY)
                 : match_.refused == kNetRefuseMission ? "Only the lost partner can come back."
                 : match_.refused == kNetRefuseUnlike  ? "The mission could not be brought over."
#endif
                                                    : "The game is full.");
            return;
        }

#ifndef HLDS_CHILD
        // (At the door of a match, whose map this card must have: nothing is
        // sent while one is on.)
        if (match_.atDoor && match_.doorMap != 0)
        {
            bool own = false;
            for (const std::string &map : maps_)
                own = own || nameHash(map.c_str()) == match_.doorMap;
            match_.doorMap = 0; // (looked at once)
            if (!own)
            {
                match_.passedCount = 0;
                leave();
                ended_ = "This card has not the host's map.";
                return;
            }
        }
#endif
        // What the match leaves to whoever runs the screens.
        for (int n = 0; n < match_.passedCount; ++n)
        {
            const NetEvent &event = match_.passed[n];
            if (event.type == NetEventType::Ready && isHost() && event.from > 0 && event.from < kNetPlayers)
            {
                ready_ |= 1u << event.from;
#ifndef HLDS_CHILD
                // One come back: its map up, it is told to go, with the match's
                // time; begun, it is told the match as it stands.
                const int c = event.from;
#if HLDS_WITH(DECAY)
                missionTheirs_ = static_cast<std::uint16_t>(event.v[0]) |
                                 static_cast<std::uint32_t>(static_cast<std::uint16_t>(event.v[1])) << 16;
                if (match_.isCoop() && backStage_[c] == 1 && matchOn() &&
                    !missionReady(c, missionTheirs_))
                    continue;
#endif
                // (One being sent the map: once who the others are is sent too.)
                if (backStage_[c] == 1 && matchOn())
                {
                    if ((lateMask_ >> c) & 1)
                        lateReady_ |= 1u << c;
                    else
                        lateGo(c);
                }
                else if (backStage_[c] == 2 && matchOn())
                {
                    netCatchUp(match_);
                    backStage_[c] = 0;
#if HLDS_WITH(DECAY)
                    if (match_.isCoop())
                    {
                        coopResume(match_, game.logic);
                        missionDrop();
                    }
#endif
                }
#endif
                continue;
            }
            if (event.type == NetEventType::Room && isHost() && event.from > 0 && event.from < kNetPlayers)
            {
                rooms_[event.from] = static_cast<std::uint16_t>(event.v[0]) |
                                     static_cast<std::uint32_t>(static_cast<std::uint16_t>(event.v[1])) << 16;
                frees_[event.from] = static_cast<std::uint16_t>(event.v[2]) |
                                     static_cast<std::uint32_t>(static_cast<std::uint16_t>(event.v[3])) << 16;
                tiers_[event.from] = static_cast<std::uint8_t>(event.v[4]);
#ifndef HLDS_CHILD
                // (Only a console sent the game says this: one come back has
                // asked for nothing, and is to be sent the maps all the same.)
                guests_ |= 1u << event.from;
                // A demo: for a console in DSi mode alone, and told why not.
                if (match_.rules.demo != 0 && !dsiTier(event.from))
                {
                    match_.host().out.add(netEvent(NetEventType::Bye, event.from, kNetRefuseNoRoom));
                    kickAt_[event.from] = Global::vblanks() + 60;
                }
#endif
                continue;
            }
            if (event.type == NetEventType::End && !isHost() && event.v[0] == 1)
            {
                lobbyAsked_ = true;
                continue;
            }
#ifdef HLDS_CHILD
            if (event.type == NetEventType::DemoHave)
            {
                if (event.a == match_.me)
                {
                    demoKnown_ = event.v[0] != 0 ? 1 : 0;
                    for (int n = 0; n < kDemoSlots; ++n)
                        demoSlots_[n] = static_cast<std::uint16_t>(event.v[1 + n]);
                }
                continue;
            }
#endif
#if HLDS_WITH(DECAY)
            if (event.type == NetEventType::CoopKey)
            {
                const std::uint32_t key = static_cast<std::uint16_t>(event.v[0]) |
                                          static_cast<std::uint32_t>(static_cast<std::uint16_t>(event.v[1])) << 16;
#ifndef HLDS_CHILD
                if (isHost())
                    missionKeyHeard(event.from, key);
                else
#endif
                    missionKeyKeep(key);
                continue;
            }
            if (event.type == NetEventType::CoopKept)
            {
                missionKept(event.v[0]);
                continue;
            }
            if (event.type == NetEventType::CoopOffer)
            {
                missionOffered(event);
                continue;
            }
            if (event.type == NetEventType::CoopSeat)
            {
                missionSeatAsked(event);
                continue;
            }
#endif
#ifndef HLDS_CHILD
            if (event.type == NetEventType::DemoWant && isHost())
            {
                demoHeard(event);
                continue;
            }
            if (event.type == NetEventType::DemoHello && isHost())
            {
                demoHello(event);
                continue;
            }
            if (event.type == NetEventType::Fetch && isHost())
            {
                fetch_.ask(event.from, static_cast<FetchFrom>(event.a),
                           static_cast<std::uint16_t>(event.v[0]) | static_cast<std::uint32_t>(static_cast<std::uint16_t>(event.v[1])) << 16);
                continue;
            }
            if (event.type == NetEventType::FetchHave && isHost())
            {
                std::uint64_t bits = 0;
                for (int k = 0; k < 4; ++k)
                    bits |= static_cast<std::uint64_t>(static_cast<std::uint16_t>(event.v[1 + k])) << (16 * k);
                fetch_.have(event.from, event.a, static_cast<std::uint16_t>(event.v[0]), bits);
                if (online() && isDSiMode())
                    fetch_.paceHave(fetchPaces, event.from, event.a, static_cast<std::uint16_t>(event.v[0]), nullptr, Global::vblanks());
                continue;
            }
            if (event.type == NetEventType::FetchAgain && isHost())
            {
                fetch_.again(event.from, event.a);
                continue;
            }
            if (event.type == NetEventType::MapHave || event.type == NetEventType::MapSum)
            {
                if (isDSiMode())
                    mapHeard(event);
                else if (event.type == NetEventType::MapSum && !isHost())
                {
                    // (A DS: nothing is sent to it -- that is the DSi's memory.
                    // It has the map by its name, or not: said, so that it is
                    // not waited for.)
                    const std::uint32_t hash = static_cast<std::uint16_t>(event.v[0]) |
                                               static_cast<std::uint32_t>(static_cast<std::uint16_t>(event.v[1])) << 16;
                    bool own = false;
                    for (const std::string &map : maps_)
                        own = own || nameHash(map.c_str()) == hash;
                    netSay(match_, netEvent(NetEventType::MapHave, own ? kMapHaveYes : kMapHaveCannot, 0, event.v[0], event.v[1]));
                }
                continue;
            }
#endif
            if (event.type == NetEventType::FetchNone && !isHost())
            {
#ifdef HLDS_CHILD
                if (global.guestCard && static_cast<FetchFrom>(event.a) == FetchFrom::SetList)
                    files::setNone();
#endif
                if (takingOn_ && static_cast<FetchFrom>(event.a) == taking_.from &&
                    (static_cast<std::uint16_t>(event.v[0]) | static_cast<std::uint32_t>(static_cast<std::uint16_t>(event.v[1])) << 16) == taking_.what)
                    fetchGaveUp(true);
                continue;
            }
            // (A Start or a Go to one player alone -- one come back mid-match
            // -- is that one's.)
            // (So is a Cancel to one: the match ended on its way into it.)
            if ((event.type == NetEventType::Go || event.type == NetEventType::Start || event.type == NetEventType::Cancel) &&
                !isHost() && event.a != 0 && event.a != match_.me)
                continue;
            if (event.type == NetEventType::Go && !isHost())
            {
#if HLDS_COMES_BACK
                if (event.a != 0)
                {
                    cameBack_ = true;
                    cameBackMs_ = static_cast<std::int32_t>(static_cast<std::uint16_t>(event.v[0]) |
                                                            static_cast<std::uint32_t>(static_cast<std::uint16_t>(event.v[1])) << 16);
                }
#endif
                goAsked_ = true;
                continue;
            }
            if (event.type == NetEventType::Cancel && !isHost())
            {
                starting_ = goAsked_ = startPending_ = false;
#if HLDS_WITH(DECAY)
                missionWait_ = missionResumes_ = false;
#endif
                cancelled_ = true;
                continue;
            }
            if (event.type == NetEventType::Start && !isHost())
            {
                match_.vote = NetVote();
                voteLetGo();
#ifdef HLDS_CHILD
                guest::forgetTaken(); // (a new match: nothing of the last is held)
#endif
                starting_ = true;
                goAsked_ = cancelled_ = false;
                const std::uint32_t hash = static_cast<std::uint16_t>(event.v[0]) |
                                           (static_cast<std::uint32_t>(static_cast<std::uint16_t>(event.v[1])) << 16);
                pendingMap_.clear();
                match_.fragLimit = event.v[2];
                match_.minuteLimit = event.v[3];
                // (A host from before there was a choice says 0: MEDIUM.)
                pendingSkill_ = event.v[4] >= 1 && event.v[4] <= 3 ? event.v[4] : 2;
#if HLDS_WITH(DECAY)
                // (A mission gone back to: from this card, if it has that
                // checkpoint; or, to this console alone, one it was in: sent
                // first, as it stands now.)
                missionUpStop(); // (the host has it, or wants it no more)
                missionDrop();
                missionResumes_ = event.a == 0 && event.v[5] != 0 && missionToStart(event.v[5]);
                missionWait_ = event.v[5] != 0 && !missionResumes_;
                missionKeep_ = 0;
                missionSerial_ = event.v[5];
                missionAskAt_ = Global::vblanks();
                missionDigest_ = 0;
#endif
#ifdef HLDS_CHILD
                // (Sent the game: its map comes as the host sends it -- airAsked
                // -- or is on its SD card, or on its way there.)
                if (global.guestCard)
                    files::matchStart(HLDS_WITH(DECAY) ? ~0 : event.v[5], pendingSkill_, hash); // (a mission always is)
                continue;
#endif
#ifndef HLDS_CHILD
                // The host's map, as it said it was (a DSi's: mapForStart); else
                // the card's of its name.
                global.clearMapFile();
                const int said = isDSiMode() ? mapForStart(hash) : 0;
                // (Still being checked, or to be sent: loaded once it is here --
                // mapClientFrame.)
                mapStartWait_ = said == 4;
                if (said == 4)
                    continue;
                for (const std::string &map : maps_)
                {
                    if (said == 0 && nameHash(map.c_str()) == hash)
                        pendingMap_ = map;
                }
                if (pendingMap_.empty())
                {
                    match_.passedCount = 0;
                    leave();
                    ended_ = said == 3 ? "There is not enough room on the card for the host's map."
                                       : "This card has not the host's map.";
                    return;
                }
#endif
                startPending_ = true;
            }
            else if (event.type == NetEventType::Bye && !isHost() && event.from == 0)
            {
                match_.passedCount = 0;
                if (event.v[0] == kNetByeBackSoon)
                {
                    std::snprintf(backSoon_, sizeof(backSoon_), "%s", match_.names[0]);
                    backSoonAt_ = Global::vblanks();
                    lost("The host is sending the game: back soon.");
                    return;
                }
                lost("The host has left.");
                return;
            }
        }
        match_.passedCount = 0;
    }

    void NetGame::tick(std::uint16_t yaw, std::int32_t pitch, std::uint32_t did, bool lamp, int ms)
    {
        if (phase_ != Phase::Playing)
            return;
        rules().netTick(match_, game.logic, player.state, yaw, pitch, did, lamp, ms);
#if HLDS_WITH(DECAY)
        missionStep(ms);
#endif
        // The match over: its scores for a while, then the lobby -- when the
        // host says, so that nobody is still here when the next map is sent.
        if (match_.over && !lobbyAsked_)
        {
            overMs_ += ms;
#ifndef HLDS_CHILD
            if (isHost())
            {
                if (!nextChosen_)
                    chooseNext();
                // (A vote keeps its own time: voteFrame.)
                if (match_.vote.count <= 1 && overMs_ >= match_.rules.chatSeconds * 1000)
                    goBackToLobby();
            }
#endif
            if (!isHost() && overMs_ >= (match_.rules.chatSeconds + match_.rules.voteSeconds + 30) * 1000)
                lobbyAsked_ = true;
            voteFrame(ms);
        }
        // (More than four: the host's frames every other frame, so that the
        // air has room for everyone's answers. Each glides between.)
        int here = 0;
        for (int p = 0; p < kNetPlayers; ++p)
            here += netHere(match_, p) ? 1 : 0;
        if (!isHost() || here <= 4 || (++ticks_ & 1) == 0)
            send();
        // What is asked for goes on through a match, after the game's own.
        if (isHost())
        {
#ifndef HLDS_CHILD
#if HLDS_WITH(DECAY)
            // (A checkpoint, while they play: a little at a time.)
            fetchHostFrame(match_.isCoop() && !held() ? 1 : -1);
#else
            fetchHostFrame();
#endif
            // (A console sent the game, come during the match: its map, or
            // the game itself.)
            if (air_.sending())
            {
                const int room = netlink::sendRoom(kAirServeFrames) - kAirMatchKept;
                airSend(room < kAirMatchFrames ? room : kAirMatchFrames);
            }
#endif
        }
        else
            fetchTick();
    }

    const char *NetGame::nextName() const
    {
#ifndef HLDS_CHILD
        if (isHost())
            return nextMap_.c_str();
#endif
        return match_.nextName;
    }

#ifndef HLDS_CHILD
    // ---------------------------------------------------------- serving a demo

    HL_OVL_GATED bool NetGame::demoThere(int group, bool unknown)
    {
        // (Each game sends its own: Half-Life its Hazard Course and Uplink,
        // Opposing Force its Boot Camp, though the card is shared.)
#if HLDS_WITH(HALFLIFE)
        if (group != kDemoHazard && group != kDemoUplink)
            return false;
#elif HLDS_WITH(OPFOR)
        if (group != kDemoBootCamp)
            return false;
#else
        (void)group;
        return false;
#endif
#if HL_OVL_COUNT > 0
        // (The title's, and NEW GAME's -- in a pause too, a map up: what was
        // known then.)
        if (!ovl::tryLoad(ovl::Id::Front))
            return unknown;
#endif
        HL_OVL_GATE(Front);
        return demoThereBody(group);
    }

    HL_OVL_CODE(front) bool NetGame::demoThereBody(int group)
    {
        const char *const *maps = netDemoMaps(group);
        const std::string folder = global.gamePath("air/");
        for (int n = 0; n < 2 * kDemoMapsMost && maps[n / 2] != nullptr; ++n)
        {
            char path[160];
            std::snprintf(path, sizeof(path), "%s%s.dsi.%s", folder.c_str(), maps[n / 2], (n & 1) != 0 ? "bank" : "hgs");
            std::FILE *file = std::fopen(path, "rb");
            if (file == nullptr)
                return false;
            std::fclose(file);
        }
        return true;
    }

    namespace
    {
        // (These four are the demo server's alone: in the front end's
        // overlay with it.)
        HL_OVL_CODE(front) std::uint32_t demoFileLength(const std::string &path)
        {
            std::uint32_t length = 0;
            if (std::FILE *file = std::fopen(path.c_str(), "rb"))
            {
                std::fseek(file, 0, SEEK_END);
                const long end = std::ftell(file);
                length = end > 0 ? static_cast<std::uint32_t>(end) : 0;
                std::fclose(file);
            }
            return length;
        }
        HL_OVL_CODE(front) std::string demoTrackPath(int track)
        {
            char name[16];
            musicFileName(track, name, sizeof(name));
            return global.gamePath(std::string("music/") + name);
        }
        /// How long a track is, in pairs (its StereoHeader's): what a track's
        /// stream says in its crc's place (DemoMusicFeed). 0: no such track.
        HL_OVL_CODE(front) std::uint32_t demoTrackPairs(int track)
        {
            StereoHeader header;
            std::FILE *file = std::fopen(demoTrackPath(track).c_str(), "rb");
            if (file == nullptr)
                return 0;
            const bool ok = std::fread(&header, sizeof(header), 1, file) == 1 &&
                            std::memcmp(header.magic, kStereoMagic, 4) == 0 && header.version == kSoundVersion;
            std::fclose(file);
            return ok ? header.pairs : 0;
        }
        /// The tracks a demo's map plays, as its bank says (kDemoTracksFile).
        /// (Built twice: here for a DS host's, in the DSi's memory for SEND
        /// DEMO's, as neither place may call the other.)
        [[gnu::always_inline]] inline int demoBankTracksOf(const char *bank, int *tracks)
        {
            std::FILE *file = std::fopen(bank, "rb");
            if (file == nullptr)
                return 0;
            int count = 0;
            AirBankHeader header;
            const std::uint32_t want = nameHash(kDemoTracksFile);
            if (std::fread(&header, sizeof(header), 1, file) == 1 && std::memcmp(header.magic, kAirBankMagic, 4) == 0 &&
                header.version == kAirBankVersion)
            {
                for (int i = 0; i < header.count; ++i)
                {
                    AirBankEntry entry;
                    if (std::fread(&entry, sizeof(entry), 1, file) != 1)
                        break;
                    if (entry.name != want)
                        continue;
                    std::uint8_t numbers[kDemoTracksMost];
                    const std::uint32_t take = entry.raw < kDemoTracksMost ? entry.raw : kDemoTracksMost;
                    if (entry.packed == entry.raw && std::fseek(file, static_cast<long>(entry.offset), SEEK_SET) == 0 &&
                        std::fread(numbers, 1, take, file) == take)
                    {
                        for (std::uint32_t n = 0; n < take; ++n)
                        {
                            if (numbers[n] >= 2 && numbers[n] <= 99)
                                tracks[count++] = numbers[n];
                        }
                    }
                    break;
                }
            }
            std::fclose(file);
            return count;
        }
        HL_OVL_CODE(front) int demoBankTracks(const std::string &bank, int *tracks) { return demoBankTracksOf(bank.c_str(), tracks); }
    } // namespace

    HL_OVL_GATED bool NetGame::demoHost(int group)
    {
#if HL_OVL_COUNT > 0
        // (Only while serving a demo, with no map up; a word heard
        // otherwise, a map holding the memory, is let go.)
        if (!ovl::tryLoad(ovl::Id::Front))
            return false;
#endif
        HL_OVL_GATE(Front);
        return demoHostBody(group);
    }

    HL_OVL_CODE(front) bool NetGame::demoHostBody(int group)
    {
        // How long the longest is: what a receiver makes its room by. A map's
        // stream is all of it: its .dsi.hgs, then its bank.
        const char *const *maps = netDemoMaps(group);
        std::uint32_t longest = 0;
        // (Another demo's maps, if any were held, are not this one's.)
        demoLetGo();
        for (DemoTrack &track : demoTracks_)
            track = DemoTrack();
        for (int m = 0; m < kDemoMapsMost && maps[m] != nullptr; ++m)
        {
            demoLength_[m] = demoCrc_[m] = demoGuest_[m] = 0;
            const std::string air = std::string("air/") + maps[m];
            const std::uint32_t guest = demoFileLength(global.gamePath(air + ".dsi.hgs"));
            const std::uint32_t bank = demoFileLength(global.gamePath(air + ".dsi.bank"));
            if (guest == 0 || bank == 0)
                continue;
            demoGuest_[m] = guest;
            demoLength_[m] = demoBankAt(guest) + bank;
            longest = demoLength_[m] > longest ? demoLength_[m] : longest;
            // ... and the tracks it plays: sent as they are played, a console
            // keeping no room for them.
            int tracks[kDemoTracksMost];
            const int count = demoBankTracks(global.gamePath(air + ".dsi.bank"), tracks);
            for (int t = 0; t < count; ++t)
            {
                const std::uint32_t length = demoFileLength(demoTrackPath(tracks[t]));
                for (DemoTrack &track : demoTracks_)
                {
                    if (track.track == tracks[t] || track.track == 0)
                    {
                        track.track = tracks[t];
                        track.length = length;
                        track.pairs = demoTrackPairs(tracks[t]);
                        break;
                    }
                }
            }
        }
        if (longest == 0 || !host())
            return false;
        match_.rules.demo = static_cast<std::uint8_t>(group);
        match_.rules.demoLongest = static_cast<std::uint16_t>((longest + 16383) / 16384);
        match_.rules.demoMusic = 0;
        demoServer_ = DemoServer();
        for (int c = 0; c < kNetPlayers; ++c)
        {
            demoTokens_[c] = 0;
            demoMapOf_[c] = 0;
            demoIds_[c] = 0;
            demoMade_[c] = false;
        }
        sayRules();
        return true;
    }

    namespace
    {
        /// The tracks a demo's maps play (some more than once): how many.
        HL_TWL_CODE int demoTracks(int group, int (&tracks)[kDemoMapsMost * kDemoTracksMost])
        {
            const char *const *maps = netDemoMaps(group);
            const std::string folder = global.gamePath("air/");
            int count = 0;
            for (int m = 0; m < kDemoMapsMost && maps[m] != nullptr; ++m)
            {
                char path[160];
                std::snprintf(path, sizeof(path), "%s%s.dsi.bank", folder.c_str(), maps[m]);
                count += demoBankTracksOf(path, tracks + count);
            }
            return count;
        }

        /// A demo's files, as they are to be had. (The DSi's memory.)
        HL_TWL_CODE void demoOffer(int group, const int *tracks, int trackCount)
        {
            static TWL_DATA const char kMap[] = "maps/%s.npac";
            static TWL_DATA const char kFamily[] = "dlplay/%s.dsl";
            static TWL_DATA const char kMusic[] = "music/%s";
            const DlContent content = dlContentOfDemo(group);
            const char *const *maps = netDemoMaps(group);
            char path[kDlPathMost];
            for (int m = 0; m < kDemoMapsMost && maps[m] != nullptr; ++m)
            {
                std::snprintf(path, sizeof(path), kMap, maps[m]);
                dlhost::add(content, path);
            }
            for (int f = kFamilyBoss; f < kFamilyCount; ++f)
            {
                if (families::sentPath(static_cast<GameFamily>(f)) == nullptr)
                    continue;
                std::snprintf(path, sizeof(path), kFamily, kFamilyNames[f]);
                dlhost::add(content, path);
            }
            for (int t = 0; t < trackCount; ++t)
            {
                char name[16];
                musicFileName(tracks[t], name, sizeof(name));
                std::snprintf(path, sizeof(path), kMusic, name);
                dlhost::add(content, path);
            }
        }
    } // namespace

    bool NetGame::setBegin()
    {
        if (!isDSiMode() || !dlhost::begin())
            return false;
        // (The short one first: played while the other comes.)
#if HLDS_WITH(OPFOR)
        constexpr int kGroups[] = {kDemoBootCamp};
#else
        constexpr int kGroups[] = {kDemoUplink, kDemoHazard};
#endif
        for (const int group : kGroups)
        {
            int tracks[kDemoMapsMost * kDemoTracksMost];
            const int count = demoTracks(group, tracks);
            demoOffer(group, tracks, count);
        }
        return true;
    }

    void NetGame::demoStop()
    {
        for (int s = 0; s < DemoServer::kStreams; ++s)
            demoClose(s);
        demoServer_ = DemoServer();
        demoLiveNow_ = false;
        for (int c = 0; c < kNetPlayers; ++c)
            demoWriteDrop(c);
        demoLetGo();
    }

    void NetGame::demoWriteDrop(int c)
    {
        DemoWrite &write = demoWrites_[c];
        if (write.file != nullptr)
        {
            std::fclose(write.file);
            std::remove((write.path + ".new").c_str());
        }
        write = DemoWrite();
        demoWriting_ = demoWriting_ == c ? 0 : demoWriting_;
        std::free(demoTakers_[c].room);
        demoTakers_[c] = DemoUpTaker();
    }

    bool NetGame::demoRow(int row, char *line, int room, int &bars)
    {
        const char *const *maps = netDemoMaps(match_.rules.demo);
        for (int c = 1; c < kNetPlayers; ++c)
        {
            if (!netHere(match_, c) || row-- != 0)
                continue;
            bars = this->bars(c);
            const char *map = demoMapOf_[c] != 0 ? maps[demoMapOf_[c] - 1] : "";
            const int percent = demoTokens_[c] != 0 ? demoServer_.percentOf(demoTokens_[c]) : -1;
            if (demoTokens_[c] != 0 && percent < 0)
                std::snprintf(line, static_cast<std::size_t>(room), "%.11s  %s  playing", match_.names[c], map);
            else if (percent >= 0)
                std::snprintf(line, static_cast<std::size_t>(room), "%.11s  %s  %d%%", match_.names[c], map, percent);
            else if (!isDSiMode() || !setRow(c, line, room))
                std::snprintf(line, static_cast<std::size_t>(room), "%.11s  joining", match_.names[c]);
            return true;
        }
        return false;
    }

    /// ... of a console that keeps the files: how far its copy is. False: it
    /// has said nothing of one, or is to have none.
    HL_TWL_CODE bool NetGame::setRow(int c, char *line, int room)
    {
        int permille = 0;
        const std::uint8_t stands = dlhost::stands(c, permille);
        if (stands == DlGiving::kUnheard || stands == kMapHaveCannot)
            return false;
        std::snprintf(line, static_cast<std::size_t>(room),
                      uiText(stands == kMapHaveYes             ? ui::txt::demos::All
                             : stands == kMapHaveNoRoom        ? ui::txt::demos::NoRoom
                             : stands == kMapHaveChecking      ? ui::txt::demos::Asked
                             : dlhost::playable(permille)      ? ui::txt::demos::Playable
                                                               : ui::txt::demos::Copying),
                      match_.names[c], permille / 10);
        return true;
    }

    std::string NetGame::demoFolder(int c) const
    {
        char name[48];
        std::snprintf(name, sizeof(name), "demo/%s/%08lx/", kAirGroupNames[match_.rules.demo],
                      static_cast<unsigned long>(demoIds_[c]));
        return global.savesDir() + name;
    }

    std::string NetGame::demoFilePath(int c, std::uint32_t what) const
    {
        char name[16];
        std::snprintf(name, sizeof(name), "%08lx", static_cast<unsigned long>(what));
        return demoFolder(c) + name;
    }

    HL_OVL_CODE(front) bool NetGame::demoRoomFor(int c) const
    {
        const std::string folder = demoFolder(c);
        if (DIR *dir = opendir(folder.c_str()))
        {
            closedir(dir);
            return true;
        }
        int kept = 0;
        if (DIR *dir = opendir((global.savesDir() + "demo/" + kAirGroupNames[match_.rules.demo]).c_str()))
        {
            while (const dirent *entry = readdir(dir))
                kept += entry->d_name[0] != '.' ? 1 : 0;
            closedir(dir);
        }
        return kept < kDemoGuestsMost;
    }

    void NetGame::demoHello(const NetEvent &event)
    {
        const int c = event.from;
        if (c < 1 || c >= kNetPlayers)
            return;
        // (Known by the address the radio heard it from, the same four bytes
        // of it the console says: one cannot say it is another, and have its
        // progress. Online, where there is none, by what it says.)
        demoIds_[c] = consoleId(c);
        if (demoIds_[c] == 0)
            demoIds_[c] = static_cast<std::uint16_t>(event.v[0]) | static_cast<std::uint32_t>(static_cast<std::uint16_t>(event.v[1])) << 16;
        demoMade_[c] = false;
        // Its progress let go of: at the end of the demo, or to begin again.
        // (Not its slots: those it keeps until it puts another save there.)
        if (event.a == 1)
        {
            const std::string folder = demoFolder(c);
            if (DIR *dir = opendir(folder.c_str()))
            {
                while (const dirent *entry = readdir(dir))
                {
                    if (demoRunFile(entry->d_name))
                        std::remove((folder + entry->d_name).c_str());
                }
                closedir(dir);
            }
            return;
        }
        demoSlots(c, event.a);
    }

    HL_OVL_GATED void NetGame::demoSlots(int c, int ask)
    {
#if HL_OVL_COUNT > 0
        // (Only while serving a demo, with no map up: the console asks again.)
        if (!ovl::tryLoad(ovl::Id::Front))
            return;
#endif
        HL_OVL_GATE(Front);
        demoSlotsBody(c, ask);
    }

    HL_OVL_CODE(front) void NetGame::demoSlotsBody(int c, int ask)
    {
        // Slot `ask - 2` to be loaded: its maps the run's, before the console
        // asks for its save. (Said once it is read, and when it is read
        // again: the same files copied again.)
        if (ask >= 2 && ask < 2 + kDemoSlots)
        {
            demoSlotBack(demoFolder(c), ask - 2);
            return;
        }
        demoHaveSay(c);
    }

    HL_OVL_CODE(front) void NetGame::demoHaveSay(int c)
    {
        // Whether its progress is held, and what is in its slots.
        std::FILE *file = std::fopen(demoFilePath(c, kDemoFileAuto).c_str(), "rb");
        if (file != nullptr)
            std::fclose(file);
        const std::string folder = demoFolder(c);
        const int group = match_.rules.demo;
        match_.host().out.add(netEvent(NetEventType::DemoHave, c, file != nullptr ? 1 : 0, demoSlotWord(folder, 0, group),
                                       demoSlotWord(folder, 1, group), demoSlotWord(folder, 2, group)));
    }

    HL_OVL_GATED void NetGame::demoUpHeard(int from, const std::uint8_t *bytes, int size)
    {
#if HL_OVL_COUNT > 0
        // (Only while serving a demo, with no map up; a word heard
        // otherwise, a map holding the memory, is let go.)
        if (!ovl::tryLoad(ovl::Id::Front))
            return;
#endif
        HL_OVL_GATE(Front);
        demoUpHeardBody(from, bytes, size);
    }

    HL_OVL_CODE(front) void NetGame::demoUpHeardBody(int from, const std::uint8_t *bytes, int size)
    {
        DemoUpHead head;
        if (from < 1 || from >= kNetPlayers || demoIds_[from] == 0 || !demoUpRead(bytes, size, head) ||
            head.total > kDemoFileMost || !demoFileAllowed(match_.rules.demo, head.what))
            return;
        // (One being written: answered once it is -- demoWriteStep.)
        if (demoWrites_[from].stage != 0)
            return;
        DemoUpTaker &taker = demoTakers_[from];
        if (!taker.taking(head))
        {
            // (A console the host keeps nothing for yet, with as many kept
            // as it keeps: not kept, and never said to have come.)
            if (!demoMade_[from] && !demoRoomFor(from))
                return;
            std::free(taker.room);
            taker = DemoUpTaker();
            auto *room = static_cast<std::uint8_t *>(std::malloc(head.total > 0 ? head.total : 1));
            if (room == nullptr)
                return;
            taker.open(head, room);
        }
        if (taker.take(head))
        {
            // Whole and checked: written in the frames to come, and only then
            // said to have come.
            DemoWrite &write = demoWrites_[from];
            write.stage = 1;
            write.folder = demoFolder(from);
            write.path = demoFilePath(from, head.what);
            return;
        }
        std::uint8_t ack[32];
        const std::uint32_t upTo = taker.whole && taker.what == head.what ? head.total : taker.upTo;
        const int length = demoAckWrite(from, head.what, head.crc, upTo, ack, sizeof(ack));
        if (length > 0)
            netlink::send(ack, length);
    }

    HL_OVL_CODE(front) void NetGame::demoWriteStep()
    {
        // One console's file at a time, a step a frame.
        int c = demoWriting_;
        for (int n = 1; c == 0 && n < kNetPlayers; ++n)
            c = demoWrites_[n].stage == 1 ? n : 0;
        if (c == 0)
            return;
        demoWriting_ = c;
        DemoWrite &write = demoWrites_[c];
        DemoUpTaker &taker = demoTakers_[c];
        const std::string fresh = write.path + ".new";
        if (write.stage == 1)
        {
            if (!demoMade_[c])
            {
                mkdir((global.savesDir() + "demo").c_str(), 0777);
                mkdir((global.savesDir() + "demo/" + kAirGroupNames[match_.rules.demo]).c_str(), 0777);
                mkdir(write.folder.substr(0, write.folder.size() - 1).c_str(), 0777);
                demoMade_[c] = true;
            }
            write.file = std::fopen(fresh.c_str(), "wb");
            write.at = 0;
            write.stage = 2;
            // (It is not said to have come, and comes again.)
            if (write.file == nullptr)
                demoWriteDrop(c);
            return;
        }
        if (write.stage == 2)
        {
            constexpr std::uint32_t kPiece = 16 * 1024;
            const std::uint32_t count = taker.total - write.at < kPiece ? taker.total - write.at : kPiece;
            bool good = std::fwrite(taker.room + write.at, 1, count, write.file) == count;
            write.at += count;
            if (good && write.at < taker.total)
                return;
            good = std::fclose(write.file) == 0 && good;
            write.file = nullptr;
            // It takes the place of the last.
            if (good)
            {
                std::remove(write.path.c_str());
                good = std::rename(fresh.c_str(), write.path.c_str()) == 0;
            }
            if (!good)
            {
                std::remove(fresh.c_str());
                demoWriteDrop(c);
                return;
            }
            // (A slot's: the maps left so far kept with it, one a frame.)
            if (demoSlotFile(taker.what))
            {
                write.stage = 3;
                write.map = 0;
                return;
            }
        }
        else if (write.stage == 3)
        {
            if (demoSlotKeepStep(write.folder, static_cast<int>(taker.what - kDemoFileSlot1), match_.rules.demo, write.map))
            {
                ++write.map;
                return;
            }
            // (... and the console told what its slots hold now.)
            demoHaveSay(c);
        }
        // Written: let go of, and said to have come.
        std::free(taker.room);
        taker.room = nullptr;
        write = DemoWrite();
        demoWriting_ = 0;
        std::uint8_t ack[32];
        const int length = demoAckWrite(c, taker.what, taker.crc, taker.total, ack, sizeof(ack));
        if (length > 0)
            netlink::send(ack, length);
    }

    HL_OVL_GATED void NetGame::demoHeard(const NetEvent &event)
    {
#if HL_OVL_COUNT > 0
        // (Only while serving a demo, with no map up; a word heard
        // otherwise, a map holding the memory, is let go.)
        if (!ovl::tryLoad(ovl::Id::Front))
            return;
#endif
        HL_OVL_GATE(Front);
        demoHeardBody(event);
    }

    HL_OVL_CODE(front) void NetGame::demoHeardBody(const NetEvent &event)
    {
        const int c = event.from;
        if (c < 1 || c >= kNetPlayers)
            return;
        const std::uint32_t map = static_cast<std::uint16_t>(event.v[0]) | static_cast<std::uint32_t>(static_cast<std::uint16_t>(event.v[1])) << 16;
        const std::uint32_t from = static_cast<std::uint16_t>(event.v[2]) | static_cast<std::uint32_t>(static_cast<std::uint16_t>(event.v[3])) << 16;
        // A family of the game's, as the child has them apart (Families.cpp,
        // GuestLoad's demoGetFamily): asked for past the track numbers.
        if (event.v[4] >= 0x100)
        {
            const int f = event.v[4] - 0x100;
            const char *path = f > kFamilyCore && f < kFamilyCount ? families::sentPath(static_cast<GameFamily>(f)) : nullptr;
            if (path == nullptr || nameHash(kFamilyNames[f]) != map)
                return;
            if (demoFamilyLength_[f] == 0)
                demoFamilyLength_[f] = demoFileLength(path);
            if (demoFamilyLength_[f] == 0)
                return;
            // (Its checksum worked out in the frames to come: it asks again.)
            if (demoFamilyCrc_[f] == 0)
            {
                demoAsked_ |= 1u << (8 + f);
                return;
            }
            demoTokens_[c] = match_.host().clients[c].token;
            if (from == 0xFFFFFFFFu)
            {
                demoServer_.lost(demoTokens_[c]);
                return;
            }
            demoServer_.want(demoTokens_[c], c, map, true, from, kFamilyNames[f], demoFamilyLength_[f],
                             demoFamilyCrc_[f], static_cast<std::uint16_t>(0x400 | f), AirStream::Library);
            return;
        }
        // A track of the music: one of those the demo's maps play.
        if (event.v[4] != 0)
        {
            for (DemoTrack &track : demoTracks_)
            {
                if (track.track != event.v[4] || track.length == 0 || track.pairs == 0)
                    continue;
                char name[kAirNameBytes];
                demoTrackName(track.track, name, sizeof(name));
                if (nameHash(name) != map)
                    return;
                demoTokens_[c] = match_.host().clients[c].token;
                // (Its music stopped: its track alone let go of.)
                if (from == 0xFFFFFFFFu)
                {
                    demoServer_.lost(demoTokens_[c], true);
                    return;
                }
                demoServer_.want(demoTokens_[c], c, map, true, from, name, track.length, track.pairs,
                                 static_cast<std::uint16_t>(0x200 | track.track), AirStream::Music);
                return;
            }
            return;
        }
        const char *const *maps = netDemoMaps(match_.rules.demo);
        for (int m = 0; m < kDemoMapsMost && maps[m] != nullptr; ++m)
        {
            if (nameHash(maps[m]) != map)
                continue;
            demoTokens_[c] = match_.host().clients[c].token;
            // (What it is playing: whose textures it will ask for. All of it
            // held already: that is all it says.)
            if (event.a != 0)
                demoMapOf_[c] = static_cast<std::uint8_t>(m + 1);
            if (from == 0xFFFFFFFFu)
            {
                demoServer_.lost(demoTokens_[c]);
                return;
            }
            // What it is said to come to, worked out in the frames after it is
            // first asked for (or before: demoPrepFrame). It asks again.
            if (demoCrc_[m] == 0)
            {
                if (demoLength_[m] != 0)
                    demoAsked_ |= 1u << m;
                return;
            }
            demoServer_.want(demoTokens_[c], c, map, event.a != 0, from, maps[m], demoLength_[m], demoCrc_[m],
                             static_cast<std::uint16_t>(m + 1));
            return;
        }
    }

    void NetGame::demoClose(int stream)
    {
        if (demoFile_[stream] != nullptr)
            std::fclose(demoFile_[stream]);
        if (demoBank_[stream] != nullptr)
            std::fclose(demoBank_[stream]);
        demoFile_[stream] = demoBank_[stream] = nullptr;
        demoFileMap_[stream] = 0;
        demoFileGuest_[stream] = 0;
        demoAheadBytes_[stream] = 0;
    }

    HL_OVL_CODE(front) bool NetGame::demoRead(int stream, std::uint32_t at, std::uint8_t *to, int count)
    {
        // A map held whole (a DSi's): from memory.
        const char *const *maps = netDemoMaps(match_.rules.demo);
        for (int m = 0; m < kDemoMapsMost && maps[m] != nullptr; ++m)
        {
            if (demoRam_[m] == nullptr || nameHash(maps[m]) != demoFileMap_[stream])
                continue;
            if (at + static_cast<std::uint32_t>(count) > demoLength_[m])
                return false;
            std::memcpy(to, demoRam_[m] + at, static_cast<std::size_t>(count));
            return true;
        }
        // Else from the card, a block read ahead of what is sent: one long
        // read, not a seek and a short read for each piece.
        const std::uint32_t length = demoServer_.streams[stream].air.length;
        std::uint8_t *&ahead = demoAhead_[stream];
        if (ahead == nullptr)
            ahead = static_cast<std::uint8_t *>(std::malloc(kDemoAhead));
        if (ahead == nullptr)
            return demoReadCard(stream, at, to, count);
        if (at + static_cast<std::uint32_t>(count) > length)
            return false;
        if (at < demoAheadAt_[stream] || at + static_cast<std::uint32_t>(count) > demoAheadAt_[stream] + demoAheadBytes_[stream])
        {
            const std::uint32_t bytes = length - at < kDemoAhead ? length - at : kDemoAhead;
            demoAheadBytes_[stream] = 0;
            if (!demoReadCard(stream, at, ahead, static_cast<int>(bytes)))
                return false;
            demoAheadAt_[stream] = at;
            demoAheadBytes_[stream] = bytes;
        }
        std::memcpy(to, ahead + (at - demoAheadAt_[stream]), static_cast<std::size_t>(count));
        return true;
    }

    bool NetGame::demoReadCard(int stream, std::uint32_t at, std::uint8_t *to, int count)
    {
        // The first file; the gap to the bank, nothing; then the bank.
        const std::uint32_t guest = demoFileGuest_[stream];
        const std::uint32_t bankAt = demoBankAt(guest);
        while (count > 0)
        {
            std::FILE *file = nullptr;
            std::uint32_t inFile = 0, left = 0;
            if (at < guest)
            {
                file = demoFile_[stream];
                inFile = at;
                left = guest - at;
            }
            else if (at < bankAt || demoBank_[stream] == nullptr)
            {
                if (demoBank_[stream] == nullptr)
                    return false; // (past the end of a track)
                const std::uint32_t gap = bankAt - at;
                const int zeros = static_cast<int>(gap) < count ? static_cast<int>(gap) : count;
                std::memset(to, 0, static_cast<std::size_t>(zeros));
                to += zeros;
                at += static_cast<std::uint32_t>(zeros);
                count -= zeros;
                continue;
            }
            else
            {
                file = demoBank_[stream];
                inFile = at - bankAt;
                left = 0x7FFFFFFF;
            }
            const int step = static_cast<int>(left) < count ? static_cast<int>(left) : count;
            if (std::fseek(file, static_cast<long>(inFile), SEEK_SET) != 0 ||
                std::fread(to, 1, static_cast<std::size_t>(step), file) != static_cast<std::size_t>(step))
                return false;
            to += step;
            at += static_cast<std::uint32_t>(step);
            count -= step;
        }
        return true;
    }

    HL_OVL_CODE(front) bool NetGame::demoPrepBegin(int what, std::uint8_t *to)
    {
        std::string path;
        if (what >= 0x100)
        {
            const char *family = families::sentPath(static_cast<GameFamily>(what - 0x100));
            if (family == nullptr)
                return false;
            path = family;
        }
        else
            path = global.gamePath(std::string("air/") + netDemoMaps(match_.rules.demo)[what] + ".dsi.hgs");
        demoPrep_ = DemoPrep();
        if (to == nullptr)
        {
            demoPrep_.chunk = static_cast<std::uint8_t *>(std::malloc(kDemoPrepChunk));
            if (demoPrep_.chunk == nullptr)
                return false;
        }
        demoPrep_.file = std::fopen(path.c_str(), "rb");
        if (demoPrep_.file == nullptr)
        {
            std::free(demoPrep_.chunk);
            demoPrep_.chunk = nullptr;
            return false;
        }
        demoPrep_.what = what;
        demoPrep_.crc = kCrcStart;
        demoPrep_.to = to;
        demoPrep_.bankNext = what < 0x100;
        return true;
    }

    HL_OVL_CODE(front) void NetGame::demoPrepEnd(bool good)
    {
        DemoPrep &prep = demoPrep_;
        if (prep.file != nullptr)
            std::fclose(prep.file);
        std::free(prep.chunk);
        const int what = prep.what;
        if (what >= 0x100)
        {
            if (good)
                demoFamilyCrc_[what - 0x100] = crc32Finish(prep.crc);
            demoAsked_ &= ~(1u << (8 + what - 0x100));
        }
        else
        {
            if (good)
                demoCrc_[what] = crc32Finish(prep.crc);
            if (good && prep.to != nullptr)
                demoRam_[what] = prep.to;
            else
                std::free(prep.to);
            demoAsked_ &= ~(1u << what);
        }
        prep = DemoPrep();
    }

    HL_OVL_CODE(front) void NetGame::demoPrepFrame()
    {
        DemoPrep &prep = demoPrep_;
        if (prep.file == nullptr)
        {
            // What a console waits for, first; then (a DSi) the maps they
            // are on and come to next, held whole.
            for (int bit = 0; bit < 32; ++bit)
            {
                if (((demoAsked_ >> bit) & 1) == 0)
                    continue;
                const int what = bit < 8 ? bit : 0x100 + bit - 8;
                int map = bit;
                std::uint8_t *to = bit < 8 && global.isDSi ? demoRamNext(map) : nullptr;
                if (!demoPrepBegin(what, to))
                {
                    std::free(to);
                    demoAsked_ &= ~(1u << bit);
                }
                return;
            }
            // (Not every frame: room is looked for, the heap gone through.)
            if ((ticks_ & 31) != 0)
                return;
            int map = -1;
            std::uint8_t *to = global.isDSi ? demoRamNext(map) : nullptr;
            if (to != nullptr && !demoPrepBegin(map, to))
                std::free(to);
            return;
        }
        // Up to 32 KB a frame (into memory, in one read): the file's part,
        // then (a map's) the gap to its bank, nothing, and the bank -- as it
        // is sent.
        const int m = prep.what;
        const std::uint32_t most = m >= 0x100 ? demoFamilyLength_[m - 0x100] : demoLength_[m];
        for (std::uint32_t budget = 32 * 1024; budget > 0;)
        {
            const std::uint32_t end = prep.bankNext ? demoGuest_[m] : most;
            if (prep.at >= end)
            {
                if (!prep.bankNext)
                {
                    demoPrepEnd(prep.at == most);
                    return;
                }
                std::fclose(prep.file);
                prep.file = nullptr;
                prep.bankNext = false;
                const std::uint32_t gap = demoBankAt(prep.at) - prep.at;
                std::uint8_t *zeros = prep.to != nullptr ? prep.to + prep.at : prep.chunk;
                std::memset(zeros, 0, gap);
                prep.crc = crc32Update(prep.crc, zeros, gap);
                prep.at += gap;
                prep.file = std::fopen(
                    global.gamePath(std::string("air/") + netDemoMaps(match_.rules.demo)[m] + ".dsi.bank").c_str(), "rb");
                if (prep.file == nullptr)
                {
                    demoPrepEnd(false);
                    return;
                }
                continue;
            }
            std::uint32_t want = end - prep.at < budget ? end - prep.at : budget;
            want = prep.to == nullptr && want > kDemoPrepChunk ? kDemoPrepChunk : want;
            budget -= want;
            std::uint8_t *into = prep.to != nullptr ? prep.to + prep.at : prep.chunk;
            if (std::fread(into, 1, want, prep.file) != want)
            {
                demoPrepEnd(false);
                return;
            }
            prep.crc = crc32Update(prep.crc, into, want);
            prep.at += want;
        }
    }

    TWL_CODE __attribute__((noinline)) std::uint8_t *NetGame::demoRamNext(int &map)
    {
        // The maps the consoles are on, and the next of each; none on one
        // yet: the first. (`map` given: that one, if it is one of them.)
        const char *const *maps = netDemoMaps(match_.rules.demo);
        unsigned wanted = 0;
        for (int c = 1; c < kNetPlayers; ++c)
        {
            const int on = demoMapOf_[c] - 1;
            if (on < 0)
                continue;
            wanted |= 1u << on;
            if (on + 1 < kDemoMapsMost && maps[on + 1] != nullptr)
                wanted |= 1u << (on + 1);
        }
        // (One asked for, besides.)
        wanted |= map >= 0 ? 1u << map : 0u;
        wanted = wanted != 0 ? wanted : 1u;
        int next = -1;
        for (int m = 0; m < kDemoMapsMost && maps[m] != nullptr && next < 0; ++m)
        {
            if (((wanted >> m) & 1) != 0 && demoRam_[m] == nullptr && demoLength_[m] != 0 && (map < 0 || map == m))
                next = m;
        }
        if (next < 0)
            return nullptr;
        // Room for it, 2 MB kept besides: what no console is on or coming to
        // makes way.
        constexpr std::size_t kKeep = 2 * 1024 * 1024;
        const auto room = [] { return global.heapHeadroom() + static_cast<std::size_t>(mallinfo().fordblks); };
        for (int m = 0; m < kDemoMapsMost && room() < demoLength_[next] + kKeep; ++m)
        {
            if (demoRam_[m] != nullptr && ((wanted >> m) & 1) == 0)
            {
                std::free(demoRam_[m]);
                demoRam_[m] = nullptr;
            }
        }
        if (room() < demoLength_[next] + kKeep)
            return nullptr;
        map = next;
        return static_cast<std::uint8_t *>(std::malloc(demoLength_[next]));
    }

    void NetGame::demoLetGo()
    {
        if (demoPrep_.file != nullptr)
            std::fclose(demoPrep_.file);
        std::free(demoPrep_.to);
        std::free(demoPrep_.chunk);
        demoPrep_ = DemoPrep();
        demoAsked_ = 0;
        for (std::uint8_t *&ram : demoRam_)
        {
            std::free(ram);
            ram = nullptr;
        }
        for (int s = 0; s < DemoServer::kStreams; ++s)
        {
            std::free(demoAhead_[s]);
            demoAhead_[s] = nullptr;
            demoAheadBytes_[s] = 0;
        }
    }

    HL_OVL_GATED int NetGame::demoFrame()
    {
#if HL_OVL_COUNT > 0
        // (Only while serving a demo, with no map up; a word heard
        // otherwise, a map holding the memory, is let go.)
        if (!ovl::tryLoad(ovl::Id::Front))
            return 0;
#endif
        HL_OVL_GATE(Front);
        return demoFrameBody();
    }

    HL_OVL_CODE(front) int NetGame::demoFrameBody()
    {
        demoWriteStep();
        demoPrepFrame();
        // Who has gone is kept for when they come back, and not sent to.
        const unsigned present = netlink::clients();
        for (int c = 1; c < kNetPlayers; ++c)
        {
            if (!((present >> c) & 1) && demoTokens_[c] != 0)
            {
                demoServer_.lost(demoTokens_[c]);
                demoTokens_[c] = 0;
                demoMapOf_[c] = 0;
            }
        }
        demoServer_.frame();
        if (air_.sending())
            return 0; // (the lobby's frames send it)
        int sent = 0;
        demoLiveNow_ = false;
        std::uint8_t piece[kAirPiece];
        std::uint8_t bytes[kNetCmdBytes];
        int stream;
        std::uint32_t index;
        bool textures = false;
        for (const FetchHost::Sending &sending : fetch_.sending)
            textures = textures || sending.on;
        const int room = netlink::sendRoom(kAirServeFrames);
        for (int n = 0; n < room && demoServer_.next(stream, index); ++n)
        {
            // (What is only being got ready waits for what is being looked at.)
            const bool live = demoServer_.streamIsLive(stream);
            if (textures && !live)
                break;
            demoLiveNow_ = demoLiveNow_ || live;
            const AirSender &air = demoServer_.streams[stream].air;
            if (demoFileMap_[stream] != demoServer_.streams[stream].map)
            {
                demoClose(stream);
                demoFileMap_[stream] = demoServer_.streams[stream].map;
                if (air.stream == AirStream::Music)
                {
                    const int track = (air.name[5] - '0') * 10 + (air.name[6] - '0');
                    demoFile_[stream] = std::fopen(demoTrackPath(track).c_str(), "rb");
                    demoFileGuest_[stream] = air.length;
                }
                else if (air.stream == AirStream::Library)
                {
                    // (Its name is the family's: kFamilyNames.)
                    const char *path = nullptr;
                    for (int f = kFamilyBoss; f < kFamilyCount; ++f)
                        path = std::strcmp(air.name, kFamilyNames[f]) == 0 ? families::sentPath(static_cast<GameFamily>(f)) : path;
                    demoFile_[stream] = path != nullptr ? std::fopen(path, "rb") : nullptr;
                    demoFileGuest_[stream] = air.length;
                }
                else
                {
                    const std::string path = global.gamePath(std::string("air/") + air.name);
                    demoFile_[stream] = std::fopen((path + ".dsi.hgs").c_str(), "rb");
                    demoBank_[stream] = std::fopen((path + ".dsi.bank").c_str(), "rb");
                    demoFileGuest_[stream] = demoFileLength(path + ".dsi.hgs");
                    if (demoBank_[stream] == nullptr)
                        demoClose(stream);
                }
            }
            if (demoFile_[stream] == nullptr)
                break;
            const int count = air.pieceBytes(index);
            if (!demoRead(stream, index * kAirPiece, piece, count))
                break;
            const int size = air.piece(index, piece, count, bytes);
            if (size > 0)
            {
                netlink::send(bytes, size);
                ++sent_;
                ++sent;
            }
        }
        return sent;
    }
#else
    HL_FULL_CODE void NetGame::playAlone(int group)
    {
        match_.rules.demo = static_cast<std::uint8_t>(group);
        alone_ = true;
        phase_ = Phase::Lobby;
        files::savesBegin(group);
        aloneLook();
    }

    HL_FULL_CODE void NetGame::aloneLook() { demoKnown_ = files::savesHeld(demoSlots_) ? 1 : 0; }

    HL_FULL_CODE void NetGame::demoHello(int ask)
    {
        if (alone_)
        {
            // (What a host would do of it.)
            guest::demoSent();
            if (ask == 1)
                files::saveAgain();
            else if (ask >= 2)
                files::saveBack(ask - 2);
            aloneLook();
            return;
        }
        std::uint8_t mac[6];
        netlink::address(mac);
        netSay(match_, netEvent(NetEventType::DemoHello, ask, static_cast<std::int16_t>(mac[2] | mac[3] << 8),
                                static_cast<std::int16_t>(mac[4] | mac[5] << 8)));
    }

    HL_FULL_CODE void NetGame::demoFile(std::uint32_t what)
    {
        fetchAsk(FetchFrom::DemoSave, what);
    }

    HL_FULL_CODE void NetGame::demoAsk(std::uint32_t map, bool now, std::uint32_t from, int track)
    {
        if (alone_)
            return;
        netSay(match_, netEvent(NetEventType::DemoWant, now ? 1 : 0, static_cast<std::int16_t>(map & 0xFFFF),
                                static_cast<std::int16_t>(map >> 16), static_cast<std::int16_t>(from & 0xFFFF),
                                static_cast<std::int16_t>(from >> 16), track));
    }
#endif

    bool NetGame::votePage() const
    {
        return match_.vote.count > 1 && match_.vote.open;
    }

    bool NetGame::voteOn() const
    {
        return !match_.playing && match_.vote.count > 1;
    }

    void NetGame::voteRedrawn()
    {
        for (int &drawn : voteRowDrawn_)
            drawn = -1;
    }

    int NetGame::voteLastsMs() const
    {
        return match_.rules.voteSeconds * 1000;
    }

    int NetGame::voteSecondsLeft() const
    {
        const int left = voteOpenedAt_ + voteLastsMs() - voteMs_;
        return left > 0 ? (left + 999) / 1000 : 0;
    }

    void NetGame::voteLetGo()
    {
        // (Its pictures' colours are not for what comes next on those cells.)
        touchCanvas.listOff();
        if (voteShown_)
            touchCanvas.untintAll();
        voteShown_ = false;
        for (int n = 0; n < NetVotePictures::kPlaces; ++n)
        {
            std::free(voteData_[n]);
            voteData_[n] = nullptr;
            voteBytes_[n] = 0;
        }
        votePictures_ = NetVotePictures();
        voteNone_ = 0;
        voteRedrawn();
        voteSent_ = 0;
        voteMs_ = voteOpenedAt_ = 0;
    }

    void NetGame::voteKeep(int map, std::uint8_t *data, std::uint32_t bytes)
    {
        int shown[kNetVoteRows];
        for (int r = 0; r < kNetVoteRows; ++r)
            shown[r] = bottomScreen.voteRowMap(r);
        const int place = votePictures_.room(shown, kNetVoteRows);
        if (place < 0 || votePictures_.find(map) >= 0)
        {
            std::free(data);
            return;
        }
        std::free(voteData_[place]);
        voteData_[place] = data;
        voteBytes_[place] = bytes;
        votePictures_.slot[place] = static_cast<std::int8_t>(map);
        votePictures_.touch(place);
    }

    HL_OVL_GATED void NetGame::voteFrame(int ms)
    {
        // (Every frame of the lobby asks: no vote, nothing read in.)
        if (match_.vote.count <= 1)
            return;
        HL_MATCH_WORK();
        voteFrameBody(ms);
    }

    HL_OVL_CODE(match) void NetGame::voteFrameBody(int ms)
    {
        NetVote &vote = match_.vote;
        voteMs_ += ms;
        if (!isHost() && !vote.open)
            voteOpenedAt_ = voteMs_;
        // The pictures of what is on the screen, and of what is a slide away:
        // asked for until they come, or the host says there is none.
        if (vote.open && voteShown_)
        {
            int shown[kNetVoteRows];
            std::uint32_t known = voteNone_;
            for (int r = 0; r < kNetVoteRows; ++r)
                shown[r] = bottomScreen.voteRowMap(r);
            for (int n = 0; n < NetVotePictures::kPlaces; ++n)
                known |= votePictures_.slot[n] >= 0 ? 1u << votePictures_.slot[n] : 0u;
            const int wanted =
                netVoteWanted(shown, kNetVoteRows, bottomScreen.voteTop(), vote.count, known, bottomScreen.voteOrder());
            if (wanted >= 0)
            {
#ifndef HLDS_CHILD
                if (isHost())
                {
                    FetchHost::Asked asked;
                    asked.from = FetchFrom::VotePicture;
                    asked.what = static_cast<std::uint32_t>(wanted);
                    std::uint8_t *data = nullptr;
                    std::uint32_t packed = 0, raw = 0, name = 0;
                    if (fetchFind(asked, data, packed, raw, name))
                        voteKeep(wanted, data, raw > kAirNameBytes ? raw - kAirNameBytes : 0);
                    else
                        voteNone_ |= 1u << wanted;
                }
                else
#endif
                if (!takingOn_)
                    fetchAsk(FetchFrom::VotePicture, static_cast<std::uint32_t>(wanted));
            }
            // What has come, on the screen: one a frame.
            for (int r = 0; r < kNetVoteRows; ++r)
            {
                const int map = shown[r];
                const int place = map >= 0 ? votePictures_.find(map) : -1;
                if (place >= 0 && voteRowDrawn_[r] != map)
                {
                    voteRowDrawn_[r] = map;
                    votePictures_.touch(place);
                    bottomScreen.voteCard(r, voteData_[place], voteBytes_[place]);
                    break;
                }
            }
        }
#ifndef HLDS_CHILD
        if (!isHost())
            return;
        // The maps' names, a few a frame: the last first, so that who hears
        // the first knows how many there are.
        if (voteSent_ == 0 && vote.chooser >= 0)
            netSay(match_, netEvent(NetEventType::NextTurn, vote.chooser));
        for (int n = 0; n < 4 && voteSent_ < vote.count; ++n, ++voteSent_)
        {
            const int s = vote.count - 1 - voteSent_;
            NetEvent offered = netEvent(NetEventType::NextMap, s);
            std::memcpy(offered.text, vote.names[s], kNetTextBytes - 1);
            netSay(match_, offered);
            if (vote.names[s][kNetTextBytes - 1] != 0)
            {
                NetEvent rest = netEvent(NetEventType::NextMap, s | kNetVoteNameRest);
                std::memcpy(rest.text, vote.names[s] + kNetTextBytes - 1, kNetTextBytes - 1);
                netSay(match_, rest);
            }
        }
        // Who has gone has no vote.
        for (int p = 0; p < kNetPlayers; ++p)
        {
            if (((vote.voters >> p) & 1) && !netHere(match_, p))
                hldata::detail::netSayTally(match_, vote.drop(p));
        }
        const int scores = match_.playing ? match_.rules.chatSeconds * 1000 : 0;
        if (!vote.open && voteMs_ >= scores && voteSent_ >= vote.count)
        {
            vote.open = true;
            ++vote.stamp;
            voteOpenedAt_ = voteMs_;
            netSay(match_, netEvent(NetEventType::NextOpen));
        }
        if (!vote.open)
            return;
        // (The one who chooses gone: a draw, at once.)
        if (vote.decided < 0 && (voteMs_ >= voteOpenedAt_ + voteLastsMs() || vote.allVoted() || vote.voters == 0))
        {
            decideVote();
            voteDecidedAt_ = voteMs_;
        }
        if (vote.decided >= 0 && voteMs_ >= voteDecidedAt_ + kNetVoteResultMs)
        {
            if (match_.playing)
                goBackToLobby();
            else
            {
                // (Nobody has a map to leave: on to it at once.)
                nextAt_ = Global::vblanks() - kNextWaitVblanks;
                vote = NetVote();
                voteLetGo();
            }
        }
#endif
    }

    HL_OVL_CODE(match) void NetGame::vote(int slot)
    {
        netVotePick(match_, slot);
    }

#ifndef HLDS_CHILD
    void NetGame::goBackToLobby()
    {
        NetEvent over = netEvent(NetEventType::End);
        over.v[0] = 1;
        netSay(match_, over);
        lateStop();
        lobbyAsked_ = true;
    }

#if HLDS_WITH(DECAY)
    void NetGame::missionOver(const char *next)
    {
        if (!isHost() || lobbyAsked_)
            return;
        nextMap_.clear();
        if (next != nullptr)
        {
            // (HOST's mission from now on, too: START in the lobby, if they
            // stop there, begins that one.)
            std::snprintf(settings.hostMap, sizeof(settings.hostMap), "%s", next);
            sayNext(next, -1);
        }
        goBackToLobby();
    }
#endif

#if HLDS_WITH(DECAY)
    void NetGame::missionLost(const char *map)
    {
        if (!isHost() || lobbyAsked_)
            return;
        missionBack();
        missionOver(map);
    }
#endif

    void NetGame::sendAllToLobby()
    {
        if (!isHost() || lobbyAsked_)
            return;
        nextMap_.clear();
        if (match_.over)
        {
            goBackToLobby();
            return;
        }
        // (A vote before the first match: given up.)
        if (voteOn())
        {
            netSay(match_, netEvent(NetEventType::NextMap, kNetVoteCancel));
            match_.vote = NetVote();
            voteLetGo();
        }
    }

    void NetGame::sayNext(const std::string &map, int slot)
    {
        nextMap_ = map;
        NetEvent said = netEvent(NetEventType::NextDecided, slot + 1);
        std::snprintf(said.text, sizeof(said.text), "%s", nextMap_.c_str());
        netSay(match_, said);
        std::snprintf(match_.nextName, sizeof(match_.nextName), "%s", map.c_str());
        ++match_.final.stamp;
    }

    HL_OVL_CODE(match) void NetGame::decideVote()
    {
        const int slot = match_.vote.winner(match_.endDraw * 2654435761u + Global::vblanks());
        if (slot < 0)
            return;
        match_.vote.decided = static_cast<std::int8_t>(slot);
        ++match_.vote.stamp;
        sayNext(voteMaps_[slot], slot);
        std::snprintf(match_.nextName, sizeof(match_.nextName), "%s", voteMaps_[slot].c_str());
    }

    HL_OVL_GATED void NetGame::startFirstVote(int skill)
    {
        if (phase_ != Phase::Hosting || voteOn())
            return;
        HL_MATCH_WORK();
        pendingSkill_ = skill;
        nextMap_.clear();
        match_.endDraw = static_cast<std::uint16_t>(Global::vblanks());
        pendingMap_.clear();
        startVote(-1);
        // (Only the one map it could be: at once.)
        nextAt_ = Global::vblanks() - kNextWaitVblanks;
    }

    HL_OVL_CODE(match) void NetGame::startVote(int chooser)
    {
        voteLetGo();
        int candidates[64];
        const int count = netNextCandidates(mapInfo_, nameHash(pendingMap_.c_str()), guestMaps(), guestRoom(),
                                            candidates, 64);
        if (count == 0)
        {
            nextNone_ = true;
            return;
        }
        // (Nothing to choose between: that one.)
        if (count == 1)
        {
            sayNext(mapInfo_[static_cast<std::size_t>(candidates[0])].name, -1);
            return;
        }
        NetVote &vote = match_.vote;
        vote = NetVote();
        // (Every map there is -- more than it can hold, as many drawn at random.)
        vote.count = static_cast<std::uint8_t>(count <= NetVote::kMost
                                                   ? count
                                                   : netDrawSome(candidates, count, match_.endDraw * 40503u + 1u, NetVote::kMost));
        vote.chooser = static_cast<std::int8_t>(chooser);
        for (int p = 0; p < kNetPlayers; ++p)
            vote.voters = static_cast<std::uint8_t>(vote.voters | (netHere(match_, p) && (chooser < 0 || p == chooser) ? 1u << p : 0u));
        for (int s = 0; s < vote.count; ++s)
        {
            voteMaps_[s] = mapInfo_[static_cast<std::size_t>(candidates[s])].name;
            std::snprintf(vote.names[s], sizeof(vote.names[s]), "%s", voteMaps_[s].c_str());
        }
        ++vote.stamp;
    }

    HL_OVL_GATED void NetGame::chooseNext()
    {
        HL_MATCH_WORK();
        chooseNextBody();
    }

    HL_OVL_CODE(match) void NetGame::chooseNextBody()
    {
        nextChosen_ = true;
        nextMap_.clear();
        // (Who comes now waits, and plays the next one.)
        doorSet();
        netlink::admit(true);
        // (Alone, there is nobody to vote with or to take turns with: the lobby.)
        int here = 0;
        for (int p = 0; p < kNetPlayers; ++p)
            here += netHere(match_, p) ? 1 : 0;
        if (here <= 1 && match_.rules.nextMode != kNextRotation)
            return;
        if (match_.rules.nextMode == kNextVote)
        {
            startVote(-1);
            return;
        }
        if (match_.rules.nextMode == kNextWinner)
        {
            startVote(netWinnerChooser(match_.final, match_.rules.teams()));
            return;
        }
        if (match_.rules.nextMode == kNextTurns)
        {
            unsigned here = 0;
            for (int p = 0; p < kNetPlayers; ++p)
                here |= netHere(match_, p) ? 1u << p : 0u;
            turn_ = netNextSeat(turn_, here);
            startVote(turn_);
            return;
        }
        if (match_.rules.nextMode != kNextRotation)
            return;
        const int at = netNextRotation(mapInfo_, settings.rotation, settings.rotationCount, nameHash(pendingMap_.c_str()),
                                       guestMaps(), guestRoom());
        if (at < 0)
        {
            nextNone_ = true;
            return;
        }
        sayNext(mapInfo_[static_cast<std::size_t>(at)].name, -1);
    }

    bool NetGame::nextDue(std::string &map)
    {
        // (And for one the last match ended on, on its way into it.)
        if (phase_ != Phase::Hosting || nextMap_.empty() || Global::vblanks() - nextAt_ < kNextWaitVblanks || lateOut_ != 0)
            return false;
        map = nextMap_;
        return true;
    }

    void NetGame::startNext(const std::string &map, int fragLimit, int minuteLimit)
    {
        match_.vote = NetVote();
        voteLetGo();
        start(map, fragLimit, minuteLimit, pendingSkill_);
        nextMap_.clear();
    }

    void NetGame::dropNext()
    {
        nextMap_.clear();
#if HLDS_WITH(DECAY)
        missionFrom_ = -1;
#endif
        hostChanged();
    }

    bool NetGame::nextNone()
    {
        const bool was = nextNone_;
        nextNone_ = false;
        return was;
    }
#endif

    bool NetGame::lobbyAsked()
    {
        if (phase_ != Phase::Playing || !lobbyAsked_)
            return false;
        lobbyAsked_ = false;
        overMs_ = 0;
        // (Asked once: the next is the next match's.)
        match_.over = false;
        return true;
    }

    void NetGame::toLobby()
    {
        if (phase_ != Phase::Playing)
            return;
        effectDraw.dropSprays();
        starting_ = goAsked_ = cancelled_ = lobbyAsked_ = false;
        match_.vote = NetVote();
        voteLetGo();
        match_.playing = false;
        match_.over = false;
        match_.firstActor = -1;
        match_.passedCount = 0;
        phase_ = isHost() ? Phase::Hosting : Phase::Lobby;
        // (The pictures asked for again: a console sent the game let go of
        // them for the match.)
        pictureNext_ = 0;
#ifndef HLDS_CHILD
        // (The places held for those whose link was lost: free again.)
        if (isHost())
        {
            releaseHeld();
            doorSet();
            // (Who came during the match, and watched it: to play the next,
            // while there is a place.)
            for (int c = 1; c < kNetPlayers; ++c)
            {
                if ((lateIn_ >> c) & 1)
                    hldata::detail::netSetWatch(match_, c, false);
            }
            lateIn_ = 0;
        }
#endif
        // (The host takes newcomers again, between matches.)
        if (isHost())
            netlink::admit(true);
#ifndef HLDS_CHILD
        nextChosen_ = false;
        nextAt_ = Global::vblanks();
#endif
    }

    bool NetGame::spray()
    {
        if (HLDS_WITH(DECAY) || phase_ != Phase::Playing || match_.steppedOut || Input::sprayWay() == kSprayOff)
            return false;
        if (!netSpray(match_, game.logic, player.state, camera.pos, camera.forward))
            return false;
        sound.ui(kUiSoundSpray, 127);
        return true;
    }

    void NetGame::used(int index)
    {
        if (phase_ == Phase::Playing)
            rules().netUsed(match_, index);
    }

    bool NetGame::notice(char *line, int room)
    {
        if (match_.warnDue)
        {
            match_.warnDue = false;
            sound.matchWarning();
            std::snprintf(line, static_cast<std::size_t>(room), "1 MINUTE REMAINING");
            return true;
        }
#ifndef HLDS_CHILD
        if (aloneSay_ && match_.noticeCount == 0 && isHost() && matchOn())
        {
            aloneSay_ = false;
            std::snprintf(line, static_cast<std::size_t>(room), "You are alone in the match");
            return true;
        }
        if (doorLine_)
        {
            doorLine_ = false;
            sound.ui(kUiSoundHudOn, 127);
            std::snprintf(line, static_cast<std::size_t>(room), "%s asks to join: PAUSE", doorName_);
            return true;
        }
#endif
        if (match_.noticeCount == 0)
            return false;
        const NetNotice notice = match_.notices[0];
        for (int n = 1; n < match_.noticeCount; ++n)
            match_.notices[n - 1] = match_.notices[n];
        --match_.noticeCount;
        auto name = [this](int p) { return p < kNetPlayers && match_.names[p][0] ? match_.names[p] : "Someone"; };
        switch (notice.type)
        {
        case NetEventType::Died:
            if (notice.other < kNetPlayers && notice.other != notice.who)
                netKillLine(line, room, name(notice.other), name(notice.who), notice.weapon);
            else
                std::snprintf(line, static_cast<std::size_t>(room), "%s died", name(notice.who));
            break;
        case NetEventType::Hello:
            std::snprintf(line, static_cast<std::size_t>(room), "%s is here", name(notice.who));
            break;
        case NetEventType::Bye:
            // (`other` 1: their link lost, their place kept for them.)
            if (notice.other == 1)
                std::snprintf(line, static_cast<std::size_t>(room), "%s lost the link", name(notice.who));
            else
                std::snprintf(line, static_cast<std::size_t>(room), "A player has left");
            break;
        case NetEventType::Quiet:
            std::snprintf(line, static_cast<std::size_t>(room), notice.other ? "%s: no signal" : "%s is back", name(notice.who));
            break;
        case NetEventType::Watch:
            if (notice.who == match_.me)
                std::snprintf(line, static_cast<std::size_t>(room), "You are watching");
            else
                std::snprintf(line, static_cast<std::size_t>(room), notice.other ? "%s watches" : "%s plays", name(notice.who));
            break;
        case NetEventType::End:
            std::snprintf(line, static_cast<std::size_t>(room), "THE MATCH IS OVER");
            break;
#if HLDS_WITH(OPFOR)
        case NetEventType::Flag:
        {
            // (`other`: the flag's team, and what happened << 2.)
            const char *flag = (notice.other & 3) == kCtfBlackMesa ? "Black Mesa" : "Opposing Force";
            static constexpr const char *kDid[4] = {"took", "dropped", "returned", "captured"};
            const int what = (notice.other >> 2) & 3;
            if (what == kNetFlagReturned && notice.who >= kNetPlayers)
                std::snprintf(line, static_cast<std::size_t>(room), "The %s flag is back", flag);
            else
                std::snprintf(line, static_cast<std::size_t>(room), "%s %s the %s flag", name(notice.who), kDid[what], flag);
            break;
        }
#endif
        default:
            line[0] = 0;
            break;
        }
        return true;
    }

    const char *NetGame::ended()
    {
        const char *why = ended_;
        ended_ = "";
        return why;
    }

    void NetGame::status(char *line, int room) const
    {
        std::snprintf(line, static_cast<std::size_t>(room), "net%d me%d o%lu i%lu x%u q%d",
                      static_cast<int>(phase_), match_.me, static_cast<unsigned long>(sent_),
                      static_cast<unsigned long>(heard_), netlink::dropped(),
                      match_.links == nullptr ? 0 : (isHost() ? match_.host().out.count : match_.client().out.count));
    }
} // namespace hlrt
#endif // HLDS_WITH(NET)

#if !HLDS_WITH(NET)
#include "net/NetGame.hpp"

namespace hlrt
{
    // (The one there is, with nothing in it: net/NetGameOff.hpp.)
    NetGame netGame;
} // namespace hlrt
#endif
