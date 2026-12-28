#pragma once

// A PlayStation 2 disc made up for the tests: archives, maps, models,
// pictures and sounds laid out as that disc's are (Ps2Disc.hpp), with nothing
// of the game's in them. A map is made from a .bsp, which the converter is
// then to give back.

#include <cstdint>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

#include "TestBspBuilder.hpp"
#include "TestIso.hpp"

namespace hldstest
{
    using Bytes = std::vector<std::uint8_t>;

    inline void put32(Bytes &out, std::uint32_t v)
    {
        for (int b = 0; b < 4; ++b)
            out.push_back(static_cast<std::uint8_t>(v >> (8 * b)));
    }
    inline void put16(Bytes &out, std::uint32_t v)
    {
        out.push_back(static_cast<std::uint8_t>(v));
        out.push_back(static_cast<std::uint8_t>(v >> 8));
    }
    inline void set32(Bytes &out, std::size_t at, std::uint32_t v)
    {
        for (int b = 0; b < 4; ++b)
            out[at + b] = static_cast<std::uint8_t>(v >> (8 * b));
    }
    inline void set16(Bytes &out, std::size_t at, std::uint32_t v)
    {
        out[at] = static_cast<std::uint8_t>(v);
        out[at + 1] = static_cast<std::uint8_t>(v >> 8);
    }
    inline Bytes bytesOf(const std::string &text)
    {
        return Bytes(text.begin(), text.end());
    }

    /// Zlib's packing with nothing made smaller, after how long it comes to.
    inline Bytes packed(const Bytes &in)
    {
        Bytes out;
        put32(out, static_cast<std::uint32_t>(in.size()));
        out.push_back(0x78);
        out.push_back(0x01);
        std::uint32_t a = 1, b = 0;
        for (const std::uint8_t c : in)
        {
            a = (a + c) % 65521;
            b = (b + a) % 65521;
        }
        for (std::size_t at = 0; at < in.size() || at == 0;)
        {
            const std::size_t n = std::min<std::size_t>(in.size() - at, 65535);
            out.push_back(at + n == in.size() ? 1 : 0);
            put16(out, static_cast<std::uint32_t>(n));
            put16(out, static_cast<std::uint32_t>(~n & 0xFFFF));
            out.insert(out.end(), in.begin() + static_cast<std::ptrdiff_t>(at), in.begin() + static_cast<std::ptrdiff_t>(at + n));
            at += n;
            if (n == 0)
                break;
        }
        const std::uint32_t sum = b << 16 | a;
        for (int s = 24; s >= 0; s -= 8)
            out.push_back(static_cast<std::uint8_t>(sum >> s));
        return out;
    }

    /// A pak of `files`, its table after them.
    inline Bytes pakOf(const std::vector<std::pair<std::string, Bytes>> &files)
    {
        Bytes out(12, 0), table;
        std::memcpy(out.data(), "PACK", 4);
        for (const auto &[name, bytes] : files)
        {
            Bytes row(56, 0);
            std::memcpy(row.data(), name.data(), std::min<std::size_t>(name.size(), 55));
            put32(row, static_cast<std::uint32_t>(out.size()));
            put32(row, static_cast<std::uint32_t>(bytes.size()));
            table.insert(table.end(), row.begin(), row.end());
            out.insert(out.end(), bytes.begin(), bytes.end());
        }
        set32(out, 4, static_cast<std::uint32_t>(out.size()));
        set32(out, 8, static_cast<std::uint32_t>(table.size()));
        out.insert(out.end(), table.begin(), table.end());
        return out;
    }

    /// A palette as the disc keeps it, from 256 colours as the PC has them
    /// (red, green, blue) and the alpha of each: half as strong, entries 8 to
    /// 15 and 16 to 23 of every 32 the other way round. `whole`: the colours
    /// of a model or of a liquid, which are kept as they are.
    template <class Colour, class Alpha>
    Bytes clutOf(const Colour &colour, const Alpha &alpha, bool whole = false)
    {
        const auto half = [](int v) { return static_cast<std::uint8_t>(v >= 255 ? 128 : v / 2); };
        Bytes out(1024);
        for (int i = 0; i < 256; ++i)
        {
            const int at = (i & 24) == 8 ? i + 8 : (i & 24) == 16 ? i - 8 : i;
            for (int c = 0; c < 3; ++c)
                out[4 * at + c] = whole ? static_cast<std::uint8_t>(colour(i, c)) : half(colour(i, c));
            out[4 * at + 3] = half(alpha(i));
        }
        return out;
    }

    /// The 32 bytes a picture begins with: its kind (2: with a palette, 5:
    /// without), as kept, as shown.
    inline Bytes pictureHead(int kind, int w, int h, int shownW, int shownH)
    {
        Bytes out(32, 0);
        set32(out, 20, static_cast<std::uint32_t>(kind));
        set16(out, 24, static_cast<std::uint32_t>(w));
        set16(out, 26, static_cast<std::uint32_t>(h));
        set16(out, 28, static_cast<std::uint32_t>(shownW));
        set16(out, 30, static_cast<std::uint32_t>(shownH));
        return out;
    }

    /// A menu picture of 32 bits a texel, all of one colour.
    inline Bytes psiOf(int w, int h, std::uint32_t rgba)
    {
        Bytes out = pictureHead(5, w, h, w, h);
        for (int i = 0; i < w * h; ++i)
            put32(out, rgba);
        return out;
    }

    /// A .bsp as the disc would keep it: what it holds in the console's own
    /// structures, each reference where in the file the other thing is.
    inline Bytes bs2Of(const Bytes &bspBytes, bool &ok)
    {
        using namespace hlds;
        using detail::append;
        BspFile bsp;
        std::string error;
        ok = bsp.parse(bspBytes, error);
        if (!ok)
            return {};
        enum
        {
            Planes, Nodes, Leaves, Edges, SurfEdges, Vertices, Hull0, ClipNodes, Models, Faces, Marks, Vis, Light, Textures,
            Entities, Decals, Count
        };
        constexpr std::size_t kHead = 68 * 4;
        Bytes out(kHead, 0);
        set32(out, 0, 40);
        const auto block = [&](int which, std::size_t bytes)
        {
            out.resize((out.size() + 15) & ~std::size_t{15}, 0);
            const std::size_t at = out.size();
            set32(out, 4 + 4 * which, static_cast<std::uint32_t>(at));
            set32(out, 4 + 4 * (Count + which), static_cast<std::uint32_t>(bytes));
            out.resize(at + bytes, 0);
            return at;
        };
        const auto copy = [&](int which, const Bytes &bytes)
        {
            const std::size_t at = block(which, bytes.size());
            if (!bytes.empty())
                std::memcpy(&out[at], bytes.data(), bytes.size());
            return at;
        };
        const auto putFloat = [&](std::size_t at, float v) { std::memcpy(&out[at], &v, 4); };
        const std::size_t planes = copy(Planes, detail::bytesOf(bsp.planes));
        const std::size_t nodes = block(Nodes, bsp.nodes.size() * 64), leaves = block(Leaves, bsp.leaves.size() * 64);
        copy(Edges, detail::bytesOf(bsp.edges));
        copy(SurfEdges, detail::bytesOf(bsp.surfEdges));
        const std::size_t vertices = block(Vertices, bsp.vertices.size() * 16);
        for (std::size_t i = 0; i < bsp.vertices.size(); ++i)
            std::memcpy(&out[vertices + 16 * i], &bsp.vertices[i], 12);
        copy(ClipNodes, detail::bytesOf(bsp.clipNodes));
        const std::size_t models = block(Models, bsp.models.size() * 80), faces = block(Faces, bsp.faces.size() * 144),
                          marks = block(Marks, bsp.markSurfaces.size() * 4);
        for (std::size_t i = 0; i < bsp.markSurfaces.size(); ++i)
            set32(out, marks + 4 * i, bsp.markSurfaces[i]);
        const std::size_t vis = copy(Vis, bsp.visibility), light = copy(Light, bsp.lighting);
        const std::size_t textures = block(Textures, bsp.textures.size() * 64);
        set32(out, 4 * 46, static_cast<std::uint32_t>(bsp.textures.size()));
        copy(Entities, bytesOf(bsp.entities));
        for (std::size_t i = 0; i < bsp.textures.size(); ++i)
        {
            const BspTexture &t = bsp.textures[i];
            const std::size_t record = textures + 64 * i;
            out.resize((out.size() + 15) & ~std::size_t{15}, 0);
            set32(out, record, static_cast<std::uint32_t>(out.size()));
            out.insert(out.end(), t.pixels.begin(), t.pixels.end());
            set32(out, record + 4, static_cast<std::uint32_t>(out.size()));
            const Bytes clut = clutOf([&](int c, int part) { return t.palette[3 * c + part]; }, [](int) { return 255; },
                                      t.name[0] == '!');
            out.insert(out.end(), clut.begin(), clut.end());
            set16(out, record + 8, t.width);
            set16(out, record + 10, t.height);
            set16(out, record + 12, t.width);
            set16(out, record + 14, t.height);
            std::memcpy(&out[record + 16], t.name.data(), std::min<std::size_t>(t.name.size(), 15));
        }
        for (std::size_t i = 0; i < bsp.nodes.size(); ++i)
        {
            const BspNode &n = bsp.nodes[i];
            const std::size_t at = nodes + 64 * i;
            set32(out, at + 12, static_cast<std::uint32_t>(planes + 20 * n.plane));
            for (int a = 0; a < 3; ++a)
            {
                putFloat(at + 16 + 4 * a, n.mins[a]);
                putFloat(at + 32 + 4 * a, n.maxs[a]);
            }
            for (int c = 0; c < 2; ++c)
                set32(out, at + 48 + 4 * c, static_cast<std::uint32_t>(n.children[c] >= 0 ? nodes + 64 * n.children[c]
                                                                                          : leaves + 64 * (-1 - n.children[c])));
            set16(out, at + 56, n.firstFace);
            set16(out, at + 58, n.faceCount);
        }
        for (std::size_t i = 0; i < bsp.leaves.size(); ++i)
        {
            const BspLeaf &l = bsp.leaves[i];
            const std::size_t at = leaves + 64 * i;
            set32(out, at, static_cast<std::uint32_t>(l.contents));
            for (int a = 0; a < 3; ++a)
            {
                putFloat(at + 16 + 4 * a, l.mins[a]);
                putFloat(at + 32 + 4 * a, l.maxs[a]);
            }
            set32(out, at + 48, l.visOfs < 0 ? 0 : static_cast<std::uint32_t>(vis + l.visOfs));
            set32(out, at + 52, l.firstMarkSurface);
            set32(out, at + 56, l.markSurfaceCount);
            std::memcpy(&out[at + 60], l.ambientLevel, 4);
        }
        for (std::size_t i = 0; i < bsp.faces.size(); ++i)
        {
            const BspFace &f = bsp.faces[i];
            const BspTexInfo &info = bsp.texInfos[static_cast<std::size_t>(f.texInfo)];
            const std::size_t at = faces + 144 * i;
            std::memcpy(&out[at], info.vecs, 32);
            set32(out, at + 32, f.side != 0 ? 1 : 0);
            set32(out, at + 36, static_cast<std::uint32_t>(textures + 64 * info.miptex));
            set32(out, at + 40, f.lightOfs < 0 ? 0xFFFFFFFFu : static_cast<std::uint32_t>(light + f.lightOfs));
            set32(out, at + 44, static_cast<std::uint32_t>(planes + 20 * f.plane));
            set32(out, at + 52, static_cast<std::uint32_t>(f.firstEdge));
            set32(out, at + 56, static_cast<std::uint32_t>(f.edgeCount));
            std::memcpy(&out[at + 100], f.styles, 4);
        }
        for (std::size_t i = 0; i < bsp.models.size(); ++i)
        {
            const BspModel &m = bsp.models[i];
            const std::size_t at = models + 80 * i;
            for (int a = 0; a < 3; ++a)
            {
                putFloat(at + 4 * a, m.mins[a]);
                putFloat(at + 16 + 4 * a, m.maxs[a]);
                putFloat(at + 32 + 4 * a, m.origin[a]);
            }
            for (int h = 0; h < 4; ++h)
                set32(out, at + 48 + 4 * h, static_cast<std::uint32_t>(m.headNode[h]));
            set32(out, at + 64, static_cast<std::uint32_t>(m.visLeafs));
            set32(out, at + 68, static_cast<std::uint32_t>(m.firstFace));
            set32(out, at + 72, static_cast<std::uint32_t>(m.faceCount));
        }
        return out;
    }

    /// A sprite of `alphas`' frames, 16 by 16 shown as 12 by 16, its palette's
    /// alpha by `alpha`; each frame all of its own entry of the palette.
    template <class Alpha>
    Bytes spzOf(int frames, int type, const Alpha &alpha)
    {
        Bytes out(static_cast<std::size_t>((8 + 8 * frames + 15) & ~15), 0);
        std::memcpy(out.data(), "SPAZ", 4);
        out[4] = static_cast<std::uint8_t>(type);
        out[7] = static_cast<std::uint8_t>(frames);
        const Bytes clut = clutOf([](int i, int c) { return c == 0 ? i & 0xFE : 0; }, alpha);
        for (int f = 0; f < frames; ++f)
        {
            const Bytes head = pictureHead(2, 16, 16, 12, 16);
            out.insert(out.end(), head.begin(), head.end());
            out.insert(out.end(), clut.begin(), clut.end());
            out.insert(out.end(), 256, static_cast<std::uint8_t>(10 + f));
        }
        return out;
    }

    /// A mark, 16 by 16, all of it as solid as its palette's entry 60 is.
    inline Bytes markOf(const std::string &name)
    {
        Bytes out(96, 0);
        std::memcpy(&out[64], name.data(), name.size());
        for (int i = 0; i < 4; ++i)
            set16(out, 88 + 2 * static_cast<std::size_t>(i), 16);
        const Bytes clut = clutOf([](int, int c) { return c == 1 ? 200 : 0; }, [](int i) { return i & 0xFE; });
        out.insert(out.end(), clut.begin(), clut.end());
        out.insert(out.end(), 256, 60);
        return out;
    }

    /// A studio model of nothing but its heading and a texture, 8 by 8.
    inline Bytes dolOf(int late = 0)
    {
        Bytes out(244 + 80, 0);
        std::memcpy(out.data(), "IDST\x0A\0\0\0", 8);
        set32(out, 180, 1);
        set32(out, 184, 244);
        std::memcpy(&out[244], "made.bmp", 8);
        set32(out, 244 + 68, 8);
        set32(out, 244 + 72, 8);
        set32(out, 244 + 76, static_cast<std::uint32_t>(out.size()));
        out.resize(out.size() + static_cast<std::size_t>(late), 0);
        const Bytes head = pictureHead(2, 8, 8, 8, 8), clut = clutOf([](int i, int) { return i; }, [](int) { return 255; }, true);
        out.insert(out.end(), head.begin(), head.end());
        out.insert(out.end(), clut.begin(), clut.end());
        for (int i = 0; i < 64; ++i)
            out.push_back(static_cast<std::uint8_t>(i));
        set32(out, 72, static_cast<std::uint32_t>(out.size()));
        return out;
    }

    /// The disc's letters: each a block 10 by 16 in a cell of 12 by 25.
    inline Bytes psfOf()
    {
        Bytes out;
        for (const std::uint32_t v : {25u, 256u, 8u, 25u})
            put32(out, v);
        Bytes texels(256 * 256, 0);
        for (int c = 0; c < 256; ++c)
        {
            const int n = c - 32, x = n % 20 * 12, y = n / 20 * 25;
            const bool has = c >= 32 && c < 127;
            put16(out, static_cast<std::uint32_t>(has ? y * 256 + x : 0));
            put16(out, has ? 12 : 0);
            for (int v = 4; has && c != 32 && v < 20; ++v)
                for (int u = 1; u < 11; ++u)
                    texels[static_cast<std::size_t>((y + v) * 256 + x + u)] = 200;
        }
        out.insert(out.end(), texels.begin(), texels.end());
        const Bytes clut = clutOf([](int, int) { return 255; }, [](int i) { return i == 0 ? 0 : 255; });
        out.insert(out.end(), clut.begin(), clut.end());
        return out;
    }

    /// A sound as the engine has it in memory: `samples` with their sign.
    inline Bytes heldSound(int rate, int loop, const Bytes &samples)
    {
        Bytes out;
        for (const std::int32_t v : {static_cast<std::int32_t>(samples.size()), loop, rate, 1, 0})
            put32(out, static_cast<std::uint32_t>(v));
        out.insert(out.end(), samples.begin(), samples.end());
        out.resize((out.size() + 7) & ~std::size_t{3}, 0);
        return out;
    }

    /// Music: `frames` times 28 samples, each of the first nibble's height.
    inline Bytes vagOf(int frames)
    {
        Bytes out(16, 0);
        for (int f = 0; f < frames; ++f)
        {
            out.push_back(0x04); // (no guess; a sixteenth)
            out.push_back(0);
            out.insert(out.end(), 14, 0x21);
        }
        out.push_back(0);
        out.push_back(7);
        out.insert(out.end(), 14, 0);
        return out;
    }

    /// The whole disc. Decay's first map leads to its second, by the disc's
    /// names for them.
    inline std::vector<IsoFile> madeUpPs2Disc()
    {
        bool ok = false;
        BoxRoom room;
        room.worldKeys = "\"wad\" \"/quiver/made.wad\"\n";
        room.extraEntities = "{\n\"classname\" \"trigger_changelevel\"\n\"map\" \"HT02hazard\"\n\"landmark\" \"ht02hazard\"\n}\n"
                             "{\n\"classname\" \"multi_kill_manager\"\n\"targetname\" \"gone\"\n\"door1\" \"0\"\n\"door2\" \"1.5\"\n}\n"
                             "{\n\"classname\" \"ps2controller_hud\"\n\"targetname\" \"JUMPTEXT\"\n\"spawnflags\" \"68\"\n}\n"
                             "{\n\"classname\" \"trigger_player_islave\"\n\"target\" \"door1\"\n}\n"
                             "{\n\"classname\" \"trigger_once\"\n\"target\" \"gone\"\n\"player_index\" \"1\"\n}\n"
                             "{\n\"classname\" \"env_sprite\"\n\"model\" \"sprites/Made.spz\"\n}\n";
        const Bytes map = packed(bs2Of(buildBoxRoom(room), ok));
        const Bytes sound = heldSound(11025, 2, {0x00, 0x7F, 0x80, 0xF5, 0x01});
        const auto solid = [](int) { return 255; };
        std::vector<IsoFile> files;
        files.push_back({"SLUS_999.99", Bytes(100, 1)});
        files.push_back({"VALVE/PAK0.PAK",
                         pakOf({{"maps/c0a0.bs2", map}, {"models/Barney.dol", dolOf()}, {"titles.txt", bytesOf("first HZFIREWEAP")},
                                {"models/player/dm_sci/dm_sci.dol", dolOf()}, {"../evil.txt", bytesOf("no")}})});
        files.push_back({"VALVE/VALVE.PAK", pakOf({{"titles.txt", bytesOf("second")}, {"skill.cfg", bytesOf("skill")}})});
        files.push_back({"PAKS/GLOBAL.PAK", pakOf({{"sound/items/made.wav", sound}, {"sprites/made.spz", spzOf(2, 0, solid)}})});
        files.push_back({"PAKS/SYSTEM.PAK", packed(pakOf({{"fonts/alphafont.psf", psfOf()}}))});
        files.push_back({"VALVE/DECALS.PAK", pakOf({{"{made1", markOf("{made1")}})});
        files.push_back({"VALVE/GDECALS.PAK", pakOf({{"{made2", markOf("{made2")}})});
        files.push_back({"DECAY/PAK0.PAK", packed(pakOf({{"maps/ht01accident.bs2", map}, {"maps/graphs/ht01accident.nod", bytesOf("nod")}}))});
        files.push_back({"GUIDATA/FRONTEND.PAK",
                         packed(pakOf({{"menu.psi", psiOf(512, 512, 0x80604020)}, {"loading.psi", psiOf(128, 32, 0x80FF8000)},
                                       {"hl.psi", psiOf(512, 128, 0x800080FF)}, {"startup.psi", psiOf(512, 512, 0x80112233)}}))});
        files.push_back({"MUSIC/FELOOP.VAG", vagOf(3)});
        files.push_back({"MUSIC/TRACK3.VAG", vagOf(4)});
        return files;
    }
} // namespace hldstest
