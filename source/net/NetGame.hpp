#pragma once

#include "HlAirBank.hpp"
#include "EngineObject.hpp"

// A game between consoles, on this one: the radio (NetLink) joined to the
// match (shared/HlNetGame.hpp) and to the game.
//
// frame() is called once a frame whatever is on the screen: it reads what
// has come, keeps account of who is there, and -- while no map is loaded --
// says this console's part of the lobby. With a map loaded, the game calls
// tick() after its own tick instead: that is where what the player did goes
// out and what the others did comes in.

#include <cstdio>
#include <string>
#include <vector>

#include "HlDemo.hpp"
#include "HlDemoSave.hpp"
#include "HlNetAir.hpp"
#include "HlNetGame.hpp"
#include "HlNetMaps.hpp"
#include "HlNetQuiet.hpp"
#include "net/MapShare.hpp"
#include "HlGameBuild.hpp"

#if !HLDS_WITH(NET)
// (A game's program with no games between consoles: the same interface,
// nothing behind it.)
#include "net/NetGameOff.hpp"
#else
#if HLDS_WITH(DECAY)
namespace hldata
{
    struct SaveData; // HlSave.hpp
}
#endif

namespace hlrt
{
    class NetGame
    {
    public:
        enum class Phase
        {
            Off,
            Hosting,  ///< a host, in its lobby
            Serving,  ///< ... sending the match's map to the consoles it gave the game to, before it begins
            Scanning, ///< looking for hosts
            Joining,  ///< asking one to be let in
            Lobby,    ///< a client, in the host's lobby
            Playing,  ///< a map is loaded and the match is on
        };

        Phase phase() const { return phase_; }
        bool on() const { return phase_ != Phase::Off; }
        bool playing() const { return phase_ == Phase::Playing; }
#ifdef HLDS_CHILD
        bool voiceAllowed() const { return false; } ///< (a console sent the game is never online)
        bool openMic() const { return false; }
        bool talkAllowed() const { return false; }
#else
        /// Online, in a room whose host lets its players talk: in its lobby,
        /// its votes and its matches.
        bool voiceAllowed() const { return on() && online() && match_.rules.has(hldata::kRuleVoice); }
        /// ... with the microphone open (kRuleOpenMic), not TALK held.
        bool openMic() const { return voiceAllowed() && match_.rules.has(hldata::kRuleOpenMic); }
        /// A match whose players talk holding TALK (not with the microphone
        /// open: then SPRAY is back in TALK's place).
        bool talkAllowed() const { return playing() && voiceAllowed() && !openMic(); }
#endif
        bool isHost() const { return match_.role == hldata::NetMatch::Role::Host; }
        const hldata::NetMatch &match() const { return match_; }
        hldata::NetMatch &match() { return match_; }

        /// The maps a match can be played on (the card's, by the manifest),
        /// with what is known of each.
        void setMaps(std::vector<hldata::NetMapInfo> maps)
        {
            maps_.clear();
            for (const hldata::NetMapInfo &map : maps)
                maps_.push_back(map.name);
            mapInfo_ = std::move(maps);
        }
        const std::vector<std::string> &maps() const { return maps_; }
        const std::vector<hldata::NetMapInfo> &mapInfo() const { return mapInfo_; }

        // ------------------------------------------------------------ lobby
        /// Over the Internet through the relay (NetRelay.hpp), or over the
        /// local wireless: for the next host() or scan(). The lobby and the
        /// match are the same either way.
        void setOnline(bool on);
#ifdef HLDS_CHILD
        bool online() const { return false; } ///< (a console sent the game never is)
#else
        bool online() const;
#endif
        /// Why going online could not be (null if it can), and why it failed
        /// last time.
        const char *onlineUnavailable() const;
        const char *onlineWhy() const;
        /// Online once already: the local wireless needs the game started
        /// again (NetRelay.hpp, holdsWifi).
        bool localBlocked() const;
        /// Going online, a step a frame (NetRelay.hpp: connectBegin...): 0
        /// on the way, 1 there (host() and scan() may be asked), -1 failed
        /// (onlineWhy says why). `step`: what it is doing, in words.
        void connectBegin();
        int connectStep(const char *&step);
        void connectCancel();
        bool onlineReady() const;
        /// The host: one asking to come in (online: the host decides), its
        /// ticket and name (kNetTextBytes); the same until answered.
        bool knock(int &ticket, char *name);
        void answerKnock(int ticket, bool yes);
#if HLDS_WATCHES
        /// This console's player only watches (HlNetWatch.hpp), in the match
        /// or in its lobby; asking to, or to play again; whether there is a
        /// place left to play.
        bool watching() const { return on() && hldata::netWatching(match_, match_.me); }
        void watch(bool on) { hldata::netAskWatch(match_, on); }
        bool placeLeft() const { return hldata::netPlayerCount(match_) < match_.rules.most; }
        /// ... and is out of the map, which is being watched.
        bool steppedOut() const { return playing() && match_.steppedOut; }
#else
        static constexpr bool watching() { return false; }
        static constexpr bool steppedOut() { return false; }
#endif
        /// A client's: the host is being asked whether to let it in.
        bool atDoor() const { return match_.atDoor; }
        /// Whether consoles without the game are offered it: the setting's
        /// word, and never online (nothing is sent by Download Play there).
        bool guestsOffered() const;
        /// ... and are sent their maps as they are packed for them: only those
        /// may be chosen, that the consoles there have room for. (A mission of
        /// Decay's is copied to the partner's card as it is on this one.)
        bool guestMaps() const { return !HLDS_WITH(DECAY) && guestsOffered(); }
        bool host();  ///< be a host; false if the radio would not start
        bool hostBody(); ///< (its work, in the front end's overlay)
        void hostBegun(const char *name); ///< (what is the same with no radio)
#if HLDS_WITH(DECAY) && !defined(HLDS_CHILD)
        /// A mission played by one: a host with no radio, whose other player
        /// is on this console too (HlCoopSolo.hpp). False: no memory for it.
        bool hostSolo();
        bool solo() const { return solo_ != nullptr; }
        /// The player is the other of the two from here on; false: not now.
        /// (Between two steps of the game.)
        bool soloSwitch();
#else
        static constexpr bool solo() { return false; }
#endif
        bool scan();  ///< look for hosts
        /// The hosts found so far: up to `most` of them, each a line to
        /// show ("name 2/4"), what its beacon says of the match, how strong
        /// its signal is, and what to give join().
        struct Found
        {
            char line[32];
            char name[16];
            int index;
            int players, most;
            /// What the host says of its match; `room.version` 0 if it says
            /// nothing (an older build), and another than kNetVersion if it
            /// is a build this one cannot play with.
            hldata::NetRoomInfo room;
            const char *map; ///< its map, if this card has it; else null
            int bars;        ///< 0..4
        };
        int found(Found *out, int most);
        int foundBody(Found *out, int most);
        bool join(int index);
        /// A console started by Download Play: the host is whoever started
        /// it.
        bool joinStarter();
        /// Out of it altogether: the others are told, the radio is silent.
        void leave();
        /// Out of it, `why` said in the menu (as when the host is lost): a
        /// wait that came to nothing.
        void giveUp(const char *why) { lost(why); }
        /// The host: the settings' match (its mode, its rules, its map) has
        /// changed -- to the others in the lobby, and to the beacon.
        void hostChanged();
        /// The profile was changed (PROFILE, from the lobby): said to the
        /// others again.
        void sayProfile();
        /// The team this console's player would rather be on (1, 2; 0:
        /// either). The host says which they are on.
        void askTeam(int team);
        /// How strong the link to player `p` is, in bars (0..4); -1 if it is
        /// not known (a client knows only its host's).
        int bars(int p) const;
        /// (The host's.) Whether any other console is linked to this one, be
        /// it still being sent the game.
        bool linked() const { return clientsWere_ != 0; }
#if HLDS_WITH(DECAY) && !defined(HLDS_CHILD)
        /// (The host's.) Whether the partner's console was sent the game, and
        /// has no copy of a mission on its SD card, nor on its way there.
        bool partnerLacks() const { return (clientsWere_ & guests_ & ~cardTakers_ & 2u) != 0; }
#endif
        /// (The host's.) Whether player `p` has not been heard for a while.
#ifndef HLDS_CHILD
        bool silent(int p) const { return isHost() && p > 0 && p < hldata::kNetPlayers && quiet_[p].silent; }
#else
        bool silent(int) const { return false; }
#endif
        /// The map of the match being waited for: the host's own, or (a
        /// client) the one its beacon said, if this card has it; "" if not.
        const char *lobbyMap() const;

        /// The host: begin the match on `map`. (It then loads the map
        /// itself, as the clients do when they hear.) With consoles it gave
        /// the game to among them, it first sends them the map (Serving).
        void start(const std::string &map, int fragLimit, int minuteLimit, int skill);
        /// The host: what it is sending the consoles it gave the game to, if
        /// it is -- which stream ("the game": the common one; a group's
        /// base; a map), to how many, and how far the slowest has got.
        bool sending(const char *&what, int &consoles, int &percent) const;
        /// How many of its clients are consoles it gave the game to.
        int guests() const;
        /// The host: the least of how far up their memory the heaps of the
        /// consoles sent the game that are here reach (KB; 0: none has said),
        /// and one's -- with what of it was free in its lobby.
        std::uint32_t guestRoom() const;
        bool dsiTier(int p) const { return p >= 0 && p < hldata::kNetPlayers && (tiers_[p] & hldata::kRoomDsi) != 0; }
#ifndef HLDS_CHILD
        /// The host: one of them whose player has not said yet whether its SD
        /// card may be used (0: none).
        int cardAsking() const
        {
            for (int p = 1; p < hldata::kNetPlayers; ++p)
            {
                if ((match_.rules.flags & hldata::kRuleCopies) != 0 && (clientsWere_ >> p & 1) != 0 &&
                    (tiers_[p] & hldata::kRoomAsking) != 0)
                    return p;
            }
            return 0;
        }
#endif
        std::uint32_t roomOf(int p) const;
        std::uint32_t freeOf(int p) const;
        /// A console sent the game: how far up its memory its heap reaches,
        /// and what of it is free (KB).
        void sayRoom(std::uint32_t top, std::uint32_t free);
        /// The radio's account of the last second, in a line (the host's
        /// STARTING page, while it sends): exchanges sent and done, done
        /// again, refused for a full queue.
        void radioLine(char *line, int room);
        /// The host's map, sent to a client without it when the match
        /// begins (net/MapShare.hpp): a client's line for its lobby -- that
        /// it will be sent, how far it has come, or why it cannot be (false:
        /// it has it). (The host's: sending(), as for consoles given the game.)
        bool mapLine(char *line, int room) const;
#ifndef HLDS_CHILD
        /// CHAT: `text` said to everyone. 0: said; 1: too soon after the
        /// last (two seconds); 2: nothing to say, or no room for it now.
        int chat(const char *text);
        /// The last `most` things said (up to NetMatch::kChatLines), oldest
        /// first, a line each ("NAME: text"), into `out`; how many. `stamp`:
        /// match().chatStamp as they were taken (a new one: more to show).
        int chatLines(char *out, int room, int most, std::uint32_t &stamp) const;
        /// How many things have been said (0: none, or none kept here -- a DS).
        std::uint32_t chatStamp() const { return match_.chatLog != nullptr ? match_.chatLog->stamp : 0; }
#endif
        /// A client, a match begun and this card without the host's map: it
        /// is being sent -- how far, how big, how fast (KB a second), and its
        /// name (kMapCardHeadBytes) -- for the screen a console sent the game
        /// shows (main.cpp).
        bool mapReceiving(int &percent, char *step, char *note) const;
        /// A match's map is to be loaded now (startAsked will say which).
        bool startDue() const
        {
#if HLDS_WITH(DECAY)
            if (missionWait_)
                return false; // (the mission itself is on its way)
#endif
            return startPending_;
        }
#ifdef HLDS_CHILD
        /// A console that was sent the game: a stream the host has begun
        /// sending it, to be taken now (GuestLoad's receiveAir, or a map
        /// loaded). True once per stream.
        bool airAsked(hldata::AirHead &head);
#endif
        /// The host: the match about to begin is not to (CANCEL): everyone
        /// back to the lobby.
        void cancelStart();
        /// The host, on its STARTING page: how player `p` stands, in a word
        /// into `line`. 0: nobody there; 1: on the way; 2: ready.
        int startStatus(int p, char *line, int room) const;
        /// Every console: its match's map is loaded (a client says it is
        /// Ready), and it waits for the word to begin: goAsked, true once --
        /// the host's when everyone has said it (or long enough has gone by).
        void loadedMap();
        bool goAsked();
        /// The host gave up the match being started (true once): the map
        /// loaded for it is let go, and it is the lobby again.
        bool cancelled();
        /// A match is being begun (from START to the word to go).
        bool starting() const { return starting_; }
        /// Whether a match has been started and its map is to be loaded:
        /// which map, and how hard the host made it (kSkill*). True once per
        /// start, on every console.
        bool startAsked(std::string &map, int &skill);
        /// The map is loaded: the match begins here.
        void mapLoaded();
        /// The map is let go: what was kept of it goes too.
        void mapGone();
        /// The match is over and its scores have been shown: the map is to
        /// be left for the host's lobby, where the host may start another.
        /// True once per match.
        bool lobbyAsked();
        /// ... and it has been left (the map is gone): the lobby again, with
        /// whoever is still there.
        void toLobby();
        /// The map coming next, as it is known ("": none).
        const char *nextName() const;
        /// A demo being served, or played from it (HlDemo.hpp); 0: a game.
        int demo() const { return match_.rules.demo; }
#ifdef HLDS_CHILD
        /// Demo `group` played from this console's SD card (GuestFiles.hpp),
        /// the radio off: in its own lobby, as if the host's. Till leave().
        void playAlone(int group);
        bool alone() const { return alone_; }
        /// Its progress on the card looked at again (demoKnown, demoSlot).
        void aloneLook();
#endif
#ifndef HLDS_CHILD
        /// Whether all of a demo's streams are on this card: `unknown` if it
        /// cannot be looked at now (a map up has the front end's memory).
        bool demoThere(int group, bool unknown);
        bool demoThereBody(int group); ///< (its work, in the front end's overlay)
        /// The host: serve a demo, and nothing else. False if the radio would
        /// not start.
        bool demoHost(int group);
        bool demoHostBody(int group); ///< (its work, in the front end's overlay)
        /// SEND DEMO, from a DSi: this card's demos to be offered whole
        /// (DlHost.hpp), to consoles that will keep them. False: no memory.
        bool setBegin();
        /// A receiver's line, for the Serving page: who, what, how far. `row`-th
        /// of those here; false: no such. Its signal, 0..4.
        bool demoRow(int row, char *line, int room, int &bars);
#else
        /// A console in DSi mode playing a demo: this map wanted, from this piece
        /// (`track`: not a map, the music's track of that number, played from
        /// that piece on; from 0xFFFFFFFF, no longer played).
        void demoAsk(std::uint32_t map, bool now, std::uint32_t from, int track = 0);
        /// Who this console is, to the host (which says whether it holds its
        /// progress: demoKnown, and its slots); 1: that its progress is let
        /// go of; 2 + n: that its slot n is to be loaded (HlDemoSlots.hpp).
        void demoHello(int ask);
        /// -1 not told yet, 0 nothing held, 1 held.
        int demoKnown() const { return demoKnown_; }
        /// What its slot n holds, as the host said (demoSlotWord; 0: nothing).
        std::uint16_t demoSlot(int n) const { return demoSlots_[n]; }
        bool demoSlotsHeld() const { return (demoSlots_[0] | demoSlots_[1] | demoSlots_[2]) != 0; }
        /// 0 not chosen yet, 1 from the start, 2 from where it was left, 3 + n from slot n.
        int demoChoice() const { return demoChoice_; }
        void setDemoChoice(int choice) { demoChoice_ = choice; }
        /// A file of its progress asked for: guest::demoFileCame.
        void demoFile(std::uint32_t what);
        std::uint32_t demoLongest() const { return static_cast<std::uint32_t>(match_.rules.demoLongest) * 16384u; }
#endif
        /// The match over, and the time for the vote: its page is up.
        bool votePage() const;
        /// How long it has to go (as well as it is known here).
        int voteSecondsLeft() const;
        /// This console's player chooses the vote's map `slot`, for good.
        void vote(int slot);
        /// The vote's page was drawn afresh: its pictures are to be had again.
        void voteRedrawn();
        /// Another map in slot `slot` of the list: its picture is to be drawn.
        void voteSlotChanged(int slot) { voteRowDrawn_[slot] = -1; }
        /// Its page is on the screen (what has come may be drawn on it).
        void setVoteShown(bool shown) { voteShown_ = shown; }
        /// It is over: its pictures let go of, and their colours off the screen.
        void voteLetGo();
        /// A vote before the first match is going on (in the lobby).
        bool voteOn() const;
#ifndef HLDS_CHILD
        /// The host, from the end of a match: everyone back to its lobby now,
        /// whatever was to come next.
        void sendAllToLobby();
        /// The host: START with the next map to be voted for.
        void startFirstVote(int skill);
        /// The host, back in its lobby: the map chosen when the match ended,
        /// once the others have had time to leave theirs. It stays due until
        /// startNext or dropNext.
        bool nextDue(std::string &map);
        void startNext(const std::string &map, int fragLimit, int minuteLimit);
        void dropNext();
        /// No map could follow the match (true once): the host is to choose.
        bool nextNone();
#endif
        /// The host: player `p` let go, told why (and, a moment on, the
        /// radio's link cut); not let back in while this game lasts.
        /// Who a player chose to be, here to be shown (a console sent the game
        /// asks the host when it is wanted).
        bool personHere(int id) const;
        void wantPerson(int id);
        /// A map's load is about to begin: what the lobby asked for goes.
        void forMapLoad();
        void kick(int p);
        /// The host, its map loaded and not begun: its lobby again.
        void toLobbyFromLoad();
        /// The host: the match over now, as if its limit had been reached
        /// (END MATCH).
        void endMatch();
#if HLDS_WITH(DECAY)
        /// The host: the mission is over. Both consoles go back to the
        /// lobby, and on from it to `next` (null: they stay there).
        void missionOver(const char *next);
        /// ... and lost: it is begun again (missionOver) from its last
        /// checkpoint, or the one before, or its start (deathChoice).
        void missionLost(const char *map);
        /// ... and won: both stand still, and are shown what each of them
        /// did (missionResult), until the host goes on.
        void missionWon();
        /// What that is, on either console; null: not won, or not known yet.
        const hldata::CoopResult *missionResult() const
        {
            return phase_ == Phase::Playing && match_.isCoop() && coop_ != nullptr && coop_->result.on ? &coop_->result : nullptr;
        }
        /// (The host's.) It has been there long enough for the partner to
        /// have it too: missionOver may be.
        bool missionMayGoOn() const { return missionResult() != nullptr && Global::vblanks() - missionWonAt_ >= 60; }
        /// Whose grade in it is better than any before, a bit each; and 4,
        /// the bonus mission is open from now on.
        int missionNews() const { return missionNews_; }
        /// What this card has of the missions: those done, the best grades.
        const hldata::MissionBook &missionBook();
        /// Which mission is played (decay::kMissions), or -1.
        int missionNow() const;
        // The host's lobby: what the next mission begins from.
        static constexpr int kMissionNew = 0;    ///< its map's start
        static constexpr int kMissionOwn = 1;    ///< this card's last checkpoint
        static constexpr int kMissionTheirs = 2; ///< the partner's, made later: being sent
        /// The lobby is shown: this card's last checkpoint, if there is one.
        void missionOpen();
        /// The next choice there is, and false if there is no other.
        bool missionTurn(int step);
        void missionNew() { missionChoice_ = kMissionNew; }
        /// This console's player would be the other of Gina and Colette:
        /// the host says who is who, and is asked. False: they are settled.
        bool missionSeatTurn();
        /// (The host's.) Its player is Colette in the mission chosen.
        bool missionSwapped() const;
        int missionChoice() const { return missionChoice_; }
        bool missionAny() const;
        bool missionTheirsNewer() const;
        /// The chosen one's map (nameHash; 0: none is), and what the row says.
        std::uint32_t missionMap() const;
        void missionSays(char *out, std::size_t size) const;
        /// Changes with what it says.
        unsigned missionStamp() const
        {
            return static_cast<unsigned>(missionChoice_) * 7u + (missionTheirsNewer() ? 3u : 0u) + (missionTaker_.upTo >> 12) * 31u;
        }
        /// START was touched: the mission begins from what is chosen.
        void missionPick();
        /// Whether the mission stands still, its two out of touch: no step
        /// of the game is run then, and heldTick is called in its place.
        bool held() const { return phase_ == Phase::Playing && coopHeld(match_); }
        void heldTick(int ms);
        /// The partner: the match to load is a mission it was in, sent as
        /// the host has it: the save it is (false: it would not read); and,
        /// once that is laid over its map, the player put where they were.
        bool missionResumes() const { return missionResumes_; }
        bool missionSave(hldata::SaveData &out) const;
        void missionLaid();
        void eyeTaken();
        /// The other player's name.
        const char *partnerName() const { return match_.names[isHost() ? 1 : 0]; }
#endif
        /// The host: the match given up, everyone back in its lobby -- those
        /// still loading it too.
        void abortMatch();
        /// The host: everyone told it is off to send the game, and back soon.
        void sayBackSoon();
        /// Told so by the host: its name, whose game to look for and join
        /// again ("": none, or no longer). Then it is let go of.
        const char *backSoon();
        void backSoonDone() { backSoon_[0] = 0; }

        // ---------------------------------------------------------- frames
        void frame();
        /// After the game's tick (see HlNetGame.hpp's netTick).
        void tick(std::uint16_t yaw, std::int32_t pitch, std::uint32_t did, bool lamp, int ms);
        /// The local player used the map's record `index`.
        void used(int index);
        /// The local player sprays (the game's impulse 201): true if it went
        /// on a wall.
        bool spray();

        /// Something to say on the screen, if there is: a line of it into
        /// `line`. False when there is nothing more.
        bool notice(char *line, int room);
        /// Why this console is out of the game, if it is and did not ask to
        /// be: the host left, the link was lost. Empty otherwise; cleared
        /// by reading.
        const char *ended();
        /// The radio's own account of itself, for the debug readout.
        void status(char *line, int room) const;

    private:
        Phase phase_ = Phase::Off;
        hldata::NetMatch match_;
        hldata::NetLinks *links_ = nullptr; ///< match_'s exchanges, while there is a match
#if HLDS_WITH(DECAY)
        hldata::CoopGame *coop_ = nullptr; ///< ... and a mission's account
#ifndef HLDS_CHILD
        hldata::CoopSolo *solo_ = nullptr; ///< ... played by one
        void soloNames();
        void soloSeats();
#endif
#endif
        bool takeLinks();
        void dropLinks();
        std::vector<std::string> maps_;
        std::vector<hldata::NetMapInfo> mapInfo_;
        std::string lobbyMap_; ///< (a client: the host's map, as its beacon said when it was joined)
        std::vector<hldata::NetSpawn> spawns_;
        unsigned clientsWere_ = 0;
        int lostFrames_ = 0;
        const char *ended_ = "";
        char backSoon_[hldata::kNetTextBytes] = {};
        std::uint32_t backSoonAt_ = 0;
        std::uint32_t kickAt_[hldata::kNetPlayers] = {};
        int demoKnown_ = -1, demoChoice_ = 0;
        bool alone_ = false;
#ifdef HLDS_CHILD
        std::uint16_t demoSlots_[3] = {};
#endif
        int joinFrames_ = 0;
        /// Since when (vblanks) nothing has come from the host; and when it
        /// was last looked at (a long load in between is not its silence).
        std::uint32_t silentSince_ = 0, silentLooked_ = 0;
        std::uint32_t heardWas_ = 0;
        int serveCharacter_ = 1, serveCharacters_ = 0;
        unsigned answered_ = 0; ///< (a client's) heard_ when it last answered
        std::string pendingMap_;
        int pendingSkill_ = 2; ///< (kSkillMedium)
        bool startPending_ = false;
        std::uint32_t sent_ = 0, heard_ = 0;
        std::uint32_t profilesSeen_ = 0; ///< the match's profileStamp, when the colours were last set
        std::uint32_t ticks_ = 0;
        int overMs_ = 0;      ///< how long the match has been over
        bool lobbyAsked_ = false;
        // Beginning a match: who has said Ready (the host's: bit n for
        // client n), and the words heard (a client's).
        bool starting_ = false, goAsked_ = false, cancelled_ = false;
        // A client's: the picture of the host's map, asked for in the lobby
        // by a console that has none of it (a stream of its own, whole in
        // one window), and the map it is of.
        // What it has asked for (HlAirBank.hpp).
        hldata::FetchTaking taking_;
        std::uint8_t *takingRoom_ = nullptr;
        bool takingOn_ = false;
        std::uint32_t takingAskedAt_ = 0, takingSaidAt_ = 0;
        int takingTries_ = 0;
        int pictureNext_ = 0;   ///< the next of the host's pictures to ask for; -1: no more
        int personWanted_ = 0;  ///< who is to be read next (0: none)
        int personTaking_ = 0;  ///< who is being read (their files are named after them)
        int personStage_ = 0;   ///< (0: its model, 1: its skin)
        int personsHad_[2] = {0, 0};
        void fetchAsk(hldata::FetchFrom from, std::uint32_t what);
        void fetchSayHave();
        void fetchDrop();
        void fetchGaveUp(bool none = false);
        void fetchFrame(const hldata::FetchHead &head);
        void fetchDeliver();
        void fetchTick();
        void dropPeople();
#ifndef HLDS_CHILD
        hldata::FetchHost fetch_;
        std::uint8_t *fetchData_[hldata::FetchHost::kSending] = {};
        bool fetchFind(const hldata::FetchHost::Asked &asked, std::uint8_t *&data, std::uint32_t &packed, std::uint32_t &raw,
                       std::uint32_t &name);
        /// What is asked for, sent: `most` pieces this frame (-1: as many
        /// as leave the game its share of the air). How many were.
        int fetchHostFrame(int most = -1);
        void fetchHostStop();
        // A map's archive sent from the card (FetchFrom::MapCard), read
        // from its file a piece at a time.
        std::FILE *fetchFile_[hldata::FetchHost::kSending] = {};
        std::uint32_t fetchBadAt_[hldata::FetchHost::kSending] = {}; ///< since when it cannot be read (0: it can)
        char fetchName_[hldata::FetchHost::kSending][hldata::kMapCardHeadBytes] = {};
        bool fetchPiece(int k, std::uint32_t at, std::uint8_t *to, int count);

        // The host's map, as MapShare.hpp has it. The host: what it is
        // found to come to (said by MapSum), and what each client says it
        // has of it.
        MapSum mapSum_;
        std::uint32_t mapHash_ = 0, mapCrc_ = 0, mapBytes_ = 0;
        bool mapKnown_ = false;
        unsigned mapSaidTo_ = 0;
        std::uint32_t mapSumAt_ = 0; ///< (when MapSum was last said)
        std::uint8_t mapHave_[hldata::kNetPlayers] = {};
        std::uint16_t mapPermille_[hldata::kNetPlayers] = {};
        std::uint32_t mapHeardAt_[hldata::kNetPlayers] = {};
        /// A match's map to consoles sent the game that keep it on their SD
        /// cards (DlHost.hpp): the one they were last offered, and those the
        /// match begun waits for as it does for a console with a card.
        std::uint32_t setMap_ = 0;
        unsigned cardGuests_ = 0;
        unsigned cardTakers_ = 0; ///< those who have taken one so, since they came
        void setMatch();
        void mapHostFrame();
        // A client: what the host said of its map, and what this console
        // has of it -- its own, or one sent (mapName_, kept at mapFile_).
        enum class MapStage : std::uint8_t
        {
            None,     ///< nothing said, or nothing to do
            Own,      ///< finding what its own maps/<map>.npac comes to
            Want,     ///< to be asked for (the match begun)
            Index,    ///< its index, being sent
            Build,    ///< what this card has of it, found and copied (MapBuild)
            Getting,  ///< the rest, being sent
            Check,    ///< all of it here: what it comes to
        };
        MapBuild mapBuild_;
        bool mapWhole_ = false; ///< (what was copied was found wrong: all of it from the host)
        MapStage mapStage_ = MapStage::None;
        std::uint8_t mapSays_ = hldata::kMapHaveYes;
        char mapName_[hldata::kMapCardHeadBytes] = {};
        bool mapSent_ = false; ///< (mapName_ is one sent, not the card's own)
        int mapTries_ = 0;
        std::uint32_t mapOffer_[3] = {}; ///< (the last MapSum heard: hash, crc, bytes)
        bool mapOfferNew_ = false;
        bool mapStartWait_ = false; ///< (a match begun before this had the host's map)
        std::uint32_t mapSaidAt_ = 0;
        void mapOffered(std::uint32_t hash, std::uint32_t crc, std::uint32_t bytes);
        void mapClientFrame();
        void mapSay(std::uint8_t state);
        void mapFetchFrame(const hldata::FetchHead &head);
        void mapForget();
        bool mapLineTwl(char *line, int room) const;
        bool mapServe(int who, const hldata::FetchHost::Asked &asked);
        void serveFile(int who, const hldata::FetchHost::Asked &asked, std::FILE *file, std::uint32_t name, std::uint32_t bytes,
                       std::uint32_t crc, const char *head);
        bool setServe(int who, const hldata::FetchHost::Asked &asked);
        bool setRow(int c, char *line, int room);
        void keysAsked(int from, const std::uint8_t *bytes, int size);
        std::uint32_t consoleId(int c);
        void mapHeard(const hldata::NetEvent &event);
        int mapForStart(std::uint32_t hash);
        void mapNeed();
        bool mapWaiting(int &consoles, int &percent) const;
        void serveCards();
        bool mapReceivingTwl(int &percent, char *step, char *note) const;
        std::uint32_t mapGotAt_ = 0;
        std::uint32_t chatSaidAt_ = 0; ///< (CHAT: when this console last said something)
        void mapIndexCame(std::uint8_t *data, std::uint32_t bytes);
        bool mapIndexFind(const hldata::FetchHost::Asked &asked, std::uint8_t *&data, std::uint32_t &packed, std::uint32_t &raw,
                          std::uint32_t &name);
        void mapAsk();
        void mapHaveHeard(int from, const std::uint8_t *bytes, int size);
        int mapHaveReply(std::uint8_t *reply);
        void mapCheck();
#endif
        // The vote's pictures: had as they are wanted, a few kept.
        std::uint8_t *voteData_[hldata::NetVotePictures::kPlaces] = {};
        std::uint32_t voteBytes_[hldata::NetVotePictures::kPlaces] = {};
        hldata::NetVotePictures votePictures_;
        std::uint32_t voteNone_ = 0;     ///< bit: the host has no picture of that map
        int voteRowDrawn_[hldata::kNetVoteRows] = {-1, -1, -1};
        bool voteShown_ = false;
        int voteSent_ = 0;               ///< (the host's) of the maps' names
        int voteMs_ = 0, voteOpenedAt_ = 0, voteDecidedAt_ = 0;
        int voteLastsMs() const;
        void voteKeep(int map, std::uint8_t *data, std::uint32_t bytes);
        void voteFrame(int ms);
        // The work of voteFrame and endMatch, in the match overlay (build.py's
        // OVERLAYS): reached only through them.
        void voteFrameBody(int ms);
        void endMatchBody();
        unsigned ready_ = 0;
        std::uint32_t rooms_[hldata::kNetPlayers] = {}; ///< (the host's: KB, by client; 0 not said)
        std::uint32_t frees_[hldata::kNetPlayers] = {};
        std::uint8_t tiers_[hldata::kNetPlayers] = {}; ///< (the host's: kRoomDsi, kRoomAsking)
        std::uint32_t loadedAt_ = 0;
        /// How long the host waits for those not ready once it is.
        static constexpr std::uint32_t kReadyVblanks = 30 * 60;
        void dropLate(int p); ///< (not let go for good, as kick: it never said it was ready)
#ifndef HLDS_CHILD
        // (The host's.) Players doing nothing in a match: sent away after
        // the host's setting (Settings::hostIdleMinutes). What each was last
        // seen doing, and since when it has not changed.
        hldata::NetIdleWatch idle_[hldata::kNetPlayers];
        void idleCheck();
        // (The host's.) A player whose link is lost in a match keeps their
        // place until it ends -- name, frags, look -- and comes back to it,
        // known by the radio's address: those held (bit n: place n), whose
        // each is, and those sent away on purpose (not held). Each come back:
        // 1 told the map, 2 told to go, then told the match (netCatchUp).
        // And how long each has been silent: too long, it is let go (and
        // held, in a match by local wireless).
        unsigned away_ = 0, sentAway_ = 0;
        std::uint32_t matchHash_ = 0; ///< (the host's) the match's map, by its name's hash
        std::uint32_t awayConsole_[hldata::kNetPlayers] = {};
        std::uint8_t backStage_[hldata::kNetPlayers] = {};
        std::uint16_t startAt_[hldata::kNetPlayers] = {}; ///< (where in the stream its Start is)
        hldata::NetQuietWatch quiet_[hldata::kNetPlayers];
        std::uint32_t linksLooked_ = 0; ///< when hostLinks last looked
        bool linksMatch_ = false;       ///< ... and whether a match was on
        std::uint32_t kickAgainAt_ = 0; ///< (a kick can be lost on the way)
        bool aloneSay_ = false;         ///< the last of the others has gone: to be said once the match is on
        void sayQuiet(int c, bool quiet);
        void hostLinks();
        void comeBack(int c);
        void tellMap(int c);
        void moveHeld(int from, int to);
        // (The host's.) Consoles come during a match with no place of their
        // own (NetMatch::strangers): whose question is which (doorTicket_: from
        // kDoorTickets on, the relay's being below; 0: none yet), since when,
        // those there is no room for, and the last said on the screen. Those let
        // in, to watch, play the next match (lateIn_).
        static constexpr int kDoorTickets = 0x1000000;
        static constexpr std::uint32_t kDoorVblanks = 30 * 60;
        int doorTicket_[hldata::kNetPlayers] = {};
        int doorCount_ = 0, doorSaid_ = 0;
        std::uint32_t doorAt_[hldata::kNetPlayers] = {};
        unsigned doorFull_ = 0, lateIn_ = 0;
        char doorName_[hldata::kNetTextBytes] = {};
        bool doorLine_ = false;
        void doorSet();
        void doorFrame();
        void turnAway(int c, int why);
        void letIn(int c);
        void holdPlace(int c);
#endif
#if HLDS_WITH(DECAY)
        // A mission come back to (HlMission.hpp). The host tells the partner
        // a secret as it begins (missionSecret_), which the partner keeps on
        // its card (missionKey_) and says as it joins: whoever links while
        // the place is kept is asked for it (knockAt_: since when), and by
        // local wireless is to be the same console too. Let in, it is sent
        // the mission as it stands (missionData_, the missionSerial_-th),
        // lays it and says what its map comes to (missionDigest_): not as the
        // host's, it is sent again (againAt_: when), a few times.
        std::uint32_t missionSecret_ = 0, missionKey_ = 0;
        std::uint32_t missionDigest_ = 0;
        std::uint8_t *missionData_ = nullptr;
        std::uint32_t missionBytes_ = 0;
        std::int16_t missionSerial_ = 0;
        std::uint32_t knockAt_ = 0, againAt_ = 0, missionAskAt_ = 0;
        int missionTries_ = 0;
        bool missionWait_ = false, missionResumes_ = false, missionEquip_ = false;
        // Its checkpoints (MissionSlots): made by the host at quiet moments
        // (CoopCalm), written to its card, and asked for by the partner
        // (missionKeep_: which) for its own. A lost mission's (missionFrom_:
        // which file) is what the next begins from, on both.
        hldata::MissionSlots missionSlots_;
        int missionQuick_ = 0;            ///< (DeathLoop) missions lost on end, each soon after going back
        std::uint32_t missionBackAt_ = 0; ///< when this mission was begun, or gone back to
        std::uint32_t missionTheirs_ = 0; ///< what the partner's map came to, as it began
        std::int16_t missionKeep_ = 0;
        std::int8_t missionFrom_ = -1, missionWriting_ = -1;
        bool missionDue_ = false, missionListed_ = false;
        // Won: it is put down in this card's book, once (missionTaken_), and
        // its checkpoints are no longer gone back to.
        hldata::MissionBook missionBook_;
        bool missionBookRead_ = false, missionTaken_ = false;
        std::uint8_t missionNews_ = 0;
        std::uint32_t missionWonAt_ = 0;
        void missionTake();
        void missionDone();
        // In the lobby: what the host has chosen to begin from; the
        // partner's last checkpoint, as it has said (missionTold_: a partner,
        // that it has); and that one on its way up.
        int missionChoice_ = kMissionNew;
        bool swapped_ = false; ///< (the host's) its player is Colette, but in a mission gone on with
        hldata::MissionOffer missionOffer_;
        bool missionTold_ = false;
        std::uint32_t missionWantAt_ = 0;
        hldata::DemoUpSender missionUp_;
        hldata::DemoUpTaker missionTaker_;
        bool missionHere(std::uint32_t map) const;
        void missionLobby();
        void missionOffered(const hldata::NetEvent &event);
        void missionSeatAsked(const hldata::NetEvent &event);
        void missionWant();
        void missionUpStop();
        int missionUpFrame(std::uint8_t *reply);
        void missionUpHeard(int from, const std::uint8_t *bytes, int size);
        void missionList();
        void missionWrite();
        bool missionRead(int slot);
        void missionBegun(bool resumes);
        int missionStart(std::uint32_t map);
        void missionBack();
        bool missionToStart(std::int16_t number);
        bool missionUnlike();
        void missionKept(std::int16_t number);
        void missionStep(int ms);
        void missionDrop();
        bool missionMake();
        void missionKnock(int c);
        void missionKeyHeard(int c, std::uint32_t key);
        bool missionReady(int c, std::uint32_t digest);
        void missionFrame();
        void missionCame(std::uint8_t *data, std::uint32_t bytes);
        void missionKeyKeep(std::uint32_t key);
        std::uint32_t missionKeyRead();
#endif
#if HLDS_COMES_BACK
        bool matchOn() const { return phase_ == Phase::Playing && match_.playing && !match_.over; }
        // (A client's.) Told to go as one come back: the match's time then,
        // for once the map is up (mapLoaded), which then says so.
        bool cameBack_ = false;
        std::int32_t cameBackMs_ = 0;
        /// Looking for the host again after a link lost in a match, until back
        /// in it: a try that is lost too looks again (`seekHost_`, its name).
        bool seeking_ = false;
        char seekHost_[hldata::kNetTextBytes] = {};
#endif
#ifndef HLDS_CHILD
        void releaseHeld();
        // (The host's.) What it sends the consoles it gave the game to.
        hldata::AirSender air_;
        // What comes after the match.
        std::string nextMap_;
        bool nextChosen_ = false, nextNone_ = false;
        std::uint32_t nextAt_ = 0;
        /// How long the host waits, back in its lobby, for the others to have
        /// left the map too.
        static constexpr std::uint32_t kNextWaitVblanks = 3 * 60;
        void chooseNext();
        void chooseNextBody(); ///< (its work, in the match overlay)
        void startVote(int chooser); ///< (-1: everyone votes)
        int turn_ = -1;              ///< whose turn it was to choose
        void decideVote();
        void sayNext(const std::string &map, int slot);
        void goBackToLobby();
        std::string voteMaps_[hldata::NetVote::kMost];
        // Serving a demo: who is sent what, each stream's file, and what is
        // known of each map's.
        hldata::DemoServer demoServer_;
        // (A map's stream is two files, its .dsi.hgs then, at demoBankAt, its
        // .dsi.bank; a track's, one: demoBank_ null.)
        std::FILE *demoFile_[hldata::DemoServer::kStreams] = {};
        std::FILE *demoBank_[hldata::DemoServer::kStreams] = {};
        std::uint32_t demoFileMap_[hldata::DemoServer::kStreams] = {};
        std::uint32_t demoFileGuest_[hldata::DemoServer::kStreams] = {}; ///< the first file's length
        std::uint32_t demoLength_[hldata::kDemoMapsMost] = {};
        std::uint32_t demoGuest_[hldata::kDemoMapsMost] = {}; ///< its .dsi.hgs's length
        std::uint32_t demoCrc_[hldata::kDemoMapsMost] = {};
        // What is read of a stream before it is sent: its checksum, a piece
        // a frame (the card's reads are long, and the others are served
        // meanwhile); on a DSi, a map's whole stream with it, sent from
        // memory, not the card, which its consoles' saves and music share.
        struct DemoPrep
        {
            std::FILE *file = nullptr;
            int what = -1;              ///< a map's place among the demo's, or 0x100 + a family
            std::uint32_t at = 0, crc = 0;
            std::uint8_t *to = nullptr; ///< (a map, whole, as it comes)
            std::uint8_t *chunk = nullptr; ///< (else what is read, a piece at a time)
            bool bankNext = false;      ///< (a map's: its .dsi.hgs being read, its bank after)
        };
        DemoPrep demoPrep_;
        std::uint32_t demoAsked_ = 0; ///< bit m: map m's checksum asked for; bit 8 + f: family f's
        std::uint8_t *demoRam_[hldata::kDemoMapsMost] = {}; ///< a map's stream, whole
        // (What is read from the card, a block at a time, ahead of what is sent.)
        static constexpr std::uint32_t kDemoAhead = 16 * 1024;
        static constexpr std::uint32_t kDemoPrepChunk = 4096;
        std::uint8_t *demoAhead_[hldata::DemoServer::kStreams] = {};
        std::uint32_t demoAheadAt_[hldata::DemoServer::kStreams] = {};
        std::uint32_t demoAheadBytes_[hldata::DemoServer::kStreams] = {};
        void demoPrepFrame();
        bool demoPrepBegin(int what, std::uint8_t *to);
        void demoPrepEnd(bool good);
        std::uint8_t *demoRamNext(int &map); ///< (a DSi's) the map to hold next, its room made; null: none
        void demoLetGo();                    ///< all of it, the demo over
        bool demoReadCard(int stream, std::uint32_t at, std::uint8_t *to, int count);
        struct DemoTrack
        {
            int track = 0;
            std::uint32_t length = 0, pairs = 0;
        };
        static constexpr int kDemoTracks = 8;
        DemoTrack demoTracks_[kDemoTracks];
        /// The game's families built for the child (dlplay/), sent to a
        /// demo's console when a map of it needs one: their length and
        /// checksum, worked out the first time one is asked for (0: not yet).
        std::uint32_t demoFamilyLength_[hldata::kFamilyCount] = {};
        std::uint32_t demoFamilyCrc_[hldata::kFamilyCount] = {};
        bool demoRead(int stream, std::uint32_t at, std::uint8_t *to, int count);
        void demoClose(int stream);
        bool demoLiveNow_ = false;    ///< a stream someone is waiting for went out this frame
        std::uint32_t demoIds_[hldata::kNetPlayers] = {}; ///< who they are, from one day to the next
        hldata::DemoUpTaker demoTakers_[hldata::kNetPlayers];
        /// A file come up whole, written a piece a frame and only then said
        /// to have come: the card's writes are not in the frame the radio is
        /// heard in, and the others are served meanwhile.
        struct DemoWrite
        {
            std::FILE *file = nullptr;
            std::uint32_t at = 0;
            std::uint8_t stage = 0; ///< 0 none, 1 to be written, 2 writing, 3 its slot's maps kept
            std::uint8_t map = 0;   ///< (3: the next of the demo's maps)
            std::string folder, path;
        };
        DemoWrite demoWrites_[hldata::kNetPlayers];
        int demoWriting_ = 0; ///< the console whose file is being written (0: none)
        bool demoMade_[hldata::kNetPlayers] = {}; ///< its folder is there
        void demoWriteStep();
        void demoWriteDrop(int c);
        void demoHello(const hldata::NetEvent &event);
        void demoSlots(int c, int ask);     ///< its saves' slots: what they hold said, or one loaded (`ask` 2..)
        void demoSlotsBody(int c, int ask); ///< (its work, in the front end's overlay)
        void demoHaveSay(int c);
        void demoUpHeard(int from, const std::uint8_t *bytes, int size);
        void demoUpHeardBody(int from, const std::uint8_t *bytes, int size);
        std::string demoFolder(int c) const;
        std::string demoFilePath(int c, std::uint32_t what) const;
        bool demoRoomFor(int c) const; ///< whether the host keeps, or will keep, what console `c` sends up
        int fetchWho_ = 0;            ///< (who asked for what fetchFind is finding)
        std::uint16_t demoTokens_[hldata::kNetPlayers] = {};
        std::uint8_t demoMapOf_[hldata::kNetPlayers] = {}; ///< (its place among the demo's maps, + 1)
        int demoFrame();
        int demoFrameBody();
        void demoHeard(const hldata::NetEvent &event);
        void demoHeardBody(const hldata::NetEvent &event);
        void demoStop();
        unsigned guests_ = 0;        ///< bit n: client n has asked for a stream
        std::FILE *airFile_ = nullptr;
        std::uint16_t serves_ = 0;   ///< sendings made, for each one's number
        int serveStage_ = 0;         ///< (Serving: 0 waiting, 1 the base, 2 the map, 3 sent)
        int serveSkill_ = 2;
        bool airBegin(hldata::AirStream stream, const std::string &name, const std::string &path, unsigned mask,
                      int skill = 0);
        void airEnd();
        int airSend(int frames);
        void airAsk(int from, const std::uint8_t *bytes, int size);
        void serveNext();
        void serveNextBody(); ///< (its work, in the front end's overlay)
        bool serveStep(unsigned mask);
        // Consoles sent the game that come into a match under way: those the
        // map is being sent to, or has been since they were told it, and
        // those with it up that are told to go once all of it is sent.
        unsigned lateMask_ = 0, lateSent_ = 0, lateReady_ = 0;
        bool guestFits(int c) const;
        void lateGo(int c);
        void lateFrame();
        bool lateNext();
        bool lateNextBody(); ///< (its work, in the match's overlay)
        void lateStop();
        /// ... and those the match ended on: each told once it is heard again,
        /// and waited for a while before the next (vblanks).
        static constexpr std::uint32_t kLateOutVblanks = 20 * 60;
        unsigned lateOut_ = 0;
        std::uint32_t lateOutAt_ = 0;
        void lateOutFrame();
#else
        hldata::AirHead airAsked_;
        bool airPending_ = false;
        std::uint8_t airReply_[hldata::kNetReplyBytes];
        int airReplySize_ = 0;
#endif

        void send(bool always = false);
        void sayRules();
        void sayCard();
        void lost(const char *why);
        /// ... the link to the host: in a match, looked for again (backSoon).
        void lostLink(const char *why);
        void forgetGuest(); ///< out of a game: nothing kept of what the last host said
    };
} // namespace hlrt
#endif

namespace hlrt
{
    HL_ENGINE_OBJECT(NetGame, netGame);
} // namespace hlrt
