// The installer's decisions, on folders made up for the purpose.

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>

#include "BoxArt.hpp"
#include "BundledRom.hpp"
#include "HlIcon.hpp"
#include "HlManifest.hpp"
#include "Install.hpp"
#include "RomHeader.hpp"
#include <cstring>
#include <vector>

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
    void makeGame(const fs::path &valve, bool upper = false)
    {
        for (const char *map : {"c0a0", "c1a0", "c2a1", "c3a1", "c4a1", "c5a1", "t0a0", "t0a0d", "hldemo1", "hldemo3", "stalkyard"})
        {
            std::string file = std::string(map) + ".bsp";
            if (upper)
                for (char &c : file)
                    c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
            put(valve / (upper ? "MAPS" : "maps") / file);
        }
        put(valve / "liblist.gam");
    }

    void testVdf()
    {
        const auto libraries = steamLibraries(R"("libraryfolders"
{
    "0"
    {
        "path"      "C:\\Program Files (x86)\\Steam"
        "label"     ""
    }
    "1"
    {
        "Path"      "/mnt/games/SteamLibrary"
    }
})");
        check(libraries.size() == 2, "two libraries read");
        check(libraries.size() == 2 && libraries[0] == fs::path("C:\\Program Files (x86)\\Steam"), "backslashes undone");
        check(libraries.size() == 2 && libraries[1] == fs::path("/mnt/games/SteamLibrary"), "any case of its key");
        check(steamLibraries("rubbish").empty(), "no libraries in rubbish");
        check(steamLibraries("\"path\"").empty(), "cut short: none, no crash");
    }

    void testGame(const fs::path &root)
    {
        const fs::path valve = root / "Steam/steamapps/common/Half-Life/valve";
        makeGame(valve);
        GameFolder game = checkGame(valve);
        check(game.ok && game.campaign && game.hazardCourse && game.uplink, "the valve folder recognised");
        game = checkGame(valve.parent_path());
        check(game.ok && game.valve.filename() == "valve", "Half-Life/ is taken for its valve/");
        game = checkGame(valve.parent_path().parent_path());
        check(game.ok, "common/ too");

        makeGame(root / "odd/VALVE", true);
        game = checkGame(root / "odd");
        check(game.ok && game.campaign, "any case of the names");

        check(!checkGame(root / "nowhere").ok, "a folder that is not there");
        put(root / "other/readme.txt");
        check(!checkGame(root / "other").ok && !checkGame(root / "other").why.empty(), "another folder, with a reason");
        put(root / "mod/maps/mymap.bsp");
        put(root / "mod/liblist.gam");
        check(!checkGame(root / "mod").ok, "a mod's maps are not Half-Life");

        put(root / "partial/maps/t0a0.bsp");
        put(root / "partial/maps/t0a0d.bsp");
        put(root / "partial/liblist.gam");
        game = checkGame(root / "partial");
        check(game.ok && !game.campaign && game.hazardCourse, "what is there, of what is not whole");

        // An expansion beside a valve folder without Half-Life's maps (Blue
        // Shift's own install): that will do, for the expansion.
        put(root / "bs/valve/liblist.gam");
        put(root / "bs/valve/halflife.wad");
        put(root / "bs/bshift/maps/ba_tram1.bsp");
        put(root / "bs/bshift/maps/ba_hazard1.bsp");
        game = checkGame(root / "bs/valve");
        check(game.ok && !game.halfLife && game.expansions.size() == 1, "a valve folder with an expansion alone");
        game = checkGame(root / "bs/bshift");
        check(game.ok && game.valve.filename() == "valve" && game.expansions.size() == 1,
              "the expansion's folder chosen: the valve folder beside it");
        check(!checkGame(root / "bs/valve").why.size(), "... and no reason against it");
        // They Hunger beside it: its maps in a pak archive, no training
        // course of its own.
        put(root / "th/valve/liblist.gam");
        put(root / "th/valve/halflife.wad");
        {
            const std::string name = "maps/thintro.bsp";
            std::string pak = "PACK";
            const auto le32 = [&](std::uint32_t v)
            {
                for (int b = 0; b < 4; ++b)
                    pak.push_back(static_cast<char>(v >> (8 * b)));
            };
            le32(12 + 4);
            le32(64);
            pak += "BSP!";
            std::string row = name;
            row.resize(56, '\0');
            pak += row;
            le32(12);
            le32(4);
            put(root / "th/Hunger/pak0.pak", pak);
        }
        game = checkGame(root / "th/valve");
        check(game.ok && game.expansions.size() == 1 && game.expansions[0].filename() == "Hunger",
              "They Hunger found by the first map in its pak");
        // Decay beside it, its folder's name in any case.
        put(root / "th/Decay/maps/dy_accident1.bsp");
        game = checkGame(root / "th/valve");
        check(game.expansions.size() == 2 && game.expansions[1].filename() == "Decay", "Decay found beside it");
        game = checkGame(root / "th/Decay");
        check(game.ok && game.valve.filename() == "valve", "Decay's folder chosen: the valve folder beside it");
        put(root / "thno/valve/liblist.gam");
        put(root / "thno/valve/halflife.wad");
        put(root / "thno/Hunger/pak0.pak", "PACK rubbish");
        check(checkGame(root / "thno/valve").expansions.empty(), "not by a pak without it");
        put(root / "lone/valve/liblist.gam");
        check(!checkGame(root / "lone/valve").ok, "a valve folder with nothing to install from it");
        game = checkGame(valve);
        check(game.halfLife && game.expansions.empty(), "Half-Life alone");
    }

    void testFind(const fs::path &root)
    {
        // Steam here, its game in a library elsewhere.
        put(root / "s1/steamapps/libraryfolders.vdf",
            "\"path\" \"" + (root / "lib").generic_string() + "\"");
        makeGame(root / "lib/steamapps/common/Half-Life/valve");
        // ... and a part of one, found first but worth less.
        put(root / "s0/steamapps/common/Half-Life/valve/maps/t0a0.bsp");
        put(root / "s0/steamapps/common/Half-Life/valve/maps/t0a0d.bsp");
        put(root / "s0/steamapps/common/Half-Life/valve/liblist.gam");
        const auto found = findGames({root / "s0", root / "s1", root / "s1"}, {root / "lib/steamapps/common/Half-Life"});
        check(found.size() == 2, "each once");
        check(!found.empty() && found[0].campaign, "the most complete first");
        check(findGames({root / "none"}, {}).empty(), "none found");
    }

    void testVolumes()
    {
        const std::uint64_t needed = 700;
        Volume card;
        card.root = "/media/sd";
        card.format = "vfat";
        card.removable = true;
        card.free = 4000;
        Volume system = card;
        system.root = "/";
        system.system = true;
        system.format = "ext4";
        Volume windows = card;
        windows.root = "C:/";
        windows.system = true;
        windows.format = "FAT32";
        Volume data = card;
        data.root = "/mnt/data";
        data.removable = false;
        Volume ntfs = card;
        ntfs.root = "/media/usb";
        ntfs.format = "ntfs";
        Volume ro = card;
        ro.root = "/media/ro";
        ro.readOnly = true;
        Volume full = card;
        full.root = "/media/full";
        full.free = 10;
        Volume usedCard = card;
        usedCard.root = "/media/ds";
        usedCard.hasNds = true;
        usedCard.hasTwilight = true;
        Volume exfat = card;
        exfat.root = "/media/ex";
        exfat.format = "exfat";

        check(scoreVolume(system, needed) < 0, "the system disk is never picked");
        check(scoreVolume(windows, needed) < 0, "... even in the right format");
        check(scoreVolume(data, needed) < 0, "nor a fixed data disk");
        check(scoreVolume(ntfs, needed) >= 0, "any format may be picked");
        check(scoreVolume(ro, needed) < 0, "nor what cannot be written");
        const auto ranked = rankVolumes({system, data, full, exfat, card, usedCard, ntfs}, needed);
        check(ranked.size() == 5, "those fit to offer");
        check(!ranked.empty() && ranked[0].root == usedCard.root, "a card already used in a console first");
        check(ranked.size() == 5 && ranked[1].root == card.root, "then a plain card");
        check(ranked.size() == 5 && ranked[2].root == exfat.root, "then exFAT");
        check(ranked.size() == 5 && ranked[3].root == ntfs.root, "then another format");
        check(ranked.size() == 5 && ranked[4].root == full.root, "one too full last");
        check(formatOf("VFAT") == Format::Good && formatOf("FAT32") == Format::Good && formatOf("exFAT") == Format::Warn &&
                  formatOf("NTFS") == Format::Other && formatOf("ext4") == Format::Other && formatOf("") == Format::Other &&
                  formatOf("fuseblk") == Format::Other,
              "the formats");
    }

    void testLook(const fs::path &root)
    {
        Volume volume;
        volume.root = root / "looked";
        put(volume.root / "_NDS/TWiLightMenu/settings.ini");
        lookAtVolume(volume);
        check(volume.hasNds && volume.hasTwilight, "a console's card is seen for what it is");
    }

    void testCopy(const fs::path &root)
    {
        const fs::path data = root / "cache/_nds/hl_nds/data";
        const fs::path card = root / "card";
        const fs::path out = card / "_nds/hl_nds/data";
        put(data / "manifest.bin", "new list");
        put(data / "common.npac", "common");
        put(data / "maps/a.npac", "aaaa");
        put(data / "air/a.hgs", "stream");
        put(data / "saves/stray.sav", "never");
        put(data / "settings.dat", "never");
        put(data / "server.ini", "never");
        put(data / "maps/b.npac.tmp12", "half written");
        put(root / "half-life-nds-port.nds", "rom");
        // What the player has, and an old install.
        put(out / "saves/auto.sav", "mine");
        put(out / "settings.dat", "my settings");
        put(out / "achievements.dat", "mine too");
        put(out / "server.ini", "host = mine");
        put(out / "manifest.bin", "old list");
        put(out / "maps/old.npac", "old map");
        put(out / "common.npac", "common");

        CopyPlan plan = planCopy(data, {root / "half-life-nds-port.nds"}, card);
        check(plan.same == 1, "what is there already is not copied");
        check(!plan.copy.empty() && plan.copy.back().to.filename() == "manifest.bin", "the list of maps last");
        check(plan.remove.size() == 1 && plan.remove[0].filename() == "old.npac", "a map no longer wanted goes");

        // Cancelled at once: nothing in place, and the old list still rules,
        // with every map it lists.
        std::atomic<bool> stop{true};
        std::string why;
        check(!runCopy(plan, nullptr, &stop, why), "a cancelled copy says so");
        check(read(out / "manifest.bin") == "old list", "... the old list still there");
        check(fs::exists(out / "maps/old.npac"), "... and its maps");

        plan = planCopy(data, {root / "half-life-nds-port.nds"}, card);
        std::uint64_t seen = 0;
        check(runCopy(plan, [&](std::uint64_t done, std::uint64_t, const std::string &) { seen = done; }, nullptr, why), "it finishes");
        check(seen == plan.bytes, "every byte said");
        check(read(out / "manifest.bin") == "new list", "the new list");
        check(read(out / "maps/a.npac") == "aaaa" && read(out / "air/a.hgs") == "stream", "the files");
        check(read(card / "half-life-nds-port.nds") == "rom", "the program at the card's root");
        check(!fs::exists(out / "maps/old.npac"), "the old map gone");
        check(read(out / "saves/auto.sav") == "mine", "the player's save kept");
        check(read(out / "settings.dat") == "my settings" && read(out / "achievements.dat") == "mine too", "... and settings");
        check(read(out / "server.ini") == "host = mine", "... and the relay's address");
        check(!fs::exists(out / "saves/stray.sav"), "none of the cache's");
        check(!fs::exists(out / "manifest.bin.new"), "no temporary left");
        check(!fs::exists(out / "maps/b.npac.tmp12"), "nor one a run left behind");

        plan = planCopy(data, {root / "half-life-nds-port.nds"}, card);
        check(plan.copy.empty() && plan.remove.empty(), "the same again: nothing to do");

        // No program to put there: the rest still goes.
        plan = planCopy(data, {root / "not-there.nds"}, root / "card2");
        check(runCopy(plan, nullptr, nullptr, why) && fs::exists(root / "card2/_nds/hl_nds/data/manifest.bin"), "without the program");
        // A card that takes nothing.
        put(root / "blocked", "a file, not a folder");
        plan = planCopy(data, {}, root / "blocked");
        check(!runCopy(plan, nullptr, nullptr, why) && !why.empty(), "a card that cannot be written says why");

        // One program a game: an expansion's goes with its data only.
        put(root / "blue-shift-nds-port.nds", "bs rom");
        put(root / "opposing-force-nds-port.nds", "of rom");
        const std::vector<fs::path> three = {root / "half-life-nds-port.nds", root / "blue-shift-nds-port.nds",
                                             root / "opposing-force-nds-port.nds"};
        plan = planCopy(data, three, card);
        check(plan.copy.empty() && plan.remove.empty(), "an expansion's program without its data: not copied");
        put(data / "bshift/manifest.bin", "bs list");
        plan = planCopy(data, three, card);
        check(runCopy(plan, nullptr, nullptr, why) && read(card / "blue-shift-nds-port.nds") == "bs rom" &&
                  !fs::exists(card / "opposing-force-nds-port.nds"),
              "... with it, copied beside Half-Life's; the other not");
        put(card / "opposing-force-nds-port.nds", "an old one");
        plan = planCopy(data, {root / "half-life-nds-port.nds"}, card);
        check(plan.remove.size() == 1 && plan.remove[0].filename() == "opposing-force-nds-port.nds",
              "an expansion's program left on a card without its data goes; one with it stays");
        check(romWanted(0, Device::Ds, true) && !romWanted(0, Device::Ds, false) && !romWanted(1, Device::Dsi, false) &&
                  romWanted(1, Device::Ds, true) && !romWanted(2, Device::Ds, true) && romWanted(2, Device::Dsi, true) &&
                  romWanted(2, Device::ThreeDs, true),
              "each game's program with its data; Opposing Force's never for a DS");
    }

    /// One game installed: the others on the card are left as they are.
    void testOneGame(const fs::path &root)
    {
        const fs::path data = root / "cache/_nds/hl_nds/data";
        const fs::path card = root / "card";
        const fs::path out = card / "_nds/hl_nds/data";
        // The cache: Half-Life from an earlier run (other maps), and Blue Shift.
        put(data / "manifest.bin", "hl list, other maps");
        put(data / "maps/c9.npac", "a map not chosen now");
        put(data / "bshift/manifest.bin", "bs list");
        put(data / "bshift/maps/ba_tram1.npac", "bs map");
        // The card: Half-Life as the player had it.
        put(out / "manifest.bin", "hl list");
        put(out / "maps/c1.npac", "hl map");
        put(card / "half-life-nds-port.nds", "old hl rom");
        put(out / "bshift/maps/gone.npac", "an old bs map");
        put(out / "maps/c2.npac.new", "half copied");
        put(root / "half-life-nds-port.nds", "hl rom");
        put(root / "blue-shift-nds-port.nds", "bs rom");
        const std::vector<fs::path> roms = {root / "half-life-nds-port.nds", root / "blue-shift-nds-port.nds"};
        CopyPlan plan = planCopy(data, roms, card, 1u << hldata::kGameBlueShift);
        std::string why;
        check(runCopy(plan, nullptr, nullptr, why), "Blue Shift alone: it finishes");
        check(read(out / "bshift/manifest.bin") == "bs list" && read(out / "bshift/maps/ba_tram1.npac") == "bs map",
              "... Blue Shift's files there");
        check(read(card / "blue-shift-nds-port.nds") == "bs rom", "... and its program");
        check(!fs::exists(out / "bshift/maps/gone.npac"), "... its old map gone");
        check(read(out / "manifest.bin") == "hl list" && read(out / "maps/c1.npac") == "hl map" &&
                  !fs::exists(out / "maps/c9.npac"),
              "Half-Life's on the card left as it was");
        check(read(card / "half-life-nds-port.nds") == "old hl rom", "... its program too");
        check(!fs::exists(out / "maps/c2.npac.new"), "what a stopped copy left half made goes");

        // A game being installed whose data the cache has not whole: none of
        // its files on the card go.
        fs::remove(data / "manifest.bin");
        plan = planCopy(data, roms, card, kAllGames);
        check(std::find(plan.remove.begin(), plan.remove.end(), out / "maps/c1.npac") == plan.remove.end(),
              "nothing of a game the cache has not whole is removed");
        check(placeOfDataFile("bshift/maps/a.npac") == hldata::kGameBlueShift && placeOfDataFile("maps/a.npac") == 0 &&
                  placeOfDataFile("gearbox/common.npac") == hldata::kGameOpFor && placeOfDataFile("ps2/maps/a.npac") == kPlacePs2,
              "the place of a file by its folder");
    }

    /// Half-Life's PlayStation 2 version beside the PC's: installing one
    /// leaves the other, with its saves, as it was.
    void testBothVersions(const fs::path &root)
    {
        const fs::path data = root / "cache/_nds/hl_nds/data", card = root / "card", out = card / "_nds/hl_nds/data";
        const fs::path rom = root / "half-life-nds-port.nds";
        const unsigned pc = 1u << placeOf(hldata::kGameHalfLife, false), ps2 = 1u << placeOf(hldata::kGameHalfLife, true);
        check(placeOf(hldata::kGameDecay, true) == hldata::kGameDecay && gameOfPlace(kPlacePs2) == hldata::kGameHalfLife,
              "Half-Life only has two places");
        put(rom, "rom");
        put(data / "ps2/manifest.bin", "ps2 list");
        put(data / "ps2/maps/c0a0.npac", "ps2 map");
        put(data / "ps2/saves/auto.sav", "never copied");
        std::string why;
        // A card with none: the disc's alone, with the program.
        check(runCopy(planCopy(data, {rom}, card, ps2), nullptr, nullptr, why), "both: the disc's goes on");
        check(read(out / "ps2/maps/c0a0.npac") == "ps2 map" && read(card / rom.filename()) == "rom" &&
                  !gameDataIn(out, hldata::kGameHalfLife) && gameDataIn(out, kPlacePs2) &&
                  gamePlayableIn(out, hldata::kGameHalfLife) && !gamePlayableIn(out, hldata::kGameDecay),
              "both: ... in its own folder, with Half-Life's program");
        check(!fs::exists(out / "ps2/saves/auto.sav"), "both: a save is never copied");
        put(out / "ps2/saves/auto.sav", "ps2 save");
        // Then the PC's.
        put(data / "manifest.bin", "pc list");
        put(data / "maps/c0a0.npac", "pc map");
        put(data / "maps/c1a0.npac", "pc map");
        check(runCopy(planCopy(data, {rom}, card, pc), nullptr, nullptr, why), "both: the PC's goes on");
        put(out / "saves/auto.sav", "pc save");
        using V = std::vector<std::string>;
        check(mapsOnCard(card, hldata::kGameHalfLife) == V{"c0a0", "c1a0"} && mapsOnCard(card, kPlacePs2) == V{"c0a0"} &&
                  read(out / "ps2/maps/c0a0.npac") == "ps2 map" && read(out / "ps2/saves/auto.sav") == "ps2 save",
              "both: ... and the disc's is as it was");
        // The disc's again, with another map: only its own old one goes.
        fs::remove(data / "ps2/maps/c0a0.npac");
        put(data / "ps2/maps/ht01.npac", "ps2 map");
        fs::remove(data / "maps/c1a0.npac");
        check(runCopy(planCopy(data, {rom}, card, ps2), nullptr, nullptr, why), "both: the disc's again");
        check(mapsOnCard(card, kPlacePs2) == V{"ht01"} && mapsOnCard(card, hldata::kGameHalfLife) == V{"c0a0", "c1a0"} &&
                  read(out / "saves/auto.sav") == "pc save" && read(out / "ps2/saves/auto.sav") == "ps2 save",
              "both: ... its old map gone, the PC's maps and the saves of both left");
    }

    /// The program built into the converter, put on a card: when it has
    /// none, or another; not again when it has this one.
    void testRomPut(const fs::path &root)
    {
        const std::uint8_t mine[] = {'r', 'o', 'm', 0, 255, 1};
        const std::uint8_t newer[] = {'r', 'o', 'm', 0, 255, 2};
        const fs::path file = root / "card" / kRomNames[0];
        std::string why;
        check(putRom(mine, file, why) == RomPut::Written && read(file) == std::string("rom\0\xff\1", 6),
              "a card with no program is given it");
        const auto when = fs::last_write_time(file);
        check(putRom(mine, file, why) == RomPut::Same && fs::last_write_time(file) == when,
              "... and not again when it has it");
        check(putRom(newer, file, why) == RomPut::Written && read(file) == std::string("rom\0\xff\2", 6),
              "another (an older one) is replaced");
        put(file, "short");
        check(putRom(mine, file, why) == RomPut::Written && read(file).size() == 6, "... whatever its size");
        check(!fs::exists(root / "card" / (std::string(kRomNames[0]) + ".new")), "no temporary left");
        put(root / "blocked", "a file, not a folder");
        check(putRom(mine, root / "blocked" / kRomNames[0], why) == RomPut::Failed && !why.empty(),
              "a card that cannot be written says why");
    }

    /// The header's check, worked out here again (the DS's CRC-16: 0xA001
    /// reflected, from 0xFFFF), apart from the converter's.
    std::uint16_t crcHere(const std::uint8_t *bytes, std::size_t size)
    {
        std::uint16_t crc = 0xFFFF;
        for (std::size_t i = 0; i < size; ++i)
        {
            crc = static_cast<std::uint16_t>(crc ^ bytes[i]);
            for (int b = 0; b < 8; ++b)
                crc = static_cast<std::uint16_t>((crc >> 1) ^ ((crc & 1) ? 0xA001 : 0));
        }
        return crc;
    }

    /// A program's beginning as the build makes it: its code, its version,
    /// the rest of the header made up, and the check right.
    std::vector<std::uint8_t> madeUpRom(const char *code)
    {
        std::vector<std::uint8_t> rom(0x4000);
        for (std::size_t i = 0; i < rom.size(); ++i)
            rom[i] = static_cast<std::uint8_t>(i * 7 + 3);
        std::memcpy(rom.data(), "HALF-LIFE DS", 12);
        std::memcpy(rom.data() + kGameCodeAt, code, 4);
        rom[0x1E] = 0x57;
        const std::uint16_t crc = crcHere(rom.data(), kHeaderCrcAt);
        rom[kHeaderCrcAt] = static_cast<std::uint8_t>(crc);
        rom[kHeaderCrcAt + 1] = static_cast<std::uint8_t>(crc >> 8);
        return rom;
    }

    /// The program made for each console: its code, and the check right.
    void testRomFor(const fs::path &root)
    {
        const std::uint8_t digits[] = {'1', '2', '3', '4', '5', '6', '7', '8', '9'};
        check(headerCrc(digits) == 0x4B37, "the header's check is CRC-16/MODBUS (\"123456789\": 4B37)");

        const std::vector<std::uint8_t> built = madeUpRom("WHLD");
        std::string why;
        const struct
        {
            Device device;
            const char *code;
        } kWant[] = {{Device::ThreeDs, "WHLD"}, {Device::Dsi, "####"}, {Device::Ds, "####"}, {Device::Emulator, "####"}};
        for (const auto &want : kWant)
        {
            std::vector<std::uint8_t> made;
            const bool ok = romFor(built, 0, want.device, made, why);
            const std::uint16_t crc = static_cast<std::uint16_t>(made.size() > kHeaderCrcAt + 1
                                                                     ? made[kHeaderCrcAt] | made[kHeaderCrcAt + 1] << 8
                                                                     : 0);
            bool rest = made.size() == built.size();
            for (std::size_t i = 0; rest && i < built.size(); ++i)
                rest = (i >= kGameCodeAt && i < kGameCodeAt + 4) || i == kHeaderCrcAt || i == kHeaderCrcAt + 1 ||
                       made[i] == built[i];
            const std::string message = std::string("for ") + deviceName(want.device) + ": code " + want.code +
                                        ", the header's check right, and nothing else changed";
            check(ok && std::memcmp(made.data() + kGameCodeAt, want.code, 4) == 0 &&
                      crc == crcHere(made.data(), kHeaderCrcAt) && rest && made[0x1E] == 0x57,
                  message.c_str());
        }
        // Back again: made from one already made for another.
        std::vector<std::uint8_t> homebrew, wide;
        check(romFor(built, 0, Device::Emulator, homebrew, why) && romFor(homebrew, 0, Device::ThreeDs, wide, why) &&
                  wide == built,
              "made for an emulator, then for a 3DS: the program as it was built");

        // Not this game's.
        std::vector<std::uint8_t> out;
        std::vector<std::uint8_t> other = madeUpRom("ABCD");
        check(!romFor(other, 0, Device::Ds, out, why) && why.find("ABCD") != std::string::npos,
              "another game's program is refused, saying its code");
        std::vector<std::uint8_t> broken = built;
        broken[0x20] ^= 1;
        check(!romFor(broken, 0, Device::Ds, out, why) && !why.empty(), "... and one whose header's check is wrong");
        const std::vector<std::uint8_t> shortOne(0x100, 0);
        check(!romFor(shortOne, 0, Device::Ds, out, why) && !why.empty(), "... and one too short to be one");

        // Each game's program its own code.
        {
            std::vector<std::uint8_t> shift = madeUpRom("WHLB"), made3ds, madeDs, again;
            check(romFor(shift, 1, Device::ThreeDs, made3ds, why) && std::memcmp(made3ds.data() + kGameCodeAt, "WHLB", 4) == 0 &&
                      romFor(shift, 1, Device::Ds, madeDs, why) && std::memcmp(madeDs.data() + kGameCodeAt, "####", 4) == 0,
                  "Blue Shift's program: WHLB for a 3DS, #### for the rest");
            check(!romFor(shift, 0, Device::Ds, out, why) && why.find("WHLB") != std::string::npos &&
                      !romFor(built, 1, Device::Ds, out, why),
                  "... and not taken for Half-Life's, nor Half-Life's for it");
            check(romFor(madeDs, 2, Device::ThreeDs, again, why) && std::memcmp(again.data() + kGameCodeAt, "WHLO", 4) == 0,
                  "a #### program made for a 3DS takes the game it is given for (WHLO)");
            check(romGameOf("half-life-nds-port.nds") == 0 && romGameOf("blue-shift-nds-port.nds") == 1 &&
                      romGameOf("opposing-force-nds-port.nds") == 2 && romGameOf("other.nds") == -1,
                  "each game's program by its name");
        }

        // Names.
        bool names = true;
        for (const auto &want : kWant)
        {
            Device back = Device::Ds;
            names = names && deviceFromName(deviceName(want.device), back) && back == want.device;
        }
        Device none = Device::Dsi;
        check(names && !deviceFromName("wii", none) && none == Device::Dsi && kDefaultDevice == Device::Ds,
              "each console by its name (dsi, 3ds, ds, emulator), no other; ds when not told");

        // On the card: made for another console, it is written again.
        const fs::path file = root / "card" / kRomNames[0];
        std::vector<std::uint8_t> forDs, for3ds;
        romFor(built, 0, Device::Ds, forDs, why);
        romFor(built, 0, Device::ThreeDs, for3ds, why);
        check(putRom(forDs, file, why) == RomPut::Written && putRom(forDs, file, why) == RomPut::Same &&
                  putRom(for3ds, file, why) == RomPut::Written && read(file).compare(kGameCodeAt, 4, "WHLD") == 0,
              "a card's program made for another console is written again, not left as it was");
    }

    /// Where the relay is: written when the card has nothing, never over
    /// what it has.
    /// The game's icon from the card into its program's banner: the icon,
    /// and each check the banner's version has, right; nothing else changed.
    void testIcon(const fs::path &root)
    {
        constexpr std::size_t kBanner = 0x1000;
        auto withBanner = [](int version)
        {
            std::vector<std::uint8_t> rom = madeUpRom("WHLD");
            rom[kBannerOffsetAt] = 0x00;
            rom[kBannerOffsetAt + 1] = 0x10;
            rom[kBannerOffsetAt + 2] = rom[kBannerOffsetAt + 3] = 0;
            rom[kBanner] = static_cast<std::uint8_t>(version);
            rom[kBanner + 1] = static_cast<std::uint8_t>(version >> 8);
            return rom;
        };
        std::vector<std::uint8_t> icon(hldata::kIconBytes);
        for (std::size_t i = 0; i < icon.size(); ++i)
            icon[i] = static_cast<std::uint8_t>(i * 13 + 5);
        std::string why;
        for (const int version : {1, 2, 3, 0x103})
        {
            const std::vector<std::uint8_t> built = withBanner(version);
            std::vector<std::uint8_t> rom = built;
            const int checks = version & 0xFF;
            bool ok = putIcon(rom, icon, why) && std::memcmp(rom.data() + kBanner + 0x20, icon.data(), icon.size()) == 0;
            const std::size_t covered[] = {0x840, 0x940, 0xA40};
            for (int c = 0; c < 3; ++c)
            {
                const std::uint16_t crc = static_cast<std::uint16_t>(rom[kBanner + 2 + c * 2] | rom[kBanner + 3 + c * 2] << 8);
                if (c < checks)
                    ok = ok && crc == crcHere(rom.data() + kBanner + 0x20, covered[c] - 0x20);
            }
            for (std::size_t i = 0; ok && i < rom.size(); ++i)
            {
                const bool iconBytes = i >= kBanner + 0x20 && i < kBanner + 0x20 + icon.size();
                const bool checkBytes = i >= kBanner + 2 && i < kBanner + 2 + static_cast<std::size_t>(checks) * 2;
                ok = iconBytes || checkBytes || rom[i] == built[i];
            }
            const std::string message = "a banner of version " + std::to_string(version) + " takes the icon, its checks right";
            check(ok, message.c_str());
        }
        {
            std::vector<std::uint8_t> none = madeUpRom("WHLD"), old = withBanner(0), outside = withBanner(1);
            none[kBannerOffsetAt] = none[kBannerOffsetAt + 1] = none[kBannerOffsetAt + 2] = none[kBannerOffsetAt + 3] = 0;
            outside[kBannerOffsetAt + 1] = 0x3F;
            check(!putIcon(none, icon, why) && !putIcon(old, icon, why) && !putIcon(outside, icon, why) &&
                      !putIcon(old, std::vector<std::uint8_t>(16), why),
                  "no icon into a program with no banner, or one of no version known, or out of it; nor a part of one");
        }
        // On the card: each game's, in its own folder; only a whole one.
        const fs::path data = root / "_nds" / "hl_nds" / "data";
        put(data / hldata::kIconFile, std::string(icon.begin(), icon.end()));
        put(data / "gearbox" / hldata::kIconFile, std::string(10, 'x'));
        std::vector<std::uint8_t> got;
        check(iconIn(data, 0, got) && got == icon, "Half-Life's icon read from the card");
        check(!iconIn(data, 2, got) && got.empty() && !iconIn(data, 1, got) && !iconIn(data, 7, got),
              "... and none for a game whose is cut short, or not there, or no game");
    }

    void testServerIni(const fs::path &root)
    {
        const fs::path file = root / "card" / "_nds" / "hl_nds" / "data" / "server.ini";
        std::string why;
        const std::string want = std::string("host = ") + kRelayHost + "\nport = " + std::to_string(kRelayPort) + "\n";
        check(putServerIni(root / "card", why) == IniPut::Written && read(file).find(want) != std::string::npos,
              "a card with no server.ini is given the project's relay");
        put(file, std::string("# my notes\nhost = ") + kRelayOldHost + "\nport = 27600\n");
        check(putServerIni(root / "card", why) == IniPut::Moved &&
                  read(file) == std::string("# my notes\nhost = ") + kRelayHost + "\nport = 27600\n" &&
                  !fs::exists(file.string() + ".new"),
              "one that says where the project's relay was is told where it is, the rest kept");
        check(putServerIni(root / "card", why) == IniPut::Kept, "... once");
        put(file, "host = my.own.relay\n");
        check(putServerIni(root / "card", why) == IniPut::Kept && read(file) == "host = my.own.relay\n",
              "... and one that says another relay is kept as it is");
        put(root / "blocked", "a file, not a folder");
        check(putServerIni(root / "blocked", why) == IniPut::Failed && !why.empty(), "a card that cannot be written says why");
    }

    /// Where the stage goes when it is not said: never in the folder the
    /// converter is run from, nor beside a card at a root; beside the card
    /// only if a stage is there already.
    void testStage(const fs::path &root)
    {
        const fs::path cache = root / "cache";
        bool kept = true;
        const fs::path relative = defaultStage("hlds", cache, kept);
        check(!kept && relative.parent_path() == cache / "hlds-convert" &&
                  relative.filename().string().rfind("stage-", 0) == 0,
              "a card given as a folder of the working folder: its stage in the user's cache, not beside it");
        check(defaultStage("hlds", cache, kept) == relative, "... the same one each run (the next run finds it)");
        check(defaultStage(root / "another", cache, kept) != relative, "... and another card has another");
        const fs::path top = defaultStage(root.root_path(), cache, kept);
        check(!kept && top.parent_path() == cache / "hlds-convert",
              "a card at a drive's or mount's root: its stage in the cache, not beside the root");

        // A card converted before, its stage beside it: carried on with.
        const fs::path card = root / "card";
        put(root / "card-stage" / "_nds" / "hl_nds" / "data" / "manifest.bin");
        check(defaultStage(card, cache, kept) == root / "card-stage" && kept,
              "a card whose stage is beside it already keeps it there");
        check(defaultStage(root / "card" / "", cache, kept) == root / "card-stage" && kept, "... given with a slash at its end too");
        check(defaultStage(root / "fresh", fs::path(), kept) == root / "fresh-stage" && !kept,
              "no cache folder on this system: beside the card, as before");
        check(!userCacheFolder().empty(), "this system says where its user's cache is");
    }

    void testParts()
    {
        check(partOfMap("t0a0b1") == Part::HazardCourse, "Hazard Course");
        check(partOfMap("hldemo2") == Part::Uplink, "Uplink");
        check(partOfMap("stalkyard") == Part::Multiplayer && partOfMap("crossfire") == Part::Multiplayer, "multiplayer");
        check(partOfMap("c1a0") == Part::Campaign && partOfMap("c0a0e") == Part::Campaign, "campaign");
        const std::uint64_t mb = 1024 * 1024;
        check(spaceFor(125) > 600 * mb && spaceFor(125) < 800 * mb, "the whole game's size");
        check(partOfMap(hldata::kGameBlueShift, "ba_tram1") == Part::Campaign &&
                  partOfMap(hldata::kGameOpFor, "of0a0") == Part::Campaign &&
                  partOfMap(hldata::kGameOpFor, "op4_bootcamp") == Part::Multiplayer &&
                  partOfMap(hldata::kGameHalfLife, "t0a0") == Part::HazardCourse &&
                  partOfMap(hldata::kGameHunger, "they30a") == Part::Campaign &&
                  partOfMap(hldata::kGameHunger, "thintro") == Part::Campaign &&
                  partOfMap(hldata::kGameHunger, "thdm1") == Part::Multiplayer,
              "an expansion's maps are its campaign, op4* and thdm* its matches");
        check(expansionMap("of0a0") && expansionMap("op4_bootcamp") && expansionMap("op4ctf_wonderland") &&
                  expansionMap("op4cp_park") && expansionMap("they1") && !expansionMap("thdm2"),
              "Opposing Force's deathmatch and Capture the Flag maps are installed, op4cp_park's points too; not "
              "They Hunger's deathmatch maps");
    }

    void testMapChoice()
    {
        using hldata::kGameHalfLife;
        const std::vector<std::string> all = {"c0a0", "c0a0a", "c1a0", "crossfire", "hldemo1", "hldemo2", "t0a0", "t0a0a"};
        check(startMapOf(kGameHalfLife, all) == "c0a0", "the game's own first map");
        check(startMapOf(kGameHalfLife, {"crossfire", "c1a0", "c0a0a"}) == "c1a0",
              "without it, the first campaign map, not a match's");
        check(startMapOf(kGameHalfLife, {"crossfire", "t0a0"}) == "crossfire", "no campaign: the first map");
        check(startMapOf(kGameHalfLife, {}).empty(), "none: none");
        check(startMapOf(hldata::kGameOpFor, {"of1a1", "of0a0"}) == "of0a0", "Opposing Force's own");
        check(startMapOf(hldata::kGameOpFor, {"op4_park", "of1a1"}) == "of1a1", "... else its campaign's");

        const LeftOut none = leftOut(kGameHalfLife, all, all);
        check(none.count == 0 && !none.start && none.campaign == 0 && !none.hazardCourse && !none.uplink, "nothing left out");
        const LeftOut some = leftOut(kGameHalfLife, all, {"c0a0", "c1a0", "crossfire", "hldemo1", "t0a0", "t0a0a"});
        check(some.count == 2 && !some.start && some.campaign == 1 && !some.hazardCourse && some.uplink,
              "a campaign map and part of Uplink");
        const LeftOut parts = leftOut(kGameHalfLife, all, {"c0a0a", "c1a0"});
        check(parts.count == 6 && parts.start && parts.campaign == 1 && !parts.hazardCourse && !parts.uplink,
              "whole parts left out cost no demo; the first map does");
        const LeftOut noCampaign = leftOut(kGameHalfLife, all, {"crossfire"});
        check(noCampaign.campaign == 0, "no campaign at all: no level change goes nowhere");
        check(leftOut(kGameHalfLife, {"C0A0", "t0a0"}, {"c0a0"}).count == 1, "names in any case");
    }

    void testCardModes(const fs::path &card)
    {
        using V = std::vector<std::string>;
        const fs::path data = card / "_nds" / "hl_nds" / "data";
        put(data / "maps" / "c1a0.npac");
        put(data / "maps" / "C0A0.npac");
        put(data / "maps" / "c0a0.hlm");
        put(data / "bshift" / "maps" / "ba_tram1.npac");
        check(mapsOnCard(card, hldata::kGameHalfLife) == V{"c0a0", "c1a0"},
              "a game's maps on the card: by their archives, lower-case, not another game's");
        check(mapsOnCard(card, hldata::kGameBlueShift) == V{"ba_tram1"}, "an expansion's, in its folder");
        check(mapsOnCard(card / "none", hldata::kGameHalfLife).empty(), "no card: none");
        const V there = {"c0a0", "c1a0", "c2a1"};
        check(mapsAfter(CardMode::Replace, {"c3a1", "c1a0"}, there) == V{"c1a0", "c3a1"}, "replace: the chosen alone");
        check(mapsAfter(CardMode::Add, {"c3a1", "c1a0"}, there) == V{"c0a0", "c1a0", "c2a1", "c3a1"},
              "add: the chosen with those there");
        check(mapsAfter(CardMode::Remove, {"c3a1", "c1a0"}, there) == V{"c0a0", "c2a1"},
              "remove: those there less the chosen (one not there changes nothing)");
        check(mapsAfter(CardMode::Remove, there, there).empty(), "... all of them: none");
    }

    /// Whose maps a card has of a game, by the list on it.
    void testEdition(const fs::path &root)
    {
        const fs::path data = root / "_nds/hl_nds/data";
        check(editionOnCard(root, hldata::kGameHalfLife) == -1, "edition: a card with none of the game");
        hldata::Manifest manifest;
        manifest.startMap = "c0a0";
        manifest.format = hldata::kManifestPcVersion;
        const auto list = [&]
        {
            const auto bytes = hldata::writeManifest(manifest);
            put(data / "manifest.bin", std::string(bytes.begin(), bytes.end()));
        };
        list();
        check(editionOnCard(root, hldata::kGameHalfLife) == hldata::kEditionPc, "edition: the PC's");
        manifest.format = hldata::kManifestVersion;
        manifest.edition = hldata::kEditionPs2;
        list();
        check(editionOnCard(root, hldata::kGameHalfLife) == hldata::kEditionPs2, "edition: the PlayStation 2 version's");
        check(editionOnCard(root, hldata::kGameDecay) == -1, "edition: each game by its own list");
        put(data / "manifest.bin", "something older");
        check(editionOnCard(root, hldata::kGameHalfLife) == hldata::kEditionPc, "edition: one that can't be read is the PC's");
        check(editionOnCard(root, hldata::kGameCount) == -1, "edition: no such game");
    }

    /// A picture made for this test, 48 x 72: red and green over blue and
    /// yellow, as a JPEG file.
    constexpr std::uint8_t kFourColours[] = {
            0xFF, 0xD8, 0xFF, 0xE0, 0x00, 0x10, 0x4A, 0x46, 0x49, 0x46, 0x00, 0x01, 0x01, 0x00, 0x00, 0x01, 0x00, 0x01,
            0x00, 0x00, 0xFF, 0xDB, 0x00, 0x43, 0x00, 0x0D, 0x09, 0x0A, 0x0B, 0x0A, 0x08, 0x0D, 0x0B, 0x0A, 0x0B, 0x0E,
            0x0E, 0x0D, 0x0F, 0x13, 0x20, 0x15, 0x13, 0x12, 0x12, 0x13, 0x27, 0x1C, 0x1E, 0x17, 0x20, 0x2E, 0x29, 0x31,
            0x30, 0x2E, 0x29, 0x2D, 0x2C, 0x33, 0x3A, 0x4A, 0x3E, 0x33, 0x36, 0x46, 0x37, 0x2C, 0x2D, 0x40, 0x57, 0x41,
            0x46, 0x4C, 0x4E, 0x52, 0x53, 0x52, 0x32, 0x3E, 0x5A, 0x61, 0x5A, 0x50, 0x60, 0x4A, 0x51, 0x52, 0x4F, 0xFF,
            0xDB, 0x00, 0x43, 0x01, 0x0E, 0x0E, 0x0E, 0x13, 0x11, 0x13, 0x26, 0x15, 0x15, 0x26, 0x4F, 0x35, 0x2D, 0x35,
            0x4F, 0x4F, 0x4F, 0x4F, 0x4F, 0x4F, 0x4F, 0x4F, 0x4F, 0x4F, 0x4F, 0x4F, 0x4F, 0x4F, 0x4F, 0x4F, 0x4F, 0x4F,
            0x4F, 0x4F, 0x4F, 0x4F, 0x4F, 0x4F, 0x4F, 0x4F, 0x4F, 0x4F, 0x4F, 0x4F, 0x4F, 0x4F, 0x4F, 0x4F, 0x4F, 0x4F,
            0x4F, 0x4F, 0x4F, 0x4F, 0x4F, 0x4F, 0x4F, 0x4F, 0x4F, 0x4F, 0x4F, 0x4F, 0x4F, 0x4F, 0xFF, 0xC0, 0x00, 0x11,
            0x08, 0x00, 0x48, 0x00, 0x30, 0x03, 0x01, 0x22, 0x00, 0x02, 0x11, 0x01, 0x03, 0x11, 0x01, 0xFF, 0xC4, 0x00,
            0x18, 0x00, 0x01, 0x01, 0x01, 0x01, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0x00, 0x05, 0x07, 0x03, 0x06, 0xFF, 0xC4, 0x00, 0x1B, 0x10, 0x01, 0x00, 0x00, 0x07, 0x00, 0x00, 0x00, 0x00,
            0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x13, 0x15, 0x62, 0x64, 0xA1, 0xA3, 0xE1, 0xFF, 0xC4,
            0x00, 0x1A, 0x01, 0x01, 0x00, 0x02, 0x03, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0x00, 0x06, 0x02, 0x04, 0x01, 0x05, 0x07, 0x03, 0xFF, 0xC4, 0x00, 0x2B, 0x11, 0x00, 0x01, 0x00, 0x05, 0x0B,
            0x04, 0x03, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x02, 0x04, 0x06, 0x11, 0x03,
            0x13, 0x14, 0x31, 0x41, 0x43, 0x51, 0x52, 0x82, 0xA1, 0xD1, 0x15, 0x21, 0xC1, 0xC2, 0x33, 0x71, 0xB1, 0xFF,
            0xDA, 0x00, 0x0C, 0x03, 0x01, 0x00, 0x02, 0x11, 0x03, 0x11, 0x00, 0x3F, 0x00, 0x8C, 0x03, 0x5A, 0x2E, 0x0A,
            0x89, 0x6A, 0x88, 0x2C, 0x16, 0x79, 0xAE, 0xB5, 0x78, 0x00, 0x22, 0x15, 0x25, 0x80, 0xF5, 0x3A, 0x98, 0x54,
            0x4B, 0x54, 0x41, 0x60, 0xB3, 0xCD, 0x75, 0xAB, 0xC0, 0x01, 0x10, 0xA9, 0x1A, 0x35, 0x39, 0x23, 0x53, 0x97,
            0x20, 0xD3, 0xA5, 0xB2, 0x64, 0xDD, 0x3C, 0x89, 0xFA, 0x9B, 0x56, 0x6D, 0x91, 0xC1, 0xD6, 0x35, 0x39, 0x7B,
            0x29, 0x0D, 0xCE, 0xBE, 0xBC, 0x43, 0x51, 0x1A, 0x78, 0xA4, 0x94, 0x64, 0x9B, 0x99, 0x44, 0x23, 0x18, 0xDB,
            0x54, 0x31, 0x30, 0x95, 0x92, 0xDB, 0xF3, 0xF7, 0x85, 0x56, 0x57, 0xF5, 0x0C, 0x08, 0xB2, 0x1B, 0x9D, 0x7D,
            0x24, 0x37, 0x3A, 0xFA, 0xB4, 0x0D, 0x52, 0xA5, 0x71, 0xFC, 0x23, 0x40, 0x67, 0xCB, 0xBA, 0x79, 0x32, 0xE0,
            0x1D, 0x68, 0xA6, 0x1A, 0x8B, 0x2E, 0x6A, 0x21, 0xCF, 0x65, 0xCE, 0xAF, 0x52, 0xE3, 0x25, 0xA0, 0x00, 0xE2,
            0xE1, 0x97, 0x00, 0xEC, 0x46, 0x9C, 0x35, 0x10, 0x0E, 0x7B, 0x2E, 0x75, 0x7A, 0x97, 0x19, 0x2D, 0x00, 0x07,
            0x17, 0x0F, 0xFF, 0xD9};

    /// The covers for the console's menus (BoxArt.hpp).
    void testCovers(const fs::path &root)
    {
        const auto near = [](const std::uint8_t *at, int a, int b, int c)
        { return std::abs(at[0] - a) < 14 && std::abs(at[1] - b) < 14 && std::abs(at[2] - c) < 14; };
        const auto word = [](const std::string &bytes, std::size_t at)
        {
            std::uint32_t v = 0;
            for (std::size_t i = 4; i-- > 0;)
                v = v << 8 | static_cast<std::uint8_t>(bytes[at + i]);
            return v;
        };
        Picture picture;
        check(!readPicture({}, picture) && !readPicture(std::span(kFourColours).first(200), picture), "covers: not a whole picture");
        check(readPicture(kFourColours, picture) && picture.width == 48 && picture.height == 72, "covers: a JPEG read");
        if (picture.rgb.size() != 48 * 72 * 3)
            return;
        // Its whole width, and the part of its height asked for.
        const Picture top = coverCut(picture, 16, 8, 0), low = coverCut(picture, 16, 8, 1000);
        check(top.rgb.size() == 16 * 8 * 3 && near(&top.rgb[0], 200, 40, 30) && near(&top.rgb[15 * 3], 30, 180, 50),
              "covers: cut from the top");
        check(near(&low.rgb[0], 40, 60, 210) && near(&low.rgb[(8 * 16 - 1) * 3], 230, 220, 40), "covers: ... from the bottom");
        const Picture tall = coverCut(picture, 4, 16, 0);
        check(near(&tall.rgb[0], 200, 40, 30) && near(&tall.rgb[(16 * 4 - 1) * 3], 230, 220, 40),
              "covers: one taller than the picture takes the middle of its width");

        const std::string jpeg(std::begin(kFourColours), std::end(kFourColours));
        const std::string half = kRomNames[hldata::kGameHalfLife], shift = kRomNames[hldata::kGameBlueShift],
                          opfor = kRomNames[hldata::kGameOpFor], decay = kRomNames[hldata::kGameDecay];
        // Where Steam keeps them: a folder a game, one more in it, or all
        // in one.
        const fs::path steam = root / "Steam", cache = steam / "appcache/librarycache";
        put(cache / "70/library_600x900.jpg", jpeg);
        put(cache / "130/0a1b2c/library_capsule.jpg", jpeg);
        put(cache / "50_library_600x900.jpg", jpeg);
        check(steamCover({root / "none", steam}, hldata::kGameHalfLife) == cache / "70/library_600x900.jpg" &&
                  steamCover({steam}, hldata::kGameBlueShift) == cache / "130/0a1b2c/library_capsule.jpg" &&
                  steamCover({steam}, hldata::kGameOpFor) == cache / "50_library_600x900.jpg",
              "covers: found the three ways Steam has kept them");
        check(steamCover({steam}, hldata::kGameDecay).empty() && steamCover({root / "none"}, hldata::kGameHalfLife).empty(),
              "covers: none for a game Steam doesn't sell, or has not here");
        check(steamOf(steam / "steamapps/common/Half-Life/valve") == steam && steamOf(root / "Half-Life/valve").empty(),
              "covers: the Steam a game's folder is in");

        // A card with neither menu is left as it is.
        const fs::path card = root / "card";
        for (const std::string &name : {half, shift, decay})
            put(card / name);
        Covers done;
        std::string why;
        check(putCovers(card, {steam}, done, why) && done.put.empty() && describe(done).empty() && !fs::exists(card / "_nds") &&
                  !fs::exists(card / "_pico"),
              "covers: nothing for a card with no such menu");

        // One with both (their folders in whatever case the card has them).
        fs::create_directories(card / "_nds/twilightmenu");
        fs::create_directories(card / "_pico");
        const fs::path art = card / "_nds/twilightmenu/boxart", user = card / "_pico/covers/user";
        check(putCovers(card, {steam}, done, why) && done.put == std::vector<int>{hldata::kGameHalfLife, hldata::kGameBlueShift} &&
                  done.none == std::vector<int>{hldata::kGameDecay} && done.kept.empty(),
              "covers: one for each game on the card that Steam has one of");
        check(!fs::exists(art / (opfor + ".png")) && !fs::exists(art / (decay + ".png")), "covers: ... and for no other");
        const std::string png = read(art / (shift + ".png")), bmp = read(user / (shift + ".bmp"));
        check(png.size() > 100 && png.size() <= kTwilightMost && png.compare(0, 8, "\x89PNG\r\n\x1A\n") == 0 && static_cast<std::uint8_t>(png[19]) == 128 &&
                  static_cast<std::uint8_t>(png[23]) == 115,
              "covers: TWiLight Menu++'s size, small enough for it to keep");
        // (Header 8 + 25, the data's 8, zlib's 2, a block's 5, a row's filter.)
        Picture back;
        check(readPicture(std::span(reinterpret_cast<const std::uint8_t *>(png.data()), png.size()), back) && back.width == 128 &&
                  back.height == 115 && back.rgb == coverCut(picture, 128, 115, 0).rgb,
              "covers: ... and a sound PNG, read back the same");
        check(png.size() > 100 && near(reinterpret_cast<const std::uint8_t *>(&png[8 + 25 + 8 + 2 + 5 + 1]), 200, 40, 30),
              "covers: ... its first pixel");
        check(bmp.size() == 14 + 40 + 1024 + 128 * 96 && bmp.compare(0, 2, "BM") == 0 && word(bmp, 10) == 0x436 && word(bmp, 14) == 40 &&
                  word(bmp, 18) == 128 && word(bmp, 22) == 96 && word(bmp, 26) == (8 << 16 | 1) && word(bmp, 30) == 0 && word(bmp, 46) == 0,
              "covers: Pico Launcher's kind of BMP");
        if (bmp.size() == 14 + 40 + 1024 + 128 * 96)
        {
            const auto colourAt = [&](int x, int y) // (its rows from the bottom up, its colours blue first)
            { return reinterpret_cast<const std::uint8_t *>(&bmp[54 + 4 * static_cast<std::uint8_t>(bmp[static_cast<std::size_t>(0x436 + (95 - y) * 128 + x)])]); };
            check(near(colourAt(0, 0), 30, 40, 200) && near(colourAt(105, 0), 50, 180, 30) && near(colourAt(0, 95), 210, 60, 40) &&
                      near(colourAt(127, 0), 0, 0, 0),
                  "covers: ... the right way up, the unseen columns black");
        }

        // What is there stays, the player's own by whichever name.
        put(art / (half + ".png"), "mine");
        put(card / opfor);
        put(art / "WHLO.png", "mine");
        put(card / "_pico/covers/nds/WHLO.bmp", "mine");
        check(putCovers(card, {steam}, done, why) && done.put.empty() &&
                  done.kept == std::vector<int>{hldata::kGameHalfLife, hldata::kGameBlueShift, hldata::kGameOpFor} &&
                  read(art / (half + ".png")) == "mine" && read(art / (shift + ".png")) == png && !fs::exists(art / (opfor + ".png")),
              "covers: one that is there already is kept");
        // A cover that can't be read is none.
        fs::remove(art / (shift + ".png"));
        put(cache / "130/0a1b2c/library_capsule.jpg", "not a picture");
        check(putCovers(card, {steam}, done, why) && done.put.empty() && !fs::exists(art / (shift + ".png")),
              "covers: a damaged one is left out");
    }
} // namespace

int main()
{
    const fs::path root = fs::temp_directory_path() / "hlds_test_install";
    std::error_code ec;
    fs::remove_all(root, ec);
    testVdf();
    testGame(root / "g");
    testFind(root / "f");
    testVolumes();
    testLook(root);
    testCopy(root / "c");
    testOneGame(root / "o");
    testRomPut(root / "r");
    testEdition(root / "e");
    testBothVersions(root / "both");
    testRomFor(root / "h");
    testIcon(root / "i");
    testServerIni(root / "s");
    testStage(root / "st");
    testCovers(root / "cv");
    testParts();
    testMapChoice();
    testCardModes(root / "m");
    fs::remove_all(root, ec);
    if (failures == 0)
        std::printf("test_install: ok\n");
    return failures == 0 ? 0 : 1;
}
