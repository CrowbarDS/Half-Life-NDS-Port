#pragma once

// A demo played from a guest's own SD card (HlDlStore.hpp) keeps its progress
// there too: the files a host would keep for it, called and laid out as the
// host has them (HlDemoSave.hpp, HlDemoSlots.hpp), in a folder a demo, beside
// the hosts' -- it goes on whichever host sent the demo. Not encrypted: there
// is nothing of the game's in it.
//
// A file is written a block a frame, next to the last, and takes its place
// once it is whole; a slot's save then has the maps left so far copied beside
// it, one a step. `Card` is what the store is given, with `rename` and `size`.
//
// The host tests run it on a card whose power goes.

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "HlDemoSlots.hpp"
#include "HlDlCache.hpp"
#include "HlManifest.hpp"

namespace hldata
{
    template <class Card>
    struct DlSaves
    {
        static constexpr std::uint32_t kBlock = 16 * 1024;
        static constexpr int kPath = 64;
        using Path = char[kPath];

        Card *card = nullptr;
        int group = 0;

        void begin(Card &on, int demo)
        {
            card = &on;
            group = demo;
            writing_ = 0;
            Path path;
            std::snprintf(path, sizeof(path), "%s/saves", kDlFolder);
            card->folder(path);
            std::snprintf(path, sizeof(path), "%s/saves/%s", kDlFolder, kAirGroupNames[group]);
            card->folder(path);
        }

        /// How long a file is; -1: there is none.
        int size(std::uint32_t what)
        {
            Path path;
            return card->size(named(path, 0, what));
        }
        bool read(std::uint32_t what, std::uint8_t *to, int bytes)
        {
            Path path;
            return card->read(named(path, 0, what), to, bytes) == bytes;
        }

        /// The next of file `what`'s writing, `data` all of it: true once it
        /// is there and all that goes with it done -- or, the card not taking
        /// it, once it is given up (`good` says), the last one left as it was.
        bool step(std::uint32_t what, const std::uint8_t *data, std::uint32_t bytes, bool &good)
        {
            Path path, fresh;
            named(path, 0, what);
            named(fresh, 0, what, ".new");
            good = true;
            if (writing_ != what)
            {
                writing_ = what;
                at_ = 0;
                map_ = -1;
                if (!demoFileAllowed(group, what) || !card->create(fresh))
                    return failed(fresh, good);
            }
            if (map_ < 0)
            {
                const std::uint32_t some = bytes - at_ < kBlock ? bytes - at_ : kBlock;
                if (some > 0 && !card->append(data + at_, some))
                {
                    card->close();
                    return failed(fresh, good);
                }
                at_ += some;
                if (at_ < bytes)
                    return false;
                if (!card->close())
                    return failed(fresh, good);
                card->remove(path);
                if (!card->rename(fresh, path))
                    return failed(fresh, good);
                if (!demoSlotFile(what))
                    return over();
                map_ = 0;
                folder(path, 1 + static_cast<int>(what - kDemoFileSlot1));
                card->folder(path);
                return false;
            }
            const char *map = map_ < kDemoMapsMost ? netDemoMaps(group)[map_] : nullptr;
            if (map == nullptr)
                return over();
            const int slot = 1 + static_cast<int>(what - kDemoFileSlot1);
            copy(0, nameHash(map), slot, nameHash(map));
            ++map_;
            return false;
        }

        /// Slot n is to be loaded: the maps it was made with are the run's
        /// again, and its save the one that is gone on from.
        bool back(int n)
        {
            const std::uint32_t save = kDemoFileSlot1 + static_cast<std::uint32_t>(n);
            if (n < 0 || n >= kDemoSlots || size(save) < 0)
                return false;
            Path path;
            card->remove(named(path, 0, kDemoFileArrival));
            const char *const *maps = netDemoMaps(group);
            for (int m = 0; m < kDemoMapsMost && maps[m] != nullptr; ++m)
                copy(1 + n, nameHash(maps[m]), 0, nameHash(maps[m]));
            return copy(0, save, 0, kDemoFileAuto);
        }
        /// Begun again, or over: the run let go. Its slots stay.
        void again()
        {
            Path path;
            card->remove(named(path, 0, kDemoFileAuto));
            card->remove(named(path, 0, kDemoFileArrival));
            const char *const *maps = netDemoMaps(group);
            for (int m = 0; m < kDemoMapsMost && maps[m] != nullptr; ++m)
                card->remove(named(path, 0, nameHash(maps[m])));
        }
        /// What slot n holds, in a word (HlDemoSave.hpp's demoSlotPlace...).
        std::uint16_t word(int n)
        {
            const int bytes = size(kDemoFileSlot1 + static_cast<std::uint32_t>(n));
            auto *data = bytes >= static_cast<int>(kSaveHeadBytes) ? static_cast<std::uint8_t *>(std::malloc(static_cast<std::size_t>(bytes))) : nullptr;
            if (data == nullptr)
                return 0;
            SaveHeading heading;
            const bool good = read(kDemoFileSlot1 + static_cast<std::uint32_t>(n), data, bytes) &&
                              readSaveHeading(data, kSaveHeadBytes, heading) == kSaveGood;
            std::free(data);
            return good ? demoSlotWordOf(heading, group) : 0;
        }

    private:
        std::uint32_t writing_ = 0, at_ = 0;
        int map_ = -1; ///< a slot's save written: the next of its maps to copy

        /// The folder of the run (0), or of slot `of`'s maps.
        void folder(Path &out, int of) const
        {
            std::snprintf(out, sizeof(out), of == 0 ? "%s/saves/%s" : "%s/saves/%s/s%d", kDlFolder, kAirGroupNames[group], of);
        }
        const char *named(Path &out, int of, std::uint32_t what, const char *after = "") const
        {
            Path in;
            folder(in, of);
            std::snprintf(out, sizeof(out), "%.40s/%08lx%s", in, static_cast<unsigned long>(what), after);
            return out;
        }
        bool over()
        {
            writing_ = 0;
            return true;
        }
        bool failed(const char *fresh, bool &good)
        {
            good = false;
            card->remove(fresh);
            return over();
        }
        /// A whole copy -- or, nothing to copy, nothing there either.
        bool copy(int fromSlot, std::uint32_t from, int toSlot, std::uint32_t to)
        {
            Path source, path, fresh;
            named(source, fromSlot, from);
            named(path, toSlot, to);
            named(fresh, toSlot, to, ".new");
            const int bytes = card->size(source);
            if (bytes < 0 || bytes > static_cast<int>(kDemoFileMost))
            {
                card->remove(path);
                return false;
            }
            auto *data = static_cast<std::uint8_t *>(std::malloc(bytes > 0 ? static_cast<std::size_t>(bytes) : 1));
            bool good = data != nullptr && card->read(source, data, bytes) == bytes && card->write(fresh, data, bytes);
            std::free(data);
            if (good)
            {
                card->remove(path);
                good = card->rename(fresh, path);
            }
            if (!good)
                card->remove(fresh);
            return good;
        }
    };
} // namespace hldata
