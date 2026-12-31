#pragma once

// What is on a card already, set beside this converter: which games, whether
// its maps and its programs are this one's, and the programs alone put on it.

#include <array>
#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <vector>

#include "BundledRom.hpp"
#include "Install.hpp"
#include "RomHeader.hpp"

namespace hlds::install
{
    /// The games' programs this converter has, by GameId (BundledRom.hpp's;
    /// a test's own). Empty: none.
    using Programs = std::array<std::span<const std::uint8_t>, kRomGames>;

    /// A game's maps on the card, as this converter's program finds them.
    enum class MapsAre
    {
        Current, ///< in the format this converter makes
        Older,   ///< an older one, which is still read
        TooOld,  ///< one no longer read: the game says to convert again
        Newer,   ///< a newer converter's: this one's program does not read it
        Damaged, ///< its list is not whole
    };
    /// A game's program at the card's root.
    enum class ProgramIs
    {
        Same,    ///< this converter's (made for whichever console)
        Other,   ///< another
        Missing,
        Unknown, ///< this converter was built with none
    };

    struct CardGame
    {
        int place = 0;       ///< Install.hpp's placeOf
        int maps = 0;
        std::string version; ///< the converter's that made its list; empty: not known
        MapsAre mapsAre = MapsAre::Damaged;
        ProgramIs program = ProgramIs::Unknown;
        /// Made by a newer converter than this one.
        bool newer = false;

        bool programWanted() const
        {
            return !newer && mapsAre != MapsAre::Newer && (program == ProgramIs::Other || program == ProgramIs::Missing);
        }
        bool convertWanted() const
        {
            return !newer && (mapsAre == MapsAre::Older || mapsAre == MapsAre::TooOld || mapsAre == MapsAre::Damaged);
        }
    };
    /// Every game on the card at `card`, in the places' order; none: a card
    /// with nothing of ours. `ours`: this converter's version.
    std::vector<CardGame> gamesOnCard(const std::filesystem::path &card, const Programs &programs, const std::string &ours);

    /// Whether what is chosen of a game is on the card already, as this
    /// converter (`ours`) would make it: all of `chosen` (in lower case) and
    /// nothing `mode` would take off, in the list its converter finished, by a
    /// release from `since` on (Converter.hpp's kMapsSince) that is not newer
    /// than this one. What the card does not say -- the
    /// language, which models -- is not known: the player is asked.
    bool mapsStand(const std::filesystem::path &card, int place, bool ps2, CardMode mode, const std::vector<std::string> &chosen,
                   const std::string &ours, const std::string &since);
    /// The same of a map converted on this computer, by the stamps kept of it
    /// (InstallWorker.cpp's stampOf: the version, the recipe, the program's
    /// size and time, then what it was made of): `stamp` is `now`, or an
    /// earlier release's from `since` on and otherwise the same. A build
    /// between two releases takes none but its own.
    bool stampStands(const std::string &stamp, const std::string &now, const std::string &since);

    /// One program, as putPrograms left it.
    struct ProgramPut
    {
        int game = 0;
        bool forDevice = true; ///< false: its game is on the card, but it is not for that console
        RomPut put = RomPut::Same;
        std::string iconNote;  ///< why its game's icon was not put on it; empty: it was, or there is none
    };
    /// The programs of the games on the card, made for `device`, each with
    /// its game's icon, at its root: each if the one there is not that
    /// already. False, and why, at the first that could not be (`done`:
    /// those before it).
    bool putPrograms(const std::filesystem::path &card, Device device, const Programs &programs,
                     std::vector<ProgramPut> &done, std::string &why);
} // namespace hlds::install
