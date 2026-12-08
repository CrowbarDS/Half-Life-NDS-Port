// Numbers read and written as the game's files write them, with a '.',
// whatever the system's locale (hlds/NumberText.hpp): the installer runs
// under the system's, and a French one read ".2" as 0.
//
// With HLDS_VALVE_DIR set, c1a0 and of1a2 (gearbox beside valve, if there)
// are also cooked under the C locale and under fr_FR, and what each made
// must be the same, byte for byte. HLDS_LOCALE_TEXTURES=1 encodes their
// textures too (slow; nothing of a texture is read as a number).

#include <clocale>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <limits>
#include <map>
#include <string>
#include <vector>

#include "hlds/Converter.hpp"
#include "hlds/NumberText.hpp"

namespace fs = std::filesystem;

namespace
{
    int g_failures = 0;

    void check(bool ok, const std::string &what)
    {
        if (!ok)
        {
            std::printf("FAIL: %s\n", what.c_str());
            ++g_failures;
        }
    }

    /// A comma-decimal locale this system has, or null.
    const char *commaLocale()
    {
        for (const char *name : {"fr_FR.UTF-8", "fr_FR.utf8", "fr_FR", "de_DE.UTF-8", "de_DE.utf8", "French_France.1252"})
        {
            if (std::setlocale(LC_ALL, name) != nullptr && std::strcmp(std::localeconv()->decimal_point, ",") == 0)
                return name;
        }
        std::setlocale(LC_ALL, "C");
        return nullptr;
    }

    bool sameBits(double a, double b) { return std::memcmp(&a, &b, sizeof(double)) == 0; }

    /// Each case read now, against what strtod made of it in the C locale.
    struct Case
    {
        const char *text;
        double value;
        std::size_t used;
    };

    std::vector<Case> casesInC()
    {
        static const char *const texts[] = {
            ".2", "0.3", "1.5", "-128.5", "  3e2", "\t+.5x", "1,5", "", "abc", "-", ".", "1.", "1e", "1e+",
            "2.5e-3 7", "0x1A", "0x1.8p1", "0x", "-0x", "inf", "-Infinity", "nan(1)", "128 256 -64",
            "0.0000000000000000000001", "179769313486231570000000000000000000000000000000000000000000000000000000000000"
            "000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000"
            "000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000"
            "00000000000000000000000000000000000000000000000000000000000000000000000000000000000000000.5",
            "0.1000000000000000055511151231257827021181583404541015625", "9007199254740993"};
        std::vector<Case> cases;
        std::setlocale(LC_ALL, "C");
        for (const char *text : texts)
        {
            char *end = nullptr;
            const double value = std::strtod(text, &end);
            cases.push_back({text, value, static_cast<std::size_t>(end - text)});
        }
        return cases;
    }

    void checkReading(const std::vector<Case> &cases, const char *locale)
    {
        for (const Case &c : cases)
        {
            std::size_t used = 99;
            const double value = hlds::readNumber(c.text, &used);
            const bool same = sameBits(value, c.value) || (std::isnan(value) && std::isnan(c.value));
            check(same, std::string(locale) + ": \"" + c.text + "\" reads as C reads it");
            check(used == c.used, std::string(locale) + ": \"" + c.text + "\" ends where C's does");
        }
    }

    void testNumbers()
    {
        const std::vector<Case> cases = casesInC();
        checkReading(cases, "C");
        check(hlds::fixedText(1.25, 1) == "1.2" || hlds::fixedText(1.25, 1) == "1.3", "C: 1.25 with one place");
        check(hlds::fixedText(-0.5, 2) == "-0.50", "C: -0.5 with two places");

        const char *comma = commaLocale();
        if (comma == nullptr)
        {
            std::printf("test_locale: no comma-decimal locale on this system, the reading under one was not checked\n");
            return;
        }
        // (The hazard is there: the C library itself reads by the locale.)
        check(std::atof("1.5") == 1.0, std::string(comma) + ": atof stops at the '.'");
        checkReading(cases, comma);
        check(hlds::fixedText(1.5, 1) == "1.5", std::string(comma) + ": 1.5 written with a '.'");
        check(hlds::fixedText(-1234.0625, 4) == "-1234.0625", std::string(comma) + ": -1234.0625 written with a '.'");
        std::setlocale(LC_ALL, "C");
    }

    /// Every file under `root`, by its path from there, with its bytes.
    std::map<std::string, std::vector<char>> filesUnder(const fs::path &root)
    {
        std::map<std::string, std::vector<char>> files;
        std::error_code ec;
        for (fs::recursive_directory_iterator it(root, ec), end; !ec && it != end; it.increment(ec))
        {
            if (!it->is_regular_file())
                continue;
            std::ifstream in(it->path(), std::ios::binary);
            files[fs::relative(it->path(), root).generic_string()] =
                std::vector<char>(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
        }
        return files;
    }

    /// Cooks `map` of `gameDir` under `locale` into `out`/card and `out`/stage.
    bool cookUnder(const char *locale, const fs::path &gameDir, const std::string &map, const fs::path &out)
    {
        std::error_code ec;
        fs::remove_all(out, ec);
        fs::create_directories(out / "card", ec);
        fs::create_directories(out / "stage", ec);
        hlds::ConvertOptions options;
        options.gameDir = gameDir;
        options.cardRoot = out / "card";
        options.stageRoot = out / "stage";
        const char *textures = std::getenv("HLDS_LOCALE_TEXTURES");
        options.textures = textures != nullptr && textures[0] == '1';
        options.jobs = 2;
        if (std::setlocale(LC_ALL, locale) == nullptr)
            return false;
        hlds::Converter converter(options);
        std::string error;
        const int failed = converter.cookMaps({map}, nullptr, nullptr, nullptr, error);
        std::setlocale(LC_ALL, "C");
        if (failed != 0 || !error.empty())
            std::printf("test_locale: %s under %s: %d failed %s\n", map.c_str(), locale, failed, error.c_str());
        return failed == 0;
    }

    void testCook(const fs::path &gameDir, const std::string &map, const char *comma, const fs::path &scratch)
    {
        const fs::path inC = scratch / (map + ".C");
        const fs::path inComma = scratch / (map + ".comma");
        if (!cookUnder("C", gameDir, map, inC) || !cookUnder(comma, gameDir, map, inComma))
        {
            check(false, map + " cooks under both locales");
            return;
        }
        int compared = 0;
        for (const char *part : {"card", "stage"})
        {
            const auto a = filesUnder(inC / part);
            const auto b = filesUnder(inComma / part);
            check(!a.empty(), map + ": the " + part + " has files");
            for (const auto &[path, bytes] : a)
            {
                const auto other = b.find(path);
                if (other == b.end())
                    check(false, map + ": " + part + "/" + path + " is made under " + comma + " too");
                else if (other->second != bytes)
                    check(false, map + ": " + part + "/" + path + " is the same under " + comma);
                ++compared;
            }
            for (const auto &entry : b)
                check(a.count(entry.first) != 0, map + ": " + part + "/" + entry.first + " is made under C too");
        }
        std::printf("test_locale: %s: %d files compared, C against %s\n", map.c_str(), compared, comma);
        std::error_code ec;
        if (g_failures == 0)
        {
            fs::remove_all(inC, ec);
            fs::remove_all(inComma, ec);
        }
    }
} // namespace

int main()
{
    testNumbers();

    const char *dir = std::getenv("HLDS_VALVE_DIR");
    if (dir == nullptr || dir[0] == '\0')
    {
        std::printf("test_locale: HLDS_VALVE_DIR not set, no map was cooked under two locales\n");
        if (g_failures == 0)
            std::printf("test_locale: ok\n");
        return g_failures == 0 ? 0 : 1;
    }
    const char *comma = commaLocale();
    std::setlocale(LC_ALL, "C");
    if (comma == nullptr)
    {
        std::printf("test_locale: no comma-decimal locale on this system, no map was cooked under one\n");
        return g_failures == 0 ? 77 : 1;
    }
    const fs::path scratch = fs::temp_directory_path() / "hlds-test-locale";
    const fs::path valve(dir);
    testCook(valve, "c1a0", comma, scratch);
    const fs::path gearbox = valve.parent_path() / "gearbox";
    if (fs::exists(gearbox / "maps" / "of1a2.bsp"))
        testCook(gearbox, "of1a2", comma, scratch);
    else
        std::printf("test_locale: no gearbox beside %s, of1a2 was not cooked\n", dir);
    if (g_failures == 0)
        std::printf("test_locale: ok\n");
    return g_failures == 0 ? 0 : 1;
}
