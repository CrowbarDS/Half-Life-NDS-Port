#include "HlPickups.hpp"
#include "HlSound.hpp"
#include "HlSprite.hpp"
#include "HlTouchLayout.hpp"
#include "hlds/HeavyMaps.hpp"
#include "hlds/StrictVis.hpp"
#include "hlds/UiCook.hpp"
#include "hlds/HudScript.hpp"
#include "hlds/SoundCook.hpp"
#include "hlds/SpriteCook.hpp"
#include "hlds/Converter.hpp"
#include "hlds/Stop.hpp"
#include "HlWeaponBundle.hpp"
#include "HlCharacters.hpp"

#include "hlds/AviFile.hpp"
#include "hlds/EntityCook.hpp"
#include "hlds/HeldPlaces.hpp"
#include "hlds/MdlFile.hpp"
#include "hlds/ModelCook.hpp"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <algorithm>
#include <chrono>
#include <map>
#include <sstream>
#include <mutex>
#include <thread>
#include <cctype>
#include <array>
#include <set>

#include "HlArchive.hpp"
#include "HlGuest.hpp"
#include "HlDsCut.hpp"
#include "HlDsiGx.hpp"
#include "HlDsRoom.hpp"
#include "HlLogic.hpp"
#include "HlLevelReader.hpp"
#include "hlds/AtomicWrite.hpp"
#include "hlds/GameIcon.hpp"
#include "hlds/WorkPlan.hpp"
#include "hlds/BrushInfo.hpp"
#include "hlds/BspFile.hpp"
#include "hlds/Cooker.hpp"
#include "hlds/EntityParser.hpp"
#include "hlds/Materials.hpp"
#include "hlds/LevelReport.hpp"
#include "hlds/Pack.hpp"
#include "hlds/PakFile.hpp"
#include "hlds/Ps2Disc.hpp"
#include "hlds/Portals.hpp"
#include "hlds/TextureCook.hpp"
#include "hlds/TextureVariants.hpp"

namespace fs = std::filesystem;

namespace hlds
{
    namespace
    {
        std::string lower(std::string text)
        {
            for (char &c : text)
                c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            return text;
        }

        fs::path findNoCase(const fs::path &root, const std::string &relative);

        /// Whether a model is of one of Decay's wall units (HlUnits.hpp):
        /// a charger, whose arm moves in the mod's own only, or an eye scanner.
        bool isWallUnit(const std::string &file)
        {
            return file == "models/health_charger_body.mdl" || file == "models/health_charger_both.mdl" ||
                   file == "models/hev.mdl" || file == "models/hev_glass.mdl" ||
                   file == "models/eye_scanner.mdl" || file == "models/eye_scanner_broken.mdl";
        }

        /// The game's `maps` folder, whatever its case (a disc's may be
        /// MAPS); `maps` under it if it has none.
        fs::path mapsFolder(const fs::path &gameDir)
        {
            const fs::path found = findNoCase(gameDir, "maps");
            return found.empty() ? gameDir / "maps" : found;
        }
    } // namespace

    Converter::Converter(ConvertOptions options) : options_(std::move(options))
    {
        // What the run may keep busy: the encoders too, not only the maps.
        // (Alone in this program until cookMaps says otherwise.)
        const unsigned threads = planWork(thisComputer(), options_.jobs, 1).threads;
        setEncodeThreads(threads);
        setMapThreads(threads);
        if (options_.game >= hldata::kGameCount)
            options_.game = gameOfFolder(options_.gameDir);
        if (options_.game != hldata::kGameHalfLife && options_.baseDir.empty())
            options_.baseDir = baseFolder(options_.gameDir);
        if (!options_.addon)
            options_.addonDir.clear();
        else if (options_.addonDir.empty())
            options_.addonDir = addonFolder(options_.gameDir);
        options_.hdDir = options_.hd ? hdFolder(options_.gameDir) : fs::path();
        options_.baseHdDir = options_.hd && !options_.baseDir.empty() ? hdFolder(options_.baseDir) : fs::path();
        // A folder that keeps its files in pak archives is read through a
        // copy of what the engine would find in it (PakFile.hpp): the game's
        // and Half-Life's under it alike. (Its name is the folder's: the
        // game was known by it above, and is again.)
        const fs::path cache = options_.gameCache.empty() ? defaultGameCache() : options_.gameCache;
        for (fs::path *folder : {&options_.gameDir, &options_.baseDir})
        {
            fs::path unpacked;
            if (!folder->empty() && unpackError_.empty() && !unpackedGame(*folder, cache, unpacked, unpackError_))
                break;
            if (!folder->empty() && unpackError_.empty())
                *folder = unpacked;
        }
        // (What the shared code asks of the game: its weapons' slots...)
        hldata::activeGame = options_.game;
        if (!options_.gameDir.empty())
            options_.edition = isPs2Copy(options_.gameDir) ? hldata::kEditionPs2 : hldata::kEditionPc;
        hldata::activeEdition = options_.edition;
    }

    fs::path Converter::dataDir(const fs::path &cardRoot)
    {
        return cardRoot / "_nds" / "hl_nds" / "data";
    }

    fs::path Converter::gameDataDir(const fs::path &cardRoot, hldata::GameId game, std::uint8_t edition)
    {
        const char *own = hldata::cardFolder(game, edition);
        return *own != '\0' ? dataDir(cardRoot) / fs::path(own).parent_path() : dataDir(cardRoot);
    }

    fs::path Converter::stageDir() const
    {
        if (!options_.stageRoot.empty())
            return gameDataDir(options_.stageRoot, options_.game, options_.edition);
        // (A card root given with a slash at its end has no last name.)
        fs::path card = options_.cardRoot;
        if (!card.has_filename())
            card = card.parent_path();
        fs::path beside = card;
        beside += "-stage";
        return gameDataDir(beside, options_.game, options_.edition);
    }

    void Converter::packInto(MapResult &result) const
    {
        PackReport report;
        std::string why;
        if (!packMap(stageDir(), cardDir(), result.name, options_.compress, report, why))
        {
            result.ok = false;
            result.error = "the map's archive was not made: " + why;
            return;
        }
        result.archiveKb = static_cast<int>(report.cardBytes / 1024);
        result.archiveRawKb = static_cast<int>(report.rawBytes / 1024);
        result.archiveMembers = report.members;
        result.archiveIndexBytes = report.indexBytes;
        result.keptSoundKb = static_cast<int>(report.keptSoundBytes / 1024);
        result.palettes = report.palettes;
        // (What a DS's heap has left for the map's sounds: negative, how
        // far it is short without any.)
        if (result.dsNeedBeforeSounds != 0)
            result.dsSpareKb = (static_cast<long>(hldata::kDsMapHeap) -
                                static_cast<long>(result.dsNeedBeforeSounds)) / 1024;
        if (report.indexBytes > hldata::kMapIndexMost)
            result.warnings.push_back("its archive's index is " + std::to_string(report.indexBytes) +
                                      " bytes, over the " + std::to_string(hldata::kMapIndexMost) +
                                      " the console keeps it in: it is mounted with its index on the heap");
    }

    void Converter::packAirGroups()
    {
        // The groups a console with no card can be sent: the maps of a game
        // between consoles (those with a place to come into one), the
        // Hazard Course's, Uplink's and Boot Camp's (AirGroup's order).
        // (The card's maps, not the stage's: a group is made again only if
        // the stage has every map of it; else what the card has of it is
        // kept as it is.)
        constexpr int kGroups = static_cast<int>(hldata::AirGroup::Count) - 1;
        std::vector<std::string> groups[kGroups];
        std::string unstaged[kGroups];
        std::error_code ec;
        for (const std::string &name : cardMaps())
        {
            const fs::path staged = stageDir() / "maps" / (name + ".hlm");
            const bool there = fs::is_regular_file(staged, ec);
            const auto note = [&](int g)
            {
                groups[g].push_back(name);
                if (!there && unstaged[g].empty())
                    unstaged[g] = name;
            };
            if (name.rfind("t0a0", 0) == 0)
            {
                note(1);
                continue;
            }
            if (name.rfind("hldemo", 0) == 0)
            {
                note(2);
                continue;
            }
            if (name.rfind("ofboot", 0) == 0)
            {
                note(3);
                continue;
            }
            std::vector<std::uint8_t> level;
            std::string ignored;
            hldata::LevelView view;
            std::size_t archiveBytes = 0;
            if ((there ? !readFile(staged, level, ignored)
                       : !unpackLevel(cardDir() / "maps" / (name + ".npac"), level, archiveBytes, ignored)) ||
                view.open(level.data(), static_cast<std::uint32_t>(level.size())) != hldata::LevelError::Ok)
                continue;
            for (std::uint32_t e = 0; e < view.entityCount; ++e)
            {
                if (view.entities[e].classId == static_cast<std::uint16_t>(hldata::EntityClass::InfoPlayerDeathmatch))
                {
                    note(0);
                    break;
                }
            }
        }
        {
            PackReport report;
            std::string why;
            if (!packAirCommon(stageDir(), cardDir(), report, why))
                common_.warnings.push_back("the air common archive was not made: " + why);
        }
        // (Only the demos' maps are sent at full quality: what a card from
        // before has of a match's, and of who a player may be seen as, goes.)
        for (const std::string &map : groups[0])
        {
            for (const char *kind : {".dsi.hgs", ".dsi.bank"})
                fs::remove(cardDir() / "air" / (map + kind), ec);
        }
        fs::remove(cardDir() / "air" / "chr.dsi.bank", ec);
        for (int c = 1; c < hldata::characterTotal(); ++c)
            fs::remove(cardDir() / "air" / (std::string("chr_") + hldata::characterFile(c) + ".dsi.hgs"), ec);
        for (int g = 0; g < kGroups; ++g)
        {
            std::sort(groups[g].begin(), groups[g].end());
            if (!unstaged[g].empty())
            {
                common_.warnings.push_back(std::string("the air archives of ") + hldata::kAirGroupNames[g + 1] +
                                           " are kept as they were: " + unstaged[g] +
                                           " is not in the stage (cook it again to make them again)");
                continue;
            }
            // (None left of the group: its base goes with them.)
            if (groups[g].empty())
            {
                std::error_code gone;
                fs::remove(cardDir() / "air" / (std::string(hldata::kAirGroupNames[g + 1]) + ".base.hgs"), gone);
                continue;
            }
            AirReport report;
            std::string why;
            if (!packAir(stageDir(), cardDir(), hldata::kAirGroupNames[g + 1], groups[g], g == 0, report,
                         why))
            {
                common_.warnings.push_back(std::string("the air archives of ") + hldata::kAirGroupNames[g + 1] +
                                           " were not made: " + why);
                continue;
            }
            // What each takes of a guest's memory: its level, models and
            // sounds, and the base's (textures are in video memory).
            for (const std::string &map : g != 0 ? groups[g] : std::vector<std::string>())
            {
                std::size_t bytes = 0, memory = 0, bank = 0;
                std::string failed;
                if (packAirFull(stageDir(), cardDir(), map, bytes, memory, bank, failed))
                    common_.guest.push_back("  " + map + " at full quality: " + std::to_string(bytes / 1024) + " KB sent, " +
                                            std::to_string(memory / 1024) + " KB in memory, bank " +
                                            std::to_string(bank / 1024) + " KB");
                else
                    common_.warnings.push_back("the full-quality stream of " + map + " was not made: " + failed);
            }
            const auto of = [](const std::size_t *raw, hldata::GuestKind kind) { return raw[static_cast<int>(kind)]; };
            const std::size_t base = of(report.baseRaw, hldata::GuestKind::Model) + of(report.baseRaw, hldata::GuestKind::Sound);
            if (!report.maps.empty())
                common_.guest.push_back(std::string(hldata::kAirGroupNames[g + 1]) + " (base " +
                                        std::to_string(base / 1024) + " KB):");
            for (const AirReport::Map &map : report.maps)
            {
                if (map.missingTextures != 0)
                    common_.warnings.push_back(map.name + ": " + std::to_string(map.missingTextures) +
                                               " textures are not in what a console sent the game gets");
                const std::size_t level = of(map.raw, hldata::GuestKind::Level);
                const std::size_t models = of(map.raw, hldata::GuestKind::Model);
                const std::size_t sounds = of(map.raw, hldata::GuestKind::Sound);
                // (The weapons lying about, kept packed: all of them so, and
                // the one in hand undone besides.)
                const std::size_t packed = map.raw[static_cast<int>(hldata::GuestKind::Count)] +
                                           map.raw[static_cast<int>(hldata::GuestKind::Count) + 1];
                const auto data = static_cast<std::uint32_t>(level + models + sounds + packed + base);
                CommonResult::Guest guest;
                guest.peak = hldata::guestPeak(data);
                // (A game for the DSi only sends to consoles in DSi mode.)
                const bool dsiGuest = hldata::gameInfo(options_.game).dsiOnly;
                guest.fits = hldata::guestFits(data, dsiGuest);
                common_.guestByMap[map.name] = guest;
                char line[160];
                std::snprintf(line, sizeof(line),
                              "  %-14s level %4zu  models %3zu  sounds %3zu  weapons %3zu  -> %4u KB of %u, %s (sent: %zu KB)",
                              map.name.c_str(), level / 1024, models / 1024, sounds / 1024, packed / 1024,
                              static_cast<unsigned>(guest.peak / 1024),
                              static_cast<unsigned>((dsiGuest ? hldata::kGuestRamBytesDsi : hldata::kGuestRamBytes) / 1024),
                              guest.fits ? "fits" : "TOO BIG", map.bytes / 1024);
                common_.guest.push_back(line);
                // (The same, every column whole -- the base's models and sounds
                // counted with the map's -- for a table.)
                const std::size_t baseModels = of(report.baseRaw, hldata::GuestKind::Model);
                const std::size_t baseSounds = of(report.baseRaw, hldata::GuestKind::Sound);
                std::snprintf(line, sizeof(line), "  table %s %zu %zu %zu %zu %u", map.name.c_str(), level,
                              models + baseModels, packed, sounds + baseSounds, static_cast<unsigned>(guest.peak));
                common_.guest.push_back(line);
            }
        }
    }

    std::string Converter::preflight() const
    {
        std::error_code ec;
        if (!unpackError_.empty())
            return "The game's pak archives could not be unpacked: " + unpackError_ + ".";
        if (options_.gameDir.empty() || !fs::is_directory(mapsFolder(options_.gameDir), ec))
            return "The game folder has no 'maps' folder. Choose Half-Life's 'valve' folder, "
                   "or an expansion's beside it ('bshift', 'gearbox').";
        if (options_.game != hldata::kGameHalfLife && options_.baseDir.empty())
            return "Half-Life's 'valve' folder was not found beside the expansion's: it has files the expansion "
                   "uses.";
        if (listMaps().empty())
            return "The game folder's 'maps' folder holds no .bsp files.";
        if (options_.cardRoot.empty() || !fs::is_directory(options_.cardRoot, ec))
            return "The card folder does not exist.";
        if (options_.textures && findPtexconv(options_.ptexconv).empty())
            return "ptexconv was not found. It comes with BlocksDS; point the converter at it, "
                   "or convert without textures.";
        return {};
    }

    std::vector<std::string> Converter::listMaps() const
    {
        std::vector<std::string> names;
        std::error_code ec;
        for (auto it = fs::directory_iterator(mapsFolder(options_.gameDir), ec);
             !ec && it != fs::directory_iterator(); it.increment(ec))
        {
            if (it->is_regular_file(ec) && lower(it->path().extension().string()) == ".bsp")
                names.push_back(lower(it->path().stem().string()));
        }
        std::sort(names.begin(), names.end());
        names.erase(std::unique(names.begin(), names.end()), names.end());
        return names;
    }

    bool Converter::findMap(const std::string &name, fs::path &out) const
    {
        // Without regard to case: the game's own files are lower-case, but
        // mods and old discs are not consistent.
        std::string wanted = lower(name);
        if (wanted.size() > 4 && wanted.substr(wanted.size() - 4) == ".bsp")
            wanted.resize(wanted.size() - 4);
        std::error_code ec;
        for (auto it = fs::directory_iterator(mapsFolder(options_.gameDir), ec);
             !ec && it != fs::directory_iterator(); it.increment(ec))
        {
            if (lower(it->path().extension().string()) == ".bsp" &&
                lower(it->path().stem().string()) == wanted)
            {
                out = it->path();
                return true;
            }
        }
        return false;
    }

    namespace
    {
        /// What all of a map's sounds may take in the console's memory.
        constexpr std::size_t kMapSoundBytes = 350 * 1024;
        /// ... and a DSi, which has four times the memory: its sounds at
        /// the rate the game has them, up to this.
        constexpr std::size_t kMapSoundBytesDsi = 2 * 1024 * 1024;
        constexpr int kSoundRateDsi = 22050;
        /// What a DS's models give up room for, at least, before its sounds
        /// do without (HlDsRoom.hpp).
        constexpr std::size_t kDsSoundFloor = 128 * 1024;

        /// `relative` under `root`, whatever case each part of it is in on
        /// disk (the game's files are named in whatever case their authors
        /// typed, and its maps name them in another). Empty if it is not
        /// there.
        fs::path findNoCase(const fs::path &root, const std::string &relative)
        {
            fs::path at = root;
            std::string rest = relative;
            for (char &c : rest)
                c = c == '\\' ? '/' : static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            for (std::size_t from = 0; from <= rest.size();)
            {
                const std::size_t slash = std::min(rest.find('/', from), rest.size());
                const std::string part = rest.substr(from, slash - from);
                from = slash + 1;
                if (part.empty())
                    continue;
                bool found = false;
                std::error_code ec;
                for (const auto &entry : fs::directory_iterator(at, ec))
                {
                    std::string name = entry.path().filename().string();
                    for (char &c : name)
                        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                    if (name == part)
                    {
                        at = entry.path();
                        found = true;
                        break;
                    }
                }
                if (!found)
                    return fs::path();
            }
            return at;
        }

        /// One of the game's files: the chosen language's, if its folder has
        /// it (valve_french's voices and text over valve's), else the game's;
        /// for an expansion, then Half-Life's (gameFolders).
        fs::path findGameFile(const ConvertOptions &options, const std::string &relative)
        {
            for (const fs::path &folder : gameFolders(options))
            {
                fs::path found = findNoCase(folder, relative);
                if (!found.empty())
                    return found;
            }
            return fs::path();
        }
        /// ... the same, of the game's own folders only (its add-on's, its
        /// translation's and its own): what would be wrong taken from Half-Life's.
        fs::path findOwnFile(const ConvertOptions &options, const std::string &relative)
        {
            for (const fs::path *folder : {&options.addonDir, &options.languageDir})
            {
                fs::path found = folder->empty() ? fs::path() : findNoCase(*folder, relative);
                if (!found.empty())
                    return found;
            }
            return findNoCase(options.gameDir, relative);
        }
        /// A track of the game's music, by its file's name (cdTrackFile): the
        /// PC's .mp3, or what the PlayStation 2 disc has in its place
        /// (Ps2Disc.hpp), a .vag. Empty if the game has neither.
        fs::path findMusic(const ConvertOptions &options, const std::string &name)
        {
            const std::string track = "media/" + name.substr(0, name.rfind('.'));
            const fs::path mp3 = findGameFile(options, track + ".mp3");
            return !mp3.empty() ? mp3 : findGameFile(options, track + ".vag");
        }
        /// ... and what is in it, as two channels.
        bool decodeMusic(const fs::path &file, const std::vector<std::uint8_t> &bytes, WavData &out, std::string &why,
                         std::vector<std::int16_t> &left, std::vector<std::int16_t> &right)
        {
            if (lower(file.extension().string()) != ".vag")
                return decodeMp3(bytes, out, why, &left, &right);
            if (!decodeVag(bytes, out, why))
                return false;
            left = right = out.samples;
            return true;
        }
        /// The game's title (Converter::convertUi says which pieces), into
        /// `out`.
        bool titleFromHud(const ConvertOptions &options, std::vector<std::uint8_t> &out, std::string &why)
        {
            struct Row
            {
                std::string sprite;
                int x = 0, y = 0, w = 0, h = 0;
            };
            // name -> resolution -> its row, from the game's hud.txt (an
            // expansion's own, else Half-Life's).
            std::map<std::string, std::map<int, Row>> rows;
            {
                std::vector<std::uint8_t> text;
                std::string ignored;
                const fs::path file = findGameFile(options, "sprites/hud.txt");
                if (!file.empty() && readFile(file, text, ignored))
                {
                    for (const HudPiece &piece : parseHudScript(std::string(text.begin(), text.end())))
                        rows[piece.name][piece.resolution] = Row{piece.sprite, piece.x, piece.y, piece.w, piece.h};
                }
            }
            const bool opposing = rows.count("title_opposing") != 0 && rows.count("title_force") != 0;
            const char *first = opposing ? "title_opposing" : "title_half";
            const char *second = opposing ? "title_force" : "title_life";
            // (Without a hud.txt that says: Half-Life's, where it always is.)
            Row a{"320hud3", 0, 48, 128, 16}, b{"320hud3", 128, 48, 116, 16};
            int shrink = 1;
            const auto has = [&](const char *name, int resolution)
            { return rows.count(name) != 0 && rows[name].count(resolution) != 0; };
            if (has(first, 320) && has(second, 320))
            {
                a = rows[first][320];
                b = rows[second][320];
            }
            // Blue Shift's case: its 320 sheet is a copy of Half-Life's, its
            // logo only in the 640 one.
            const auto sameAsBase = [&](const std::string &sprite)
            {
                const fs::path base = options.baseDir.empty() ? baseFolder(options.gameDir) : options.baseDir;
                const fs::path own = findOwnFile(options, "sprites/" + sprite + ".spr");
                if (base.empty() || own.empty())
                    return own.empty(); // (none of its own: Half-Life's)
                const fs::path theirs = findNoCase(base, "sprites/" + sprite + ".spr");
                std::vector<std::uint8_t> x, y;
                std::string ignored;
                return !theirs.empty() && readFile(own, x, ignored) && readFile(theirs, y, ignored) && x == y;
            };
            if (has(first, 640) && has(second, 640) && sameAsBase(a.sprite) && sameAsBase(b.sprite) &&
                !sameAsBase(rows[first][640].sprite))
            {
                a = rows[first][640];
                b = rows[second][640];
                shrink = 2;
            }
            SprFile sheetA, sheetB;
            const fs::path fileA = findGameFile(options, "sprites/" + a.sprite + ".spr");
            const fs::path fileB = findGameFile(options, "sprites/" + b.sprite + ".spr");
            if (fileA.empty() || fileB.empty() || !sheetA.load(fileA, why) || !sheetB.load(fileB, why) ||
                sheetA.frames.empty() || sheetB.frames.empty())
                return false;
            // (As light, whatever the sheet says: the display adds it to the
            // picture, and Decay's classic pack has one marked as solid.)
            const RgbaImage imageA = spriteFrameImage(sheetA, 0, true);
            const RgbaImage imageB = spriteFrameImage(sheetB, 0, true);
            std::vector<TitlePiece> pieces{TitlePiece{&imageA, a.x, a.y, a.w, a.h}, TitlePiece{&imageB, b.x, b.y, b.w, b.h}};
            // Opposing Force's is two rows, as its game draws it: HALF-LIFE,
            // its letters spaced out, over OPPOSING FORCE.
            SprFile sheetC, sheetD;
            RgbaImage imageC, imageD;
            if (opposing && shrink == 1 && has("title_half", 320) && has("title_life", 320))
            {
                const Row c = rows["title_half"][320], d = rows["title_life"][320];
                const fs::path fileC = findGameFile(options, "sprites/" + c.sprite + ".spr");
                const fs::path fileD = findGameFile(options, "sprites/" + d.sprite + ".spr");
                std::string ignored;
                if (!fileC.empty() && !fileD.empty() && sheetC.load(fileC, ignored) && sheetD.load(fileD, ignored) &&
                    !sheetC.frames.empty() && !sheetD.frames.empty())
                {
                    imageC = spriteFrameImage(sheetC, 0, true);
                    imageD = spriteFrameImage(sheetD, 0, true);
                    pieces[0].below = true;
                    pieces.insert(pieces.begin(), {TitlePiece{&imageC, c.x, c.y, c.w, c.h}, TitlePiece{&imageD, d.x, d.y, d.w, d.h}});
                }
            }
            out = titlePicture(pieces, shrink);
            return true;
        }
        /// The first of the game's folders with all six sides of sky `name`;
        /// empty if none has.
        fs::path skyFolder(const ConvertOptions &options, const std::string &name)
        {
            for (const fs::path &folder : gameFolders(options))
            {
                if (skyExists(folder, name))
                    return folder;
            }
            return fs::path();
        }
    } // namespace

    MapResult Converter::cookMap(const std::string &name)
    {
        MapResult result;
        result.name = lower(name);
        // Stopped part way (cancel_): between its long stages, and between
        // its textures. What it wrote is whole files (writeFileAtomic), the
        // level last: a map stopped is not one that passes for finished.
        const auto stopped = [&]
        {
            if (cancel_ == nullptr || !cancel_->load())
                return false;
            result.error = "stopped";
            return true;
        };

        fs::path bspPath;
        if (!findMap(name, bspPath))
        {
            result.error = "no such map in " + mapsFolder(options_.gameDir).string();
            return result;
        }
        result.name = lower(bspPath.stem().string());
        // (Decay's maps, a DSi's only, have some rules of their own.)
        const bool decay = options_.game == hldata::kGameDecay;
        // (... and so have the textures of whatever has a crowd of large skins
        // beside them: Decay's, the disc's, a high definition pack's.)
        const bool tight = madeForPs2() || !options_.hdDir.empty();

        BspFile bsp;
        if (!bsp.load(bspPath, result.error))
            return result;
        if (isHeavyMap(result.name))
        {
            // (A map whose compiler left nothing to take off -- Decay's --
            // keeps its own lists: shared ones hold more.)
            BspFile own = bsp;
            const StrictVisReport seen = tightenVisibility(bsp);
            result.seenBefore = seen.before;
            result.seenAfter = std::min(seen.before, seen.after);
            if (seen.after >= seen.before)
                bsp = std::move(own);
        }
        std::vector<Entity> entities;
        if (!parseEntities(bsp.entities, entities, result.error) || stopped())
            return result;
        // (Opposing Force's guns on mounts are Half-Life's.)
        standInEntities(entities);
        // Where the map keeps the player shut in or still: what is near them
        // there is looked at closely, for long.
        const std::vector<HeldPlace> held = heldPlaces(bsp, entities);
        result.heldPlaces = static_cast<int>(held.size());
        std::vector<std::string> missingWads;
        WadSet wads;
        wads.openForMap(gameFolders(options_), entities.empty() ? "" : entities[0].value("wad"),
                        missingWads);

        // The texture plan comes first: it decides which faces are drawn at
        // all, and geometry is built in cooked texels.
        const std::vector<BrushInfo> brushes = analyseBrushes(bsp, entities);
        // A map with a sky gives up room for its six sides.
        std::string skyName;
        if (!entities.empty())
        {
            skyName = std::string(entities[0].value("skyname"));
            for (char &c : skyName)
                c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            // A map that names no sky but has open sky in it gets the
            // game's own, as the game gives it (crossfire, datacore...).
            if (skyName.empty())
            {
                for (const auto &face : bsp.faces)
                {
                    std::string name = bsp.textures[bsp.texInfos[face.texInfo].miptex].name;
                    for (char &c : name)
                        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                    if (name == "sky")
                    {
                        skyName = "desert";
                        break;
                    }
                }
            }
            // A sky the game folder has not got: the game draws its default
            // one instead (c2a2a's 'day', c2a3c's 'dawn').
            if (!skyName.empty() && skyName != "desert" &&
                (skyName.size() > 12 || skyFolder(options_, skyName).empty()) &&
                !skyFolder(options_, "desert").empty())
                skyName = "desert";
            if (!skyName.empty() && (skyName.size() > 12 || skyFolder(options_, skyName).empty()))
            {
                result.warnings.push_back("its sky '" + skyName + "' was not found: drawn without one");
                skyName.clear();
            }
        }
        // The models its actors are made of, with the clips this map plays.
        // Before the textures are planned: their skins come out of the same
        // video memory.
        struct ModelOut
        {
            std::string name;
            std::vector<std::uint8_t> bytes;
            /// The same with the model as the game has it for its finest
            /// level, for a DSi; empty where that is no more than `bytes`.
            std::vector<std::uint8_t> bytesDsi;
            std::vector<std::string> eventSounds; ///< CookedModel::eventSounds
            RgbaImage atlas;
            /// The skin a DSi's file names, where a DS's is smaller (a weapon
            /// held: a DS keeps its skin in main memory); else empty.
            RgbaImage atlasDsi;
            /// Its skin in two sizes (kModelSkinHalved): `atlas` the finer,
            /// read in when the model is seen close, and this, resident.
            RgbaImage half;
            bool halved = false;
            CookedModel::IndexedSkin indexed; ///< the 256-colour skin, where a player's colours go over it
            int triangles = 0, fullTriangles = 0; ///< body 0 at its finest, in each
            int far = 0;                          ///< ... and at its coarsest
            bool finer = false; ///< its finest and largest, for a DSi: staged beside the plain one (.dsi.hmd)
            double reach = 0;   ///< ModelNeed::reach: units; 0 if not asked, or it has no attachment
            bool lazy = false; ///< a weapon the map has not: in the common archive (kModelRefLazy)
            int size = 0;      ///< the longest side of its box at rest (whole units)
            int chromeBatches = 0, chromeTexels = 0; ///< ModelCookReport's
            /// Its skin laid out for the map (kModelSkinSet): the tag its
            /// file is named by; 0, laid out for all.
            std::uint32_t skinTag = 0;
            /// The spare heads' skin (ModelLean::spare), where the map keeps
            /// room for it; else empty.
            RgbaImage spare;
        };
        std::vector<ModelOut> models;
        // The weapons the player cannot have by now in this map: named in it
        // all the same, to be loaded if a cheat gives one (each with every
        // clip the game plays, and a skin of one size: kLazySkinTexels).
        std::vector<ModelNeed> lazyNeeds;
        // Every weapon, as a console sent the map for a game between consoles
        // has them (cooked lighter, kGuestLean, and the same on every map:
        // stage gst/). Only for a map such a game is played on.
        std::vector<ModelNeed> guestWeapons;
        int modelTexels = 0;
        std::vector<ModelNeed> needs = collectModelNeeds(entities);
        // And of those who may walk in from next door: each neighbouring map
        // is looked at for who stands by the door. (Their families' code too:
        // a soldier who follows the player into a map of none.)
        std::uint8_t visitorFamilies = 0;
        // (... and those only a monster with no name who may come along
        // needs: a DS has them where its sounds leave room. Below.)
        std::vector<VisitorOnly> visitorOnly;
        for (const Entity &entity : entities)
        {
            if (entity.className() != "trigger_changelevel")
                continue;
            fs::path next;
            if (!findMap(std::string(entity.value("map")), next))
                continue;
            BspFile other;
            std::vector<Entity> otherEntities;
            std::string ignored;
            // (Only if the player can come back from there.)
            if (other.load(next, ignored) && parseEntities(other.entities, otherEntities, ignored) &&
                wayBackFrom(otherEntities, result.name, std::string(entity.value("landmark"))))
                addVisitorNeeds(entities, otherEntities, std::string(entity.value("landmark")), needs,
                                &visitorFamilies, &other, &visitorOnly);
        }
        // What the player may be holding by the time they are in this map.
        // The game's own maps are known: nothing before the crowbar is found
        // (c1a1), the pistol from c1a1f, the shotgun from c1a2. Any other
        // map gets them all.
        {
            const std::string map = lower(name);
            const bool before = map.rfind("c0", 0) == 0 || map.rfind("c1a0", 0) == 0;
            const bool early = map.rfind("c1a1", 0) == 0;
            // Opposing Force's campaign, of0a0 on, is named in the order it
            // is played too: each weapon is held from the map it is first
            // found in (on the floor; the shock roach off of1a5b's shock
            // troopers). The boot camp's only weapons are ofboot4's, on its
            // ranges (`range`). Anything else, before, is loaded when it is
            // taken up -- each has a palette, and all of them took the
            // skins' colours from every map. Its other maps get them all.
            const bool opFor = options_.game == hldata::kGameOpFor;
            const bool ofCampaign = opFor && map.size() >= 4 && map[0] == 'o' && map[1] == 'f' && map[2] >= '0' &&
                                    map[2] <= '9';
            const bool ofBoot = opFor && map.rfind("ofboot", 0) == 0;
            auto ofFrom = [&](const char *first, bool range = false)
            {
                if (ofCampaign)
                    return first != nullptr && map >= first;
                if (ofBoot)
                    return range && map == "ofboot4";
                return true;
            };
            // They Hunger's are played in the order of their numbers
            // (thintro, they1 on): each weapon is held from the map it is
            // first found in. Its other maps get them all; Half-Life's that
            // its own took the places of, or that it has not, are loaded when
            // taken up.
            const bool hunger = options_.game == hldata::kGameHunger;
            const int theyNumber = map == "thintro" ? 0
                                   : map.rfind("they", 0) == 0 && map.size() > 4 && std::isdigit(static_cast<unsigned char>(map[4]))
                                       ? std::atoi(map.c_str() + 4)
                                       : -1;
            auto thFrom = [&](int first) { return hunger && (theyNumber < 0 || theyNumber >= first); };
            struct Held
            {
                const char *name;
                bool wanted;
                std::vector<std::string> clips;
            };
            const Held kHeld[] = {
                // (The crowbar's clips are those the game plays: its three
                // swings at the air, the two that land, out and away.)
                {kViewModelName, opFor ? ofFrom(nullptr) : hunger ? thFrom(4) : !before,
                 {"draw", "holster", "attack1miss", "attack2", "attack3", "attack2hit", "attack3hit"}},
                // (The others' likewise, as the game's own weapon code asks
                // for them -- HlMonsters.hpp's weaponsTick: every way each
                // is held still, its shot, its last round, its reloads.
                // The first of each is what it is held as between them.)
                // (They Hunger's puts its silencer on and takes it off: the
                // pistol put away, and its silencer's clip.)
                {"v_9mmhandgun", opFor ? ofFrom("of1a5") : hunger ? thFrom(4) : !before && map != "c1a1" && map != "c1a1a",
                 hunger ? std::vector<std::string>{"idle1", "idle2", "idle3", "shoot", "shoot_empty", "reload",
                                                   "reload_noshot", "draw", "holster", "add_silencer"}
                        : std::vector<std::string>{"idle1", "idle2", "idle3", "shoot", "shoot_empty", "reload",
                                                   "reload_noshot", "draw"}},
                {"v_shotgun", opFor ? ofFrom("of1a3") : hunger ? thFrom(5) : !before && !early,
                 {"sm_idle", "idle4", "deepidle", "shoot", "shoot_big", "start_reload", "reload", "pump", "draw"}},
                // (Grenades are first found in c1a1b.)
                {"v_grenade",
                 opFor ? ofFrom("of1a4b") : !hunger && !before && map != "c1a1" && map != "c1a1a" && map != "c1a1f",
                 {"idle", "fidget", "pinpull", "throw1", "throw2", "throw3", "draw"}},
                // (The MP5 is first found in c1a3, the .357 in c1a4g.)
                {"v_9mmar", opFor ? ofFrom("of1a5b") : hunger ? thFrom(9) : !before && !early && map.rfind("c1a2", 0) != 0,
                 {"longidle", "idle1", "shoot", "grenade", "reload", "deploy"}},
                {"v_357",
                 opFor ? ofFrom(nullptr) : hunger ? thFrom(6) : !before && !early && map.rfind("c1a2", 0) != 0 && map.rfind("c1a3", 0) != 0 && map != "c1a4" &&
                     map != "c1a4b" && map != "c1a4d" && map != "c1a4e" && map != "c1a4f" && map != "c1a4k" &&
                     map != "c1a4i",
                 {"idle1", "idle2", "idle3", "fidget1", "fire1", "reload", "draw"}},
            };
            // The weapons that came later, from the map each is first found
            // in on: the game's maps are named in the order they are played
            // (c2a2b2 the satchel and the tripmine, c2a3 the crossbow, c2a4e
            // the snark).
            // (An expansion's maps are not Half-Life's order: each may have
            // any of them.)
            const bool halfLife = options_.game == hldata::kGameHalfLife;
            // (Decay's maps are missions, each begun with what it hands out:
            // what it gives of itself is there, the rest loaded if it is
            // ever taken up.)
            const std::set<std::string> given = decay ? weaponsOnMap(entities) : std::set<std::string>();
            auto gives = [&](const char *model) { return given.count(model) != 0; };
            const bool campaign = map.size() >= 4 && map[0] == 'c' && map[2] == 'a';
            // (Opposing Force's own map for each: ofFirst, none for those its
            // campaign has not.)
            auto from = [&](const char *first, const char *ofFirst)
            { return opFor ? ofFrom(ofFirst) : !hunger && (!halfLife || (campaign && map >= first)); };
            const Held kLater[] = {
                {"v_crossbow", from("c2a3", nullptr),
                 {"idle1", "idle2", "fidget1", "fidget2", "fire1", "fire3", "reload", "draw1"}},
                {"v_satchel", from("c2a2b2", "of1a6"), {"idle1", "fidget1", "draw"}},
                {"v_satchel_radio", from("c2a2b2", "of1a6"), {"idle1", "fidget1", "draw", "fire"}},
                {"v_tripmine", from("c2a2b2", "of2a4"), {"idle1", "fidget", "draw", "ground"}},
                {"v_squeak", from("c2a4e", "of4a2"), {"idle1", "fidgetfit", "fidgetnip", "up", "throw"}},
                // (The gauss from c2a4f, the RPG from c2a5a, the hornetgun
                // from c2a5d, the egon from c3a2.)
                {"v_gauss", from("c2a4f", nullptr), {"idle", "idle2", "fidget", "spinup", "spin", "fire", "fire2", "draw"}},
                {"v_rpg", from("c2a5a", "of2a6"), {"idle", "fidget", "reload", "fire", "draw1", "draw2", "idle2", "fidget2"}},
                {"v_hgun", from("c2a5d", nullptr), {"idle1", "fidgetsway", "fidgetshake", "up", "shoot"}},
                {"v_egon", hunger ? thFrom(35) : from("c3a2", nullptr),
                 {"idle1", "fidget1", "fire1", "fire2", "fire3", "fire4", "draw"}},
                // (Opposing Force's, its maps only.)
                {"v_pipe_wrench", opFor && ofFrom("of1a1"),
                 {"idle1", "idle2", "idle3", "draw", "holster", "attack1hit", "attack1miss", "attack2hit", "attack2miss",
                  "attack3hit", "attack3miss", "attackbigwind", "attackbighit", "attackbigmiss"}},
                {"v_knife", opFor && ofFrom("of1a2"),
                 {"idle1", "draw", "holster", "attack1", "attack1miss", "attack2", "attack2hit", "attack3", "attack3hit"}},
                {"v_desert_eagle", opFor && ofFrom("of1a2", true),
                 {"idle1", "idle2", "idle3", "idle4", "idle5", "shoot", "shoot_empty", "reload", "reload_noshot", "draw",
                  "holster"}},
                {"v_shock", opFor && ofFrom("of1a5b"), {"idle1", "idle3", "fire", "draw", "holster"}},
                {"v_displacer",
                 (opFor && ofFrom("of3a5")) || gives("v_displacer"),
                 {"idle1", "idle2", "spinup", "fire", "draw"}},
                {"v_spore_launcher", opFor && ofFrom("of4a2"),
                 {"idle", "idle2", "fidget", "fire", "draw1", "reload_reach", "reload_load", "reload_aim"}},
                {"v_bgrap", opFor && ofFrom("of4a3"),
                 {"breathe", "longidle", "cough", "up", "fire", "firewaiting", "firereached", "firetravel"}},
                // (The M249's two reloads are both "reload1", its three
                // shots "shoot": each is cooked under its own name.)
                {"v_saw", opFor && ofFrom("of5a1", true),
                 {"slowidle", "idle2", "@2:reload_start", "@3:reload_end", "draw", "holster", "@6:shoot1", "@7:shoot2",
                  "@8:shoot3"}},
                {"v_m40a1", opFor && ofFrom("of5a1", true),
                 {"slowidle", "slowidle2", "fire", "firelastround", "reload1", "reload2", "reload3", "draw", "holster"}},
                {"v_penguin", opFor && ofFrom(nullptr), {"idle1", "fidgetfit", "fidgetnip", "up", "throw"}},
                // (Decay's aliens', their mission only.)
                {"v_slave", decay && map == "dy_alien",
                 {"idle1", "idle2", "attack1miss", "attack2", "attack2hit", "attack3", "attack3hit", "charge",
                  "charge_loop", "zap"}},
                // (They Hunger's, its maps only.)
                {"v_tnt", thFrom(4), {"idle", "fidget", "pinpull", "throw1", "throw2", "throw3", "draw"}},
                {"v_tfc_spanner", thFrom(16), {"idle", "attack1", "attack2", "draw"}},
                {"v_shovel", thFrom(18),
                 {"idle1", "idle2", "idle3", "draw", "attack1", "attack1miss", "attack2", "attack2hit", "attack3hit"}},
                {"v_tfc_sniper", thFrom(5), {"idle", "aim", "fire", "autoidle", "autofire", "autodraw", "autoholster"}},
                {"v_ap9", thFrom(19), {"idle1", "reload", "draw", "shoot1", "shoot2", "shoot3"}},
                {"v_taurus", thFrom(31),
                 {"idle1", "idle2", "idle3", "shoot", "shoot2", "shoot3", "shoot_empty", "reload2", "draw2"}},
                {"v_hkg36", thFrom(32), {"idle", "reload", "draw", "shoot1"}},
                {"v_tfac", thFrom(48), {"idle", "idle2", "spinup", "spindown", "fire", "draw", "holster"}},
                {"v_tfc_medkit", thFrom(53), {"idle", "longidle", "longuse", "draw", "holster"}},
            };
            // (The crowbar and an alien slave's arms stay as listed.)
            auto wanted = [&](const Held &one)
            {
                const std::string model = one.name;
                if (!decay || model == kViewModelName || model == "v_slave")
                    return one.wanted;
                return one.wanted && gives(model == "w_satchel"       ? "v_satchel"
                                           : model == "w_squeak"      ? "v_squeak"
                                           : model == "crossbow_bolt" ? "v_crossbow"
                                           : model == "rpgrocket"     ? "v_rpg"
                                           : model == "hornet"        ? "v_hgun"
                                                                      : one.name);
            };
            auto hold = [&](const Held &one)
            {
                if (!wanted(one))
                {
                    ModelNeed lazy;
                    lazy.name = one.name;
                    lazy.file = std::string("models/") + one.name + ".mdl";
                    lazy.clips = one.clips;
                    lazy.firstSequence = one.clips.empty();
                    lazyNeeds.push_back(lazy);
                    return;
                }
                // (Already wanted for something else -- a tripmine on a wall
                // is the held model's mine alone -- its clips are added to.)
                for (ModelNeed &need : needs)
                {
                    if (need.name != one.name)
                        continue;
                    for (const std::string &clip : one.clips)
                    {
                        if (std::find(need.clips.begin(), need.clips.end(), clip) == need.clips.end())
                            need.clips.push_back(clip);
                    }
                    return;
                }
                ModelNeed held;
                held.name = one.name;
                held.file = std::string("models/") + one.name + ".mdl";
                held.clips = one.clips;
                needs.push_back(held);
            };
            for (const Held &one : kHeld)
                hold(one);
            for (const Held &one : kLater)
                hold(one);
            for (const Held *list : {&kHeld[0], &kLater[0]})
            {
                const std::size_t count = list == &kHeld[0] ? std::size(kHeld) : std::size(kLater);
                for (std::size_t i = 0; i < count; ++i)
                {
                    ModelNeed weapon;
                    weapon.name = list[i].name;
                    weapon.file = std::string("models/") + list[i].name + ".mdl";
                    weapon.clips = list[i].clips;
                    guestWeapons.push_back(weapon);
                }
            }
            // ... and what they leave about: a satchel thrown, a snark let
            // go, a bolt in a wall. (A tripmine on one is v_tripmine's mine,
            // above.)
            const Held kThrown[] = {
                {"w_satchel", from("c2a2b2", "of1a6"), {}},
                {"w_squeak", from("c2a4e", "of4a2"), {"run"}},
                {"crossbow_bolt", from("c2a3", nullptr), {}},
                {"rpgrocket", from("c2a5a", "of2a6"), {}},
                {"hornet", from("c2a5d", nullptr), {}},
                {"w_penguin", opFor && ofFrom(nullptr), {"run"}},
            };
            for (const Held &one : kThrown)
            {
                hold(one);
                for (ModelNeed &need : needs)
                {
                    if (need.name == one.name)
                        need.firstSequence = need.firstSequence || one.clips.empty();
                }
            }
            // ... and the spent casings out of the guns (EjectBrass): wherever
            // the player may have the pistol, the MP5 or the shotgun, or a
            // soldier or an assassin is (or may come along from next door).
            addCasingNeeds(wanted(kHeld[1]) || wanted(kHeld[2]) || wanted(kHeld[4]), needs);
            addGrenadeNeeds(wanted(kHeld[3]) || thFrom(4), wanted(kHeld[4]), needs);
        }
        // A multiplayer map: the others in the game are seen. One model for
        // all of them, the game's own player in the suit, with what a body
        // does whole -- standing, running, crouching, jumping, dying.
        addMultiplayerNeeds(entities, needs);
        // ... each holding what they hold: loaded when someone is seen to.
        for (const char *held : hldata::kHeldModels)
        {
            if (held == nullptr || !isMultiplayerMap(entities))
                continue;
            ModelNeed need;
            need.name = held;
            need.file = std::string("models/") + held + ".mdl";
            need.held = true;
            lazyNeeds.push_back(need);
        }
        // Of the weapons the map has not, and what goes with them, those
        // wanted for something else -- a tripmine on a wall, a soldier's
        // casings, a tank's rocket -- are the map's own.
        lazyNeeds.erase(std::remove_if(lazyNeeds.begin(), lazyNeeds.end(),
                                       [&](const ModelNeed &lazy)
                                       {
                                           for (const ModelNeed &need : needs)
                                           {
                                               if (need.name == lazy.name)
                                                   return true;
                                           }
                                           return false;
                                       }),
                        lazyNeeds.end());
        // One model, with a skin of at most `skinTexels`. False if it cannot
        // be read or cooked (said once, in the warnings).
        // The heads each skin is laid out for: those its actors are cooked
        // with -- predicted (ModelNeed::bodies) until the actors are made,
        // then theirs (cookedBodies) -- and the size a skin keeps once the
        // map's memory is shared out (keptSize). Whether the map keeps room
        // for a model's spare heads is settled by the prediction, before
        // that sharing: spareRoom.
        std::map<std::string, std::vector<int>> cookedBodies;
        std::map<std::string, std::pair<int, int>> keptSize;
        std::map<std::string, bool> spareRoom;
        auto sharedSkin = [&](const ModelNeed &need)
        {
            const std::string &n = need.name;
            return !need.held && n.rfind("v_", 0) != 0 && n.rfind("p_", 0) != 0 && n.rfind("w_", 0) != 0 &&
                   n.find("gib") == std::string::npos && n != kPlayerModelName;
        };
        auto cookOne = [&](const ModelNeed &need, int skinTexels, ModelOut &out, bool quiet,
                           const ModelLean &lean = ModelLean())
        {
            // The map names the file in whatever case its author typed. An
            // expansion's own model (its hands, its scientists) before
            // Half-Life's of the same name.
            // (An add-on's before them both; `instead`: what it stands for.)
            // (A high definition pack's before the game's it goes with.)
            fs::path file, instead, hdFile;
            for (const fs::path &folder : gameFolders(options_))
            {
                if (folder == options_.languageDir || folder == options_.baseLanguageDir)
                    continue; // (translations have no models)
                // (Decay's classic pack has the first game's still chargers,
                // for the mod's, whose arms move, and plainer eye scanners:
                // those are the mod's own.)
                if (folder == options_.addonDir && !options_.addonDir.empty() && isWallUnit(need.file))
                    continue;
                const fs::path &hd = folder == options_.gameDir ? options_.hdDir : options_.baseHdDir;
                if (hdFile.empty() && !hd.empty() && (folder == options_.gameDir || folder == options_.baseDir))
                    hdFile = findNoCase(hd, need.file);
                const fs::path found = findNoCase(folder, need.file);
                if (found.empty())
                    continue;
                if (file.empty() && folder == options_.addonDir)
                {
                    file = found;
                    continue;
                }
                (file.empty() ? file : instead) = found;
                break;
            }
            const bool found = !file.empty();
            MdlFile mdl;
            std::string why;
            if (!found || need.name.size() + 1 >= sizeof(hldata::ModelRef::name) || !mdl.load(file, why))
            {
                if (!quiet)
                    result.warnings.push_back("model '" + need.file + "' cannot be read" +
                                              (why.empty() ? "" : ": " + why));
                return false;
            }
            if (madeForPs2())
                mdl.gatherVersions();
            if (MdlFile own; !instead.empty() && own.load(instead, why))
                mdl.nameSequencesAs(own);
            std::vector<std::string> clips, clipsDsi;
            // (The high definition one, unless it lacks an animation this map
            // plays and the game's own has: its scientists have no crash. A
            // fidget is no loss.)
            bool isHd = false;
            int hdFor = 0;
            if (MdlFile fine; !hdFile.empty() && fine.load(hdFile, why))
            {
                fine.nameStrayAs(mdl);
                modelClips(mdl, need, clips, clipsDsi);
                isHd = true;
                for (const std::string &clip : clipsDsi)
                {
                    const std::string label = clip.substr(0, clip.find('>'));
                    isHd = isHd && (label.rfind("fidget", 0) == 0 || mdl.sequenceByName(label) < 0 ||
                                    fine.sequenceByName(label) >= 0);
                }
                if (isHd)
                {
                    for (const MdlSubModel *model : mdl.selectBody(0))
                        hdFor += model->triangleCount();
                    mdl = std::move(fine);
                }
                clips.clear();
                clipsDsi.clear();
            }
            why.clear();
            if (need.held && !bakeHeldModel(mdl, why))
                return false;
            modelClips(mdl, need, clips, clipsDsi);
            CookedModel cooked;
            ModelCookReport modelReport;
            out = ModelOut();
            out.name = need.name;
            // (A casing, a pickup: with a coarse level too, to be drawn however
            // tight the frame.)
            ModelLean howLean = lean;
            howLean.coarse = alwaysDrawnModel(need.name);
            howLean.hd = isHd;
            howLean.hdFor = hdFor;
            howLean.small = need.held || need.name.rfind("w_", 0) == 0 || need.name.rfind("p_", 0) == 0;
            howLean.playerSkin = need.name == kPlayerModelName;
            howLean.skins = hldata::actorSkinsOf(options_.game);
            howLean.skinMask = skinsCooked(need, options_.game);
            // A person's, a monster's, what stands about: laid out for the
            // map -- each texture by what it covers, only the heads its own
            // were given. (Not what is held, lies about, or comes apart.)
            if (sharedSkin(need))
            {
                howLean.share = true;
                const auto exact = cookedBodies.find(need.file);
                const std::vector<int> &own = exact != cookedBodies.end() ? exact->second : need.bodies;
                bool lacks = false;
                if (!need.bodiesChange && !own.empty())
                {
                    const std::vector<bool> heads = modelHeadParts(mdl);
                    for (std::size_t p = 0; p < mdl.bodyParts.size() && p < howLean.drop.size(); ++p)
                    {
                        const int n = static_cast<int>(mdl.bodyParts[p].models.size());
                        if (!heads[p] || n > 32)
                            continue;
                        const int base = std::max(1, mdl.bodyParts[p].base);
                        std::uint32_t mask = 0;
                        for (int body : own)
                            mask |= 1u << ((body / base) % n);
                        // (A squad's leader takes the second head as he plays.)
                        if (need.leader && base == 1)
                            mask |= 2u;
                        howLean.drop[p] = ~mask & (n == 32 ? ~0u : (1u << n) - 1);
                        for (int body : need.visitorBodies)
                            lacks = lacks || ((mask >> ((body / base) % n)) & 1u) == 0;
                    }
                }
                // (Room for the spare heads only where the prediction kept
                // it: the actors made say only which heads.)
                if (exact == cookedBodies.end())
                    spareRoom[need.file] = lacks;
                howLean.spare = lacks && spareRoom[need.file];
                const auto size = keptSize.find(need.file);
                if (size != keptSize.end())
                {
                    howLean.skinWidth = size->second.first;
                    howLean.skinHeight = size->second.second;
                }
            }
            const bool cookedOk = cookModel(mdl, clips, cooked, modelReport, why, skinTexels, false, howLean);
            out.eventSounds = cooked.eventSounds;
            if (!cookedOk ||
                !writeModel(cooked, out.bytes, why))
            {
                if (!quiet)
                    result.warnings.push_back("model '" + need.file + "' cannot be cooked: " + why);
                return false;
            }
            // A clip the hand is told to play and its model has not got is
            // a weapon that stands still when it should move: said. (Not a
            // fidget, the hand's now-and-then move: without it the hand keeps
            // on as it is held -- Blue Shift's RPG has no fidget2.)
            if (!quiet && need.name.rfind("v_", 0) == 0)
            {
                for (const std::string &missing : modelReport.missingClips)
                {
                    if (missing.rfind("fidget", 0) != 0)
                        result.warnings.push_back("model '" + need.file + "' has no clip '" + missing + "'");
                }
            }
            // How far its first attachment is from its origin as its first
            // sequence begins (an Opposing Force rope's segment's length).
            if (need.reach)
                out.reach = mdlAttachmentReach(mdl);
            out.atlas = std::move(cooked.atlas);
            out.indexed = std::move(cooked.indexed);
            out.skinTag = cooked.skinSet.tag;
            out.spare = std::move(cooked.spare);
            for (int i = 0; i < 3; ++i)
                out.size = std::max(out.size, cooked.header.maxs[i] - cooked.header.mins[i]);
            out.triangles = modelReport.triangles;
            out.fullTriangles = modelReport.sourceTriangles;
            out.chromeBatches = modelReport.chromeBatches;
            out.chromeTexels = modelReport.chromeTexels;
            out.far = modelReport.levels.empty() ? modelReport.triangles : modelReport.levels.back().triangles;
            // A DSi's file, where the game's own mesh is more than that, or
            // it has more clips.
            // (A DS's clips played with another's frames -- "turn>idle" -- are
            // not clips of their own: a DSi has the real ones.)
            const auto own = std::count_if(clips.begin(), clips.end(),
                                           [](const std::string &c) { return c.find('>') == std::string::npos; });
            if (modelReport.sourceTriangles > modelReport.triangles || static_cast<long>(clipsDsi.size()) > own)
            {
                CookedModel whole;
                ModelCookReport wholeReport;
                std::string ignored;
                ModelLean wholeLean;
                wholeLean.coarse = howLean.coarse;
                wholeLean.hd = howLean.hd;
                wholeLean.hdFor = howLean.hdFor;
                wholeLean.small = howLean.small;
                wholeLean.skins = howLean.skins;
                wholeLean.skinMask = howLean.skinMask;
                // (The same skin as the DS's: laid out alike.)
                wholeLean.drop = howLean.drop;
                wholeLean.spare = howLean.spare;
                wholeLean.share = howLean.share;
                wholeLean.skinWidth = howLean.skinWidth;
                wholeLean.skinHeight = howLean.skinHeight;
                if (!cookModel(mdl, clipsDsi, whole, wholeReport, ignored, skinTexels, true, wholeLean) ||
                    !writeModel(whole, out.bytesDsi, ignored))
                    out.bytesDsi.clear();
                // (The sounds of the clips a DS has not are not in the level:
                // they would be in a DS's memory too. Those few steps are
                // silent on a DSi.)
            }
            return true;
        };
        // What lies on the floor is a few pixels on the screen; what is held
        // fills a corner of it; people and monsters are in between.
        std::vector<int> skinOf;
        std::vector<std::size_t> needOf;
        for (std::size_t n = 0; n < needs.size(); ++n)
        {
            const ModelNeed &need = needs[n];
            // (What lies about to be picked up, and the pieces things come
            // apart into, are small on screen: a small skin does.)
            const int skin = need.name.rfind("w_", 0) == 0 || need.name.find("gib") != std::string::npos ||
                                     need.name == "v_tripmine"
                                 ? 64 * 64
                                 : kModelSkinTexels;
            // (Stopped: between two models, the map's longest steps after
            // its lighting.)
            if (stopped())
                return result;
            ModelOut out;
            if (!cookOne(need, skin, out, false))
                continue;
            models.push_back(std::move(out));
            skinOf.push_back(skin);
            needOf.push_back(n);
        }
        // What is in video memory together. The weapons' skins (v_*) are
        // kept in main memory until one is taken up (ModelCache), so of those
        // only the largest counts; the rest all do.
        auto heldModel = [&](std::size_t m) { return needs[needOf[m]].name.rfind("v_", 0) == 0; };
        auto largestHeld = [&]()
        {
            std::size_t best = models.size();
            int most = 0;
            for (std::size_t m = 0; m < models.size(); ++m)
            {
                const int texels = models[m].atlas.width * models[m].atlas.height;
                if (heldModel(m) && texels > most)
                {
                    most = texels;
                    best = m;
                }
            }
            return best;
        };
        // A map a console may be sent (a game between consoles, the Hazard
        // Course, Uplink, Boot Camp: packAirGroups): there every texture is in video
        // memory at once, none streamed -- beside its models, the sky, and
        // the two slots of the weapon in hand (held at kLazySkinTexels
        // there, the lighter cook) set by first. What does not fit is made
        // smaller for it (guestTexturePlan; the guest's level, Pack).
        // (Half-Life's and Opposing Force's, whose guests are DSi consoles:
        // Blue Shift has no matches.)
        // Such a map keeps the budgets all maps had before bank D was the
        // textures' that are not 4x4: a guest has no bank D.
        const bool sendable = hldata::gameInfo(options_.game).multiplayer && options_.game != hldata::kGameDecay;
        bool airMap = sendable && (result.name.rfind("t0a0", 0) == 0 || result.name.rfind("hldemo", 0) == 0 ||
                                   result.name.rfind("ofboot", 0) == 0);
        for (const Entity &entity : entities)
            airMap = airMap || (sendable && entity.className() == "info_player_deathmatch");
        // The skins that come in two sizes (kModelSkinHalved): the people's,
        // the monsters', what stands about -- not a weapon's, nor what lies
        // about to be picked up, nor the pieces things come apart into
        // (small on the screen), nor one with a player's colours over it;
        // and not on a map a console may be sent, which streams nothing.
        auto halvable = [&](std::size_t m)
        {
            const std::string &name = models[m].name;
            return !airMap && !models[m].lazy && models[m].indexed.width == 0 && name.rfind("v_", 0) != 0 &&
                   name.rfind("p_", 0) != 0 && name.rfind("w_", 0) != 0 && name.find("gib") == std::string::npos &&
                   models[m].atlas.width * models[m].atlas.height > kHalvedSkinLeast;
        };
        // What a model's skin keeps in video memory while the map is up:
        // the half, of one that comes in two sizes.
        auto residentOf = [&](std::size_t m)
        {
            const int texels = models[m].atlas.width * models[m].atlas.height;
            return halvable(m) ? texels / 4 : texels;
        };
        auto residentTexels = [&]()
        {
            const std::size_t held = largestHeld();
            int sum = 0;
            for (std::size_t m = 0; m < models.size(); ++m)
            {
                if (!heldModel(m) || m == held)
                    sum += residentOf(m);
                // (The room kept for a model's spare heads.)
                sum += models[m].spare.width * models[m].spare.height;
            }
            return sum;
        };
        // How many spare heads' skins the map keeps room for: a palette each.
        auto spareSkins = [&]()
        {
            return static_cast<int>(std::count_if(models.begin(), models.end(),
                                                  [](const ModelOut &m) { return m.spare.width != 0; }));
        };
        // ... and the room kept for the finer of them as they are read in:
        // the two largest at once (TextureStream keeps as much).
        auto fullReserve = [&]()
        {
            int first = 0, second = 0;
            for (std::size_t m = 0; m < models.size(); ++m)
            {
                if (!halvable(m))
                    continue;
                const int texels = models[m].atlas.width * models[m].atlas.height;
                if (texels > first)
                {
                    second = first;
                    first = texels;
                }
                else if (texels > second)
                    second = texels;
            }
            return first + second;
        };
        // As cooked at their full size, before any is made smaller: what fitSkins starts from.
        const std::vector<ModelOut> fullModels = models;
        const std::vector<int> fullSkinOf = skinOf;
        // Too much between them for the map's own textures to have room: a
        // skin is halved, again and again, until it is not. Which one: the
        // one with the most texels for how big the model is -- a casing's or
        // a rocket's skin goes long before a person's (it is a few pixels on
        // the screen). The weapon in hand fills a corner of the screen: it
        // counts as big as a person. A skin that cannot be made smaller (its
        // textures would no longer fit its atlas: a model of many heads) is
        // kept as it is, and the others go on being halved -- it is never
        // left with no skin at all.
        std::vector<std::string> skinsAtFloor;
        // Those seen close where the player is kept (modelsNearHeld) are
        // made smaller last: only once no other skin can be.
        std::vector<bool> seenClose(models.size(), false);
        {
            const std::vector<std::string> close = modelsNearHeld(entities, held);
            for (std::size_t m = 0; m < models.size(); ++m)
                seenClose[m] = std::find(close.begin(), close.end(), needs[needOf[m]].file) != close.end();
            result.heldSkins = static_cast<int>(std::count(seenClose.begin(), seenClose.end(), true));
        }
        auto fitSkins = [&](int budget)
        {
            models = fullModels;
            skinOf = fullSkinOf;
            skinsAtFloor.clear();
            modelTexels = residentTexels();
            std::vector<bool> floor(models.size(), false);
            constexpr std::int64_t kPersonSize = 72, kLeastSize = 8;
            while (modelTexels > budget)
            {
                std::size_t largest = models.size();
                std::int64_t densest = 0;
                const std::size_t inHand = largestHeld();
                for (int pass = 0; pass < 2 && largest == models.size(); ++pass)
                {
                    for (std::size_t m = 0; m < models.size(); ++m)
                    {
                        // (Making a weapon's smaller that is not the largest gives nothing back.)
                        if (floor[m] || (heldModel(m) && m != inHand) || seenClose[m] != (pass == 1))
                            continue;
                        const int texels = residentOf(m);
                        if (models[m].atlas.width * models[m].atlas.height <= 64 * 64)
                            continue;
                        const std::int64_t size =
                            heldModel(m) ? kPersonSize : std::max<std::int64_t>(models[m].size, kLeastSize);
                        const std::int64_t density = static_cast<std::int64_t>(texels) * 4096 / (size * size);
                        if (density > densest)
                        {
                            densest = density;
                            largest = m;
                        }
                    }
                }
                if (largest == models.size())
                    break; // nothing left to take from
                const int most = models[largest].atlas.width * models[largest].atlas.height;
                // (A skin laid out for the map steps down through the sizes
                // between too: 256 x 192 before 256 x 128.)
                int next = most / 2;
                if (models[largest].skinTag != 0)
                {
                    next = 0;
                    for (const std::pair<int, int> &size : modelAtlasSizes(true))
                    {
                        if (size.first * size.second < most)
                            next = size.first * size.second;
                    }
                }
                ModelOut smaller;
                if (next == 0 || !cookOne(needs[needOf[largest]], next, smaller, true))
                {
                    skinOf[largest] = 0;
                    floor[largest] = true;
                    continue;
                }
                const int texels = smaller.atlas.width * smaller.atlas.height;
                if (texels == 0 || texels >= most)
                {
                    floor[largest] = true;
                    skinsAtFloor.push_back(needs[needOf[largest]].name);
                    continue;
                }
                models[largest] = std::move(smaller);
                modelTexels = residentTexels();
            }
        };
        // The marks' sheet (HlUi.hpp): the game's pictures a fight leaves
        // here, the game's its infodecals name, then its own while there is
        // room. Past 256x64, what it takes more comes off the '{' textures'
        // and the sprites' share of bank D (and, for a console sent the
        // map, off what it has in all).
        MarkSheet markSheet;
        {
            bool glass = false;
            std::vector<std::uint8_t> gameUsed;
            std::vector<std::string> own;
            std::vector<int> ownSizes;
            for (const Entity &entity : entities)
            {
                const std::string cls(entity.className());
                if (cls == "infodecal")
                {
                    std::string picture(entity.value("texture"));
                    for (char &c : picture)
                        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                    int fallback = 0, size = 0;
                    bool game = false;
                    for (int n = 0; n < hldata::kDecalCount && !game; ++n)
                    {
                        if (picture == hldata::kDecalNames[n])
                        {
                            game = true;
                            if (std::find(gameUsed.begin(), gameUsed.end(), n) == gameUsed.end())
                                gameUsed.push_back(static_cast<std::uint8_t>(n));
                        }
                    }
                    if (!game && markOwn(picture, fallback, size) &&
                        std::find(own.begin(), own.end(), picture) == own.end())
                    {
                        own.push_back(picture);
                        ownSizes.push_back(size);
                    }
                }
                else if (cls == "func_breakable" || cls == "func_pushable")
                {
                    const long material = std::atol(std::string(entity.value("material")).c_str());
                    const long flags = std::atol(std::string(entity.value("spawnflags")).c_str());
                    glass = glass || (material == 0 && (cls == "func_breakable" || (flags & 128)));
                }
            }
            markSheet = planMarkSheet(glass, gameUsed, own, ownSizes);
        }
        const int markExtra = (markSheet.height - hldata::kDecalAtlasSize) * hldata::kDecalAtlasWidth;
        const int mapSkinTexels = airMap ? kSentMapSkinTexels : kMapSkinTexels;
        const int alphaBudget = (airMap ? kSentAlphaTexelBudget : kAlphaTexelBudget) - markExtra;
        const int spriteBudget = airMap ? kSentSpriteTexelBudget : kSpriteTexelBudget;
        const int passBudget =
            airMap ? kGuestTexelBudget - markExtra : tight ? kDecayTexelBudget : kSinglePassTexelBudget;
        result.markSheetHeight = markSheet.height;
        result.markCells = markSheet.cellsUsed;
        result.markOwnWanted = markSheet.ownWanted;
        result.markOwnKept = markSheet.ownKept;
        fitSkins(mapSkinTexels);
        for (const ModelOut &out : models)
        {
            result.modelKb += static_cast<int>(out.bytes.size() / 1024);
            result.modelKbDsi += static_cast<int>((out.bytesDsi.empty() ? out.bytes : out.bytesDsi).size() / 1024);
            result.modelTriangles += out.triangles;
            result.modelTrianglesFar += out.far;
            result.modelTrianglesFull += out.fullTriangles;
        }
        result.models = static_cast<int>(models.size());
        result.modelTexelKb = modelTexels / 1024;

        const int skyPlain = tight && !skyName.empty() ? plainSkySides(skyFolder(options_, skyName), skyName) : 0;
        int skyOnlyTexels = 0, skyColours = 0;
        for (int side = 0; side < 6 && !skyName.empty(); ++side)
        {
            const bool plain = ((skyPlain >> side) & 1) != 0;
            skyOnlyTexels += plain ? kSkyPlainSize * kSkyPlainSize : kSkySize * kSkySize;
            skyColours += plain ? kSkyPlainSize : 256;
        }
        StreamOptions streamOptions;
        // (What a DSi has finer, of this game's maps.)
        const std::vector<std::string> sharp = sharpTextures(options_.game);
        const std::vector<std::string> dsiSharp = sharpTextures(options_.game, true);
        streamOptions.sharp = &sharp;
        streamOptions.dsiSharp = &dsiSharp;
        streamOptions.enabled = options_.streamTextures;
        streamOptions.coloursByRound = tight;
        const TextureNeeds textureWants = textureNeeds(bsp, brushes, findHiddenTextures(bsp, wads));
        // What each leaf sees all round, the streamed textures' sizes are
        // planned by (planTextures): what one place asks for, not all its
        // PVS lists, which an open map's is many times.
        std::vector<std::vector<int>> seenRound;
        if (streamOptions.enabled)
        {
            std::vector<SeenBrush> seenBrushes;
            for (const BrushInfo &brush : brushes)
            {
                if (!brush.drawn())
                    continue;
                SeenBrush seen;
                seen.model = brush.model;
                for (int a = 0; a < 3; ++a)
                    seen.origin[a] = brush.origin[a];
                seenBrushes.push_back(seen);
            }
            seenRound = seenAllRound(bsp, seenBrushes);
            // (Given up part way if stopped: not to be used.)
            if (stopped())
                return result;
            streamOptions.seenRound = &seenRound;
        }
        // (... and a palette for a weapon loaded when it is taken up.)
        // The colours each model's skin is made with: fewer on a map whose
        // textures have no room otherwise (one crowded with models).
        int skinColours = kModelSkinColours;
        int colourBudget = 0;
        // (Decay's smallest, as they are kept in video memory -- clips, what
        // breaks comes apart into: a few pixels on the screen, half as many
        // colours or fewer. There are up to thirty of them on a map.)
        auto coloursOf = [&](int texels, int colours)
        { return tight && texels <= kDecaySmallSkinTexels ? std::min(colours, kDecaySmallSkinColours) : colours; };
        auto setSkinColours = [&](int colours)
        {
            skinColours = colours;
            int spared = 0;
            for (std::size_t m = 0; m < models.size(); ++m)
                spared += colours - coloursOf(residentOf(m), colours);
            // (Two palettes more for the finer skins read in: fullReserve.)
            colourBudget = kPaletteColourBudget - skyColours -
                           static_cast<int>(models.size() + (lazyNeeds.empty() ? 0 : hldata::kLazyResident) +
                                            (fullReserve() != 0 ? 2 : 0)) *
                               colours +
                           spared - spareSkins() * kSpareSkinColours -
                           kSpriteColourBudget;
        };
        setSkinColours(kModelSkinColours);
        // Plan maps to use 3 texture banks, with few exceptions
        int skyExtraTexels = 0; // what the sky is asked to take more (below)
        // What the skins take of the banks the budget is of (kDecayTexelBudget).
        auto countedSkins = [&]()
        {
            int texels = modelTexels;
            const std::size_t inHand = largestHeld();
            for (std::size_t m = 0; tight && m < models.size(); ++m)
            {
                if (models[m].indexed.width != 0)
                    texels -= residentOf(m);
                else if (m == inHand)
                    texels += residentOf(m);
            }
            return texels;
        };
        auto planFor = [&](int worldBudget)
        {
            StreamOptions options = streamOptions;
            return planTextures(bsp, textureWants,
                                worldBudget - skyOnlyTexels - skyExtraTexels - countedSkins() - fullReserve(), colourBudget,
                                alphaBudget - spriteBudget, options);
        };
        TexturePlan plan = planFor(streamOptions.enabled ? passBudget : kWorldTexelBudget);
        // Out of palette room even at the smallest sizes: the skins give up
        // colours, half at a time, until the textures fit.
        for (int colours = kModelSkinColours / 2; !plan.fits && colours >= kModelSkinColours / 4; colours /= 2)
        {
            setSkinColours(colours);
            const TexturePlan fewer = planFor(streamOptions.enabled ? passBudget : kWorldTexelBudget);
            if (fewer.fits)
            {
                plan = fewer;
                result.warnings.push_back("its models' skins have " + std::to_string(colours) +
                                          " colours, for its textures to fit");
            }
        }
        if (!plan.fits)
            setSkinColours(kModelSkinColours);
        // (Decay: nor do the skins keep all of theirs where the walls have
        // to go with fewer for it.)
        if (tight && plan.fits && skinColours == kModelSkinColours && plan.texelsPerColour > 16)
        {
            setSkinColours(kModelSkinColours / 2);
            const TexturePlan fewer = planFor(streamOptions.enabled ? passBudget : kWorldTexelBudget);
            if (fewer.fits && fewer.texelsPerColour < plan.texelsPerColour)
                plan = fewer;
            else
                setSkinColours(kModelSkinColours);
        }
        // With streaming, what the worst view leaves of the room for the
        // streamed textures goes to the skins: larger ones, as long as the
        // textures are no smaller for it. (The worst PVS's view: what
        // streaming keeps in reach as the player moves about is not given
        // away.)
        if (streamOptions.enabled && plan.streamedTextures != 0 && plan.fits)
        {
            const int spare = plan.regionTexels - plan.pvsWorstViewTexels - kSkinSpareMargin;
            int extra = spare < kMaxExtraSkinTexels ? spare : kMaxExtraSkinTexels;
            for (int attempt = 0; attempt < 3 && extra >= kMinExtraSkinTexels; ++attempt, extra /= 2)
            {
                fitSkins(mapSkinTexels + extra);
                if (tight)
                    setSkinColours(skinColours);
                const TexturePlan larger = planFor(passBudget);
                if (larger.fits && larger.pvsWorstViewTexels >= plan.pvsWorstViewTexels && larger.shrunk <= plan.shrunk)
                {
                    plan = larger;
                    break;
                }
                fitSkins(mapSkinTexels);
                if (tight)
                    setSkinColours(skinColours);
            }
        }
        // A DSi's sky twice as fine round the horizon (kSkyFinerSides), as
        // its finer textures are: only where the room it takes for the
        // whole map leaves every texture, finer copy and skin as planned --
        // the plan made again with it taken is the same plan. (A DS, and a
        // console sent the map, have the sky as it was: Pack.)
        bool skyFiner = false;
        if (!skyName.empty() && skyPlain == 0 && options_.textures && plan.fits)
        {
            constexpr int kSkyFinerTexels = hldata::kSkyFinerSides * 3 * kSkySize * kSkySize;
            skyExtraTexels = kSkyFinerTexels;
            const TexturePlan withSky = planFor(streamOptions.enabled ? passBudget : kWorldTexelBudget);
            skyExtraTexels = 0;
            auto same = [](const std::vector<TextureSize> &a, const std::vector<TextureSize> &b)
            {
                return std::equal(a.begin(), a.end(), b.begin(), b.end(), [](const TextureSize &x, const TextureSize &y)
                                  { return x.width == y.width && x.height == y.height; });
            };
            skyFiner = withSky.fits && same(withSky.sizes, plan.sizes) && same(withSky.alphaSizes, plan.alphaSizes) &&
                       same(withSky.lightSizes, plan.lightSizes) && same(withSky.finerSizes, plan.finerSizes);
            result.skyFiner = skyFiner;
            // (What that leaves the streamed textures of one view, in 4x4
            // bytes: a quarter of a byte a texel.)
            if (skyFiner && plan.streamedTextures != 0)
                result.skyRoomKb = (withSky.regionTexels - withSky.worstViewTexels) / 4 / 1024;
        }
        // (No pictures made, no finer copy of any: the level says none, as
        // its archive, which keeps only what it has, does.)
        if (!options_.textures)
            plan.finerSizes.clear();
        result.modelTexelKb = modelTexels / 1024;
        // Chrome: the models that have it, and what its pictures take of
        // their skins (of those in video memory: not a weapon kept apart).
        for (const ModelOut &model : models)
        {
            if (model.chromeBatches == 0)
                continue;
            ++result.chromeModels;
            result.chromeBatches += model.chromeBatches;
            if (!model.lazy)
                result.chromeTexels += model.chromeTexels;
        }
        // A skin kept larger than its share because its textures fit no
        // smaller atlas: said, with what the skins came to.
        for (const std::string &name : skinsAtFloor)
            result.warnings.push_back("model '" + name + "': its skin cannot be made smaller (skins " +
                                      std::to_string(modelTexels / 1024) + "K texels of " +
                                      std::to_string(mapSkinTexels / 1024) + "K)");
        TexturePlan guestPlan;
        if (airMap)
        {
            const std::size_t held = largestHeld();
            const int heldTexels =
                held < models.size() ? models[held].atlas.width * models[held].atlas.height : 0;
            const int guestModels = modelTexels - heldTexels + 2 * hldata::kLazySkinTexels +
                                    (hldata::kLazyResident - 1) * hldata::kLazyPieceSkinTexels;
            guestPlan = guestTexturePlan(bsp, plan,
                                         kGuestTexelBudget - kGuestVramMargin - skyOnlyTexels - guestModels);
            result.guestTexelKb = guestPlan.texels / 1024;
            result.guestShrunk = guestPlan.shrunk;
            if (!guestPlan.fits)
                result.warnings.push_back("textures do not fit a console sent the map, even at their smallest");
        }
        auto reportPlan = [&]()
        {
            if (!plan.fits && std::find(result.warnings.begin(),
                    result.warnings.end(), "textures do not fit even at smallest resolution") == result.warnings.end())
            {
                result.warnings.push_back("textures do not fit even at smallest resolution");
            }
            result.texturesUsed = plan.usedTextures;
            result.texelKb = plan.texels / 1024;
            result.alphaTexelKb = plan.alphaTexels / 1024;
            result.streamedTextures = result.streamWorstViewKb = result.streamRegionKb = 0;
            result.streamResidentKb = result.streamTotalKb = 0;
            if (plan.streamedTextures != 0)
            {
                long total = 0;
                for (std::size_t t = 0; t < plan.streamed.size(); ++t)
                {
                    if (plan.streamed[t])
                        total += static_cast<long>(plan.sizes[t].width) * plan.sizes[t].height;
                }
                result.streamedTextures = plan.streamedTextures;
                result.streamWorstViewKb = plan.worstViewTexels / 1024;
                result.streamPvsViewKb = plan.pvsWorstViewTexels / 1024;
                result.streamRegionKb = plan.regionTexels / 1024;
                result.streamResidentKb = plan.residentTexels / 1024;
                result.streamTotalKb = static_cast<int>(total / 1024);
            }
        };
        reportPlan();
        if (plan.streamedTextures != 0)
        {
            TextureReport &told = result.textures;
            told.made = true;
            auto viewOf = [&](const std::vector<std::vector<int>> &views, TextureReport::View &view)
            {
                for (std::size_t l = 1; l < views.size(); ++l)
                {
                    long whole = 0, planned = 0, colours = 0;
                    for (const int t : views[l])
                    {
                        whole += static_cast<long>(plan.wholeSizes[t].width) * plan.wholeSizes[t].height;
                        planned += static_cast<long>(plan.sizes[t].width) * plan.sizes[t].height;
                        colours += plan.paletteColours[t];
                    }
                    view.planned = std::max(view.planned, planned);
                    view.colours = std::max(view.colours, colours);
                    if (whole <= view.whole)
                        continue;
                    view.whole = whole;
                    view.leaf = static_cast<int>(l);
                    view.textures = static_cast<int>(views[l].size());
                    for (int a = 0; l < bsp.leaves.size() && a < 3; ++a)
                        view.at[a] = (bsp.leaves[l].mins[a] + bsp.leaves[l].maxs[a]) / 2;
                }
            };
            viewOf(plan.sizedViews, told.round);
            viewOf(plan.pvsViews, told.pvs);
            told.pool = passBudget;
            told.sky = skyOnlyTexels;
            told.finerSkins = fullReserve();
            told.resident = plan.residentTexels;
            told.region = plan.regionTexels;
            const std::size_t inHand = largestHeld();
            for (std::size_t m = 0; m < models.size(); ++m)
            {
                const int spare = models[m].spare.width * models[m].spare.height;
                told.spareSkins += spare;
                if (heldModel(m) && m != inHand)
                    continue;
                if (!tight || models[m].indexed.width == 0)
                    (m == inHand ? told.heldSkin : told.skins) += residentOf(m) * (tight && m == inHand ? 2 : 1);
                told.models.push_back({models[m].name, models[m].atlas.width, models[m].atlas.height, halvable(m) ? 1 : 0,
                                       coloursOf(residentOf(m), skinColours), residentOf(m) + spare});
            }
            int measured = 0;
            long colours = 0;
            for (std::size_t t = 0; t < plan.sizes.size(); ++t)
            {
                if (plan.sizes[t].width == 0)
                    continue;
                ++measured;
                colours += plan.paletteColours[t];
                if (!plan.streamed[t])
                {
                    told.residentColours += plan.paletteColours[t];
                    continue;
                }
                ++told.halved[std::min(plan.halvings[t], 3)];
                told.wholeTexels += static_cast<long>(plan.wholeSizes[t].width) * plan.wholeSizes[t].height;
                told.keptTexels += static_cast<long>(plan.sizes[t].width) * plan.sizes[t].height;
                if (t < plan.finerSizes.size() && plan.finerSizes[t].width != 0)
                    told.finer.push_back(bsp.textures[t].name);
            }
            for (const int t : plan.finerRefused)
                told.finerRefused.push_back(bsp.textures[t].name);
            told.residentColours += plan.alphaColours;
            told.coloursEach = measured != 0 ? static_cast<double>(colours) / measured : 0;
            told.colourBudget = plan.colourBudget;
            told.coloursUsed = plan.colours;
            told.skinColours = skinColours;
            told.skinPalettes = static_cast<int>(models.size()) + (lazyNeeds.empty() ? 0 : hldata::kLazyResident) +
                                (fullReserve() != 0 ? 2 : 0);
            if (static_cast<std::size_t>(told.round.leaf) < plan.sizedViews.size())
            {
                for (const int t : plan.sizedViews[told.round.leaf])
                    told.viewed.push_back({bsp.textures[t].name, plan.sizes[t].width, plan.sizes[t].height, plan.halvings[t],
                                           plan.paletteColours[t], static_cast<long>(plan.sizes[t].width) * plan.sizes[t].height});
            }
            for (std::vector<TextureReport::Item> *list : {&told.viewed, &told.models})
                std::stable_sort(list->begin(), list->end(), [](const TextureReport::Item &a, const TextureReport::Item &b)
                                 { return a.texels > b.texels; });
        }

        // The average colour of a texture, by its name.
        std::map<std::string, std::uint16_t> averages;
        const auto averageOf = [&](const std::string &name) -> std::uint16_t
        {
            const auto known = averages.find(name);
            if (known != averages.end())
                return known->second;
            IndexedImage image;
            std::string ignored;
            bool have = false;
            for (const BspTexture &t : bsp.textures)
            {
                if (t.embedded && t.name == name && t.pixels.size() == static_cast<std::size_t>(t.width) * t.height &&
                    t.palette.size() >= 768)
                {
                    image.width = t.width;
                    image.height = t.height;
                    image.pixels = t.pixels;
                    image.palette = t.palette;
                    have = true;
                    break;
                }
            }
            have = have || wads.read(name, image, ignored);
            std::uint16_t average = 0x7FFF;
            if (have && !image.pixels.empty() && image.palette.size() >= 768)
            {
                const bool key = !name.empty() && name[0] == '{';
                std::uint64_t sum[3] = {0, 0, 0}, count = 0;
                for (const std::uint8_t index : image.pixels)
                {
                    if (key && index == 255)
                        continue; // the colour that is a hole
                    for (int c = 0; c < 3; ++c)
                        sum[c] += image.palette[index * 3 + c];
                    ++count;
                }
                if (count != 0)
                {
                    auto five = [&](int c) { return static_cast<std::uint16_t>((sum[c] / count) >> 3); };
                    average = static_cast<std::uint16_t>(five(0) | (five(1) << 5) | (five(2) << 10));
                }
            }
            return averages[name] = average;
        };

        CookOptions cookOptions;
        cookOptions.lightScale = options_.lightScale;
        cookOptions.lightPower = options_.lightPower;
        cookOptions.guardedMerges = options_.guardedMerges;
        cookOptions.groupByLeaf = options_.groupByLeaf;
        cookOptions.heavyMap = isHeavyMap(result.name);
        cookOptions.farCells.average = averageOf;
        cookOptions.skyName = skyName;
        cookOptions.skyFiner = skyFiner;
        cookOptions.skyPlain = skyPlain;
        cookOptions.guestPlan = airMap && guestPlan.shrunk != 0 ? &guestPlan : nullptr;
        for (const auto &model : models)
        {
            cookOptions.models.push_back(model.name);
            cookOptions.modelReach.push_back(model.reach);
        }
        // The weapons the map has not, cooked as any model is -- but staged
        // apart (wpn/), for the common archive: the same file whichever map
        // cooks it. Not in what the map's memory is reckoned at.
        for (const ModelNeed &need : lazyNeeds)
        {
            ModelOut out;
            if (!cookOne(need, need.name.rfind("v_", 0) == 0 ? hldata::kLazySkinTexels : hldata::kLazyPieceSkinTexels, out,
                         true, need.held ? kGuestLean : ModelLean()))
                continue;
            out.lazy = true;
            cookOptions.lazyModels.push_back(out.name);
            for (const std::string &sound : out.eventSounds)
            {
                if (std::find(cookOptions.lazyModelSounds.begin(), cookOptions.lazyModelSounds.end(), sound) ==
                    cookOptions.lazyModelSounds.end())
                    cookOptions.lazyModelSounds.push_back(sound);
            }
            models.push_back(std::move(out));
        }
        // The guest's weapons (above), where a game between consoles is
        // played on the map: written apart, not the map's.
        std::vector<ModelOut> guestModels;
        bool multiplayer = false;
        for (const Entity &entity : entities)
            multiplayer = multiplayer || entity.className() == "info_player_deathmatch";
        for (const ModelNeed &need : airMap ? guestWeapons : std::vector<ModelNeed>())
        {
            ModelOut out;
            if (cookOne(need, hldata::kLazySkinTexels, out, true, kGuestLean))
                guestModels.push_back(std::move(out));
        }
        // ... and the others in the game as it sees them: the player model,
        // its skin in 256 colours, each player's laid over it by its palette.
        for (const ModelNeed &need : needs)
        {
            ModelOut out;
            ModelOut fine;
            if (multiplayer && need.name == kPlayerModelName && cookOne(need, hldata::kFinePlayerSkinTexels, fine, true))
            {
                fine.finer = true;
                guestModels.push_back(std::move(fine));
            }
            if (multiplayer && need.name == kPlayerModelName && cookOne(need, 128 * 128, out, true))
                guestModels.push_back(std::move(out));
        }
        cookOptions.viewModel = kViewModelName;
        // (What the models sound like as they move: the level has to know
        // where each of those sounds is.)
        for (const ModelOut &model : models)
        {
            for (const std::string &sound : model.eventSounds)
            {
                if (!model.lazy && std::find(cookOptions.modelSounds.begin(), cookOptions.modelSounds.end(), sound) ==
                    cookOptions.modelSounds.end())
                    cookOptions.modelSounds.push_back(sound);
            }
        }
        // What the game's textures are made of, for the sound of a step.
        MaterialBook materials;
        {
            std::vector<std::uint8_t> text;
            std::string ignored;
            const fs::path file = findGameFile(options_, "sound/materials.txt");
            if (!file.empty() && readFile(file, text, ignored))
                materials = parseMaterials(std::string(text.begin(), text.end()));
        }
        cookOptions.materials = &materials;
        // The game's own graph of the map's nodes, where it came with one.
        NodGraph nodGraph;
        {
            std::vector<std::uint8_t> bytes;
            std::string ignored;
            const fs::path file = findNoCase(options_.gameDir, "maps/graphs/" + result.name + ".nod");
            if (!file.empty() && readFile(file, bytes, ignored) && parseNodGraph(bytes, nodGraph, ignored))
                cookOptions.nodGraph = &nodGraph;
        }
        // What the map's people say is looked up in the game's own list.
        SentenceBook book;
        {
            std::vector<std::uint8_t> text;
            std::string ignored;
            const fs::path file = findGameFile(options_, "sound/sentences.txt");
            if (!file.empty() && readFile(file, text, ignored))
                book = parseSentences(std::string(text.begin(), text.end()));
        }
        cookOptions.sentences = &book;
        // ... and what it writes on the screen, in its titles.txt.
        TitlesBook titles;
        {
            std::vector<std::uint8_t> text;
            std::string ignored;
            const fs::path file = findGameFile(options_, "titles.txt");
            if (!file.empty() && readFile(file, text, ignored))
                titles = parseTitles(toCp1252(std::string(text.begin(), text.end())));
        }
        cookOptions.titles = &titles;
        // The map's own decals are laid as the game lays them, by their
        // pictures' sizes (MarkPieces).
        WadFile decalPictures;
        {
            std::string ignored;
            const fs::path file = findGameFile(options_, "decals.wad");
            if (!file.empty() && decalPictures.open(file, ignored))
                cookOptions.decals = &decalPictures;
        }
        // The chapter this map is part of (asked of all the game's maps,
        // once: each chapter is named by the map that opens it).
        {
            static std::mutex scanLock;
            static std::filesystem::path scanned;
            static std::vector<std::pair<std::string, std::string>> titled;
            const std::lock_guard<std::mutex> lock(scanLock);
            if (scanned != options_.gameDir)
            {
                titled = chapterTitles(options_.gameDir, &titles);
                scanned = options_.gameDir;
            }
            cookOptions.chapter = chapterOf(lower(name), titled);
        }
        CookedLevel level;
        CookReport report;
        std::vector<std::uint8_t> bytes;
        if (!cookLevel(bsp, cookOptions, plan, level, report, result.error))
            return result;
        // Each of the people in a skin his model was cooked in: one left out
        // would leave the parts it paints otherwise undrawn (skinsCooked).
        for (const hldata::ActorRecord &actor : level.actors)
        {
            const std::uint32_t skin = (actor.item >> hldata::kActorSkinShift) & 0xFFu;
            if (actor.model >= models.size() || !keepsSkin(static_cast<hldata::ActorKind>(actor.kind)) ||
                skin >= 32 || ((skinsCooked(needs[needOf[actor.model]], options_.game) >> skin) & 1u))
                continue;
            result.error = "an actor in skin " + std::to_string(skin) + " of '" + models[actor.model].name +
                           "', which it was not cooked in";
            return result;
        }
        // Each skin laid out for the heads its actors were given: where the
        // prediction (ModelNeed::bodies) missed one, made again with theirs,
        // at the size the map's memory gave it -- with no more room for
        // spare heads than was kept.
        {
            std::map<std::string, std::vector<int>> made;
            for (const hldata::ActorRecord &actor : level.actors)
            {
                if (actor.model >= needOf.size())
                    continue;
                std::vector<int> &list = made[needs[needOf[actor.model]].file];
                if (std::find(list.begin(), list.end(), actor.body) == list.end())
                    list.push_back(actor.body);
            }
            for (std::size_t m = 0; m < models.size() && m < needOf.size(); ++m)
            {
                if (models[m].skinTag == 0)
                    continue;
                const ModelNeed &need = needs[needOf[m]];
                std::vector<int> exact = made[need.file], guess = need.bodies;
                std::sort(exact.begin(), exact.end());
                std::sort(guess.begin(), guess.end());
                if (exact == guess)
                    continue;
                ++result.headGuessesOff;
                cookedBodies[need.file] = exact;
                keptSize[need.file] = {models[m].atlas.width, models[m].atlas.height};
                ModelOut again;
                if (!cookOne(need, models[m].atlas.width * models[m].atlas.height, again, true) ||
                    again.atlas.width != models[m].atlas.width || again.atlas.height != models[m].atlas.height ||
                    again.spare.width * again.spare.height > models[m].spare.width * models[m].spare.height)
                    continue;
                again.lazy = models[m].lazy;
                again.finer = models[m].finer;
                models[m] = std::move(again);
            }
        }
        for (const ModelOut &model : models)
        {
            result.laidSkins += model.skinTag != 0 ? 1 : 0;
            result.spareSkins += model.spare.width != 0 ? 1 : 0;
            result.spareTexels += model.spare.width * model.spare.height;
        }
        // The map's own marks numbered as its sheet has them (by name: the
        // sheet was planned before the entities were cooked); one it has no
        // room for drawn as the nearest of the game's.
        for (hldata::LogicRecord &record : level.logic)
        {
            if (record.kind != static_cast<std::uint8_t>(hldata::LogicKind::Mark) ||
                record.extra[0] < hldata::kDecalMapFirst || record.extra[0] == hldata::kDecalSign)
                continue;
            const std::size_t own = record.extra[0] - hldata::kDecalMapFirst;
            if (own >= level.markNames.size())
                continue;
            std::uint32_t which = own < level.markFallbacks.size() ? level.markFallbacks[own] : hldata::kDecalShot;
            for (std::size_t c = 0; c < markSheet.cells.size(); ++c)
            {
                if (markSheet.cells[c].picture >= hldata::kDecalMapFirst && markSheet.names[c] == level.markNames[own])
                    which = markSheet.cells[c].picture;
            }
            record.extra[0] = which;
        }
        // A model only a monster with no name from next door wears: a
        // DSi's, until the sounds are known (below).
        for (hldata::ModelRef &ref : level.modelRefs)
        {
            if (hldata::modelRefLazy(ref) || hldata::modelRefDsiOnly(ref))
                continue;
            const bool only = std::any_of(visitorOnly.begin(), visitorOnly.end(),
                                          [&](const VisitorOnly &one) { return one.name == ref.name; });
            const std::size_t m = static_cast<std::size_t>(&ref - level.modelRefs.data());
            const bool worn = std::any_of(level.actors.begin(), level.actors.end(),
                                          [&](const hldata::ActorRecord &actor) { return actor.model == m; });
            if (only && !worn)
                ref.name[sizeof(ref.name) - 1] = hldata::kModelRefDsiOnly;
        }
        // (Blue Shift's and Opposing Force's own families: every map of each.)
        {
            const hldata::GameFamily own = hldata::kGameOwnFamily[options_.game];
            level.visitorFamilies = static_cast<std::uint8_t>(
                visitorFamilies | (own != hldata::kFamilyCore ? hldata::familyBit(own) : 0));
            // (What Half-Life's PlayStation 2 maps have of their own: those
            // with some of it. HlPs2.hpp.)
            const bool ps2s = options_.game == hldata::kGameHalfLife &&
                              std::any_of(level.logic.begin(), level.logic.end(), [](const hldata::LogicRecord &record)
                                          {
                                              const auto kind = static_cast<hldata::LogicKind>(record.kind);
                                              return kind == hldata::LogicKind::EyeScanner || kind == hldata::LogicKind::WarpBall ||
                                                     kind == hldata::LogicKind::TriggerRandom ||
                                                     kind == hldata::LogicKind::HitCounter ||
                                                     ((kind == hldata::LogicKind::HealthCharger ||
                                                       kind == hldata::LogicKind::SuitCharger) &&
                                                      record.brush == hldata::kNoBrush);
                                          });
            if (ps2s)
                level.visitorFamilies |= hldata::familyBit(hldata::kFamilyPs2);
        }

        // Store color such that it can be properly drawn
        // even if the texture is not loaded yet.
        {
            for (hldata::TextureRef &ref : level.textures)
                if ((ref.flags & hldata::kTextureSky) == 0)
                    ref.average = averageOf(ref.name);
        }

        // The liquids' fogs (LevelHeader::liquidFogs), from their textures'
        // palettes as the game's GL renderer takes them: entry 3 its
        // colour, entry 4's red how thick. The three that most leaves have
        // are kept; a leaf of another has the nearest of them.
        {
            std::map<std::string, std::uint32_t> fogOf;
            auto fogFor = [&](const std::string &name) -> std::uint32_t
            {
                const auto known = fogOf.find(name);
                if (known != fogOf.end())
                    return known->second;
                IndexedImage image;
                std::string ignored;
                bool have = false;
                for (const BspTexture &t : bsp.textures)
                    if (t.embedded && t.name == name && t.palette.size() >= 768)
                    {
                        image.palette = t.palette;
                        have = true;
                        break;
                    }
                have = have || wads.read(name, image, ignored);
                std::uint32_t fog = 0;
                if (have && image.palette.size() >= 768 && image.palette[12] != 0)
                {
                    const std::uint8_t *c = image.palette.data() + 9;
                    fog = hldata::kLiquidFogThere | static_cast<std::uint32_t>(image.palette[12]) << 16 |
                          static_cast<std::uint32_t>((c[0] >> 3) | (c[1] >> 3) << 5 | (c[2] >> 3) << 10);
                }
                fogOf[name] = fog;
                return fog;
            };
            std::map<std::uint32_t, int> uses;
            std::vector<std::uint32_t> leafFog(level.leaves.size(), 0);
            for (std::size_t leaf = 0; leaf < level.leaves.size() && leaf < level.leafLiquid.size(); ++leaf)
                if (!level.leafLiquid[leaf].empty())
                    if ((leafFog[leaf] = fogFor(level.leafLiquid[leaf])) != 0)
                        ++uses[leafFog[leaf]];
            std::vector<std::pair<int, std::uint32_t>> ranked;
            for (const auto &[fog, count] : uses)
                ranked.emplace_back(-count, fog);
            std::sort(ranked.begin(), ranked.end());
            const int kept = std::min<int>(static_cast<int>(ranked.size()), hldata::kLiquidFogs);
            for (int k = 0; k < kept; ++k)
                level.liquidFogs[k] = ranked[k].second;
            auto distance = [](std::uint32_t a, std::uint32_t b)
            {
                int d = 0;
                for (int shift : {0, 5, 10})
                {
                    const int e = static_cast<int>((a >> shift) & 31) - static_cast<int>((b >> shift) & 31);
                    d += e * e * 64;
                }
                const int e = hldata::liquidFogDensity(a) - hldata::liquidFogDensity(b);
                return d + e * e;
            };
            for (std::size_t leaf = 0; leaf < leafFog.size(); ++leaf)
            {
                if (leafFog[leaf] == 0)
                    continue;
                int best = 0;
                for (int k = 1; k < kept; ++k)
                    if (distance(leafFog[leaf], level.liquidFogs[k]) < distance(leafFog[leaf], level.liquidFogs[best]))
                        best = k;
                level.leaves[leaf].flags = static_cast<std::uint8_t>(
                    (level.leaves[leaf].flags & ~hldata::kLeafFogMask) | (best + 1) << hldata::kLeafFogShift);
            }
        }

        // What a DS has room for (HlDsRoom.hpp): its heap holds the level
        // and the models whole. Short of room for the sounds, a DS gives up
        // what it can, a step at a time, the least seen first: one level of
        // detail, then a little looser animation; then the visibility read
        // from the card a row at a time, the lights that change left as they
        // are, the geometry read from the card a page at a time (HlDsCut.hpp);
        // then looser animation still. A DSi has the full models beside them,
        // and the level whole. The sounds then have what is left.
        hldata::DsMapCost dsCost;
        std::vector<std::uint8_t> dsTrial;
        hldata::LevelView dsView;
        std::size_t dsLevelWhole = 0;
        {
            std::string ignored;
            if (writeLevel(level, dsTrial, ignored) &&
                dsView.open(dsTrial.data(), static_cast<std::uint32_t>(dsTrial.size())) == hldata::LevelError::Ok)
                dsLevelWhole = dsTrial.size();
            // (With the places kept for those who come along, and room
            // for their minds.)
            const bool opened = dsLevelWhole != 0;
            dsCost.actors = static_cast<std::uint32_t>(level.actors.size()) +
                            static_cast<std::uint32_t>(opened ? hldata::spareActorsOf(dsView) : hldata::kMaxVisitors);
            dsCost.spareMinds = static_cast<std::uint32_t>(opened ? hldata::spareMindsOf(dsView) : hldata::kMaxVisitors);
            dsCost.logicRecords = static_cast<std::uint32_t>(level.logic.size());
            // (The sizes of its boxes, each with its hulls' planes: as
            // logicBoxSizes counts them, by their bounds.)
            {
                std::set<std::array<int, 3>> sizes;
                for (const hldata::LogicRecord &record : level.logic)
                {
                    if (record.kind != static_cast<std::uint8_t>(hldata::LogicKind::Pushable) ||
                        record.brush >= level.brushes.size())
                        continue;
                    const hldata::Brush &brush = level.brushes[record.brush];
                    sizes.insert({brush.maxs[0] - brush.mins[0], brush.maxs[1] - brush.mins[1],
                                  brush.maxs[2] - brush.mins[2]});
                }
                dsCost.boxSizes = static_cast<std::uint32_t>(sizes.size());
            }
            // (The game's families it needs: its actors', its visitors', and
            // the match's rules on a map a match is played on.)
            dsCost.families = static_cast<std::uint8_t>(
                (hldata::familiesOfActors(level.actors) | level.visitorFamilies) & ~hldata::kLevelFamiliesKnown);
            for (const Entity &entity : entities)
            {
                if (entity.className() == "info_player_deathmatch")
                    dsCost.families |= hldata::familyBit(hldata::kFamilyNet);
            }
        }
        hldata::DsCutHeader dsCut{};
        DsGxPages dsPages;
        // The level as a DS keeps it, with what it reads from the card instead.
        auto dsLevelBytes = [&]()
        {
            std::size_t bytes = dsLevelWhole;
            if ((dsCut.flags & hldata::kDsCutVis) != 0)
                bytes = bytes - level.vis.size() + (level.leaves.size() + 7) / 8 + 16;
            if ((dsCut.flags & hldata::kDsCutLightPatch) != 0)
                bytes -= level.lightPatches.size() * sizeof(hldata::LightPatch);
            if ((dsCut.flags & hldata::kDsCutGx) != 0)
                bytes = bytes - level.gxStream.size() * 4 + static_cast<std::size_t>(dsPages.slotCount) * dsPages.slotWords * 4 +
                        dsPages.starts.size() * 4 + static_cast<std::size_t>(dsPages.slotCount) * 8;
            dsCost.level = bytes;
        };
        dsLevelBytes();
        // (A model a DS loads: not a weapon the map has not, nor one only a DSi's actors wear.)
        auto dsLoads = [&](const ModelOut &model)
        {
            if (model.lazy)
                return false;
            for (const hldata::ModelRef &ref : level.modelRefs)
            {
                if (model.name == ref.name)
                    return !hldata::modelRefLazy(ref) && !hldata::modelRefDsiOnly(ref);
            }
            return false;
        };
        // (Keys apart, HlModel.hpp: a DS reads a clip's from the card as it is
        // played, into a cache the size of HlDsRoom.hpp's dsKeyCacheBytes.)
        bool dsKeysApart = false;
        auto dsModelBytes = [&]()
        {
            std::size_t bytes = 0, skins = 0;
            std::size_t allKeys = 0, largestClip = 0, keyClips = 0, keyModels = 0;
            for (std::size_t m = 0; m < models.size(); ++m)
            {
                if (!dsLoads(models[m]))
                    continue;
                bytes += models[m].bytes.size();
                std::size_t all = 0, largest = 0, clips = 0;
                if (dsKeysApart && modelKeyBytes(models[m].bytes, all, largest, clips) && all != 0)
                {
                    bytes -= (all + 3) & ~std::size_t(3);
                    allKeys += all;
                    largestClip = std::max(largestClip, largest);
                    keyClips += clips;
                    ++keyModels;
                }
                // (A weapon's skin is in main memory until it is taken up:
                // 4x4 blocks, 6 bytes a 16 texels, and its palette.)
                if (heldModel(m))
                    skins += static_cast<std::size_t>(models[m].atlas.width) * models[m].atlas.height * 3 / 8 +
                             static_cast<std::size_t>(skinColours) * 2;
            }
            if (keyModels != 0)
                bytes += hldata::dsKeyCacheBytes(largestClip, allKeys) + keyClips * hldata::kDsKeyClipBytes +
                         keyModels * hldata::kDsKeyModelBytes;
            dsCost.models = bytes;
            dsCost.heldSkins = skins;
            result.dsKeyCacheKb = keyModels != 0 ? static_cast<int>(hldata::dsKeyCacheBytes(largestClip, allKeys) / 1024) : 0;
        };
        dsModelBytes();
        static constexpr ModelLean kDsLean[] = {{true, 0.75, 0.25}, {true, 1.5, 0.5}, {true, 3.0, 1.0}, {true, 6.0, 2.0}};
        auto leanModels = [&](int step)
        {
            for (std::size_t m = 0; m < models.size(); ++m)
            {
                if (!dsLoads(models[m]) || skinOf[m] == 0)
                    continue;
                // (At the skin size it has now: fitSkins may have made it
                // smaller than it was first asked for, and the lighter file
                // must name the same skin.)
                const int texels = models[m].atlas.width * models[m].atlas.height;
                ModelOut lean;
                if (!cookOne(needs[needOf[m]], texels != 0 ? texels : skinOf[m], lean, true, kDsLean[step - 1]) ||
                    lean.atlas.width != models[m].atlas.width || lean.atlas.height != models[m].atlas.height ||
                    lean.bytes.size() >= models[m].bytes.size())
                    continue;
                // (A DSi's file is the model as it was, if it had none of its own.)
                if (models[m].bytesDsi.empty())
                    models[m].bytesDsi = std::move(models[m].bytes);
                models[m].bytes = std::move(lean.bytes);
            }
            dsModelBytes();
            result.dsLeanStep = step;
        };
        // The weapons' skins a DS keeps in main memory (until one is taken
        // up): smaller, 128 x 128 at most; a DSi's file names the full one.
        auto smallerWeaponSkins = [&]()
        {
            constexpr int kDsWeaponSkinTexels = 128 * 128;
            const ModelLean lean = result.dsLeanStep != 0 ? kDsLean[result.dsLeanStep - 1] : ModelLean();
            for (std::size_t m = 0; m < models.size(); ++m)
            {
                if (!dsLoads(models[m]) || !heldModel(m) || models[m].name == "v_tripmine" ||
                    models[m].atlas.width * models[m].atlas.height <= kDsWeaponSkinTexels)
                    continue;
                ModelOut small;
                if (!cookOne(needs[needOf[m]], kDsWeaponSkinTexels, small, true, lean) ||
                    small.atlas.width * small.atlas.height >= models[m].atlas.width * models[m].atlas.height)
                    continue;
                if (models[m].bytesDsi.empty())
                    models[m].bytesDsi = std::move(models[m].bytes);
                models[m].atlasDsi = std::move(models[m].atlas);
                models[m].atlas = std::move(small.atlas);
                models[m].bytes = std::move(small.bytes);
            }
            dsModelBytes();
            result.dsWeaponSkins = true;
        };
        enum class DsStep { Lean1, Lean2, Vis, Lights, WeaponSkins, Pages, Keys, Lean3, Lean4 };
        constexpr DsStep kDsSteps[] = {DsStep::Lean1, DsStep::Lean2, DsStep::Vis,   DsStep::Lights, DsStep::WeaponSkins,
                                       DsStep::Pages, DsStep::Keys,  DsStep::Lean3, DsStep::Lean4};
        for (const DsStep step : kDsSteps)
        {
            if (dsLevelWhole == 0 || hldata::dsSoundRoom(dsCost) >= kDsSoundFloor)
                break;
            switch (step)
            {
            case DsStep::Lean1: leanModels(1); break;
            case DsStep::Lean2: leanModels(2); break;
            case DsStep::Lean3: leanModels(3); break;
            case DsStep::Lean4: leanModels(4); break;
            case DsStep::Vis:
                if (!level.vis.empty())
                    dsCut.flags |= hldata::kDsCutVis;
                break;
            case DsStep::WeaponSkins: smallerWeaponSkins(); break;
            case DsStep::Keys:
                // The models' animation keys read from the card as they are
                // played, not kept: the packer leaves them out of a DS's file
                // (kDsCutKeys). A DSi reads its own file, whole: the model as
                // it is, where it had none of its own.
                dsKeysApart = true;
                dsCut.flags |= hldata::kDsCutKeys;
                for (ModelOut &model : models)
                {
                    if (dsLoads(model) && model.bytesDsi.empty())
                        model.bytesDsi = model.bytes;
                }
                dsModelBytes();
                break;
            case DsStep::Lights:
                if (!level.lightPatches.empty())
                    dsCut.flags |= hldata::kDsCutLightPatch;
                break;
            case DsStep::Pages:
            {
                // The stream laid out leaf by leaf first, the brush entities'
                // together after: what a view needs on few pages. (The same
                // words, in another order: a DSi draws the same.)
                const std::vector<std::uint32_t> order = dsGxOrder(dsView);
                if (!order.empty())
                {
                    std::vector<std::uint32_t> stream;
                    stream.reserve(level.gxStream.size());
                    std::vector<std::uint32_t> moved(level.surfaces.size());
                    for (const std::uint32_t s : order)
                    {
                        moved[s] = static_cast<std::uint32_t>(stream.size());
                        const hldata::Surface &surface = level.surfaces[s];
                        stream.insert(stream.end(), level.gxStream.begin() + surface.gxOfs,
                                      level.gxStream.begin() + surface.gxOfs + surface.gxWords);
                    }
                    // (A patch says a word of the stream: the same word, where it now is.)
                    std::vector<std::uint32_t> byOfs(level.surfaces.size());
                    for (std::uint32_t s = 0; s < byOfs.size(); ++s)
                        byOfs[s] = s;
                    std::sort(byOfs.begin(), byOfs.end(), [&](std::uint32_t a, std::uint32_t b)
                              { return level.surfaces[a].gxOfs < level.surfaces[b].gxOfs; });
                    for (hldata::LightPatch &patch : level.lightPatches)
                    {
                        const auto it = std::upper_bound(byOfs.begin(), byOfs.end(), patch.word,
                                                         [&](std::uint32_t word, std::uint32_t s)
                                                         { return word < level.surfaces[s].gxOfs; });
                        const std::uint32_t s = *(it - 1);
                        patch.word = moved[s] + (patch.word - level.surfaces[s].gxOfs);
                    }
                    for (std::uint32_t s = 0; s < level.surfaces.size(); ++s)
                        level.surfaces[s].gxOfs = moved[s];
                    level.gxStream = std::move(stream);
                    std::string ignored;
                    dsTrial.clear();
                    if (!writeLevel(level, dsTrial, ignored) ||
                        dsView.open(dsTrial.data(), static_cast<std::uint32_t>(dsTrial.size())) != hldata::LevelError::Ok)
                    {
                        result.error = "the level laid out for a DS's pages does not open: " + ignored;
                        return result;
                    }
                }
                dsPages = dsGxPages(dsView, hldata::kDsGxPageWords);
                // (Only where it gives room back, and fits what a DS keeps track of.)
                const std::size_t kept = static_cast<std::size_t>(dsPages.slotCount) * dsPages.slotWords * 4;
                if (dsPages.pages() != 0 && dsPages.pages() <= hldata::kDsGxMostPages &&
                    dsPages.slotCount <= hldata::kDsGxMostSlots && dsPages.slotWords <= hldata::kDsGxMostPageWords &&
                    kept + 16 * 1024 < level.gxStream.size() * 4)
                    dsCut.flags |= hldata::kDsCutGx | hldata::kDsCutLightPatch;
                break;
            }
            }
            dsLevelBytes();
        }
        // (Short even so: no DS plays it, and its models' keys apart would
        // only add to its archive. Kept whole.)
        if (dsKeysApart && hldata::dsMapNeedBeforeSounds(dsCost) > hldata::kDsMapHeap)
        {
            dsKeysApart = false;
            dsCut.flags = static_cast<std::uint16_t>(dsCut.flags & ~hldata::kDsCutKeys);
            dsModelBytes();
        }
        result.dsCut = dsCut.flags;
        // A DS with an Expansion Pak (ConvertOptions::pakTier): the same
        // models, and the level less what the Pak takes of it (HlDsCut.hpp's
        // kPakSections). Its geometry paged only if that is still short of
        // the floor for the sounds -- the DS's pages, read from the Pak.
        hldata::DsCutHeader pakCut{};
        const bool pakTier = options_.pakTier && dsCut.flags != 0 && dsLevelWhole != 0;
        if (pakTier)
        {
            const auto *dir = reinterpret_cast<const hldata::SectionDir *>(dsTrial.data() + sizeof(hldata::LevelHeader));
            hldata::DsMapCost pak = dsCost;
            // (A DS with a Pak loads what a DSi's actors wear too -- the
            // pieces breakables break into, the rats: Global::hasRoom.)
            for (const ModelOut &model : models)
            {
                if (model.lazy || dsLoads(model))
                    continue;
                for (const hldata::ModelRef &ref : level.modelRefs)
                {
                    if (model.name == ref.name && !hldata::modelRefLazy(ref) && hldata::modelRefDsiOnly(ref))
                    {
                        pak.models += model.bytes.size();
                        break;
                    }
                }
            }
            pakCut.flags = static_cast<std::uint16_t>(dsCut.flags & hldata::kDsCutKeys);
            pak.level = dsLevelWhole - hldata::pakSectionBytes(dir, pakCut.flags);
            if ((dsCut.flags & hldata::kDsCutGx) != 0 && hldata::dsSoundRoom(pak) < kDsSoundFloor)
            {
                // (The light patches let go with it, as a DS's.)
                pakCut.flags |= hldata::kDsCutGx | hldata::kDsCutLightPatch;
                pak.level = dsLevelWhole - hldata::pakSectionBytes(dir, pakCut.flags) -
                            dir[static_cast<int>(hldata::Section::LightPatch)].size - level.gxStream.size() * 4 +
                            static_cast<std::size_t>(dsPages.slotCount) * dsPages.slotWords * 4 +
                            dsPages.starts.size() * 4 + static_cast<std::size_t>(dsPages.slotCount) * 8;
            }
            result.pakCut = pakCut.flags;
            result.pakSpareKb = static_cast<long>(hldata::dsSoundRoom(pak) / 1024);
        }
        // The skins in two sizes, now that the files are what they will be:
        // each file says so, and the half is made.
        for (std::size_t m = 0; m < models.size(); ++m)
        {
            if (!halvable(m) || !halveModelSkin(models[m].bytes))
                continue;
            if (!models[m].bytesDsi.empty())
                halveModelSkin(models[m].bytesDsi);
            models[m].half = halfSkin(models[m].atlas);
            models[m].halved = true;
        }
        result.dsLevelKb = static_cast<int>(dsCost.level / 1024);
        result.dsModelKb = static_cast<int>(dsCost.models / 1024);
        result.dsSkinKb = static_cast<int>(dsCost.heldSkins / 1024);
        if (result.dsLeanStep != 0)
        {
            result.modelKb = 0;
            for (const ModelOut &out : models)
                result.modelKb += static_cast<int>(out.bytes.size() / 1024);
        }
        result.dsNeedBeforeSounds = hldata::dsMapNeedBeforeSounds(dsCost);
        const std::size_t soundAllowance = std::min(kMapSoundBytes, hldata::dsSoundRoom(dsCost));

        // The map's sounds: each read, brought to the console's rate and
        // packed. All of a map's sounds are in memory while it is played, so
        // they have an allowance; over it, the longest are done again at
        // half the rate (their names say so) until they fit.
        {
            struct One
            {
                std::size_t index = 0;
                WavData wav;
                std::uint32_t sourceHash = 0;
                CookedSound cooked;
                CookedSound twin; ///< a DSi's copy, if it is to have a better one
            };
            std::vector<One> made;
            std::size_t total = 0;
            // (Not the words of spoken lines, which the console reads off
            // the card as they are said: those are not in the allowance,
            // and stay at the full rate.)
            std::vector<char> kept(level.soundPaths.size() + 1, 0);
            hldata::soundsKept(level.logic.data(), static_cast<std::uint32_t>(level.logic.size()),
                               level.logicSounds.data(),
                               static_cast<std::uint32_t>(level.logicSounds.size()),
                               static_cast<std::uint32_t>(level.soundPaths.size()),
                               reinterpret_cast<bool *>(kept.data()), level.modelSounds.data(),
                               static_cast<std::uint32_t>(level.modelSounds.size()), level.sounds.data());
            for (std::size_t n = 0; n < level.soundPaths.size(); ++n)
            {
                if (level.soundPaths[n].empty())
                    continue;
                One one;
                one.index = n;
                std::vector<std::uint8_t> source;
                std::string why;
                // (A word of a line said from part-way or squeezed has the
                // marks in its path: the game's file, cut as they say.)
                std::string gamePath;
                int start = 0, end = 100, squeeze = 0;
                splitWordMarks(level.soundPaths[n], gamePath, start, end, squeeze);
                const fs::path file = findGameFile(options_, "sound/" + gamePath);
                if (file.empty() || !readFile(file, source, why) || !parseWav(source, one.wav, why))
                {
                    // Not in the game folder: the map does without it.
                    level.sounds[n] = hldata::SoundRef{};
                    ++result.soundsMissing;
                    continue;
                }
                one.sourceHash = hldata::crc32(source.data(), static_cast<std::uint32_t>(source.size()));
                if (gamePath != level.soundPaths[n])
                {
                    one.wav = sayWord(one.wav, start, end, squeeze);
                    const std::uint32_t marks[] = {static_cast<std::uint32_t>(start), static_cast<std::uint32_t>(end),
                                                   static_cast<std::uint32_t>(squeeze)};
                    one.sourceHash ^= hldata::crc32(reinterpret_cast<const std::uint8_t *>(marks), sizeof(marks)) * 31u;
                    if (one.wav.samples.empty())
                    {
                        level.sounds[n] = hldata::SoundRef{};
                        continue;
                    }
                }
                one.cooked = encodeSound(one.wav, hldata::kSoundRate, level.soundLoops[n]);
                if (kept[n])
                    total += one.cooked.data.size();
                made.push_back(std::move(one));
            }
            std::uint32_t shortest = 8000;
            while (total > soundAllowance)
            {
                // The longest that is still at the full rate and long enough
                // for the loss to be worth it (and, if that is not enough,
                // the shorter ones after all).
                One *longest = nullptr;
                for (One &one : made)
                {
                    if (kept[one.index] && one.cooked.rate == hldata::kSoundRate &&
                        one.cooked.samples > shortest &&
                        (longest == nullptr || one.cooked.samples > longest->cooked.samples))
                        longest = &one;
                }
                if (longest == nullptr && shortest > 2000)
                {
                    shortest = 2000;
                    continue;
                }
                if (longest == nullptr)
                    break;
                total -= longest->cooked.data.size();
                longest->cooked =
                    encodeSound(longest->wav, hldata::kSoundRate / 2, level.soundLoops[longest->index]);
                total += longest->cooked.data.size();
                ++result.soundsHalved;
            }
            if (total > soundAllowance)
                result.warnings.push_back("its sounds are " + std::to_string(total / 1024) + " KB; a DS has room for " +
                                          std::to_string(soundAllowance / 1024) + " KB: it plays without the rest");
            // The models only a monster with no name from next door wears
            // (a DSi's, above) are a DS's too, each while its heap has the
            // room for it beside every sound it keeps -- and for its family's
            // code, if the map has not that -- with some to spare: there it
            // comes along on a DS as well; elsewhere it stays behind
            // (applyArrival: a model not loaded). The smallest first.
            if (dsLevelWhole != 0 && !visitorOnly.empty())
            {
                struct Offer
                {
                    std::size_t ref = 0, bytes = 0;
                    std::uint8_t family = 0;
                };
                std::vector<Offer> offers;
                for (std::size_t r = 0; r < level.modelRefs.size(); ++r)
                {
                    const hldata::ModelRef &ref = level.modelRefs[r];
                    const auto only = std::find_if(visitorOnly.begin(), visitorOnly.end(),
                                                   [&](const VisitorOnly &one) { return one.name == ref.name; });
                    if (!hldata::modelRefDsiOnly(ref) || only == visitorOnly.end())
                        continue;
                    Offer offer;
                    offer.ref = r;
                    offer.family = only->family;
                    for (const ModelOut &model : models)
                        offer.bytes += model.name == ref.name ? model.bytes.size() : 0;
                    offers.push_back(offer);
                }
                std::stable_sort(offers.begin(), offers.end(),
                                 [](const Offer &a, const Offer &b) { return a.bytes < b.bytes; });
                constexpr std::size_t kDsVisitorSpare = 16 * 1024;
                for (const Offer &offer : offers)
                {
                    char &mark = level.modelRefs[offer.ref].name[sizeof(level.modelRefs[offer.ref].name) - 1];
                    const std::uint8_t families = dsCost.families;
                    const auto family = static_cast<hldata::GameFamily>(offer.family);
                    mark = '\0';
                    if (family != hldata::kFamilyCore)
                        dsCost.families = static_cast<std::uint8_t>(dsCost.families | hldata::familyBit(family));
                    dsModelBytes();
                    if (hldata::dsSoundRoom(dsCost) >= total + kDsVisitorSpare)
                    {
                        level.visitorFamilies = static_cast<std::uint8_t>(level.visitorFamilies | (dsCost.families & ~families));
                        ++result.dsVisitorModels;
                        continue;
                    }
                    ++result.dsVisitorLeft;
                    mark = hldata::kModelRefDsiOnly;
                    dsCost.families = families;
                    dsModelBytes();
                }
                result.dsModelKb = static_cast<int>(dsCost.models / 1024);
                result.dsNeedBeforeSounds = hldata::dsMapNeedBeforeSounds(dsCost);
            }
            // The models what breaks comes apart into (breakGibRef: a DSi's
            // only, as the cooker marks them) are a DS's too where its heap
            // has the room for them beside every sound it keeps, and some to
            // spare: there its breakables come apart as a DSi's do.
            if (dsLevelWhole != 0)
            {
                std::vector<std::size_t> gibRefs;
                std::size_t gibBytes = 0;
                for (std::size_t r = 0; r < level.modelRefs.size(); ++r)
                {
                    const hldata::ModelRef &ref = level.modelRefs[r];
                    if (!hldata::modelRefDsiOnly(ref))
                        continue;
                    bool breaks = false, worn = false;
                    for (const hldata::LogicRecord &record : level.logic)
                        breaks = breaks || ((record.kind == static_cast<std::uint8_t>(hldata::LogicKind::Breakable) ||
                                             record.kind == static_cast<std::uint8_t>(hldata::LogicKind::Pushable)) &&
                                            hldata::breakGibRef(record) == static_cast<int>(r));
                    for (const hldata::ActorRecord &actor : level.actors)
                        worn = worn || actor.model == r;
                    if (!breaks || worn)
                        continue;
                    for (const ModelOut &model : models)
                    {
                        if (model.name == ref.name)
                            gibBytes += model.bytes.size();
                    }
                    gibRefs.push_back(r);
                }
                constexpr std::size_t kDsGibSpare = 16 * 1024;
                if (!gibRefs.empty() && hldata::dsSoundRoom(dsCost) >= total + gibBytes + kDsGibSpare)
                {
                    for (const std::size_t r : gibRefs)
                        level.modelRefs[r].name[sizeof(level.modelRefs[r].name) - 1] = '\0';
                    dsModelBytes();
                    result.dsModelKb = static_cast<int>(dsCost.models / 1024);
                    result.dsNeedBeforeSounds = hldata::dsMapNeedBeforeSounds(dsCost);
                    result.dsBreakGibs = static_cast<int>(gibRefs.size());
                }
            }
            // A DSi's copies: whatever the game has at a better rate than a
            // DS is given, at that rate (22 kHz at most) -- while they fit
            // what a DSi is allowed, the longest going without first.
            std::size_t totalDsi = total;
            for (One &one : made)
            {
                if (!kept[one.index] || one.wav.rate <= one.cooked.rate)
                    continue;
                one.twin = encodeSound(one.wav, std::min(one.wav.rate, kSoundRateDsi), level.soundLoops[one.index]);
                totalDsi += one.twin.data.size() - one.cooked.data.size();
            }
            while (totalDsi > kMapSoundBytesDsi)
            {
                One *longest = nullptr;
                for (One &one : made)
                {
                    if (!one.twin.data.empty() &&
                        (longest == nullptr || one.twin.data.size() > longest->twin.data.size()))
                        longest = &one;
                }
                if (longest == nullptr)
                    break;
                totalDsi -= longest->twin.data.size() - longest->cooked.data.size();
                longest->twin = CookedSound();
            }
            for (const One &one : made)
            {
                const bool loops = level.soundLoops[one.index];
                const std::string name =
                    soundCardName(level.soundPaths[one.index], one.cooked.rate, loops);
                hldata::SoundRef ref{};
                std::strncpy(ref.name, name.c_str(), sizeof(ref.name) - 1);
                // (Its better copy is written below, the same way. A weapon's
                // the map has not has none, and says it is read when played.)
                const bool twinned = !one.twin.data.empty();
                ref.twin = twinned ? static_cast<std::uint8_t>(one.twin.rate / 1000) : std::uint8_t(0);
                ref.twin |= hldata::soundLazy(level.sounds[one.index]) ? hldata::kSoundLazy : 0;
                level.sounds[one.index] = ref;
                result.soundsTwinned += twinned ? 1 : 0;
                for (int which = 0; which < (twinned ? 2 : 1); ++which)
                {
                    const CookedSound &cooked = which == 0 ? one.cooked : one.twin;
                    const std::string cardName = soundCardName(level.soundPaths[one.index], cooked.rate, loops);
                    // (The hash is of the source and of how it was cooked:
                    // the file is made again only if either changed.)
                    // (The last: which way of deciding what goes round the
                    // file was cooked by -- 2: only what has a cue point.)
                    const std::uint32_t settings[] = {static_cast<std::uint32_t>(cooked.rate), loops ? 1u : 0u,
                                                      hldata::kSoundVersion, 2u};
                    const std::uint32_t hash =
                        one.sourceHash ^
                        hldata::crc32(reinterpret_cast<const std::uint8_t *>(settings), sizeof(settings)) * 131u;
                    const fs::path file = stageDir() / "snd" / (cardName + ".hsn");
                    std::vector<std::uint8_t> existing;
                    std::string why;
                    CookedSound old;
                    hldata::SoundHeader oldHeader;
                    if (readFile(file, existing, why) && unpackSound(existing, old, oldHeader) &&
                        oldHeader.sourceHash == hash)
                        continue;
                    if (!writeFileAtomic(file, packSound(cooked, hash), result.error))
                        return result;
                }
            }
            result.sounds = static_cast<int>(made.size());
            result.soundKb = static_cast<int>(total / 1024);
            result.soundKbDsi = static_cast<int>(totalDsi / 1024);
        }
        // The music the map starts: each track decoded once, to stereo
        // blocks the ARM7 plays as they are read off the card.
        for (const hldata::LogicRecord &record : level.logic)
        {
            if (record.kind != static_cast<std::uint8_t>(hldata::LogicKind::Music))
                continue;
            const int track = static_cast<int>(record.extra[0]);
            if (track < 2 || track > 99)
                continue;
            ++result.musicTracks;
            char cardName[16];
            hldata::musicFileName(track, cardName, sizeof(cardName));
            const fs::path file = cardDir() / "music" / cardName;
            // The game's track N is the media file cdTrackFile names. Made
            // from it, it is not made again -- what it was made from is kept
            // in the stage beside it: its name, its kind and its size, for the
            // PlayStation 2 disc has the same music by the same names. (Not
            // where it is: a game folder moved is the same game.)
            const char *source = cdTrackFile(track);
            if (source == nullptr)
                continue;
            const fs::path from = stageDir() / "music" / (std::string(cardName) + ".src");
            const fs::path mp3 = findMusic(options_, source);
            if (mp3.empty())
                continue; // a game folder without its music has none
            std::error_code ec;
            const std::string made = std::string(source) + ":" + lower(mp3.extension().string()) + ":" + std::to_string(fs::file_size(mp3, ec));
            if (fs::exists(file, ec) && fs::file_size(file, ec) > sizeof(hldata::StereoHeader))
            {
                std::string was;
                std::vector<std::uint8_t> said;
                if (readFile(from, said, was) && std::string(said.begin(), said.end()) == made)
                    continue;
            }
            std::vector<std::uint8_t> packed;
            WavData music;
            std::vector<std::int16_t> left, right;
            std::string why;
            if (!readFile(mp3, packed, why) || !decodeMusic(mp3, packed, music, why, left, right))
                continue;
            if (!writeFileAtomic(file, encodeMusicStereo(left, right, music.rate), result.error))
                return result;
            fs::create_directories(from.parent_path(), ec);
            if (!writeFileAtomic(from, std::vector<std::uint8_t>(made.begin(), made.end()), result.error))
                return result;
        }

        // The sprites: each cooked to its atlas, the common ones as the
        // port's own effects want them, a map's own at a middling size; and
        // while they are more than a map may have, the largest is made
        // smaller. (A sprite the game folder has not got is left with no
        // frames: nothing is drawn for it.)
        struct SpriteOut
        {
            std::size_t index = 0;
            SprFile spr;
            int cell = 32, frames = 8;
            CookedSprite cooked;
            std::uint32_t sourceHash = 0;
        };
        std::vector<SpriteOut> sprites;
        {
            static const int kCommon[][2] = {{32, 8}, {32, 2}, {16, 6}, {32, 1}, {32, 1}, {32, 3}, {16, 4}, {32, 1}, {32, 1}, {16, 4}, {32, 8}, {32, 1}, {64, 1}, {32, 4}};
            static_assert(sizeof(kCommon) / sizeof(kCommon[0]) == static_cast<std::size_t>(hldata::CommonSprite::Count));
            int texels = 0;
            // (The map's signs are pictures of decals.wad, made sprites.)
            WadFile decalWad;
            bool decalWadOpen = false, decalWadTried = false;
            const std::string signPath = hldata::kDecalSignPath;
            for (std::size_t n = 0; n < level.spritePaths.size(); ++n)
            {
                SpriteOut one;
                one.index = n;
                std::vector<std::uint8_t> source;
                std::string why;
                const std::string &path = level.spritePaths[n];
                if (path.rfind(signPath, 0) == 0 && path.size() > signPath.size() + 4)
                {
                    if (!decalWadTried)
                    {
                        decalWadTried = true;
                        const fs::path wad = findGameFile(options_, "decals.wad");
                        decalWadOpen = !wad.empty() && decalWad.open(wad, why);
                    }
                    IndexedImage picture;
                    const std::string name = path.substr(signPath.size(), path.size() - signPath.size() - 4);
                    if (!decalWadOpen || !decalWad.read(name, picture, why) || !signSprite(picture, one.spr))
                    {
                        ++result.spritesMissing;
                        continue;
                    }
                    // (Up to 64 texels its longer side: a number is read
                    // from across a room.)
                    one.cell = 64;
                    one.frames = 1;
                    one.sourceHash = hldata::crc32(picture.pixels.data(), static_cast<std::uint32_t>(picture.pixels.size())) ^
                                     hldata::crc32(picture.palette.data(), static_cast<std::uint32_t>(picture.palette.size()));
                    if (!cookSprite(one.spr, one.cell, one.frames, false, one.cooked, why))
                        continue;
                    texels += one.cooked.atlas.width * one.cooked.atlas.height;
                    sprites.push_back(std::move(one));
                    continue;
                }
                // (A glow shell's picture: only Opposing Force puts one on
                // anything. The other games' maps leave it with no frames.)
                if (n == static_cast<std::size_t>(hldata::CommonSprite::ShellChrome) &&
                    options_.game != hldata::kGameOpFor)
                    continue;
                // (... and the flamethrower's flame, They Hunger alone.)
                if (n == static_cast<std::size_t>(hldata::CommonSprite::Flame) && options_.game != hldata::kGameHunger)
                    continue;
                const fs::path file = findGameFile(options_, path);
                if (file.empty() || !readFile(file, source, why) || !one.spr.parse(source, why))
                {
                    // (The grapple's tongue is Opposing Force's: the other
                    // games have none, and miss nothing.)
                    if (n != static_cast<std::size_t>(hldata::CommonSprite::Tongue) || options_.game == hldata::kGameOpFor)
                        ++result.spritesMissing;
                    continue;
                }
                if (n < static_cast<std::size_t>(hldata::CommonSprite::Count))
                {
                    one.cell = kCommon[n][0];
                    one.frames = kCommon[n][1];
                    // (The shell's picture as the game's, 64 square; a
                    // quarter of that on a map sent over the air, whose
                    // sprites have half the room.)
                    if (n == static_cast<std::size_t>(hldata::CommonSprite::ShellChrome) && airMap)
                        one.cell = 32;
                }
                // (A beam whose colour takes all the light out of its picture:
                // the game's shows nothing, so it has none here.)
                for (hldata::LogicRecord &record : level.logic)
                {
                    if (record.kind == static_cast<std::uint8_t>(hldata::LogicKind::Beam) && record.extra[0] == n &&
                        tintedLight(one.spr, record.extra[2] & 0x7FFF) < kLeastLight)
                        record.extra[0] = hldata::kNoSprite;
                }
                one.sourceHash = hldata::crc32(source.data(), static_cast<std::uint32_t>(source.size()));
                if (!cookSprite(one.spr, one.cell, one.frames, level.spriteLights[n], one.cooked, why))
                    continue;
                texels += one.cooked.atlas.width * one.cooked.atlas.height;
                sprites.push_back(std::move(one));
            }
            while (texels > spriteBudget)
            {
                SpriteOut *largest = nullptr;
                for (SpriteOut &one : sprites)
                {
                    const int size = one.cooked.atlas.width * one.cooked.atlas.height;
                    if (size > 256 && (one.cell > 8 || one.frames > 1) &&
                        (largest == nullptr ||
                         size > largest->cooked.atlas.width * largest->cooked.atlas.height))
                        largest = &one;
                }
                if (largest == nullptr)
                    break;
                texels -= largest->cooked.atlas.width * largest->cooked.atlas.height;
                // (Fewer frames first, while it has many; then smaller ones.)
                if (largest->frames > 4)
                    largest->frames /= 2;
                else if (largest->cell > 8)
                    largest->cell /= 2;
                else
                    largest->frames = 1;
                std::string why;
                cookSprite(largest->spr, largest->cell, largest->frames, level.spriteLights[largest->index],
                           largest->cooked, why);
                texels += largest->cooked.atlas.width * largest->cooked.atlas.height;
            }
            if (texels > spriteBudget)
                result.warnings.push_back("its sprites are " + std::to_string(texels / 1024) +
                                          "K texels, over what is kept for them");
            for (const SpriteOut &one : sprites)
            {
                hldata::SpriteRef ref = one.cooked.ref;
                // (Its name says whether it was cooked as light: the same
                // file may be wanted both ways.)
                const std::string name = signSpriteName(level.spritePaths[one.index]) +
                                         (level.spriteLights[one.index] ? "-l" : "");
                std::strncpy(ref.name, name.c_str(), sizeof(ref.name) - 1);
                level.sprites[one.index] = ref;
            }
            result.sprites = static_cast<int>(sprites.size());
            result.spriteTexelKb = texels / 1024;
        }

        if (!writeLevel(level, bytes, result.error))
            return result;
        result.warnings.insert(result.warnings.end(), report.warnings.begin(),
                               report.warnings.end());
        if (stopped())
            return result;

        if (options_.textures)
        {
            const fs::path exe = findPtexconv(options_.ptexconv);
            if (exe.empty())
            {
                result.error = "ptexconv not found";
                return result;
            }
            const fs::path temp = fs::temp_directory_path() / ("hlds-convert-" + processTag() + "-" + result.name);
            PtexconvEncoder encoder(exe, temp, cancel_);
            TextureCookReport texReport;
            // The marks' sheet and its table of cells, for the packer to put in
            // the map's archive (kDecalSheetTexture, kDecalSheetCells).
            {
                WadFile decals;
                std::string why;
                int missing = 0;
                const fs::path file = findGameFile(options_, "decals.wad");
                if (file.empty() || !decals.open(file, why))
                    result.warnings.push_back("no marks' sheet: decals.wad not read" + (why.empty() ? "" : ": " + why));
                else
                {
                    const RgbaImage image = markSheetImage(decals, markSheet, missing);
                    CookedTexture encoded;
                    const std::uint32_t hash = hldata::crc32(image.rgba.data(), static_cast<std::uint32_t>(image.rgba.size()));
                    if (!encoder.encode(image, hldata::kA3I5Colours, TextureFormat::A3I5, encoded, why) ||
                        !writeFileAtomic(stageDir() / "maps" / (result.name + ".marks.htx"),
                                         packTexture(encoded, hldata::kTextureA3I5, hash), result.error) ||
                        !writeFileAtomic(stageDir() / "maps" / (result.name + ".marks.cells"), markSheetCells(markSheet),
                                         result.error))
                    {
                        if (result.error.empty())
                            result.error = "the marks' sheet: " + why;
                        return result;
                    }
                    if (missing != 0)
                        result.warnings.push_back(std::to_string(missing) + " of the marks' pictures are not in decals.wad");
                }
            }

            // Its own pictures on the screen (ctf_hudicon), for the packer
            // to put in its archive (kHudIconsTexture); none, no file.
            {
                const fs::path file = stageDir() / "maps" / (result.name + ".hudicons.htx");
                std::error_code gone;
                fs::remove(file, gone);
                std::map<std::string, SprFile> sheets;
                const auto sheetOf = [&](const std::string &name) -> const SprFile *
                {
                    SprFile &sheet = sheets[name];
                    std::string unread;
                    const fs::path at = findGameFile(options_, "sprites/" + name + ".spr");
                    return !at.empty() && sheet.load(at, unread) && !sheet.frames.empty() ? &sheet : nullptr;
                };
                // (Or, of Decay's last mission, its players' display:
                // kSlaveSightTexture.)
                RgbaImage slaves;
                if (options_.game == hldata::kGameDecay && result.name == "dy_alien")
                {
                    std::vector<std::uint8_t> text;
                    std::string unread;
                    const fs::path script = findGameFile(options_, "sprites/hud.txt");
                    if (script.empty() || !readFile(script, text, unread) ||
                        !slaveSightPictures(parseHudScript(std::string(text.begin(), text.end())), sheetOf, slaves))
                        result.warnings.push_back("the alien slaves' display was not made");
                }
                if (!level.hudIcons.empty() || !slaves.rgba.empty())
                {
                    int missing = 0;
                    const RgbaImage image = !slaves.rgba.empty() ? std::move(slaves) : hudIconPictures(level.hudIcons, sheetOf, missing);
                    CookedTexture encoded;
                    std::string why;
                    const std::uint32_t hash = hldata::crc32(image.rgba.data(), static_cast<std::uint32_t>(image.rgba.size()));
                    if (!encoder.encode(image, hldata::kA3I5Colours, TextureFormat::A3I5, encoded, why) ||
                        !writeFileAtomic(file, packTexture(encoded, hldata::kTextureA3I5, hash), result.error))
                    {
                        if (result.error.empty())
                            result.error = "its pictures on the screen: " + why;
                        return result;
                    }
                    if (missing != 0)
                        result.warnings.push_back(std::to_string(missing) + " of its pictures on the screen (ctf_hudicon) were not found");
                }
            }

            // Each 4x4 texture's colour curve: what its palette costs and how
            // near the picture it is at half to twice the plan's colours
            // (and 512). Its files are kept in the stage, today's among them.
            std::vector<ColourCurve> curves;
            ColourCurveReport curveReport;
            {
                const auto start = std::chrono::steady_clock::now();
                if (!measureColourCurves(bsp, wads, plan, encoder, stageDir() / "tex", curves, curveReport,
                                         result.error))
                    return result;
                result.curveMs = static_cast<int>(std::chrono::duration_cast<std::chrono::milliseconds>(
                                                      std::chrono::steady_clock::now() - start)
                                                      .count());
                result.curveTextures = curveReport.textures;
                result.curveEncoded = curveReport.encoded;
                result.curveReused = curveReport.reused;
                result.curveStageKb = static_cast<int>(curveReport.stageBytes / 1024);
                result.curveExtraKb = static_cast<int>(curveReport.extraBytes / 1024);
            }

            // (And a guest's smaller ones, beside them: each size is a file
            // of its own.)
            TextureCookReport guestReport;
            const auto textureStart = std::chrono::steady_clock::now();
            // The card's colours: today's palette memory shared out again by
            // the curves (TextureBudget.hpp's rebalanceColours). The rule's
            // own are cooked too -- found in the stage, the curves made them --
            // for a console sent the map at full quality (the base list).
            TexturePlan cardPlan = plan;
            ColourPlanReport colourReport;
            cardPlan.paletteColours = rebalanceColours(plan, curves, colourReport);
            result.colourPlanApplied = colourReport.applied;
            result.coloursUp = colourReport.up;
            result.coloursDown = colourReport.down;
            result.colourWorstLossDb = colourReport.worstLossDb;
            result.colourBestGainDb = colourReport.bestGainDb;
            result.colourPsnrBefore = colourReport.psnrBefore;
            result.colourPsnrAfter = colourReport.psnrAfter;
            result.colourPaletteBefore = static_cast<int>(colourReport.residentBefore + colourReport.streamedBefore);
            result.colourPaletteAfter = static_cast<int>(colourReport.residentAfter + colourReport.streamedAfter);
            TextureCookReport baseReport;
            // A DSi's finer copies (kTextureDsiFiner), with the card's colours:
            // on the card beside the card's own, and in its list.
            TexturePlan finerPlan = cardPlan;
            TextureCookReport finerReport;
            bool anyFiner = false;
            for (std::size_t t = 0; t < finerPlan.sizes.size(); ++t)
            {
                const TextureSize finer = t < plan.finerSizes.size() ? plan.finerSizes[t] : TextureSize{};
                anyFiner = anyFiner || finer.width != 0;
                finerPlan.sizes[t] = finer;
                finerPlan.alphaSizes[t] = TextureSize{};
                if (t < finerPlan.lightSizes.size())
                    finerPlan.lightSizes[t] = TextureSize{};
            }
            const bool ok = cookTextures(bsp, wads, cardPlan, encoder,
                                         stageDir() / "tex", texReport,
                                         result.error) &&
                            (!anyFiner ||
                             cookTextures(bsp, wads, finerPlan, encoder, stageDir() / "tex", finerReport, result.error)) &&
                            cookTextures(bsp, wads, plan, encoder, stageDir() / "tex", baseReport, result.error) &&
                            (cookOptions.guestPlan == nullptr ||
                             cookTextures(bsp, wads, guestPlan, encoder, stageDir() / "tex", guestReport,
                                          result.error)) &&
                            (skyName.empty() ||
                             cookSky(skyFolder(options_, skyName), skyName, encoder,
                                     stageDir() / "tex", result.error, skyFiner, skyPlain));
            result.textureMs = static_cast<int>(std::chrono::duration_cast<std::chrono::milliseconds>(
                                                    std::chrono::steady_clock::now() - textureStart)
                                                    .count());
            // Which of the stage's files the map packs (TextureVariants.hpp).
            if (ok)
            {
                TextureVariants variants;
                variants.of(TextureVariant::Card) = texReport.variants;
                variants.of(TextureVariant::Card).insert(finerReport.variants.begin(), finerReport.variants.end());
                variants.of(TextureVariant::Base) = baseReport.variants;
                variants.of(TextureVariant::Guest) = guestReport.variants;
                if (!writeTextureVariants(textureVariantsPath(stageDir(), result.name), variants, result.error))
                    return result;
            }
            // The models' skins: one for each size a model's skin is made
            // in (a map crowded with models has them smaller), shared by
            // every map that uses the model at that size, and encoded again
            // only if the picture has changed.
            // (None left over from a cook that had fewer, where this has not.)
            const fs::path mapSkinDir = stageDir() / "mdl" / result.name;
            {
                std::error_code ec;
                for (const auto &entry : fs::directory_iterator(mapSkinDir, ec))
                {
                    if (entry.path().extension() == ".htx")
                        fs::remove(entry.path(), ec);
                }
            }
            auto encodeSkin = [&](const std::string &name, const RgbaImage &atlas, bool mapsOwn, bool half = false,
                                  std::uint32_t tag = 0, bool spare = false)
            {
                // (One with fewer colours is this map's own: under its name.
                // The spare heads' are the same on every map.)
                const int own = coloursOf(atlas.width * atlas.height, skinColours);
                const bool fewer = mapsOwn && !spare && own != kModelSkinColours;
                const int colours = spare ? kSpareSkinColours : fewer ? own : kModelSkinColours;
                const std::uint32_t settings[] = {static_cast<std::uint32_t>(colours), encoder.version()};
                const std::uint32_t hash =
                    hldata::crc32(atlas.rgba.data(), static_cast<std::uint32_t>(atlas.rgba.size())) ^
                    hldata::crc32(reinterpret_cast<const std::uint8_t *>(settings), sizeof(settings)) * 131u;
                const fs::path skin = (fewer ? mapSkinDir : stageDir() / "mdl") /
                                      (spare ? hldata::modelSpareSkinFile(name.c_str(), atlas.width, atlas.height)
                                             : hldata::modelSkinFile(name.c_str(), atlas.width, atlas.height, half, tag));
                std::vector<std::uint8_t> existing;
                std::string ignored;
                CookedTexture old;
                hldata::TextureHeader oldHeader;
                if (readFile(skin, existing, ignored) && unpackTexture(existing, old, oldHeader) &&
                    oldHeader.sourceHash == hash)
                    return;
                CookedTexture encoded;
                std::string why;
                if (!encoder.encode(atlas, colours, TextureFormat::Tex4x4, encoded, why) ||
                    !writeFileAtomic(skin, packTexture(encoded, 0, hash), why))
                    result.warnings.push_back("the skin of model '" + name + "' was not made: " + why);
            };
            for (const auto *list : {&models, &guestModels})
            for (const auto &model : *list)
            {
                if (!ok || model.atlas.width == 0)
                    continue;
                // (A weapon the map has not is every map's, out of the common
                // archive, which takes no map's own.)
                const bool mapsOwn = list == &models && !model.lazy;
                encodeSkin(model.name, model.atlas, mapsOwn, false, model.skinTag);
                // (... and its half, where it comes in two sizes.)
                if (model.halved)
                    encodeSkin(model.name, model.half, mapsOwn, true, model.skinTag);
                // (... and its spare heads, where the map keeps room for them.)
                if (model.spare.width != 0)
                    encodeSkin(model.name, model.spare, mapsOwn, false, 0, true);
                // (... and a DSi's, where a DS's is smaller.)
                if (model.atlasDsi.width != 0)
                    encodeSkin(model.name, model.atlasDsi, mapsOwn);
            }
            // The sprites' atlases, likewise.
            for (const SpriteOut &one : sprites)
            {
                if (!ok)
                    break;
                const hldata::SpriteRef &ref = level.sprites[one.index];
                // In the form asked for, or whichever of the two is nearer
                // its picture (Auto).
                // (By the game's file name: a sprite cooked as light has
                // "-l" after it.)
                std::string plain(ref.name);
                if (level.spriteLights[one.index] && plain.size() > 2 && plain.compare(plain.size() - 2, 2, "-l") == 0)
                    plain.erase(plain.size() - 2);
                const auto asked = options_.spriteFormats.find(plain);
                const SpriteFormat form = asked != options_.spriteFormats.end() ? asked->second : SpriteFormat::Auto;
                const std::uint32_t settings[] = {static_cast<std::uint32_t>(one.cell),
                                                  static_cast<std::uint32_t>(one.frames),
                                                  level.spriteLights[one.index] ? 1u : 0u, encoder.version(), 2u,
                                                  static_cast<std::uint32_t>(form)};
                const std::uint32_t hash =
                    one.sourceHash ^
                    hldata::crc32(reinterpret_cast<const std::uint8_t *>(settings), sizeof(settings)) * 131u;
                const fs::path file = stageDir() / "spr" /
                                      hldata::spriteFile(ref.name, ref.width, ref.height);
                std::vector<std::uint8_t> existing;
                std::string ignored;
                CookedTexture old;
                hldata::TextureHeader oldHeader;
                if (readFile(file, existing, ignored) && unpackTexture(existing, old, oldHeader) &&
                    oldHeader.sourceHash == hash)
                {
                    result.spritesA5i3 += old.format == TextureFormat::A5I3 ? 1 : 0;
                    continue;
                }
                CookedTexture encoded, other;
                std::string why;
                bool made = false;
                if (form != SpriteFormat::A5I3)
                    made = encoder.encode(one.cooked.atlas, hldata::kA3I5Colours, TextureFormat::A3I5, encoded, why);
                if (form != SpriteFormat::A3I5 &&
                    encoder.encode(one.cooked.atlas, hldata::kA5I3Colours, TextureFormat::A5I3, other, why))
                {
                    // (A tie keeps A3I5, the form sprites always had.)
                    const double a3i5 = made ? spriteAtlasError(one.cooked.atlas, encoded) : -1;
                    const double a5i3 = spriteAtlasError(one.cooked.atlas, other);
                    if (!made || (a5i3 >= 0 && (a3i5 < 0 || a5i3 < a3i5)))
                        encoded = std::move(other);
                    made = true;
                }
                if (made)
                    result.spritesA5i3 += encoded.format == TextureFormat::A5I3 ? 1 : 0;
                if (!made || !writeFileAtomic(file, packTexture(encoded, 0, hash), why))
                    result.warnings.push_back("the sprite '" + std::string(ref.name) + "' was not made: " + why);
            }
            std::error_code ec;
            fs::remove_all(temp, ec);
            if (!ok)
                return result;
            // (A skin not made is only a warning; not when it was stopped, or
            // the map would pass for finished.)
            if (cancel_ != nullptr && cancel_->load())
            {
                result.error = "stopped";
                return result;
            }
            result.texturesEncoded = texReport.encoded;
            for (const std::string &missing : texReport.missing)
                result.warnings.push_back("texture '" + missing + "' was found in no WAD");
        }

        // The models themselves, under the map's name: each holds the clips
        // THIS map plays.
        for (const auto &model : models)
        {
            const fs::path folder = model.lazy ? stageDir() / "wpn" : stageDir() / "mdl" / result.name;
            const fs::path file = folder / (model.name + ".hmd");
            if (!writeFileAtomic(file, model.bytes, result.error))
                return result;
            // (A DSi's, beside it -- and none left over from a cook that
            // had one where this has not.)
            const fs::path dsi = folder / (model.name + ".dsi.hmd");
            std::error_code gone;
            if (model.bytesDsi.empty())
                fs::remove(dsi, gone);
            else if (!writeFileAtomic(dsi, model.bytesDsi, result.error))
                return result;
        }
        for (const auto &model : guestModels)
        {
            if (model.finer ? !writeFileAtomic(stageDir() / "gst" / (model.name + ".dsi.hmd"),
                                               model.bytesDsi.empty() ? model.bytes : model.bytesDsi, result.error)
                            : !writeFileAtomic(stageDir() / "gst" / (model.name + ".hmd"), model.bytes, result.error))
                return result;
            if (model.indexed.width == 0)
                continue;
            // The 256-colour skin, beside it.
            CookedTexture skin;
            skin.width = model.indexed.width;
            skin.height = model.indexed.height;
            skin.texels = model.indexed.texels;
            for (int i = 0; i < 256; ++i)
            {
                const auto *rgb = &model.indexed.palette[static_cast<std::size_t>(i * 3)];
                const std::uint16_t c = static_cast<std::uint16_t>((rgb[0] >> 3) | ((rgb[1] >> 3) << 5) | ((rgb[2] >> 3) << 10));
                skin.palette.push_back(static_cast<std::uint8_t>(c & 0xFF));
                skin.palette.push_back(static_cast<std::uint8_t>(c >> 8));
            }
            const fs::path file = stageDir() / "gst" /
                                  hldata::modelSkinFile(model.name.c_str(), skin.width, skin.height);
            if (!writeFileAtomic(file, packTexture(skin, hldata::kTexturePal256 | hldata::kTextureRemapRuns, 0),
                                 result.error))
                return result;
        }
        result.actors = static_cast<int>(level.actors.size());

        // What a DS needs of its heap for it (HlDsRoom.hpp), for the
        // manifest to say whether a DS has the room (dsFits).
        {
            const std::uint32_t need = static_cast<std::uint32_t>(result.dsNeedBeforeSounds);
            std::vector<std::uint8_t> word(4);
            std::memcpy(word.data(), &need, 4);
            if (!writeFileAtomic(stageDir() / "maps" / (result.name + ".dsneed"), word, result.error) || stopped())
                return result;
        }
        // What a DS leaves out of it (HlDsCut.hpp), before it -- and none left
        // over from a cook that had one where this has not. (Its checksum is
        // the packed level's, set when it is packed.)
        {
            const fs::path cutPath = stageDir() / "maps" / (result.name + ".dscut");
            std::error_code gone;
            if (dsCut.flags == 0)
                fs::remove(cutPath, gone);
            else
            {
                std::memcpy(dsCut.magic, hldata::kDsCutMagic, sizeof(dsCut.magic));
                dsCut.version = hldata::kDsCutVersion;
                dsCut.visBytes = static_cast<std::uint32_t>(level.vis.size());
                dsCut.gxWords = static_cast<std::uint32_t>(level.gxStream.size());
                if ((dsCut.flags & hldata::kDsCutGx) != 0)
                {
                    dsCut.pageCount = dsPages.pages();
                    dsCut.slotCount = dsPages.slotCount;
                    dsCut.slotWords = dsPages.slotWords;
                }
                std::vector<std::uint8_t> cut(sizeof(dsCut));
                std::memcpy(cut.data(), &dsCut, sizeof(dsCut));
                if ((dsCut.flags & hldata::kDsCutGx) != 0)
                {
                    const std::size_t at = cut.size();
                    cut.resize(at + dsPages.starts.size() * 4);
                    std::memcpy(cut.data() + at, dsPages.starts.data(), dsPages.starts.size() * 4);
                }
                if (!hldata::dsCutValid(cut.data(), cut.size()))
                {
                    result.error = "the DS cut made is not one a DS could read";
                    return result;
                }
                if (!writeFileAtomic(cutPath, cut, result.error))
                    return result;
            }
            // ... and a DS with an Expansion Pak's (ConvertOptions::pakTier):
            // the same, with its own flags, and the DS's pages if it pages.
            // (None without the option: a card cooked so plays a Pak as a DS.)
            const fs::path pakPath = stageDir() / "maps" / (result.name + ".pakcut");
            if (!pakTier)
                fs::remove(pakPath, gone);
            else
            {
                hldata::DsCutHeader pak = dsCut;
                pak.flags = pakCut.flags;
                if ((pak.flags & hldata::kDsCutGx) == 0)
                    pak.pageCount = pak.slotCount = pak.slotWords = 0;
                std::vector<std::uint8_t> cut(sizeof(pak));
                std::memcpy(cut.data(), &pak, sizeof(pak));
                if ((pak.flags & hldata::kDsCutGx) != 0)
                {
                    const std::size_t at = cut.size();
                    cut.resize(at + dsPages.starts.size() * 4);
                    std::memcpy(cut.data() + at, dsPages.starts.data(), dsPages.starts.size() * 4);
                }
                if (!hldata::dsCutValid(cut.data(), cut.size()))
                {
                    result.error = "the Expansion Pak's cut made is not one a DS could read";
                    return result;
                }
                if (!writeFileAtomic(pakPath, cut, result.error))
                    return result;
            }
        }

        // A DSi's finer runs (HlDsiGx.hpp), its level's checksum left for
        // the packer to set, as the DS cut's.
        {
            const fs::path finePath = stageDir() / "maps" / (result.name + ".dsigx");
            std::error_code gone;
            if (level.dsiFine.empty())
                fs::remove(finePath, gone);
            else
            {
                const std::vector<std::uint8_t> bytes = dsiGxBytes(level);
                if (!writeFileAtomic(finePath, bytes, result.error))
                    return result;
            }
        }
        // ... and its liquids cut for water that ripples (HlWaterGx.hpp).
        {
            const fs::path waterPath = stageDir() / "maps" / (result.name + ".watergx");
            std::error_code gone;
            if (level.water.empty())
                fs::remove(waterPath, gone);
            else
            {
                const std::vector<std::uint8_t> bytes = waterGxBytes(level);
                if (!writeFileAtomic(waterPath, bytes, result.error))
                    return result;
            }
        }

        // The level last: it is what makes the map loadable, so it lands only
        // once everything it names is on the card.
        const fs::path outPath = stageDir() / "maps" / (result.name + ".hlm");
        // (Beside it, the map's entity text as the game had it: for whoever
        // reads the stage, not for the console.)
        const std::vector<std::uint8_t> text(level.entityText.begin(), level.entityText.end());
        if (stopped() || !writeFileAtomic(stageDir() / "maps" / (result.name + ".ent"), text, result.error) ||
            !writeFileAtomic(outPath, bytes, result.error))
            return result;

        result.ok = true;
        result.levelBytes = bytes.size();
        {
            hldata::LevelView view;
            if (view.open(bytes.data(), static_cast<std::uint32_t>(bytes.size())) == hldata::LevelError::Ok)
                result.level = reportLevel(view);
        }
        result.surfaces = report.surfaces;
        result.brushes = report.brushes;
        result.logicRecords = report.logicRecords;
        result.marksLaid = report.marksLaid;
        result.marksNowhere = report.marksNowhere;
        result.marksCut = report.marksCut;
        result.markPieces = report.markPieces;
        result.markPolygons = report.markPolygons;
        result.markBytes = report.markBytes;
        result.pathNodes = report.paths.nodes;
        result.pathLinks = report.paths.links;
        result.pathDoorLinks = report.paths.doorLinks;
        result.pathRefused = report.paths.refused;
        result.pathDrops = report.paths.dropLinks;
        result.pathTooLong = report.paths.linksTooLong;
        result.pathLongest = static_cast<int>(report.paths.longestLink + 0.5);
        result.pathFromGraph = report.paths.fromGraph;
        result.unsupportedClasses = static_cast<int>(report.unsupported.size());
        for (const auto &entry : report.unsupported)
        {
            result.unsupportedEntities += entry.second;
            result.unsupported.emplace_back(entry.first, entry.second);
        }
        result.faces = report.faces;
        result.faceVertices = report.faceVertices;
        result.vertices = report.vertices;
        result.streamKb = static_cast<int>(level.gxStream.size() * 4 / 1024);
        result.worstPolygons = level.worstPolygons;
        result.worstVertices = level.worstVertices;
        result.pvsWorstPolygons = report.pvsWorstPolygons;
        result.dsiFineSurfaces = report.dsiFineSurfaces;
        result.dsiFinePolygons = report.dsiFinePolygons;
        result.dsiWorstPolygons = report.dsiWorstPolygons;
        result.dsiWorstVertices = report.dsiWorstVertices;
        result.dsiErrorBefore = report.dsiErrorBefore;
        result.dsiErrorAfter = report.dsiErrorAfter;
        {
            std::size_t words = 0;
            for (const CookedLevel::FineSurface &entry : level.dsiFine)
                words += entry.words.size();
            result.dsiFineKb = static_cast<int>(words * 4 / 1024);
        }
        result.pvsWorstVertices = report.pvsWorstVertices;
        result.waterSurfaces = report.waterSurfaces;
        result.waterRefused = report.waterRefused;
        result.waterPolygons = report.waterPolygons;
        result.waterVertices = report.waterVertices;
        result.waterWorstPolygons = report.waterWorstPolygons;
        result.waterWorstVertices = report.waterWorstVertices;
        result.dsiWaterWorstPolygons = report.dsiWaterWorstPolygons;
        result.dsiWaterWorstVertices = report.dsiWaterWorstVertices;
        {
            std::size_t bytes = 0;
            for (const CookedLevel::WaterRun &run : level.water)
                bytes += run.words.size() * 4 + run.points.size() * sizeof(hldata::WaterGxPoint) +
                         sizeof(hldata::WaterGxSurface);
            result.waterKb = static_cast<int>((bytes + 1023) / 1024);
        }
        result.farUnits = static_cast<int>(level.farUnits);
        result.mergedBrushes = report.mergedBrushes;
        result.joinedGlows = report.joinedGlows;
        result.mergedFaces = report.mergedFaces;
        result.farCells = report.farCells;
        result.portals = report.portals;
        result.surfacesSpanningLeaves = report.surfacesSpanningLeaves;
        result.hotspots = report.hotspots;
        return result;
    }

    CommonResult Converter::cookCommon()
    {
        CommonResult result;
        const fs::path ui = stageDir();
        std::string why;
        // A file is written only if it is not already what it would be.
        auto put = [&](const fs::path &file, const std::vector<std::uint8_t> &bytes) -> bool
        {
            std::vector<std::uint8_t> existing;
            std::string ignored;
            if (readFile(file, existing, ignored) && existing == bytes)
                return true;
            return writeFileAtomic(file, bytes, why);
        };

        // (The PlayStation 2's has no spray logos, no animated title and no
        // intro: nothing is said of those.)
        const bool ps2 = isPs2Copy(options_.gameDir);

        // The fonts: the game's two smaller menu faces, the one its credits
        // are in for titles, and its console's, in which what a map writes
        // fits the DS's screen with the game's own lines.
        struct Face
        {
            const char *wad, *lump;
            bool outlined;
            bool accented; ///< its 128..255 are letters (not a console's coloured copies)
        };
        const Face kFaces[hldata::kFontCount] = {
            {"fonts.wad", "FONT0", true, true}, {"fonts.wad", "FONT1", true, true}, {"gfx.wad", "CREDITSFONT", false, true},
            {"gfx.wad", "CONCHARS", false, false}};
        for (int n = 0; n < hldata::kFontCount; ++n)
        {
            std::vector<std::uint8_t> lump;
            QFont font;
            const fs::path wad = findGameFile(options_, kFaces[n].wad);
            std::vector<std::uint8_t> cooked;
            const bool read = !wad.empty() && readWadLump(wad, kFaces[n].lump, lump, why) && parseQFont(lump, font, why);
            if (read)
            {
                cooked = cookFont(font, kFaces[n].outlined, kFaces[n].accented);
                // (One the console would not take is not written: a font
                // that came out wrong once went on to the card.)
                if (!fontWhole(cooked))
                    why = "it came out malformed";
            }
            if (!read || !fontWhole(cooked) || !put(ui / hldata::kFontFiles[n], cooked))
            {
                // (And none of an earlier run's left to be packed instead.)
                std::error_code gone;
                fs::remove(ui / hldata::kFontFiles[n], gone);
                result.warnings.push_back(std::string("the font ") + kFaces[n].lump + " was not made" +
                                          (why.empty() ? "" : ": " + why));
                continue;
            }
            ++result.fonts;
        }

        // The menu's sounds, and the words of a match's last minute.
        for (int n = 0; n < hldata::kUiSoundCount + hldata::kMatchWarningWords; ++n)
        {
            const bool word = n >= hldata::kUiSoundCount;
            const int k = word ? n - hldata::kUiSoundCount : n;
            const char *const from = word ? hldata::kMatchWarningSources[k] : hldata::kUiSoundSources[k];
            const char *const to = word ? hldata::kMatchWarningFiles[k] : hldata::kUiSoundFiles[k];
            std::vector<std::uint8_t> source;
            WavData wav;
            const fs::path file = findGameFile(options_, "sound/" + std::string(from));
            if (file.empty() || !readFile(file, source, why) || !parseWav(source, wav, why))
            {
                result.warnings.push_back(std::string("the sound ") + from + " was not made");
                continue;
            }
            const std::uint32_t hash = hldata::crc32(source.data(), static_cast<std::uint32_t>(source.size())) ^
                                       hldata::kSoundVersion;
            const CookedSound cooked = encodeSound(wav, hldata::kSoundRate, false);
            if (put(ui / "snd" / (std::string(to) + ".hsn"), packSound(cooked, hash)))
                ++result.sounds;
        }

        {
            // The music the title plays, round and round: the game's own
            // start-up music, media/gamestartup.mp3 (They Hunger's; an
            // expansion without one takes Half-Life's, as the game does,
            // and Steam's Half-Life has none). Made once from the same
            // file -- what it was made from kept in the stage beside it.
            // With none, one left there goes: the PlayStation 2 version's
            // was once made in the PC's folder.
            char name[16];
            hldata::musicFileName(hldata::kTitleTrack, name, sizeof(name));
            const fs::path out = cardDir() / "music" / name;
            const fs::path from = stageDir() / "music" / (std::string(name) + ".src");
            const fs::path mp3 = hldata::titleHasMusic() ? findMusic(options_, "gamestartup.mp3") : fs::path();
            std::error_code ec;
            if (mp3.empty() && !options_.gameDir.empty())
            {
                fs::remove(out, ec);
                fs::remove(from, ec);
            }
            if (!mp3.empty())
            {
                const std::string said = mp3.string() + ":" + std::to_string(fs::file_size(mp3, ec));
                std::vector<std::uint8_t> was;
                std::string why;
                if (fs::exists(out, ec) && fs::file_size(out, ec) > sizeof(hldata::StereoHeader) &&
                    readFile(from, was, why) && std::string(was.begin(), was.end()) == said)
                {
                    result.titleMusic = true;
                }
                else
                {
                    std::vector<std::uint8_t> packed;
                    WavData music;
                    std::vector<std::int16_t> left, right;
                    if (readFile(mp3, packed, why) && decodeMusic(mp3, packed, music, why, left, right))
                    {
                        fs::create_directories(out.parent_path(), ec);
                        fs::create_directories(from.parent_path(), ec);
                        result.titleMusic =
                            writeFileAtomic(out, encodeMusicStereo(left, right, music.rate), why) &&
                            writeFileAtomic(from, std::vector<std::uint8_t>(said.begin(), said.end()), why);
                    }
                    if (!result.titleMusic)
                        result.warnings.push_back("the title's music was not made" +
                                                  (why.empty() ? std::string() : ": " + why));
                }
            }
        }

        // The pictures: these go through the texture encoder.
        if (!options_.textures)
            return result;
        const fs::path exe = findPtexconv(options_.ptexconv);
        if (exe.empty())
            return result;
        const fs::path temp = fs::temp_directory_path() / ("hlds-convert-" + processTag() + "-ui");
        PtexconvEncoder encoder(exe, temp, cancel_);
        auto texture = [&](const RgbaImage &image, TextureFormat format, int colours, std::uint32_t flags,
                           const char *name) -> bool
        {
            const std::uint32_t settings[] = {static_cast<std::uint32_t>(colours), flags, encoder.version()};
            const std::uint32_t hash =
                hldata::crc32(image.rgba.data(), static_cast<std::uint32_t>(image.rgba.size())) ^
                hldata::crc32(reinterpret_cast<const std::uint8_t *>(settings), sizeof(settings)) * 131u;
            std::vector<std::uint8_t> existing;
            std::string ignored;
            CookedTexture old;
            hldata::TextureHeader oldHeader;
            if (readFile(ui / name, existing, ignored) && unpackTexture(existing, old, oldHeader) &&
                oldHeader.sourceHash == hash)
                return true;
            CookedTexture encoded;
            return encoder.encode(image, colours, format, encoded, why) &&
                   writeFileAtomic(ui / name, packTexture(encoded, flags, hash), why);
        };
        {
            // Opposing Force's own kinds of ammunition, where its weapons'
            // scripts (their "ammo" rows) say their pictures are: in
            // kHudAmmoMore* order, at 320 and at 640.
            std::map<std::string, SprFile> ammoSheets;
            std::vector<HudAmmoPiece> ammo320, ammo640;
            if (options_.game == hldata::kGameOpFor)
            {
                for (const int weapon : {static_cast<int>(hldata::kWeaponSpores), static_cast<int>(hldata::kWeaponShock)})
                {
                    std::vector<std::uint8_t> text;
                    std::string ignored;
                    const fs::path script = findGameFile(options_, kWeaponScripts[weapon]);
                    std::vector<HudPiece> pieces;
                    if (!script.empty() && readFile(script, text, ignored))
                        pieces = parseHudScript(std::string(text.begin(), text.end()));
                    for (auto [resolution, into] : {std::pair{320, &ammo320}, std::pair{640, &ammo640}})
                    {
                        const HudPiece *piece = hudPiece(pieces, "ammo", resolution);
                        HudAmmoPiece found;
                        if (piece != nullptr && piece->w == piece->h)
                        {
                            if (ammoSheets.count(piece->sprite) == 0)
                            {
                                const fs::path file = findGameFile(options_, "sprites/" + piece->sprite + ".spr");
                                if (file.empty() || !ammoSheets[piece->sprite].load(file, ignored))
                                    ammoSheets[piece->sprite] = SprFile();
                            }
                            found = HudAmmoPiece{&ammoSheets[piece->sprite], piece->x, piece->y, piece->w};
                        }
                        into->push_back(found);
                    }
                }
            }
            SprFile hud, crosshairs;
            const fs::path hudFile = findGameFile(options_, "sprites/320hud2.spr");
            const fs::path crossFile = findGameFile(options_, "sprites/crosshairs.spr");
            if (!hudFile.empty() && hud.load(hudFile, why) && !crossFile.empty() && crosshairs.load(crossFile, why) &&
                texture(hudAtlas(hud, crosshairs, ammo320), TextureFormat::A3I5, hldata::kA3I5Colours, hldata::kTextureA3I5,
                        hldata::kHudAtlasFile))
                result.hud = true;
            else
                result.warnings.push_back("the head-up display's pictures were not made" +
                                          (why.empty() ? std::string() : ": " + why));
            // ... and at the game's 640 by 480 (the ROM takes this one when
            // it is there).
            SprFile hud7, hud8, hud9, pain;
            bool loaded = !crossFile.empty() && !crosshairs.frames.empty();
            for (auto [sprite, name] : {std::pair{&hud7, "sprites/640hud7.spr"}, std::pair{&hud8, "sprites/640hud8.spr"},
                                        std::pair{&hud9, "sprites/640hud9.spr"}, std::pair{&pain, "sprites/640_pain.spr"}})
            {
                const fs::path file = findGameFile(options_, name);
                loaded = loaded && !file.empty() && sprite->load(file, why);
            }
            if (!loaded || !texture(hudAtlas640(hud7, hud8, hud9, pain, crosshairs, ammo640), TextureFormat::A3I5,
                                    hldata::kA3I5Colours, hldata::kTextureA3I5, hldata::kHud640File))
                result.warnings.push_back("the head-up display's 640 pictures were not made" +
                                          (why.empty() ? std::string() : ": " + why));
            // ... and of a train at the player's controls (both sets show it).
            SprFile train;
            const fs::path trainFile = findGameFile(options_, "sprites/640_train.spr");
            if (trainFile.empty() || !train.load(trainFile, why) ||
                !texture(hudTrainPictures(train), TextureFormat::A3I5, hldata::kA3I5Colours, hldata::kTextureA3I5,
                         hldata::kHudTrainFile))
                result.warnings.push_back("the train's pictures were not made" +
                                          (why.empty() ? std::string() : ": " + why));
        }
        {
            // The pictures of what the player takes, for the display's list
            // of it: where the game's hud.txt and its weapons' scripts say
            // the 640 ones are.
            std::vector<std::uint8_t> text;
            std::string ignored;
            std::vector<HudPiece> pieces;
            const fs::path script = findGameFile(options_, "sprites/hud.txt");
            if (!script.empty() && readFile(script, text, ignored))
                pieces = parseHudScript(std::string(text.begin(), text.end()));
            std::vector<HudPiece> weapons(hldata::kWeaponCount);
            for (int w = 1; w < hldata::kWeaponCount; ++w)
            {
                if (hldata::hudPickupWeaponCell(options_.game, w) < 0)
                    continue;
                const bool chaingun = options_.game == hldata::kGameHunger && w == hldata::kWeaponHornetgun;
                const fs::path file = findGameFile(options_, chaingun ? "sprites/weapon_th_chaingun.txt" : kWeaponScripts[w]);
                if (file.empty() || !readFile(file, text, ignored))
                    continue;
                const std::vector<HudPiece> its = parseHudScript(std::string(text.begin(), text.end()));
                if (const HudPiece *piece = hudPiece(its, "weapon", 640))
                    weapons[static_cast<std::size_t>(w)] = *piece;
            }
            std::map<std::string, SprFile> sheets;
            const auto sheetOf = [&](const std::string &name) -> const SprFile *
            {
                SprFile &sheet = sheets[name];
                std::string unread;
                const fs::path at = findGameFile(options_, "sprites/" + name + ".spr");
                return !at.empty() && sheet.load(at, unread) && !sheet.frames.empty() ? &sheet : nullptr;
            };
            int made = 0;
            const RgbaImage pictures = hudPickupPictures(options_.game, pieces, weapons, sheetOf, made);
            if (made == 0 || !texture(pictures, TextureFormat::A3I5, hldata::kA3I5Colours, hldata::kTextureA3I5,
                                      hldata::kHudPickupsFile))
                result.warnings.push_back("the pictures of what the player takes were not made" +
                                          (why.empty() ? std::string() : ": " + why));
        }
        {
            // The weapons' pictures for the touch screen's slots: where each
            // one's script (sprites/weapon_*.txt) says its 320 picture is --
            // Opposing Force's in sheets of its own, and all its game's
            // weapons -- or, with none of the scripts, where Half-Life's
            // always are.
            // (They Hunger's after Opposing Force's places, which are none
            // there; its chaingun is the hornetgun's.)
            const bool hunger = options_.game == hldata::kGameHunger;
            const int weapons = options_.game == hldata::kGameOpFor
                                    ? hldata::kWeaponFirstHunger - 1
                                    : (hunger ? hldata::kWeaponCount - 1 : hldata::kWeaponFirstOpFor - 1);
            std::map<std::string, RgbaImage> sheets;
            std::vector<IconSource> sources(static_cast<std::size_t>(weapons));
            bool scripted = false;
            for (int w = 1; w <= weapons; ++w)
            {
                if (hunger && w >= hldata::kWeaponFirstOpFor && w < hldata::kWeaponFirstHunger)
                    continue;
                std::vector<std::uint8_t> text;
                std::string ignored;
                const fs::path script = findGameFile(
                    options_, hunger && w == hldata::kWeaponHornetgun ? "sprites/weapon_th_chaingun.txt" : kWeaponScripts[w]);
                if (script.empty() || !readFile(script, text, ignored))
                    continue;
                const std::vector<HudPiece> pieces = parseHudScript(std::string(text.begin(), text.end()));
                const HudPiece *piece = hudPiece(pieces, "weapon", 320);
                if (piece == nullptr)
                    continue;
                scripted = true;
                if (sheets.count(piece->sprite) == 0)
                {
                    SprFile spr;
                    const fs::path file = findGameFile(options_, "sprites/" + piece->sprite + ".spr");
                    sheets[piece->sprite] =
                        !file.empty() && spr.load(file, ignored) && !spr.frames.empty() ? spriteFrameImage(spr, 0, false)
                                                                                         : RgbaImage();
                }
                sources[static_cast<std::size_t>(w - 1)] = IconSource{&sheets[piece->sprite], piece->x, piece->y};
            }
            // (As wide as fits inside a slot of the game's, its edge clear:
            // Opposing Force's seven slots are narrower than Half-Life's five.)
            const int slotWide =
                hldata::touchLayout(false, false, false, false, hldata::gameInfo(options_.game).weaponSlots).slot[0].w;
            const int iconWide = std::min(hldata::kWeaponIconWidth, slotWide - 6);
            SprFile sheet;
            const fs::path file = findGameFile(options_, "sprites/320hud1.spr");
            if (scripted ? put(ui / hldata::kWeaponIconsFile, weaponIcons(sources, iconWide))
                         : !file.empty() && sheet.load(file, why) &&
                               put(ui / hldata::kWeaponIconsFile, weaponIcons(sheet, iconWide)))
                result.icons = true;
            else
                result.warnings.push_back("the weapons' pictures were not made" +
                                          (why.empty() ? std::string() : ": " + why));
        }
        if (options_.game == hldata::kGameOpFor)
        {
            // The sniper rifle's sight up: its script's "zoom" crosshair
            // (sprites/ofch2.spr), a quarter of it as big as it is shown.
            std::vector<std::uint8_t> text;
            std::string ignored;
            const fs::path script = findGameFile(options_, kWeaponScripts[hldata::kWeaponSniper]);
            const HudPiece *piece = nullptr;
            std::vector<HudPiece> pieces;
            if (!script.empty() && readFile(script, text, ignored))
            {
                pieces = parseHudScript(std::string(text.begin(), text.end()));
                piece = hudPiece(pieces, "zoom", 320);
            }
            SprFile spr;
            const fs::path file = piece != nullptr ? findGameFile(options_, "sprites/" + piece->sprite + ".spr") : fs::path();
            CookedTexture scope;
            scope.width = scope.height = hldata::kScopeSize;
            if (!file.empty() && spr.load(file, why) && !spr.frames.empty() && piece->w == piece->h &&
                scopeQuarter(spriteFrameImage(spr, 0, false), piece->x, piece->y, piece->w, scope.texels, scope.palette))
            {
                const std::uint32_t hash = hldata::crc32(scope.texels.data(), static_cast<std::uint32_t>(scope.texels.size()));
                if (!put(ui / hldata::kScopeFile, packTexture(scope, hldata::kTexturePal4, hash)))
                    result.warnings.push_back("the sniper rifle's sight was not made: " + why);
            }
            else
                result.warnings.push_back("the sniper rifle's sight was not made" +
                                          (why.empty() ? std::string() : ": " + why));
            // Capture the Flag's pictures for the display: where the game's
            // hud.txt has them.
            std::vector<std::uint8_t> hudText;
            const fs::path hudScript = findGameFile(options_, "sprites/hud.txt");
            std::map<std::string, SprFile> ctfSheets;
            const auto sheetOf = [&](const std::string &name) -> const SprFile *
            {
                SprFile &sheet = ctfSheets[name];
                std::string unread;
                const fs::path at = findGameFile(options_, "sprites/" + name + ".spr");
                return !at.empty() && sheet.load(at, unread) && !sheet.frames.empty() ? &sheet : nullptr;
            };
            RgbaImage ctf;
            if (hudScript.empty() || !readFile(hudScript, hudText, ignored) ||
                !hudCtfPictures(parseHudScript(std::string(hudText.begin(), hudText.end())), sheetOf, ctf) ||
                !texture(ctf, TextureFormat::A3I5, hldata::kA3I5Colours, hldata::kTextureA3I5, hldata::kHudCtfFile))
                result.warnings.push_back("Capture the Flag's pictures for the display were not made");
        }
        if (options_.game == hldata::kGameHunger)
        {
            // Its rifles' sight up: the G36's script's "zoom" crosshair
            // (sprites/nmxhair1.spr; the other rifle's names the same), a
            // quarter of it as big as it is shown.
            std::vector<std::uint8_t> text;
            std::string ignored;
            const fs::path script = findGameFile(options_, kWeaponScripts[hldata::kWeaponHkg36]);
            const HudPiece *piece = nullptr;
            std::vector<HudPiece> pieces;
            if (!script.empty() && readFile(script, text, ignored))
            {
                pieces = parseHudScript(std::string(text.begin(), text.end()));
                piece = hudPiece(pieces, "zoom", 320);
            }
            SprFile spr;
            const fs::path file = piece != nullptr ? findGameFile(options_, "sprites/" + piece->sprite + ".spr") : fs::path();
            CookedTexture scope;
            scope.width = hldata::kThScopeWidth;
            scope.height = hldata::kThScopeHeight;
            if (!file.empty() && spr.load(file, why) && !spr.frames.empty() &&
                scopeQuarter(spriteFrameImage(spr, 0, false), piece->x, piece->y, piece->w, piece->h,
                             hldata::kThScopeAcross, hldata::kThScopeDown, scope.width, scope.height, scope.texels,
                             scope.palette))
            {
                const std::uint32_t hash = hldata::crc32(scope.texels.data(), static_cast<std::uint32_t>(scope.texels.size()));
                if (!put(ui / hldata::kThScopeFile, packTexture(scope, hldata::kTexturePal4, hash)))
                    result.warnings.push_back("the rifles' sight was not made: " + why);
            }
            else
                result.warnings.push_back("the rifles' sight was not made" + (why.empty() ? std::string() : ": " + why));
        }
        // (The marks shots and blood leave: each map's own sheet, with it.)
        {
            // The game's title, for the first map: the pieces its
            // sprites/hud.txt names (an expansion's own first: Opposing
            // Force's title_opposing and title_force; else title_half and
            // title_life), in the 320 set -- or, where the game's 320 sheet is
            // Half-Life's own and its 640 sheet is not (Blue Shift's: its
            // logo is only in its 640 set), the 640 pieces at half their size.
            std::vector<std::uint8_t> picture;
            if (titleFromHud(options_, picture, why) && put(ui / hldata::kTitleFile, picture))
                result.title = true;
            else
                result.warnings.push_back("the game's title was not made" + (why.empty() ? std::string() : ": " + why));
        }
        {
            // They Hunger's own picture for the touch screen, where Half-Life
            // has its lambda: its game.tga ("THEY HUNGER"). Only its own;
            // none for another game, whose pad keeps the lambda.
            bool made = false;
            if (options_.game == hldata::kGameHunger)
            {
                std::vector<std::uint8_t> bytes;
                RgbaImage picture;
                const fs::path file = findOwnFile(options_, "game.tga");
                made = !file.empty() && readFile(file, bytes, why) && readTga(bytes, picture, why) &&
                       put(ui / hldata::kEmblemFile, emblemPicture(picture));
                if (!made)
                    result.warnings.push_back("the game's picture for the touch screen was not made" +
                                              (why.empty() ? std::string() : ": " + why));
            }
            if (!made)
            {
                std::error_code ec;
                fs::remove(ui / hldata::kEmblemFile, ec);
            }
        }
        {
            // The spray logos: the game's logos/ folder (the player's own, as
            // on a PC), then what spraypaint.wad has that it has not.
            std::vector<NamedPicture> logos;
            std::set<std::string> named;
            const fs::path folder = findGameFile(options_, "logos");
            std::vector<fs::path> files;
            std::error_code ec;
            for (auto it = fs::directory_iterator(folder, ec); !folder.empty() && !ec && it != fs::directory_iterator();
                 it.increment(ec))
            {
                std::string extension = it->path().extension().string();
                for (char &c : extension)
                    c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                if (it->is_regular_file(ec) && extension == ".bmp")
                    files.push_back(it->path());
            }
            std::sort(files.begin(), files.end());
            int unread = 0;
            for (const fs::path &file : files)
            {
                std::string name = file.stem().string();
                for (char &c : name)
                    c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                NamedPicture logo;
                std::string ignored;
                if (!readBmp8(file, logo.picture, ignored))
                {
                    ++unread;
                    continue;
                }
                if (named.insert(name).second)
                {
                    logo.name = name;
                    logos.push_back(std::move(logo));
                }
            }
            WadFile paint;
            const fs::path wad = findGameFile(options_, "spraypaint.wad");
            if (!wad.empty() && paint.open(wad, why))
            {
                for (const std::string &name : paint.names())
                {
                    IndexedImage image;
                    std::string ignored;
                    if (named.count(name) != 0 || !paint.read(name, image, ignored))
                        continue;
                    named.insert(name);
                    logos.push_back(NamedPicture{name, toRgba(image, false)});
                }
            }
            if ((logos.empty() || !put(ui / hldata::kLogosFile, logoAtlas(logos))) && !ps2)
                result.warnings.push_back("the spray logos were not made: neither logos/ nor spraypaint.wad was read");
            if (unread > 0)
                result.warnings.push_back(std::to_string(unread) +
                                          " of the spray logos were not 8-bit bitmaps, and were left out");
            if (static_cast<int>(logos.size()) > hldata::kLogosMost)
                result.warnings.push_back("there are " + std::to_string(logos.size()) + " spray logos: the first " +
                                          std::to_string(hldata::kLogosMost) + " are kept");
        }
        {
            std::vector<std::uint8_t> lump;
            IndexedImage picture;
            const fs::path wad = findGameFile(options_, "cached.wad");
            if (!wad.empty() && readWadLump(wad, "LOADING", lump, why) && parseQPic(lump, picture, why) &&
                texture(loadingTexture(picture), TextureFormat::Tex4x4, 1024, 0, hldata::kLoadingFile))
                result.loading = true;
            else
                result.warnings.push_back("the loading picture was not made" +
                                          (why.empty() ? std::string() : ": " + why));
        }
        // The title screen as the game has it: its menu background, its
        // animated title, and the Valve intro played before it (the film's
        // pictures loose on the card, read as it plays; its sound as the
        // music's track kIntroTrack).
        {
            RgbaImage background;
            const auto find = [&](const std::string &relative) { return findGameFile(options_, relative); };
            // Who else a player may be seen as (HlCharacters.hpp).
            std::vector<std::string> clips, clipsDsi;
            {
                std::vector<ModelNeed> one;
                std::vector<Entity> dm(1);
                dm[0].pairs.emplace_back("classname", "info_player_deathmatch");
                addMultiplayerNeeds(dm, one);
                if (!one.empty())
                    clips = clipsDsi = one[0].clips;
                if (!one.empty())
                    clipsDsi.insert(clipsDsi.end(), one[0].dsiClips.begin(), one[0].dsiClips.end());
            }
            // ... each for a console with the game, and for one sent it (a
            // smaller skin); and the suit for a console sent the game to show
            // in its lobby, in a pose of its own.
            auto cookPerson = [&](const std::string &file, const std::vector<std::string> &own, int skinTexels,
                                  const fs::path &modelOut, const fs::path &skinOut, bool finest = false)
            {
                const fs::path found = findGameFile(options_, file);
                MdlFile mdl;
                CookedModel cooked;
                ModelCookReport modelReport;
                std::vector<std::uint8_t> bytes;
                std::string failed;
                ModelLean lean = finest ? ModelLean() : kGuestLean;
                lean.playerSkin = true;
                const bool read = !found.empty() && mdl.load(found, failed);
                if (madeForPs2())
                    mdl.gatherVersions();
                if (!read ||
                    !cookModel(mdl, own, cooked, modelReport, failed, skinTexels, finest, lean) ||
                    !writeModel(cooked, bytes, failed) || cooked.indexed.width == 0)
                {
                    // (Said: a player who would be seen as it is seen as the
                    // suit. Not of the PlayStation 2's, which has only some.)
                    if (found.empty() && ps2)
                        return;
                    result.warnings.push_back("the player model " + file + " was not made" +
                                              (found.empty()           ? std::string(": not found")
                                               : failed.empty()        ? std::string(": its skin is not one piece")
                                                                       : ": " + failed));
                    return;
                }
                CookedTexture skin;
                skin.width = cooked.indexed.width;
                skin.height = cooked.indexed.height;
                skin.texels = cooked.indexed.texels;
                for (int i = 0; i < 256; ++i)
                {
                    const auto *rgb = &cooked.indexed.palette[static_cast<std::size_t>(i * 3)];
                    const std::uint16_t colour =
                        static_cast<std::uint16_t>((rgb[0] >> 3) | ((rgb[1] >> 3) << 5) | ((rgb[2] >> 3) << 10));
                    skin.palette.push_back(static_cast<std::uint8_t>(colour & 0xFF));
                    skin.palette.push_back(static_cast<std::uint8_t>(colour >> 8));
                }
                std::error_code made;
                fs::create_directories(modelOut.parent_path(), made);
                writeFileAtomic(modelOut, bytes, failed);
                writeFileAtomic(skinOut, packTexture(skin, hldata::kTexturePal256 | hldata::kTextureRemapRuns, 0), failed);
            };
            for (int c = 1; c < hldata::characterTotal(); ++c)
            {
                const std::string name = hldata::characterFile(c);
                const std::string file = "models/player/" + name + "/" + name + ".mdl";
                cookPerson(file, clips, 128 * 128, stageDir() / "chr" / (name + ".hmd"), stageDir() / "chr" / (name + ".htx"));
                cookPerson(file, clips, 64 * 64, stageDir() / "chr" / ("g_" + name + ".hmd"), stageDir() / "chr" / ("g_" + name + ".htx"));
                cookPerson(file, clipsDsi, hldata::kFinePlayerSkinTexels, stageDir() / "chr" / (name + ".dsi.hmd"),
                           stageDir() / "chr" / (name + ".dsi.htx"), true);
            }
            const std::string suit = hldata::characterFile(0);
            cookPerson("models/player/" + suit + "/" + suit + ".mdl", {"look_idle"}, 64 * 64, stageDir() / "gst" / "lobby.hmd",
                       stageDir() / "gst" / "lobby.htx");
            // (An expansion's picture is its own: Half-Life's wide one -- its
            // HD layout and the tiles it names -- is not, and an expansion
            // without a layout of its own takes Half-Life's plain one, whose
            // tiles it has, as the game does.)
            const auto findMenu = [&](const std::string &relative)
            {
                if (options_.game != hldata::kGameHalfLife && lower(relative) == "resource/hd_backgroundlayout.txt")
                    return findOwnFile(options_, relative);
                return find(relative);
            };
            if (menuBackground(findMenu, background, why) &&
                texture(background, TextureFormat::Tex4x4, 1024, 0, hldata::kMenuFile))
                result.menu = true;
            else
                result.warnings.push_back("the menu's background was not made" +
                                          (why.empty() ? std::string() : ": " + why));
        }
        if (!hldata::gameInfo(options_.game).menuHasTitle)
        {
            std::vector<std::uint8_t> bytes;
            AviFile avi;
            // (Another game's animated title is not this one's: an expansion
            // without its own has none. A background that names the game
            // has none laid over it.)
            const fs::path file = hldata::gameInfo(options_.game).ownLogoOnly
                                      ? findOwnFile(options_, "media/logo.avi")
                                      : findGameFile(options_, "media/logo.avi");
            if (!file.empty() && readFile(file, bytes, why) && avi.load(bytes, why) &&
                put(ui / hldata::kLogoFile, logoFile(avi.frames, avi.frameMicros)))
                result.logo = true;
            else if (ps2)
            {
                // (Its title is one picture.)
                RgbaImage still;
                const fs::path picture = findOwnFile(options_, "media/logo.tga");
                result.logo = !picture.empty() && readFile(picture, bytes, why) && readTga(bytes, still, why) &&
                              put(ui / hldata::kLogoFile, logoFile({still}, 1000000));
            }
            else
                result.warnings.push_back("the animated title was not made" +
                                          (why.empty() ? std::string() : ": " + why));
        }
        if (!hldata::gameInfo(options_.game).valveIntro || ps2)
        {
            // (A game that opens on its title has no Valve intro, though
            // Half-Life's valve.avi is found under it: one made before, or
            // from the PC's in the place of the PlayStation 2's, is taken
            // off the card, film and sound.)
            std::error_code ec;
            char name[16];
            hldata::musicFileName(hldata::kIntroTrack, name, sizeof(name));
            fs::remove(cardDir() / hldata::kIntroFile, ec);
            fs::remove(cardDir() / "music" / name, ec);
        }
        else
        {
            std::vector<std::uint8_t> bytes;
            const fs::path file = findGameFile(options_, "media/valve.avi");
            const fs::path out = cardDir() / hldata::kIntroFile;
            if (!file.empty() && readFile(file, bytes, why))
            {
                const std::uint32_t source =
                    hldata::crc32(bytes.data(), static_cast<std::uint32_t>(bytes.size())) ^ hldata::kIntroVersion ^
                    encoder.version() * 131u;
                // (Made once: the same film is not made again.)
                std::vector<std::uint8_t> head;
                hldata::IntroHeader old{};
                std::error_code ec;
                bool same = false;
                if (std::FILE *f = std::fopen(out.string().c_str(), "rb"))
                {
                    same = std::fread(&old, sizeof(old), 1, f) == 1 && std::memcmp(old.magic, hldata::kIntroMagic, 4) == 0 &&
                           old.version == hldata::kIntroVersion && old.sourceHash == source;
                    std::fclose(f);
                }
                AviFile avi;
                if (same)
                {
                    result.intro = true;
                }
                else if (avi.load(bytes, why))
                {
                    // Where the film is picture: what is not black in any of
                    // its frames (it plays in the middle of a black frame).
                    int left = avi.width, top = avi.height, right = 0, bottom = 0;
                    for (const RgbaImage &frame : avi.frames)
                        for (int y = 0; y < frame.height; ++y)
                            for (int x = 0; x < frame.width; ++x)
                            {
                                const std::uint8_t *p = frame.at(x, y);
                                if (p[0] > 12 || p[1] > 12 || p[2] > 12)
                                {
                                    left = std::min(left, x);
                                    right = std::max(right, x + 1);
                                    top = std::min(top, y);
                                    bottom = std::max(bottom, y + 1);
                                }
                            }
                    if (right <= left || bottom <= top)
                    {
                        left = top = 0;
                        right = avi.width;
                        bottom = avi.height;
                    }
                    // As big as it is on a PC's 640x480 (two fifths, on the
                    // screen's 256), and no bigger than its texture.
                    const int cropW = right - left, cropH = bottom - top;
                    double scale = 256.0 / avi.width;
                    scale = std::min({scale, static_cast<double>(hldata::kIntroTextureSize) / cropW,
                                      static_cast<double>(hldata::kIntroTextureSize) / cropH});
                    const int pictureW = std::max(4, static_cast<int>(cropW * scale + 0.5));
                    const int pictureH = std::max(4, static_cast<int>(cropH * scale + 0.5));
                    // (Where it is on the screen: where it is in the film.)
                    const double screenScale = 256.0 / avi.width;
                    const int centreX = static_cast<int>((left + right) / 2.0 * screenScale);
                    const int centreY = static_cast<int>((top + bottom) / 2.0 * (192.0 / avi.height));
                    hldata::IntroHeader header{};
                    std::memcpy(header.magic, hldata::kIntroMagic, 4);
                    header.version = hldata::kIntroVersion;
                    header.frames = static_cast<std::uint16_t>(avi.frames.size());
                    header.frameMicros = avi.frameMicros;
                    header.frameBytes = hldata::kIntroFrameBytes;
                    header.paletteColours = hldata::kIntroPaletteColours;
                    header.textureSize = hldata::kIntroTextureSize;
                    header.pictureWidth = static_cast<std::uint16_t>(pictureW);
                    header.pictureHeight = static_cast<std::uint16_t>(pictureH);
                    header.pictureX = static_cast<std::uint16_t>(std::clamp(centreX - pictureW / 2, 0, 256 - pictureW));
                    header.pictureY = static_cast<std::uint16_t>(std::clamp(centreY - pictureH / 2, 0, 192 - pictureH));
                    header.sourceHash = source;
                    std::vector<std::uint8_t> film(sizeof(header) +
                                                   static_cast<std::size_t>(header.frames) * hldata::kIntroFrameBytes);
                    std::memcpy(film.data(), &header, sizeof(header));
                    bool ok = true;
                    for (std::size_t n = 0; n < avi.frames.size() && ok; ++n)
                    {
                        // Its picture, cut out and scaled, in the top left of
                        // a small square texture.
                        const RgbaImage &frame = avi.frames[n];
                        RgbaImage crop;
                        crop.width = cropW;
                        crop.height = cropH;
                        crop.rgba.resize(static_cast<std::size_t>(cropW) * cropH * 4);
                        for (int y = 0; y < cropH; ++y)
                            std::memcpy(crop.at(0, y), frame.at(left, top + y), static_cast<std::size_t>(cropW) * 4);
                        const RgbaImage scaled = resample(crop, pictureW, pictureH);
                        RgbaImage square;
                        square.width = square.height = hldata::kIntroTextureSize;
                        square.rgba.assign(static_cast<std::size_t>(square.width) * square.height * 4, 0);
                        for (std::size_t i = 3; i < square.rgba.size(); i += 4)
                            square.rgba[i] = 255;
                        for (int y = 0; y < pictureH; ++y)
                            std::memcpy(square.at(0, y), scaled.at(0, y), static_cast<std::size_t>(pictureW) * 4);
                        CookedTexture encoded;
                        ok = encoder.encode(square, hldata::kIntroPaletteColours, TextureFormat::Tex4x4, encoded, why) &&
                             encoded.texels.size() == hldata::kIntroTexelBytes &&
                             encoded.index.size() == hldata::kIntroIndexBytes &&
                             encoded.palette.size() <= static_cast<std::size_t>(hldata::kIntroPaletteColours) * 2;
                        if (!ok)
                            break;
                        std::uint8_t *at = film.data() + sizeof(header) + n * hldata::kIntroFrameBytes;
                        std::memcpy(at, encoded.texels.data(), encoded.texels.size());
                        std::memcpy(at + hldata::kIntroTexelBytes, encoded.index.data(), encoded.index.size());
                        std::memcpy(at + hldata::kIntroTexelBytes + hldata::kIntroIndexBytes, encoded.palette.data(),
                                    encoded.palette.size());
                    }
                    // Its sound: the music's way (the same both sides).
                    if (ok && !avi.samples.empty() && avi.sampleRate > 0)
                    {
                        std::vector<std::int16_t> mono = avi.samples;
                        if (avi.channels == 2)
                        {
                            mono.clear();
                            for (std::size_t i = 0; i + 1 < avi.samples.size(); i += 2)
                                mono.push_back(static_cast<std::int16_t>((avi.samples[i] + avi.samples[i + 1]) / 2));
                        }
                        char name[16];
                        hldata::musicFileName(hldata::kIntroTrack, name, sizeof(name));
                        const fs::path music = cardDir() / "music";
                        fs::create_directories(music, ec);
                        ok = writeFileAtomic(music / name, encodeMusicStereo(mono, mono, avi.sampleRate), why);
                    }
                    if (ok && writeFileAtomic(out, film, why))
                        result.intro = true;
                }
            }
            if (!result.intro)
                result.warnings.push_back("the Valve intro was not made" + (why.empty() ? std::string() : ": " + why));
        }
        std::error_code ec;
        fs::remove_all(temp, ec);
        return result;
    }

    MapResult Converter::cookOneSafely(const std::string &name, const std::atomic<bool> *cancel)
    {
        // (Given one, this map's own stop: a program that cooks it alone.
        // Not given, cookMaps' holds, as it was.)
        struct Holding
        {
            const std::atomic<bool> *&held;
            const std::atomic<bool> *was;
            const std::atomic<bool> *wasFlag;
            ~Holding()
            {
                held = was;
                stopFlag().store(wasFlag, std::memory_order_release);
            }
        } holding{cancel_, cancel_, stopFlag().load(std::memory_order_acquire)};
        if (cancel != nullptr)
            cancel_ = cancel;
        // (And for the long loops inside the cook: Stop.hpp.)
        stopFlag().store(cancel_, std::memory_order_release);
        // (One map's failure is that map's: it is left out, and the others
        // go on. What a map can throw -- a file too big for memory, a value
        // out of range -- must not end the whole run, nor the installer.)
        MapResult result;
        try
        {
            result = cookMap(name);
            if (result.ok && cancel_ != nullptr && cancel_->load())
            {
                result.ok = false;
                result.error = "stopped";
            }
            if (result.ok)
                packInto(result);
        }
        catch (const std::exception &e)
        {
            result = MapResult{};
            result.name = name;
            result.error = std::string("the converter failed on it: ") + e.what();
        }
        catch (...)
        {
            result = MapResult{};
            result.name = name;
            result.error = "the converter failed on it";
        }
        return result;
    }

    int Converter::cookMaps(const std::vector<std::string> &names,
                            const std::function<void(std::size_t, const std::string &)> &progress,
                            const std::function<void(const MapResult &)> &done,
                            const std::atomic<bool> *cancel, std::string &error,
                            const std::function<MapResult(const std::string &)> &cookOne,
                     const std::vector<std::string> &drop)
    {
        int failed = 0;
        const auto say = [&](const char *what)
        {
            if (options_.status)
                options_.status(what);
        };
        const auto cancelled = [&]() { return cancel != nullptr && cancel->load(); };
        struct Holding
        {
            const std::atomic<bool> *&held;
            ~Holding()
            {
                held = nullptr;
                stopFlag().store(nullptr, std::memory_order_release);
            }
        } holding{cancel_};
        cancel_ = cancel;
        stopFlag().store(cancel, std::memory_order_release);
        say("Preparing what all the maps share");
        startStageOfAddon();
        common_ = cookCommon();
        // (What it read is not what the maps read: let go.)
        forgetReadFiles();
        if (cancelled())
            return failed;
        {
            // (Of the card's maps: what it had that the stage has not got
            // is kept, for the archive made again at the end.)
            const std::vector<std::string> maps = cardMaps();
            PackReport report;
            std::string why;
            if (!packCommon(stageDir(), cardDir(), options_.compress, report, why, &maps))
                common_.warnings.push_back("the common archive was not made: " + why);
        }
        // Process several maps at once: as many as the computer is good for,
        // and each begun only if there is memory for it by then.
        const WorkPlan plan = planWork(thisComputer(), options_.jobs, names.size());
        const unsigned jobs = plan.maps;
        setMapThreads(plan.each);
        MapTurns turns;
        std::atomic<std::size_t> next{0};
        std::atomic<int> failedCount{0};
        std::mutex callbacks;
        auto work = [&]()
        {
            for (;;)
            {
                if (next.load() >= names.size() || !turns.begin(cancel))
                    break;
                const struct Turn
                {
                    MapTurns &turns;
                    ~Turn() { turns.end(); }
                } turn{turns};
                const std::size_t i = next.fetch_add(1);
                if (i >= names.size() || (cancel != nullptr && cancel->load()))
                    break;
                if (progress)
                {
                    const std::lock_guard<std::mutex> lock(callbacks);
                    progress(i, names[i]);
                }
                MapResult result = cookOne ? cookOne(names[i]) : cookOneSafely(names[i]);
                if (!result.ok)
                    ++failedCount;
                if (done)
                {
                    const std::lock_guard<std::mutex> lock(callbacks);
                    done(result);
                }
            }
        };
        if (jobs <= 1)
            work();
        else
        {
            std::vector<std::thread> pool;
            for (unsigned n = 0; n < jobs; ++n)
                pool.emplace_back(work);
            for (std::thread &thread : pool)
                thread.join();
        }
        failed += failedCount.load();
        if (cancelled())
            return failed;
        // (The card to have these maps alone: the others go, now that these
        // are there.)
        if (!drop.empty())
        {
            say("Taking the other maps off the card");
            forgetMaps(drop);
        }
        if (!finishCard(error))
            return failed + 1;
        return failed;
    }

    std::vector<std::string> Converter::cardMaps() const
    {
        std::vector<std::string> names;
        std::error_code ec;
        for (auto it = fs::directory_iterator(cardDir() / "maps", ec); !ec && it != fs::directory_iterator();
             it.increment(ec))
        {
            if (it->path().extension() == ".npac")
                names.push_back(it->path().stem().string());
        }
        std::sort(names.begin(), names.end());
        return names;
    }

    int Converter::forgetMaps(const std::vector<std::string> &names)
    {
        int gone = 0;
        std::error_code ec;
        for (const std::string &asked : names)
        {
            const std::string name = lower(asked);
            // (A map's name, not a path.)
            if (name.empty() || name.find_first_of("/\\:") != std::string::npos || name == "." || name == "..")
                continue;
            gone += fs::remove(cardDir() / "maps" / (name + ".npac"), ec) ? 1 : 0;
            // Its streams for a console with no card: <map>.hgs, .dsi.hgs,
            // .dsi.bank (another map's start with its own name).
            std::vector<fs::path> air;
            for (auto it = fs::directory_iterator(cardDir() / "air", ec); !ec && it != fs::directory_iterator();
                 it.increment(ec))
            {
                if (it->path().filename().string().rfind(name + ".", 0) == 0)
                    air.push_back(it->path());
            }
            ec.clear();
            for (const fs::path &file : air)
                fs::remove(file, ec);
            // (Its level in the stage, or packing the stage again would
            // put it back: the rest of what was cooked is kept, for a cook
            // to come.)
            fs::remove(stageDir() / "maps" / (name + ".hlm"), ec);
            fs::remove(stageDir() / "maps" / (name + ".dsneed"), ec);
        }
        return gone;
    }

    int Converter::removeMaps(const std::vector<std::string> &names, std::string &error)
    {
        const int gone = forgetMaps(names);
        return finishCard(error) ? gone : -1;
    }

    void Converter::dropUnusedMusic()
    {
        // The tracks the card's maps start (and the intro's and the
        // title's): the rest of the music folder goes, as the maps that
        // started it have.
        std::set<int> used{hldata::kIntroTrack, hldata::kTitleTrack};
        bool readAll = true;
        for (const std::string &name : cardMaps())
        {
            std::vector<std::uint8_t> level;
            std::string ignored;
            std::size_t archiveBytes = 0;
            hldata::LevelView view;
            if ((!readFile(stageDir() / "maps" / (name + ".hlm"), level, ignored) &&
                 !unpackLevel(cardDir() / "maps" / (name + ".npac"), level, archiveBytes, ignored)) ||
                view.open(level.data(), static_cast<std::uint32_t>(level.size())) != hldata::LevelError::Ok)
            {
                readAll = false;
                continue;
            }
            for (std::uint32_t i = 0; i < view.logicCount; ++i)
            {
                if (view.logic[i].kind == static_cast<std::uint8_t>(hldata::LogicKind::Music))
                    used.insert(static_cast<int>(view.logic[i].extra[0]));
            }
        }
        // (A level that could not be read may want any of them.)
        if (!readAll)
            return;
        std::vector<fs::path> spare;
        std::error_code ec;
        for (auto it = fs::directory_iterator(cardDir() / "music", ec); !ec && it != fs::directory_iterator();
             it.increment(ec))
        {
            const std::string file = it->path().filename().string();
            int track = 0;
            if (file.size() == 11 && file.rfind("track", 0) == 0 && file.compare(7, 4, ".hsd") == 0 &&
                std::isdigit(static_cast<unsigned char>(file[5])) && std::isdigit(static_cast<unsigned char>(file[6])))
                track = (file[5] - '0') * 10 + (file[6] - '0');
            if (track != 0 && used.count(track) == 0)
                spare.push_back(it->path());
        }
        ec.clear();
        for (const fs::path &file : spare)
            fs::remove(file, ec);
    }

    namespace
    {
        /// The add-on the stage was made with, and the one the common
        /// archive was: a file each, in the stage.
        constexpr const char *kStageAddon = "addon.stage";
        constexpr const char *kCommonAddon = "addon.common";

        bool saysAddon(const fs::path &file, const std::string &now)
        {
            std::vector<std::uint8_t> was;
            std::string ignored;
            return readFile(file, was, ignored) && std::string(was.begin(), was.end()) == now;
        }

        void sayAddon(const fs::path &file, const std::string &now)
        {
            std::error_code ec;
            std::string ignored;
            fs::create_directories(file.parent_path(), ec);
            writeFileAtomic(file, std::vector<std::uint8_t>(now.begin(), now.end()), ignored);
        }

        std::string packsSaid(const ConvertOptions &options)
        {
            std::string said = addonStamp(options.addonDir);
            for (const fs::path *hd : {&options.hdDir, &options.baseHdDir})
            {
                if (!hd->empty())
                    said += " hd " + addonStamp(*hd);
            }
            // (The PlayStation 2 version's files have the PC's names.)
            if (isPs2Copy(options.gameDir))
                said += said.empty() ? "ps2" : " ps2";
            return said.empty() ? std::string("none") : said;
        }
    }

    void Converter::startStageOfAddon()
    {
        const fs::path stage = stageDir();
        const std::string now = packsSaid(options_);
        std::error_code ec;
        // (One that says nothing, but Decay's, is from before there was a
        // choice: made with none.)
        const bool silent = options_.game != hldata::kGameDecay && !fs::exists(stage / kStageAddon, ec);
        if (silent && now == "none")
            return;
        if (saysAddon(stage / kStageAddon, now))
            return;
        // (Never the card's own folder, were the two one.)
        if (fs::exists(stage, ec) && !fs::equivalent(stage, cardDir(), ec))
            fs::remove_all(stage, ec);
        sayAddon(stage / kStageAddon, now);
    }

    void Converter::dropCommonOfOldAddon(const std::vector<std::string> &maps)
    {
        // (The stage's own word: maps may be taken off with no game folder.)
        std::vector<std::uint8_t> said;
        std::string ignored;
        if (!readFile(stageDir() / kStageAddon, said, ignored))
            return;
        const std::string now(said.begin(), said.end());
        if (saysAddon(stageDir() / kCommonAddon, now))
            return;
        std::error_code ec;
        for (const std::string &map : maps)
        {
            if (fs::exists(stageDir() / "maps" / (map + ".hlm"), ec))
                continue;
            common_.warnings.push_back("the models in use have changed, and " + map +
                                       " is still as it was before: convert every map again");
            return;
        }
        fs::remove(cardDir() / "common.npac", ec);
        sayAddon(stageDir() / kCommonAddon, now);
    }

    void Converter::sayMissingSkins(const PackReport &report)
    {
        if (!options_.textures || report.missingSkins.empty())
            return;
        std::string names;
        for (const std::string &skin : report.missingSkins)
            names += (names.empty() ? "" : ", ") + skin;
        common_.warnings.push_back("weapons that will be drawn white, their pictures not in the stage: " + names);
    }

    bool Converter::finishCard(std::string &error)
    {
        const auto say = [&](const char *what)
        {
            if (options_.status)
                options_.status(what);
        };
        say("Packing what all the maps share");
        // (Again, now that the maps are: what their people say is in it --
        // the card's maps', whichever run cooked them.)
        const std::vector<std::string> maps = cardMaps();
        dropCommonOfOldAddon(maps);
        {
            PackReport report;
            std::string why;
            if (!packCommon(stageDir(), cardDir(), options_.compress, report, why, &maps))
                common_.warnings.push_back("the common archive was not made: " + why);
            sayMissingSkins(report);
        }
        say("Packing the maps for Download Play");
        if (options_.game == hldata::kGameDecay)
        {
            // (Its missions are copied to the partner's SD card as they are on
            // this one, never sent as they are played: what the lobby shows
            // is all there is to pack.)
            PackReport report;
            std::string why;
            if (!packAirCommon(stageDir(), cardDir(), report, why))
                common_.warnings.push_back("the air common archive was not made: " + why);
        }
        else if (hldata::gameInfo(options_.game).multiplayer)
            packAirGroups();
        dropUnusedMusic();
        writeIcon();
        say("Writing the list of maps");
        // (Nothing after this reads them again.)
        forgetReadFiles();
        return writeManifest(error);
    }

    int Converter::packAll(const std::function<void(const MapResult &)> &done, std::string &error)
    {
        int failed = 0;
        PackReport commonReport;
        std::string why;
        const std::vector<std::string> onCard = cardMaps();
        dropCommonOfOldAddon(onCard);
        if (!packCommon(stageDir(), cardDir(), options_.compress, commonReport, why, &onCard))
            common_.warnings.push_back("the common archive was not made: " + why);
        sayMissingSkins(commonReport);
        std::vector<std::string> names;
        std::error_code ec;
        for (auto it = fs::directory_iterator(stageDir() / "maps", ec);
             !ec && it != fs::directory_iterator(); it.increment(ec))
        {
            if (it->path().extension() == ".hlm")
                names.push_back(it->path().stem().string());
        }
        std::sort(names.begin(), names.end());
        for (const std::string &name : names)
        {
            MapResult result;
            result.name = name;
            result.ok = true;
            packInto(result);
            if (!result.ok)
                ++failed;
            if (done)
                done(result);
        }
        if (!finishCard(error))
            return failed + 1;
        return failed;
    }

    void Converter::writeIcon()
    {
        // (No game folder -- maps taken off, or packed again -- : the icon
        // it has stays.)
        if (options_.gameDir.empty())
            return;
        const fs::path to = cardDir() / hldata::kIconFile;
        std::error_code ec;
        std::string why;
        DsIcon icon;
        const bool made = gameIcon(options_.game, options_.gameDir, options_.baseDir, icon, why);
        if (!why.empty())
            common_.warnings.push_back("a picture for the game's icon was not used: " + why);
        if (!made)
        {
            // (None: the ROM keeps its own. One an earlier run left goes.)
            fs::remove(to, ec);
            return;
        }
        if (!writeFileAtomic(to, std::vector<std::uint8_t>(icon.begin(), icon.end()), why))
            common_.warnings.push_back("the game's icon was not written: " + why);
    }

    bool Converter::writeManifest(std::string &error) const
    {
        // The manifest is rebuilt from what is ACTUALLY on the card, not from
        // what this run did: a run of one map must not forget the hundred an
        // earlier run cooked, and a cancelled run must not list maps it never
        // reached. Each level's own header is the source.
        hldata::Manifest manifest;
        manifest.converterVersion = kConverterVersion;
        const fs::path dir = cardDir();
        std::string previousStart, previousTitle;
        // (Whether the start it had was chosen: the game's own start map was
        // there too, and it started elsewhere. Else it was only what there
        // was -- an Uplink-only card's hldemo1 -- and gives way to the
        // game's own once that is there.)
        bool previousChosen = false;
        // (What it said of each map, for what this run has not reckoned
        // again: a map on the card cooked with another stage.)
        hldata::Manifest previous;
        {
            std::vector<std::uint8_t> old;
            std::string ignored;
            if (readFile(dir / "manifest.bin", old, ignored) &&
                hldata::readManifest(old.data(), old.size(), previous) ==
                    hldata::ManifestError::Ok)
            {
                previousStart = previous.startMap;
                previousTitle = previous.title;
                previousChosen = previous.game == options_.game &&
                                 previous.find(hldata::gameInfo(options_.game).startMap) != nullptr;
            }
        }

        std::error_code ec;
        for (auto it = fs::directory_iterator(dir / "maps", ec);
             !ec && it != fs::directory_iterator(); it.increment(ec))
        {
            if (it->path().extension() != ".npac")
                continue;
            std::vector<std::uint8_t> bytes;
            std::string ignored;
            std::size_t archiveBytes = 0;
            hldata::LevelView view;
            // Every member inflated, the level put together and its
            // checksum taken: an archive that does not come back whole is
            // not listed, so the DS never offers a map it would then refuse.
            if (!unpackLevel(it->path(), bytes, archiveBytes, ignored) ||
                view.open(bytes.data(), static_cast<std::uint32_t>(bytes.size())) !=
                    hldata::LevelError::Ok)
                continue;
            hldata::ManifestMap map;
            map.name = it->path().stem().string();
            map.levelBytes = static_cast<std::uint32_t>(bytes.size());
            map.archiveBytes = static_cast<std::uint32_t>(archiveBytes);
            map.worstPolygons = view.header->worstPolygons;
            map.worstVertices = view.header->worstVertices;
            map.textureCount = static_cast<std::uint16_t>(view.textureCount);
            // (Capture the Flag's places, if it has more: its match is
            // played from those.)
            int ctfSpawns = 0;
            for (std::uint32_t e = 0; e < view.entityCount; ++e)
            {
                if (view.entities[e].classId == static_cast<std::uint16_t>(hldata::EntityClass::InfoPlayerDeathmatch) &&
                    map.spawns < 255)
                    ++map.spawns;
                // (Decay's: its missions are played by two, each with a start.)
                if (options_.game == hldata::kGameDecay && map.spawns < 255 &&
                    view.entities[e].classId == static_cast<std::uint16_t>(hldata::EntityClass::InfoPlayerStart))
                    ++map.spawns;
                ctfSpawns += view.entities[e].classId == static_cast<std::uint16_t>(hldata::EntityClass::CtfSpawn);
            }
            if (ctfSpawns > map.spawns)
                map.spawns = static_cast<std::uint8_t>(ctfSpawns < 255 ? ctfSpawns : 255);
            // (Whether a DS has the room for it: what the cook reckoned.)
            {
                std::vector<std::uint8_t> word;
                std::string none;
                std::uint32_t need = 0;
                if (readFile(stageDir() / "maps" / (map.name + ".dsneed"), word, none) && word.size() == 4)
                    std::memcpy(&need, word.data(), 4);
                else if (const hldata::ManifestMap *was = previous.find(map.name))
                {
                    map.dsFits = was->dsFits;
                    map.dsSpareKb = was->dsSpareKb;
                }
                if (need != 0 || previous.find(map.name) == nullptr)
                    map.dsFits = need <= hldata::kDsMapHeap;
                // (And how much it leaves over, for a DS going online:
                // HlManifest.hpp's dsSpareKb.)
                if (need != 0)
                {
                    const long spare = (static_cast<long>(hldata::kDsMapHeap) - static_cast<long>(need)) / 1024;
                    map.dsSpareKb = static_cast<std::uint16_t>(spare < 0 ? 0 : (spare > 0xFFFE ? 0xFFFE : spare));
                }
            }
            // (What it is sent as to a console with no card, if anything.)
            const fs::path air = dir / "air" / (map.name + ".hgs");
            std::error_code missing;
            if (fs::is_regular_file(air, missing))
            {
                map.airBytes = static_cast<std::uint32_t>(fs::file_size(air, missing));
                const auto guest = common_.guestByMap.find(map.name);
                if (guest != common_.guestByMap.end())
                {
                    map.guestPeakBytes = guest->second.peak;
                    map.guestFits = guest->second.fits;
                }
                else if (const hldata::ManifestMap *was = previous.find(map.name))
                {
                    map.guestPeakBytes = was->guestPeakBytes;
                    map.guestFits = was->guestFits;
                }
                map.airGroup = static_cast<std::uint8_t>(
                    map.name.rfind("t0a0", 0) == 0 ? hldata::AirGroup::Hazard
                    : map.name.rfind("hldemo", 0) == 0 ? hldata::AirGroup::Uplink
                    : map.name.rfind("ofboot", 0) == 0 ? hldata::AirGroup::BootCamp
                                                       : hldata::AirGroup::Match);
            }
            manifest.maps.push_back(std::move(map));
        }
        std::sort(manifest.maps.begin(), manifest.maps.end(),
                  [](const hldata::ManifestMap &a, const hldata::ManifestMap &b)
                  { return a.name < b.name; });
        for (const hldata::ManifestMap &map : manifest.maps)
            manifest.dsSpareKb.push_back(map.dsSpareKb);
        manifest.airBaseBytes.assign(static_cast<std::size_t>(hldata::AirGroup::Count), 0);
        for (int g = 1; g < static_cast<int>(hldata::AirGroup::Count); ++g)
        {
            std::error_code missing;
            const fs::path base = dir / "air" / (std::string(hldata::kAirGroupNames[g]) + ".base.hgs");
            if (fs::is_regular_file(base, missing))
                manifest.airBaseBytes[static_cast<std::size_t>(g)] =
                    static_cast<std::uint32_t>(fs::file_size(base, missing));
        }

        // Which game, by the name its folder gives it (liblist.gam's).
        manifest.game = options_.game;
        // (Whose maps; packed again with no game folder, as they were.)
        manifest.edition = options_.gameDir.empty() ? previous.edition : options_.edition;
        if (manifest.edition == hldata::kEditionPc)
            manifest.format = hldata::kManifestPcVersion;
        // (Packed again with no game folder: the name it had.)
        manifest.title = gameTitle(options_.gameDir);
        if (manifest.title.empty())
            manifest.title = previousTitle;

        // The start map: what was asked for, else what was chosen before,
        // else the game's first map, else what it was, else whatever there is.
        const std::string own = hldata::gameInfo(options_.game).startMap;
        for (const std::string &candidate :
             {lower(options_.startMap), previousChosen ? previousStart : std::string(), own, previousStart})
        {
            if (!candidate.empty() && manifest.find(candidate) != nullptr)
            {
                manifest.startMap = candidate;
                break;
            }
        }
        if (manifest.startMap.empty() && !manifest.maps.empty())
            manifest.startMap = manifest.maps.front().name;

        // (No map left: no list, which would name maps that are gone.)
        if (manifest.maps.empty())
        {
            std::error_code gone;
            fs::remove(dir / "manifest.bin", gone);
            return true;
        }
        if (!writeFileAtomic(dir / "manifest.bin", hldata::writeManifest(manifest), error))
            return false;
        return true;
    }
    const char *cdTrackFile(int track)
    {
        static const char *const kFiles[] = {
            "half-life01.mp3", "prospero01.mp3", "half-life12.mp3", "half-life07.mp3", "half-life10.mp3",  //  2..6
            "suspense01.mp3",  "suspense03.mp3", "half-life09.mp3", "half-life02.mp3", "half-life13.mp3",  //  7..11
            "half-life04.mp3", "half-life15.mp3", "half-life14.mp3", "half-life16.mp3", "suspense02.mp3",  // 12..16
            "half-life03.mp3", "half-life08.mp3", "prospero02.mp3", "half-life05.mp3", "prospero04.mp3",   // 17..21
            "half-life11.mp3", "half-life06.mp3", "prospero03.mp3", "half-life17.mp3", "prospero05.mp3",   // 22..26
            "suspense05.mp3",  "suspense07.mp3"};                                                         // 27..28
        const int at = track - 2;
        return at >= 0 && at < static_cast<int>(sizeof(kFiles) / sizeof(kFiles[0])) ? kFiles[at] : nullptr;
    }

    std::string chapterOf(const std::string &map, const std::vector<std::pair<std::string, std::string>> &titled)
    {
        // (Uplink's maps name no chapter, and the map sorted before them is
        // the game's last chapter's: they are Uplink.)
        if (map.rfind("hldemo", 0) == 0)
            return "UPLINK";
        const std::string head = map.substr(0, 4);
        std::string like, likeFirst, before;
        for (const auto &[name, title] : titled)
        {
            if (name.substr(0, 4) == head)
            {
                if (likeFirst.empty())
                    likeFirst = title;
                if (name <= map)
                    like = title;
            }
            if (name <= map)
                before = title;
        }
        if (!like.empty())
            return like;
        if (!likeFirst.empty())
            return likeFirst;
        if (!before.empty())
            return before;
        // (The game's first maps name none: their chapter's title is shown
        // by the ride itself.)
        return map.rfind("c0a0", 0) == 0 ? "C0A0TITLE" : std::string();
    }

    hldata::GameId gameOfFolder(const std::filesystem::path &gameDir)
    {
        const fs::path dir = gameDir.has_filename() ? gameDir : gameDir.parent_path();
        const hldata::GameId game = hldata::gameFromFolder(dir.filename().string().c_str());
        return game < hldata::kGameCount ? game : hldata::kGameHalfLife;
    }

    std::filesystem::path baseFolder(const std::filesystem::path &gameDir)
    {
        const fs::path dir = gameDir.has_filename() ? gameDir : gameDir.parent_path();
        return findNoCase(dir.parent_path(), "valve");
    }

    std::string gameTitle(const std::filesystem::path &gameDir)
    {
        std::vector<std::uint8_t> bytes;
        std::string ignored;
        const fs::path file = findNoCase(gameDir, "liblist.gam");
        if (file.empty() || !readFile(file, bytes, ignored))
            return std::string();
        const std::string text(bytes.begin(), bytes.end());
        // Lines of `key "value"`: the one whose key is game.
        for (std::size_t at = 0; at < text.size();)
        {
            std::size_t end = text.find('\n', at);
            if (end == std::string::npos)
                end = text.size();
            const std::string line = text.substr(at, end - at);
            at = end + 1;
            std::size_t k = line.find_first_not_of(" \t");
            if (k == std::string::npos || lower(line.substr(k, 4)) != "game" ||
                (line.size() > k + 4 && line[k + 4] != ' ' && line[k + 4] != '\t' && line[k + 4] != '"'))
                continue;
            const std::size_t open = line.find('"', k + 4);
            const std::size_t close = open == std::string::npos ? open : line.find('"', open + 1);
            if (close != std::string::npos)
                return line.substr(open + 1, close - open - 1);
        }
        return std::string();
    }

    std::filesystem::path addonFolder(const std::filesystem::path &gameDir)
    {
        const fs::path dir = gameDir.has_filename() ? gameDir : gameDir.parent_path();
        if (dir.empty() || gameOfFolder(dir) != hldata::kGameDecay)
            return fs::path();
        const fs::path found = findNoCase(dir.parent_path(), dir.filename().string() + "_addon");
        std::error_code ec;
        return !found.empty() && fs::is_directory(found, ec) ? found : fs::path();
    }

    std::filesystem::path hdFolder(const std::filesystem::path &gameDir)
    {
        const fs::path dir = gameDir.has_filename() ? gameDir : gameDir.parent_path();
        const std::string name = lower(dir.filename().string());
        if (name != "valve" && name != "bshift" && name != "gearbox")
            return fs::path();
        const fs::path found = findNoCase(dir.parent_path(), dir.filename().string() + "_hd");
        std::error_code ec;
        return !found.empty() && fs::is_directory(found / "models", ec) ? found : fs::path();
    }

    std::string packsStamp(const std::filesystem::path &gameDir, bool addon, bool hd)
    {
        std::string said = addon ? addonStamp(addonFolder(gameDir)) : std::string();
        if (hd)
        {
            const fs::path own = hdFolder(gameDir);
            const fs::path base = gameOfFolder(gameDir) == hldata::kGameHalfLife ? fs::path() : hdFolder(baseFolder(gameDir));
            for (const fs::path *folder : {&own, &base})
            {
                if (!folder->empty())
                    said += (said.empty() ? "hd " : " hd ") + addonStamp(*folder);
            }
        }
        return said;
    }

    std::string addonStamp(const std::filesystem::path &addonDir)
    {
        if (addonDir.empty())
            return std::string();
        std::uint64_t files = 0, bytes = 0;
        long long newest = 0;
        std::error_code ec;
        for (auto it = fs::recursive_directory_iterator(addonDir, ec); !ec && it != fs::recursive_directory_iterator();
             it.increment(ec))
        {
            std::error_code one;
            if (!it->is_regular_file(one))
                continue;
            ++files;
            bytes += it->file_size(one);
            newest = std::max(newest, static_cast<long long>(std::chrono::duration_cast<std::chrono::seconds>(
                                                                 it->last_write_time(one).time_since_epoch())
                                                                 .count()));
        }
        return "addon " + std::to_string(files) + " " + std::to_string(bytes) + " " + std::to_string(newest);
    }

    std::vector<std::filesystem::path> gameFolders(const ConvertOptions &options)
    {
        std::vector<fs::path> out;
        for (const fs::path *folder : {&options.addonDir, &options.languageDir, &options.gameDir, &options.baseLanguageDir, &options.baseDir})
        {
            if (!folder->empty() && std::find(out.begin(), out.end(), *folder) == out.end())
                out.push_back(*folder);
        }
        return out;
    }

    std::vector<std::string> gameLanguages(const std::filesystem::path &gameDir)
    {
        std::vector<std::string> out;
        const fs::path dir = gameDir.has_filename() ? gameDir : gameDir.parent_path();
        const std::string prefix = lower(dir.filename().string()) + "_";
        std::error_code ec;
        for (auto it = fs::directory_iterator(dir.parent_path(), ec); !ec && it != fs::directory_iterator();
             it.increment(ec))
        {
            const std::string name = it->path().filename().string();
            const std::string low = lower(name);
            if (!it->is_directory(ec) || low.size() <= prefix.size() || low.compare(0, prefix.size(), prefix) != 0)
                continue;
            if (findNoCase(it->path(), "titles.txt").empty() && findNoCase(it->path(), "resource/" + name + ".txt").empty())
                continue;
            out.push_back(low.substr(prefix.size()));
        }
        std::sort(out.begin(), out.end());
        return out;
    }

    std::filesystem::path languageFolder(const std::filesystem::path &gameDir, const std::string &language)
    {
        const std::string wanted = lower(language);
        for (const std::string &found : gameLanguages(gameDir))
        {
            if (found == wanted)
            {
                const fs::path dir = gameDir.has_filename() ? gameDir : gameDir.parent_path();
                return findNoCase(dir.parent_path(), dir.filename().string() + "_" + found);
            }
        }
        return fs::path();
    }

    bool chooseLanguage(ConvertOptions &options, const std::string &language)
    {
        options.languageDir.clear();
        options.baseLanguageDir.clear();
        if (language.empty() || lower(language) == "english")
            return true;
        options.languageDir = languageFolder(options.gameDir, language);
        if (gameOfFolder(options.gameDir) != hldata::kGameHalfLife)
        {
            const fs::path base = options.baseDir.empty() ? baseFolder(options.gameDir) : options.baseDir;
            if (!base.empty())
                options.baseLanguageDir = languageFolder(base, language);
        }
        return !options.languageDir.empty() || !options.baseLanguageDir.empty();
    }

    std::vector<std::pair<std::string, std::string>> chapterTitles(const std::filesystem::path &gameDir,
                                                                   const TitlesBook *titles)
    {
        std::vector<std::pair<std::string, std::string>> out;
        std::error_code ignored;
        const fs::path maps = findNoCase(gameDir, "maps");
        if (maps.empty())
            return out;
        for (const auto &entry : fs::directory_iterator(maps, ignored))
        {
            if (lower(entry.path().extension().string()) != ".bsp")
                continue;
            // The map's entities are a text at the place its first lump
            // says; the world is the first of them.
            std::vector<std::uint8_t> bytes;
            std::string why;
            if (!readFile(entry.path(), bytes, why) || bytes.size() < 12)
                continue;
            // (Blue Shift's maps have their first two lumps the other way
            // round: the entities are the one that starts with a brace.)
            if (bytes.size() < 20)
                continue;
            std::string text;
            for (int lump = 0; lump < 2 && text.empty(); ++lump)
            {
                std::uint32_t at = 0, length = 0;
                std::memcpy(&at, bytes.data() + 4 + 8 * lump, 4);
                std::memcpy(&length, bytes.data() + 8 + 8 * lump, 4);
                if (at > bytes.size() || length > bytes.size() - at || length == 0 || bytes[at] != '{')
                    continue;
                text.assign(bytes.begin() + at, bytes.begin() + at + length);
            }
            if (text.empty())
                continue;
            const std::size_t end = text.find("}");
            const std::string world = text.substr(0, end);
            const std::size_t key = world.find("\"chaptertitle\"");
            if (key == std::string::npos)
                continue;
            const std::size_t open = world.find('"', key + 14);
            const std::size_t close = open == std::string::npos ? open : world.find('"', open + 1);
            if (close == std::string::npos)
                continue;
            std::string title = world.substr(open + 1, close - open - 1);
            // (One that says nothing opens no chapter.)
            const Title *said = titles != nullptr ? titles->find(title) : nullptr;
            bool blank = said == nullptr;
            if (said != nullptr)
            {
                blank = true;
                for (char c : said->text)
                    blank = blank && (c == ' ' || c == '\n' || c == '\r' || c == '\t');
            }
            if (title.empty() || blank)
                continue;
            std::string name = entry.path().stem().string();
            for (char &c : name)
                c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            out.emplace_back(name, title);
        }
        std::sort(out.begin(), out.end());
        return out;
    }
} // namespace hlds
