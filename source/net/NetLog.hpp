#pragma once

// What an online session came to, for whoever looks into one that went
// badly: when the relay stopped answering, when the Wi-Fi was joined again
// and how long that took, how fast a map went. Kept in the DSi's memory
// while it goes on, and written to the card's _nds/hl_nds/data/online.log
// as online play is left -- never in play, and nothing of who was there or
// of the network's name. A DS keeps none, nor does a console sent the game.

#include <cstdint>

namespace hlrt::netlog
{
    enum class What : std::uint8_t
    {
        Online,   ///< the relay answered (`a`: seconds it took)
        Failed,   ///< it could not be reached (`a`: the stage, NetLink's failStage)
        Hosting,
        Looking,
        Joining,
        InLobby,
        Playing,
        Ended,    ///< `text`: why
        Left,
        Link,     ///< `a`: netrelay::Link; `b`: seconds since the last change
        Ping,     ///< the last half minute's (`a`: ms, `b`: percent lost)
        MapSends, ///< a map being sent (`a`: KB)
        MapSent,  ///< ... and gone (`a`: KB, `b`: seconds; `c`: pieces sent again)
        MapComes, ///< a map coming from the host (`a`: KB)
        MapCame,  ///< ... and here (`a`: KB, `b`: seconds; `c`: ms spent writing it)
        MapStops, ///< nothing of it for some seconds (`a`: KB so far)
        CardBad,  ///< the card would not give what is sent (`a`: KB of it)
    };
#ifndef HLDS_CHILD
    void note(What what, std::uint32_t a = 0, std::uint32_t b = 0, std::uint32_t c = 0, const char *text = nullptr);
    /// Once a frame while online: what changed between console and relay.
    void watch();
    /// To the card, and forgotten.
    void save();
#else
    inline void note(What, std::uint32_t = 0, std::uint32_t = 0, std::uint32_t = 0, const char * = nullptr) {}
#endif
} // namespace hlrt::netlog
