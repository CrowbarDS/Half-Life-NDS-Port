// A card's maps added to, replaced and taken off (Converter::cookMaps's
// `drop`, removeMaps): what they share -- the common archive, the music, the
// manifest -- made again from the card's maps, whichever run (and stage)
// cooked them. On a game folder of box rooms: no game data needed.

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <set>
#include <string>

#include "HlLevelReader.hpp"
#include "HlManifest.hpp"
#include "HlModel.hpp"
#include "HlUi.hpp"
#include "TestBspBuilder.hpp"
#include "hlds/AtomicWrite.hpp"
#include "hlds/Converter.hpp"
#include "hlds/NpacWriter.hpp"
#include "hlds/Pack.hpp"

namespace fs = std::filesystem;
using namespace hldata;
using namespace hldstest;

namespace
{
    void write(const fs::path &path, const std::vector<std::uint8_t> &bytes)
    {
        std::string error;
        fs::create_directories(path.parent_path());
        hlds::writeFileAtomic(path, bytes, error);
    }

    std::vector<std::uint8_t> boxRoom(int track)
    {
        BoxRoom room;
        if (track != 0)
            room.worldKeys = "\"sounds\" \"" + std::to_string(track) + "\"\n";
        return buildBoxRoom(room);
    }

    hlds::ConvertOptions optionsFor(const fs::path &root, const char *card, const char *stage)
    {
        hlds::ConvertOptions options;
        options.gameDir = root / "valve";
        options.cardRoot = root / card;
        options.stageRoot = root / stage;
        options.textures = false;
        options.jobs = 1;
        fs::create_directories(options.cardRoot);
        return options;
    }

    int cook(const hlds::ConvertOptions &options, const std::vector<std::string> &maps,
             const std::vector<std::string> &drop = {})
    {
        hlds::Converter converter(options);
        std::string error;
        const int failed = converter.cookMaps(maps, nullptr, nullptr, nullptr, error, {}, drop);
        check(error.empty(), "the run writes its manifest");
        return failed;
    }

    Manifest manifestOf(const fs::path &card)
    {
        Manifest manifest;
        std::vector<std::uint8_t> bytes;
        std::string error;
        if (hlds::readFile(hlds::Converter::dataDir(card) / "manifest.bin", bytes, error))
            readManifest(bytes.data(), bytes.size(), manifest);
        return manifest;
    }

    std::vector<std::string> listed(const Manifest &manifest)
    {
        std::vector<std::string> names;
        for (const ManifestMap &map : manifest.maps)
            names.push_back(map.name);
        return names;
    }

    /// The common archive's members, by path, and their bytes.
    std::vector<std::pair<std::string, std::vector<std::uint8_t>>> commonOf(const fs::path &card)
    {
        std::vector<std::pair<std::string, std::vector<std::uint8_t>>> out;
        std::vector<std::uint8_t> bytes;
        std::vector<hlds::NpacMember> members;
        std::string error;
        if (hlds::readFile(hlds::Converter::dataDir(card) / "common.npac", bytes, error) &&
            hlds::readNpac(bytes, members, error))
        {
            for (hlds::NpacMember &member : members)
                out.emplace_back(member.path, std::move(member.data));
        }
        std::sort(out.begin(), out.end());
        return out;
    }

    /// The weapons a map's level leaves to the common archive.
    std::vector<std::string> lazyWeapons(const fs::path &card, const std::string &map)
    {
        std::vector<std::string> names;
        std::vector<std::uint8_t> level;
        std::size_t archiveBytes = 0;
        std::string error;
        LevelView view;
        if (!hlds::unpackLevel(hlds::Converter::dataDir(card) / "maps" / (map + ".npac"), level, archiveBytes, error) ||
            view.open(level.data(), static_cast<std::uint32_t>(level.size())) != LevelError::Ok)
            return names;
        for (std::uint32_t i = 0; i < view.modelRefCount; ++i)
        {
            if (modelRefLazy(view.modelRefs[i]))
                names.push_back(view.modelRefs[i].name);
        }
        return names;
    }

    bool there(const fs::path &card, const char *file)
    {
        return fs::exists(hlds::Converter::dataDir(card) / file);
    }
} // namespace

int main()
{
    const fs::path root = fs::temp_directory_path() / "hlds_test_cardmodes";
    fs::remove_all(root);
    write(root / "valve" / "maps" / "alpha.bsp", boxRoom(5));
    write(root / "valve" / "maps" / "beta.bsp", boxRoom(7));
    write(root / "valve" / "maps" / "gamma.bsp", boxRoom(0));

    // ---------------------------------------------------------- add, remove
    const hlds::ConvertOptions one = optionsFor(root, "card", "stage");
    check(cook(one, {"alpha"}) == 0, "alpha cooked");
    check(cook(one, {"beta"}) == 0, "beta cooked, the card's others kept");
    check(listed(manifestOf(root / "card")) == std::vector<std::string>{"alpha", "beta"}, "add: both listed");
    // (The game's music folder has no mp3s: the tracks the maps start put
    // on the card by hand, and one no map starts.)
    const fs::path data = hlds::Converter::dataDir(root / "card");
    for (const char *track : {"track01.hsd", "track05.hsd", "track07.hsd", "track09.hsd", "track99.hsd"})
        write(data / "music" / track, {1, 2, 3, 4});
    write(data / "air" / "alpha.hgs", {1});
    write(data / "air" / "alphabet.hgs", {1});
    {
        hlds::ConvertOptions bare;
        bare.cardRoot = one.cardRoot;
        bare.stageRoot = one.stageRoot;
        hlds::Converter converter(bare);
        check(converter.cardMaps() == std::vector<std::string>{"alpha", "beta"}, "the card's maps, by their archives");
        std::string error;
        check(converter.removeMaps({"Alpha", "../beta", "nothere"}, error) == 1,
              "remove, with no game folder: one map there, a path and an unknown name left alone");
    }
    check(!there(root / "card", "maps/alpha.npac") && there(root / "card", "maps/beta.npac"), "alpha's archive gone");
    check(!there(root / "card", "air/alpha.hgs") && there(root / "card", "air/alphabet.hgs"),
          "... and its streams, not another's whose name begins with its own");
    check(!fs::exists(hlds::Converter::dataDir(root / "stage") / "maps" / "alpha.hlm") &&
              fs::exists(hlds::Converter::dataDir(root / "stage") / "maps" / "beta.hlm"),
          "... and its level in the stage, so packing again does not bring it back");
    check(listed(manifestOf(root / "card")) == std::vector<std::string>{"beta"}, "the manifest lists what is left");
    check(there(root / "card", "music/track07.hsd") && there(root / "card", "music/track01.hsd"),
          "the music a map left starts stays, and the intro's");
    check(there(root / "card", "music/track99.hsd"), "... and the title's");
    check(!there(root / "card", "music/track05.hsd") && !there(root / "card", "music/track09.hsd"),
          "the music no map left starts goes");

    // ---------------------------------------------------------- replace
    {
        hlds::Converter look(one);
        std::vector<std::string> drop;
        for (const std::string &map : look.cardMaps())
        {
            if (map != "gamma")
                drop.push_back(map);
        }
        check(cook(one, {"gamma"}, drop) == 0, "gamma cooked in beta's place");
    }
    check(listed(manifestOf(root / "card")) == std::vector<std::string>{"gamma"}, "replace: the card has gamma alone");
    check(!there(root / "card", "maps/beta.npac") && !there(root / "card", "music/track07.hsd"),
          "beta and its music gone");
    check(!there(root / "card", "music/track99.hsd"), "... and a title's music, which the PC's Half-Life has none of");

    // ------------------------------------------- maps of two stages, one card
    // Alpha cooked with one stage, beta with another (another computer's, or
    // a stage cleared): what they share is what one run of both makes. The
    // suit PROFILE shows is planted in the first stage and the whole one's,
    // not the second's: it comes from the card's archive. (So would a weapon
    // alpha's level leaves to it, if a box room left one.)
    const hlds::ConvertOptions first = optionsFor(root, "split", "split-stage-a");
    const hlds::ConvertOptions second = optionsFor(root, "split", "split-stage-b");
    const hlds::ConvertOptions whole = optionsFor(root, "whole", "whole-stage");
    const std::vector<std::uint8_t> model(sizeof(ModelHeader) + 16, 0);
    for (const fs::path &stage : {first.stageRoot, whole.stageRoot})
        write(hlds::Converter::dataDir(stage) / "gst" / "player.hmd", model);
    check(cook(first, {"alpha"}) == 0, "alpha with the first stage");
    const std::vector<std::string> lazy = lazyWeapons(root / "split", "alpha");
    if (lazy.empty())
        std::printf("note: a box room leaves no weapon to the common archive\n");
    else
    {
        for (const fs::path &stage : {first.stageRoot, whole.stageRoot})
            write(hlds::Converter::dataDir(stage) / "wpn" / (lazy.front() + ".hmd"), model);
        cook(first, {});
    }
    check(cook(second, {"beta"}) == 0, "beta with the second");
    check(cook(whole, {"alpha", "beta"}) == 0, "both in one run");
    check(listed(manifestOf(root / "split")) == listed(manifestOf(root / "whole")), "the same maps listed");
    const auto split = commonOf(root / "split"), single = commonOf(root / "whole");
    check(!single.empty() && split == single, "the same common archive, member for member");
    check(std::any_of(split.begin(), split.end(), [](const auto &m) { return m.first == kProfileModelFile; }),
          "... the suit the second stage has not got among them");
    if (!lazy.empty())
        check(std::any_of(split.begin(), split.end(), [&](const auto &m) { return m.first == "wpn/" + lazy.front() + ".hmd"; }),
              "... the weapon the second stage has not got among them");
    {
        const Manifest manifest = manifestOf(root / "split");
        const ManifestMap *alpha = manifest.find("alpha");
        const Manifest wholeManifest = manifestOf(root / "whole"); // (kept: `same` points into it)
        const ManifestMap *same = wholeManifest.find("alpha");
        check(alpha != nullptr && same != nullptr && alpha->dsSpareKb == same->dsSpareKb && alpha->dsFits == same->dsFits,
              "what a DS has room for, of a map the stage has not got: as the manifest said");
    }

    // ------------------------------------------- Decay, with its add-on or not
    // What is made with the one does not stay for the other: the stage starts
    // again, and the common archive's old members go once every map is made
    // again. (The suit stands for a file only one of the two makes.)
    {
        write(root / "decay" / "maps" / "alpha.bsp", boxRoom(0));
        write(root / "decay" / "maps" / "beta.bsp", boxRoom(0));
        write(root / "decay_addon" / "models" / "none.mdl", {1});
        hlds::ConvertOptions with = optionsFor(root, "decay-card", "decay-stage");
        with.gameDir = root / "decay";
        hlds::ConvertOptions without = with;
        without.addon = false;
        const fs::path stage = hlds::Converter::gameDataDir(with.stageRoot, kGameDecay);
        const fs::path common = hlds::Converter::gameDataDir(with.cardRoot, kGameDecay) / "common.npac";
        const auto hasSuit = [&]()
        {
            std::vector<std::uint8_t> bytes;
            std::vector<hlds::NpacMember> members;
            std::string why;
            return hlds::readFile(common, bytes, why) && hlds::readNpac(bytes, members, why) &&
                   std::any_of(members.begin(), members.end(), [](const auto &m) { return m.path == kProfileModelFile; });
        };
        check(cook(with, {"alpha", "beta"}) == 0, "Decay with its add-on");
        write(stage / "gst" / "player.hmd", model);
        check(cook(with, {"alpha"}) == 0 && hasSuit() && fs::exists(stage / "maps" / "beta.hlm"),
              "the same choice again: the stage is kept");
        check(cook(without, {"alpha"}) == 0 && !fs::exists(stage / "gst" / "player.hmd") && !fs::exists(stage / "maps" / "beta.hlm"),
              "without it: the stage starts again");
        check(hasSuit(), "... what a map not made again may want is kept");
        check(cook(without, {"beta"}) == 0 && fs::exists(stage / "maps" / "alpha.hlm") && !hasSuit(),
              "... and let go once every map is made again");
        write(root / "decay_addon" / "models" / "more.mdl", {1, 2});
        check(cook(without, {"alpha"}) == 0 && fs::exists(stage / "maps" / "beta.hlm"), "an add-on not used may change");
        check(cook(with, {"alpha"}) == 0 && !fs::exists(stage / "maps" / "beta.hlm"), "with it again: from the start");
        check(fs::exists(hlds::Converter::gameDataDir(with.cardRoot, kGameDecay) / "maps" / "beta.npac"),
              "... the card's own maps are left alone");
    }

    // ------------------------- Half-Life, with high definition models or not
    // The same; but a stage from before there was a choice was made with none,
    // and is kept.
    {
        const hlds::ConvertOptions plain = optionsFor(root, "hd-card", "hd-stage");
        hlds::ConvertOptions fine = plain;
        fine.hd = true;
        const fs::path stage = hlds::Converter::dataDir(root / "hd-stage");
        check(cook(plain, {"alpha", "beta"}) == 0, "Half-Life with its own models");
        fs::remove(stage / "addon.stage");
        check(cook(fine, {"alpha"}) == 0 && fs::exists(stage / "maps" / "beta.hlm"), "no pack there: asked for, nothing changes");
        write(root / "valve_hd" / "models" / "none.mdl", {1});
        check(cook(plain, {"alpha"}) == 0 && fs::exists(stage / "maps" / "beta.hlm"), "a pack there, not asked for: the stage is kept");
        check(cook(fine, {"alpha"}) == 0 && !fs::exists(stage / "maps" / "beta.hlm"), "with it: the stage starts again");
        check(cook(fine, {"beta"}) == 0 && fs::exists(stage / "maps" / "alpha.hlm"), "... and is kept while it is asked for");
        check(cook(plain, {"alpha"}) == 0 && !fs::exists(stage / "maps" / "beta.hlm"), "without it again: from the start");
    }

    // ---------------------------------------------------------- all of them
    {
        hlds::Converter converter(whole);
        std::string error;
        check(converter.removeMaps({"alpha", "beta"}, error) == 2 && converter.cardMaps().empty(), "every map taken off");
        check(!there(root / "whole", "manifest.bin"), "... and no list naming maps that are gone");
    }

    fs::remove_all(root);
    if (g_failures == 0)
        std::printf("test_cardmodes: ok\n");
    return g_failures == 0 ? 0 : 1;
}
