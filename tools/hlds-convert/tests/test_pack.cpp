// What goes on the card: a map's archive, made from the stage.
//
// The console reads a map out of its archive and nothing else, so the
// archive must hold exactly what the level names, under the names the
// console will ask for, with the level's pieces coming back to the level --
// and it must do so in the order of a load, which is the point of it.

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <map>
#include <set>

#include "HlDsCut.hpp"
#include "HlDsiGx.hpp"
#include "HlWaterGx.hpp"
#include <tuple>
#include "HlLevelReader.hpp"
#include "HlSound.hpp"
#include "HlWeaponBundle.hpp"
#include "TestBspBuilder.hpp"
#include "hlds/AtomicWrite.hpp"
#include "hlds/BspFile.hpp"
#include "hlds/TextureBudget.hpp"
#include "hlds/Converter.hpp"
#include "hlds/ModelCook.hpp"
#include "hlds/NpacWriter.hpp"
#include "hlds/Pack.hpp"
#include "hlds/TextureEncoder.hpp"
#include "hlds/TextureCook.hpp"
#include "hlds/TextureVariants.hpp"
#include "hlds/Lz77.hpp"
#include "HlAirBank.hpp"
#include "HlGuest.hpp"
#include "HlArchive.hpp"

namespace fs = std::filesystem;
using namespace hldata;
using namespace hldstest;

namespace
{
    using Bytes = std::vector<std::uint8_t>;

    void testPieces()
    {
        check(levelPieces(kLevelDataStart) == 1 && levelPieces(kLevelDataStart + 1) == 2 &&
                  levelPieces(kLevelDataStart + kLevelPieceBytes) == 2 &&
                  levelPieces(kLevelDataStart + kLevelPieceBytes + 1) == 3,
              "how many pieces a level is in");
        for (const std::uint32_t size : {kLevelDataStart, kLevelDataStart + 5, 700000u, 6400000u})
        {
            std::uint32_t at = 0;
            bool whole = true;
            for (std::uint32_t piece = 0; piece < levelPieces(size); ++piece)
            {
                whole = whole && levelPieceStart(piece) == at && levelPieceBytes(size, piece) != 0 &&
                        levelPieceBytes(size, piece) <= kLevelPieceBytes;
                at += levelPieceBytes(size, piece);
            }
            check(whole && at == size && levelPieceBytes(size, levelPieces(size)) == 0,
                  "the pieces are the level, end to end, with nothing over");
        }
    }

    /// The archive's members against the stage: each is the staged file, the
    /// level's pieces are the level, and the folders come in load order.
    void checkArchive(const fs::path &stage, const fs::path &card, const std::string &map, bool wantCompressed)
    {
        Bytes archive, level;
        std::string error;
        std::vector<hlds::NpacMember> members;
        check(hlds::readFile(card / "maps" / (map + ".npac"), archive, error) &&
                  hlds::readNpac(archive, members, error),
              "the archive reads");
        hlds::readFile(stage / "maps" / (map + ".hlm"), level, error);

        Bytes joined;
        std::size_t next = 0;
        while (next < members.size() && members[next].path == "level." + std::to_string(next))
        {
            joined.insert(joined.end(), members[next].data.begin(), members[next].data.end());
            ++next;
        }
        check(!level.empty() && joined == level && next == levelPieces(static_cast<std::uint32_t>(level.size())),
              "the level's pieces, first in the archive, are the staged level byte for byte");
        check(members[0].data.size() == kLevelDataStart && members[0].method == hlds::kNpacStored,
              "its first piece is the header and directory, not compressed");
        // Its index, as the console lays it out: what the files' table, their
        // names and how each is packed come to, within the fixed buffer.
        {
            std::uint32_t names = 0;
            for (const hlds::NpacMember &m : members)
                names += static_cast<std::uint32_t>(m.path.size());
            const std::uint32_t index = hldata::npacIndexBytes(archive.data(), archive.size());
            check(index >= members.size() * 8 + names && index <= hldata::kMapIndexMost,
                  "its index fits the console's fixed buffer");
        }

        // Then, at the root, what a DS reads instead of parts of the level
        // (HlDsCut.hpp), on a map too big for its heap: the very sections.
        bool keysApart = false;
        if (next < members.size() && members[next].path == hldata::kDsCutMember)
        {
            const hlds::NpacMember &cut = members[next++];
            hldata::DsCutHeader header{};
            std::memcpy(&header, cut.data.data(), std::min(cut.data.size(), sizeof(header)));
            keysApart = (header.flags & hldata::kDsCutKeys) != 0;
            const auto *dir = reinterpret_cast<const hldata::SectionDir *>(joined.data() + sizeof(hldata::LevelHeader));
            check(hldata::dsCutValid(cut.data.data(), cut.data.size()) &&
                      header.levelCrc == reinterpret_cast<const hldata::LevelHeader *>(joined.data())->crc32 &&
                      cut.method == hlds::kNpacStored,
                  "a DS's cut is one a DS reads, of this level, stored");
            // (A DS with an Expansion Pak's, if the cook made one: fewer
            // flags or the same, of this level, its pages the DS's.)
            if (next < members.size() && members[next].path == hldata::kPakCutMember)
            {
                const hlds::NpacMember &pak = members[next++];
                hldata::DsCutHeader pakHeader{};
                std::memcpy(&pakHeader, pak.data.data(), std::min(pak.data.size(), sizeof(pakHeader)));
                check(hldata::dsCutValid(pak.data.data(), pak.data.size()) && (pakHeader.flags & ~header.flags) == 0 &&
                          pakHeader.levelCrc == header.levelCrc && pak.method == hlds::kNpacStored &&
                          ((pakHeader.flags & hldata::kDsCutGx) == 0 ||
                           Bytes(pak.data.begin() + sizeof(pakHeader), pak.data.end()) ==
                               Bytes(cut.data.begin() + sizeof(header), cut.data.end())),
                      "a Pak's cut is the DS's or less, of this level, its pages the DS's, stored");
            }
            for (const auto &[name, section, flag] :
                 {std::tuple{hldata::kDsVisMember, hldata::Section::Vis, hldata::kDsCutVis},
                  std::tuple{hldata::kDsGxMember, hldata::Section::GxStream, hldata::kDsCutGx}})
            {
                if ((header.flags & flag) == 0)
                    continue;
                const hldata::SectionDir &d = dir[static_cast<int>(section)];
                const bool same = next < members.size() && members[next].path == name &&
                                  members[next].method == hlds::kNpacStored &&
                                  Bytes(joined.begin() + d.offset, joined.begin() + d.offset + d.size) == members[next].data;
                check(same, "each section it reads from the card is beside it, as the level has it");
                ++next;
            }
        }

        // ... and a DSi's finer runs of some surfaces (HlDsiGx.hpp), of this
        // level.
        if (next < members.size() && members[next].path == hldata::kDsiGxMember)
        {
            const hlds::NpacMember &fine = members[next++];
            const auto *dir = reinterpret_cast<const hldata::SectionDir *>(joined.data() + sizeof(hldata::LevelHeader));
            check(hldata::dsiGxValid(fine.data.data(), fine.data.size(), dir[static_cast<int>(hldata::Section::Surfaces)].count,
                                     reinterpret_cast<const hldata::LevelHeader *>(joined.data())->crc32),
                  "a DSi's finer runs are ones a DSi reads, of this level");
        }
        // ... and its liquids cut for water that ripples (HlWaterGx.hpp).
        if (next < members.size() && members[next].path == hldata::kWaterGxMember)
        {
            const hlds::NpacMember &water = members[next++];
            const auto *dir = reinterpret_cast<const hldata::SectionDir *>(joined.data() + sizeof(hldata::LevelHeader));
            check(hldata::waterGxValid(water.data.data(), water.data.size(),
                                       dir[static_cast<int>(hldata::Section::Surfaces)].count,
                                       reinterpret_cast<const hldata::LevelHeader *>(joined.data())->crc32),
                  "its water runs are ones a console reads, of this level");
        }

        // Folders in the order of a load, each one's files together.
        static const char *const kOrder[] = {"tex/", "spr/", "mdl/", "snd/"};
        int folder = 0;
        bool ordered = true, same = true, soundsStored = true, texturesStored = true, spritesStored = true,
             keysStored = true;
        int compressed = 0, apart = 0;
        for (std::size_t i = next; i < members.size(); ++i)
        {
            const hlds::NpacMember &m = members[i];
            while (folder < 4 && m.path.rfind(kOrder[folder], 0) != 0)
                ++folder;
            ordered = ordered && folder < 4;
            compressed += m.method != hlds::kNpacStored ? 1 : 0;
            if (folder == 3)
                soundsStored = soundsStored && m.method == hlds::kNpacStored;
            if (folder == 0)
                texturesStored = texturesStored && m.method == hlds::kNpacStored;
            if (folder == 1)
                spritesStored = spritesStored && m.method == hlds::kNpacStored;
            // (A model's file is in the stage under its map.)
            fs::path source = stage / m.path;
            if (folder == 2 && m.path.size() > 4 && m.path.substr(m.path.size() - 4) == ".hmd")
                source = stage / "mdl" / map / m.path.substr(4);
            // (... and on a map whose models have their keys apart, a DS's
            // file is the staged one without them, its keys beside it, stored.)
            const bool keys = folder == 2 && m.path.size() > 4 &&
                              m.path.substr(m.path.size() - 4) == hldata::kModelKeysFile;
            if (keys)
                source = stage / "mdl" / map / (m.path.substr(4, m.path.size() - 8) + ".hmd");
            if (keysApart && folder == 2 && (keys || (source.extension() == ".hmd" &&
                                                      source.stem().extension() != ".dsi")))
            {
                Bytes staged, without, keyBytes;
                const bool split = hlds::readFile(source, staged, error) &&
                                   hlds::splitModelKeys(staged, without, keyBytes) && !keyBytes.empty();
                if (split)
                {
                    same = same && (keys ? keyBytes : without) == m.data;
                    keysStored = keysStored && (!keys || m.method == hlds::kNpacStored);
                    apart += keys ? 1 : 0;
                    continue;
                }
            }
            same = same && !keys;
            // (... and so is a skin the map has with fewer colours.)
            if (folder == 2 && m.path.size() > 4 && m.path.substr(m.path.size() - 4) == ".htx" &&
                fs::exists(stage / "mdl" / map / m.path.substr(4)))
                source = stage / "mdl" / map / m.path.substr(4);
            Bytes staged;
            same = same && hlds::readFile(source, staged, error) && staged == m.data;
        }
        check(ordered, "then textures, sprites, models and sounds, in that order");
        check(same, "every member is the staged file (a DS's model without its keys, where they are apart)");
        check(keysStored, "keys apart are never compressed: a clip's are read at a time");
        check(spritesStored, "sprites are never compressed: read again a piece at a time after a load");
        check(!keysApart || apart != 0, "keys apart: beside the models");
        check(soundsStored, "sounds are never compressed");
        check(texturesStored, "nor are textures: they are read during play");
        for (std::size_t i = 0; i < next; ++i)
            compressed += members[i].method != hlds::kNpacStored ? 1 : 0;
        check(wantCompressed ? compressed != 0 || level.size() < 4096 : compressed == 0,
              "compression is used, or not at all when told not to");

        // Everything the level names that the stage has is in the archive.
        LevelView view;
        check(view.open(level.data(), static_cast<std::uint32_t>(level.size())) == LevelError::Ok,
              "the staged level opens");
        auto has = [&](const std::string &path)
        {
            for (const hlds::NpacMember &m : members)
                if (m.path == path)
                    return true;
            return false;
        };
        bool all = true;
        // (A 4x4 one is in the stage under its colours' name: TextureVariants.hpp.)
        hlds::TextureVariants variants;
        hlds::readTextureVariants(hlds::textureVariantsPath(stage, map), variants);
        for (std::uint32_t i = 0; i < view.textureCount; ++i)
        {
            char name[40];
            textureFileName(view.textures[i].name, view.textures[i].width, view.textures[i].height,
                            (view.textures[i].flags & kTextureA3I5) != 0, name,
                            (view.textures[i].flags & kTextureLight) != 0);
            const std::string staged = hlds::stagedTextureFile(variants, hlds::TextureVariant::Card, name);
            all = all && (!fs::exists(stage / "tex" / staged) || has(std::string("tex/") + name));
        }
        // (The weapons the map has not, and their sounds, are in the common
        // archive, and not in the map's.)
        Bytes commonBytes;
        std::vector<hlds::NpacMember> common;
        // (A game with nothing of its own to share has none.)
        check(!fs::exists(card / "common.npac") ||
                  (hlds::readFile(card / "common.npac", commonBytes, error) &&
                   hlds::readNpac(commonBytes, common, error)),
              "the common archive reads");
        auto inCommon = [&](const std::string &path)
        {
            for (const hlds::NpacMember &m : common)
                if (m.path == path)
                    return true;
            return false;
        };
        bool lazyApart = true;
        int lazyViews = 0, lazySounds = 0;
        bool lazyBundled = true;
        for (std::uint32_t i = 0; i < view.modelRefCount; ++i)
        {
            const std::string name = view.modelRefs[i].name;
            if (modelRefLazy(view.modelRefs[i]))
            {
                lazyViews += name.rfind("v_", 0) == 0 ? 1 : 0;
                lazyBundled = lazyBundled && hldata::bundlesOf(name.c_str()) != 0;
                lazyApart = lazyApart && !has("mdl/" + name + ".hmd") && inCommon("wpn/" + name + ".hmd");
                continue;
            }
            all = all && has("mdl/" + name + ".hmd");
        }
        // (The words of what its people say are in the common archive.)
        std::vector<char> talk;
        hlds::talkWords(view, talk);
        for (std::uint32_t i = 0; i < view.soundCount; ++i)
        {
            const std::string name = view.sound(i).name;
            if (view.soundLazyAt(i) && !name.empty())
            {
                ++lazySounds;
                lazyApart = lazyApart && !has("snd/" + name + ".hsn") && inCommon("snd/" + name + ".hsn");
                continue;
            }
            all = all && (name.empty() || talk[i] != 0 || !fs::exists(stage / "snd" / (name + ".hsn")) ||
                          has("snd/" + name + ".hsn"));
        }
        check(all, "all that the level names is there, under the console's names");
        check(lazyApart, "the weapons it has not, and their sounds, are in the common archive instead");
        if (map == "c1a0")
        {
            // (Nothing is held in it yet: every weapon is one it has not --
            // the MP5's shot and reload clicks among the sounds.)
            check(lazyViews == 15, "c1a0 names every view model, none of them its own");
            check(lazyBundled, "what it leaves to the common archive is all in the weapons' bundles");
            check(lazySounds > 15, "... and their sounds, the guns' own and their clips'");
        }
    }

    /// Every TEXCOORD a surface's commands give, in order.
    std::vector<std::uint32_t> coordsOf(const LevelView &view, const Surface &surface)
    {
        std::vector<std::uint32_t> coords;
        std::uint32_t at = surface.gxOfs;
        const std::uint32_t end = surface.gxOfs + surface.gxWords;
        while (at < end)
        {
            const std::uint32_t header = view.gxStream[at++];
            for (int k = 0; k < 4 && static_cast<std::uint8_t>(header >> (8 * k)) != 0; ++k)
            {
                const auto code = static_cast<std::uint8_t>(header >> (8 * k));
                if (code == 0x22)
                    coords.push_back(view.gxStream[at]);
                at += code == 0x23 ? 2 : 1;
            }
        }
        return coords;
    }

    /// A guest's level: the size said, the coordinates with it, nothing moved.
    /// A member of what a console with no card is sent: from a guest
    /// stream (.hgs), else from a bank, undone. Empty if neither has it.
    Bytes sentMember(const fs::path &stream, const fs::path &bank, const std::string &path)
    {
        Bytes file, out;
        std::string error;
        if (hlds::readFile(stream, file, error) && file.size() >= sizeof(GuestHeader))
        {
            GuestHeader header;
            std::memcpy(&header, file.data(), sizeof(header));
            std::size_t at = sizeof(header);
            for (std::uint32_t m = 0; m < header.members && at + sizeof(GuestMember) <= file.size(); ++m)
            {
                GuestMember member;
                std::memcpy(&member, file.data() + at, sizeof(member));
                at += sizeof(member);
                const std::string name(reinterpret_cast<const char *>(file.data() + at), member.nameBytes);
                at += member.nameBytes;
                if (at + member.packedSize > file.size())
                    break;
                if (name == path)
                {
                    if ((member.flags & kGuestLz77) == 0)
                        return Bytes(file.begin() + static_cast<std::ptrdiff_t>(at),
                                     file.begin() + static_cast<std::ptrdiff_t>(at + member.packedSize));
                    return hlds::lz77Decompress(file.data() + at, member.packedSize, out, error) ? out : Bytes();
                }
                at += member.packedSize;
            }
        }
        if (hlds::readFile(bank, file, error) && file.size() >= sizeof(AirBankHeader))
        {
            AirBankHeader header;
            std::memcpy(&header, file.data(), sizeof(header));
            for (std::uint16_t e = 0; e < header.count; ++e)
            {
                AirBankEntry entry;
                const std::size_t at = sizeof(header) + e * sizeof(entry);
                if (at + sizeof(entry) > file.size())
                    break;
                std::memcpy(&entry, file.data() + at, sizeof(entry));
                if (entry.name != nameHash(path.c_str()) || entry.offset + entry.packed > file.size())
                    continue;
                if (entry.packed == entry.raw)
                    return Bytes(file.begin() + entry.offset, file.begin() + entry.offset + entry.packed);
                return hlds::lz77Decompress(file.data() + entry.offset, entry.packed, out, error) ? out : Bytes();
            }
        }
        return {};
    }

    /// The first colour of a .htx file's palette; -1 if it is not one.
    int firstColour(const Bytes &file)
    {
        TextureHeader header{};
        if (file.size() < sizeof(header))
            return -1;
        std::memcpy(&header, file.data(), sizeof(header));
        const std::size_t at = sizeof(header) + header.texelBytes + header.indexBytes;
        return at + 2 <= file.size() ? file[at] | (file[at + 1] << 8) : -1;
    }

    /// Each 4x4 world texture in the stage under its colours' name, and
    /// each way of packing a map from the list of its own: its archive
    /// (card), what a console sent it at full quality gets (base -- the
    /// cook's own rule, not what the card shares out), and a guest's
    /// smaller copy (guest).
    void testTextureVariants()
    {
        check(hlds::stagedTextureName("crate_64x64.htx", 88) == "crate_64x64.c88.htx",
              "a texture's stage name says its colours");
        const fs::path exe = hlds::findPtexconv({});
        if (exe.empty())
            return;
        const fs::path root = fs::temp_directory_path() / "hlds_test_pack_variants";
        fs::remove_all(root);
        fs::create_directories(root / "valve" / "maps");
        std::string error;
        hlds::writeFileAtomic(root / "valve" / "maps" / "boxroom.bsp", buildBoxRoom(), error);
        hlds::ConvertOptions options;
        options.gameDir = root / "valve";
        options.cardRoot = root / "card";
        hlds::Converter converter(options);
        check(converter.cookMaps({"boxroom"}, nullptr, nullptr, nullptr, error) == 0, "the box room cooks");
        const fs::path stage = hlds::Converter::dataDir(root / "card-stage");
        const fs::path card = hlds::Converter::dataDir(root / "card");

        hlds::TextureVariants variants;
        check(hlds::readTextureVariants(hlds::textureVariantsPath(stage, "boxroom"), variants) &&
                  !variants.of(hlds::TextureVariant::Card).empty() &&
                  variants.of(hlds::TextureVariant::Base) == variants.of(hlds::TextureVariant::Card),
              "the map lists its textures' stage files; the base list is the card's");
        bool named = true;
        for (const auto &entry : variants.of(hlds::TextureVariant::Card))
            named = named && fs::is_regular_file(stage / "tex" / hlds::stagedTextureName(entry.first, entry.second)) &&
                    !fs::exists(stage / "tex" / entry.first);
        check(named, "each is in the stage under its colours' name, and not under the plain one");
        if (variants.of(hlds::TextureVariant::Card).empty())
            return;

        // One texture, three files told apart by their first colour.
        const std::string name = variants.of(hlds::TextureVariant::Card).begin()->first;
        Bytes staged;
        hlds::readFile(stage / "tex" / hlds::stagedTextureFile(variants, hlds::TextureVariant::Card, name), staged,
                       error);
        const int marks[3] = {0x1111, 0x2222, 0x3333};
        const hlds::TextureVariant lists[3] = {hlds::TextureVariant::Card, hlds::TextureVariant::Base,
                                               hlds::TextureVariant::Guest};
        for (int v = 0; v < 3; ++v)
        {
            Bytes copy = staged;
            TextureHeader header{};
            std::memcpy(&header, copy.data(), sizeof(header));
            const std::size_t at = sizeof(header) + header.texelBytes + header.indexBytes;
            copy[at] = static_cast<std::uint8_t>(marks[v]);
            copy[at + 1] = static_cast<std::uint8_t>(marks[v] >> 8);
            hlds::writeFileAtomic(stage / "tex" / hlds::stagedTextureName(name, 1001 + v), copy, error);
            variants.of(lists[v])[name] = 1001 + v;
        }
        hlds::writeTextureVariants(hlds::textureVariantsPath(stage, "boxroom"), variants, error);

        hlds::PackReport report;
        check(hlds::packMap(stage, card, "boxroom", true, report, error), "the map packs again");
        Bytes archive;
        std::vector<hlds::NpacMember> members;
        hlds::readFile(card / "maps" / "boxroom.npac", archive, error);
        hlds::readNpac(archive, members, error);
        int inArchive = -1;
        for (const hlds::NpacMember &member : members)
            if (member.path == "tex/" + name)
                inArchive = firstColour(member.data);
        check(inArchive == marks[0], "the map's archive packs the card list's file");

        // (Its water's runs too -- none, but runs all the same: HlWaterGx.hpp.)
        {
            WaterGxHeader water{};
            std::memcpy(water.magic, kWaterGxMagic, 4);
            water.version = kWaterGxVersion;
            const auto *w = reinterpret_cast<const std::uint8_t *>(&water);
            hlds::writeFileAtomic(stage / "maps" / "boxroom.watergx", Bytes(w, w + sizeof(water)), error);
        }
        std::size_t bytes = 0, memory = 0, bank = 0;
        check(hlds::packAirFull(stage, card, "boxroom", bytes, memory, bank, error), "sent at full quality");
        check(firstColour(sentMember(card / "air" / "boxroom.dsi.hgs", card / "air" / "boxroom.dsi.bank",
                                     "tex/" + name)) == marks[1],
              "... a console sent the map at full quality has the base list's file, not the card's");
        // A DSi sent the map reads the water's runs after the level and the
        // marks' sheet, before any folder's file; of the level's kind, so a
        // console that does not ask for them goes past them.
        {
            Bytes file;
            hlds::readFile(card / "air" / "boxroom.dsi.hgs", file, error);
            GuestHeader header{};
            if (file.size() >= sizeof(header))
                std::memcpy(&header, file.data(), sizeof(header));
            std::size_t at = sizeof(header);
            int waterAt = -1, firstFolder = -1, lastRoot = -1;
            GuestKind waterKind = GuestKind::Ui;
            for (std::uint32_t m = 0; m < header.members && at + sizeof(GuestMember) <= file.size(); ++m)
            {
                GuestMember member;
                std::memcpy(&member, file.data() + at, sizeof(member));
                at += sizeof(member);
                const std::string path(reinterpret_cast<const char *>(file.data() + at), member.nameBytes);
                at += member.nameBytes + member.packedSize;
                if (path == kWaterGxMember)
                {
                    waterAt = static_cast<int>(m);
                    waterKind = static_cast<GuestKind>(member.kind);
                }
                else if (path.find('/') == std::string::npos && firstFolder < 0)
                    lastRoot = static_cast<int>(m);
                else if (path.find('/') != std::string::npos && firstFolder < 0)
                    firstFolder = static_cast<int>(m);
            }
            check(waterAt > lastRoot && (firstFolder < 0 || waterAt < firstFolder) && waterKind == GuestKind::Level &&
                      !guestNeverReads(kWaterGxMember),
                  "... with its water's runs after the level and the marks' sheet, of the level's kind");
        }

        hlds::AirReport air;
        check(hlds::packAir(stage, card, "test", {"boxroom"}, false, air, error), "sent to a guest");
        check(firstColour(sentMember(card / "air" / "boxroom.hgs", fs::path(), "tex/" + name)) ==
                  marks[2],
              "... a guest has the guest list's file");
        fs::remove_all(root);
    }

    void testGuestTextures(const fs::path &staged)
    {
        Bytes level;
        std::string error;
        check(hlds::readFile(staged, level, error), "the level for a guest is read");
        LevelView view;
        check(view.open(level.data(), static_cast<std::uint32_t>(level.size())) == LevelError::Ok &&
                  view.textureCount != 0,
              "and opens, with a texture");
        const Surface *surface = nullptr;
        for (std::uint32_t i = 0; i < view.surfaceCount && surface == nullptr; ++i)
        {
            if (view.surfaces[i].texture < view.textureCount && !coordsOf(view, view.surfaces[i]).empty())
                surface = &view.surfaces[i];
        }
        check(surface != nullptr, "a surface wears it");
        if (surface == nullptr)
            return;
        const std::size_t index = static_cast<std::size_t>(surface - view.surfaces);
        const TextureRef host = view.textures[surface->texture];
        const std::vector<std::uint32_t> before = coordsOf(view, *surface);
        const std::size_t size = level.size();
        // (One halving across, two down.)
        Bytes guest = level;
        reinterpret_cast<TextureRef *>(guest.data() + (reinterpret_cast<const std::uint8_t *>(&view.textures[surface->texture]) - level.data()))
            ->guestHalvings = 1 | 2 << 4;
        {
            LevelHeader header;
            std::memcpy(&header, guest.data(), sizeof(header));
            header.crc32 = crc32(guest.data() + sizeof(header), static_cast<std::uint32_t>(guest.size() - sizeof(header)));
            std::memcpy(guest.data(), &header, sizeof(header));
        }
        check(hlds::guestTextures(guest) && guest.size() == size, "a guest's level is made, no longer");
        LevelView after;
        check(after.open(guest.data(), static_cast<std::uint32_t>(guest.size())) == LevelError::Ok,
              "and opens, its checksum right");
        if (after.textures == nullptr)
            return;
        const TextureRef &ref = after.textures[surface->texture];
        check(ref.width == host.width / 2 && ref.height == host.height / 4 && ref.guestHalvings == 0 &&
                  (ref.flags & kTextureStreamed) == 0,
              "the texture is its smaller size, and not streamed");
        const std::vector<std::uint32_t> now = coordsOf(after, after.surfaces[index]);
        bool halved = now.size() == before.size();
        for (std::size_t i = 0; halved && i < now.size(); ++i)
        {
            const auto s = static_cast<std::int16_t>(before[i] & 0xFFFF), t = static_cast<std::int16_t>(before[i] >> 16);
            halved = static_cast<std::int16_t>(now[i] & 0xFFFF) == s >> 1 &&
                     static_cast<std::int16_t>(now[i] >> 16) == t >> 2;
        }
        check(halved, "its surface's coordinates go with it (negative ones too)");
    }

    /// What goes with each weapon.
    void testBundles()
    {
        check(bundlesOf("shell") == (1u << kWeaponGlock | 1u << kWeaponMp5 | 1u << kWeaponEagle | 1u << kWeaponAp9),
              "a casing goes with four guns (Opposing Force's Desert Eagle and They Hunger's AP9 too)");
        {
            const GameId was = activeGame;
            activeGame = kGameHunger;
            check(bundlesOf("v_tnt") == 1u << kWeaponGrenade && bundlesOf("v_tfac") == 1u << kWeaponHornetgun &&
                      bundlesOf("v_hgun") == 0 && bundlesOf("v_shovel") == 1u << kWeaponShovel,
                  "in They Hunger the TNT and the chaingun are the hand grenade's and the hornetgun's");
            activeGame = was;
        }
        check(bundlesOf("saw_link") == 1u << kWeaponM249 && bundlesOf("v_penguin") == 1u << kWeaponPenguin,
              "Opposing Force's weapons have bits of their own, past 16");
        check(bundlesOf("crossbow_bolt") == 1u << kWeaponCrossbow, "a bolt with the crossbow");
        check(bundlesOf("v_rpg") == 1u << kWeaponRpg && bundlesOf("rpgrocket") == 1u << kWeaponRpg, "a rocket with the RPG");
        check(bundlesOf("v_satchel_radio") == 1u << kWeaponSatchel, "the radio with the satchels");
        check(bundlesOf("hgrunt") == 0, "what is no weapon's, with none");
        check(heldWeaponOf("p_rpg") == kWeaponRpg && heldWeaponOf("p_egon") == kWeaponEgon && heldWeaponOf("v_rpg") == -1,
              "what is held knows whose it is");
        for (const std::uint8_t aim : kAimOf)
            check(aim < kHoldsOnDs, "every weapon has a pose to hold it in, on a DS too");
        for (const std::uint8_t hold : kHoldOf)
            check(hold < kHoldCount, "... and its own");
        check(holdOnDs("ref_aim_mp5") && holdOnDs("ref_shoot_crowbar") && !holdOnDs("crouch_aim_mp5") &&
                  !holdOnDs("ref_aim_bow") && !holdOnDs("ref_shoot_mp5"),
              "a DS has the ways of standing with a gun, and the crowbar's swing");
        for (const WeaponBundle &bundle : kWeaponBundles)
        {
            int count = 0;
            for (const char *name : bundle.models)
                count += name != nullptr ? 1 : 0;
            check(count <= kLazyResident, "a bundle fits among those in memory at once");
        }
    }

    /// The sizes a guest has: within the budget, the largest gone first.
    void testGuestPlan()
    {
        hlds::BspFile bsp;
        hlds::TexturePlan plan;
        const auto add = [&](const char *name, int width, int height)
        {
            hlds::BspTexture texture;
            texture.name = name;
            bsp.textures.push_back(texture);
            plan.sizes.push_back({static_cast<std::uint16_t>(width), static_cast<std::uint16_t>(height)});
        };
        add("wall", 128, 128);   // 16384
        add("small", 32, 32);    // 1024
        add("+0lamp", 64, 64);   // 4096
        add("+1lamp", 64, 64);   // 4096
        add("!water", 128, 128); // 16384, left alone
        add("gone", 0, 0);
        hlds::TexturePlan same = hlds::guestTexturePlan(bsp, plan, 64 * 1024);
        check(same.fits && same.shrunk == 0 && same.texels == 41984, "what fits is left as it is");

        hlds::TexturePlan guest = hlds::guestTexturePlan(bsp, plan, 30000);
        check(guest.fits && guest.texels <= 30000 && guest.shrunk != 0, "too much: made to fit");
        check(guest.sizes[0].width * guest.sizes[0].height < 128 * 128, "the largest first");
        check(guest.sizes[4].width == 128 && guest.sizes[4].height == 128, "liquid as it was");
        check(guest.sizes[5].width == 0, "what is not wanted is not made");

        guest = hlds::guestTexturePlan(bsp, plan, 22000);
        check(guest.sizes[2].width == guest.sizes[3].width && guest.sizes[2].height == guest.sizes[3].height,
              "a cycle's pictures alike");
        check(guest.sizes[2].width < 64 || guest.sizes[2].height < 64, "and made smaller together");

        guest = hlds::guestTexturePlan(bsp, plan, 1000);
        check(!guest.fits, "no room even at the smallest: said");
        for (const hlds::TextureSize &size : guest.sizes)
            check(size.width == 0 || (size.width >= hlds::kMinTextureSide && size.height >= hlds::kMinTextureSide),
                  "never below the smallest side");
    }

    void testBoxRoom()
    {
        const fs::path root = fs::temp_directory_path() / "hlds_test_pack";
        fs::remove_all(root);
        fs::create_directories(root / "valve" / "maps");
        fs::create_directories(root / "card");
        std::string error;
        hlds::writeFileAtomic(root / "valve" / "maps" / "boxroom.bsp", buildBoxRoom(), error);

        hlds::ConvertOptions options;
        options.gameDir = root / "valve";
        options.cardRoot = root / "card";
        options.stageRoot = root / "elsewhere";
        options.textures = false;
        hlds::Converter converter(options);
        check(converter.cookMaps({"boxroom"}, nullptr, nullptr, nullptr, error) == 0, "the box room cooks");
        const fs::path stage = hlds::Converter::dataDir(root / "elsewhere");
        const fs::path card = hlds::Converter::dataDir(root / "card");
        testGuestTextures(stage / "maps" / "boxroom.hlm");
        check(converter.stageDir() == stage && fs::exists(stage / "maps" / "boxroom.hlm"),
              "the stage is where it was said to be");
        check(!fs::exists(card / "tex") && !fs::exists(card / "mdl") && !fs::exists(card / "snd"),
              "no loose files on the card");

        // Things for its archive to hold: its texture, as if cooked, and a
        // file nothing names.
        LevelView view;
        Bytes level;
        hlds::readFile(stage / "maps" / "boxroom.hlm", level, error);
        view.open(level.data(), static_cast<std::uint32_t>(level.size()));
        check(view.textureCount == 1, "the box room has its one texture");
        char name[40];
        textureFileName(view.textures[0].name, view.textures[0].width, view.textures[0].height, false, name);
        hlds::writeFileAtomic(stage / "tex" / name, Bytes(3000, 7), error);
        hlds::writeFileAtomic(stage / "tex" / "unused_16x16.htx", Bytes(64, 1), error);

        int packed = 0;
        check(converter.packAll([&](const hlds::MapResult &r) { packed += r.ok ? 1 : 0; }, error) == 0 &&
                  packed == 1,
              "the card is packed again from the stage alone");
        checkArchive(stage, card, "boxroom", true);
        Bytes archive;
        std::vector<hlds::NpacMember> members;
        hlds::readFile(card / "maps" / "boxroom.npac", archive, error);
        hlds::readNpac(archive, members, error);
        bool texture = false, unused = false;
        for (const hlds::NpacMember &m : members)
        {
            texture = texture || (m.path == std::string("tex/") + name && m.method == hlds::kNpacStored);
            unused = unused || m.path == "tex/unused_16x16.htx";
        }
        check(texture && !unused, "with the texture the level names, not compressed though it would shrink, and not the one it does not");

        options.compress = false;
        hlds::Converter plain(options);
        check(plain.packAll(nullptr, error) == 0, "and packed without compression");
        checkArchive(stage, card, "boxroom", false);

        // A staged level that is damaged is not packed.
        level[level.size() / 2] ^= 0xFF;
        hlds::writeFileAtomic(stage / "maps" / "boxroom.hlm", level, error);
        check(plain.packAll(nullptr, error) != 0, "a damaged level in the stage is refused");
        fs::remove_all(root);
    }

    /// One of the game's own maps, where the game is at hand: models,
    /// sounds, and a level in more than two pieces.

    /// Every streamed texture's record, in the level the map's archive holds,
    /// says the colours of the palette that archive holds for it (the
    /// console gives it that much palette memory). How many were checked.
    int checkPaletteColours(const fs::path &card, const std::string &map)
    {
        Bytes archive, level;
        std::string error;
        std::vector<hlds::NpacMember> members;
        if (!hlds::readFile(card / "maps" / (map + ".npac"), archive, error) || !hlds::readNpac(archive, members, error))
        {
            check(false, ("the archive of " + map + " reads").c_str());
            return 0;
        }
        std::map<std::string, const hlds::NpacMember *> byPath;
        for (const hlds::NpacMember &m : members)
        {
            byPath[m.path] = &m;
            if (m.path == "level." + std::to_string(&m - members.data()))
                level.insert(level.end(), m.data.begin(), m.data.end());
        }
        LevelView view;
        if (view.open(level.data(), static_cast<std::uint32_t>(level.size())) != LevelError::Ok)
        {
            check(false, ("the level in the archive of " + map + " opens").c_str());
            return 0;
        }
        int checked = 0, wrong = 0;
        for (std::uint32_t i = 0; i < view.textureCount; ++i)
        {
            const TextureRef &ref = view.textures[i];
            if ((ref.flags & kTextureStreamed) == 0)
                continue;
            char name[40];
            textureFileName(ref.name, ref.width, ref.height, false, name);
            const auto found = byPath.find(std::string("tex/") + name);
            TextureHeader header{};
            const bool read = found != byPath.end() && found->second->data.size() >= sizeof(header);
            if (read)
                std::memcpy(&header, found->second->data.data(), sizeof(header));
            // (One with a DSi's finer copy has room for the larger palette of the two.)
            std::uint16_t want = header.paletteColours;
            if (read && (ref.flags & kTextureDsiFiner) != 0)
            {
                char finer[40];
                textureFileName(ref.name, ref.width << finerShiftS(ref.flags), ref.height << finerShiftT(ref.flags),
                                false, finer);
                const auto other = byPath.find(std::string("tex/") + finer);
                TextureHeader finerHeader{};
                if (other != byPath.end() && other->second->data.size() >= sizeof(finerHeader))
                    std::memcpy(&finerHeader, other->second->data.data(), sizeof(finerHeader));
                want = std::max(want, finerHeader.paletteColours);
            }
            if (!read || !textureHeaderValid(header, static_cast<std::uint32_t>(found->second->data.size())) ||
                want != ref.paletteColours || ref.paletteColours < 1 || ref.paletteColours > 512)
            {
                if (++wrong <= 3)
                    std::printf("  %s texture %u (%s): the record says %u colours, the archive's file %u\n",
                                map.c_str(), i, name, ref.paletteColours, read ? header.paletteColours : 0u);
            }
            ++checked;
        }
        check(wrong == 0, ("every streamed texture of " + map + " says its palette's colours as packed").c_str());
        return checked;
    }

    /// Cooked with textures (the encoder the converter uses): the palette
    /// sizes the records say are the files'.
    void testPaletteColours()
    {
        const fs::path exe = hlds::findPtexconv({});
        check(!exe.empty(), "the texture encoder is there to cook with");
        if (exe.empty())
            return;
        {
            const fs::path root = fs::temp_directory_path() / "hlds_test_pack_colours";
            fs::remove_all(root);
            fs::create_directories(root / "valve" / "maps");
            std::string error;
            hlds::writeFileAtomic(root / "valve" / "maps" / "boxroom.bsp", buildBoxRoom(), error);
            hlds::ConvertOptions options;
            options.gameDir = root / "valve";
            options.cardRoot = root / "card";
            hlds::Converter converter(options);
            check(converter.cookMaps({"boxroom"}, nullptr, nullptr, nullptr, error) == 0,
                  "the box room cooks with its textures");
            check(checkPaletteColours(hlds::Converter::dataDir(root / "card"), "boxroom") > 0,
                  "... and it has streamed textures to check");
            // Another map made the shared file again since, with another
            // palette: packed again, the record follows what is packed.
            const fs::path tex = hlds::Converter::dataDir(root / "card-stage") / "tex";
            for (const auto &entry : fs::directory_iterator(tex))
            {
                Bytes file;
                TextureHeader header{};
                if (!hlds::readFile(entry.path(), file, error) || file.size() < sizeof(header))
                    continue;
                hlds::CookedTexture cooked;
                if (!hlds::unpackTexture(file, cooked, header) || header.paletteColours < 4)
                    continue;
                cooked.palette.resize(cooked.palette.size() / 2); // half the colours
                hlds::writeFileAtomic(entry.path(), hlds::packTexture(cooked, header.flags, header.sourceHash), error);
            }
            int packed = 0;
            check(converter.packAll([&](const hlds::MapResult &r) { packed += r.ok ? 1 : 0; }, error) == 0 && packed == 1,
                  "packed again from a stage whose textures changed since");
            check(checkPaletteColours(hlds::Converter::dataDir(root / "card"), "boxroom") > 0,
                  "... the records say the palettes now packed");
            fs::remove_all(root);
        }
        const char *valve = std::getenv("HLDS_VALVE_DIR");
        if (valve == nullptr || *valve == '\0')
            return;
        // The game's own: c1a0, or every map with HLDS_ALL_MAPS=1 (they
        // take a long while to cook with their textures).
        std::vector<std::string> maps{"c1a0"};
        const char *all = std::getenv("HLDS_ALL_MAPS");
        if (all != nullptr && std::string(all) == "1")
        {
            maps.clear();
            for (const auto &entry : fs::directory_iterator(fs::path(valve) / "maps"))
                if (entry.path().extension() == ".bsp")
                    maps.push_back(entry.path().stem().string());
            std::sort(maps.begin(), maps.end());
        }
        const fs::path root = fs::temp_directory_path() / "hlds_test_pack_colours_real";
        fs::remove_all(root);
        hlds::ConvertOptions options;
        options.gameDir = valve;
        options.cardRoot = root / "card";
        hlds::Converter converter(options);
        std::string error;
        int cooked = 0, checked = 0;
        converter.cookMaps(maps, nullptr, [&](const hlds::MapResult &r) { cooked += r.ok ? 1 : 0; }, nullptr, error);
        for (const std::string &map : maps)
            if (fs::exists(hlds::Converter::dataDir(root / "card") / "maps" / (map + ".npac")))
                checked += checkPaletteColours(hlds::Converter::dataDir(root / "card"), map);
        std::printf("test_pack: %d of %zu maps cooked with their textures, %d streamed textures checked\n", cooked,
                    maps.size(), checked);
        check(cooked > 0 && checked > 0, "the game's maps cook with their textures, and are checked");
        fs::remove_all(root);
    }

    void testRealMap()
    {
        const char *valve = std::getenv("HLDS_VALVE_DIR");
        if (valve == nullptr || *valve == '\0')
        {
            std::printf("test_pack: HLDS_VALVE_DIR not set, the game's own map was not packed\n");
            return;
        }
        check(fs::exists(fs::path(valve) / "maps" / "c1a0.bsp"), "the game's own map is there to be packed");
        if (!fs::exists(fs::path(valve) / "maps" / "c1a0.bsp"))
            return;
        const fs::path root = fs::temp_directory_path() / "hlds_test_pack_real";
        fs::remove_all(root);
        fs::create_directories(root / "card");
        hlds::ConvertOptions options;
        options.gameDir = valve;
        options.cardRoot = root / "card";
        options.textures = false;
        hlds::Converter converter(options);
        std::string error;
        hlds::MapResult result;
        check(converter.cookMaps({"c1a0"}, nullptr, [&](const hlds::MapResult &r) { result = r; }, nullptr,
                                 error) == 0,
              "c1a0 cooks and packs");
        check(result.archiveMembers > 50 && result.archiveKb < result.archiveRawKb * 9 / 10,
              "its archive is smaller than what is in it");
        checkArchive(hlds::Converter::dataDir(root / "card-stage"), hlds::Converter::dataDir(root / "card"),
                     "c1a0", true);
        check(result.pakCut == -1 && !fs::exists(hlds::Converter::dataDir(root / "card-stage") / "maps" / "c1a0.pakcut"),
              "without the option, no Expansion Pak's cut");
        fs::remove_all(root);
    }

    /// The option for a DS with an Expansion Pak (ConvertOptions::pakTier):
    /// a map a DS pages (c1a2) gets a cut of its own, the DS's or less.
    void testPakTier()
    {
        const char *valve = std::getenv("HLDS_VALVE_DIR");
        if (valve == nullptr || *valve == '\0' || !fs::exists(fs::path(valve) / "maps" / "c1a2.bsp"))
        {
            std::printf("test_pack: HLDS_VALVE_DIR not set, no Expansion Pak's cut was made\n");
            return;
        }
        const fs::path root = fs::temp_directory_path() / "hlds_test_pack_pak";
        fs::remove_all(root);
        fs::create_directories(root / "card");
        hlds::ConvertOptions options;
        options.gameDir = valve;
        options.cardRoot = root / "card";
        options.textures = false;
        options.pakTier = true;
        hlds::Converter converter(options);
        std::string error;
        hlds::MapResult result;
        check(converter.cookMaps({"c1a2"}, nullptr, [&](const hlds::MapResult &r) { result = r; }, nullptr,
                                 error) == 0,
              "c1a2 cooks and packs for a DS with a Pak too");
        check(result.dsCut != 0 && result.pakCut >= 0 && (result.pakCut & ~result.dsCut) == 0,
              "a map a DS cuts has a Pak's cut, the DS's or less");
        check(result.pakSpareKb >= 0, "... and with a Pak it fits");
        const fs::path card = hlds::Converter::dataDir(root / "card");
        check(fs::exists(hlds::Converter::dataDir(root / "card-stage") / "maps" / "c1a2.pakcut"),
              "the Pak's cut is staged beside the DS's");
        checkArchive(hlds::Converter::dataDir(root / "card-stage"), card, "c1a2", true);
        std::printf("test_pack: c1a2 cut for a DS %d, for a DS with a Pak %d (%ld KB for sounds)\n", result.dsCut,
                    result.pakCut, result.pakSpareKb);
        fs::remove_all(root);
    }

    /// Decay's smallest pictures have fewer colours, and are then the map's
    /// own -- but not those of what the common archive shares: another
    /// player's weapon, or a bolt in flight, was drawn white.
    void testSharedPictures()
    {
        const char *valve = std::getenv("HLDS_VALVE_DIR");
        const fs::path decay = valve != nullptr && *valve != '\0' ? fs::path(valve).parent_path() / "decay" : fs::path();
        if (decay.empty() || !fs::exists(decay / "maps" / "dy_outro.bsp"))
        {
            std::printf("test_pack: no Decay beside HLDS_VALVE_DIR, its shared weapons were not packed\n");
            return;
        }
        const fs::path root = fs::temp_directory_path() / "hlds_test_pack_shared";
        fs::remove_all(root);
        fs::create_directories(root / "card");
        hlds::ConvertOptions options;
        options.gameDir = decay;
        options.cardRoot = root / "card";
        hlds::Converter converter(options);
        if (const std::string problem = converter.preflight(); !problem.empty())
        {
            std::printf("test_pack: Decay's shared weapons were not packed: %s\n", problem.c_str());
            return;
        }
        std::string error;
        check(converter.cookMaps({"dy_outro"}, nullptr, nullptr, nullptr, error) == 0, "dy_outro cooks");
        std::vector<std::uint8_t> bytes;
        std::vector<hlds::NpacMember> common;
        check(hlds::readFile(hlds::Converter::dataDir(root / "card") / "decay" / "common.npac", bytes, error) &&
                  hlds::readNpac(bytes, common, error),
              "Decay's common archive reads");
        int shapes = 0, pictures = 0;
        for (const hlds::NpacMember &m : common)
        {
            ModelHeader header;
            if (m.path.rfind("wpn/", 0) != 0 || m.path.find(".hmd") == std::string::npos || m.data.size() < sizeof(header))
                continue;
            std::memcpy(&header, m.data.data(), sizeof(header));
            if (header.atlasWidth == 0)
                continue;
            ++shapes;
            const std::string name = m.path.substr(4, m.path.find('.', 4) - 4);
            ModelView model;
            if (!model.open(m.data.data(), static_cast<std::uint32_t>(m.data.size())))
                continue;
            // (As the console names it: ModelCache::skinPath.)
            const std::string skin = "wpn/" + modelSkinFile(name.c_str(), header.atlasWidth, header.atlasHeight,
                                                            (header.flags & kModelSkinHalved) != 0, model.skinTag());
            for (const hlds::NpacMember &other : common)
                pictures += other.path == skin ? 1 : 0;
        }
        std::printf("test_pack: Decay shares %d weapons' models, %d with their picture\n", shapes, pictures);
        check(shapes > 20 && pictures == shapes, "every shared weapon has its picture beside it");
        fs::remove_all(root);
    }

    /// c3a2d has some fifty models: at 512 colours each, its textures had no
    /// palette room even at their smallest. Its skins give up colours instead.
    void testCrowdedMap()
    {
        const char *valve = std::getenv("HLDS_VALVE_DIR");
        if (valve == nullptr || *valve == '\0' || !fs::exists(fs::path(valve) / "maps" / "c3a2d.bsp"))
        {
            std::printf("test_pack: HLDS_VALVE_DIR not set, the crowded map was not planned\n");
            return;
        }
        const fs::path root = fs::temp_directory_path() / "hlds_test_pack_crowded";
        fs::remove_all(root);
        fs::create_directories(root / "card");
        hlds::ConvertOptions options;
        options.gameDir = valve;
        options.cardRoot = root / "card";
        options.textures = false;
        hlds::Converter converter(options);
        std::string error;
        hlds::MapResult result;
        check(converter.cookMaps({"c3a2d"}, nullptr, [&](const hlds::MapResult &r) { result = r; }, nullptr,
                                 error) == 0,
              "c3a2d cooks and packs");
        bool fits = true, fewer = false;
        for (const std::string &warning : result.warnings)
        {
            fits = fits && warning.find("do not fit") == std::string::npos;
            fewer = fewer || warning.find("skins have") != std::string::npos;
        }
        check(fits && fewer, "its textures fit, its models' skins having fewer colours");
        // Its models whole and its level fill a DS's heap: a DS has lighter
        // ones, a DSi the full ones beside them.
        int twins = 0;
        std::error_code ec;
        for (const auto &entry : fs::directory_iterator(hlds::Converter::dataDir(root / "card-stage") / "mdl" / "c3a2d", ec))
        {
            const std::string name = entry.path().filename().string();
            twins += name.size() > 8 && name.compare(name.size() - 8, 8, ".dsi.hmd") == 0 ? 1 : 0;
        }
        check(result.dsNeedBeforeSounds != 0 && result.dsLeanStep > 0 && twins > 20,
              "a DS's room is reckoned, its models made lighter, a DSi's kept beside them");
        check(result.dsCut != 0 && result.dsSpareKb >= 0, "and parts of its level read from the card: it fits");
        checkArchive(hlds::Converter::dataDir(root / "card-stage"), hlds::Converter::dataDir(root / "card"), "c3a2d",
                     true);
        fs::remove_all(root);
    }

    /// of1a1's models' skins come to more than their share: halved, the
    /// casings' and the rockets' first, and none left without one -- the
    /// allied grunts and the G-Man (two dozen textures each, which fit no
    /// atlas under 128 by 128) came out with no skin at all.
    void testSkinsKept()
    {
        const char *valve = std::getenv("HLDS_VALVE_DIR");
        const fs::path gearbox = valve != nullptr && *valve != '\0' ? fs::path(valve) / ".." / "gearbox" : fs::path();
        if (gearbox.empty() || !fs::exists(gearbox / "maps" / "of1a1.bsp"))
        {
            std::printf("test_pack: HLDS_VALVE_DIR not set or no gearbox beside it, of1a1's skins not checked\n");
            return;
        }
        const fs::path root = fs::temp_directory_path() / "hlds_test_pack_skins";
        fs::remove_all(root);
        fs::create_directories(root / "card");
        hlds::ConvertOptions options;
        options.gameDir = gearbox;
        options.baseDir = valve;
        options.cardRoot = root / "card";
        options.textures = false;
        hlds::Converter converter(options);
        std::string error;
        hlds::MapResult result;
        check(converter.cookMaps({"of1a1"}, nullptr, [&](const hlds::MapResult &r) { result = r; }, nullptr,
                                 error) == 0,
              "of1a1 cooks and packs");
        std::map<std::string, int> skins;
        std::set<std::string> ownModels; // (of1a1's own, not the common archive's)
        std::error_code ec;
        for (const auto &entry : fs::recursive_directory_iterator(root / "card-stage", ec))
        {
            const std::string name = entry.path().filename().string();
            if (name.size() < 5 || name.compare(name.size() - 4, 4, ".hmd") != 0 ||
                name.find(".dsi.") != std::string::npos)
                continue;
            std::vector<std::uint8_t> bytes;
            std::string why;
            if (!hlds::readFile(entry.path(), bytes, why) || bytes.size() < sizeof(hldata::ModelHeader))
                continue;
            hldata::ModelHeader header;
            std::memcpy(&header, bytes.data(), sizeof(header));
            skins[name.substr(0, name.size() - 4)] = header.atlasWidth * header.atlasHeight;
            if (entry.path().parent_path().filename() == "of1a1")
                ownModels.insert(name.substr(0, name.size() - 4));
        }
        const auto skinOf = [&](const char *name) { return skins.count(name) != 0 ? skins[name] : -1; };
        check(skinOf("hgrunt_opfor") > 0 && skinOf("gman") > 0 && skinOf("cleansuit_scientist") > 0,
              "the grunts, the G-Man and the clean-suit scientist have their skins");
        // (of1a1 has no gun yet -- the pipe wrench is its only weapon -- so
        // its casings, if any, are the guns', loaded with the first one.)
        check(skinOf("shell") <= skinOf("hgrunt_opfor"), "a casing's skin is no larger than a grunt's");
        check(ownModels.count("v_pipe_wrench") != 0 && ownModels.count("v_desert_eagle") == 0,
              "of1a1 holds the pipe wrench, found there, and not the Desert Eagle, found in of1a2");
        check(result.modelTexelKb <= hlds::kMapSkinTexels / 1024 + 64, "the skins keep near their share");
        fs::remove_all(root);
    }
} // namespace

namespace
{
    /// c2a5g's paper screen of the field the mortars fall on: 128 on a side
    /// on a DS, whatever else its view wants, and a copy twice as fine
    /// beside it on the card, which a DSi takes in its place
    /// (useFinerTextures), its surfaces' coordinates doubled.
    void testFinerTexture()
    {
        const char *valve = std::getenv("HLDS_VALVE_DIR");
        const fs::path exe = hlds::findPtexconv({});
        if (valve == nullptr || *valve == '\0' || exe.empty() || !fs::exists(fs::path(valve) / "maps" / "c2a5g.bsp"))
        {
            std::printf("test_pack: HLDS_VALVE_DIR or the encoder not there, no finer texture was cooked\n");
            return;
        }
        const fs::path root = fs::temp_directory_path() / "hlds_test_pack_finer";
        fs::remove_all(root);
        fs::create_directories(root / "card");
        hlds::ConvertOptions options;
        options.gameDir = valve;
        options.cardRoot = root / "card";
        hlds::Converter converter(options);
        std::string error;
        check(converter.cookMaps({"c2a5g"}, nullptr, nullptr, nullptr, error) == 0, "c2a5g cooks with its textures");
        Bytes archive, level;
        std::vector<hlds::NpacMember> members;
        const fs::path card = hlds::Converter::dataDir(root / "card");
        if (!hlds::readFile(card / "maps" / "c2a5g.npac", archive, error) || !hlds::readNpac(archive, members, error))
        {
            check(false, "c2a5g's archive reads");
            fs::remove_all(root);
            return;
        }
        std::map<std::string, const hlds::NpacMember *> byPath;
        for (const hlds::NpacMember &m : members)
        {
            byPath[m.path] = &m;
            if (m.path == "level." + std::to_string(&m - members.data()))
                level.insert(level.end(), m.data.begin(), m.data.end());
        }
        LevelView view;
        check(view.open(level.data(), static_cast<std::uint32_t>(level.size())) == LevelError::Ok, "its level opens");
        int screen = -1, finerCount = 0;
        for (std::uint32_t i = 0; i < view.textureCount; ++i)
        {
            finerCount += (view.textures[i].flags & kTextureDsiFiner) != 0 ? 1 : 0;
            if (std::strcmp(view.textures[i].name, "c2a5g_map") == 0 && (view.textures[i].flags & kTextureA3I5) == 0)
                screen = static_cast<int>(i);
        }
        check(screen >= 0, "the map's paper screen is in it");
        if (screen < 0)
        {
            fs::remove_all(root);
            return;
        }
        const TextureRef ref = view.textures[screen];
        std::printf("test_pack: c2a5g_map %ux%u, flags %#x; %d finer\n", ref.width, ref.height,
                    static_cast<unsigned>(ref.flags), finerCount);
        check(ref.width == 128 && ref.height == 128, "... at 128 on a side for a DS");
        check((ref.flags & kTextureDsiFiner) != 0 && finerCount == 1, "... and it alone finer on a DSi");
        check((ref.flags & (kTextureDsiFinerKeepS | kTextureDsiFinerKeepT)) == 0, "... on both sides");
        char name[40];
        textureFileName(ref.name, 256, 256, false, name);
        const auto finer = byPath.find(std::string("tex/") + name);
        TextureHeader header{};
        if (finer != byPath.end() && finer->second->data.size() >= sizeof(header))
            std::memcpy(&header, finer->second->data.data(), sizeof(header));
        check(finer != byPath.end() &&
                  textureHeaderValid(header, static_cast<std::uint32_t>(finer->second->data.size())) &&
                  header.width == 256 && header.height == 256,
              "its finer copy, 256 on a side, is in the archive");
        check(checkPaletteColours(card, "c2a5g") > 0, "every streamed texture's palette room is as packed");

        // A DSi's: the texture that size, its surfaces' coordinates doubled, no other's.
        std::vector<std::uint32_t> before(view.gxStream, view.gxStream + view.gxWordCount);
        hldata::useFinerTextures(view, const_cast<TextureRef *>(view.textures), const_cast<std::uint32_t *>(view.gxStream));
        const TextureRef &now = view.textures[screen];
        check(now.width == 256 && now.height == 256 && (now.flags & kTextureDsiFiner) == 0,
              "a DSi has it at 256, as a texture as any other");
        int doubled = 0, wrong = 0;
        std::vector<char> ours(view.gxWordCount, 0);
        for (std::uint32_t i = 0; i < view.surfaceCount; ++i)
        {
            const Surface &surface = view.surfaces[i];
            if (surface.texture != static_cast<std::uint16_t>(screen))
                continue;
            hldata::eachTexCoordWord(view.gxStream, surface, [&](std::uint32_t word)
                                     {
                                         ours[word] = 1;
                                         const auto s0 = static_cast<std::int16_t>(before[word] & 0xFFFF);
                                         const auto t0 = static_cast<std::int16_t>(before[word] >> 16);
                                         const auto s1 = static_cast<std::int16_t>(view.gxStream[word] & 0xFFFF);
                                         const auto t1 = static_cast<std::int16_t>(view.gxStream[word] >> 16);
                                         ++doubled;
                                         wrong += s1 == s0 * 2 && t1 == t0 * 2 ? 0 : 1;
                                     });
        }
        int otherChanged = 0;
        for (std::uint32_t w = 0; w < view.gxWordCount; ++w)
            otherChanged += !ours[w] && before[w] != view.gxStream[w] ? 1 : 0;
        std::printf("test_pack: %d of its coordinates doubled, %d wrong, %d other words changed\n", doubled, wrong,
                    otherChanged);
        check(doubled > 0 && wrong == 0 && otherChanged == 0, "its coordinates doubled, nothing else changed");

        // The light a DSi lays over its surfaces: packed with the
        // coordinates doubled over it alone (the stage's are a DS's).
        Bytes staged;
        const auto packed = byPath.find(hldata::kDsiGxMember);
        if (packed != byPath.end() &&
            hlds::readFile(hlds::Converter::dataDir(root / "card-stage") / "maps" / "c2a5g.dsigx", staged, error) &&
            staged.size() == packed->second->data.size() && staged.size() >= sizeof(DsiGxHeader))
        {
            DsiGxHeader fineHeader;
            std::memcpy(&fineHeader, staged.data(), sizeof(fineHeader));
            const std::size_t at = sizeof(fineHeader) + fineHeader.count * sizeof(DsiGxSurface);
            std::vector<DsiGxSurface> table(fineHeader.count);
            std::memcpy(table.data(), staged.data() + sizeof(fineHeader), fineHeader.count * sizeof(DsiGxSurface));
            std::vector<std::uint32_t> was((staged.size() - at) / 4), is(was.size());
            std::memcpy(was.data(), staged.data() + at, was.size() * 4);
            std::memcpy(is.data(), packed->second->data.data() + at, is.size() * 4);
            int over = 0, overWrong = 0;
            std::vector<char> mine(was.size(), 0);
            for (const DsiGxSurface &entry : table)
            {
                if (view.surfaces[entry.surface].texture != static_cast<std::uint16_t>(screen))
                    continue;
                hldata::eachTexCoordWord(was.data(), entry.ofs, entry.words, [&](std::uint32_t word)
                                         {
                                             mine[word] = 1;
                                             ++over;
                                             overWrong += is[word] == hldata::texCoordDoubled(was[word]) ? 0 : 1;
                                         });
            }
            for (std::size_t w = 0; w < was.size(); ++w)
                overWrong += !mine[w] && was[w] != is[w] ? 1 : 0;
            std::printf("test_pack: the light over it, %d coordinates doubled, %d wrong\n", over, overWrong);
            check(overWrong == 0, "the light a DSi lays over it has its coordinates doubled, nothing else");
        }
        fs::remove_all(root);
    }
} // namespace

namespace
{
    /// A DSi's finer copy on one side only (kTextureDsiFinerKeepT): that
    /// side's coordinates and size kept, the other's doubled; one finer on
    /// both, as a level before 143 has it, doubled on both.
    void testFinerOneSide()
    {
        // Two surfaces of one triangle each: TEXCOORD (0x22) and VTX_16
        // (0x23, two words), three times; texture 0 wider only, 1 both.
        auto run = [](std::vector<std::uint32_t> &gx, std::int16_t s, std::int16_t t)
        {
            for (int v = 0; v < 3; ++v)
            {
                gx.push_back(0x2322u);
                gx.push_back(static_cast<std::uint16_t>(s + v) | static_cast<std::uint32_t>(static_cast<std::uint16_t>(t - v)) << 16);
                gx.push_back(0);
                gx.push_back(0);
            }
        };
        std::vector<std::uint32_t> gx;
        run(gx, 100, -200);
        run(gx, -300, 400);
        std::vector<Surface> surfaces(2, Surface{});
        surfaces[0].gxOfs = 0;
        surfaces[0].gxWords = 12;
        surfaces[0].texture = 0;
        surfaces[1].gxOfs = 12;
        surfaces[1].gxWords = 12;
        surfaces[1].texture = 1;
        std::vector<TextureRef> textures(2, TextureRef{});
        textures[0].width = 128;
        textures[0].height = 64;
        textures[0].flags = kTextureStreamed | kTextureDsiFiner | kTextureDsiFinerKeepT;
        textures[1].width = textures[1].height = 64;
        textures[1].flags = kTextureStreamed | kTextureDsiFiner;
        LevelView view;
        view.surfaces = surfaces.data();
        view.surfaceCount = 2;
        view.textures = textures.data();
        view.textureCount = 2;
        view.gxStream = gx.data();
        view.gxWordCount = static_cast<std::uint32_t>(gx.size());
        const std::vector<std::uint32_t> before = gx;
        hldata::useFinerTextures(view, textures.data(), gx.data());
        check(textures[0].width == 256 && textures[0].height == 64 && textures[0].flags == kTextureStreamed,
              "finer on one side: that side doubled, the other kept, a texture as any other");
        check(textures[1].width == 128 && textures[1].height == 128 && textures[1].flags == kTextureStreamed,
              "finer on both: both doubled");
        int wrong = 0;
        for (std::uint32_t w = 0; w < gx.size(); ++w)
        {
            const bool coord = w % 4 == 1;
            const auto s0 = static_cast<std::int16_t>(before[w] & 0xFFFF), t0 = static_cast<std::int16_t>(before[w] >> 16);
            const auto s1 = static_cast<std::int16_t>(gx[w] & 0xFFFF), t1 = static_cast<std::int16_t>(gx[w] >> 16);
            if (!coord)
                wrong += gx[w] == before[w] ? 0 : 1;
            else if (w < 12)
                wrong += s1 == s0 * 2 && t1 == t0 ? 0 : 1;
            else
                wrong += s1 == s0 * 2 && t1 == t0 * 2 ? 0 : 1;
        }
        check(wrong == 0, "each surface's coordinates doubled on the sides its texture is finer on, and nothing else");
        check(texCoordDoubled(0xFFFF0010u, kTextureDsiFiner | kTextureDsiFinerKeepS) == 0xFFFE0010u &&
                  texCoordDoubled(0xFFFF0010u) == 0xFFFE0020u,
              "a coordinate word doubled per side, negative ones too");
    }
} // namespace

int main()
{
    testPieces();
    testGuestPlan();
    testBundles();
    testBoxRoom();
    testRealMap();
    testPakTier();
    testSharedPictures();
    testCrowdedMap();
    testSkinsKept();
    testPaletteColours();
    testTextureVariants();
    testFinerTexture();
    testFinerOneSide();
    if (g_failures == 0)
        std::printf("test_pack: ok\n");
    return g_failures == 0 ? 0 : 1;
}
