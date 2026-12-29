#include "CardState.hpp"

#include <cstring>
#include <fstream>
#include <iterator>

#include "HlManifest.hpp"
#include "Release.hpp"

namespace fs = std::filesystem;

namespace hlds::install
{
    namespace
    {
        std::vector<std::uint8_t> bytesOf(const fs::path &file)
        {
            std::ifstream in(file, std::ios::binary);
            return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
        }

        fs::path dataOf(const fs::path &card) { return card / "_nds" / "hl_nds" / "data"; }

        ProgramIs programOf(const fs::path &card, int game, const Programs &programs)
        {
            const std::span<const std::uint8_t> ours = programs[static_cast<std::size_t>(game)];
            const fs::path file = card / kRomNames[game];
            std::error_code ec;
            if (ours.empty())
                return ProgramIs::Unknown;
            if (!fs::is_regular_file(file, ec))
                return ProgramIs::Missing;
            // (Its size first: most others differ in it, and a card is slow.)
            if (fs::file_size(file, ec) != ours.size())
                return ProgramIs::Other;
            const std::vector<std::uint8_t> there = bytesOf(file);
            std::vector<std::uint8_t> icon;
            const bool hasIcon = iconIn(dataOf(card), game, icon);
            // (For which console the card's was made is not known: any of
            // them, with its game's icon or without.)
            for (const Device device : {Device::ThreeDs, Device::Dsi, Device::Ds, Device::Emulator})
            {
                std::vector<std::uint8_t> made;
                std::string why;
                if (!romFor(ours, game, device, made, why))
                    continue;
                if (made == there)
                    return ProgramIs::Same;
                if (hasIcon && putIcon(made, icon, why) && made == there)
                    return ProgramIs::Same;
            }
            return ProgramIs::Other;
        }
    } // namespace

    std::vector<CardGame> gamesOnCard(const fs::path &card, const Programs &programs, const std::string &ours)
    {
        std::vector<CardGame> games;
        const fs::path data = dataOf(card);
        for (int place = 0; place < kPlaces; ++place)
        {
            if (!gameDataIn(data, place))
                continue;
            CardGame game;
            game.place = place;
            game.maps = static_cast<int>(mapsOnCard(card, place).size());
            const std::vector<std::uint8_t> bytes = bytesOf(data / (placeFolder(place) + "manifest.bin"));
            hldata::Manifest manifest;
            const hldata::ManifestError read = hldata::readManifest(bytes.data(), bytes.size(), manifest);
            hldata::ManifestHeader header{};
            if (bytes.size() >= sizeof(header))
                std::memcpy(&header, bytes.data(), sizeof(header));
            if (read == hldata::ManifestError::Ok)
            {
                game.version = manifest.converterVersion;
                game.mapsAre = header.levelVersion < hldata::kLevelVersion ? MapsAre::Older : MapsAre::Current;
                game.newer = compareVersions(game.version, ours) > 0;
            }
            else if (read == hldata::ManifestError::OtherVersion)
                game.mapsAre = header.version > hldata::kManifestVersion || header.levelVersion > hldata::kLevelVersion
                                   ? MapsAre::Newer
                                   : MapsAre::TooOld;
            game.newer = game.newer || game.mapsAre == MapsAre::Newer;
            game.program = programOf(card, gameOfPlace(place), programs);
            games.push_back(game);
        }
        return games;
    }

    bool putPrograms(const fs::path &card, Device device, const Programs &programs, std::vector<ProgramPut> &done,
                     std::string &why)
    {
        done.clear();
        const fs::path data = dataOf(card);
        for (int game = 0; game < kRomGames; ++game)
        {
            const std::span<const std::uint8_t> rom = programs[static_cast<std::size_t>(game)];
            const bool there = gamePlayableIn(data, game);
            if (rom.empty() || !there)
                continue;
            ProgramPut one;
            one.game = game;
            one.forDevice = romWanted(game, device, there);
            if (one.forDevice)
            {
                std::vector<std::uint8_t> made;
                if (!romFor(rom, game, device, made, why))
                    return false;
                // (With its game's own icon, if the converter made one: the
                // ROM's own otherwise.)
                std::vector<std::uint8_t> icon;
                if (iconIn(data, game, icon))
                    putIcon(made, icon, one.iconNote);
                one.put = putRom(made, card / kRomNames[game], why);
                if (one.put == RomPut::Failed)
                    return false;
            }
            done.push_back(one);
        }
        return true;
    }
} // namespace hlds::install
