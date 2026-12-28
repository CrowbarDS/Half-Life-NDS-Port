#pragma once

// The PlayStation 2 Half-Life's disc: Half-Life itself as that console has it,
// and Decay, which was made for it. All of its files are made into the PC
// game's kinds, once, in a folder of this computer's -- "valve" and "decay"
// side by side, as a PC has its games -- and the converter then reads those
// as it reads any other copy.
//
// On the disc they are in pak archives (PakFile.hpp's), some of them packed
// whole with zlib after four bytes that say how long they come to. What each
// kind of file is made of: maps, Ps2Map.hpp; models, Ps2Model.hpp; pictures,
// Ps2Picture.hpp. Sounds and texts are the PC's own kinds already.

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

#include "HlGame.hpp"

namespace hlds
{
    /// Where the disc's files are read: a folder of its files, or an image of
    /// it. Names are from its root, "VALVE/PAK0.PAK", in any mix of cases.
    class Ps2Source
    {
    public:
        virtual ~Ps2Source() = default;
        /// How long the file is; false if there is none.
        virtual bool find(const std::string &name, std::uint64_t &size) const = 0;
        /// `size` bytes of it, from `at`. (By several threads at once.)
        virtual bool read(const std::string &name, std::uint64_t at, void *out, std::size_t size,
                          std::string &why) const = 0;
    };

    /// The disc's files copied into (or mounted as) a folder.
    class Ps2Folder final : public Ps2Source
    {
    public:
        explicit Ps2Folder(std::filesystem::path root) : root_(std::move(root)) {}
        bool find(const std::string &name, std::uint64_t &size) const override;
        bool read(const std::string &name, std::uint64_t at, void *out, std::size_t size,
                  std::string &why) const override;

    private:
        std::filesystem::path path(const std::string &name) const;
        std::filesystem::path root_;
    };

    /// Whether it is that disc: Half-Life's archive is there, with the
    /// console's maps in it. (Not by the disc's number: another country's
    /// would do as well.)
    bool isPs2Disc(const Ps2Source &disc);

    /// How far it is: files done, of how many, and the one just made.
    using Ps2Progress = std::function<void(std::size_t, std::size_t, const std::string &)>;

    /// The disc's games as the PC has them, in a folder of their own under
    /// `cache` (the same one for the same disc, from an image or a folder);
    /// `valve` is Half-Life's in it, and "decay" is beside that. Made once:
    /// what is there and whole is not made again. False, and why, if the disc
    /// cannot be read, the copy written, or `cancel` was set.
    bool unpackedPs2(const Ps2Source &disc, const std::filesystem::path &cache, const Ps2Progress &progress,
                     const std::atomic<bool> *cancel, std::filesystem::path &valve, std::string &why);

    /// Whether `gameDir` is a game unpackedPs2 made.
    bool isPs2Copy(const std::filesystem::path &gameDir);
    /// Whether what is being cooked was made for a PlayStation 2: that
    /// version's maps and models, and all of Decay's. Their models have far
    /// more triangles than the PC's, and simpler versions of their own beside
    /// them; and no other Half-Life map has their wall units.
    inline bool madeForPs2()
    {
        return hldata::activeGame == hldata::kGameDecay || hldata::activeEdition == hldata::kEditionPs2;
    }

    /// The name the converter knows a map of the disc's Decay by: the PC
    /// version's ("ht01accident": "dy_accident1"). Any other name as it is.
    std::string ps2MapName(const std::string &name);
} // namespace hlds
