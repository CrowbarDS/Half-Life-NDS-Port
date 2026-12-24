#pragma once

// The console's programs, built into the converter (CMake's HLDS_BUNDLED_ROM,
// _BSHIFT, _GEARBOX, _HUNGER, _DECAY), so that a player needs only the converter: it puts a
// game's program on the card when the card has none, or one that is not this
// one. (Their names and codes: RomHeader.hpp.)

#include <cstdint>
#include <filesystem>
#include <span>
#include <string>

namespace hlds::install
{
    namespace detail
    {
        // (hlds_bundled_rom: a source made at build time for each.)
        std::span<const std::uint8_t> bundledRom0();
        std::span<const std::uint8_t> bundledRom1();
        std::span<const std::uint8_t> bundledRom2();
        std::span<const std::uint8_t> bundledRom3();
        std::span<const std::uint8_t> bundledRom4();
    } // namespace detail

    /// Game `game`'s program (by HlGame.hpp's GameId) this converter was
    /// built with; empty if none.
    inline std::span<const std::uint8_t> bundledRom(int game)
    {
        switch (game)
        {
        case 0:
            return detail::bundledRom0();
        case 1:
            return detail::bundledRom1();
        case 2:
            return detail::bundledRom2();
        case 3:
            return detail::bundledRom3();
        case 4:
            return detail::bundledRom4();
        default:
            return {};
        }
    }

    enum class RomPut
    {
        Same,    ///< that program was there already
        Written, ///< there now: there was none, or another
        Failed,
    };
    /// `bytes` at `file`, unless they are there already: written to a
    /// temporary name first, then put in its place.
    RomPut putRom(std::span<const std::uint8_t> bytes, const std::filesystem::path &file, std::string &why);
} // namespace hlds::install
