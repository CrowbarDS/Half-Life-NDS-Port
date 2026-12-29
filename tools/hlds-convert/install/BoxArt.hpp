#pragma once

// The games' covers, for the menus that show one: TWiLight Menu++ (its "box
// art") and Pico Launcher. Each is made from the cover Steam keeps of the
// game on this computer -- the player's own; none is in this program -- cut
// to the shape those menus have room for, and put where they look, by the
// name of the console's program: both look by name first, and most of our
// programs have the game code every homebrew has (RomHeader.hpp).

#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <vector>

namespace hlds::install
{
    /// The Steam folder a game's folder is in (.../steamapps/common/Half-Life
    /// or a folder under it); empty if it is in none.
    std::filesystem::path steamOf(const std::filesystem::path &game);
    /// This user's Steam folders, by the system's own settings.
    std::vector<std::filesystem::path> userSteamRoots();
    /// The tall cover Steam (at one of `roots`) keeps of game `game`
    /// (HlGame.hpp's GameId), in any of the ways its versions have kept it.
    /// Empty: not there, or a game Steam doesn't sell (They Hunger, Decay).
    std::filesystem::path steamCover(const std::vector<std::filesystem::path> &roots, int game);

    struct Picture
    {
        int width = 0, height = 0;
        std::vector<std::uint8_t> rgb; ///< three bytes a pixel, the top row first
    };
    /// A JPEG or a PNG file's picture (Steam names both .jpg); false for what
    /// is neither, or is too large to be a cover.
    bool readPicture(std::span<const std::uint8_t> file, Picture &out);
    /// `width` x `height` of `from`: its whole width, and as much of its
    /// height as has that shape, from `top` thousandths of the way down (or
    /// the lowest that is whole).
    Picture coverCut(const Picture &from, int width, int height, int top);

    /// TWiLight Menu++'s: the size it recommends, as a PNG no larger than it
    /// can keep in memory.
    inline constexpr int kTwilightWide = 128, kTwilightHigh = 115;
    inline constexpr std::size_t kTwilightMost = 44 * 1024;
    std::vector<std::uint8_t> twilightCover(const Picture &from, int game);
    /// Pico Launcher's: a BMP of 256 colours, 128 x 96, of which it shows
    /// the left 106.
    inline constexpr int kPicoWide = 106, kPicoHigh = 96, kPicoRow = 128;
    std::vector<std::uint8_t> picoCover(const Picture &from, int game);

    struct Covers
    {
        bool twilight = false, pico = false; ///< the menus the card has
        std::vector<int> put;                ///< the games given a cover (by a menu, at least)
        std::vector<int> kept;               ///< those that had one already
        std::vector<int> none;               ///< those Steam has none of here
    };
    /// On `card`, a cover of each game whose program is at its root, for each
    /// of the two menus it has (known by its folder: without it, nothing is
    /// written). A cover that is there already is never written over: it may
    /// be the player's own. False, and why, if one could not be written.
    bool putCovers(const std::filesystem::path &card, const std::vector<std::filesystem::path> &steam, Covers &done,
                   std::string &why);
    /// What was done, in a sentence for the player; empty if there is
    /// nothing to say.
    std::string describe(const Covers &done);
} // namespace hlds::install
