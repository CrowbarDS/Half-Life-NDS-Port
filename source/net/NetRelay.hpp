#pragma once

// Online: the relay (tools/relay) in place of the radio, over the Internet.
// The same frames as through the air go through it (shared/HlRelay.hpp), so
// what is above -- NetGame, the lobby, the match -- does not know which it
// is: NetLink hands its calls here while online (netlink::useRelay).
//
// The relay's address is the card's _nds/hl_nds/data/server.ini:
//
//     host = relay.example.org
//     port = 27500
//
// The relay's client and the IP stack it talks through are a library of
// their own (dsl/online.dsl: source/net/OnlineApi.hpp), loaded the first
// time the console goes online (connectBegin) and kept until it is turned
// off; these functions hand each call to it (source/net/NetRelay.cpp), and
// answer as if offline before.
//
// Nothing here runs in an interrupt: what has come is read in the frame
// (take), and the IP stack, a thread of its own, is let run there.

#include <cstdint>

namespace hlrt::netrelay
{
    /// Whether this console can go online at all (not a console sent the
    /// game), and whether the card says where the relay is. The reason if
    /// not; null if so.
    const char *unavailable();

    /// Whether the Wi-Fi has been started for the Internet. It then stays so
    /// until the program ends (the library cannot be stopped once its IP
    /// stack has begun): the local wireless needs the game started again.
    bool holdsWifi();

    /// Why the last start failed, in words for the menu.
    const char *why();
    int failStage();

    /// Going online without stopping the program: connectBegin, then
    /// connectStep once a frame until it says Ready (host and scan may then
    /// be asked) or Failed (why() says why). A step may take a moment of its
    /// own -- the Wi-Fi started, the relay's name asked of the network -- but
    /// none waits for the network or the relay. Once Ready, Ready at once
    /// until powerDown.
    enum class Connect : std::uint8_t
    {
        Off,
        Starting, ///< the Wi-Fi being started
        Joining,  ///< one of the console's saved networks being joined
        Finding,  ///< the relay's name being looked up
        Waiting,  ///< for the relay to answer
        Ready,
        Failed,
    };
    void connectBegin();
    Connect connectStep();
    /// What it is doing now, in words for the screen.
    const char *connectText();
    /// Given up before Ready (the Wi-Fi stays started: holdsWifi).
    void connectCancel();
    bool ready();
    /// While the game is busy (a map loading): what has come read, the IP
    /// stack let run, and a Ping each second -- so that the relay does not
    /// take the console for gone, nor the console the relay. Nothing if not
    /// online (and on a DS, nothing at all).
    void keepAlive();

    /// Out of the room, and the relay told; the Wi-Fi stays connected.
    void shutdown();
    /// ... and the Wi-Fi given back altogether.
    void powerDown();

    // As NetLink's (its comments say what each is).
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
    /// Taking its session up again after the relay went quiet (the network
    /// dropped a moment): what the host says meanwhile is not heard.
    bool reconnecting();
    /// How the console and the relay stand: for the menus to say.
    enum class Link : std::uint8_t
    {
        Good,     ///< ... and what was asked is answered: the list, the room
        Asking,   ///< not answered yet
        NoAnswer, ///< for some seconds
        NoWifi,   ///< the network was lost: it is being joined again
    };
    /// ... with the last ping's time, and the percentage of the last half
    /// minute's not answered.
    Link link(int &pingMs, int &lost);
    bool refused();
    void send(const void *bytes, int size);
    int take(std::uint8_t *into, int &from);
    unsigned dropped();
    void address(std::uint8_t out[6]);

    // ----------------------------------------------------- at the door
    /// A client: who it is, for the host to be shown (before join).
    void setName(const char *name);
    /// A client refused: why, in words.
    const char *refusedText();
    /// Why the relay let this console go (a host, or a client of one), in
    /// words; null if it has not. It is no longer known to the relay then.
    const char *letGo();
    /// A host: one asking to come in, if there is (its ticket, and its name:
    /// kNetTextBytes) -- the same until it is answered.
    bool knock(int &ticket, char *name);
    void answer(int ticket, bool yes);

#ifndef HLDS_CHILD
    // ------------------------------------------- looking for players
    // (net/Seeker.cpp's: playing alone, who else is online is asked of the
    // relay now and then -- HlRelay.hpp's Seek. A match, its lobby and the
    // list of rooms take the relay's session for their own: it is over then.)
    enum class Seek : std::uint8_t
    {
        Coming,   ///< going online, or not answered yet
        On,       ///< answered: who is there is known
        NoSearch, ///< the relay is an older one, which has none
        Lost,     ///< no network, or no relay
    };
    /// connectBegin for a console that is playing: the Wi-Fi must have been
    /// started before (holdsWifi), and the card is not read. seekStep goes on
    /// with it.
    void connectAgain();
    /// Once Ready: look for players, as `name`.
    bool seek(const char *name);
    /// Every few frames, in play or not: how it is going, and how many
    /// others are there (-1: not known). It never waits, nor lets another
    /// thread run.
    Seek seekStep(int &online);
    /// Someone the player is to be told of, if there is (HlSeek.hpp): their
    /// name (kNetTextBytes), and whether they opened a match.
    bool seekNews(char *name, bool &match);

    // ----------------------------------------------------- voice
    /// A host: whether those in its room may talk (the relay passes Voice
    /// on only then). Said to the relay when it changes, and with the room.
    void allowVoice(bool allow);
    /// A packet said aloud (HlVoice.hpp: kVoiceAdpcmBytes), by `player`,
    /// numbered `number` (one more each packet), heard at `rate` Hz: to the
    /// others in the room.
    void sendVoice(int player, int number, int rate, const std::uint8_t *packet);
    /// The oldest packet another said that has come and is not yet read.
    bool takeVoice(int &player, int &number, int &rate, std::uint8_t *packet);
#endif

    /// (Diagnostic) the wireless library's own counts, in a line.
    void radioCounts(char *out, int room);
} // namespace hlrt::netrelay
