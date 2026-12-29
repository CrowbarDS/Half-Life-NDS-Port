#include "BoxArt.hpp"
#include "HlGame.hpp"
#include "Install.hpp"
#include "RomHeader.hpp"
#include "hlds/AtomicWrite.hpp"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <fstream>
#include <iterator>

// (No SIMD: every computer makes the same cover.)
#define STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_STATIC
#define STBI_ONLY_JPEG
#define STBI_ONLY_PNG
#define STBI_NO_STDIO
#define STBI_NO_SIMD
#define STBI_MAX_DIMENSIONS 4096
#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#endif
#include "stb/stb_image.h"
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

namespace fs = std::filesystem;

namespace hlds::install
{
    namespace
    {
        static_assert(kRomGames == hldata::kGameCount, "a cover for each game's program");
        /// Each game's number at Steam; 0: not sold there.
        constexpr int kSteamApps[kRomGames] = {70, 130, 50, 0, 0};
        /// Where each cover's cut begins (coverCut's `top`): Half-Life's
        /// has its emblem and name in the middle, the others theirs at the
        /// top.
        constexpr int kCutTop[kRomGames] = {120, 0, 0, 0, 0};
        constexpr std::size_t kLargestFile = 16 * 1024 * 1024;

        /// `name` in `folder`, whatever its case; as asked, if it isn't there.
        fs::path inFolder(const fs::path &folder, const char *name)
        {
            const std::string wanted = lowerName(name);
            std::error_code ec;
            for (auto it = fs::directory_iterator(folder, ec); !ec && it != fs::directory_iterator(); it.increment(ec))
            {
                if (lowerName(it->path().filename()) == wanted)
                    return it->path();
            }
            return folder / name;
        }

        bool isFile(const fs::path &path)
        {
            std::error_code ec;
            return fs::is_regular_file(path, ec);
        }
        bool isFolder(const fs::path &path)
        {
            std::error_code ec;
            return fs::is_directory(path, ec);
        }

        void put32le(std::vector<std::uint8_t> &out, std::uint32_t v)
        {
            for (int shift = 0; shift < 32; shift += 8)
                out.push_back(static_cast<std::uint8_t>(v >> shift));
        }
        void put32be(std::vector<std::uint8_t> &out, std::uint32_t v)
        {
            for (int shift = 24; shift >= 0; shift -= 8)
                out.push_back(static_cast<std::uint8_t>(v >> shift));
        }

        std::uint32_t crc32(std::span<const std::uint8_t> bytes)
        {
            std::uint32_t crc = 0xFFFFFFFFu;
            for (const std::uint8_t byte : bytes)
            {
                crc ^= byte;
                for (int bit = 0; bit < 8; ++bit)
                    crc = (crc >> 1) ^ ((crc & 1) != 0 ? 0xEDB88320u : 0);
            }
            return ~crc;
        }

        void pngPart(std::vector<std::uint8_t> &out, const char *type, std::span<const std::uint8_t> data)
        {
            put32be(out, static_cast<std::uint32_t>(data.size()));
            const std::size_t from = out.size();
            out.insert(out.end(), type, type + 4);
            out.insert(out.end(), data.begin(), data.end());
            put32be(out, crc32(std::span<const std::uint8_t>(out).subspan(from)));
        }

        /// `picture` as a PNG, not packed: a cover fits as it is.
        std::vector<std::uint8_t> writePng(const Picture &picture)
        {
            std::vector<std::uint8_t> rows;
            const std::size_t row = static_cast<std::size_t>(picture.width) * 3;
            for (int y = 0; y < picture.height; ++y)
            {
                rows.push_back(0); // (no filter)
                const auto from = picture.rgb.begin() + static_cast<std::ptrdiff_t>(row * static_cast<std::size_t>(y));
                rows.insert(rows.end(), from, from + static_cast<std::ptrdiff_t>(row));
            }
            std::vector<std::uint8_t> packed = {0x78, 0x01};
            for (std::size_t at = 0; at < rows.size();)
            {
                const std::size_t some = std::min<std::size_t>(rows.size() - at, 0xFFFF);
                packed.push_back(at + some == rows.size() ? 1 : 0);
                for (const std::size_t v : {some, ~some})
                {
                    packed.push_back(static_cast<std::uint8_t>(v));
                    packed.push_back(static_cast<std::uint8_t>(v >> 8));
                }
                packed.insert(packed.end(), rows.begin() + static_cast<std::ptrdiff_t>(at),
                              rows.begin() + static_cast<std::ptrdiff_t>(at + some));
                at += some;
            }
            std::uint32_t a = 1, b = 0; // (Adler-32)
            for (const std::uint8_t byte : rows)
            {
                a = (a + byte) % 65521;
                b = (b + a) % 65521;
            }
            put32be(packed, b << 16 | a);

            std::vector<std::uint8_t> out = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n'};
            std::vector<std::uint8_t> head;
            put32be(head, static_cast<std::uint32_t>(picture.width));
            put32be(head, static_cast<std::uint32_t>(picture.height));
            head.insert(head.end(), {8, 2, 0, 0, 0}); // (8 bits each of red, green, blue)
            pngPart(out, "IHDR", head);
            pngPart(out, "IDAT", packed);
            pngPart(out, "IEND", {});
            return out;
        }

        using Colour = std::array<int, 3>; ///< of the console's: 0 to 31 each

        int apart(const Colour &a, const Colour &b)
        {
            int sum = 0;
            for (int c = 0; c < 3; ++c)
                sum += (a[c] - b[c]) * (a[c] - b[c]);
            return sum;
        }
        int nearest(const std::vector<Colour> &palette, const Colour &colour)
        {
            int best = 0;
            for (int i = 1; i < static_cast<int>(palette.size()); ++i)
            {
                if (apart(palette[static_cast<std::size_t>(i)], colour) < apart(palette[static_cast<std::size_t>(best)], colour))
                    best = i;
            }
            return best;
        }

        /// At most `most` colours for `pixels`: their own if they are so few;
        /// else the set halved again and again, where it is widest and
        /// fullest, and each part's mean.
        std::vector<Colour> paletteOf(std::vector<Colour> pixels, std::size_t most)
        {
            std::vector<Colour> own = pixels;
            std::sort(own.begin(), own.end());
            own.erase(std::unique(own.begin(), own.end()), own.end());
            if (own.size() <= most)
                return own;
            struct Part
            {
                std::size_t from, to;
                int axis = 0;
                std::uint64_t worth = 0;
            };
            const auto look = [&](Part part)
            {
                int widest = 0;
                for (int c = 0; c < 3; ++c)
                {
                    int low = 31, high = 0;
                    for (std::size_t i = part.from; i < part.to; ++i)
                    {
                        low = std::min(low, pixels[i][c]);
                        high = std::max(high, pixels[i][c]);
                    }
                    if (high - low > widest)
                    {
                        widest = high - low;
                        part.axis = c;
                    }
                }
                part.worth = static_cast<std::uint64_t>(widest) * static_cast<std::uint64_t>(widest) * (part.to - part.from);
                return part;
            };
            std::vector<Part> parts = {look({0, pixels.size()})};
            while (parts.size() < most)
            {
                auto &part = *std::max_element(parts.begin(), parts.end(),
                                               [](const Part &a, const Part &b) { return a.worth < b.worth; });
                if (part.worth == 0)
                    break;
                const int axis = part.axis;
                const auto at = [&](std::size_t i) { return pixels.begin() + static_cast<std::ptrdiff_t>(i); };
                std::sort(at(part.from), at(part.to),
                          [axis](const Colour &a, const Colour &b) { return a[axis] != b[axis] ? a[axis] < b[axis] : a < b; });
                // (Between two different values of it, as near the middle as
                // there is one: both halves then have something.)
                std::size_t cut = part.from + (part.to - part.from) / 2;
                while (cut < part.to && pixels[cut][axis] == pixels[cut - 1][axis])
                    ++cut;
                if (cut == part.to)
                {
                    cut = part.from + (part.to - part.from) / 2;
                    while (pixels[cut][axis] == pixels[cut - 1][axis])
                        --cut;
                }
                const Part second = look({cut, part.to});
                part = look({part.from, cut});
                parts.push_back(second);
            }
            std::vector<Colour> out;
            for (const Part &part : parts)
            {
                Colour mean{};
                const int count = static_cast<int>(part.to - part.from);
                for (int c = 0; c < 3; ++c)
                {
                    int sum = 0;
                    for (std::size_t i = part.from; i < part.to; ++i)
                        sum += pixels[i][c];
                    mean[c] = (sum + count / 2) / count;
                }
                out.push_back(mean);
            }
            return out;
        }

        int cutTop(int game) { return game >= 0 && game < kRomGames ? kCutTop[game] : 0; }
    } // namespace

    fs::path steamOf(const fs::path &game)
    {
        if (game.empty())
            return {};
        std::error_code ec;
        fs::path at = fs::absolute(game, ec).lexically_normal();
        while (at.has_relative_path() && at.parent_path() != at)
        {
            if (lowerName(at.filename()) == "steamapps")
                return at.parent_path();
            at = at.parent_path();
        }
        return {};
    }

    std::vector<fs::path> userSteamRoots()
    {
#if defined(_WIN32)
        const char *const home = std::getenv("USERPROFILE");
        constexpr System system = System::Windows;
#elif defined(__APPLE__)
        const char *const home = std::getenv("HOME");
        constexpr System system = System::Mac;
#else
        const char *const home = std::getenv("HOME");
        constexpr System system = System::Linux;
#endif
        return home != nullptr && home[0] != 0 ? steamRoots(home, system) : std::vector<fs::path>();
    }

    fs::path steamCover(const std::vector<fs::path> &roots, int game)
    {
        if (game < 0 || game >= kRomGames || kSteamApps[game] == 0)
            return {};
        const std::string app = std::to_string(kSteamApps[game]);
        for (const fs::path &root : roots)
        {
            if (root.empty())
                continue;
            const fs::path cache = root / "appcache" / "librarycache";
            // (In a folder of the game's own; in one more, named by what it
            // holds, in newer versions; beside every other game's in older.)
            std::vector<fs::path> folders = {cache / app};
            std::error_code ec;
            for (auto it = fs::directory_iterator(cache / app, ec); !ec && it != fs::directory_iterator(); it.increment(ec))
            {
                if (isFolder(it->path()))
                    folders.push_back(it->path());
            }
            std::sort(folders.begin() + 1, folders.end());
            for (const fs::path &folder : folders)
            {
                for (const char *name : {"library_600x900.jpg", "library_capsule.jpg"})
                {
                    if (isFile(folder / name))
                        return folder / name;
                }
            }
            if (const fs::path flat = cache / (app + "_library_600x900.jpg"); isFile(flat))
                return flat;
        }
        return {};
    }

    bool readPicture(std::span<const std::uint8_t> file, Picture &out)
    {
        if (file.empty() || file.size() > kLargestFile)
            return false;
        int width = 0, height = 0, channels = 0;
        stbi_uc *const pixels = stbi_load_from_memory(file.data(), static_cast<int>(file.size()), &width, &height, &channels, 3);
        if (pixels == nullptr)
            return false;
        out.width = width;
        out.height = height;
        out.rgb.assign(pixels, pixels + static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 3);
        stbi_image_free(pixels);
        return true;
    }

    Picture coverCut(const Picture &from, int width, int height, int top)
    {
        // The part taken: all of its width, or of its height if it is wider
        // than what is made of it.
        int wide = from.width, high = std::max(1, static_cast<int>(static_cast<std::int64_t>(from.width) * height / width));
        int left = 0, above = 0;
        if (high > from.height)
        {
            high = from.height;
            wide = std::clamp(static_cast<int>(static_cast<std::int64_t>(from.height) * width / height), 1, from.width);
            left = (from.width - wide) / 2;
        }
        else
            above = std::min(static_cast<int>(static_cast<std::int64_t>(from.height) * top / 1000), from.height - high);

        // Each pixel the mean of what it covers, in units both sizes divide.
        Picture out;
        out.width = width;
        out.height = height;
        out.rgb.reserve(static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 3);
        const std::int64_t area = static_cast<std::int64_t>(wide) * high;
        for (std::int64_t y = 0; y < height; ++y)
        {
            for (std::int64_t x = 0; x < width; ++x)
            {
                std::int64_t sum[3] = {};
                for (std::int64_t v = y * high / height; v * height < (y + 1) * high; ++v)
                {
                    const std::int64_t down = std::min((v + 1) * height, (y + 1) * high) - std::max(v * height, y * high);
                    for (std::int64_t u = x * wide / width; u * width < (x + 1) * wide; ++u)
                    {
                        const std::int64_t across = std::min((u + 1) * width, (x + 1) * wide) - std::max(u * width, x * wide);
                        const std::size_t at = static_cast<std::size_t>(((above + v) * from.width + left + u) * 3);
                        for (std::size_t c = 0; c < 3; ++c)
                            sum[c] += down * across * from.rgb[at + c];
                    }
                }
                for (const std::int64_t s : sum)
                    out.rgb.push_back(static_cast<std::uint8_t>((s + area / 2) / area));
            }
        }
        return out;
    }

    std::vector<std::uint8_t> twilightCover(const Picture &from, int game)
    {
        return writePng(coverCut(from, kTwilightWide, kTwilightHigh, cutTop(game)));
    }

    std::vector<std::uint8_t> picoCover(const Picture &from, int game)
    {
        const Picture cut = coverCut(from, kPicoWide, kPicoHigh, cutTop(game));
        std::vector<Colour> pixels;
        for (std::size_t i = 0; i < cut.rgb.size(); i += 3)
        {
            Colour colour;
            for (std::size_t c = 0; c < 3; ++c)
                colour[c] = (cut.rgb[i + c] * 31 + 127) / 255;
            pixels.push_back(colour);
        }
        // (The first colour is black, for the columns no one sees.)
        std::vector<Colour> palette = paletteOf(pixels, 255);
        palette.insert(palette.begin(), Colour{});

        constexpr std::uint32_t kAt = 14 + 40 + 256 * 4, kPixels = kPicoRow * kPicoHigh;
        std::vector<std::uint8_t> out = {'B', 'M'};
        put32le(out, kAt + kPixels);
        put32le(out, 0);
        put32le(out, kAt);
        put32le(out, 40);
        put32le(out, kPicoRow);
        put32le(out, kPicoHigh); // (the bottom row first)
        put32le(out, 1 | 8 << 16); // (one plane, 8 bits a pixel)
        put32le(out, 0);
        put32le(out, kPixels);
        for (int i = 0; i < 4; ++i)
            put32le(out, 0);
        palette.resize(256);
        for (const Colour &colour : palette)
        {
            for (const int c : {2, 1, 0})
                out.push_back(static_cast<std::uint8_t>(colour[static_cast<std::size_t>(c)] << 3 | colour[static_cast<std::size_t>(c)] >> 2));
            out.push_back(0);
        }
        for (int y = kPicoHigh - 1; y >= 0; --y)
        {
            for (int x = 0; x < kPicoRow; ++x)
                out.push_back(x < kPicoWide
                                  ? static_cast<std::uint8_t>(nearest(palette, pixels[static_cast<std::size_t>(y * kPicoWide + x)]))
                                  : 0);
        }
        return out;
    }

    bool putCovers(const fs::path &card, const std::vector<fs::path> &steam, Covers &done, std::string &why)
    {
        done = {};
        const fs::path twilight = inFolder(inFolder(card, "_nds"), "TWiLightMenu"), pico = inFolder(card, "_pico");
        done.twilight = isFolder(twilight);
        done.pico = isFolder(pico);
        if (!done.twilight && !done.pico)
            return true;
        const fs::path art = inFolder(twilight, "boxart"), covers = inFolder(pico, "covers");
        const fs::path byName = inFolder(covers, "user"), byCode = inFolder(covers, "nds");
        for (int game = 0; game < kRomGames; ++game)
        {
            const std::string name = kRomNames[game], code = kRomCodes[game];
            if (!isFile(card / name))
                continue;
            const bool wantTwilight = done.twilight && !isFile(art / (name + ".bmp")) && !isFile(art / (name + ".png")) &&
                                      !isFile(art / (code + ".bmp")) && !isFile(art / (code + ".png"));
            const bool wantPico = done.pico && !isFile(byName / (name + ".bmp")) && !isFile(byCode / (code + ".bmp"));
            if (!wantTwilight && !wantPico)
            {
                done.kept.push_back(game);
                continue;
            }
            Picture picture;
            const fs::path cover = steamCover(steam, game);
            if (!cover.empty())
            {
                std::ifstream in(cover, std::ios::binary);
                const std::vector<std::uint8_t> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
                if (!readPicture(bytes, picture))
                    picture = {};
            }
            if (picture.rgb.empty())
            {
                done.none.push_back(game);
                continue;
            }
            if ((wantTwilight && !writeFileAtomic(art / (name + ".png"), twilightCover(picture, game), why)) ||
                (wantPico && !writeFileAtomic(byName / (name + ".bmp"), picoCover(picture, game), why)))
                return false;
            done.put.push_back(game);
        }
        return true;
    }

    std::string describe(const Covers &done)
    {
        static constexpr const char *kTitles[kRomGames] = {"Half-Life", "Blue Shift", "Opposing Force", "They Hunger", "Decay"};
        const auto names = [](const std::vector<int> &games)
        {
            std::string out;
            for (const int game : games)
                out += (out.empty() ? "" : ", ") + std::string(kTitles[game]);
            return out;
        };
        std::string out;
        const auto say = [&out](const std::string &what) { out += (out.empty() ? "" : "; ") + what; };
        if (!done.put.empty())
            say(names(done.put) + " put on the card");
        if (!done.kept.empty())
            say(names(done.kept) + " there already, left as they are");
        if (!done.none.empty())
            say("none found in Steam for " + names(done.none));
        if (out.empty())
            return out;
        const char *const menus = done.twilight && done.pico ? "TWiLight Menu++ and Pico Launcher"
                                  : done.twilight            ? "TWiLight Menu++"
                                                             : "Pico Launcher";
        return std::string("Covers for ") + menus + ": " + out;
    }
} // namespace hlds::install
