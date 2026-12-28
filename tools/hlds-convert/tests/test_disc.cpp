// The game on a disc image (install/DiscImage.hpp): images made here
// (TestIso.hpp) with each kind of name an image may have, its game found and
// copied off it into a folder the converter then reads as any other; a
// copy stopped half-way and carried on; images that are damaged or made to
// harm, refused without a crash.
//
// test_disc --with-tool <xorriso|genisoimage|mkisofs> also reads an image
// made by a real tool (CMake adds it as disc_tool when one is found).

#include <atomic>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#ifndef _WIN32
#include <fcntl.h>
#include <sys/stat.h>
#endif

#include "DiscImage.hpp"
#include "Install.hpp"
#include "TestBspBuilder.hpp"
#include "TestIso.hpp"
#include "TestPs2.hpp"
#include "hlds/Converter.hpp"

namespace fs = std::filesystem;
using namespace hldstest;
using namespace hlds::install;

namespace
{
    std::vector<std::uint8_t> text(const std::string &s)
    {
        return std::vector<std::uint8_t>(s.begin(), s.end());
    }

    /// A small Half-Life: its Hazard Course, Blue Shift beside it, a French
    /// translation, and a mod that is not copied.
    std::vector<IsoFile> game(const std::string &under)
    {
        const std::vector<std::uint8_t> room = buildBoxRoom();
        std::vector<std::uint8_t> big(5000);
        for (std::size_t i = 0; i < big.size(); ++i)
            big[i] = static_cast<std::uint8_t>(i * 7 + 3);
        return {
            {under + "valve/liblist.gam", text("game \"Half-Life\"\n")},
            {under + "valve/maps/t0a0.bsp", room},
            {under + "valve/maps/t0a0d.bsp", room},
            {under + "valve/sound/ambience/a_long_name_for_rock_ridge.wav", big},
            {under + "valve_french/titles.txt", text("// French\n")},
            {under + "bshift/maps/ba_tram1.bsp", room},
            {under + "bshift/maps/ba_hazard1.bsp", room},
            {under + "cstrike/maps/de_dust.bsp", room},
            {"readme.txt", text("a disc\n")},
        };
    }

    void writeFile(const fs::path &path, const std::vector<std::uint8_t> &bytes)
    {
        fs::create_directories(path.parent_path());
        std::ofstream out(path, std::ios::binary | std::ios::trunc);
        out.write(reinterpret_cast<const char *>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    }

    std::vector<std::uint8_t> readAll(const fs::path &path)
    {
        std::ifstream in(path, std::ios::binary);
        return std::vector<std::uint8_t>((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    }

    std::int64_t mtime(const fs::path &path)
    {
#ifdef _WIN32
        (void)path;
        return kIsoTime; // (checked on the other systems)
#else
        struct stat st;
        return stat(path.c_str(), &st) == 0 ? static_cast<std::int64_t>(st.st_mtime) : -1;
#endif
    }

    /// The copy of `files`' game as the converter needs it.
    void checkCopy(const GameFolder &copy, const std::vector<IsoFile> &files, const std::string &under,
                   const char *label)
    {
        std::string what = std::string(label) + ": ";
        check(copy.ok && copy.hazardCourse && copy.maps == 2, (what + "the copy is the game").c_str());
        check(copy.expansions.size() == 1, (what + "with Blue Shift beside it").c_str());
        const fs::path root = copy.valve.parent_path();
        bool same = true, times = true;
        for (const IsoFile &file : files)
        {
            if (file.path.rfind(under, 0) != 0 || file.path.find("cstrike") != std::string::npos ||
                file.path == "readme.txt")
                continue;
            const fs::path at = root / file.path.substr(under.size());
            same = same && readAll(at) == file.data;
            times = times && mtime(at) == kIsoTime;
        }
        check(same, (what + "every file copied as it is").c_str());
        check(times, (what + "each with the image's time").c_str());
        check(!fs::exists(root / "cstrike"), (what + "and a mod beside it left out").c_str());
        check(!fs::exists(copy.valve.parent_path().parent_path() / "readme.txt") && !fs::exists(root / "readme.txt"),
              (what + "and nothing but the game").c_str());

        hlds::ConvertOptions options;
        options.gameDir = copy.valve;
        options.cardRoot = root / "card";
        options.textures = false;
        fs::create_directories(options.cardRoot);
        hlds::Converter converter(options);
        check(converter.preflight().empty(), (what + "the converter takes the copy").c_str());
        const auto maps = converter.listMaps();
        check(maps.size() == 2 && maps[0] == "t0a0", (what + "and lists its maps").c_str());
        const auto languages = hlds::gameLanguages(copy.valve);
        check(languages.size() == 1 && languages[0] == "french", (what + "and its translation").c_str());
    }

    void testKind(const fs::path &temp, const char *label, const IsoOptions &options)
    {
        const std::string under = "Half-Life/";
        const auto files = game(under);
        const fs::path image = temp / (std::string(label) + ".iso");
        writeFile(image, makeIso(files, options));

        DiscImage disc;
        std::string why;
        check(disc.open(image, why), (std::string(label) + ": the image opens").c_str());
        if (!why.empty())
            std::printf("  (%s)\n", why.c_str());
        const auto found = searchTree(disc, fs::path(), 8, 4000);
        check(found.size() == 1, (std::string(label) + ": one game found in it").c_str());
        if (found.empty())
            return;
        // (Names as the image has them: Rock Ridge's and Joliet's as typed,
        // plain ISO 9660's lower-cased.)
        const std::string where = options.rockRidge || options.joliet ? "Half-Life/valve" : "half-life/valve";
        check(found[0].valve == fs::path(where), (std::string(label) + ": at its place").c_str());

        GameFolder copy;
        const fs::path cache = temp / (std::string(label) + "-cache");
        check(gameFromImage(image, cache, nullptr, nullptr, copy, why), (std::string(label) + ": copied").c_str());
        if (!why.empty())
            std::printf("  (%s)\n", why.c_str());
        const std::string copiedUnder = options.rockRidge || options.joliet ? under : "half-life/";
        std::vector<IsoFile> expected = files;
        if (!(options.rockRidge || options.joliet))
        {
            for (IsoFile &file : expected)
            {
                for (char &c : file.path)
                    c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            }
        }
        checkCopy(copy, expected, copiedUnder, label);
        check(copy.image == image, (std::string(label) + ": the copy knows its image").c_str());
    }

    void testCarryOn(const fs::path &temp)
    {
        const auto files = game("");
        const fs::path image = temp / "carry.iso";
        writeFile(image, makeIso(files, IsoOptions{true}));
        DiscImage disc;
        std::string why;
        check(disc.open(image, why), "carry: opens");
        const auto found = searchTree(disc, fs::path(), 8, 4000);
        check(found.size() == 1 && found[0].valve == fs::path("valve"), "carry: a game at the image's root");
        if (found.empty())
            return;
        const fs::path folder = copyFolder(disc, temp / "carry-cache");

        // Stopped after the first file: no game yet, and why.
        std::atomic<bool> stop{false};
        int calls = 0;
        GameFolder copy;
        const bool done = copyGame(disc, found[0], folder,
                                   [&](std::uint64_t, std::uint64_t, const std::string &)
                                   {
                                       if (++calls == 2)
                                           stop = true;
                                   },
                                   &stop, copy, why);
        check(!done && why == "Stopped.", "carry: a stopped copy says so");

        // Carried on: all of it; then a file made different, of the same
        // size and time, is left as it is (it is not copied again).
        stop = false;
        check(copyGame(disc, found[0], folder, nullptr, &stop, copy, why), "carry: carried on, it finishes");
        checkCopy(copy, files, "", "carry");
        const fs::path liblist = copy.valve / "liblist.gam";
        std::vector<std::uint8_t> other = readAll(liblist);
        other[0] = 'X';
        writeFile(liblist, other);
        hlds::install::GameFolder again;
#ifndef _WIN32
        struct timespec times[2] = {{static_cast<time_t>(kIsoTime), 0}, {static_cast<time_t>(kIsoTime), 0}};
        utimensat(AT_FDCWD, liblist.c_str(), times, 0);
        check(copyGame(disc, found[0], folder, nullptr, nullptr, again, why) && readAll(liblist)[0] == 'X',
              "carry: what is there already is not copied again");
#endif
    }

    void testExtents(const fs::path &temp)
    {
        std::vector<std::uint8_t> big(3 * 2048 + 100);
        for (std::size_t i = 0; i < big.size(); ++i)
            big[i] = static_cast<std::uint8_t>(i ^ (i >> 8));
        IsoOptions options;
        options.extentBytes = 2048;
        const fs::path image = temp / "extents.iso";
        writeFile(image, makeIso({{"big.bin", big}}, options));
        DiscImage disc;
        std::string why;
        check(disc.open(image, why), "extents: opens");
        std::vector<SourceEntry> entries;
        check(disc.list(fs::path(), entries) && entries.size() == 1 && entries[0].size == big.size(),
              "extents: a file in four extents is one file, its whole size");
        std::vector<std::uint8_t> back(big.size());
        check(disc.read("big.bin", 0, back.data(), back.size(), why) && back == big, "extents: and reads back whole");
        std::uint8_t middle[300];
        check(disc.read("big.bin", 2000, middle, sizeof(middle), why) && std::memcmp(middle, big.data() + 2000, 300) == 0,
              "extents: or a piece across two of them");
        check(!disc.read("big.bin", big.size() - 10, middle, 20, why), "extents: never past its end");
    }

    void testRockRidgeContinued(const fs::path &temp)
    {
        IsoOptions options;
        options.rockRidge = true;
        options.continueAfter = 10;
        const fs::path image = temp / "continued.iso";
        writeFile(image, makeIso({{"folder/a_name_much_longer_than_ten.txt", text("x")}}, options));
        DiscImage disc;
        std::string why;
        std::vector<SourceEntry> entries;
        check(disc.open(image, why) && disc.list("folder", entries) && entries.size() == 1 &&
                  entries[0].name == fs::path("a_name_much_longer_than_ten.txt"),
              "Rock Ridge: a name that goes on in a continuation area is whole");
    }

    std::size_t findBytes(const std::vector<std::uint8_t> &in, const std::string &what)
    {
        for (std::size_t i = 0; i + what.size() <= in.size(); ++i)
        {
            if (std::memcmp(in.data() + i, what.data(), what.size()) == 0)
                return i;
        }
        return std::string::npos;
    }

    void testHarm(const fs::path &temp)
    {
        const auto files = game("Half-Life/");
        const std::vector<std::uint8_t> good = makeIso(files);
        std::string why;

        // Cut short: refused, or its files said to be past its end.
        {
            std::vector<std::uint8_t> cut(good.begin(), good.begin() + static_cast<std::ptrdiff_t>(good.size() / 2));
            writeFile(temp / "cut.iso", cut);
            GameFolder copy;
            why.clear();
            check(!gameFromImage(temp / "cut.iso", temp / "cut-cache", nullptr, nullptr, copy, why) && !why.empty(),
                  "harm: an image cut short is refused, saying why");
        }
        // Not an image at all.
        {
            writeFile(temp / "nothing.iso", std::vector<std::uint8_t>(70000, 0x5A));
            DiscImage disc;
            why.clear();
            check(!disc.open(temp / "nothing.iso", why) && !why.empty(), "harm: a file that is no image is refused");
        }
        // A folder that is its own child: read once, no loop.
        {
            std::vector<std::uint8_t> loop = good;
            const std::size_t at = findBytes(loop, "VALVE");
            check(at != std::string::npos, "harm: (the folder's record found)");
            if (at != std::string::npos)
            {
                // (Its record starts 33 bytes before its name; the root's
                // extent is in the primary descriptor's root record.)
                std::memcpy(loop.data() + at - 33 + 2, loop.data() + 16 * 2048 + 156 + 2, 8);
                writeFile(temp / "loop.iso", loop);
                DiscImage disc;
                why.clear();
                disc.open(temp / "loop.iso", why);
                check(true, "harm: a folder pointing back up does not loop for ever");
            }
        }
        // Names that would leave the copy's folder: left out.
        {
            std::vector<std::uint8_t> bad = makeIso({{"AB", text("1")}, {"A_B", text("2")}, {"OK", text("3")}});
            const std::size_t dots = findBytes(bad, "AB.;1"), slash = findBytes(bad, "A_B.;1");
            check(dots != std::string::npos && slash != std::string::npos, "harm: (the names found)");
            if (dots != std::string::npos && slash != std::string::npos)
            {
                std::memcpy(bad.data() + dots, "...;1", 5);
                bad[slash + 1] = '/';
                writeFile(temp / "names.iso", bad);
                DiscImage disc;
                std::vector<SourceEntry> entries;
                why.clear();
                check(disc.open(temp / "names.iso", why) && disc.list(fs::path(), entries) && entries.size() == 1 &&
                          entries[0].name == fs::path("ok"),
                      "harm: \"..\" and a name with a slash are left out");
            }
        }
        // UDF only: refused, saying so.
        {
            std::vector<std::uint8_t> udf(40 * 2048, 0);
            const char *ids[] = {"BEA01", "NSR02", "TEA01"};
            for (int i = 0; i < 3; ++i)
            {
                std::memcpy(udf.data() + (16 + i) * 2048 + 1, ids[i], 5);
                udf[(16 + i) * 2048 + 6] = 1;
            }
            writeFile(temp / "udf.iso", udf);
            DiscImage disc;
            why.clear();
            check(!disc.open(temp / "udf.iso", why) && why.find("UDF") != std::string::npos,
                  "harm: a UDF-only image is refused, saying what to do");
        }
    }

    void testSearch(const fs::path &temp)
    {
        // On a disc: a game folder ("Half-Life", with valve in it) two
        // folders down is found at a depth of 2, not of 1.
        const fs::path disc = temp / "mounted";
        for (const IsoFile &file : game("BACKUP/2001/Half-Life/"))
            writeFile(disc / file.path, file.data);
        check(searchTree(FolderSource(), disc, 2, 200).size() == 1, "search: a game two folders down is found");
        check(searchTree(FolderSource(), disc, 1, 200).empty(), "search: not past the depth asked for");
        check(searchTree(FolderSource(), disc, 3, 2).empty(), "search: nor past the folders allowed");
        check(isDiscFormat("iso9660") && isDiscFormat("UDF") && isDiscFormat("CDFS") && !isDiscFormat("squashfs") &&
                  !isDiscFormat("vfat"),
              "search: a disc's file systems, and not a snap's");
        const GameFolder found = checkGame(disc / "BACKUP/2001/Half-Life");
        const auto folders = foldersToCopy(FolderSource(), found);
        check(folders.size() == 3, "search: valve, Blue Shift and the French translation are copied");
    }

    int withTool(const std::string &tool, const fs::path &temp)
    {
        const fs::path tree = temp / "tool-tree";
        const auto files = game("Half-Life/");
        for (const IsoFile &file : files)
            writeFile(tree / file.path, file.data);
        const fs::path image = temp / "tool.iso";
        const bool xorriso = fs::path(tool).filename().string().find("xorriso") != std::string::npos;
        const std::string command = "\"" + tool + "\"" + (xorriso ? " -as mkisofs" : "") + " -quiet -J -R -o \"" +
                                    image.string() + "\" \"" + tree.string() + "\"";
        if (std::system(command.c_str()) != 0 || !fs::exists(image))
        {
            std::printf("test_disc: %s failed\n", command.c_str());
            return 1;
        }
        GameFolder copy;
        std::string why;
        check(gameFromImage(image, temp / "tool-cache", nullptr, nullptr, copy, why) && copy.ok && copy.hazardCourse &&
                  copy.expansions.size() == 1,
              "tool: a real tool's image gives the game");
        if (!why.empty())
            std::printf("  (%s)\n", why.c_str());
        const auto languages = hlds::gameLanguages(copy.valve);
        check(languages.size() == 1 && languages[0] == "french", "tool: with its translation");
        check(readAll(copy.valve / "sound/ambience/a_long_name_for_rock_ridge.wav") == files[3].data,
              "tool: its long names and bytes as they were");
        return g_failures == 0 ? 0 : 1;
    }

    /// The PlayStation 2's disc (one made up): from a folder of its files,
    /// from an image, and from the .cue beside one, the same copy.
    void testPs2(const fs::path &temp)
    {
        const std::vector<IsoFile> files = madeUpPs2Disc();
        const fs::path root = temp / "ps2", folder = root / "files";
        for (const IsoFile &file : files)
        {
            fs::create_directories((folder / file.path).parent_path());
            writeFile(folder / file.path, file.data);
        }
        IsoOptions raw;
        raw.rawSectors = true;
        writeFile(root / "disc (made up).bin", makeIso(files, raw));
        writeFile(root / "disc.iso", makeIso(files));
        std::ofstream(root / "disc.cue") << "FILE \"disc (made up).bin\" BINARY\r\n  TRACK 01 MODE2/2352\r\n";

        for (const fs::path &at : {folder, folder / "VALVE"})
        {
            const GameFolder game = checkGame(at);
            check(game.ok && game.ps2 && game.onDisc && game.valve == folder, "ps2: a folder of the disc's files is known");
        }
        std::string why;
        GameFolder first;
        check(unpackGame(checkGame(folder), root / "a", nullptr, nullptr, first, why), "ps2: and unpacked");
        check(first.ok && first.ps2 && !first.onDisc && first.maps == 1 && first.expansions.size() == 1,
              "ps2: into a copy known for what it is, Decay beside it");
        for (const char *name : {"disc.iso", "disc (made up).bin", "disc.cue"})
        {
            check(looksLikeImage(root / name), "ps2: an image, by its name");
            GameFolder game;
            const fs::path cache = root / (std::string("cache-") + name);
            const bool ok = gameFromImage(root / name, cache, nullptr, nullptr, game, why);
            check(ok, "ps2: unpacked straight off an image");
            if (!ok)
            {
                std::printf("    %s: %s\n", name, why.c_str());
                continue;
            }
            check(game.ps2 && game.valve.parent_path().filename() == first.valve.parent_path().filename() &&
                      readAll(game.valve / "maps" / "c0a0.bsp") == readAll(first.valve / "maps" / "c0a0.bsp"),
                  "ps2: the same copy as from the folder");
        }
    }
} // namespace

int main(int argc, char **argv)
{
    // (A folder each: ctest runs the two ways of it at the same time.)
    const fs::path temp = fs::temp_directory_path() / (argc > 1 ? "hlds_test_disc_tool" : "hlds_test_disc");
    fs::remove_all(temp);
    fs::create_directories(temp);

    if (argc == 3 && std::string(argv[1]) == "--with-tool")
    {
        const int result = withTool(argv[2], temp);
        fs::remove_all(temp);
        if (result == 0)
            std::printf("test_disc --with-tool: ok\n");
        return result;
    }

    testKind(temp, "joliet", IsoOptions{true});
    {
        IsoOptions rr;
        rr.rockRidge = true;
        testKind(temp, "rockridge", rr);
        rr.joliet = true;
        testKind(temp, "rockridge+joliet", rr);
    }
    testKind(temp, "plain", IsoOptions{});
    {
        IsoOptions raw;
        raw.joliet = true;
        raw.rawSectors = true;
        testKind(temp, "raw", raw);
    }
    testCarryOn(temp);
    testExtents(temp);
    testRockRidgeContinued(temp);
    testHarm(temp);
    testSearch(temp);
    testPs2(temp);

    fs::remove_all(temp);
    if (g_failures == 0)
        std::printf("test_disc: ok\n");
    return g_failures == 0 ? 0 : 1;
}
