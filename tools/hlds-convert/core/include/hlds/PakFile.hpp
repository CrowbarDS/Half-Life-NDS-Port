#pragma once

// Pak archives (pak0.pak, pak1.pak, ...): where a mod such as They Hunger
// keeps its maps, models and sounds instead of loose in its folder.
//
// A pak is a "PACK" header (where its table is, and how long), the files'
// bytes, and the table: 64 bytes a file, its name (56 bytes, NUL-ended,
// with forward slashes), where it starts and how long it is.
//
// The engine looks for a file loose in the game's folder first, then in its
// paks from the highest number down. The converter reads a folder of files,
// so a game folder with paks is read through a copy of it (unpackedGame):
// what is loose and what is in the paks, each name the one the engine would
// find, in a folder of its own named as the game's.

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace hlds
{
    struct PakEntry
    {
        std::string name; ///< as the pak has it: forward slashes, any case
        std::uint32_t offset = 0;
        std::uint32_t size = 0;
    };

    class PakFile
    {
    public:
        /// Reads the table; false, and why, if it is not a pak this can read.
        bool open(const std::filesystem::path &path, std::string &why);

        const std::vector<PakEntry> &entries() const { return entries_; }
        bool read(const PakEntry &entry, std::vector<std::uint8_t> &out, std::string &why) const;
        const std::filesystem::path &path() const { return path_; }

    private:
        std::filesystem::path path_;
        std::uint64_t fileSize_ = 0;
        std::vector<PakEntry> entries_;
    };

    /// The game folder's paks (pakN.pak, any case), the one the engine looks
    /// in first first: the highest number. Empty if it has none.
    std::vector<std::filesystem::path> gamePaks(const std::filesystem::path &gameDir);

    /// Where this user's programs keep what they can make again ($XDG_CACHE_HOME
    /// or ~/.cache, ~/Library/Caches on macOS, %LOCALAPPDATA% on Windows), with
    /// "hlds-convert/gamefiles" under it. Empty if the system says none.
    std::filesystem::path defaultGameCache();

    /// The folder the converter reads `gameDir` from: `gameDir` itself if it
    /// has no paks. Else a copy of it under `cache` -- a folder for each
    /// game folder (by its whole path), holding one named as `gameDir` is --
    /// of every file the engine would find there: each loose file, and each
    /// of the paks' that none loose nor in a higher pak hides. Every name in
    /// the copy is in small letters; each file has the time of the file or
    /// the pak it came from. What is there already and the same (size and
    /// time) is kept, so only what changed is copied again, and what the
    /// game no longer has is taken away. The game's programs (dlls, cl_dlls)
    /// are left out. False, and why, if a pak cannot be read or the copy
    /// written.
    bool unpackedGame(const std::filesystem::path &gameDir, const std::filesystem::path &cache,
                      std::filesystem::path &out, std::string &why);
} // namespace hlds
