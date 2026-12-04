// The game's game.ico as a DS banner's icon (GameIcon.hpp): on icon files
// made up here, and, with HLDS_VALVE_DIR, on the games' own.

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <set>
#include <string>
#include <vector>

#include "hlds/GameIcon.hpp"

namespace fs = std::filesystem;
using hlds::DsIcon;

namespace
{
    int failures = 0;
    void check(bool ok, const std::string &what)
    {
        if (!ok)
        {
            std::printf("FAIL: %s\n", what.c_str());
            ++failures;
        }
    }

    void le16(std::vector<std::uint8_t> &out, unsigned v)
    {
        out.push_back(static_cast<std::uint8_t>(v));
        out.push_back(static_cast<std::uint8_t>(v >> 8));
    }
    void le32(std::vector<std::uint8_t> &out, std::uint32_t v)
    {
        le16(out, v & 0xFFFF);
        le16(out, v >> 16);
    }

    /// One picture of an icon file: its side, its depth; for a depth of 8
    /// or less its palette (0xAARRGGBB) and each pixel's index, else each
    /// pixel's colour; and which pixels its mask leaves out.
    struct Image
    {
        int side = 32;
        int depth = 4;
        std::vector<std::uint32_t> palette;
        std::function<std::uint32_t(int, int)> pixel;
        std::function<bool(int, int)> masked = [](int, int) { return false; };
    };

    std::vector<std::uint8_t> bitmap(const Image &image)
    {
        std::vector<std::uint8_t> out;
        const int side = image.side;
        le32(out, 40);
        le32(out, static_cast<std::uint32_t>(side));
        le32(out, static_cast<std::uint32_t>(side * 2));
        le16(out, 1);
        le16(out, static_cast<unsigned>(image.depth));
        le32(out, 0);
        for (int i = 0; i < 5; ++i)
            le32(out, 0); // (size, resolutions, colours used and important)
        if (image.depth <= 8)
        {
            for (int i = 0; i < 1 << image.depth; ++i)
                le32(out, i < static_cast<int>(image.palette.size()) ? image.palette[static_cast<std::size_t>(i)] : 0);
        }
        const int stride = (side * image.depth + 31) / 32 * 4;
        for (int y = side - 1; y >= 0; --y)
        {
            std::vector<std::uint8_t> row(static_cast<std::size_t>(stride), 0);
            for (int x = 0; x < side; ++x)
            {
                const std::uint32_t v = image.pixel(x, y);
                if (image.depth <= 8)
                {
                    const int bit = x * image.depth;
                    row[static_cast<std::size_t>(bit / 8)] |=
                        static_cast<std::uint8_t>(v << (8 - image.depth - bit % 8));
                }
                else
                {
                    for (int c = 0; c < image.depth / 8; ++c)
                        row[static_cast<std::size_t>(x * (image.depth / 8) + c)] = static_cast<std::uint8_t>(v >> (c * 8));
                }
            }
            out.insert(out.end(), row.begin(), row.end());
        }
        const int maskStride = (side + 31) / 32 * 4;
        for (int y = side - 1; y >= 0; --y)
        {
            std::vector<std::uint8_t> row(static_cast<std::size_t>(maskStride), 0);
            for (int x = 0; x < side; ++x)
                if (image.masked(x, y))
                    row[static_cast<std::size_t>(x / 8)] |= static_cast<std::uint8_t>(0x80 >> (x % 8));
            out.insert(out.end(), row.begin(), row.end());
        }
        return out;
    }

    std::vector<std::uint8_t> iconFile(const std::vector<Image> &images)
    {
        std::vector<std::vector<std::uint8_t>> bitmaps;
        for (const Image &image : images)
            bitmaps.push_back(bitmap(image));
        std::vector<std::uint8_t> out;
        le16(out, 0);
        le16(out, 1);
        le16(out, static_cast<unsigned>(images.size()));
        std::uint32_t at = static_cast<std::uint32_t>(6 + 16 * images.size());
        for (std::size_t i = 0; i < images.size(); ++i)
        {
            out.push_back(static_cast<std::uint8_t>(images[i].side));
            out.push_back(static_cast<std::uint8_t>(images[i].side));
            out.push_back(0);
            out.push_back(0);
            le16(out, 1);
            le16(out, static_cast<unsigned>(images[i].depth));
            le32(out, static_cast<std::uint32_t>(bitmaps[i].size()));
            le32(out, at);
            at += static_cast<std::uint32_t>(bitmaps[i].size());
        }
        for (const auto &b : bitmaps)
            out.insert(out.end(), b.begin(), b.end());
        return out;
    }

    /// The icon's pixel at x, y: its palette index.
    int indexAt(const DsIcon &icon, int x, int y)
    {
        const std::size_t at = static_cast<std::size_t>((y / 8 * 4 + x / 8) * 32 + y % 8 * 4 + x % 8 / 2);
        return icon[at] >> (x % 2 * 4) & 15;
    }
    int colourOf(const DsIcon &icon, int index)
    {
        const std::size_t at = hldata::kIconPixelBytes + static_cast<std::size_t>(index) * 2;
        return icon[at] | icon[at + 1] << 8;
    }
    int bgr555(int r, int g, int b) { return r | g << 5 | b << 10; }

    void testFourBit()
    {
        // Black ground, a red ring, a white mark; the corners left out.
        Image image;
        image.palette = {0xFF000000, 0xFFFF0000, 0xFFFFFFFF};
        image.pixel = [](int x, int y) -> std::uint32_t { return x == 9 && y == 1 ? 2 : (x + y) % 5 == 0 ? 1 : 0; };
        image.masked = [](int x, int y) { return (x < 2 || x > 29) && (y < 2 || y > 29); };
        DsIcon icon;
        std::string why;
        check(hlds::iconFromIco(iconFile({image}), icon, why), "a 4-bit icon read: " + why);
        check(colourOf(icon, 0) == 0 && colourOf(icon, 1) == bgr555(0, 0, 0) && colourOf(icon, 2) == bgr555(31, 0, 0) &&
                  colourOf(icon, 3) == bgr555(31, 31, 31) && colourOf(icon, 4) == 0,
              "... its three colours, the commonest first, after the see-through one");
        check(indexAt(icon, 0, 0) == 0 && indexAt(icon, 31, 31) == 0 && indexAt(icon, 9, 1) == 3 &&
                  indexAt(icon, 5, 0) == 2 && indexAt(icon, 6, 0) == 1 && indexAt(icon, 31, 4) == 2,
              "... the corners see-through, each pixel in its tile");
    }

    void testMany()
    {
        // A 32-bit picture of 1024 colours, its left half see-through by
        // its alpha (and nothing by its mask).
        Image image;
        image.depth = 32;
        image.pixel = [](int x, int y) -> std::uint32_t
        {
            const std::uint32_t a = x < 16 ? 0x40 : 0xFF;
            return a << 24 | static_cast<std::uint32_t>(x * 8) << 16 | static_cast<std::uint32_t>(y * 8) << 8 | 0x80;
        };
        DsIcon icon;
        std::string why;
        check(hlds::iconFromIco(iconFile({image}), icon, why), "a 32-bit icon of 1024 colours read: " + why);
        std::set<int> used;
        bool seeThrough = true, shown = true;
        for (int y = 0; y < 32; ++y)
            for (int x = 0; x < 32; ++x)
            {
                const int index = indexAt(icon, x, y);
                if (x < 16)
                    seeThrough = seeThrough && index == 0;
                else
                {
                    shown = shown && index != 0;
                    used.insert(index);
                }
            }
        check(seeThrough && shown, "... see-through by its alpha");
        check(used.size() == 15, "... cut down to 15 colours, all used");
        // (Near what it was: no pixel far from its own colour.)
        int worst = 0;
        for (int y = 0; y < 32; ++y)
            for (int x = 16; x < 32; ++x)
            {
                const int c = colourOf(icon, indexAt(icon, x, y));
                const int dr = (c & 31) - (x * 8 * 31 + 127) / 255, dg = (c >> 5 & 31) - (y * 8 * 31 + 127) / 255;
                worst = std::max(worst, dr * dr + dg * dg);
            }
        check(worst <= 5 * 5 * 2, "... each pixel near its own colour (worst " + std::to_string(worst) + ")");
        // The same picture, the same icon.
        DsIcon again;
        check(hlds::iconFromIco(iconFile({image}), again, why) && again == icon, "... the same each time");
    }

    void testChoice()
    {
        // The 32x32 picture of the most colours: not the 16x16 one, nor the 4-bit one.
        Image small, four, eight;
        small.side = 16;
        small.depth = 8;
        small.palette = {0xFF00FF00};
        small.pixel = [](int, int) -> std::uint32_t { return 0; };
        four.palette = {0xFFFF0000};
        four.pixel = small.pixel;
        eight.depth = 8;
        eight.palette = {0xFFFF8000};
        eight.pixel = small.pixel;
        DsIcon icon;
        std::string why;
        check(hlds::iconFromIco(iconFile({small, eight, four}), icon, why) &&
                  colourOf(icon, 1) == bgr555(31, 16, 0),
              "the 8-bit 32x32 picture chosen");
        check(!hlds::iconFromIco(iconFile({small}), icon, why), "none without a 32x32 picture");
        Image hidden = four;
        hidden.masked = [](int, int) { return true; };
        check(!hlds::iconFromIco(iconFile({hidden}), icon, why), "none from one all see-through");
        const std::vector<std::uint8_t> bmp = {'B', 'M', 0, 0, 0, 0, 0, 0};
        check(!hlds::iconFromIco(bmp, icon, why) && !hlds::iconFromIco({}, icon, why), "none from what is no icon file");
        std::vector<std::uint8_t> cut = iconFile({four});
        cut.resize(cut.size() - 100);
        check(!hlds::iconFromIco(cut, icon, why), "none from one cut short");
    }

    /// The games' own, if HLDS_VALVE_DIR says where: each read, its look.
    void testGames()
    {
        const char *valve = std::getenv("HLDS_VALVE_DIR");
        if (valve == nullptr || valve[0] == 0)
        {
            std::printf("test_icon: HLDS_VALVE_DIR not set, the games' own icons not read\n");
            return;
        }
        const fs::path dir(valve);
        struct
        {
            const char *game;
            int r, g, b; // (a colour it has, near enough)
        } kGames[] = {{"valve", 31, 16, 0}, {"gearbox", 0, 31, 0}, {"bshift", 10, 18, 31}};
        for (const auto &game : kGames)
        {
            const fs::path file = dir.parent_path() / game.game / "game.ico";
            std::ifstream in(file, std::ios::binary);
            if (!in)
            {
                std::printf("test_icon: no %s\n", file.string().c_str());
                continue;
            }
            const std::vector<std::uint8_t> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
            DsIcon icon;
            std::string why;
            const bool ok = hlds::iconFromIco(bytes, icon, why);
            check(ok, std::string(game.game) + "'s icon read: " + why);
            int nearest = 1 << 30;
            for (int i = 1; i < 16; ++i)
            {
                const int c = colourOf(icon, i), dr = (c & 31) - game.r, dg = (c >> 5 & 31) - game.g,
                          db = (c >> 10 & 31) - game.b;
                nearest = std::min(nearest, dr * dr + dg * dg + db * db);
            }
            check(ok && nearest <= 6 * 6 * 3, std::string(game.game) + "'s icon has its colour");
            std::printf("test_icon: %s read\n", game.game);
        }
    }
} // namespace

int main()
{
    testFourBit();
    testMany();
    testChoice();
    testGames();
    if (failures == 0)
        std::printf("test_icon: ok\n");
    return failures == 0 ? 0 : 1;
}
