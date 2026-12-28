#include "Install.hpp"
#include "BundledRom.hpp"
#include "HlGame.hpp"
#include "HlIcon.hpp"
#include "HlIni.hpp"
#include "HlManifest.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <map>
#include <memory>
#include <set>

#ifdef _WIN32
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <fcntl.h>
#include <unistd.h>
#endif

namespace fs = std::filesystem;

namespace hlds::install
{
    namespace
    {
        std::string lower(std::string text)
        {
            std::transform(text.begin(), text.end(), text.begin(),
                           [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            return text;
        }

        /// `name` in `folder`, whatever its case; empty if there is none.
        fs::path findNoCase(const fs::path &folder, const std::string &name)
        {
            std::error_code ec;
            const std::string wanted = lower(name);
            for (auto it = fs::directory_iterator(folder, ec); !ec && it != fs::directory_iterator(); it.increment(ec))
            {
                if (lower(it->path().filename().string()) == wanted)
                    return it->path();
            }
            return {};
        }

        /// `name` in `folder` of `source`, whatever its case; empty if there
        /// is none. (`dir`: only a folder will do.)
        fs::path findIn(const GameSource &source, const fs::path &folder, const std::string &name, bool dir = false)
        {
            std::vector<SourceEntry> entries;
            if (!source.list(folder, entries))
                return {};
            const std::string wanted = lower(name);
            for (const SourceEntry &entry : entries)
            {
                if ((!dir || entry.dir) && lowerName(entry.name) == wanted)
                    return folder / entry.name;
            }
            return {};
        }

        /// Whether the pak archive `pak` (a file of this computer's) holds
        /// `name` (forward slashes, any case). (Its table: PakFile.hpp.)
        bool pakHolds(const fs::path &pak, const std::string &name)
        {
            std::ifstream in(pak, std::ios::binary);
            unsigned char head[12];
            if (!in.read(reinterpret_cast<char *>(head), sizeof head) || std::memcmp(head, "PACK", 4) != 0)
                return false;
            const auto le32 = [](const unsigned char *p)
            {
                return static_cast<std::uint32_t>(p[0]) | static_cast<std::uint32_t>(p[1]) << 8 |
                       static_cast<std::uint32_t>(p[2]) << 16 | static_cast<std::uint32_t>(p[3]) << 24;
            };
            const std::uint32_t at = le32(head + 4), length = le32(head + 8);
            if (length % 64 != 0 || length > (64u << 20))
                return false;
            std::vector<unsigned char> table(length);
            in.seekg(at);
            if (length != 0 && !in.read(reinterpret_cast<char *>(table.data()), length))
                return false;
            const std::string wanted = lower(name);
            for (std::uint32_t i = 0; i < length; i += 64)
            {
                std::string entry(reinterpret_cast<const char *>(&table[i]),
                                  strnlen(reinterpret_cast<const char *>(&table[i]), 56));
                std::replace(entry.begin(), entry.end(), '\\', '/');
                if (lower(entry) == wanted)
                    return true;
            }
            return false;
        }

        /// Whether game folder `folder` has map `map`: loose in its maps
        /// folder, or (a folder of this computer's) in one of its pak
        /// archives, as They Hunger keeps its maps.
        bool hasMap(const GameSource &source, const fs::path &folder, const std::string &map)
        {
            const fs::path maps = findIn(source, folder, "maps", true);
            if (!maps.empty() && !findIn(source, maps, map + ".bsp").empty())
                return true;
            if (dynamic_cast<const FolderSource *>(&source) == nullptr)
                return false;
            std::vector<SourceEntry> entries;
            source.list(folder, entries);
            for (const SourceEntry &entry : entries)
            {
                const std::string file = lowerName(entry.name);
                if (!entry.dir && file.size() > 7 && file.rfind("pak", 0) == 0 &&
                    file.compare(file.size() - 4, 4, ".pak") == 0 && pakHolds(folder / entry.name, "maps/" + map + ".bsp"))
                    return true;
            }
            return false;
        }

        /// The maps of the campaign that say it is all there: its first, one
        /// from each stretch, and its last.
        const char *const kCampaignMarks[] = {"c0a0", "c1a0", "c2a1", "c3a1", "c4a1", "c5a1"};
        const char *const kHazardMarks[] = {"t0a0", "t0a0d"};
        const char *const kUplinkMarks[] = {"hldemo1", "hldemo3"};

        std::uint64_t sizeOf(const fs::path &path)
        {
            std::error_code ec;
            const std::uint64_t size = fs::file_size(path, ec);
            return ec ? 0 : size;
        }

        /// A file just written, onto the card itself: the system keeps what is
        /// written for a while, and a card taken out before it is gone there
        /// holds files of the right size with nothing in them. False if the
        /// card would not say it has it.
        bool flushToDisk(const fs::path &path)
        {
#ifdef _WIN32
            HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                                      FILE_ATTRIBUTE_NORMAL, nullptr);
            if (file == INVALID_HANDLE_VALUE)
                return false;
            const bool ok = FlushFileBuffers(file);
            return CloseHandle(file) && ok;
#else
            const int file = ::open(path.c_str(), O_WRONLY);
            if (file < 0)
                return false;
            const bool ok = ::fsync(file) == 0;
            return ::close(file) == 0 && ok;
#endif
        }

        /// Whether the two hold the same bytes. Anything that cannot be read
        /// is not the same: a file that would not open (another program
        /// holding it) used to count as already copied, and was never mended.
        bool sameFile(const fs::path &a, const fs::path &b)
        {
            std::error_code ec;
            if (!fs::exists(b, ec) || sizeOf(a) != sizeOf(b))
                return false;
            std::ifstream one(a, std::ios::binary), two(b, std::ios::binary);
            if (!one || !two)
                return false;
            auto bufferOne = std::make_unique<char[]>(65536);
            auto bufferTwo = std::make_unique<char[]>(65536);
            std::uint64_t compared = 0;
            while (one && two)
            {
                one.read(bufferOne.get(), 65536);
                two.read(bufferTwo.get(), 65536);
                if (one.gcount() != two.gcount() ||
                    std::char_traits<char>::compare(bufferOne.get(), bufferTwo.get(), static_cast<std::size_t>(one.gcount())) != 0)
                    return false;
                compared += static_cast<std::uint64_t>(one.gcount());
            }
            return (one.eof() && two.eof()) && compared == sizeOf(a);
        }

        /// What the player made, and the converter never does. (server.ini:
        /// where the relay for online play is, written by the player.)
        bool playersOwn(const std::string &path)
        {
            // (An expansion's, in its folder: its saves and achievements.)
            std::string relative = path;
            for (int place = 0; place < kPlaces; ++place)
            {
                const std::string folder = placeFolder(place);
                if (!folder.empty() && relative.rfind(folder, 0) == 0)
                    relative = relative.substr(folder.size());
            }
            return relative == "settings.dat" || relative == "achievements.dat" || relative == "perf.txt" ||
                   relative == "server.ini" ||
                   relative.rfind("saves", 0) == 0 || relative.rfind("debug_", 0) == 0;
        }
    } // namespace

    std::vector<fs::path> steamLibraries(const std::string &vdf)
    {
        // "path"		"C:\\Games\\Steam": the only thing wanted of it.
        std::vector<fs::path> out;
        std::size_t at = 0;
        const std::string lowered = lower(vdf);
        while ((at = lowered.find("\"path\"", at)) != std::string::npos)
        {
            at += 6;
            const std::size_t open = vdf.find('"', at);
            if (open == std::string::npos)
                break;
            std::string path;
            std::size_t c = open + 1;
            for (; c < vdf.size() && vdf[c] != '"'; ++c)
            {
                if (vdf[c] == '\\' && c + 1 < vdf.size())
                    ++c;
                path.push_back(vdf[c]);
            }
            if (!path.empty())
                out.emplace_back(path);
            at = c;
        }
        return out;
    }

    std::vector<fs::path> steamRoots(const fs::path &home, System system)
    {
        switch (system)
        {
        case System::Windows:
            return {"C:/Program Files (x86)/Steam", "C:/Program Files/Steam", "D:/Steam", "D:/SteamLibrary"};
        case System::Mac:
            return {home / "Library/Application Support/Steam"};
        case System::Linux:
            break;
        }
        return {home / ".steam/steam",
                home / ".steam/root",
                home / ".steam/debian-installation",
                home / ".local/share/Steam",
                home / ".var/app/com.valvesoftware.Steam/.local/share/Steam",
                home / "snap/steam/common/.local/share/Steam"};
    }

    std::string lowerName(const fs::path &name)
    {
        const std::u8string text = name.u8string();
        std::string out(text.begin(), text.end());
        for (char &c : out)
            c = c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
        return out;
    }

    bool FolderSource::list(const fs::path &dir, std::vector<SourceEntry> &out) const
    {
        out.clear();
        std::error_code ec;
        if (!fs::is_directory(dir, ec))
            return false;
        for (auto it = fs::directory_iterator(dir, ec); !ec && it != fs::directory_iterator(); it.increment(ec))
        {
            SourceEntry entry;
            entry.name = it->path().filename();
            entry.dir = it->is_directory(ec);
            if (!entry.dir)
                entry.size = sizeOf(it->path());
            out.push_back(std::move(entry));
        }
        return true;
    }

    GameFolder checkGame(const fs::path &folder)
    {
        return checkGameIn(FolderSource(), folder);
    }

    GameFolder checkGameIn(const GameSource &source, const fs::path &folder)
    {
        GameFolder game;
        game.valve = folder;
        std::vector<SourceEntry> entries;
        if (!source.list(folder, entries))
        {
            game.why = "That folder does not exist.";
            return game;
        }
        // The PlayStation 2 disc, by the archives Half-Life is in on it.
        const auto ps2Disc = [&](const fs::path &root)
        {
            const fs::path games = findIn(source, root, "valve", true), shared = findIn(source, root, "paks", true);
            return !games.empty() && !shared.empty() && !findIn(source, games, "pak0.pak").empty() &&
                   !findIn(source, shared, "global.pak").empty();
        };
        const bool inside = lowerName(folder.filename()) == "valve" && ps2Disc(folder.parent_path());
        if (inside || ps2Disc(folder))
        {
            game.valve = inside ? folder.parent_path() : folder;
            game.ok = game.ps2 = game.onDisc = game.halfLife = game.campaign = game.hazardCourse = true;
            return game;
        }
        game.ps2 = !findIn(source, folder, "ps2disc.txt").empty(); // (a copy of it: Ps2Disc.hpp)
        // An expansion's own folder ("bshift"): the valve folder beside it,
        // which has what the expansion lacks.
        const std::string name = lowerName(folder.filename());
        for (int g = 1; g < hldata::kGameCount; ++g)
        {
            if (name != hldata::gameInfo(static_cast<hldata::GameId>(g)).steamDir)
                continue;
            if (fs::path valve = findIn(source, folder.parent_path(), "valve", true); !valve.empty())
                return checkGameIn(source, valve);
        }
        // (Half-Life's mark on a folder: a mod's has its own wads.)
        const bool isHalfLife =
            !findIn(source, folder, "liblist.gam").empty() || !findIn(source, folder, "halflife.wad").empty();
        // Its maps here? Else the game's own folder, with "valve" in it; or
        // Steam's "steamapps/common" style, a level above that.
        const fs::path maps = findIn(source, folder, "maps", true);
        if (maps.empty() && !isHalfLife)
        {
            if (fs::path valve = findIn(source, folder, "valve", true); !valve.empty())
                return checkGameIn(source, valve);
            if (fs::path half = findIn(source, folder, "Half-Life", true); !half.empty())
                return checkGameIn(source, half);
            game.why = "No Half-Life here: this folder has no \"valve\" folder inside it.";
            return game;
        }
        std::map<std::string, bool> have;
        std::vector<SourceEntry> mapFiles;
        if (!maps.empty())
            source.list(maps, mapFiles);
        for (const SourceEntry &entry : mapFiles)
        {
            const std::string file = lowerName(entry.name);
            if (!entry.dir && file.size() > 4 && file.compare(file.size() - 4, 4, ".bsp") == 0)
            {
                have[file.substr(0, file.size() - 4)] = true;
                ++game.maps;
            }
        }
        const auto all = [&](const auto &marks)
        {
            for (const char *mark : marks)
            {
                if (!have.count(mark))
                    return false;
            }
            return true;
        };
        game.campaign = all(kCampaignMarks);
        game.hazardCourse = all(kHazardMarks);
        game.uplink = all(kUplinkMarks);
        game.halfLife = isHalfLife && (game.campaign || game.hazardCourse || game.uplink);
        // The expansions beside it: each a folder named as the game has it,
        // with its first map and its training's (in its pak archives, if it
        // keeps them there). (Beside a valve folder
        // without Half-Life's maps too: Blue Shift's own, or a Steam
        // library with an expansion alone.)
        if (isHalfLife)
        {
            for (int g = 1; g < hldata::kGameCount; ++g)
            {
                const hldata::GameInfo &info = hldata::gameInfo(static_cast<hldata::GameId>(g));
                const fs::path beside = findIn(source, game.valve.parent_path(), info.steamDir, true);
                // (A game with no training course needs none: They Hunger.)
                if (!beside.empty() && hasMap(source, beside, info.startMap) &&
                    (info.trainMap[0] == '\0' || hasMap(source, beside, info.trainMap)))
                    game.expansions.push_back(beside);
            }
        }
        if (game.halfLife || !game.expansions.empty())
            game.why.clear();
        else if (game.maps == 0)
            game.why = "This looks like Half-Life, but its maps folder is empty.";
        else if (!game.campaign && !game.hazardCourse && !game.uplink)
            game.why = "This folder has maps, but not Half-Life's.";
        else
            game.why = "This folder has Half-Life's maps, but not the rest of the game.";
        game.ok = game.why.empty();
        return game;
    }

    int gameWorth(const GameFolder &game)
    {
        return (game.campaign ? 16 : 0) + (game.hazardCourse ? 8 : 0) + (game.uplink ? 4 : 0) +
               static_cast<int>(game.expansions.size());
    }

    std::vector<GameFolder> searchTree(const GameSource &source, const fs::path &root, int depth, int budget)
    {
        std::vector<GameFolder> found;
        std::vector<std::pair<fs::path, int>> queue{{root, 0}};
        for (std::size_t at = 0; at < queue.size() && budget > 0; ++at, --budget)
        {
            const auto [folder, level] = queue[at];
            GameFolder game = checkGameIn(source, folder);
            if (game.ok)
            {
                const bool seen = std::any_of(found.begin(), found.end(),
                                              [&](const GameFolder &other) { return other.valve == game.valve; });
                if (!seen)
                    found.push_back(std::move(game));
                continue; // (nothing more of it is looked into)
            }
            if (level >= depth)
                continue;
            std::vector<SourceEntry> entries;
            source.list(folder, entries);
            for (const SourceEntry &entry : entries)
            {
                const std::string name = lowerName(entry.name);
                if (entry.dir && !name.empty() && name[0] != '.' && name != "$recycle.bin" &&
                    name != "system volume information")
                    queue.emplace_back(folder / entry.name, level + 1);
            }
        }
        std::stable_sort(found.begin(), found.end(),
                         [](const GameFolder &a, const GameFolder &b) { return gameWorth(a) > gameWorth(b); });
        return found;
    }

    bool isDiscFormat(const std::string &name)
    {
        const std::string low = lower(name);
        return low == "iso9660" || low == "udf" || low == "cd9660" || low == "cdfs";
    }

    std::vector<fs::path> foldersToCopy(const GameSource &source, const GameFolder &game)
    {
        std::vector<fs::path> out;
        if (game.valve.empty() || game.valve == game.valve.root_path())
            return {game.valve}; // (an image of the valve folder alone: nothing beside it)
        const fs::path parent = game.valve.parent_path();
        std::vector<fs::path> games{game.valve};
        games.insert(games.end(), game.expansions.begin(), game.expansions.end());
        std::vector<SourceEntry> beside;
        source.list(parent, beside);
        for (const fs::path &folder : games)
        {
            out.push_back(folder);
            // (As gameLanguages does: "<game>_<language>" with the game's
            // titles or its resource text in it.)
            const std::string prefix = lowerName(folder.filename()) + "_";
            for (const SourceEntry &entry : beside)
            {
                const std::string name = lowerName(entry.name);
                if (!entry.dir || name.size() <= prefix.size() || name.compare(0, prefix.size(), prefix) != 0)
                    continue;
                const fs::path language = parent / entry.name;
                const fs::path resource = findIn(source, language, "resource", true);
                if (findIn(source, language, "titles.txt").empty() &&
                    (resource.empty() || findIn(source, resource, name + ".txt").empty()))
                    continue;
                out.push_back(language);
            }
        }
        return out;
    }

    std::vector<GameFolder> findGames(const std::vector<fs::path> &roots, const std::vector<fs::path> &others)
    {
        std::vector<fs::path> places;
        const auto addLibrary = [&](const fs::path &library)
        {
            const fs::path common = library / "steamapps" / "common" / "Half-Life";
            places.push_back(common);
        };
        for (const fs::path &root : roots)
        {
            addLibrary(root);
            std::ifstream file(root / "steamapps" / "libraryfolders.vdf");
            if (file)
            {
                std::string text((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
                for (const fs::path &library : steamLibraries(text))
                    addLibrary(library);
            }
        }
        places.insert(places.end(), others.begin(), others.end());

        std::vector<GameFolder> found;
        std::vector<fs::path> seen;
        for (const fs::path &place : places)
        {
            GameFolder game = checkGame(place);
            if (!game.ok)
                continue;
            std::error_code ec;
            fs::path real = fs::weakly_canonical(game.valve, ec);
            if (ec)
                real = game.valve;
            if (std::find(seen.begin(), seen.end(), real) != seen.end())
                continue;
            seen.push_back(real);
            found.push_back(std::move(game));
        }
        std::stable_sort(found.begin(), found.end(),
                         [](const GameFolder &a, const GameFolder &b) { return gameWorth(a) > gameWorth(b); });
        return found;
    }

    Part partOfMap(const std::string &name)
    {
        if (name.rfind("t0a0", 0) == 0)
            return Part::HazardCourse;
        if (name.rfind("hldemo", 0) == 0)
            return Part::Uplink;
        const bool campaign = name.size() >= 3 && name[0] == 'c' && std::isdigit(static_cast<unsigned char>(name[1])) && name[2] == 'a';
        return campaign ? Part::Campaign : Part::Multiplayer;
    }

    Part partOfMap(hldata::GameId game, const std::string &name)
    {
        if (game == hldata::kGameHalfLife)
            return partOfMap(name);
        if (game == hldata::kGameHunger)
            return name.rfind("thdm", 0) == 0 ? Part::Multiplayer : Part::Campaign;
        return name.rfind("op4", 0) == 0 ? Part::Multiplayer : Part::Campaign;
    }

    bool expansionMap(const std::string &name)
    {
        // (They Hunger's deathmatch maps: it has no matches.)
        if (name.rfind("thdm", 0) == 0)
            return false;
        return name.rfind("op4", 0) != 0 || name.rfind("op4_", 0) == 0 || name.rfind("op4ctf_", 0) == 0 ||
               name.rfind("op4cp_", 0) == 0;
    }

    namespace
    {
        std::string mapKey(std::string name)
        {
            for (char &c : name)
                c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            return name;
        }
    }

    std::string startMapOf(hldata::GameId game, const std::vector<std::string> &maps)
    {
        const std::string own = mapKey(hldata::gameInfo(game).startMap);
        std::string campaign;
        for (const std::string &map : maps)
        {
            if (mapKey(map) == own)
                return map;
            if (campaign.empty() && partOfMap(game, mapKey(map)) == Part::Campaign)
                campaign = map;
        }
        if (!campaign.empty())
            return campaign;
        return maps.empty() ? std::string() : maps.front();
    }

    LeftOut leftOut(hldata::GameId game, const std::vector<std::string> &all, const std::vector<std::string> &chosen)
    {
        std::set<std::string> kept;
        for (const std::string &map : chosen)
            kept.insert(mapKey(map));
        LeftOut out;
        const std::string own = mapKey(hldata::gameInfo(game).startMap);
        int keptOf[4] = {}, outOf[4] = {};
        for (const std::string &map : all)
        {
            const std::string name = mapKey(map);
            const int part = static_cast<int>(partOfMap(game, name));
            if (kept.count(name) != 0)
            {
                ++keptOf[part];
                continue;
            }
            ++out.count;
            ++outOf[part];
            out.start = out.start || name == own;
        }
        const int campaign = static_cast<int>(Part::Campaign);
        out.campaign = keptOf[campaign] > 0 ? outOf[campaign] : 0;
        out.hazardCourse = keptOf[static_cast<int>(Part::HazardCourse)] > 0 && outOf[static_cast<int>(Part::HazardCourse)] > 0;
        out.uplink = keptOf[static_cast<int>(Part::Uplink)] > 0 && outOf[static_cast<int>(Part::Uplink)] > 0;
        return out;
    }

    std::uint64_t spaceFor(int maps)
    {
        // Measured on a whole card: 640 MB for 125 maps, 50 MB of it shared.
        const std::uint64_t mb = 1024 * 1024;
        return 50 * mb + 5 * mb * static_cast<std::uint64_t>(maps > 0 ? maps : 0);
    }

    Format formatOf(const std::string &name)
    {
        const std::string format = lower(name);
        if (format == "vfat" || format == "fat32" || format == "fat" || format == "msdos" || format == "msdosfs")
            return Format::Good;
        if (format == "exfat")
            return Format::Warn;
        return Format::Other;
    }

    int scoreVolume(const Volume &volume, std::uint64_t needed)
    {
        if (volume.system || volume.readOnly)
            return -1;
        int score = 0;
        score += volume.removable ? 100 : 0;
        score += volume.hasNds ? 50 : 0;
        score += volume.hasTwilight ? 25 : 0;
        const Format format = formatOf(volume.format);
        score += format == Format::Good ? 10 : format == Format::Warn ? 5 : 0;
        score += volume.free >= needed ? 5 : -20;
        // (Not removable, and nothing of a console's on it: a data disk.)
        return !volume.removable && !volume.hasNds ? -1 : score;
    }

    std::vector<Volume> rankVolumes(std::vector<Volume> volumes, std::uint64_t needed)
    {
        volumes.erase(std::remove_if(volumes.begin(), volumes.end(),
                                     [&](const Volume &volume) { return scoreVolume(volume, needed) < 0; }),
                      volumes.end());
        std::stable_sort(volumes.begin(), volumes.end(), [&](const Volume &a, const Volume &b)
                         { return scoreVolume(a, needed) > scoreVolume(b, needed); });
        return volumes;
    }

    void lookAtVolume(Volume &volume)
    {
        const fs::path nds = findNoCase(volume.root, "_nds");
        volume.hasNds = !nds.empty();
        volume.hasTwilight = !findNoCase(volume.root, "BOOT.NDS").empty() ||
                             (!nds.empty() && !findNoCase(nds, "TWiLightMenu").empty());
    }

    static_assert(kRomGames == hldata::kGameCount, "a program for each game (RomHeader.hpp)");

    std::string placeFolder(int place)
    {
        return place >= 0 && place < kPlaces
                   ? hldata::cardFolder(static_cast<hldata::GameId>(gameOfPlace(place)),
                                        place == kPlacePs2 ? hldata::kEditionPs2 : hldata::kEditionPc)
                   : std::string();
    }

    bool gameDataIn(const fs::path &data, int place)
    {
        if (place < 0 || place >= kPlaces)
            return false;
        std::error_code ec;
        return fs::is_regular_file(data / (placeFolder(place) +
                                           "manifest.bin"),
                                   ec);
    }

    bool gamePlayableIn(const fs::path &data, int game)
    {
        return gameDataIn(data, placeOf(game, false)) || gameDataIn(data, placeOf(game, true));
    }

    std::vector<std::string> mapsOnCard(const fs::path &card, int place)
    {
        std::vector<std::string> names;
        if (place < 0 || place >= kPlaces)
            return names;
        std::error_code ec;
        const fs::path maps = card / "_nds" / "hl_nds" / "data" /
                              (placeFolder(place) + "maps");
        for (auto it = fs::directory_iterator(maps, ec); !ec && it != fs::directory_iterator(); it.increment(ec))
        {
            if (it->path().extension() != ".npac")
                continue;
            std::string name = it->path().stem().string();
            for (char &c : name)
                c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            names.push_back(name);
        }
        std::sort(names.begin(), names.end());
        return names;
    }

    int editionOnCard(const fs::path &card, int place)
    {
        if (place < 0 || place >= kPlaces)
            return -1;
        std::ifstream in(card / "_nds" / "hl_nds" / "data" /
                             (placeFolder(place) + "manifest.bin"),
                         std::ios::binary);
        const std::vector<std::uint8_t> bytes{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
        hldata::Manifest manifest;
        if (hldata::readManifest(bytes.data(), bytes.size(), manifest) == hldata::ManifestError::Ok)
            return manifest.edition;
        // (Another converter's, from before there were two.)
        return bytes.empty() ? -1 : hldata::kEditionPc;
    }

    std::vector<std::string> mapsAfter(CardMode mode, const std::vector<std::string> &chosen,
                                       const std::vector<std::string> &onCard)
    {
        const std::set<std::string> picked(chosen.begin(), chosen.end());
        std::set<std::string> after;
        if (mode != CardMode::Remove)
            after = picked;
        if (mode != CardMode::Replace)
        {
            for (const std::string &map : onCard)
            {
                if (mode == CardMode::Add || picked.count(map) == 0)
                    after.insert(map);
            }
        }
        return {after.begin(), after.end()};
    }

    bool iconIn(const fs::path &data, int game, std::vector<std::uint8_t> &out)
    {
        out.clear();
        if (game < 0 || game >= hldata::kGameCount)
            return false;
        for (const bool ps2 : {false, true})
        {
            std::ifstream in(data / (placeFolder(placeOf(game, ps2)) + hldata::kIconFile), std::ios::binary);
            if (!in)
                continue;
            out.resize(hldata::kIconBytes + 1);
            in.read(reinterpret_cast<char *>(out.data()), static_cast<std::streamsize>(out.size()));
            const bool whole = in.gcount() == static_cast<std::streamsize>(hldata::kIconBytes);
            out.resize(whole ? hldata::kIconBytes : 0);
            if (whole)
                return true;
        }
        return false;
    }

    bool romWanted(int game, Device device, bool dataThere)
    {
        if (game < 0 || game >= hldata::kGameCount)
            return false;
        if (hldata::gameInfo(static_cast<hldata::GameId>(game)).dsiOnly && device == Device::Ds)
            return false;
        return dataThere;
    }

    int placeOfDataFile(const std::string &relative)
    {
        for (int place = 1; place < kPlaces; ++place)
        {
            if (relative.rfind(placeFolder(place), 0) == 0)
                return place;
        }
        return hldata::kGameHalfLife;
    }

    CopyPlan planCopy(const fs::path &data, const std::vector<fs::path> &roms, const fs::path &card, unsigned games)
    {
        CopyPlan plan;
        plan.card = card;
        const fs::path target = card / "_nds" / "hl_nds" / "data";
        const auto installing = [games](int place) { return place >= 0 && place < kPlaces && (games >> place & 1u) != 0; };
        // (A game's program: with any version of it.)
        const auto installingGame = [&](int game) { return installing(placeOf(game, false)) || installing(placeOf(game, true)); };
        std::vector<CopyPlan::Item> items;
        std::vector<std::string> wanted;
        std::error_code ec;
        for (auto it = fs::recursive_directory_iterator(data, ec); !ec && it != fs::recursive_directory_iterator(); it.increment(ec))
        {
            if (!it->is_regular_file(ec))
                continue;
            const std::string relative = fs::relative(it->path(), data, ec).generic_string();
            if (playersOwn(relative) || !installing(placeOfDataFile(relative)))
                continue;
            // (A file half written when the computer was turned off.)
            if (it->path().extension().string().rfind(".tmp", 0) == 0)
                continue;
            wanted.push_back(relative);
            items.push_back({it->path(), target / relative, sizeOf(it->path())});
        }
        // The programs: each with its game's data.
        std::vector<std::string> romsHere;
        for (const fs::path &rom : roms)
        {
            if (rom.empty() || !fs::exists(rom, ec))
                continue;
            const int game = romGameOf(rom.filename().string());
            if (game < 0 || !installingGame(game) || (!gamePlayableIn(data, game) && !gamePlayableIn(target, game)))
                continue;
            romsHere.push_back(rom.filename().string());
            items.push_back({rom, card / rom.filename(), sizeOf(rom)});
        }
        // ... and one an earlier install put there for an expansion whose
        // data is not there now goes.
        for (int game = 1; game < kRomGames; ++game)
        {
            const fs::path there = card / kRomNames[game];
            if (installing(game) && std::find(romsHere.begin(), romsHere.end(), kRomNames[game]) == romsHere.end() &&
                fs::is_regular_file(there, ec) && !gameDataIn(data, game) && !gameDataIn(target, game))
                plan.remove.push_back(there);
            ec.clear();
        }
        // The list of what is there goes last: until then, the last one holds.
        std::stable_partition(items.begin(), items.end(), [](const CopyPlan::Item &item)
                              { return item.to.filename() != "manifest.bin"; });
        for (CopyPlan::Item &item : items)
        {
            if (sameFile(item.from, item.to))
            {
                ++plan.same;
                continue;
            }
            plan.bytes += item.bytes;
            plan.copy.push_back(std::move(item));
        }
        // Of ours, on the card, and no longer in what is being installed:
        // of each place being installed and whole here, in its own folder
        // (the PC's Half-Life's own folders only, not another's under it).
        for (int place = 0; place < kPlaces; ++place)
        {
            if (!installing(place) || !gameDataIn(data, place))
                continue;
            const std::string own = placeFolder(place);
            for (const char *folder : {"maps", "air", "music"})
            {
                for (auto it = fs::recursive_directory_iterator(target / own / folder, ec);
                     !ec && it != fs::recursive_directory_iterator(); it.increment(ec))
                {
                    if (!it->is_regular_file(ec))
                        continue;
                    const std::string relative = fs::relative(it->path(), target, ec).generic_string();
                    if (std::find(wanted.begin(), wanted.end(), relative) == wanted.end())
                        plan.remove.push_back(it->path());
                }
                ec.clear();
            }
        }
        // (What a copy that was stopped left half made.)
        for (auto it = fs::recursive_directory_iterator(target, ec); !ec && it != fs::recursive_directory_iterator(); it.increment(ec))
        {
            if (it->is_regular_file(ec) && it->path().extension() == ".new" &&
                std::find(plan.remove.begin(), plan.remove.end(), it->path()) == plan.remove.end())
                plan.remove.push_back(it->path());
        }
        ec.clear();
        for (int game = 0; game < kRomGames; ++game)
        {
            fs::path stray = card / kRomNames[game];
            stray += ".new";
            if (fs::is_regular_file(stray, ec))
                plan.remove.push_back(stray);
            ec.clear();
        }
        return plan;
    }

    bool runCopy(const CopyPlan &plan, const CopyProgress &progress, const std::atomic<bool> *cancel, std::string &why)
    {
        auto buffer = std::make_unique<char[]>(256 * 1024);
        std::uint64_t done = 0;
        std::error_code ec;
        // What is no longer wanted goes once the new manifests are in place:
        // till then the old ones may list it. First only when the card has
        // not the room for the copy without it (a little over, for FAT's own).
        const fs::space_info room = fs::space(plan.card.empty() ? fs::path(".") : plan.card, ec);
        const bool removeFirst = !ec && room.available < plan.bytes + plan.bytes / 16 + 4 * 1024 * 1024;
        ec.clear();
        const auto removeOld = [&]
        {
            for (const fs::path &gone : plan.remove)
                fs::remove(gone, ec);
            ec.clear();
        };
        if (removeFirst)
            removeOld();
        for (const CopyPlan::Item &item : plan.copy)
        {
            if (cancel != nullptr && cancel->load())
            {
                why = "Stopped.";
                return false;
            }
            const std::string name = item.to.filename().string();
            fs::create_directories(item.to.parent_path(), ec);
            fs::path temp = item.to;
            temp += ".new";
            {
                std::ifstream in(item.from, std::ios::binary);
                std::ofstream out(temp, std::ios::binary | std::ios::trunc);
                if (!in || !out)
                {
                    why = "Cannot write " + name + " on the card. Is it locked, or full?";
                    return false;
                }
                while (in)
                {
                    in.read(buffer.get(), 256 * 1024);
                    const std::streamsize got = in.gcount();
                    if (got > 0 && !out.write(buffer.get(), got))
                    {
                        out.close();
                        fs::remove(temp, ec);
                        why = "The card stopped taking " + name + ". It may be full.";
                        return false;
                    }
                    done += static_cast<std::uint64_t>(got);
                    if (progress)
                        progress(done, plan.bytes, name);
                    if (cancel != nullptr && cancel->load())
                    {
                        out.close();
                        fs::remove(temp, ec);
                        why = "Stopped.";
                        return false;
                    }
                }
                out.flush();
                out.close();
                if (!out || !flushToDisk(temp))
                {
                    fs::remove(temp, ec);
                    why = "The card stopped taking " + name + ". It may be full.";
                    return false;
                }
            }
            // What is on the card is what was meant to be.
            if (!sameFile(item.from, temp))
            {
                fs::remove(temp, ec);
                why = name + " came out different on the card. The card may be failing.";
                return false;
            }
            // (FAT will not rename over a file.)
            fs::remove(item.to, ec);
            ec.clear();
            fs::rename(temp, item.to, ec);
            if (ec)
            {
                why = "Cannot put " + name + " in place on the card: " + ec.message();
                return false;
            }
        }
        if (!removeFirst)
            removeOld();
        return true;
    }
    RomPut putRom(std::span<const std::uint8_t> bytes, const fs::path &file, std::string &why)
    {
        std::error_code ec;
        if (fs::exists(file, ec) && sizeOf(file) == bytes.size())
        {
            std::ifstream in(file, std::ios::binary);
            std::vector<char> had(bytes.size());
            if (in.read(had.data(), static_cast<std::streamsize>(had.size())) &&
                std::equal(had.begin(), had.end(), bytes.begin(),
                           [](char a, std::uint8_t b) { return static_cast<std::uint8_t>(a) == b; }))
                return RomPut::Same;
        }
        fs::create_directories(file.parent_path(), ec);
        fs::path temporary = file;
        temporary += ".new";
        {
            std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
            out.write(reinterpret_cast<const char *>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
            if (!out.flush())
            {
                why = "cannot write " + temporary.string();
                fs::remove(temporary, ec);
                return RomPut::Failed;
            }
        }
        fs::rename(temporary, file, ec);
        if (ec)
        {
            // (A system that does not put one over another.)
            ec.clear();
            fs::remove(file, ec);
            fs::rename(temporary, file, ec);
        }
        if (ec)
        {
            why = "cannot put " + file.string() + " in place: " + ec.message();
            fs::remove(temporary, ec);
            return RomPut::Failed;
        }
        return RomPut::Written;
    }
    IniPut putServerIni(const fs::path &card, std::string &why)
    {
        const fs::path file = card / "_nds" / "hl_nds" / "data" / "server.ini";
        std::error_code ec;
        if (fs::exists(file, ec))
        {
            // (Where the project's relay was: where it is, now -- the rest
            // of the file, the port and any notes, as it was.)
            std::ifstream in(file, std::ios::binary);
            const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
            in.close();
            char host[256];
            if (!hldata::iniValue(text.data(), text.size(), "host", host, sizeof(host)) ||
                std::strcmp(host, kRelayOldHost) != 0)
                return IniPut::Kept;
            std::string moved(text.size() + 256, '\0');
            const int length = hldata::iniSet(text.data(), text.size(), "host", kRelayHost, moved.data(), moved.size());
            if (length < 0)
                return IniPut::Kept;
            moved.resize(static_cast<std::size_t>(length));
            // (Beside it first: a card pulled out halfway keeps the old one.)
            const fs::path next = file.string() + ".new";
            {
                std::ofstream out(next, std::ios::binary | std::ios::trunc);
                out << moved;
                if (!out.flush())
                {
                    why = "cannot write " + next.string();
                    out.close();
                    fs::remove(next, ec);
                    return IniPut::Failed;
                }
            }
            fs::rename(next, file, ec);
            if (ec)
            {
                why = "cannot replace " + file.string() + ": " + ec.message();
                fs::remove(next, ec);
                return IniPut::Failed;
            }
            return IniPut::Moved;
        }
        fs::create_directories(file.parent_path(), ec);
        std::ofstream out(file, std::ios::binary | std::ios::trunc);
        out << "# Where the relay for online play is: the project's own, put here by the\n"
               "# converter. To play through another, change it (the converter never writes\n"
               "# over this file once it is here).\n"
               "host = "
            << kRelayHost << "\nport = " << kRelayPort << "\n";
        if (!out.flush())
        {
            why = "cannot write " + file.string();
            out.close();
            fs::remove(file, ec);
            return IniPut::Failed;
        }
        return IniPut::Written;
    }
    fs::path userCacheFolder()
    {
        const auto env = [](const char *name) -> fs::path
        {
            const char *value = std::getenv(name);
            return value != nullptr && value[0] != 0 ? fs::path(value) : fs::path();
        };
#if defined(_WIN32)
        return env("LOCALAPPDATA");
#elif defined(__APPLE__)
        const fs::path home = env("HOME");
        return home.empty() ? fs::path() : home / "Library" / "Caches";
#else
        if (fs::path xdg = env("XDG_CACHE_HOME"); !xdg.empty() && xdg.is_absolute())
            return xdg;
        const fs::path home = env("HOME");
        return home.empty() ? fs::path() : home / ".cache";
#endif
    }

    fs::path defaultStage(const fs::path &card, const fs::path &cache, bool &kept)
    {
        // Beside the card, as it always was: kept if it is there.
        fs::path named = card;
        if (!named.has_filename())
            named = named.parent_path();
        fs::path beside = named;
        beside += "-stage";
        std::error_code ec;
        kept = fs::exists(beside / "_nds" / "hl_nds" / "data", ec);
        if (kept || cache.empty())
            return beside;
        // Else the user's cache, a folder for each card: by its whole path
        // (FNV-1a), so that two cards never share one.
        fs::path whole = fs::weakly_canonical(fs::absolute(card, ec), ec);
        if (whole.empty())
            whole = card;
        std::uint64_t hash = 14695981039346656037ull;
        for (const char c : whole.generic_string())
        {
            hash ^= static_cast<std::uint8_t>(c);
            hash *= 1099511628211ull;
        }
        char name[32];
        std::snprintf(name, sizeof(name), "stage-%016llx", static_cast<unsigned long long>(hash));
        return cache / "hlds-convert" / name;
    }
} // namespace hlds::install
