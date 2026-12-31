// The PlayStation 2 disc (Ps2Disc.hpp), with one made up here (TestPs2.hpp):
// its packing, maps, models, sprites, marks, letters and sounds, each made
// the PC's kind and read back with the converter's own readers; the whole
// disc unpacked, the same one again, a damaged one, one stopped half way.

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <vector>

#include "HlUi.hpp"
#include "TestPs2.hpp"
#include "hlds/BspFile.hpp"
#include "hlds/Converter.hpp"
#include "hlds/Inflate.hpp"
#include "hlds/Ps2Disc.hpp"
#include "hlds/Ps2Map.hpp"
#include "hlds/Ps2Model.hpp"
#include "hlds/Ps2Picture.hpp"
#include "hlds/SoundCook.hpp"
#include "hlds/SpriteCook.hpp"
#include "hlds/UiCook.hpp"

namespace fs = std::filesystem;
using namespace hldstest;

namespace
{
    Bytes readBytes(const fs::path &file)
    {
        std::ifstream in(file, std::ios::binary);
        return Bytes(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    }
    std::string readText(const fs::path &file)
    {
        const Bytes bytes = readBytes(file);
        return std::string(bytes.begin(), bytes.end());
    }

    // Two texts packed by zlib itself: with letters of the text's own
    // lengths, and with the lengths the format has ready.
    const Bytes kOwnLengths = {
        0x78, 0xDA, 0x8D, 0xD4, 0xCB, 0x0D, 0xC2, 0x50, 0x0C, 0x44, 0xD1, 0x3D, 0x55, 0xB8, 0x04, 0x66, 0x86, 0x6F, 0x39,
        0x91, 0x78, 0x11, 0x91, 0x02, 0x41, 0xE4, 0x21, 0x51, 0x3E, 0x50, 0x01, 0x77, 0x6B, 0xDD, 0x95, 0x8F, 0xEC, 0x79,
        0xBA, 0xB7, 0xDA, 0xD6, 0x32, 0xD6, 0x50, 0xBD, 0xBD, 0x7B, 0xDD, 0x86, 0x4B, 0xAB, 0xD7, 0xA3, 0xC6, 0xE5, 0x59,
        0xFD, 0x3A, 0xAD, 0xDF, 0xE9, 0xDA, 0x37, 0xF3, 0x2F, 0x13, 0xCB, 0xCC, 0xB2, 0xB0, 0x6C, 0xC7, 0xB2, 0x3D, 0xCB,
        0x0E, 0x2C, 0x3B, 0xB2, 0xEC, 0xC4, 0xB2, 0x33, 0x5C, 0x2F, 0x65, 0x80, 0x0E, 0x82, 0x10, 0x82, 0x12, 0x82, 0x14,
        0x82, 0x16, 0x82, 0x18, 0x82, 0x1A, 0x82, 0x1C, 0x82, 0x1E, 0x86, 0x1E, 0xA6, 0x77, 0x01, 0x3D, 0x0C, 0x3D, 0x0C,
        0x3D, 0x0C, 0x3D, 0x0C, 0x3D, 0x0C, 0x3D, 0x0C, 0x3D, 0x0C, 0x3D, 0x02, 0x3D, 0x02, 0x3D, 0x42, 0x1F, 0x15, 0xF4,
        0x08, 0xF4, 0x08, 0xF4, 0x08, 0xF4, 0x08, 0xF4, 0x08, 0xF4, 0xC8, 0x7F, 0x8F, 0x0F, 0x00, 0x18, 0x17, 0x6F};
    const Bytes kReadyLengths = {0x78, 0x01, 0x2B, 0xCE, 0xC8, 0x2F, 0x2A, 0xD1, 0x51, 0x28, 0x46,
                                 0xA2, 0x14, 0x4A, 0x52, 0x2B, 0x4A, 0x00, 0x70, 0x5B, 0x09, 0x0E};

    void testInflate()
    {
        std::string text;
        for (int i = 0; i < 40; ++i)
            text += "line " + std::to_string(i) + " of a text made up for this test\n";
        const std::string small = "short, short, short text";
        Bytes out;
        check(hlds::inflateZlib(kOwnLengths.data(), kOwnLengths.size(), text.size(), out) && out == bytesOf(text),
              "inflate: a text with lengths of its own");
        check(hlds::inflateZlib(kReadyLengths.data(), kReadyLengths.size(), small.size(), out) && out == bytesOf(small),
              "inflate: ... with the ready ones");
        Bytes long1(150000);
        for (std::size_t i = 0; i < long1.size(); ++i)
            long1[i] = static_cast<std::uint8_t>(i * 7 >> 3);
        const Bytes pack = packed(long1);
        check(hlds::inflateZlib(pack.data() + 4, pack.size() - 4, long1.size(), out) && out == long1, "inflate: blocks kept as they are");
        // (None of these may be taken, and none may crash.)
        bool taken = false;
        for (std::size_t n = 0; n < kOwnLengths.size(); ++n)
            taken = taken || hlds::inflateZlib(kOwnLengths.data(), n, text.size(), out);
        check(!taken, "inflate: a stream cut short is refused, wherever");
        check(!hlds::inflateZlib(kOwnLengths.data(), kOwnLengths.size(), text.size() - 1, out) &&
                  !hlds::inflateZlib(kOwnLengths.data(), kOwnLengths.size(), text.size() + 1, out),
              "inflate: and one of another length");
        int harmed = 0;
        for (std::size_t at = 2; at < kOwnLengths.size(); ++at)
        {
            Bytes bad = kOwnLengths;
            bad[at] ^= 0x10;
            harmed += hlds::inflateZlib(bad.data(), bad.size(), text.size(), out) ? 1 : 0;
        }
        check(harmed == 0, "inflate: and one with a bit changed, by its sum");
    }

    template <class T>
    bool same(const std::vector<T> &a, const std::vector<T> &b)
    {
        return a.size() == b.size() && (a.empty() || std::memcmp(a.data(), b.data(), a.size() * sizeof(T)) == 0);
    }

    void testMap()
    {
        BoxRoom room;
        room.brushes.emplace_back();
        room.brushes.back().textureName = "{grate";
        room.brushes.emplace_back();
        room.brushes.back().mins[0] = 40;
        room.brushes.back().maxs[0] = 60;
        room.brushes.back().textureName = "!water";
        room.extraEntities = "{\n\"classname\" \"info_null\"\n}\n";
        const Bytes bsp = buildBoxRoom(room);
        bool ok = false;
        const Bytes in = bs2Of(bsp, ok);
        check(ok, "map: the made-up one reads");
        Bytes out;
        std::string why;
        hlds::BspFile was, now;
        check(hlds::ps2MapToBsp(in, out, why), "map: made the PC's");
        check(was.parse(bsp, why) && now.parse(out, why), "map: and the converter reads it");
        check(same(was.planes, now.planes) && same(was.vertices, now.vertices) && same(was.edges, now.edges) &&
                  same(was.surfEdges, now.surfEdges) && same(was.clipNodes, now.clipNodes) && same(was.models, now.models),
              "map: its shapes are the same");
        check(same(was.nodes, now.nodes) && same(was.leaves, now.leaves) && same(was.markSurfaces, now.markSurfaces) &&
                  was.visibility == now.visibility,
              "map: and its tree");
        check(was.lighting == now.lighting && was.entities == now.entities, "map: and its light and its entities");
        bool faces = was.faces.size() == now.faces.size();
        for (std::size_t i = 0; faces && i < was.faces.size(); ++i)
        {
            hlds::BspFace a = was.faces[i], b = now.faces[i];
            const hlds::BspTexInfo &ia = was.texInfos[static_cast<std::size_t>(a.texInfo)];
            const hlds::BspTexInfo &ib = now.texInfos[static_cast<std::size_t>(b.texInfo)];
            a.texInfo = b.texInfo = 0;
            faces = std::memcmp(&a, &b, sizeof a) == 0 && std::memcmp(&ia, &ib, sizeof ia) == 0;
        }
        check(faces, "map: and its faces, with how their textures lie");
        bool textures = was.textures.size() == now.textures.size();
        for (std::size_t i = 0; textures && i < was.textures.size(); ++i)
        {
            const hlds::BspTexture &a = was.textures[i], &b = now.textures[i];
            textures = a.name == b.name && a.width == b.width && a.height == b.height && a.pixels == b.pixels && b.embedded;
            for (std::size_t c = 0; textures && c < a.palette.size(); ++c)
                textures = std::abs(a.palette[c] - b.palette[c]) <= (a.name[0] == '!' ? 0 : 1); // (kept half as strong; a liquid's as they are)
        }
        check(textures, "map: and its textures are in it");

        check(!hlds::ps2MapToBsp(bsp, out, why) && !why.empty(), "map: one of the PC's is refused");
        int crashed = 0;
        for (std::size_t n = 0; n < in.size(); n += 97)
        {
            Bytes bad(in.begin(), in.begin() + static_cast<std::ptrdiff_t>(n));
            crashed += hlds::ps2MapToBsp(bad, out, why) ? 1 : 0;
        }
        check(crashed == 0, "map: one cut short is refused, wherever");
        for (std::size_t at = 4; at < in.size(); at += 41)
        {
            Bytes bad = in;
            bad[at] ^= 0xFF;
            hlds::BspFile file;
            if (hlds::ps2MapToBsp(bad, out, why))
                file.parse(out, why); // (whatever comes of it, no crash)
        }
    }

    void testModel()
    {
        std::string why;
        for (const int late : {0, 12})
        {
            Bytes model = dolOf(late);
            check(hlds::ps2ModelToMdl(model, why), "model: made the PC's");
            std::uint32_t at = 0;
            std::memcpy(&at, &model[244 + 76], 4);
            bool texels = at + 64 + 768 <= model.size();
            for (std::uint32_t i = 0; texels && i < 64; ++i)
                texels = model[at + i] == i;
            for (std::uint32_t i = 0; texels && i < 256; ++i)
                texels = model[at + 64 + 3 * i] == i; // (as strong as they were)
            check(texels, late == 0 ? "model: its texture, then its palette in order" : "model: ... of one that begins late");
        }
        Bytes bad = dolOf();
        bad.resize(bad.size() - 1);
        check(!hlds::ps2ModelToMdl(bad, why) && !why.empty(), "model: one cut short is refused");
        Bytes sequences = bytesOf(std::string("IDSQ\x0A\0\0\0rest", 12));
        const Bytes was = sequences;
        check(hlds::ps2ModelToMdl(sequences, why) && sequences == was, "model: a file of sequences stays as it is");
    }

    void testPictures()
    {
        std::string why, name;
        Bytes out;
        hlds::SprFile sprite;
        const auto made = [&](const Bytes &in) { return hlds::ps2SpriteToSpr(in, out, why) && sprite.parse(out, why); };
        check(made(spzOf(3, 1, [](int) { return 255; })) && sprite.frames.size() == 3 && sprite.width == 12 && sprite.height == 16 &&
                  sprite.format == 1 && sprite.type == 2,
              "sprite: a solid one's frames, as they are shown");
        check(made(spzOf(1, 2, [](int i) { return i == 40 ? 0 : 255; })) && sprite.format == 3 && sprite.type == 3,
              "sprite: one with holes");
        check(made(spzOf(1, 3, [](int i) { return i & 0xFE; })) && sprite.format == 2 && sprite.type == 4, "sprite: one that fades");
        Bytes cut = spzOf(2, 0, [](int) { return 255; });
        cut.resize(cut.size() - 1);
        check(!hlds::ps2SpriteToSpr(cut, out, why), "sprite: one cut short is refused");

        check(hlds::ps2DecalToMip(markOf("{mark"), name, out, why) && name == "{mark", "mark: read, with its name");
        const std::size_t palette = 40 + 256 + 64 + 16 + 4 + 2;
        check(out.size() >= palette + 768 && out[40] == 60 && std::abs(out[palette + 766] - 200) <= 1 && out[palette + 765] == 0,
              "mark: how solid it is, and its colour last");

        hlds::Ps2Image image;
        check(hlds::ps2Image(psiOf(4, 2, 0x80302010), image, why) && image.width == 4 && image.height == 2 && image.rgba[0] == 0x10 &&
                  image.rgba[2] == 0x30 && image.rgba[3] == 255,
              "picture: 32 bits a texel");

        for (const int rows : {12, 14, 16, 19})
        {
            const bool edged = rows == 14 || rows == 16;
            hlds::QFont font;
            check(hlds::ps2FontLump(psfOf(), rows, edged, out, why) && hlds::parseQFont(out, font, why) && font.rowHeight == rows &&
                      hlds::fontWhole(hlds::cookFont(font, edged, true)),
                  "letters: a size of them, which the console would take");
            check(font.glyphs['A'].width > rows / 3 && font.glyphs['A'].width < rows && font.glyphs[200].width == 0,
                  "letters: as wide as they should be");
            int inked = 0;
            const std::size_t at = font.glyphs['A'].start;
            for (int y = 0; y < rows; ++y)
                for (int x = 0; x < font.glyphs['A'].width; ++x)
                    inked += font.pixels[at + 256u * static_cast<std::size_t>(y) + static_cast<std::size_t>(x)] >= 200 ? 1 : 0;
            check(inked * 2 > (rows - 2) * font.glyphs['A'].width, "letters: and drawn");
        }
        Bytes bad = psfOf();
        bad.resize(1000);
        check(!hlds::ps2FontLump(bad, 14, true, out, why), "letters: a file cut short is refused");
    }

    void testMusic()
    {
        hlds::WavData music;
        std::string why;
        check(hlds::decodeVag(vagOf(5), music, why) && music.samples.size() == 5 * 28 && music.rate == 44100, "music: its length and rate");
        check(music.samples[0] == 256 && music.samples[1] == 512 && music.samples[139] == 512, "music: and its samples, lower half first");
        check(!hlds::decodeVag(Bytes(40, 0xFF), music, why) && !why.empty(), "music: anything else is refused");
    }

    void writeDisc(const fs::path &root, const std::vector<IsoFile> &files)
    {
        for (const IsoFile &file : files)
        {
            fs::create_directories((root / file.path).parent_path());
            std::ofstream(root / file.path, std::ios::binary)
                .write(reinterpret_cast<const char *>(file.data.data()), static_cast<std::streamsize>(file.data.size()));
        }
    }

    void testDisc(const fs::path &temp)
    {
        std::vector<IsoFile> files = madeUpPs2Disc();
        const fs::path root = temp / "disc", cache = temp / "cache";
        writeDisc(root, files);
        const hlds::Ps2Folder disc(root);
        check(hlds::isPs2Disc(disc) && !hlds::isPs2Disc(hlds::Ps2Folder(root / "VALVE")), "disc: known by its archives");
        fs::path valve;
        std::string why;
        std::size_t last = 0;
        const bool ok = hlds::unpackedPs2(disc, cache, [&](std::size_t done, std::size_t all, const std::string &)
                                          { last = done == all ? all : last; }, nullptr, valve, why);
        check(ok, "disc: unpacked");
        if (!ok)
        {
            std::printf("    %s\n", why.c_str());
            return;
        }
        check(last > 0 && hlds::isPs2Copy(valve) && !hlds::isPs2Copy(root), "disc: every file of it, and the copy says what it is");
        const std::string titles = readText(valve / "titles.txt");
        check(titles.rfind("first ", 0) == 0 && readText(valve / "skill.cfg") == "skill", "disc: of two files of a name, the first archive's");
        check(titles.find("HZLOCKON\n{\n") != std::string::npos && titles.find("HZFIREWEAP") > titles.find("HZLOCKON"),
              "disc: a text for the lesson the PC's course has not");
        check(!fs::exists(valve.parent_path() / "evil.txt") && !fs::exists(cache / "evil.txt"), "disc: nothing out of the copy's folder");
        const fs::path decay = valve.parent_path() / "decay";
        hlds::BspFile map;
        check(map.load(valve / "maps" / "c0a0.bsp", why) && map.load(decay / "maps" / "dy_accident1.bsp", why),
              "disc: its maps, Decay's by the names the PC's have");
        check(map.entities.find("\"map\" \"dy_hazard\"") != std::string::npos &&
                  map.entities.find("\"landmark\" \"ht02hazard\"") != std::string::npos && map.entities.find("made.wad") == std::string::npos,
              "disc: and so the map one leads to; no wad is asked for");
        // What its entities are on the PC: a manager that takes away is one
        // with a flag in Decay, and relays that kill in Half-Life.
        const auto has = [&](const char *text) { return map.entities.find(text) != std::string::npos; };
        check(has("\"classname\" \"multi_manager\"") && has("\"door2\" \"1.5\"") && has("\"spawnflags\" \"2\"") &&
                  has("\"player_index\" \"1\"") && !has("multi_kill_manager"),
              "disc: Decay's managers that take away");
        check(map.load(valve / "maps" / "c0a0.bsp", why) && has("\"killtarget\" \"door1\"") && has("\"killtarget\" \"door2\"") &&
                  has("\"_mkm0_1\" \"1.5\"") && has("\"targetname\" \"_mkm0_1\"") && !has("player_index"),
              "disc: and Half-Life's");
        check(has("\"classname\" \"env_message\"") && has("\"message\" \"HZJUMP\"") && !has("ps2controller_hud") &&
                  !has("trigger_player_islave") && has("\"sprites/Made.spr\""),
              "disc: its buttons' pictures are texts, and its files are named as they are here");
        check(fs::exists(decay / "maps" / "graphs" / "dy_accident1.nod"), "disc: and its ways");
        check(fs::exists(valve / "models" / "barney.mdl") && fs::exists(valve / "models" / "player" / "dm_sci" / "dm_sci.mdl") &&
                  fs::exists(valve / "models" / "player" / "scientist" / "scientist.mdl"),
              "disc: its models, a match's people by the PC's names too");
        hlds::WavData sound;
        check(hlds::readWav(valve / "sound" / "items" / "made.wav", sound, why) && sound.rate == 11025 && sound.loopStart == 2 &&
                  sound.samples == std::vector<std::int16_t>{0, 0x7F00, -0x8000, -0x0B00, 0x0100},
              "disc: a sound kept as the engine holds it, where it loops from and all");
        hlds::SprFile sprite;
        check(sprite.load(valve / "sprites" / "made.spr", why), "disc: its sprites");
        Bytes lump;
        for (const char *mark : {"{made1", "{made2"})
            check(hlds::readWadLump(valve / "decals.wad", mark, lump, why), "disc: its marks, all in one wad");
        for (const char *face : {"FONT0", "FONT1"})
            check(hlds::readWadLump(valve / "fonts.wad", face, lump, why), "disc: its letters");
        hlds::IndexedImage picture;
        check(hlds::readWadLump(valve / "cached.wad", "LOADING", lump, why) && hlds::parseQPic(lump, picture, why) &&
                  picture.width == 320 && picture.height == 200,
              "disc: the picture as it loads");
        for (const char *file : {"gfx.wad", "liblist.gam", "game.ico", "media/logo.tga", "media/gamestartup.vag",
                                 "resource/backgroundlayout.txt", "resource/background/ps2menu.tga"})
            check(fs::exists(valve / file), file);
        check(fs::exists(valve / "media" / (std::string(hlds::cdTrackFile(3), std::strlen(hlds::cdTrackFile(3)) - 3) + "vag")),
              "disc: its music by the PC's names");

        // The same disc once more: nothing is written.
        const auto time = fs::last_write_time(valve / "titles.txt");
        std::ofstream(valve / "titles.txt", std::ios::binary) << "mine";
        fs::path again;
        check(hlds::unpackedPs2(disc, cache, nullptr, nullptr, again, why) && again == valve && readText(valve / "titles.txt") == "mine",
              "disc: made once");
        // Two copies made apart are the same, their files' times and all.
        check(hlds::unpackedPs2(disc, temp / "other", nullptr, nullptr, again, why) && fs::last_write_time(again / "titles.txt") == time &&
                  again.parent_path().filename() == valve.parent_path().filename() &&
                  readBytes(again / "maps" / "c0a0.bsp") == readBytes(valve / "maps" / "c0a0.bsp"),
              "disc: and the same each time");

        // Stopped; damaged; and no such disc.
        std::atomic<bool> stop{true};
        check(!hlds::unpackedPs2(disc, temp / "stopped", nullptr, &stop, again, why) && why == "Stopped.", "disc: stopped when told to");
        stop = false;
        check(hlds::unpackedPs2(disc, temp / "stopped", nullptr, &stop, again, why) && fs::exists(again / "maps" / "c0a0.bsp"),
              "disc: and gone on with later");
        for (IsoFile &file : files)
        {
            if (file.path != "PAKS/SYSTEM.PAK")
                continue;
            file.data[file.data.size() / 2] ^= 1;
        }
        writeDisc(temp / "damaged", files);
        check(!hlds::unpackedPs2(hlds::Ps2Folder(temp / "damaged"), temp / "cache2", nullptr, nullptr, again, why) &&
                  why.find("SYSTEM.PAK") != std::string::npos,
              "disc: a damaged one is refused, and which file it is said");
        check(!hlds::isPs2Disc(hlds::Ps2Folder(temp / "nowhere")), "disc: no folder is no disc");
    }

    /// The title's music and the maps', of the PC's games and of the disc's,
    /// which have the same names: none has another's.
    void testWhoseMusic(const fs::path &temp)
    {
        const auto put = [](const fs::path &file, const Bytes &bytes)
        {
            fs::create_directories(file.parent_path());
            std::ofstream(file, std::ios::binary).write(reinterpret_cast<const char *>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
        };
        const std::string third = std::string(hlds::cdTrackFile(3), std::strlen(hlds::cdTrackFile(3)) - 3) + "vag";
        BoxRoom room;
        room.worldKeys = "\"sounds\" \"3\"\n";
        const fs::path pc = temp / "pc";
        put(pc / "valve" / "maps" / "alpha.bsp", buildBoxRoom(room));
        put(pc / "valve" / "media" / third, vagOf(9));
        put(pc / "Hunger" / "liblist.gam", {'g'});
        put(pc / "Hunger" / "media" / "gamestartup.vag", vagOf(6));
        fs::path disc;
        std::string why;
        check(hlds::unpackedPs2(hlds::Ps2Folder(temp / "disc"), temp / "cache", nullptr, nullptr, disc, why), "whose music: the disc's copy");

        const fs::path card = temp / "card", stage = temp / "stage";
        const auto cook = [&](const fs::path &game, const std::vector<std::string> &maps)
        {
            hlds::ConvertOptions options;
            options.gameDir = game;
            options.cardRoot = card;
            options.stageRoot = stage;
            options.textures = false;
            options.jobs = 1;
            fs::create_directories(card);
            hlds::Converter converter(options);
            std::string error;
            converter.cookMaps(maps, nullptr, nullptr, nullptr, error);
            return converter.common().titleMusic;
        };
        char title[16], track[16];
        hldata::musicFileName(hldata::kTitleTrack, title, sizeof(title));
        hldata::musicFileName(3, track, sizeof(track));
        const fs::path music = hlds::Converter::dataDir(card) / "music", notes = hlds::Converter::dataDir(stage) / "music";
        const fs::path ps2 = hlds::Converter::dataDir(card) / "ps2" / "music";
        const auto note = [](const fs::path &file) { return fs::path(file.string() + ".src"); };

        check(cook(disc, {"c0a0"}) && fs::exists(ps2 / title), "whose music: the disc's title has its own");
        // The PC's folder as v0.7.x's converter left it: the disc's two tracks.
        const Bytes discs = readBytes(ps2 / title);
        put(music / title, discs);
        put(note(notes / title), {'x'});
        put(music / track, discs);
        const std::string old = hlds::cdTrackFile(3);
        put(note(notes / track), Bytes(old.begin(), old.end()));
        check(!cook(pc / "valve", {"alpha"}) && !fs::exists(music / title) && !fs::exists(note(notes / title)),
              "whose music: the PC's Half-Life has none, and the disc's goes from it");
        check(fs::exists(music / track) && readBytes(music / track) != discs, "whose music: a map's is made again from the PC's");
        check(readBytes(ps2 / title) == discs, "whose music: the disc's own is left alone");
        const Bytes mine(64, 7);
        put(music / track, mine);
        cook(pc / "valve", {"alpha"});
        check(readBytes(music / track) == mine, "whose music: made once");
        put(pc / "valve" / "media" / third, vagOf(12));
        cook(pc / "valve", {"alpha"});
        check(readBytes(music / track) != mine, "whose music: and again from another file");
        put(pc / "valve" / "media" / "gamestartup.vag", vagOf(5));
        check(!cook(pc / "valve", {}) && !fs::exists(music / title), "whose music: the PC's Half-Life is silent even so");
        check(cook(pc / "Hunger", {}) && fs::exists(hlds::Converter::dataDir(card) / "hunger" / "music" / title), "whose music: They Hunger's title has its own");
    }
} // namespace

int main()
{
    const fs::path temp = fs::temp_directory_path() / "hlds_test_ps2";
    fs::remove_all(temp);
    fs::create_directories(temp);
    testInflate();
    testMap();
    testModel();
    testPictures();
    testMusic();
    testDisc(temp);
    testWhoseMusic(temp);
    fs::remove_all(temp);
    if (g_failures == 0)
        std::printf("test_ps2: ok\n");
    return g_failures == 0 ? 0 : 1;
}
