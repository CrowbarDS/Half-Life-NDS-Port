// Pak archives (PakFile.hpp): a mod that keeps its files in pak0.pak,
// pak1.pak, ... is read through a copy of what the engine would find in its
// folder -- a loose file over any pak's, a higher pak's over a lower's --
// with every name in small letters, and nothing let out of the copy's
// folder by a name such as "../x".

#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "TestBspBuilder.hpp"
#include "hlds/Converter.hpp"
#include "hlds/PakFile.hpp"

namespace fs = std::filesystem;
using namespace hldstest;

namespace
{
    void put32(std::vector<std::uint8_t> &out, std::size_t at, std::uint32_t v)
    {
        for (int b = 0; b < 4; ++b)
            out[at + b] = static_cast<std::uint8_t>(v >> (8 * b));
    }

    /// A pak of `files` (name, bytes), its table after them.
    void writePak(const fs::path &file, const std::vector<std::pair<std::string, std::string>> &files)
    {
        std::vector<std::uint8_t> out(12, 0);
        std::memcpy(out.data(), "PACK", 4);
        std::vector<std::uint32_t> at;
        for (const auto &one : files)
        {
            at.push_back(static_cast<std::uint32_t>(out.size()));
            out.insert(out.end(), one.second.begin(), one.second.end());
        }
        const std::size_t table = out.size();
        out.resize(table + 64 * files.size(), 0);
        for (std::size_t i = 0; i < files.size(); ++i)
        {
            std::memcpy(out.data() + table + 64 * i, files[i].first.data(), std::min<std::size_t>(files[i].first.size(), 55));
            put32(out, table + 64 * i + 56, at[i]);
            put32(out, table + 64 * i + 60, static_cast<std::uint32_t>(files[i].second.size()));
        }
        put32(out, 4, static_cast<std::uint32_t>(table));
        put32(out, 8, static_cast<std::uint32_t>(64 * files.size()));
        std::ofstream(file, std::ios::binary).write(reinterpret_cast<const char *>(out.data()),
                                                    static_cast<std::streamsize>(out.size()));
    }

    void writeText(const fs::path &file, const std::string &text)
    {
        fs::create_directories(file.parent_path());
        std::ofstream(file, std::ios::binary) << text;
    }

    std::string readText(const fs::path &file)
    {
        std::ifstream in(file, std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    }
} // namespace

int main()
{
    const fs::path root = fs::temp_directory_path() / "hlds_test_pak";
    fs::remove_all(root);
    const fs::path mod = root / "Mod";
    const fs::path cache = root / "cache";
    fs::create_directories(mod);

    writePak(mod / "pak0.pak", {{"maps/a.bsp", "A0"}, {"models/m.mdl", "M0"}, {"Sound/X.WAV", "X0"},
                                {"maps/b.bsp", "B0"}});
    writePak(mod / "PAK1.PAK", {{"models/m.mdl", "M1"}, {"../evil.txt", "no"}, {"/abs.txt", "no"}, {"maps/b.bsp", "B1"}});
    writeText(mod / "MAPS" / "B.bsp", "loose B");
    writeText(mod / "liblist.gam", "game \"Mod\"");
    writeText(mod / "dlls" / "mod.so", "a program");

    // The paks, the engine's first first.
    {
        const auto paks = hlds::gamePaks(mod);
        check(paks.size() == 2 && paks[0].filename() == "PAK1.PAK" && paks[1].filename() == "pak0.pak",
              "the paks are found in any case, the highest number first");
        hlds::PakFile pak;
        std::string why;
        check(pak.open(mod / "pak0.pak", why) && pak.entries().size() == 4 && pak.entries()[2].name == "Sound/X.WAV",
              "a pak's table is read");
        std::vector<std::uint8_t> bytes;
        check(pak.read(pak.entries()[1], bytes, why) && std::string(bytes.begin(), bytes.end()) == "M0",
              "and a file out of it");
    }

    // The copy: what the engine would find.
    fs::path copy;
    {
        std::string why;
        check(hlds::unpackedGame(mod, cache, copy, why), "a game folder with paks is unpacked");
        check(copy.filename() == "Mod" && copy.parent_path().parent_path() == cache,
              "into a folder named as the game's, under the cache");
        check(readText(copy / "maps" / "a.bsp") == "A0", "a file only one pak has is that pak's");
        check(readText(copy / "models" / "m.mdl") == "M1", "a higher pak's file is over a lower's");
        check(readText(copy / "maps" / "b.bsp") == "loose B", "a loose file is over any pak's");
        // (Each name as the folder has it: a file system that ignores case,
        // as Windows' does, would find "Sound" as well as "sound".)
        bool small = true;
        for (const auto &entry : fs::recursive_directory_iterator(copy))
        {
            for (const char c : entry.path().filename().string())
                small = small && !(c >= 'A' && c <= 'Z');
        }
        check(readText(copy / "sound" / "x.wav") == "X0" && small, "every name in small letters");
        check(fs::exists(copy / "liblist.gam") && !fs::exists(copy / "dlls"), "loose files too, not the game's programs");
        check(!fs::exists(copy / "pak0.pak") && !fs::exists(copy / "pak1.pak"), "not the paks themselves");
        check(!fs::exists(copy.parent_path() / "evil.txt") && !fs::exists(root / "evil.txt") &&
                  !fs::exists(copy / "abs.txt"),
              "a name that would lead out of the copy is left out");
        check(fs::last_write_time(copy / "maps" / "a.bsp") == fs::last_write_time(mod / "pak0.pak"),
              "a pak's file has the pak's time");
    }

    // Again: what is the same is kept, what changed is copied again, what
    // is gone goes.
    {
        const auto before = fs::last_write_time(copy / "maps" / "a.bsp");
        fs::remove(mod / "MAPS" / "B.bsp");
        writeText(mod / "readme.txt", "new");
        fs::path again;
        std::string why;
        check(hlds::unpackedGame(mod, cache, again, why) && again == copy, "the same copy the next time");
        check(fs::last_write_time(copy / "maps" / "a.bsp") == before, "a file that did not change is kept");
        check(readText(copy / "maps" / "b.bsp") == "B1", "a loose file taken away uncovers the pak's");
        check(readText(copy / "readme.txt") == "new", "a new loose file is copied");
        fs::remove(mod / "readme.txt");
        check(hlds::unpackedGame(mod, cache, again, why) && !fs::exists(copy / "readme.txt"),
              "and one the game no longer has goes");
    }

    // A folder without paks is read as it is; a damaged pak says so.
    {
        fs::path same;
        std::string why;
        const fs::path plain = root / "plain";
        fs::create_directories(plain / "maps");
        check(hlds::unpackedGame(plain, cache, same, why) && same == plain, "a folder with no paks is its own");
        const fs::path broken = root / "broken";
        fs::create_directories(broken);
        writeText(broken / "pak0.pak", "PACK\x10\x00\x00\x00\x40");
        check(!hlds::unpackedGame(broken, cache, same, why) && !why.empty(), "a damaged pak is refused, with why");
    }

    // The converter reads a pak game's maps.
    {
        hlds::ConvertOptions options;
        options.gameDir = mod;
        options.gameCache = cache;
        options.cardRoot = root / "card";
        options.textures = false;
        fs::create_directories(options.cardRoot);
        hlds::Converter converter(options);
        const auto maps = converter.listMaps();
        check(maps.size() == 2 && maps[0] == "a" && maps[1] == "b", "the converter lists the maps in the paks");
        hlds::ConvertOptions bad = options;
        bad.gameDir = root / "broken";
        const std::string why = hlds::Converter(bad).preflight();
        check(why.find("pak") != std::string::npos, "and says why it cannot read a damaged one");
    }

    fs::remove_all(root);
    if (g_failures == 0)
        std::printf("test_pak: ok\n");
    return g_failures == 0 ? 0 : 1;
}
