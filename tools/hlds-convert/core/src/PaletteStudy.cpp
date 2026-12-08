#include "hlds/PaletteStudy.hpp"
#include "hlds/NumberText.hpp"

#include <algorithm>
#include <cstdio>
#include <unordered_map>

#include "hlds/TextureBudget.hpp"

namespace hlds
{
    namespace
    {
        /// An entry: the colours a block reads, and how many.
        struct Key
        {
            std::uint64_t colours = 0; ///< colour i in bits 16*i
            int count = 0;
            bool operator==(const Key &other) const { return colours == other.colours && count == other.count; }
        };
        struct KeyHash
        {
            std::size_t operator()(const Key &k) const
            {
                return static_cast<std::size_t>((k.colours ^ (k.colours >> 29)) * 0x9E3779B97F4A7C15ull) ^
                       static_cast<std::size_t>(k.count);
            }
        };

        /// How many colours a block of this mode reads.
        int coloursRead(int mode) { return mode == 2 ? 4 : mode == 0 ? 3 : 2; }
        /// ... and how many it takes of a palette laid out in steps of two.
        int slotsOf(int count) { return count == 2 ? 2 : 4; }

        std::uint16_t colourAt(const std::vector<std::uint8_t> &palette, std::size_t i)
        {
            return static_cast<std::uint16_t>(palette[i * 2] | (palette[i * 2 + 1] << 8));
        }

        bool wellFormed(const CookedTexture &t, std::string &error)
        {
            const std::size_t blocks = static_cast<std::size_t>(t.width / 4) * (t.height / 4);
            if (t.format != TextureFormat::Tex4x4 || t.width <= 0 || t.height <= 0 || (t.width & 3) ||
                (t.height & 3) || t.index.size() != blocks * 2 || (t.palette.size() & 1))
            {
                error = "not a well-formed 4x4 texture";
                return false;
            }
            return true;
        }

        /// The entry block `b` of `t` reads, or false if it reads outside.
        bool entryOf(const CookedTexture &t, std::size_t b, Key &key, int &mode)
        {
            const unsigned word = t.index[b * 2] | (t.index[b * 2 + 1] << 8);
            mode = static_cast<int>(word >> 14);
            const std::size_t at = static_cast<std::size_t>(word & 0x3FFF) * 2;
            key.count = coloursRead(mode);
            key.colours = 0;
            if (at + key.count > t.palette.size() / 2)
                return false;
            for (int c = 0; c < key.count; ++c)
                key.colours |= static_cast<std::uint64_t>(colourAt(t.palette, at + c)) << (16 * c);
            return true;
        }

        std::uint32_t pairOf(std::uint16_t a, std::uint16_t b) { return a | (static_cast<std::uint32_t>(b) << 16); }

        std::size_t rounded(std::size_t bytes) { return (bytes + 3) & ~static_cast<std::size_t>(3); }

        /// PoolMode::Palettes: the largest palettes first, so that a smaller
        /// one may be found inside; each at an even place, its blocks'
        /// offsets moved by where it went.
        bool wholePalettes(const std::vector<const CookedTexture *> &textures, PalettePool &pool)
        {
            // (A palette of an odd count is made even with a colour that
            // matches nothing: no block reads it.)
            constexpr std::uint32_t kPad = 0x10000;
            std::vector<std::vector<std::uint32_t>> lists(textures.size());
            std::vector<std::size_t> order(textures.size());
            for (std::size_t t = 0; t < textures.size(); ++t)
            {
                const std::vector<std::uint8_t> &p = textures[t]->palette;
                for (std::size_t c = 0; c < p.size() / 2; ++c)
                    lists[t].push_back(colourAt(p, c));
                if (lists[t].size() & 1)
                    lists[t].push_back(kPad);
                order[t] = t;
            }
            std::stable_sort(order.begin(), order.end(),
                             [&](std::size_t a, std::size_t b) { return lists[a].size() > lists[b].size(); });

            std::vector<std::uint32_t> colours;
            std::unordered_map<std::uint64_t, std::vector<std::uint32_t>> pairAt; // (even places)
            auto pairKey = [](std::uint32_t a, std::uint32_t b) { return a | (static_cast<std::uint64_t>(b) << 17); };
            std::vector<std::uint32_t> base(textures.size(), 0);
            for (std::size_t t : order)
            {
                const std::vector<std::uint32_t> &list = lists[t];
                if (list.empty())
                    continue;
                bool found = false;
                const auto first = pairAt.find(pairKey(list[0], list[1]));
                if (first != pairAt.end())
                    for (std::uint32_t at : first->second)
                        if (at + list.size() <= colours.size() &&
                            std::equal(list.begin(), list.end(), colours.begin() + at))
                        {
                            base[t] = at;
                            found = true;
                            break;
                        }
                if (!found)
                {
                    // As far over the end as matches (whole pairs).
                    std::size_t over = std::min(colours.size(), list.size() - 2) & ~static_cast<std::size_t>(1);
                    for (; over > 0; over -= 2)
                        if (std::equal(list.begin(), list.begin() + static_cast<std::ptrdiff_t>(over),
                                       colours.end() - static_cast<std::ptrdiff_t>(over)))
                            break;
                    base[t] = static_cast<std::uint32_t>(colours.size() - over);
                    const std::size_t from = colours.size();
                    colours.insert(colours.end(), list.begin() + static_cast<std::ptrdiff_t>(over), list.end());
                    // (Pairs that now begin at an even place, including any
                    // that straddle the old end.)
                    for (std::size_t at = from >= 2 ? from - 2 : 0; at + 1 < colours.size(); at += 2)
                        pairAt[pairKey(colours[at], colours[at + 1])].push_back(static_cast<std::uint32_t>(at));
                }
            }

            pool.palette.resize(colours.size() * 2);
            for (std::size_t c = 0; c < colours.size(); ++c)
            {
                const std::uint16_t v = colours[c] == kPad ? 0 : static_cast<std::uint16_t>(colours[c]);
                pool.palette[c * 2] = static_cast<std::uint8_t>(v);
                pool.palette[c * 2 + 1] = static_cast<std::uint8_t>(v >> 8);
            }
            pool.index.resize(textures.size());
            for (std::size_t t = 0; t < textures.size(); ++t)
            {
                const CookedTexture &tex = *textures[t];
                std::vector<std::uint8_t> &index = pool.index[t];
                index = tex.index;
                for (std::size_t b = 0; b < index.size() / 2; ++b)
                {
                    const unsigned word = tex.index[b * 2] | (tex.index[b * 2 + 1] << 8);
                    const std::uint32_t offset = base[t] / 2 + (word & 0x3FFF);
                    if (offset > 0x3FFF)
                        pool.offsetsFit = false;
                    const unsigned rewritten = (word & 0xC000) | (offset & 0x3FFF);
                    index[b * 2] = static_cast<std::uint8_t>(rewritten);
                    index[b * 2 + 1] = static_cast<std::uint8_t>(rewritten >> 8);
                }
            }
            return true;
        }
    } // namespace

    bool buildPalettePool(const std::vector<const CookedTexture *> &textures, PoolMode mode, PalettePool &pool,
                          std::string &error)
    {
        const bool sharePairs = mode == PoolMode::EntriesAndPairs;
        pool = PalettePool();
        // Every block's entry, and the distinct ones in the order first met.
        std::unordered_map<Key, int, KeyHash> idOf;
        std::vector<Key> keys;
        std::vector<std::vector<int>> blockIds(textures.size());
        for (std::size_t t = 0; t < textures.size(); ++t)
        {
            const CookedTexture &tex = *textures[t];
            if (!wellFormed(tex, error))
                return false;
            const std::size_t blocks = tex.index.size() / 2;
            blockIds[t].resize(blocks);
            std::unordered_map<unsigned, char> offsets; // (this texture's entries: an offset and a size)
            for (std::size_t b = 0; b < blocks; ++b)
            {
                Key key;
                int blockMode = 0;
                if (!entryOf(tex, b, key, blockMode))
                {
                    error = "a block reads outside its palette";
                    return false;
                }
                const unsigned word = tex.index[b * 2] | (tex.index[b * 2 + 1] << 8);
                if (offsets.emplace((word & 0x3FFF) * 8 + static_cast<unsigned>(key.count), 1).second)
                    ++pool.entries;
                const auto found = idOf.emplace(key, static_cast<int>(keys.size()));
                if (found.second)
                    keys.push_back(key);
                blockIds[t][b] = found.first->second;
            }
        }
        pool.distinct = static_cast<int>(keys.size());
        if (mode == PoolMode::Palettes)
            return wholePalettes(textures, pool);

        // Where each distinct entry goes, in colours from the base (even).
        std::vector<std::uint32_t> at(keys.size(), 0);
        std::vector<std::uint16_t> colours;
        auto append = [&](const Key &key)
        {
            const std::uint32_t start = static_cast<std::uint32_t>(colours.size());
            for (int c = 0; c < slotsOf(key.count); ++c)
                colours.push_back(c < key.count ? static_cast<std::uint16_t>(key.colours >> (16 * c)) : 0);
            return start;
        };
        if (!sharePairs)
        {
            for (std::size_t k = 0; k < keys.size(); ++k)
                at[k] = append(keys[k]);
        }
        else
        {
            // Fours first, then threes (which may be a placed four's start),
            // then pairs (which may be either half of what is placed).
            std::unordered_map<std::uint64_t, std::uint32_t> threeAt;
            std::unordered_map<std::uint32_t, std::uint32_t> pairAt;
            for (std::size_t k = 0; k < keys.size(); ++k)
            {
                if (keys[k].count != 4)
                    continue;
                at[k] = append(keys[k]);
                threeAt.emplace(keys[k].colours & 0xFFFFFFFFFFFFull, at[k]);
                pairAt.emplace(pairOf(colours[at[k]], colours[at[k] + 1]), at[k]);
                pairAt.emplace(pairOf(colours[at[k] + 2], colours[at[k] + 3]), at[k] + 2);
            }
            for (std::size_t k = 0; k < keys.size(); ++k)
            {
                if (keys[k].count != 3)
                    continue;
                const auto found = threeAt.find(keys[k].colours);
                if (found != threeAt.end())
                {
                    at[k] = found->second;
                    continue;
                }
                at[k] = append(keys[k]);
                threeAt.emplace(keys[k].colours, at[k]);
                pairAt.emplace(pairOf(colours[at[k]], colours[at[k] + 1]), at[k]);
            }
            for (std::size_t k = 0; k < keys.size(); ++k)
            {
                if (keys[k].count != 2)
                    continue;
                const std::uint32_t pair = static_cast<std::uint32_t>(keys[k].colours);
                const auto found = pairAt.find(pair);
                if (found != pairAt.end())
                {
                    at[k] = found->second;
                    continue;
                }
                at[k] = append(keys[k]);
                pairAt.emplace(pair, at[k]);
            }
        }

        pool.palette.resize(colours.size() * 2);
        for (std::size_t c = 0; c < colours.size(); ++c)
        {
            pool.palette[c * 2] = static_cast<std::uint8_t>(colours[c]);
            pool.palette[c * 2 + 1] = static_cast<std::uint8_t>(colours[c] >> 8);
        }
        pool.index.resize(textures.size());
        for (std::size_t t = 0; t < textures.size(); ++t)
        {
            const CookedTexture &tex = *textures[t];
            std::vector<std::uint8_t> &index = pool.index[t];
            index = tex.index;
            for (std::size_t b = 0; b < blockIds[t].size(); ++b)
            {
                const unsigned word = tex.index[b * 2] | (tex.index[b * 2 + 1] << 8);
                const std::uint32_t offset = at[blockIds[t][b]] / 2;
                if (offset > 0x3FFF)
                    pool.offsetsFit = false;
                const unsigned rewritten = (word & 0xC000) | (offset & 0x3FFF);
                index[b * 2] = static_cast<std::uint8_t>(rewritten);
                index[b * 2 + 1] = static_cast<std::uint8_t>(rewritten >> 8);
            }
        }
        return true;
    }

    bool poolDecodesSame(const std::vector<const CookedTexture *> &textures, const PalettePool &pool,
                         std::string &error)
    {
        if (!pool.offsetsFit)
        {
            error = "the pool is beyond what 14 bits of offset reach";
            return false;
        }
        for (std::size_t t = 0; t < textures.size(); ++t)
        {
            CookedTexture through = *textures[t];
            through.palette = pool.palette;
            through.index = pool.index[t];
            RgbaImage own, pooled;
            if (!decodeTexture(*textures[t], own, error) || !decodeTexture(through, pooled, error))
                return false;
            if (own.rgba != pooled.rgba)
            {
                error = "a texture draws otherwise through the pool";
                return false;
            }
        }
        return true;
    }

    namespace
    {
        PaletteFigures figuresOf(const std::vector<const CookedTexture *> &textures, std::string &error)
        {
            PaletteFigures f;
            f.textures = static_cast<int>(textures.size());
            if (textures.empty())
                return f;
            for (const CookedTexture *t : textures)
                f.todayBytes += rounded(t->palette.size());
            PalettePool whole, entries;
            if (!buildPalettePool(textures, PoolMode::Palettes, whole, error) ||
                !buildPalettePool(textures, PoolMode::EntriesAndPairs, entries, error))
                return f;
            f.poolBytes = whole.palette.size();
            f.entryBytes = entries.palette.size();
            f.entries = whole.entries;
            f.distinct = whole.distinct;
            f.offsetsFit = whole.offsetsFit;
            if (f.offsetsFit)
            {
                std::string why;
                f.checked = true;
                f.lossless = poolDecodesSame(textures, whole, why) &&
                             (!entries.offsetsFit || poolDecodesSame(textures, entries, why));
                if (!f.lossless && error.empty())
                    error = why;
            }
            return f;
        }

        double kb(std::size_t bytes) { return static_cast<double>(bytes) / 1024.0; }
    } // namespace

    PaletteStudy studyPalettes(const std::vector<PaletteStudyTexture> &textures, std::size_t otherTextureBytes,
                               std::size_t lazyBytes)
    {
        PaletteStudy study;
        // (The classes as a DS has them: a DSi's own skins are in its pool alone.)
        for (int c = 0; c < static_cast<int>(PaletteClass::Count); ++c)
        {
            std::vector<const CookedTexture *> of;
            for (const PaletteStudyTexture &t : textures)
                if (static_cast<int>(t.kind) == c && t.ds)
                    of.push_back(&t.texture);
            study.byClass[c] = figuresOf(of, study.error);
        }
        std::vector<const CookedTexture *> ds, dsi;
        for (const PaletteStudyTexture &t : textures)
        {
            if (t.kind == PaletteClass::Coloured)
                continue;
            if (t.ds)
                ds.push_back(&t.texture);
            if (t.dsi)
                dsi.push_back(&t.texture);
        }
        study.wholeDs = figuresOf(ds, study.error);
        study.wholeDsi = figuresOf(dsi, study.error);
        study.lazyBytes = lazyBytes;
        study.otherBytes = otherTextureBytes + static_cast<std::size_t>(kSpriteColourBudget) * 2 + lazyBytes + 512 +
                           study.byClass[static_cast<int>(PaletteClass::Coloured)].todayBytes;
        study.done = true;
        return study;
    }

    std::string paletteStudyLine(const PaletteStudy &s)
    {
        if (!s.done)
            return {};
        const PaletteFigures &st = s.byClass[static_cast<int>(PaletteClass::Streamed)];
        const PaletteFigures &wo = s.byClass[static_cast<int>(PaletteClass::World)];
        const PaletteFigures &sk = s.byClass[static_cast<int>(PaletteClass::Sky)];
        const PaletteFigures &mo = s.byClass[static_cast<int>(PaletteClass::Skin)];
        const std::size_t room = paletteRoom(s);
        const std::size_t resident = wo.todayBytes + sk.todayBytes + mo.todayBytes;
        auto fit = [&](std::size_t need)
        {
            char text[48];
            if (need <= room)
                std::snprintf(text, sizeof(text), "fits, %s KB spare", fixedText(kb(room - need), 1).c_str());
            else
                std::snprintf(text, sizeof(text), "%s KB SHORT", fixedText(kb(need - room), 1).c_str());
            return std::string(text);
        };
        const bool fitAll = s.wholeDs.offsetsFit && s.wholeDsi.offsetsFit;
        const bool lossless = s.wholeDs.lossless && s.wholeDsi.lossless && st.lossless;
        // (Each number with a '.', whatever the locale: hlds/NumberText.hpp.)
        auto k = [&](std::size_t bytes) { return fixedText(kb(bytes), 1); };
        char line[640];
        std::snprintf(line, sizeof(line),
                      "  palettes (4x4, DS): %s KB today (streamed %s, world %s, sky %s, skins %s); "
                      "one pool %s KB (entry by entry %s); streamed alone %s -> %s; DSi %s -> %s; "
                      "room %s KB: whole pool %s; streamed pool beside today's resident %s%s%s\n",
                      k(s.wholeDs.todayBytes).c_str(), k(st.todayBytes).c_str(), k(wo.todayBytes).c_str(),
                      k(sk.todayBytes).c_str(), k(mo.todayBytes).c_str(), k(s.wholeDs.poolBytes).c_str(),
                      k(s.wholeDs.entryBytes).c_str(), k(st.todayBytes).c_str(), k(st.poolBytes).c_str(),
                      k(s.wholeDsi.todayBytes).c_str(), k(s.wholeDsi.poolBytes).c_str(), k(room).c_str(),
                      fit(s.wholeDs.poolBytes).c_str(), fit(st.poolBytes + resident).c_str(),
                      fitAll ? "" : "; offsets beyond 14 bits, not decoded",
                      lossless ? "" : "; NOT LOSSLESS");
        std::string out = line;
        if (!s.error.empty())
            out += "  palettes: " + s.error + "\n";
        return out;
    }

    std::string paletteStudyCsvHeader()
    {
        return "map,textures,today,streamed_today,world_today,sky_today,skin_today,coloured_today,pool,entry_pool,"
               "streamed_pool,dsi_today,dsi_pool,other,room,whole_fits,streamed_fits,offsets_fit,checked,lossless\n";
    }

    std::string paletteStudyCsvRow(const std::string &map, const PaletteStudy &s)
    {
        if (!s.done)
            return {};
        const auto &c = s.byClass;
        const std::size_t room = paletteRoom(s);
        const std::size_t resident = c[static_cast<int>(PaletteClass::World)].todayBytes +
                                     c[static_cast<int>(PaletteClass::Sky)].todayBytes +
                                     c[static_cast<int>(PaletteClass::Skin)].todayBytes;
        const PaletteFigures &st = c[static_cast<int>(PaletteClass::Streamed)];
        char row[512];
        std::snprintf(row, sizeof(row), "%s,%d,%zu,%zu,%zu,%zu,%zu,%zu,%zu,%zu,%zu,%zu,%zu,%zu,%zu,%d,%d,%d,%d,%d\n",
                      map.c_str(), s.wholeDs.textures, s.wholeDs.todayBytes, st.todayBytes,
                      c[static_cast<int>(PaletteClass::World)].todayBytes,
                      c[static_cast<int>(PaletteClass::Sky)].todayBytes,
                      c[static_cast<int>(PaletteClass::Skin)].todayBytes,
                      c[static_cast<int>(PaletteClass::Coloured)].todayBytes, s.wholeDs.poolBytes,
                      s.wholeDs.entryBytes, st.poolBytes, s.wholeDsi.todayBytes, s.wholeDsi.poolBytes, s.otherBytes,
                      room, s.wholeDs.poolBytes <= room ? 1 : 0, st.poolBytes + resident <= room ? 1 : 0,
                      s.wholeDs.offsetsFit && s.wholeDsi.offsetsFit ? 1 : 0,
                      s.wholeDs.checked && s.wholeDsi.checked ? 1 : 0,
                      s.wholeDs.lossless && s.wholeDsi.lossless ? 1 : 0);
        return row;
    }
} // namespace hlds
