#pragma once

// What the installer decides, with no window and no Qt: where Half-Life is,
// which volume is the console's card, and how a finished conversion is put on
// it. Everything here is given what it looks at, so it can be tested with
// folders made up for the purpose; what only a running system can say (its
// volumes, its registry) is the application's to find out and hand in.

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

#include "GameSource.hpp"
#include "HlGame.hpp"
#include "HlRelayHost.hpp"
#include "RomHeader.hpp"

namespace hlds::install
{
    // ------------------------------------------------------------- Half-Life

    /// The libraries a Steam folder's steamapps/libraryfolders.vdf names.
    std::vector<std::filesystem::path> steamLibraries(const std::string &vdf);

    /// Where Steam may be for someone with this home folder, on this system.
    enum class System
    {
        Linux,
        Windows,
        Mac,
    };
    std::vector<std::filesystem::path> steamRoots(const std::filesystem::path &home, System system);

    struct GameFolder
    {
        std::filesystem::path valve; ///< the "valve" folder, whichever way it was reached
        bool ok = false;             ///< a game can be installed from it: Half-Life, an expansion, or both
        std::string why;             ///< if not, a sentence for the player
        bool halfLife = false;       ///< Half-Life's own maps are there (some part of them)
        bool campaign = false;       ///< the whole game, c0a0 to the end
        bool hazardCourse = false;
        bool uplink = false;
        int maps = 0;
        /// The expansions beside it (Blue Shift's "bshift", Opposing
        /// Force's "gearbox"), each with its first map and its training's.
        /// (Opposing Force is a DSi's only: HlGame.hpp's dsiOnly.)
        std::vector<std::filesystem::path> expansions;
        /// The PlayStation 2 version (hlds/Ps2Disc.hpp). As it is on its
        /// disc (`onDisc`), `valve` is the disc's root, and what it holds is
        /// known once it is unpacked (DiscImage.hpp's unpackGame).
        bool ps2 = false, onDisc = false;
        /// The disc image it was copied from, if it came from one: `valve`
        /// is then the copy's (DiscImage.hpp).
        std::filesystem::path image;
    };
    /// What is at `folder`: the valve folder itself, the game's folder above it
    /// ("Half-Life"), an expansion's folder (the valve folder beside it is
    /// looked at), or something else. A valve folder without Half-Life's maps
    /// will do with an expansion beside it: what the expansion lacks is in
    /// it. Names are compared without case. The PlayStation 2 disc's root (or
    /// its own VALVE folder) will do too: that is a game still to be unpacked.
    GameFolder checkGame(const std::filesystem::path &folder);
    /// ... the same, of a folder in `source` (a disc image's).
    GameFolder checkGameIn(const GameSource &source, const std::filesystem::path &folder);
    /// How much of the games a folder has: the campaign counts most, then the
    /// Hazard Course, then Uplink, then each expansion. (The order findGames
    /// gives.)
    int gameWorth(const GameFolder &game);

    /// Every Half-Life under `root` in `source`, at most `depth` folders
    /// down, looking into at most `budget` folders: a disc or an image with a
    /// copy of the game somewhere on it. The most complete first.
    std::vector<GameFolder> searchTree(const GameSource &source, const std::filesystem::path &root, int depth,
                                       int budget);
    /// A disc's file system, as a system names it ("iso9660", "udf",
    /// "CDFS"...). (Not squashfs: read-only, but a snap's, never a disc.)
    bool isDiscFormat(const std::string &name);
    /// The folders of `game` (found in `source`) to copy off a disc: its valve
    /// folder, the expansions beside it, and every translation of them
    /// (`valve_french`... -- the converter's gameLanguages rule).
    std::vector<std::filesystem::path> foldersToCopy(const GameSource &source, const GameFolder &game);

    /// Every Half-Life that can be found: `roots` (Steam's) and their libraries,
    /// then `others`. The most complete first, each once.
    std::vector<GameFolder> findGames(const std::vector<std::filesystem::path> &roots,
                                      const std::vector<std::filesystem::path> &others);

    // ------------------------------------------------------------- the parts

    enum class Part
    {
        Campaign,
        HazardCourse,
        Uplink,
        Multiplayer,
    };
    /// Which part a map's name makes it: the campaign's are all c<n>a..., and
    /// what is left of the game's folder is for matches.
    Part partOfMap(const std::string &name);
    /// The same, for a map of `game`'s: an expansion's are its campaign (its
    /// training with it), and Opposing Force's op4* its matches, They
    /// Hunger's thdm*.
    Part partOfMap(hldata::GameId game, const std::string &name);
    /// An expansion's maps that are installed: its campaign and its training,
    /// and Opposing Force's deathmatch and Capture the Flag maps, op4_*,
    /// op4ctf_* and op4cp_* (points to hold); not They Hunger's thdm*,
    /// a game with no matches.
    bool expansionMap(const std::string &name);

    /// Where NEW GAME starts with only `maps` of `game` installed: the game's
    /// own first map, else its first campaign map, else the first map; empty
    /// with none.
    std::string startMapOf(hldata::GameId game, const std::vector<std::string> &maps);

    /// What leaving some of `game`'s maps out costs, `chosen` of `all` kept.
    struct LeftOut
    {
        int count = 0;             ///< maps left out
        bool start = false;        ///< the game's own first map
        int campaign = 0;          ///< campaign maps left out while others are kept: level changes that go nowhere
        bool hazardCourse = false; ///< part of the Hazard Course kept: it can't be sent as a demo
        bool uplink = false;       ///< the same, Uplink
    };
    LeftOut leftOut(hldata::GameId game, const std::vector<std::string> &all, const std::vector<std::string> &chosen);

    /// How much a set of `maps` comes to on the card, near enough to warn by.
    std::uint64_t spaceFor(int maps);

    // --------------------------------------------------------------- the card

    struct Volume
    {
        std::filesystem::path root;
        std::string name;
        std::string format;      ///< as the system calls it: "vfat", "FAT32", "exfat"...
        std::uint64_t total = 0, free = 0;
        bool removable = false;
        bool system = false;     ///< holds the running system or the player's home
        bool readOnly = false;
        bool hasNds = false;     ///< an _nds folder at its root
        bool hasTwilight = false;
    };

    enum class Format
    {
        Good,  ///< FAT32
        Warn,  ///< exFAT: homebrew loaders vary
        Other, ///< not FAT: fine if the player knows their loader reads it
    };
    Format formatOf(const std::string &name);

    /// How much like the console's card it looks; below 0: never picked by
    /// itself. The best is the one to preselect.
    int scoreVolume(const Volume &volume, std::uint64_t needed);
    /// `volumes` with those that are never offered gone, the best first.
    std::vector<Volume> rankVolumes(std::vector<Volume> volumes, std::uint64_t needed);
    /// An _nds and TWiLight look, filled in from what is on it.
    void lookAtVolume(Volume &volume);

    // --------------------------------------------------------------- the copy

    struct CopyPlan
    {
        struct Item
        {
            std::filesystem::path from, to;
            std::uint64_t bytes = 0;
        };
        std::vector<Item> copy;    ///< what differs, the manifest last
        std::vector<std::filesystem::path> remove; ///< of ours, no longer wanted
        std::uint64_t bytes = 0;
        int same = 0;              ///< files already there
        std::filesystem::path card; ///< its root: how much room it has decides when what goes, goes
    };
    /// Where a card keeps a game: a place for each (its GameId), and one more
    /// for Half-Life's PlayStation 2 version, which a card may have beside
    /// the PC's (HlGame.hpp's cardFolder). What says `place` below takes any.
    inline constexpr int kPlacePs2 = hldata::kGameCount, kPlaces = kPlacePs2 + 1;
    /// Game `game`'s place, the PlayStation 2 version's or not.
    inline constexpr int placeOf(int game, bool ps2)
    {
        return ps2 && game == hldata::kGameHalfLife ? kPlacePs2 : game;
    }
    /// ... the game at a place.
    inline constexpr int gameOfPlace(int place) { return place == kPlacePs2 ? static_cast<int>(hldata::kGameHalfLife) : place; }
    /// ... its folder under _nds/hl_nds/data ("" for the PC's Half-Life).
    std::string placeFolder(int place);

    /// A bit for each place (1 << placeOf): those being installed.
    inline constexpr unsigned kAllGames = (1u << kPlaces) - 1;
    /// The place a file of a _nds/hl_nds/data is at, by its folder (the PC's
    /// Half-Life's, those in none of the others').
    int placeOfDataFile(const std::string &relative);
    /// From `data` (a finished _nds/hl_nds/data), to `card`'s, the ROMs (those
    /// there are) to its root, of the `games` being installed only: what
    /// another game has on the card is left as it is. A game's ROM (by its
    /// name, RomHeader.hpp's kRomNames) goes only if its game's data is on
    /// the card or going there; one whose game's data is on neither goes. A
    /// game's files no longer in `data` go only if `data` has that game
    /// whole (its manifest). The player's saves, settings and achievements
    /// are never part of it.
    CopyPlan planCopy(const std::filesystem::path &data, const std::vector<std::filesystem::path> &roms,
                      const std::filesystem::path &card, unsigned games = kAllGames);

    /// The data at `place` (its manifest) in `data`, a _nds/hl_nds/data.
    bool gameDataIn(const std::filesystem::path &data, int place);
    /// ... of game `game`, any version of it: what its program can play.
    bool gamePlayableIn(const std::filesystem::path &data, int game);

    /// What an install does with a game's maps already on the card.
    enum class CardMode
    {
        Replace, ///< the card has the maps chosen, and no others of the game's
        Add,     ///< the maps chosen are put on it; the others there stay
        Remove,  ///< the maps chosen are taken off it; nothing is converted
    };
    /// The maps at `place` on the card whose root is `card`, by their
    /// archives: lower-case, sorted.
    std::vector<std::string> mapsOnCard(const std::filesystem::path &card, int place);
    /// Whose maps those are (HlGame.hpp's kEdition*: the PC's
    /// or its PlayStation 2 version's), by their manifest; -1 without one.
    int editionOnCard(const std::filesystem::path &card, int place);
    /// The maps of a game the card has after an install, `chosen` given
    /// and `onCard` there before: sorted, each once.
    std::vector<std::string> mapsAfter(CardMode mode, const std::vector<std::string> &chosen,
                                       const std::vector<std::string> &onCard);
    /// Game `game`'s icon in `data` (the converter's, shared/HlIcon.hpp),
    /// into `out` -- the PC's before its PlayStation 2 version's; false if
    /// there is none whole.
    bool iconIn(const std::filesystem::path &data, int game, std::vector<std::uint8_t> &out);
    /// Whether game `game`'s program goes on a card for `device`, its data
    /// there or not: each with its data; Opposing Force's never for a DS (a
    /// DSi's game only).
    bool romWanted(int game, Device device, bool dataThere);

    /// bytes done, of all; the file now.
    using CopyProgress = std::function<void(std::uint64_t, std::uint64_t, const std::string &)>;
    /// Each file to a temporary name, read back, then into place, the
    /// manifests last; what is no longer wanted goes after them (before, only
    /// when the card would not have the room otherwise). So a card pulled out
    /// or a run cancelled leaves the last manifest in charge, with every map
    /// it lists, and the next run carries on. False, and why, if it did not
    /// finish.
    bool runCopy(const CopyPlan &plan, const CopyProgress &progress, const std::atomic<bool> *cancel,
                 std::string &why);
    // ------------------------------------------------------------- online
    /// The project's relay for online play (tools/relay), which a card is
    /// given unless it says another; and where it was before.
    inline constexpr const char *kRelayHost = HL_RELAY_HOST;
    inline constexpr const char *kRelayOldHost = HL_RELAY_OLD_HOST;
    inline constexpr int kRelayPort = 27500;

    enum class IniPut
    {
        Kept,    ///< the card says where its relay is already: left as it is
        Written, ///< there was none: the project's, now
        Moved,   ///< it said where the project's relay was: where it is, now
        Failed,
    };
    /// `<card>/_nds/hl_nds/data/server.ini`, saying where the relay is (the
    /// console's ONLINE needs it), unless the card has one: one that says
    /// another relay is the player's own choice, and is never written over.
    /// One that says where the project's relay was is told where it is, the
    /// rest of the file as it was.
    IniPut putServerIni(const std::filesystem::path &card, std::string &why);
    // ------------------------------------------------------------- the stage
    /// Where this user's programs keep what they can make again: $XDG_CACHE_HOME
    /// or ~/.cache, ~/Library/Caches on macOS, %LOCALAPPDATA% on Windows.
    /// Empty if the system says none.
    std::filesystem::path userCacheFolder();
    /// Where the converter keeps its own files for the card at `card` (the
    /// stage: what the archives are made from, found again by the next
    /// run), when it is not told: `<card>-stage` if one is there already (a
    /// card converted before carries on where it was; `kept` then true);
    /// else a folder of its own under `cache` (userCacheFolder), named for
    /// the card -- never in the folder it is run from, nor beside a card at
    /// a drive's or a mount's root. With no `cache`, beside the card.
    std::filesystem::path defaultStage(const std::filesystem::path &card, const std::filesystem::path &cache, bool &kept);
} // namespace hlds::install
