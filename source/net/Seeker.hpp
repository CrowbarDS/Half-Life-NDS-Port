#pragma once

// SEARCH FOR PLAYERS (ONLINE SETTINGS, a DSi's): while the player plays
// alone, the console is online and asks the relay now and then who else is
// (HlRelay.hpp's Seek; dll/online/NetRelay.arm.cpp). They are told of as
// they come, in a line at the top of the picture, and the pause page offers
// PLAY ONLINE.
//
// It begins at the title and nowhere else: the online library and its IP
// stack are then low in the heap, under the map, and what starting the Wi-Fi
// holds up is not a game. In play a connection lost is only taken up again.
// Nothing here waits: with no network it is tried again now and then.
//
// Once the Wi-Fi is the Internet's, local wireless is over until the game is
// started again (NetRelay.hpp, holdsWifi): ONLINE SETTINGS says so.

#include <cstdint>

#include "HlGameBuild.hpp"

#if HLDS_WITH(NET) && !defined(HLDS_CHILD)
#include <nds.h>
#include "Settings.hpp"
#endif

namespace hlrt::seeker
{
    /// What the menu's own online pages leave it to do.
    enum class Held : std::uint8_t
    {
        No,
        /// The networks and the relay are being chosen: what is up goes on,
        /// but nothing is begun (the networks near are heard with the radio
        /// in local play's mode, which is over once it is).
        Start,
        All, ///< the menu is going online itself: the connection is its
    };

#if HLDS_WITH(NET) && !defined(HLDS_CHILD)
    namespace detail
    {
        /// It has begun, and is to be let go of if it is turned off. (Read
        /// on a DS too, where it stays false.)
        extern bool begun;
        void prepare();
        void frame(bool title, Held held);
        void changed();
        int online();
        bool news(char *line, int size);
    } // namespace detail

    /// Before the title's pictures are read: the online library loaded, if
    /// it will be wanted (loaded later, it puts them away and back).
    inline void prepare()
    {
        if (isDSiMode() && settings.seekPlayers)
            detail::prepare();
    }
    /// Once a frame, at the title and in play.
    inline void frame(bool title, Held held)
    {
        if (isDSiMode() && (settings.seekPlayers || detail::begun))
            detail::frame(title, held);
    }
    /// The networks or the relay's address were changed: what is up goes,
    /// and begins again with them.
    inline void changed()
    {
        if (detail::begun)
            detail::changed();
    }
    /// How many others are online; -1: not known (not online, or not on).
    inline int online() { return detail::begun ? detail::online() : -1; }
    /// Something to tell the player, if there is, in a line: asked only when
    /// it can be shown, as it is not given twice.
    inline bool news(char *line, int size) { return detail::begun && detail::news(line, size); }
#else
    inline void prepare() {}
    inline void frame(bool, Held) {}
    inline void changed() {}
    inline int online() { return -1; }
    inline bool news(char *, int) { return false; }
#endif
} // namespace hlrt::seeker
