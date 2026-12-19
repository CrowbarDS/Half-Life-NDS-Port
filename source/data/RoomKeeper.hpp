#pragma once
// A DS short of memory: what it gives up, rather than stop.
//
// A DS with no Expansion Pak has one heap for everything, and a map that
// fills it used to end in "Not enough memory for this map". Now, before a
// block is refused, what the game can do without goes, in this order:
//
//   in play   the map's sounds that nothing is playing, the one begun
//             longest ago first (Sound::letGoOne): read again when next
//             played, if there is room then -- else not heard. Asked by the
//             guard as a block is refused (Guard.hpp's setShedHook), and
//             every frame when the heap comes near its end or the guard's
//             last room has gone (which is then taken back).
//   at load   a map that does not fit is let go and loaded once more, lean
//             (main.cpp's loadLevel): without its lights that change and
//             the debris of what breaks; its level's block taken first,
//             before the old map's holes, the game's families after it.
//
// The player is told once a map (sayOnce). A DSi, a DS with a Pak, and a
// console sent the game (whose maps were measured to fit) do none of it.

#include <cstddef>
#include <cstdint>

namespace hlrt::room
{
    struct Counts
    {
        bool lean = false;
        std::uint16_t soundsLetGo = 0;
        std::uint16_t reserveTaken = 0; ///< the guard's last room taken back in play
    };

#ifndef HLDS_CHILD
    /// Once, at start-up, the Pak known: on a DS without one, the guard's
    /// hook set (on the calling thread: the main one).
    void setUp();
    /// Whether this console gives things up (a DS with no Pak).
    bool on();

    /// A map's load begins: lean (its second try) or not. The counts begin
    /// again, and nothing is kept watch on until play.
    void beginLoad(bool lean);
    /// Whether the load under way is the lean one.
    bool lean();
    /// Play begins (the load done): where the heap's live bytes may go
    /// before sounds go to keep room free.
    void beginPlay();
    /// Every pass of the main loop, out of drawing.
    void frameTick();
    Counts counts();
    /// Once a map, the first time something was given up in it: what to
    /// say of it (under "LOW MEMORY"). Null otherwise.
    const char *sayOnce();
#else
    // (The child gives nothing up: none of it is there.)
    inline void setUp() {}
    inline bool on() { return false; }
    inline void beginLoad(bool) {}
    inline bool lean() { return false; }
    inline void beginPlay() {}
    inline void frameTick() {}
    inline Counts counts() { return Counts(); }
    inline const char *sayOnce() { return nullptr; }
#endif
} // namespace hlrt::room
