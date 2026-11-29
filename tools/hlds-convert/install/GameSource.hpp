#pragma once

// Where the game may be read from: a folder of this computer's (a mounted
// disc among them), or a disc image (DiscImage.hpp). The installer's search
// only lists folders, so that is all a source has to do for it.

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace hlds::install
{
    struct SourceEntry
    {
        std::filesystem::path name; ///< the entry's own name, no folder
        bool dir = false;
        std::uint64_t size = 0;
        std::int64_t time = 0; ///< seconds since 1970 (UTC); 0 if not known
    };

    class GameSource
    {
    public:
        virtual ~GameSource() = default;
        /// What `dir` holds, into `out`; false if it is no folder.
        virtual bool list(const std::filesystem::path &dir, std::vector<SourceEntry> &out) const = 0;
    };

    /// The computer's own folders.
    class FolderSource final : public GameSource
    {
    public:
        bool list(const std::filesystem::path &dir, std::vector<SourceEntry> &out) const override;
    };

    /// `name` lower-cased (ASCII only), as UTF-8: how names are compared.
    std::string lowerName(const std::filesystem::path &name);
} // namespace hlds::install
