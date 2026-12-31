// What the hub decides (install/): the state of a card, its programs put on
// it, a player's saves kept and put back, and which version is the newer; on
// folders made up for the purpose.

#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "CardState.hpp"
#include "HlIcon.hpp"
#include "HlManifest.hpp"
#include "HlNet.hpp"
#include "MapNames.hpp"
#include "Release.hpp"
#include "SaveBackup.hpp"

namespace fs = std::filesystem;
using namespace hlds::install;

namespace
{
    int failures = 0;
    void check(bool ok, const char *what)
    {
        if (!ok)
        {
            std::printf("FAIL: %s\n", what);
            ++failures;
        }
    }
    void put(const fs::path &path, const std::string &text = "x")
    {
        fs::create_directories(path.parent_path());
        std::ofstream(path, std::ios::binary) << text;
    }
    std::string read(const fs::path &path)
    {
        std::ifstream in(path, std::ios::binary);
        return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    }

    void testVersions()
    {
        const char *const inOrder[] = {"v0.7.1", "v0.7.1-1-g0123abc", "v0.7.1-340-gb3c8430b-dirty", "v0.8.0-rc.2",
                                       "v0.8.0-rc.2-3-gabcd", "v0.8.0-rc.10", "v0.8.0", "v0.8.0-12-gabcdef0", "v0.10.0", "v1.0.0"};
        for (std::size_t a = 0; a < std::size(inOrder); ++a)
        {
            for (std::size_t b = 0; b < std::size(inOrder); ++b)
            {
                const int said = compareVersions(inOrder[a], inOrder[b]);
                const bool ok = a < b ? said < 0 : a > b ? said > 0 : said == 0;
                if (!ok)
                    std::printf("  %s and %s: %d\n", inOrder[a], inOrder[b], said);
                check(ok, "versions in their order");
            }
        }
        check(compareVersions("v0.8.0-dirty", "v0.8.0") == 0 && compareVersions("0.8.0", "v0.8.0") == 0, "the same version, however written");
        for (const char *none : {"", "unknown", "b3c8430b", "v1", "v1.2", "v1.2.x", "v1..2", "v1.2.3.4", "v99999999999.0.0", "-g", "v-1.2.3"})
        {
            check(!versionOf(none).ok, none);
            check(compareVersions(none, "v0.8.0") == 0, "no version is neither older nor newer");
        }
        const Version whole = versionOf("v0.8.0-rc.1-12-gabcdef0-dirty");
        check(whole.ok && whole.number[1] == 8 && whole.pre == "rc.1" && whole.ahead == 12, "a version in its parts");
    }

    void testReleaseFiles()
    {
        check(releaseFile("v0.8.0", "windows-x64-setup.exe") == "hlds-convert-v0.8.0-windows-x64-setup.exe", "a release's file");
        for (const char *none : {"", "unknown", "v1.2.3/../x", "v1.2.3-a b", "v1.2.3-\xc3\xa9"})
            check(releaseFile(none, "x").empty(), "no file of what is no version");
        const std::string one(64, 'a'), two = "0123456789ABCDEF0123456789abcdef0123456789abcdef0123456789abcdef";
        const std::string sums = one + "  hlds-convert-v0.8.0-a.zip\n" + two + " *hlds-convert-v0.8.0-b.zip\r\nshort  c.zip\n" + std::string(64, 'z') + "  d.zip\n" + one + "  last";
        check(sumOf(sums, "hlds-convert-v0.8.0-a.zip") == one, "a file's sum");
        check(sumOf(sums, "hlds-convert-v0.8.0-b.zip") == "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef", "... in lower case");
        check(sumOf(sums, "last") == one, "... of a last line with no end");
        for (const char *none : {"", "a.zip", "c.zip", "d.zip", "hlds-convert-v0.8.0-a.zi"})
            check(sumOf(sums, none).empty(), "no sum");
        check(sumOf("", "a.zip").empty(), "no sums at all");
    }

    void testMapNames()
    {
        check(mapNamed(hldata::nameHash("crossfire")) == "crossfire" && mapNamed(hldata::nameHash("op4ctf_dam")) == "op4ctf_dam", "a game's own map");
        check(mapNamed(0).empty() && mapNamed(12345).empty(), "none said, or not known");
        check(mapNamed(hldata::nameHash("my_map")).empty() && mapNamed(hldata::nameHash("my_map"), {"other", "my_map"}) == "my_map", "the player's own");
        check(matchKind(hldata::kGameHalfLife, hldata::kNetModeDeathmatch, "crossfire") == "Deathmatch" &&
                  matchKind(hldata::kGameHalfLife, hldata::kNetModeTeamplay, "") == "Teamplay",
              "the kinds of match");
        check(matchKind(hldata::kGameOpFor, hldata::kNetModeTeamplay, "op4ctf_dam") == "Capture the Flag", "Capture the Flag, by its map");
        check(matchKind(hldata::kGameDecay, 0, "") == "Co-op" && matchKind(0, 77, "") == "Match", "co-op, and one not known");
    }

    std::string manifest(const char *version, int level = hldata::kLevelVersion, int format = hldata::kManifestVersion)
    {
        hldata::Manifest m;
        m.converterVersion = version;
        std::vector<std::uint8_t> bytes = hldata::writeManifest(m);
        hldata::ManifestHeader header;
        std::memcpy(&header, bytes.data(), sizeof(header));
        header.levelVersion = static_cast<std::uint16_t>(level);
        header.version = static_cast<std::uint16_t>(format);
        std::memcpy(bytes.data(), &header, sizeof(header));
        return std::string(bytes.begin(), bytes.end());
    }

    /// A program as the build makes it, with a banner for an icon; `mark`
    /// makes it another build's.
    std::vector<std::uint8_t> program(const char *code, std::uint8_t mark)
    {
        std::vector<std::uint8_t> rom(0x4000, mark);
        std::memcpy(rom.data() + kGameCodeAt, code, 4);
        const std::uint8_t at[4] = {0x00, 0x10, 0, 0}, version[2] = {1, 0};
        std::memcpy(rom.data() + kBannerOffsetAt, at, 4);
        std::memcpy(rom.data() + 0x1000, version, 2);
        const std::uint16_t crc = headerCrc(std::span<const std::uint8_t>(rom).first(kHeaderCrcAt));
        rom[kHeaderCrcAt] = static_cast<std::uint8_t>(crc);
        rom[kHeaderCrcAt + 1] = static_cast<std::uint8_t>(crc >> 8);
        return rom;
    }

    void testCard(const fs::path &card)
    {
        const std::string ours = "v0.8.0";
        const fs::path data = card / "_nds" / "hl_nds" / "data";
        const std::vector<std::uint8_t> half = program("WHLD", 1), blue = program("WHLB", 2), force = program("WHLO", 3);
        Programs programs{};
        programs[0] = half;
        programs[1] = blue;
        programs[2] = force;
        fs::create_directories(card);
        check(gamesOnCard(card, programs, ours).empty(), "a card with nothing on it");
        std::vector<ProgramPut> done;
        std::string why;
        check(putPrograms(card, Device::Dsi, programs, done, why) && done.empty() && !fs::exists(card / kRomNames[0]),
              "... is given no program");

        put(data / "manifest.bin", manifest("v0.8.0"));
        put(data / "maps" / "c0a0.npac");
        put(data / "maps" / "c1a0.npac");
        std::vector<CardGame> games = gamesOnCard(card, programs, ours);
        check(games.size() == 1 && games[0].place == 0 && games[0].maps == 2 && games[0].version == "v0.8.0", "one game, its maps counted");
        check(games.size() == 1 && games[0].program == ProgramIs::Missing && games[0].programWanted() && !games[0].convertWanted(),
              "its program is not there");
        for (const Device device : {Device::Dsi, Device::Ds, Device::ThreeDs, Device::Emulator})
        {
            check(putPrograms(card, device, programs, done, why) && done.size() == 1, "its program put");
            games = gamesOnCard(card, programs, ours);
            check(games.size() == 1 && games[0].program == ProgramIs::Same && !games[0].programWanted(), "... whichever console it is for");
        }
        // With its game's icon.
        put(data / hldata::kIconFile, std::string(hldata::kIconBytes, 'i'));
        check(gamesOnCard(card, programs, ours)[0].program == ProgramIs::Same, "the program without the icon is still this one");
        check(putPrograms(card, Device::Dsi, programs, done, why) && done.size() == 1 && done[0].put == RomPut::Written && done[0].iconNote.empty(),
              "the icon put on it");
        check(gamesOnCard(card, programs, ours)[0].program == ProgramIs::Same, "... and with it");
        const std::vector<std::uint8_t> next = program("WHLD", 9);
        Programs later = programs;
        later[0] = next;
        check(gamesOnCard(card, later, ours)[0].program == ProgramIs::Other && gamesOnCard(card, later, ours)[0].programWanted(),
              "another build's program is another");
        check(gamesOnCard(card, Programs{}, ours)[0].program == ProgramIs::Unknown && !gamesOnCard(card, Programs{}, ours)[0].programWanted(),
              "a converter with no program says nothing of it");

        // The maps' format.
        const auto stateOf = [&](const std::string &bytes)
        {
            put(data / "manifest.bin", bytes);
            return gamesOnCard(card, later, ours)[0];
        };
        CardGame game = stateOf(manifest("v0.7.0", hldata::kLevelVersion - 1));
        check(game.mapsAre == MapsAre::Older && game.convertWanted() && game.programWanted(), "older maps that are still read");
        game = stateOf(manifest("v0.7.0"));
        check(game.mapsAre == MapsAre::Current && !game.convertWanted() && game.programWanted(), "an older version's maps in the same format");
        game = stateOf(manifest("v0.2.0", hldata::kLevelMinVersion - 1));
        check(game.mapsAre == MapsAre::TooOld && game.convertWanted(), "maps too old to be read");
        game = stateOf(manifest("v0.1.0", hldata::kLevelVersion, hldata::kManifestMinVersion - 1));
        check(game.mapsAre == MapsAre::TooOld && game.convertWanted(), "... or a list too old");
        game = stateOf(manifest("v0.9.0", hldata::kLevelVersion + 1));
        check(game.mapsAre == MapsAre::Newer && game.newer && !game.convertWanted() && !game.programWanted(), "maps of a newer format: nothing offered");
        game = stateOf(manifest("v0.9.0", hldata::kLevelVersion, hldata::kManifestVersion + 1));
        check(game.mapsAre == MapsAre::Newer && !game.programWanted(), "... or a newer list");
        game = stateOf(manifest("v0.8.1"));
        check(game.newer && !game.convertWanted() && !game.programWanted(), "a newer version's card is not taken back");
        game = stateOf("HLMF, cut short");
        check(game.mapsAre == MapsAre::Damaged && game.convertWanted(), "a list that is not whole");
        game = stateOf("");
        check(game.mapsAre == MapsAre::Damaged, "... or empty");

        // A DSi's game on a DS's card.
        put(data / "manifest.bin", manifest("v0.8.0"));
        put(data / "gearbox" / "manifest.bin", manifest("v0.8.0"));
        check(putPrograms(card, Device::Ds, programs, done, why) && done.size() == 2 && !done[1].forDevice && !fs::exists(card / kRomNames[2]),
              "Opposing Force's program is not for a DS");
        check(putPrograms(card, Device::Dsi, programs, done, why) && done.size() == 2 && done[1].forDevice && fs::exists(card / kRomNames[2]),
              "... and is for a DSi");
        check(gamesOnCard(card, programs, ours).size() == 2 && !fs::exists(card / kRomNames[1]), "a game not on the card is given none");
        Programs wrong = programs;
        wrong[0] = blue;
        check(!putPrograms(card, Device::Dsi, wrong, done, why) && !why.empty(), "another game's program is refused");
    }

    /// Which maps a new version leaves as they are.
    void testStanding(const fs::path &card)
    {
        const fs::path data = card / "_nds" / "hl_nds" / "data";
        const std::string since = "v0.8.0", ours = "v0.8.1";
        const auto list = [](const char *version, std::vector<const char *> maps, std::uint8_t edition = hldata::kEditionPc, int less = 0)
        {
            hldata::Manifest m;
            m.converterVersion = version;
            m.edition = edition;
            for (const char *map : maps)
            {
                m.maps.emplace_back();
                m.maps.back().name = map;
            }
            m.dsSpareKb.assign(m.maps.size(), 0);
            std::vector<std::uint8_t> bytes = hldata::writeManifest(m);
            hldata::ManifestHeader header;
            std::memcpy(&header, bytes.data(), sizeof(header));
            header.levelVersion = static_cast<std::uint16_t>(header.levelVersion - less);
            std::memcpy(bytes.data(), &header, sizeof(header));
            return std::string(bytes.begin(), bytes.end());
        };
        const auto stand = [&](CardMode mode, std::vector<std::string> chosen, int place = 0, bool ps2 = false)
        { return mapsStand(card, place, ps2, mode, chosen, ours, since); };
        check(!stand(CardMode::Replace, {"c0a0"}), "no card, no maps to keep");
        put(data / "maps" / "c0a0.npac");
        put(data / "maps" / "c1a0.npac");
        check(!stand(CardMode::Replace, {"c0a0", "c1a0"}), "maps with no list: a copy cut short");
        put(data / "manifest.bin", list("v0.8.0", {"c0a0", "c1a0"}));
        check(stand(CardMode::Replace, {"c0a0", "c1a0"}) && stand(CardMode::Add, {"c1a0"}), "the last release's maps stay");
        check(!stand(CardMode::Replace, {"c0a0"}), "... not when one is to go");
        check(!stand(CardMode::Add, {"c0a0", "crossfire"}), "... nor when one is to come");
        check(!stand(CardMode::Remove, {"c0a0"}) && !stand(CardMode::Add, {}), "... nor to take some off, or for nothing chosen");
        check(!stand(CardMode::Add, {"c0a0"}, 0, true), "the PC's are not the PlayStation 2 version's");
        for (const char *version : {"v0.7.1", "v0.7.1-340-gb3c8430b", "v0.8.0-rc.1", "v0.8.2", "", "unknown"})
        {
            put(data / "manifest.bin", list(version, {"c0a0", "c1a0"}));
            check(!stand(CardMode::Add, {"c0a0"}), "an older version's, a newer one's, or nobody knows whose: converted");
        }
        put(data / "manifest.bin", list("v0.8.1", {"c0a0", "c1a0"}));
        check(stand(CardMode::Add, {"c0a0"}), "this version's own stay");
        put(data / "manifest.bin", list("v0.8.0", {"c0a0", "c1a0"}, hldata::kEditionPc, 1));
        check(!stand(CardMode::Add, {"c0a0"}), "an older format's do not");
        put(data / "manifest.bin", list("v0.8.0", {"c0a0", "c1a0", "c1a1"}));
        check(!stand(CardMode::Add, {"c0a0"}), "a map listed and not there: a copy cut short");
        put(data / "manifest.bin", list("v0.8.0", {"c0a0"}));
        check(!stand(CardMode::Add, {"c0a0"}), "... or there and not listed");

        const std::string now = "v0.8.1 r2 900 77 1234 5678 1 english pak";
        check(stampStands(now, now, since) && stampStands("v0.8.0 r2 800 66 1234 5678 1 english pak", now, since), "a map converted by the last release stays");
        for (const char *stamp : {"v0.7.1 r2 800 66 1234 5678 1 english pak", "v0.8.0 r1 800 66 1234 5678 1 english pak",
                                  "v0.8.0 r2 800 66 1235 5678 1 english pak", "v0.8.0 r2 800 66 1234 5678 1 french pak",
                                  "v0.8.0 r2 800 66 1234 5678 1 english", "v0.8.0-3-gabcdef0 r2 800 66 1234 5678 1 english pak",
                                  "v0.8.0-dirty r2 800 66 1234 5678 1 english pak", "v0.8.2 r2 800 66 1234 5678 1 english pak",
                                  "v0.8.1 r2 901 77 1234 5678 1 english pak", "v0.8.0 r2", "v0.8.0", ""})
            check(!stampStands(stamp, now, since), "... not one made of something else, or by something else");
        check(!stampStands("v0.8.0 r2 800 66 1 2", "v0.8.0-3-gabcdef0 r2 900 77 1 2", since), "a build between releases takes none but its own");
        check(!stampStands("v0.8.0 r2", "v0.8.1 r2", since), "... nor what says nothing");
    }

    void testSaves(const fs::path &root)
    {
        const fs::path card = root / "card", kept = root / "kept" / "2026-12-29 17.45.10";
        const fs::path data = card / "_nds" / "hl_nds" / "data";
        std::string why;
        put(data / "manifest.bin");
        put(data / "maps" / "c0a0.npac");
        put(data / "wifi.ini", "slot1.key = secret");
        put(data / "server.ini");
        check(!backUpSaves(card, kept, why) && !why.empty() && !fs::exists(root / "kept"), "nothing to keep: said, and no folder made");
        put(data / "settings.dat", "settings");
        put(data / "achievements.dat", "half");
        put(data / "saves" / "save1.sav", std::string("a\0b", 3));
        put(data / "saves" / "deep" / "quick.sav", "deep");
        put(data / "saves" / "save2.sav.new", "cut short");
        put(data / "bshift" / "saves" / "auto.sav", "blue");
        put(data / "bshift" / "achievements.dat", "blue's");
        put(card / "_nds" / "dl_hl_nds" / "saves" / "decay" / "save1.sav", "guest");
        put(card / "_nds" / "dl_hl_nds" / "cache.bin", "not a save");
        check(playersFiles(card).size() == 7, "the player's files, and no others");
        check(backUpSaves(card, kept, why), "kept");
        check(playersFiles(kept) == playersFiles(card), "... every one");
        check(!fs::exists(kept / "_nds" / "hl_nds" / "data" / "wifi.ini") && !fs::exists(kept / "_nds" / "hl_nds" / "data" / "maps"),
              "... no network's key, and no map");
        check(!backUpSaves(card, kept, why) && !why.empty(), "a backup is never written over");

        put(data / "saves" / "save1.sav", "played on");
        put(data / "saves" / "save9.sav", "a new one");
        fs::remove(data / "bshift" / "saves" / "auto.sav");
        check(restoreSaves(kept, card, why), "put back");
        check(read(data / "saves" / "save1.sav") == std::string("a\0b", 3) && read(data / "bshift" / "saves" / "auto.sav") == "blue",
              "... as they were");
        check(read(data / "saves" / "save9.sav") == "a new one", "... a save the backup has not stays");
        check(!fs::exists(data / "saves" / "save1.sav.new"), "... and nothing half made is left");
        // (Only what a player makes comes out of a backup, whatever is in it.)
        put(kept / "_nds" / "hl_nds" / "data" / "manifest.bin", "not to be taken");
        put(kept / "half-life-nds-port.nds", "nor this");
        check(restoreSaves(kept, card, why) && read(data / "manifest.bin") == "x" && !fs::exists(card / "half-life-nds-port.nds"),
              "a backup puts back saves alone");

        put(root / "kept" / "2026-12-30 09.00.00" / "_nds" / "hl_nds" / "data" / "settings.dat");
        fs::create_directories(root / "kept" / "holiday pictures");
        put(root / "kept" / "2026-12-31 09.00.00.part" / "_nds" / "hl_nds" / "data" / "settings.dat");
        const std::vector<Backup> backups = backupsIn(root / "kept");
        check(backups.size() == 2 && backups[0].folder.filename() == "2026-12-30 09.00.00" && backups[0].files == 1 && backups[1].files == 7,
              "the backups, the newest first, and nothing else");
        check(backupsIn(root / "nowhere").empty() && !restoreSaves(root / "nowhere", card, why), "none where there are none");
        put(root / "blocked", "a file, not a folder");
        check(!restoreSaves(kept, root / "blocked", why) && !why.empty(), "a card that can't be written says why");
    }
} // namespace

int main()
{
    const fs::path root = fs::temp_directory_path() / "hlds_test_hub";
    std::error_code ec;
    fs::remove_all(root, ec);
    testVersions();
    testReleaseFiles();
    testMapNames();
    testCard(root / "card");
    testStanding(root / "standing");
    testSaves(root / "saves");
    fs::remove_all(root, ec);
    if (failures == 0)
        std::printf("test_hub: ok\n");
    return failures == 0 ? 0 : 1;
}
