#pragma once

// A disc image (.iso, or a .bin/.img of raw CD sectors) with a copy of the
// game on it: its ISO 9660 file system read with no help from the system,
// and the game's folders copied off it into a folder of this computer's,
// where the converter reads them as it reads any other.
//
// Names come from Rock Ridge if the image has it, else from Joliet, else are
// the plain ISO 9660 ones lower-cased, their ";1" taken off (as Linux shows
// them). An image with only UDF on it is not read: the system can open it
// as a disc, and the disc is then found as any other.

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string>
#include <vector>

#include "GameSource.hpp"
#include "Install.hpp"

namespace hlds::install
{
    class DiscImage final : public GameSource
    {
    public:
        /// Reads the image's folders; false, and why (a sentence for the
        /// player), if it is not one this can read.
        bool open(const std::filesystem::path &file, std::string &why);

        /// (Paths are from the image's root: "" or "Half-Life/valve".)
        bool list(const std::filesystem::path &dir, std::vector<SourceEntry> &out) const override;
        /// `size` bytes of the file `path`, from `at`.
        bool read(const std::filesystem::path &path, std::uint64_t at, void *out, std::size_t size,
                  std::string &why) const;

        /// The same for the same image wherever it is, whatever it is called.
        std::uint64_t key() const { return key_; }
        const std::filesystem::path &file() const { return file_; }

    private:
        struct Extent
        {
            std::uint64_t at = 0, size = 0; ///< in the image's 2048-byte blocks' bytes
        };
        struct Node
        {
            std::string name; ///< UTF-8
            bool dir = false;
            std::uint64_t size = 0;
            std::int64_t time = 0;
            std::vector<Extent> extents;
            std::vector<std::uint32_t> children;
        };

        bool readBytes(std::uint64_t at, void *out, std::size_t size) const;
        bool readTree(std::uint32_t node, std::uint32_t extent, std::uint32_t bytes, int depth, std::string &why);
        const Node *find(const std::filesystem::path &path) const;

        std::filesystem::path file_;
        mutable std::ifstream in_;
        mutable std::mutex lock_;
        std::uint64_t fileSize_ = 0;
        std::uint32_t sectorBytes_ = 2048, sectorSkip_ = 0; ///< raw CD sectors: 2352 and 16 or 24
        bool rockRidge_ = false, joliet_ = false;
        std::uint32_t suspSkip_ = 0;
        std::uint64_t key_ = 0;
        std::vector<Node> nodes_;
        std::vector<std::uint32_t> visited_;
    };

    /// Where the copy of `image`'s game goes, under `cache`.
    std::filesystem::path copyFolder(const DiscImage &image, const std::filesystem::path &cache);

    /// `game` (found in `image`: searchTree) copied into `folder`, with the
    /// expansions and translations beside it (foldersToCopy), each at its
    /// place under the image's root: what is there already and the same
    /// (size and time) is kept, so a stopped copy carries on.
    /// Each file keeps the image's time, which a converted map is known by.
    /// `out` is then the copy, as checkGame sees it.
    bool copyGame(const DiscImage &image, const GameFolder &game, const std::filesystem::path &folder,
                  const CopyProgress &progress, const std::atomic<bool> *cancel, GameFolder &out, std::string &why);

    /// All of it: `file` opened, its game found, copied into `cache` (unless
    /// it was before), and that copy into `out`. A .cue is taken for the
    /// image it names; a PlayStation 2 disc's game is unpacked straight off
    /// the image.
    bool gameFromImage(const std::filesystem::path &file, const std::filesystem::path &cache,
                       const CopyProgress &progress, const std::atomic<bool> *cancel, GameFolder &out,
                       std::string &why);

    /// A game still on its PlayStation 2 disc (GameFolder::onDisc), found in
    /// a folder of this computer's -- its files copied there, or the disc
    /// itself -- unpacked under `cache` (hlds/Ps2Disc.hpp) into `out`.
    bool unpackGame(const GameFolder &game, const std::filesystem::path &cache, const CopyProgress &progress,
                    const std::atomic<bool> *cancel, GameFolder &out, std::string &why);

    /// Whether `file` looks like a disc image (by its name only).
    bool looksLikeImage(const std::filesystem::path &file);
} // namespace hlds::install
