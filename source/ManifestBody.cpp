// The manifest's reading (Global::ReadManifest's work): in the intro
// overlay (build.py's OVERLAYS), with the manifest's own reading code it
// brings in (HlManifest.hpp) -- read at start-up and when the game changes,
// never while a map is up. The program calls it only through
// Global::ReadManifest, its gate.

#include "global_header.hpp"

#ifndef HLDS_CHILD

#include "Global.hpp"

#include <cstdio>
#include <string>
#include <vector>

#include "HlGuest.hpp"
#include "HlManifest.hpp"

Global::DataStatus Global::ReadManifestBody(std::string &startMap, std::vector<hldata::NetMapInfo> *multiplayer,
                                            std::string *why, std::string *madeBy) const
{
    if (!hasFat)
        return DataStatus::NoCard;

    std::FILE *file = std::fopen(gamePath("manifest.bin").c_str(), "rb");
    if (file == nullptr)
        return DataStatus::NoData;
    std::fseek(file, 0, SEEK_END);
    const long size = std::ftell(file);
    std::fseek(file, 0, SEEK_SET);
    // A manifest is a few kilobytes. The size is the card's word, so it is
    // bounded before it is used.
    if (size <= 0 || size > 256 * 1024)
    {
        std::fclose(file);
        return DataStatus::Damaged;
    }
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(size));
    const bool got = std::fread(bytes.data(), 1, bytes.size(), file) == bytes.size();
    std::fclose(file);
    if (!got)
        return DataStatus::Damaged;

    // readManifest checks magic, versions, length and checksum BEFORE yas
    // touches the payload: yas reports a bad archive by throwing, and this
    // build has no exceptions.
    hldata::Manifest manifest;
    switch (hldata::readManifest(bytes.data(), bytes.size(), manifest))
    {
    case hldata::ManifestError::Ok:
        break;
    case hldata::ManifestError::OtherVersion:
        if (why != nullptr)
            *why = hldata::manifestRefusal(bytes.data(), bytes.size());
        return DataStatus::OtherVersion;
    default:
        return DataStatus::Damaged;
    }
    // (Another game's maps in this game's folder: not to be played as this one.)
    if (manifest.startMap.empty() || manifest.find(manifest.startMap) == nullptr || manifest.game != hldata::activeGame)
        return DataStatus::Damaged;
    startMap = manifest.startMap;
    hldata::activeEdition = manifest.edition;
    if (madeBy != nullptr)
        *madeBy = manifest.converterVersion;
    for (const hldata::ManifestMap &map : manifest.maps)
    {
        // (A DS: not a map it has not the memory for.)
        if (multiplayer != nullptr && map.spawns != 0 && (isDSi || map.dsFits))
        {
            // (How far up the memory of a console sent it, and to play.)
            const std::uint32_t need =
                map.guestPeakBytes != 0 ? (map.guestPeakBytes + hldata::kGuestPlayBytes + 1023) / 1024 : 0;
            multiplayer->push_back(
                hldata::NetMapInfo{map.name, map.spawns, map.guestFits, map.airGroup, need, map.dsSpareKb});
        }
    }
    return DataStatus::Ok;
}


#endif
