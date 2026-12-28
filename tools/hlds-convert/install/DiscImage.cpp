#include "DiscImage.hpp"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <memory>

#include "hlds/Ps2Disc.hpp"

#ifdef _WIN32
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/stat.h>
#endif

namespace fs = std::filesystem;

namespace hlds::install
{
    namespace
    {
        constexpr std::uint32_t kBlock = 2048;
        constexpr int kMostDepth = 32;
        constexpr std::size_t kMostEntries = 200000;
        constexpr std::uint32_t kMostFolderBytes = 16u << 20;

        std::uint32_t le32(const std::uint8_t *p)
        {
            return static_cast<std::uint32_t>(p[0]) | static_cast<std::uint32_t>(p[1]) << 8 |
                   static_cast<std::uint32_t>(p[2]) << 16 | static_cast<std::uint32_t>(p[3]) << 24;
        }

        /// Days from 1970-01-01 to a date of the (proleptic) Gregorian calendar.
        std::int64_t daysFromCivil(std::int64_t y, unsigned m, unsigned d)
        {
            y -= m <= 2;
            const std::int64_t era = (y >= 0 ? y : y - 399) / 400;
            const unsigned yoe = static_cast<unsigned>(y - era * 400);
            const unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
            const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
            return era * 146097 + static_cast<std::int64_t>(doe) - 719468;
        }

        /// A directory record's date (7 bytes: years since 1900, month, day,
        /// hour, minute, second, and the zone in quarter hours from GMT).
        std::int64_t recordTime(const std::uint8_t *p)
        {
            if (p[1] < 1 || p[1] > 12 || p[2] < 1 || p[2] > 31 || p[3] > 23 || p[4] > 59 || p[5] > 60)
                return 0;
            const std::int64_t days = daysFromCivil(1900 + p[0], p[1], p[2]);
            const int zone = static_cast<std::int8_t>(p[6]);
            return days * 86400 + p[3] * 3600 + p[4] * 60 + p[5] - zone * 15 * 60;
        }

        void appendUtf8(std::string &out, std::uint32_t c)
        {
            if (c < 0x80)
                out += static_cast<char>(c);
            else if (c < 0x800)
            {
                out += static_cast<char>(0xC0 | c >> 6);
                out += static_cast<char>(0x80 | (c & 0x3F));
            }
            else if (c < 0x10000)
            {
                out += static_cast<char>(0xE0 | c >> 12);
                out += static_cast<char>(0x80 | (c >> 6 & 0x3F));
                out += static_cast<char>(0x80 | (c & 0x3F));
            }
            else
            {
                out += static_cast<char>(0xF0 | c >> 18);
                out += static_cast<char>(0x80 | (c >> 12 & 0x3F));
                out += static_cast<char>(0x80 | (c >> 6 & 0x3F));
                out += static_cast<char>(0x80 | (c & 0x3F));
            }
        }

        /// Joliet's names: UCS-2 (UTF-16, big end first).
        std::string fromUcs2(const std::uint8_t *p, std::size_t bytes)
        {
            std::string out;
            for (std::size_t i = 0; i + 1 < bytes; i += 2)
            {
                std::uint32_t c = static_cast<std::uint32_t>(p[i]) << 8 | p[i + 1];
                if (c >= 0xD800 && c < 0xDC00 && i + 3 < bytes)
                {
                    const std::uint32_t low = static_cast<std::uint32_t>(p[i + 2]) << 8 | p[i + 3];
                    if (low >= 0xDC00 && low < 0xE000)
                    {
                        c = 0x10000 + ((c - 0xD800) << 10) + (low - 0xDC00);
                        i += 2;
                    }
                }
                appendUtf8(out, c);
            }
            return out;
        }

        /// A name without its version (";1") -- and, for a plain ISO 9660
        /// one, without the dot of no extension, in lower case: what Linux
        /// shows of it.
        std::string tidy(std::string name, bool plain)
        {
            if (const std::size_t semi = name.find(';'); semi != std::string::npos)
                name.resize(semi);
            if (plain)
            {
                if (!name.empty() && name.back() == '.')
                    name.pop_back();
                for (char &c : name)
                    c = c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
            }
            return name;
        }

        /// A name a folder of this computer's can hold, and nothing else.
        bool fitName(const std::string &name)
        {
            if (name.empty() || name == "." || name == "..")
                return false;
            for (const char c : name)
            {
                if (c == '/' || c == '\\' || c == ':' || c == '\0')
                    return false;
            }
            return true;
        }

        std::string utf8Of(const fs::path &path)
        {
            const std::u8string text = path.u8string();
            return std::string(text.begin(), text.end());
        }

        fs::path pathOf(const std::string &utf8)
        {
            return fs::path(std::u8string(utf8.begin(), utf8.end()));
        }

        std::int64_t timeOf(const fs::path &path)
        {
#ifdef _WIN32
            WIN32_FILE_ATTRIBUTE_DATA data;
            if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &data))
                return -1;
            const std::uint64_t ticks =
                static_cast<std::uint64_t>(data.ftLastWriteTime.dwHighDateTime) << 32 | data.ftLastWriteTime.dwLowDateTime;
            return static_cast<std::int64_t>(ticks / 10000000ull) - 11644473600ll;
#else
            struct stat st;
            if (stat(path.c_str(), &st) != 0)
                return -1;
            return static_cast<std::int64_t>(st.st_mtime);
#endif
        }

        bool setTime(const fs::path &path, std::int64_t time)
        {
#ifdef _WIN32
            HANDLE file = CreateFileW(path.c_str(), FILE_WRITE_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                                      OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
            if (file == INVALID_HANDLE_VALUE)
                return false;
            const std::uint64_t ticks = static_cast<std::uint64_t>(time + 11644473600ll) * 10000000ull;
            FILETIME when;
            when.dwLowDateTime = static_cast<DWORD>(ticks);
            when.dwHighDateTime = static_cast<DWORD>(ticks >> 32);
            const bool ok = SetFileTime(file, nullptr, &when, &when) != 0;
            CloseHandle(file);
            return ok;
#else
            struct timespec times[2];
            times[0].tv_sec = times[1].tv_sec = static_cast<time_t>(time);
            times[0].tv_nsec = times[1].tv_nsec = 0;
            return utimensat(AT_FDCWD, path.c_str(), times, 0) == 0;
#endif
        }

        /// The nearest folder of `path` that is there (for its free space).
        fs::path existing(fs::path path)
        {
            std::error_code ec;
            while (!path.empty() && !fs::exists(path, ec))
            {
                const fs::path up = path.parent_path();
                if (up == path)
                    break;
                path = up;
            }
            return path;
        }

        struct ToCopy
        {
            fs::path rel;
            std::uint64_t size = 0;
            std::int64_t time = 0;
        };

        bool gather(const DiscImage &image, const fs::path &dir, std::vector<ToCopy> &out)
        {
            std::vector<SourceEntry> entries;
            if (!image.list(dir, entries))
                return false;
            for (const SourceEntry &entry : entries)
            {
                const fs::path rel = dir / entry.name;
                if (entry.dir)
                {
                    if (!gather(image, rel, out))
                        return false;
                }
                else
                {
                    out.push_back({rel, entry.size, entry.time});
                }
            }
            return true;
        }
    } // namespace

    bool DiscImage::readBytes(std::uint64_t at, void *out, std::size_t size) const
    {
        std::lock_guard<std::mutex> hold(lock_);
        auto *to = static_cast<char *>(out);
        while (size > 0)
        {
            const std::uint64_t block = at / kBlock;
            const std::uint32_t within = static_cast<std::uint32_t>(at % kBlock);
            // (Plain 2048-byte sectors: all of it in one read.)
            const std::size_t piece =
                sectorBytes_ == kBlock ? size : std::min<std::size_t>(size, kBlock - within);
            const std::uint64_t from = block * sectorBytes_ + sectorSkip_ + within;
            if (from + piece > fileSize_)
                return false;
            in_.clear();
            in_.seekg(static_cast<std::streamoff>(from));
            if (!in_.read(to, static_cast<std::streamsize>(piece)))
                return false;
            to += piece;
            at += piece;
            size -= piece;
        }
        return true;
    }

    bool DiscImage::open(const fs::path &file, std::string &why)
    {
        file_ = file;
        nodes_.clear();
        visited_.clear();
        rockRidge_ = joliet_ = false;
        suspSkip_ = 0;
        std::error_code ec;
        fileSize_ = fs::file_size(file, ec);
        in_.close();
        in_.open(file, std::ios::binary);
        if (ec || !in_)
        {
            why = "That file cannot be read.";
            return false;
        }
        // The first volume descriptor is at block 16: of 2048 bytes, or of a
        // raw CD's 2352 (its data after a 16-byte head, or 24 for mode 2).
        std::uint8_t sector[kBlock];
        bool found = false;
        for (const auto &[bytes, skip] : {std::pair{2048u, 0u}, std::pair{2352u, 16u}, std::pair{2352u, 24u}})
        {
            sectorBytes_ = bytes;
            sectorSkip_ = skip;
            if (readBytes(16ull * kBlock, sector, kBlock) && std::memcmp(sector + 1, "CD001", 5) == 0)
            {
                found = true;
                break;
            }
        }
        if (!found)
        {
            sectorBytes_ = kBlock;
            sectorSkip_ = 0;
            for (std::uint64_t block = 16; block < 32; ++block)
            {
                if (!readBytes(block * kBlock, sector, kBlock))
                    break;
                if (std::memcmp(sector + 1, "BEA01", 5) == 0 || std::memcmp(sector + 1, "NSR02", 5) == 0 ||
                    std::memcmp(sector + 1, "NSR03", 5) == 0)
                {
                    why = "This disc image has only a UDF file system, which the converter does not read. Open it "
                          "with your system so that it shows as a disc (double-click it on Windows or macOS; on Linux, "
                          "udisksctl loop-setup -r -f <file>), then choose that disc.";
                    return false;
                }
            }
            why = "That is not a disc image (no ISO 9660 file system in it).";
            return false;
        }

        // The volume descriptors: the primary, and Joliet's if there is one.
        std::uint8_t primary[kBlock] = {}, joliet[kBlock] = {};
        bool havePrimary = false;
        for (std::uint64_t block = 16; block < 16 + 64; ++block)
        {
            if (!readBytes(block * kBlock, sector, kBlock) || std::memcmp(sector + 1, "CD001", 5) != 0)
                break;
            if (sector[0] == 255)
                break;
            if (sector[0] == 1 && !havePrimary)
            {
                std::memcpy(primary, sector, kBlock);
                havePrimary = true;
            }
            else if (sector[0] == 2 && !joliet_ && sector[88] == '%' && sector[89] == '/' &&
                     (sector[90] == '@' || sector[90] == 'C' || sector[90] == 'E'))
            {
                std::memcpy(joliet, sector, kBlock);
                joliet_ = true;
            }
        }
        if (!havePrimary)
        {
            why = "This disc image has no primary volume descriptor: it is damaged.";
            return false;
        }
        if ((primary[128] | primary[129] << 8) != kBlock)
        {
            why = "This disc image's blocks are not 2048 bytes: it is not one the converter reads.";
            return false;
        }
        key_ = 14695981039346656037ull;
        const auto mix = [&](const std::uint8_t *p, std::size_t n)
        {
            for (std::size_t i = 0; i < n; ++i)
            {
                key_ ^= p[i];
                key_ *= 1099511628211ull;
            }
        };
        mix(primary, kBlock);
        if (joliet_)
            mix(joliet, kBlock);
        for (int i = 0; i < 8; ++i)
        {
            const std::uint8_t b = static_cast<std::uint8_t>(fileSize_ >> (8 * i));
            mix(&b, 1);
        }

        // Rock Ridge: the root's own record ("."), first in its folder, says
        // so (SUSP's "SP"), and how much each record's area skips.
        const std::uint32_t rootAt = le32(primary + 156 + 2);
        {
            std::uint8_t first[256] = {};
            if (readBytes(static_cast<std::uint64_t>(rootAt) * kBlock, first, sizeof(first)) && first[0] >= 34 + 7 &&
                first[32] == 1)
            {
                const std::uint8_t *su = first + 34;
                if (su[0] == 'S' && su[1] == 'P' && su[2] == 7 && su[4] == 0xBE && su[5] == 0xEF)
                {
                    rockRidge_ = true;
                    suspSkip_ = su[6];
                }
            }
        }
        // (Rock Ridge's names are on the primary tree; Joliet's on its own.)
        if (rockRidge_)
            joliet_ = false;
        const std::uint8_t *root = joliet_ ? joliet : primary;
        nodes_.push_back(Node{});
        nodes_[0].dir = true;
        if (!readTree(0, le32(root + 156 + 2), le32(root + 156 + 10), 0, why))
        {
            nodes_.clear();
            return false;
        }
        return true;
    }

    bool DiscImage::readTree(std::uint32_t node, std::uint32_t extent, std::uint32_t bytes, int depth, std::string &why)
    {
        if (depth > kMostDepth)
        {
            why = "This disc image's folders go too deep: it is damaged.";
            return false;
        }
        // (A folder that is its own child, or another's: read once.)
        if (std::find(visited_.begin(), visited_.end(), extent) != visited_.end())
            return true;
        visited_.push_back(extent);
        if (bytes > kMostFolderBytes ||
            (static_cast<std::uint64_t>(extent) + (bytes + kBlock - 1) / kBlock) * sectorBytes_ > fileSize_)
        {
            why = "This disc image is damaged or cut short (a folder lies past its end).";
            return false;
        }
        std::vector<std::uint8_t> data(bytes);
        if (bytes > 0 && !readBytes(static_cast<std::uint64_t>(extent) * kBlock, data.data(), bytes))
        {
            why = "This disc image cannot be read: it is damaged or cut short.";
            return false;
        }
        struct Sub
        {
            std::uint32_t node, extent, bytes;
        };
        std::vector<Sub> subs;
        bool continuing = false; // (the last record said more extents of it follow)
        for (std::uint32_t at = 0; at < bytes;)
        {
            const std::uint8_t length = data[at];
            if (length == 0)
            {
                at = (at / kBlock + 1) * kBlock; // (records never cross a block)
                continue;
            }
            const std::uint8_t *r = data.data() + at;
            if (length < 34 || at + length > bytes || 33u + r[32] > length)
            {
                why = "This disc image has a damaged folder.";
                return false;
            }
            at += length;
            const std::uint8_t nameBytes = r[32];
            const std::uint8_t flags = r[25];
            if (nameBytes == 1 && (r[33] == 0 || r[33] == 1))
                continue; // ("." and "..")
            if (flags & 0x04)
                continue; // (an associated file: a Mac's resource fork)
            bool isDir = (flags & 0x02) != 0;
            std::uint32_t where = le32(r + 2) + r[1];
            std::string name;
            if (rockRidge_)
            {
                bool relocated = false;
                std::vector<std::uint8_t> area;
                std::uint32_t from = 33 + nameBytes + ((nameBytes & 1) == 0 ? 1 : 0) + suspSkip_;
                if (from < length)
                    area.assign(r + from, r + length);
                for (int hops = 0; hops < 16 && !area.empty(); ++hops)
                {
                    std::vector<std::uint8_t> next;
                    for (std::size_t e = 0; e + 4 <= area.size();)
                    {
                        const std::uint8_t *p = area.data() + e;
                        const std::uint8_t entryBytes = p[2];
                        if (entryBytes < 4 || e + entryBytes > area.size())
                            break;
                        if (p[0] == 'N' && p[1] == 'M' && entryBytes >= 5 && (p[4] & 0x06) == 0)
                            name.append(reinterpret_cast<const char *>(p + 5), entryBytes - 5);
                        else if (p[0] == 'C' && p[1] == 'L' && entryBytes >= 12)
                        {
                            isDir = true;
                            where = le32(p + 4);
                        }
                        else if (p[0] == 'R' && p[1] == 'E')
                            relocated = true;
                        else if (p[0] == 'C' && p[1] == 'E' && entryBytes >= 28)
                        {
                            const std::uint64_t block = le32(p + 4), offset = le32(p + 12), size = le32(p + 20);
                            if (size > 0 && size <= kBlock * 4)
                            {
                                next.resize(size);
                                if (!readBytes(block * kBlock + offset, next.data(), size))
                                    next.clear();
                            }
                        }
                        else if (p[0] == 'S' && p[1] == 'T')
                            break;
                        e += entryBytes;
                    }
                    area.swap(next);
                }
                if (relocated)
                    continue; // (its true place names it, by a "CL")
            }
            if (name.empty())
            {
                if (joliet_)
                    name = tidy(fromUcs2(r + 33, nameBytes), false);
                else
                    name = tidy(std::string(reinterpret_cast<const char *>(r + 33), nameBytes), !rockRidge_);
            }
            if (!fitName(name))
                continue;
            const std::uint32_t size = le32(r + 10);
            if (!isDir && (static_cast<std::uint64_t>(where) + (size + kBlock - 1) / kBlock) * sectorBytes_ > fileSize_)
            {
                why = "This disc image is damaged or cut short (" + name + " lies past its end).";
                return false;
            }
            // A file of more than one extent: each is a record of the same
            // name, all but the last saying more follow.
            if (continuing && !isDir && !nodes_[node].children.empty())
            {
                Node &last = nodes_[nodes_[node].children.back()];
                if (!last.dir && last.name == name)
                {
                    last.extents.push_back({static_cast<std::uint64_t>(where) * kBlock, size});
                    last.size += size;
                    continuing = (flags & 0x80) != 0;
                    continue;
                }
            }
            continuing = (flags & 0x80) != 0;
            if (nodes_.size() >= kMostEntries)
            {
                why = "This disc image holds too many files.";
                return false;
            }
            Node child;
            child.name = std::move(name);
            child.dir = isDir;
            child.time = recordTime(r + 18);
            if (!isDir)
            {
                child.size = size;
                child.extents.push_back({static_cast<std::uint64_t>(where) * kBlock, size});
            }
            const std::uint32_t index = static_cast<std::uint32_t>(nodes_.size());
            nodes_.push_back(std::move(child));
            nodes_[node].children.push_back(index);
            if (isDir)
                subs.push_back({index, where, size});
        }
        for (const Sub &sub : subs)
        {
            if (!readTree(sub.node, sub.extent, sub.bytes, depth + 1, why))
                return false;
        }
        return true;
    }

    const DiscImage::Node *DiscImage::find(const fs::path &path) const
    {
        if (nodes_.empty())
            return nullptr;
        const Node *at = &nodes_[0];
        for (const fs::path &part : path.relative_path())
        {
            const std::string want = utf8Of(part);
            if (want.empty() || want == ".")
                continue;
            if (!at->dir)
                return nullptr;
            const Node *next = nullptr;
            for (const std::uint32_t child : at->children)
            {
                if (nodes_[child].name == want)
                {
                    next = &nodes_[child];
                    break;
                }
            }
            if (next == nullptr)
                return nullptr;
            at = next;
        }
        return at;
    }

    bool DiscImage::list(const fs::path &dir, std::vector<SourceEntry> &out) const
    {
        out.clear();
        const Node *node = find(dir);
        if (node == nullptr || !node->dir)
            return false;
        for (const std::uint32_t child : node->children)
        {
            const Node &c = nodes_[child];
            out.push_back({pathOf(c.name), c.dir, c.size, c.time});
        }
        return true;
    }

    bool DiscImage::read(const fs::path &path, std::uint64_t at, void *out, std::size_t size, std::string &why) const
    {
        const Node *node = find(path);
        if (node == nullptr || node->dir || at + size > node->size)
        {
            why = utf8Of(path) + ": not in the disc image";
            return false;
        }
        auto *to = static_cast<std::uint8_t *>(out);
        for (const Extent &extent : node->extents)
        {
            if (size == 0)
                break;
            if (at >= extent.size)
            {
                at -= extent.size;
                continue;
            }
            const std::size_t piece = static_cast<std::size_t>(std::min<std::uint64_t>(size, extent.size - at));
            if (!readBytes(extent.at + at, to, piece))
            {
                why = utf8Of(path) + ": cannot be read from the disc image";
                return false;
            }
            to += piece;
            size -= piece;
            at = 0;
        }
        return true;
    }

    fs::path copyFolder(const DiscImage &image, const fs::path &cache)
    {
        char name[32];
        std::snprintf(name, sizeof(name), "disc-%016llx", static_cast<unsigned long long>(image.key()));
        return cache / name;
    }

    bool copyGame(const DiscImage &image, const GameFolder &game, const fs::path &folder, const CopyProgress &progress,
                  const std::atomic<bool> *cancel, GameFolder &out, std::string &why)
    {
        // (An image of the valve folder itself: its copy is a "valve" folder,
        // as the converter knows the game by its folder's name.)
        const fs::path under = game.valve.empty() ? fs::path("valve") : fs::path();
        std::vector<ToCopy> files;
        for (const fs::path &dir : foldersToCopy(image, game))
        {
            if (!gather(image, dir, files))
            {
                why = utf8Of(dir) + ": not in the disc image";
                return false;
            }
        }
        // What is there already, the same as the image's, is kept.
        std::uint64_t all = 0, needed = 0;
        std::vector<bool> have(files.size());
        for (std::size_t i = 0; i < files.size(); ++i)
        {
            const fs::path to = folder / under / files[i].rel;
            std::error_code ec;
            have[i] = fs::is_regular_file(to, ec) && fs::file_size(to, ec) == files[i].size && !ec &&
                      timeOf(to) == files[i].time;
            all += files[i].size;
            if (!have[i])
                needed += files[i].size;
        }
        if (needed > 0)
        {
            std::error_code ec;
            const fs::space_info space = fs::space(existing(folder), ec);
            constexpr std::uint64_t kMargin = 64ull << 20;
            if (!ec && space.available < needed + kMargin)
            {
                char text[256];
                std::snprintf(text, sizeof(text),
                              "Not enough room on this computer to copy the game off the disc image: it needs "
                              "%llu MB, and %llu MB are free.",
                              static_cast<unsigned long long>((needed + kMargin) >> 20),
                              static_cast<unsigned long long>(space.available >> 20));
                why = text;
                return false;
            }
        }
        constexpr std::size_t kPiece = 1u << 20;
        auto buffer = std::make_unique<std::uint8_t[]>(kPiece);
        std::uint64_t done = 0;
        for (std::size_t i = 0; i < files.size(); ++i)
        {
            const ToCopy &file = files[i];
            const fs::path to = folder / under / file.rel;
            if (progress)
                progress(done, all, utf8Of(file.rel));
            if (have[i])
            {
                done += file.size;
                continue;
            }
            std::error_code ec;
            fs::create_directories(to.parent_path(), ec);
            fs::path temp = to;
            temp += ".part";
            std::ofstream write(temp, std::ios::binary | std::ios::trunc);
            if (!write)
            {
                why = "Cannot write " + utf8Of(temp);
                return false;
            }
            for (std::uint64_t at = 0; at < file.size;)
            {
                if (cancel != nullptr && cancel->load())
                {
                    write.close();
                    fs::remove(temp, ec);
                    why = "Stopped.";
                    return false;
                }
                const std::size_t piece = static_cast<std::size_t>(std::min<std::uint64_t>(kPiece, file.size - at));
                if (!image.read(file.rel, at, buffer.get(), piece, why))
                {
                    write.close();
                    fs::remove(temp, ec);
                    return false;
                }
                if (!write.write(reinterpret_cast<const char *>(buffer.get()), static_cast<std::streamsize>(piece)))
                {
                    write.close();
                    fs::remove(temp, ec);
                    why = "Cannot write " + utf8Of(to) + ": is the disk full?";
                    return false;
                }
                at += piece;
                done += piece;
                if (progress && piece == kPiece)
                    progress(done, all, utf8Of(file.rel));
            }
            write.close();
            if (!write || !setTime(temp, file.time))
            {
                fs::remove(temp, ec);
                why = "Cannot write " + utf8Of(to);
                return false;
            }
            fs::remove(to, ec);
            fs::rename(temp, to, ec);
            if (ec)
            {
                fs::remove(temp, ec);
                why = "Cannot write " + utf8Of(to);
                return false;
            }
        }
        if (progress)
            progress(all, all, std::string());
        out = checkGame(folder / under / game.valve);
        out.image = image.file();
        if (!out.ok)
        {
            why = out.why;
            return false;
        }
        return true;
    }

    namespace
    {
        /// The PlayStation 2 disc's files, `root` its folder in the image.
        class ImageFiles final : public Ps2Source
        {
        public:
            ImageFiles(const DiscImage &image, fs::path root) : image_(image), root_(std::move(root)) {}
            bool find(const std::string &name, std::uint64_t &size) const override
            {
                fs::path at;
                return found(name, at, size);
            }
            bool read(const std::string &name, std::uint64_t from, void *out, std::size_t size,
                      std::string &why) const override
            {
                fs::path at;
                std::uint64_t whole = 0;
                if (!found(name, at, whole))
                {
                    why = name + ": not in the disc image";
                    return false;
                }
                return image_.read(at, from, out, size, why);
            }

        private:
            bool found(const std::string &name, fs::path &at, std::uint64_t &size) const
            {
                at = root_;
                bool file = false;
                for (const fs::path &part : fs::path(name))
                {
                    std::vector<SourceEntry> entries;
                    image_.list(at, entries);
                    const std::string want = lowerName(part);
                    const auto it = std::find_if(entries.begin(), entries.end(),
                                                 [&](const SourceEntry &e) { return lowerName(e.name) == want; });
                    if (it == entries.end())
                        return false;
                    at /= it->name;
                    file = !it->dir;
                    size = it->size;
                }
                return file;
            }
            const DiscImage &image_;
            fs::path root_;
        };

        bool unpacked(const Ps2Source &disc, const fs::path &cache, const CopyProgress &progress,
                      const std::atomic<bool> *cancel, GameFolder &out, std::string &why)
        {
            if (!isPs2Disc(disc))
            {
                why = "This looks like the PlayStation 2 disc, but Half-Life's maps are not on it.";
                return false;
            }
            const Ps2Progress each = [&](std::size_t done, std::size_t all, const std::string &name)
            {
                if (progress)
                    progress(done, all, name);
            };
            fs::path valve;
            if (!unpackedPs2(disc, cache, each, cancel, valve, why))
                return false;
            out = checkGame(valve);
            why = out.why;
            return out.ok;
        }

        /// The image a .cue names: its first FILE, beside it. `file` itself
        /// if it is no .cue.
        fs::path imageOf(const fs::path &file)
        {
            if (lowerName(file.extension()) != ".cue")
                return file;
            std::ifstream in(file);
            for (std::string line; std::getline(in, line);)
            {
                const std::size_t word = line.find_first_not_of(" \t\xEF\xBB\xBF");
                if (word == std::string::npos || line.compare(word, 5, "FILE ") != 0)
                    continue;
                const std::size_t open = line.find('"'), close = line.rfind('"');
                if (open == std::string::npos || close <= open)
                    break;
                const std::string name = line.substr(open + 1, close - open - 1);
                const fs::path named = file.parent_path() / fs::path(std::u8string(name.begin(), name.end())).filename();
                std::error_code ec;
                if (fs::is_regular_file(named, ec))
                    return named;
                break;
            }
            // (Renamed since: the .bin of its own name.)
            return fs::path(file).replace_extension(".bin");
        }
    } // namespace

    bool unpackGame(const GameFolder &game, const fs::path &cache, const CopyProgress &progress,
                    const std::atomic<bool> *cancel, GameFolder &out, std::string &why)
    {
        return unpacked(Ps2Folder(game.valve), cache, progress, cancel, out, why);
    }

    bool gameFromImage(const fs::path &given, const fs::path &cache, const CopyProgress &progress,
                       const std::atomic<bool> *cancel, GameFolder &out, std::string &why)
    {
        const fs::path file = imageOf(given);
        DiscImage image;
        if (!image.open(file, why))
            return false;
        const std::vector<GameFolder> games = searchTree(image, fs::path(), 8, 4000);
        if (!games.empty() && games.front().onDisc)
        {
            const bool done = unpacked(ImageFiles(image, games.front().valve), cache, progress, cancel, out, why);
            out.image = image.file();
            return done;
        }
        if (games.empty())
        {
            why = "No Half-Life on this disc image: it has no \"valve\" folder with the game's maps in it.";
            return false;
        }
        return copyGame(image, games.front(), copyFolder(image, cache), progress, cancel, out, why);
    }

    bool looksLikeImage(const fs::path &file)
    {
        const std::string extension = lowerName(file.extension());
        return extension == ".iso" || extension == ".img" || extension == ".bin" || extension == ".cue";
    }
} // namespace hlds::install
