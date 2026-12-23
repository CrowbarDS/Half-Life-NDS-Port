#pragma once

// The host's files a console sent the game keeps on its SD card, encrypted
// (HlDlCache.hpp, HlDlStore.hpp), and the game played from them: a DSi's in
// DSi mode alone (Global::guestCard). With its keys, which only the host has,
// they are read as the host's own card is:
//
//  - a map's archive whole, decrypted into memory as the map is loaded, and
//    mounted as a bank of the "air:" drive's (HlNpacBank.hpp): the card is not
//    waited for in play, but for what comes next;
//  - what every map shares (common.npac) stays on the card, its index in
//    memory: a file of it is read whole when it is first read from.
//
// All of it is in the program's DSi part, which a DS has not got: a DS
// guest's code asks Global::guestCard before any call.

#ifdef HLDS_CHILD
#include <cstdint>

#include "HlAirBank.hpp"
#include "HlDlCache.hpp"

namespace hlrt::files
{
    /// The files of the host whose keys these are, and of the contents it
    /// sent keys for (a bit each, DlContent). False: no memory, or no card.
    bool open(const hldata::DlGuestKeys &keys, std::uint8_t contents);
    void close();

    bool hasMap(const char *map);
    /// `map` in memory, its files the "air:" drive's. (The last map's let go
    /// of first: nothing of it may still be loaded.) False: not had, no
    /// memory, or not read as it was written.
    bool beginMap(const char *map, void (*progress)(int percent));

    /// A family of the game's (dlplay/<family>.dsl), whole: malloc'd, the
    /// caller's.
    bool family(hldata::GameFamily family, std::uint8_t *&data, std::uint32_t &size);

    /// A file of what every map shares, by its path's hash (nameHash).
    bool commonFind(std::uint32_t name, hldata::AirBankEntry &entry);
    /// Its bytes as it is stored, malloc'd: the caller's. Null: no memory, or
    /// the card would not.
    std::uint8_t *commonRead(std::uint32_t offset, std::uint32_t size);

#ifdef HLDS_CHILD_SDSET
    /// A test's (child/build.py): the files on the card with the keys, the
    /// map to start in and where in it beside them.
    void testStart();
#endif
} // namespace hlrt::files
#endif
