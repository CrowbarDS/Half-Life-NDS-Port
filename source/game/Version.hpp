#pragma once

// Which Half-Life is played: the PC's, or its PlayStation 2 version, each in a
// folder of its own on the card (shared/HlGame.hpp's cardFolder), with its own
// maps, music, saves and achievements. A card with both is started with the
// one played last, and the title has a row that goes over to the other
// (ui/Menu.cpp). Only Half-Life's ROM has a choice.

#include <string>
#include <vector>

#include "HlGameBuild.hpp"
#include "HlNetMaps.hpp"

namespace hlrt::version
{
#if HLDS_WITH(HALFLIFE) && !defined(HLDS_CHILD)
    /// At start-up, before the manifest is read: which is played (the one
    /// played last if the card has it, else the one it has).
    void pickStart();
    /// The card has both.
    bool both();
    /// The other one played instead, from the title (no map loaded): its
    /// archive, its manifest -- its start and its matches' maps, in
    /// `startMap` and `maps` -- its saves and its pictures. False, and as it
    /// was, if its data cannot be read: `why` says so.
    bool change(std::string &startMap, std::vector<hldata::NetMapInfo> &maps, const char *&why);
    /// ... at start-up, where the one picked could not be read: only which
    /// folder is played.
    void other();
#else
    inline constexpr bool both() { return false; }
#endif
} // namespace hlrt::version
