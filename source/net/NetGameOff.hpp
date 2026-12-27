#pragma once

// NetGame in a program with no games between consoles (HlGameBuild.hpp:
// Blue Shift's, Opposing Force's): the same interface as NetGame.hpp's, with
// nothing behind it. Never on, never playing, nothing found or sent: every
// question has its answer at compile time, so what asks it -- the game, the
// display, the menus -- leaves the rest out. Only NetGame.hpp includes it.

#include <cstdint>
#include <string>
#include <vector>

#include "HlNetGame.hpp"
#include "HlNetMaps.hpp"

namespace hlrt
{
    class NetGame
    {
    public:
        enum class Phase
        {
            Off,
            Hosting,
            Serving,
            Scanning,
            Joining,
            Lobby,
            Playing,
        };

        static constexpr Phase phase() { return Phase::Off; }
        static constexpr bool on() { return false; }
        static constexpr bool playing() { return false; }
        static constexpr bool voiceAllowed() { return false; }
        static constexpr bool openMic() { return false; }
        static constexpr bool talkAllowed() { return false; }
        static constexpr bool isHost() { return false; }
        /// (No match is ever played, nor is there one to ask about: whatever
        /// asks is under HLDS_WITH(NET), or behind a question above that is
        /// false here -- the link says so if not.)
        const hldata::NetMatch &match() const;
        hldata::NetMatch &match();

        void setMaps(const std::vector<hldata::NetMapInfo> &) {}
        const std::vector<std::string> &maps() const { return maps_; }
        const std::vector<hldata::NetMapInfo> &mapInfo() const { return mapInfo_; }

        static void setOnline(bool) {}
        static bool setBegin() { return false; }
        static constexpr bool online() { return false; }
        static const char *onlineUnavailable() { return ""; }
        static const char *onlineWhy() { return ""; }
        static constexpr bool localBlocked() { return false; }
        static void connectBegin() {}
        static int connectStep(const char *&step)
        {
            step = "";
            return -1;
        }
        static void connectCancel() {}
        static constexpr bool onlineReady() { return false; }
        static bool knock(int &, char *) { return false; }
        static void answerKnock(int, bool) {}
        static constexpr bool watching() { return false; }
        static void watch(bool) {}
        static constexpr bool placeLeft() { return false; }
        static constexpr bool steppedOut() { return false; }
        static constexpr bool atDoor() { return false; }
        static constexpr bool guestsOffered() { return false; }
        static constexpr bool guestMaps() { return false; }
        static bool host() { return false; }
        static constexpr bool solo() { return false; }
        static bool scan() { return false; }
        struct Found
        {
            char line[32];
            char name[16];
            int index;
            int players, most;
            hldata::NetRoomInfo room;
            const char *map;
            int bars;
        };
        static int found(Found *, int) { return 0; }
        static bool join(int) { return false; }
        static void leave() {}
        static void giveUp(const char *) {}
        static void hostChanged() {}
        static void sayProfile() {}
        static void askTeam(int) {}
        static int bars(int) { return -1; }
        static constexpr bool linked() { return false; }
        static constexpr bool silent(int) { return false; }
        static const char *lobbyMap() { return ""; }

        static void start(const std::string &, int, int, int) {}
        static bool sending(const char *&, int &, int &) { return false; }
        static int guests() { return 0; }
        static std::uint32_t guestRoom() { return 0; }
        static constexpr bool dsiTier(int) { return false; }
        static constexpr int cardAsking() { return 0; }
        static std::uint32_t roomOf(int) { return 0; }
        static std::uint32_t freeOf(int) { return 0; }
        static void sayRoom(std::uint32_t, std::uint32_t) {}
        static void radioLine(char *line, int room)
        {
            if (room > 0)
                line[0] = 0;
        }
        static bool mapLine(char *, int) { return false; }
        static int chat(const char *) { return 2; }
        static int chatLines(char *, int, int, std::uint32_t &) { return 0; }
        static constexpr std::uint32_t chatStamp() { return 0; }
        static bool mapReceiving(int &, char *, char *) { return false; }
        static constexpr bool startDue() { return false; }
        static void cancelStart() {}
        static int startStatus(int, char *, int) { return 0; }
        static void loadedMap() {}
        static bool goAsked() { return false; }
        static bool cancelled() { return false; }
        static constexpr bool starting() { return false; }
        static bool startAsked(std::string &, int &) { return false; }
        static void mapLoaded() {}
        static void mapGone() {}
        static bool lobbyAsked() { return false; }
        static void toLobby() {}
        static const char *nextName() { return ""; }
        static constexpr int demo() { return 0; }
        static bool demoThere(int, bool) { return false; }
        static bool demoHost(int) { return false; }
        static bool demoRow(int, char *, int, int &) { return false; }

        static constexpr bool votePage() { return false; }
        static int voteSecondsLeft() { return 0; }
        static void vote(int) {}
        static void voteRedrawn() {}
        static void voteSlotChanged(int) {}
        static void setVoteShown(bool) {}
        static void voteLetGo() {}
        static constexpr bool voteOn() { return false; }
        static void sendAllToLobby() {}
        static void startFirstVote(int) {}
        static bool nextDue(std::string &) { return false; }
        static void startNext(const std::string &, int, int) {}
        static void dropNext() {}
        static bool nextNone() { return false; }
        static bool personHere(int) { return false; }
        static void wantPerson(int) {}
        static void forMapLoad() {}
        static void kick(int) {}
        static void toLobbyFromLoad() {}
        static void endMatch() {}
        static void abortMatch() {}
        static void sayBackSoon() {}
        static const char *backSoon() { return ""; }
        static void backSoonDone() {}

        static void frame() {}
        static void tick(std::uint16_t, std::int32_t, std::uint32_t, bool, int) {}
        static void used(int) {}
        static bool spray() { return false; }
        static bool notice(char *, int) { return false; }
        static const char *ended() { return ""; }
        static void status(char *line, int room)
        {
            if (room > 0)
                line[0] = 0;
        }

    private:
        std::vector<std::string> maps_;
        std::vector<hldata::NetMapInfo> mapInfo_;
    };
} // namespace hlrt
