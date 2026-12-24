#pragma once

// The console's program made for the console it is to run on. One ROM a game
// (Half-Life's, Blue Shift's, Opposing Force's: build.py), and each runs on
// every DS, DSi and 3DS it can; what differs is who takes it for what it is,
// by the game code in its header:
//
//   WHLD  (Blue Shift's WHLB, Opposing Force's WHLO)
//         TWiLight Menu++ on a 3DS takes a homebrew whose code begins with W
//         (and whose version is 0x57) as able to draw for the wide screen,
//         and offers 16:10 for it. But melonDS, and the loaders of the older
//         DS flashcards, take it for a game bought in a shop, and never give
//         it the card's driver (DLDI): it then finds no SD card.
//   ####  what every homebrew is: patched and started by everything.
//
// The game never reads its own code: only who starts it, and how, changes.

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace hlds::install
{
    enum class Device
    {
        Dsi,      ///< a DSi: TWiLight Menu++, hiyaCFW, Unlaunch
        ThreeDs,  ///< a 3DS: TWiLight Menu++, which offers 16:10 for it
        Ds,       ///< a DS or DS Lite, or any console from a DS flashcard
        Emulator, ///< melonDS and the others
    };
    /// What the command line writes when it is not told: what everything starts.
    inline constexpr Device kDefaultDevice = Device::Ds;

    /// `dsi`, `3ds`, `ds`, `emulator` (and back); false for another name.
    bool deviceFromName(std::string_view name, Device &device);
    const char *deviceName(Device device);
    /// In words, for a person.
    const char *deviceTitle(Device device);

    /// The header's own check (at 0x15E): CRC-16 (0xA001 reflected, from
    /// 0xFFFF) of its first 0x15E bytes. Any `bytes` will do.
    std::uint16_t headerCrc(std::span<const std::uint8_t> bytes);

    inline constexpr std::size_t kHeaderCrcAt = 0x15E;
    inline constexpr std::size_t kGameCodeAt = 0x0C;

    /// The games' programs, by the game's number (shared/HlGame.hpp's
    /// GameId): each one's name at the card's root, and its game code.
    inline constexpr int kRomGames = 5;
    inline constexpr const char *kRomNames[kRomGames] = {"half-life-nds-port.nds", "blue-shift-nds-port.nds",
                                                         "opposing-force-nds-port.nds", "they-hunger-nds-port.nds",
                                                         "decay-nds-port.nds"};
    inline constexpr const char *kRomCodes[kRomGames] = {"WHLD", "WHLB", "WHLO", "WHLT", "WHLC"};
    /// The game whose program has that name; -1 for another name.
    int romGameOf(std::string_view name);

    /// `rom` (game `game`'s: its code its own or ####, its header's check
    /// right) made for `device`, into `out`: its game code, and the check
    /// put right. False, with `why`, for what is not that game's ROM.
    bool romFor(std::span<const std::uint8_t> rom, int game, Device device, std::vector<std::uint8_t> &out,
                std::string &why);

    /// Where the header says the banner is.
    inline constexpr std::size_t kBannerOffsetAt = 0x68;
    /// `icon` (shared/HlIcon.hpp's: the game's own, from its game.ico) as
    /// `rom`'s banner's icon, the banner's checks put right. Its DSi hash
    /// is left as it was: no launcher of a homebrew reads it. False, with
    /// `why`, if `rom` has no banner to take it.
    bool putIcon(std::vector<std::uint8_t> &rom, std::span<const std::uint8_t> icon, std::string &why);
} // namespace hlds::install
