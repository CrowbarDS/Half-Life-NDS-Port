#include "hlds/Ps2Map.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <map>

#include "hlds/BspFile.hpp"
#include "hlds/Ps2Picture.hpp"

namespace hlds
{
    namespace
    {
        constexpr std::int32_t kPs2MapVersion = 40;

        // What the heading says of each block, in this order: where it is,
        // then how long.
        enum Block
        {
            kPlanes,
            kNodes,
            kLeaves,
            kEdges,
            kSurfEdges,
            kVertices,
            kHull0, ///< the render tree as clip nodes: made from it, as the PC's engine does
            kClipNodes,
            kModels,
            kFaces,
            kMarks,
            kVisibility,
            kLight,
            kTextures,
            kEntities,
            kDecals, ///< the map's marks, cut to its faces already
            kBlocks
        };
        constexpr int kTextureCountAt = 46; ///< (which of the heading's numbers)
        constexpr std::size_t kHeadBytes = 68 * 4;

        constexpr std::size_t kNodeSize = 64, kLeafSize = 64, kVertexSize = 16, kModelSize = 80, kFaceSize = 144,
                              kTextureSize = 64;

        // The .bsp's parts, in its order.
        enum Lump
        {
            kLumpEntities,
            kLumpPlanes,
            kLumpTextures,
            kLumpVertices,
            kLumpVisibility,
            kLumpNodes,
            kLumpTexInfo,
            kLumpFaces,
            kLumpLight,
            kLumpClipNodes,
            kLumpLeaves,
            kLumpMarks,
            kLumpEdges,
            kLumpSurfEdges,
            kLumpModels,
            kLumps
        };

        template <class T>
        T get(const std::vector<std::uint8_t> &in, std::size_t at)
        {
            T value{};
            if (at + sizeof(T) <= in.size())
                std::memcpy(&value, in.data() + at, sizeof(T));
            return value;
        }
        template <class T>
        void add(std::vector<std::uint8_t> &out, const T &value)
        {
            const std::uint8_t *p = reinterpret_cast<const std::uint8_t *>(&value);
            out.insert(out.end(), p, p + sizeof(T));
        }

        struct Source
        {
            const std::vector<std::uint8_t> &in;
            std::array<std::size_t, kBlocks> at{}, bytes{};

            std::size_t count(Block block, std::size_t each) const { return bytes[block] / each; }
            /// The number, in `block`, of what is at `place` in the file; -1
            /// if nothing of the block's is.
            std::int64_t number(Block block, std::size_t each, std::int32_t place) const
            {
                const std::int64_t from = static_cast<std::int64_t>(place) - static_cast<std::int64_t>(at[block]);
                if (from < 0 || from >= static_cast<std::int64_t>(bytes[block]) || from % static_cast<std::int64_t>(each) != 0)
                    return -1;
                return from / static_cast<std::int64_t>(each);
            }
        };

        /// Three bounds (floats that are whole numbers) as the .bsp's shorts.
        void bounds(const std::vector<std::uint8_t> &in, std::size_t at, std::int16_t *to)
        {
            for (int a = 0; a < 3; ++a)
                to[a] = static_cast<std::int16_t>(std::lround(std::clamp(get<float>(in, at + 4 * a), -32768.0f, 32767.0f)));
        }

        /// The map's textures, as the .bsp's part for them.
        bool textures(const Source &s, std::size_t count, std::vector<std::uint8_t> &out, std::string &why)
        {
            const std::vector<std::uint8_t> &in = s.in;
            add(out, static_cast<std::int32_t>(count));
            out.resize(4 + 4 * count, 0);
            for (std::size_t t = 0; t < count; ++t)
            {
                const std::size_t record = s.at[kTextures] + t * kTextureSize;
                Ps2Picture picture;
                const std::size_t pixels = get<std::uint32_t>(in, record), clut = get<std::uint32_t>(in, record + 4);
                picture.shownWidth = get<std::uint16_t>(in, record + 8);
                picture.shownHeight = get<std::uint16_t>(in, record + 10);
                picture.width = get<std::uint16_t>(in, record + 12);
                picture.height = get<std::uint16_t>(in, record + 14);
                char name[17] = {};
                std::memcpy(name, in.data() + record + 16, 16);
                picture.name = name;
                const std::size_t size = static_cast<std::size_t>(picture.width) * picture.height;
                if (size == 0 || picture.width > 1024 || picture.height > 1024 || picture.shownWidth <= 0 ||
                    picture.shownHeight <= 0 || picture.shownWidth > 1024 || picture.shownHeight > 1024 ||
                    pixels > in.size() || size > in.size() - pixels || clut > in.size() || in.size() - clut < 1024)
                {
                    why = "the texture '" + picture.name + "' is damaged";
                    return false;
                }
                picture.pixels.assign(in.begin() + static_cast<std::ptrdiff_t>(pixels),
                                      in.begin() + static_cast<std::ptrdiff_t>(pixels + size));
                ps2Palette(in.data() + clut, picture, name[0] == '!');
                const std::vector<std::uint8_t> shown = ps2Shown(picture, true, name[0] == '{');
                const std::vector<std::uint8_t> mip =
                    mipTexture(picture.name, picture.shownWidth, picture.shownHeight, shown, picture.palette);
                const std::uint32_t place = static_cast<std::uint32_t>(out.size());
                std::memcpy(out.data() + 4 + 4 * t, &place, 4);
                out.insert(out.end(), mip.begin(), mip.end());
            }
            return true;
        }
    } // namespace

    bool ps2MapToBsp(const std::vector<std::uint8_t> &in, std::vector<std::uint8_t> &out, std::string &why,
                     const std::function<std::string(const std::string &)> &entities)
    {
        if (in.size() < kHeadBytes || get<std::int32_t>(in, 0) != kPs2MapVersion)
        {
            why = "not a map of the disc's";
            return false;
        }
        Source s{in};
        for (int b = 0; b < kBlocks; ++b)
        {
            const std::int32_t at = get<std::int32_t>(in, 4 + 4 * b), bytes = get<std::int32_t>(in, 4 + 4 * (kBlocks + b));
            if (at < 0 || bytes < 0 || static_cast<std::size_t>(at) > in.size() || static_cast<std::size_t>(bytes) > in.size() - at)
            {
                why = "damaged: a part of it lies outside the file";
                return false;
            }
            s.at[b] = static_cast<std::size_t>(at);
            s.bytes[b] = static_cast<std::size_t>(bytes);
        }
        const std::size_t textureCount = get<std::uint32_t>(in, 4 * kTextureCountAt);
        if (textureCount > s.count(kTextures, kTextureSize))
        {
            why = "damaged: more textures than there is room for";
            return false;
        }
        std::array<std::vector<std::uint8_t>, kLumps> lumps;
        const auto same = [&](Block from, Lump to, std::size_t each)
        {
            const std::size_t bytes = s.count(from, each) * each;
            lumps[to].assign(in.begin() + static_cast<std::ptrdiff_t>(s.at[from]),
                             in.begin() + static_cast<std::ptrdiff_t>(s.at[from] + bytes));
        };

        // ---- what is the same in both
        same(kEdges, kLumpEdges, 4);
        same(kSurfEdges, kLumpSurfEdges, 4);
        same(kClipNodes, kLumpClipNodes, sizeof(BspClipNode));
        same(kVisibility, kLumpVisibility, 1);
        same(kLight, kLumpLight, 1);

        // ---- planes (the engine keeps an axis and its signs in a byte each)
        for (std::size_t i = 0; i < s.count(kPlanes, sizeof(BspPlane)); ++i)
        {
            BspPlane plane = get<BspPlane>(in, s.at[kPlanes] + i * sizeof(BspPlane));
            plane.type &= 0xFF;
            for (float &n : plane.normal)
                n += 0.0f; // (no minus nought)
            add(lumps[kLumpPlanes], plane);
        }

        // ---- vertices: a fourth number each, for the console's vector unit
        for (std::size_t i = 0; i < s.count(kVertices, kVertexSize); ++i)
            add(lumps[kLumpVertices], get<BspVertex>(in, s.at[kVertices] + i * kVertexSize));

        // ---- the tree
        for (std::size_t i = 0; i < s.count(kNodes, kNodeSize); ++i)
        {
            const std::size_t at = s.at[kNodes] + i * kNodeSize;
            BspNode node{};
            const std::int64_t plane = s.number(kPlanes, sizeof(BspPlane), get<std::int32_t>(in, at + 12));
            bool ok = plane >= 0;
            node.plane = static_cast<std::int32_t>(plane);
            for (int c = 0; c < 2; ++c)
            {
                const std::int32_t place = get<std::int32_t>(in, at + 48 + 4 * c);
                const std::int64_t under = s.number(kNodes, kNodeSize, place), leaf = s.number(kLeaves, kLeafSize, place);
                ok = ok && (under >= 0 || leaf >= 0) && under <= 32767 && leaf < 32768;
                node.children[c] = static_cast<std::int16_t>(under >= 0 ? under : -1 - leaf);
            }
            if (!ok)
            {
                why = "damaged: a part of its tree leads nowhere";
                return false;
            }
            bounds(in, at + 16, node.mins);
            bounds(in, at + 32, node.maxs);
            node.firstFace = get<std::uint16_t>(in, at + 56);
            node.faceCount = get<std::uint16_t>(in, at + 58);
            add(lumps[kLumpNodes], node);
        }
        for (std::size_t i = 0; i < s.count(kLeaves, kLeafSize); ++i)
        {
            const std::size_t at = s.at[kLeaves] + i * kLeafSize;
            BspLeaf leaf{};
            leaf.contents = get<std::int32_t>(in, at);
            leaf.visOfs = static_cast<std::int32_t>(s.number(kVisibility, 1, get<std::int32_t>(in, at + 48)));
            bounds(in, at + 16, leaf.mins);
            bounds(in, at + 32, leaf.maxs);
            const std::uint32_t first = get<std::uint32_t>(in, at + 52), count = get<std::uint32_t>(in, at + 56);
            if (first > 65535 || count > 65535)
            {
                why = "too large a map: its leaves name more faces than a .bsp can";
                return false;
            }
            leaf.firstMarkSurface = static_cast<std::uint16_t>(first);
            leaf.markSurfaceCount = static_cast<std::uint16_t>(count);
            std::memcpy(leaf.ambientLevel, in.data() + at + 60, 4);
            add(lumps[kLumpLeaves], leaf);
        }
        for (std::size_t i = 0; i < s.count(kMarks, 4); ++i)
        {
            const std::uint32_t face = get<std::uint32_t>(in, s.at[kMarks] + 4 * i);
            if (face > 65535)
            {
                why = "too large a map: more faces than a .bsp can name";
                return false;
            }
            add(lumps[kLumpMarks], static_cast<std::uint16_t>(face));
        }

        // ---- faces, and the table of their textures' axes
        std::map<std::array<std::uint8_t, sizeof(BspTexInfo)>, std::int16_t> known;
        for (std::size_t i = 0; i < s.count(kFaces, kFaceSize); ++i)
        {
            const std::size_t at = s.at[kFaces] + i * kFaceSize;
            BspTexInfo info{};
            std::memcpy(info.vecs, in.data() + at, sizeof info.vecs);
            const std::int64_t texture = s.number(kTextures, kTextureSize, get<std::int32_t>(in, at + 36));
            const std::int64_t plane = s.number(kPlanes, sizeof(BspPlane), get<std::int32_t>(in, at + 44));
            const std::int32_t edges = get<std::int32_t>(in, at + 56);
            if (texture < 0 || texture >= static_cast<std::int64_t>(textureCount) || plane < 0 || plane > 65535 || edges < 0 ||
                edges > 32767)
            {
                why = "damaged: a face of it makes no sense";
                return false;
            }
            const std::int64_t light = s.number(kLight, 1, get<std::int32_t>(in, at + 40));
            info.miptex = static_cast<std::int32_t>(texture);
            // (Sky, water, what is never seen: no light, whatever is said.)
            std::string name(reinterpret_cast<const char *>(in.data()) + s.at[kTextures] + texture * kTextureSize + 16, 16);
            std::transform(name.begin(), name.end(), name.begin(), [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; });
            info.flags = light < 0 && (name[0] == '*' || name[0] == '!' || name.compare(0, 3, "sky") == 0 ||
                                       name.compare(0, 10, "aaatrigger") == 0)
                             ? kTexSpecial
                             : 0;
            std::array<std::uint8_t, sizeof(BspTexInfo)> key;
            std::memcpy(key.data(), &info, sizeof info);
            const auto [entry, fresh] = known.try_emplace(key, static_cast<std::int16_t>(known.size()));
            if (fresh)
            {
                if (known.size() > 32767)
                {
                    why = "too large a map: its textures lie more ways than a .bsp can say";
                    return false;
                }
                add(lumps[kLumpTexInfo], info);
            }
            BspFace face{};
            face.plane = static_cast<std::uint16_t>(plane);
            face.side = static_cast<std::int16_t>(get<std::uint32_t>(in, at + 32) & 1);
            face.firstEdge = get<std::int32_t>(in, at + 52);
            face.edgeCount = static_cast<std::int16_t>(edges);
            face.texInfo = entry->second;
            std::memcpy(face.styles, in.data() + at + 100, 4);
            face.lightOfs = static_cast<std::int32_t>(light);
            add(lumps[kLumpFaces], face);
        }

        // ---- models: the world and its brushes
        for (std::size_t i = 0; i < s.count(kModels, kModelSize); ++i)
        {
            const std::size_t at = s.at[kModels] + i * kModelSize;
            BspModel model{};
            for (int a = 0; a < 3; ++a)
            {
                model.mins[a] = get<float>(in, at + 4 * a);
                model.maxs[a] = get<float>(in, at + 16 + 4 * a);
                model.origin[a] = get<float>(in, at + 32 + 4 * a);
            }
            for (int h = 0; h < kBspHullCount; ++h)
                model.headNode[h] = get<std::int32_t>(in, at + 48 + 4 * h);
            model.visLeafs = get<std::int32_t>(in, at + 64);
            model.firstFace = get<std::int32_t>(in, at + 68);
            model.faceCount = get<std::int32_t>(in, at + 72);
            add(lumps[kLumpModels], model);
        }

        if (!textures(s, textureCount, lumps[kLumpTextures], why))
            return false;
        std::string text(reinterpret_cast<const char *>(in.data()) + s.at[kEntities], s.bytes[kEntities]);
        text.resize(std::min(text.find('\0'), text.size()));
        if (entities)
            text = entities(text);
        lumps[kLumpEntities].assign(text.begin(), text.end());
        lumps[kLumpEntities].push_back(0);

        out.clear();
        add(out, kBspVersion);
        out.resize(4 + 8 * kLumps, 0);
        for (int l = 0; l < kLumps; ++l)
        {
            const std::int32_t where[2] = {static_cast<std::int32_t>(out.size()), static_cast<std::int32_t>(lumps[l].size())};
            std::memcpy(out.data() + 4 + 8 * l, where, sizeof where);
            out.insert(out.end(), lumps[l].begin(), lumps[l].end());
            out.resize((out.size() + 3) & ~std::size_t{3}, 0);
        }
        return true;
    }
} // namespace hlds
