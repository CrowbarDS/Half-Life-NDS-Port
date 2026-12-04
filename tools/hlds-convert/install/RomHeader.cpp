#include "RomHeader.hpp"

#include <cstring>

#include "HlIcon.hpp"

namespace hlds::install
{
    namespace
    {
        struct Named
        {
            Device device;
            const char *name;
            const char *title;
        };
        constexpr Named kNamed[] = {
            {Device::Dsi, "dsi", "a DSi"},
            {Device::ThreeDs, "3ds", "a 3DS"},
            {Device::Ds, "ds", "a DS, DS Lite or DS flashcard"},
            {Device::Emulator, "emulator", "an emulator"},
        };
        constexpr char kHomebrew[4] = {'#', '#', '#', '#'};
    } // namespace

    bool deviceFromName(std::string_view name, Device &device)
    {
        for (const Named &one : kNamed)
        {
            if (name == one.name)
            {
                device = one.device;
                return true;
            }
        }
        return false;
    }

    const char *deviceName(Device device)
    {
        for (const Named &one : kNamed)
            if (one.device == device)
                return one.name;
        return "?";
    }

    const char *deviceTitle(Device device)
    {
        for (const Named &one : kNamed)
            if (one.device == device)
                return one.title;
        return "?";
    }

    std::uint16_t headerCrc(std::span<const std::uint8_t> bytes)
    {
        std::uint16_t crc = 0xFFFF;
        for (const std::uint8_t byte : bytes)
        {
            crc ^= byte;
            for (int bit = 0; bit < 8; ++bit)
                crc = (crc & 1) ? static_cast<std::uint16_t>((crc >> 1) ^ 0xA001) : static_cast<std::uint16_t>(crc >> 1);
        }
        return crc;
    }

    int romGameOf(std::string_view name)
    {
        for (int g = 0; g < kRomGames; ++g)
        {
            if (name == kRomNames[g])
                return g;
        }
        return -1;
    }

    bool romFor(std::span<const std::uint8_t> rom, int game, Device device, std::vector<std::uint8_t> &out,
                std::string &why)
    {
        if (game < 0 || game >= kRomGames)
        {
            why = "no such game";
            return false;
        }
        const char *wide = kRomCodes[game];
        if (rom.size() < 0x200)
        {
            why = "too short to be the console's program";
            return false;
        }
        const char *code = reinterpret_cast<const char *>(rom.data() + kGameCodeAt);
        if (std::memcmp(code, wide, 4) != 0 && std::memcmp(code, kHomebrew, 4) != 0)
        {
            why = std::string("not ") + kRomNames[game] + ": its game code is \"" + std::string(code, 4) + "\"";
            return false;
        }
        const std::uint16_t had = static_cast<std::uint16_t>(rom[kHeaderCrcAt] | rom[kHeaderCrcAt + 1] << 8);
        if (headerCrc(rom.first(kHeaderCrcAt)) != had)
        {
            why = "its header's own check is wrong: not a whole program";
            return false;
        }
        out.assign(rom.begin(), rom.end());
        std::memcpy(out.data() + kGameCodeAt, device == Device::ThreeDs ? wide : kHomebrew, 4);
        const std::uint16_t crc = headerCrc(std::span<const std::uint8_t>(out).first(kHeaderCrcAt));
        out[kHeaderCrcAt] = static_cast<std::uint8_t>(crc);
        out[kHeaderCrcAt + 1] = static_cast<std::uint8_t>(crc >> 8);
        return true;
    }

    bool putIcon(std::vector<std::uint8_t> &rom, std::span<const std::uint8_t> icon, std::string &why)
    {
        if (icon.size() != hldata::kIconBytes)
        {
            why = "the icon is not a banner's";
            return false;
        }
        if (rom.size() < 0x200)
        {
            why = "too short to be the console's program";
            return false;
        }
        const std::size_t banner = rom[kBannerOffsetAt] | rom[kBannerOffsetAt + 1] << 8 |
                                   rom[kBannerOffsetAt + 2] << 16 | static_cast<std::size_t>(rom[kBannerOffsetAt + 3]) << 24;
        // (Each version of the banner adds titles, each with a check of
        // its own from the icon on: 0x840 bytes the first, then 0x940,
        // 0xA40. The DSi's moving icon, 0x103's fourth, does not cover it.)
        constexpr std::size_t kIconAt = 0x20;
        constexpr std::size_t kChecked[] = {0x840, 0x940, 0xA40};
        if (banner == 0 || banner > rom.size() || rom.size() - banner < kChecked[0])
        {
            why = "it has no banner";
            return false;
        }
        const int version = rom[banner] | rom[banner + 1] << 8;
        const int checks = (version & 0xFF) < 1 ? 0 : (version & 0xFF) > 3 ? 3 : version & 0xFF;
        if (checks == 0 || rom.size() - banner < kChecked[checks - 1])
        {
            why = "its banner is of no version this knows";
            return false;
        }
        std::memcpy(rom.data() + banner + kIconAt, icon.data(), icon.size());
        for (int c = 0; c < checks; ++c)
        {
            const std::uint16_t crc =
                headerCrc(std::span<const std::uint8_t>(rom).subspan(banner + kIconAt, kChecked[c] - kIconAt));
            rom[banner + 2 + c * 2] = static_cast<std::uint8_t>(crc);
            rom[banner + 3 + c * 2] = static_cast<std::uint8_t>(crc >> 8);
        }
        return true;
    }
} // namespace hlds::install
