#pragma once

// A demo's three save slots, kept by the host with the rest of a console's
// progress (HlDemoSave.hpp). A slot is the save the console sent up, and a
// copy of the states of the maps it had left when it was made: loading it
// puts those back as the run's own, so the maps it goes back to are as they
// were then. Beginning a demo again lets the run go, not the slots.
//
// Plain files in a folder (the host's card; a test's): the host's own, so
// none of this is in a program a demo is sent to.

#include <dirent.h>
#include <sys/stat.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#include "HlDemoSave.hpp"
#include "HlSave.hpp"

namespace hldata
{
    /// A file of a console's progress that is a map's state (not one of its
    /// saves, nor one being written): eight hex digits, a map's name's hash.
    inline bool demoMapFile(const char *name)
    {
        if (std::strlen(name) != 8)
            return false;
        char *end = nullptr;
        const unsigned long what = std::strtoul(name, &end, 16);
        return *end == 0 && !demoSlotFile(static_cast<std::uint32_t>(what)) && what != kDemoFileAuto &&
               what != kDemoFileArrival;
    }
    /// A file beginning again lets go of: all but the slots' saves.
    inline bool demoRunFile(const char *name)
    {
        if (name[0] == '.')
            return false;
        char *end = nullptr;
        const unsigned long what = std::strtoul(name, &end, 16);
        return !(std::strlen(name) == 8 && *end == 0 && demoSlotFile(static_cast<std::uint32_t>(what)));
    }

    namespace detail
    {
        inline std::string demoName(std::uint32_t what)
        {
            char name[12];
            std::snprintf(name, sizeof(name), "%08lx", static_cast<unsigned long>(what));
            return name;
        }
        /// Slot n's folder of map states, in the console's (`folder` ends in '/').
        inline std::string demoSlotFolder(const std::string &folder, int n) { return folder + "s" + char('1' + n) + "/"; }
        /// A whole copy of `from` at `to`, or `to` as it was.
        inline bool demoCopy(const std::string &from, const std::string &to)
        {
            std::FILE *in = std::fopen(from.c_str(), "rb");
            if (in == nullptr)
                return false;
            const std::string fresh = to + ".new";
            std::FILE *out = std::fopen(fresh.c_str(), "wb");
            bool good = out != nullptr;
            char piece[1024];
            while (good)
            {
                const std::size_t got = std::fread(piece, 1, sizeof(piece), in);
                if (got == 0)
                    break;
                good = std::fwrite(piece, 1, got, out) == got;
            }
            good = good && std::ferror(in) == 0;
            std::fclose(in);
            if (out != nullptr)
                good = std::fclose(out) == 0 && good;
            if (good)
            {
                std::remove(to.c_str());
                good = std::rename(fresh.c_str(), to.c_str()) == 0;
            }
            if (!good)
                std::remove(fresh.c_str());
            return good;
        }
        /// The maps' states in `from`, copied into `to` (whose own are let go
        /// first). False if one would not copy.
        inline bool demoCopyMaps(const std::string &from, const std::string &to)
        {
            if (DIR *dir = opendir(to.c_str()))
            {
                while (const dirent *entry = readdir(dir))
                {
                    if (demoMapFile(entry->d_name))
                        std::remove((to + entry->d_name).c_str());
                }
                closedir(dir);
            }
            bool good = true;
            if (DIR *dir = opendir(from.c_str()))
            {
                while (const dirent *entry = readdir(dir))
                {
                    if (demoMapFile(entry->d_name))
                        good = demoCopy(from + entry->d_name, to + entry->d_name) && good;
                }
                closedir(dir);
            }
            return good;
        }
    } // namespace detail

    /// Slot n's save has come up (it is in `folder`): the maps left so far
    /// go with it.
    inline bool demoSlotKeep(const std::string &folder, int n)
    {
        const std::string slot = detail::demoSlotFolder(folder, n);
        mkdir(slot.substr(0, slot.size() - 1).c_str(), 0777);
        return detail::demoCopyMaps(folder, slot);
    }

    /// Slot n is to be loaded: its maps become the run's, and its save the
    /// run's own (what CONTINUE goes on from; the arrival save, of another
    /// time, let go). False, and nothing touched, if there is no such slot.
    inline bool demoSlotBack(const std::string &folder, int n)
    {
        const std::string save = folder + detail::demoName(kDemoFileSlot1 + static_cast<std::uint32_t>(n));
        std::FILE *there = std::fopen(save.c_str(), "rb");
        if (there == nullptr)
            return false;
        std::fclose(there);
        std::remove((folder + detail::demoName(kDemoFileArrival)).c_str());
        const bool maps = detail::demoCopyMaps(detail::demoSlotFolder(folder, n), folder);
        return detail::demoCopy(save, folder + detail::demoName(kDemoFileAuto)) && maps;
    }

    /// What a console is told of slot n (NetEventType::DemoHave): 0 none;
    /// else kDemoSlotHeld, the demo's map it is on (its place, + 1) and the
    /// minutes played.
    inline std::uint16_t demoSlotWord(const std::string &folder, int n, int group)
    {
        const std::string save = folder + detail::demoName(kDemoFileSlot1 + static_cast<std::uint32_t>(n));
        std::FILE *file = std::fopen(save.c_str(), "rb");
        if (file == nullptr)
            return 0;
        std::uint8_t head[kSaveHeadBytes];
        const std::size_t got = std::fread(head, 1, sizeof(head), file);
        std::fclose(file);
        SaveHeading heading;
        if (readSaveHeading(head, got, heading) != kSaveGood)
            return 0;
        int place = 0;
        const char *const *maps = netDemoMaps(group);
        for (int m = 0; m < kDemoMapsMost && maps[m] != nullptr; ++m)
            place = std::strcmp(maps[m], heading.map) == 0 ? m + 1 : place;
        const std::uint32_t minutes = heading.playSeconds / 60;
        return static_cast<std::uint16_t>(kDemoSlotHeld | place << 10 | (minutes < 1023 ? minutes : 1023));
    }
} // namespace hldata
