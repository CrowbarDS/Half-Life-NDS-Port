#pragma once

// SEND DEMO, from a DSi: the demos' files as they are on this card, sent to
// consoles that keep them on their SD cards (HlDlSend.hpp says which, in what
// order, and how far each console is; the pieces go as a map to a console with
// the game does, NetGame's fetchHostFrame). What each file comes to is found
// while the consoles come and are sent the program, and kept for next time.
//
// Each console's keys are made here the first time it asks for them, and kept
// on this card alone (saves/dlsend/): its files are of no use without them.
//
// A DSi's alone: a DS has not the memory, and sends its demo as it is played
// (NetGame's demo server) -- which is also what a console with no SD card, or
// whose owner will not have the files on it, is given.

#ifndef HLDS_CHILD
#include <cstdint>
#include <cstdio>

#include <nds/ndstypes.h>

#include "Global.hpp" // (HL_TWL_CODE)

#ifndef HL_DL_CODE
#define HL_DL_CODE HL_TWL_CODE
#endif
#include "HlDlSend.hpp"

#include "HlGameBuild.hpp"
#if !HLDS_WITH(NET)
// (A game with none between consoles: what its menus ask, as NetGameOff.hpp.)
namespace hlrt::dlhost
{
    inline constexpr bool on() { return false; }
    inline constexpr bool ready() { return true; }
    inline constexpr bool done() { return false; }
    inline constexpr int percent() { return 0; }
    inline constexpr void frame() {}
    inline constexpr void end() {}
} // namespace hlrt::dlhost
#else
namespace hlrt::dlhost
{
    /// Room for it, and what every map shares first. False: no memory.
    bool begin();
    /// A file more, by its path on a card: in the order they are to be had.
    /// (One this card has not is passed over; one had already too.)
    void add(hldata::DlContent content, const char *path);
    void end();
    bool on();

    /// Once a frame, from begin on: what the files come to, a slice at a time.
    void frame();
    /// ... all known: consoles can be told of them.
    bool ready();
    /// ... else how far it is.
    int percent();

    /// What SetList sends, malloc'd: the caller's. 0: not ready, or no memory.
    std::uint32_t list(std::uint8_t *&data);
    /// What SetFile sends, open at its start. Null: no such file.
    std::FILE *file(std::uint32_t index, const hldata::DlOffered *&offered);
    /// The frame that gives console `guest` (its address's four bytes) its
    /// keys of `contents`: its length; 0: they could not be made, or kept.
    int keys(std::uint32_t guest, std::uint8_t contents, std::uint8_t *frame, int size);

    /// Once a frame, the game open: who is in it.
    void present(unsigned consoles);
    /// A console's word of its copy (kMapHave*), and how far.
    void heard(int console, std::uint8_t what, int permille);
    /// ... as it was last heard. DlGiving::kUnheard: nothing yet.
    std::uint8_t stands(int console, int &permille);
    /// Whether that is as far as the first demo's end.
    bool playable(int permille);
    /// All who came have gone, one of them at least with a demo to play.
    bool done();
} // namespace hlrt::dlhost
#endif
#endif
