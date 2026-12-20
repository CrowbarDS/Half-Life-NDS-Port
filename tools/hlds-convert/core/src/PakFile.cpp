#include "hlds/PakFile.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <system_error>

namespace fs = std::filesystem;

namespace hlds
{
    namespace
    {
        constexpr std::size_t kEntryBytes = 64;
        constexpr std::size_t kNameBytes = 56;

        std::uint32_t le32(const unsigned char *p)
        {
            return static_cast<std::uint32_t>(p[0]) | static_cast<std::uint32_t>(p[1]) << 8 |
                   static_cast<std::uint32_t>(p[2]) << 16 | static_cast<std::uint32_t>(p[3]) << 24;
        }

        std::string lowered(std::string text)
        {
            for (char &c : text)
                c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            return text;
        }

        /// `name` as a path under the copy: forward slashes, small letters;
        /// empty if it would lead out of it (a part that is "..", a root, a
        /// drive) or names nothing.
        std::string safeName(std::string name)
        {
            std::replace(name.begin(), name.end(), '\\', '/');
            name = lowered(name);
            if (name.empty() || name.front() == '/' || name.find(':') != std::string::npos)
                return std::string();
            for (std::size_t from = 0; from <= name.size();)
            {
                const std::size_t slash = std::min(name.find('/', from), name.size());
                const std::string part = name.substr(from, slash - from);
                if (part.empty() || part == "." || part == "..")
                    return std::string();
                from = slash + 1;
            }
            return name;
        }

        /// N of pakN.pak (any case); -1 for any other name.
        int pakNumber(const fs::path &file)
        {
            const std::string name = lowered(file.filename().string());
            if (name.size() < 8 || name.compare(0, 3, "pak") != 0 || name.compare(name.size() - 4, 4, ".pak") != 0)
                return -1;
            const std::string digits = name.substr(3, name.size() - 7);
            if (digits.empty() || digits.size() > 4 ||
                !std::all_of(digits.begin(), digits.end(), [](char c) { return c >= '0' && c <= '9'; }))
                return -1;
            return std::atoi(digits.c_str());
        }

        /// Where one file of the copy comes from.
        struct Source
        {
            fs::path file;             ///< the loose file, or the pak
            const PakEntry *entry = nullptr; ///< in the pak; none: loose
            const PakFile *pak = nullptr;
            std::uint64_t size = 0;
            fs::file_time_type time;
        };

        bool writeCopy(const fs::path &to, const Source &from, std::string &why)
        {
            std::error_code ec;
            fs::create_directories(to.parent_path(), ec);
            if (ec)
            {
                why = "cannot make the folder " + to.parent_path().string() + ": " + ec.message();
                return false;
            }
            fs::path part = to;
            part += ".part";
            if (from.entry == nullptr)
            {
                if (!fs::copy_file(from.file, part, fs::copy_options::overwrite_existing, ec))
                {
                    why = "cannot copy " + from.file.string() + ": " + ec.message();
                    return false;
                }
            }
            else
            {
                std::vector<std::uint8_t> bytes;
                if (!from.pak->read(*from.entry, bytes, why))
                    return false;
                std::ofstream out(part, std::ios::binary | std::ios::trunc);
                out.write(reinterpret_cast<const char *>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
                out.close();
                if (!out)
                {
                    why = "cannot write " + part.string();
                    fs::remove(part, ec);
                    return false;
                }
            }
            fs::last_write_time(part, from.time, ec);
            if (!ec)
                fs::rename(part, to, ec);
            if (ec)
            {
                why = "cannot write " + to.string() + ": " + ec.message();
                fs::remove(part, ec);
                return false;
            }
            return true;
        }
    } // namespace

    bool PakFile::open(const fs::path &path, std::string &why)
    {
        path_ = path;
        entries_.clear();
        std::ifstream in(path, std::ios::binary);
        if (!in)
        {
            why = "cannot open " + path.string();
            return false;
        }
        in.seekg(0, std::ios::end);
        fileSize_ = static_cast<std::uint64_t>(in.tellg());
        in.seekg(0);
        unsigned char head[12];
        if (!in.read(reinterpret_cast<char *>(head), sizeof head) || std::memcmp(head, "PACK", 4) != 0)
        {
            why = path.filename().string() + " is not a pak archive";
            return false;
        }
        const std::uint32_t at = le32(head + 4), length = le32(head + 8);
        if (length % kEntryBytes != 0 || static_cast<std::uint64_t>(at) + length > fileSize_)
        {
            why = path.filename().string() + " is damaged: its table is not where it says";
            return false;
        }
        std::vector<unsigned char> table(length);
        in.seekg(at);
        if (length != 0 && !in.read(reinterpret_cast<char *>(table.data()), length))
        {
            why = "cannot read " + path.string();
            return false;
        }
        entries_.reserve(length / kEntryBytes);
        for (std::size_t i = 0; i < length; i += kEntryBytes)
        {
            const unsigned char *row = table.data() + i;
            PakEntry entry;
            entry.name.assign(reinterpret_cast<const char *>(row), strnlen(reinterpret_cast<const char *>(row), kNameBytes));
            entry.offset = le32(row + kNameBytes);
            entry.size = le32(row + kNameBytes + 4);
            if (static_cast<std::uint64_t>(entry.offset) + entry.size > fileSize_)
            {
                why = path.filename().string() + " is damaged: " + entry.name + " runs past its end";
                return false;
            }
            entries_.push_back(std::move(entry));
        }
        return true;
    }

    bool PakFile::read(const PakEntry &entry, std::vector<std::uint8_t> &out, std::string &why) const
    {
        std::ifstream in(path_, std::ios::binary);
        out.resize(entry.size);
        in.seekg(entry.offset);
        if (!in || (entry.size != 0 && !in.read(reinterpret_cast<char *>(out.data()), entry.size)))
        {
            why = "cannot read " + entry.name + " from " + path_.string();
            return false;
        }
        return true;
    }

    std::vector<fs::path> gamePaks(const fs::path &gameDir)
    {
        std::vector<std::pair<int, fs::path>> found;
        std::error_code ec;
        for (auto it = fs::directory_iterator(gameDir, ec); !ec && it != fs::directory_iterator(); it.increment(ec))
        {
            const int n = pakNumber(it->path());
            if (n >= 0 && it->is_regular_file(ec))
                found.emplace_back(n, it->path());
        }
        std::sort(found.begin(), found.end(), [](const auto &a, const auto &b) { return a.first > b.first; });
        std::vector<fs::path> out;
        for (auto &one : found)
            out.push_back(std::move(one.second));
        return out;
    }

    fs::path defaultGameCache()
    {
        const auto env = [](const char *name) -> fs::path
        {
            const char *value = std::getenv(name);
            return value != nullptr && value[0] != 0 ? fs::path(value) : fs::path();
        };
#if defined(_WIN32)
        fs::path base = env("LOCALAPPDATA");
#elif defined(__APPLE__)
        const fs::path home = env("HOME");
        fs::path base = home.empty() ? fs::path() : home / "Library" / "Caches";
#else
        fs::path base = env("XDG_CACHE_HOME");
        if (base.empty() || !base.is_absolute())
        {
            const fs::path home = env("HOME");
            base = home.empty() ? fs::path() : home / ".cache";
        }
#endif
        return base.empty() ? fs::path() : base / "hlds-convert" / "gamefiles";
    }

    bool unpackedGame(const fs::path &gameDir, const fs::path &cache, fs::path &out, std::string &why)
    {
        const std::vector<fs::path> pakFiles = gamePaks(gameDir);
        if (pakFiles.empty())
        {
            out = gameDir;
            return true;
        }
        if (cache.empty())
        {
            why = "this system says no cache folder to unpack the game's pak archives into";
            return false;
        }
        std::error_code ec;
        // (A folder for each game folder, by its whole path (FNV-1a): two
        // copies of the game never share one.)
        fs::path whole = fs::weakly_canonical(fs::absolute(gameDir, ec), ec);
        if (whole.empty())
            whole = gameDir;
        std::uint64_t hash = 14695981039346656037ull;
        for (const char c : whole.generic_string())
            hash = (hash ^ static_cast<unsigned char>(c)) * 1099511628211ull;
        char hex[17];
        std::snprintf(hex, sizeof hex, "%016llx", static_cast<unsigned long long>(hash));
        fs::path dirName = whole.has_filename() ? whole.filename() : whole.parent_path().filename();
        const fs::path copy = cache / hex / dirName;

        // What the engine would find: the paks, the lowest first, each over
        // the one before; then what is loose, over all of them.
        std::vector<PakFile> paks(pakFiles.size());
        std::map<std::string, Source> files;
        for (std::size_t i = pakFiles.size(); i-- > 0;)
        {
            if (!paks[i].open(pakFiles[i], why))
                return false;
            const fs::file_time_type time = fs::last_write_time(pakFiles[i], ec);
            for (const PakEntry &entry : paks[i].entries())
            {
                const std::string name = safeName(entry.name);
                if (name.empty())
                    continue;
                files[name] = Source{pakFiles[i], &entry, &paks[i], entry.size, time};
            }
        }
        for (auto it = fs::recursive_directory_iterator(gameDir, ec); !ec && it != fs::recursive_directory_iterator();
             it.increment(ec))
        {
            const fs::path rel = it->path().lexically_relative(gameDir);
            const std::string name = safeName(rel.generic_string());
            if (it.depth() == 0 && it->is_directory(ec) && (name == "dlls" || name == "cl_dlls"))
            {
                it.disable_recursion_pending();
                continue;
            }
            if (name.empty() || !it->is_regular_file(ec) || (it.depth() == 0 && pakNumber(it->path()) >= 0))
                continue;
            files[name] = Source{it->path(), nullptr, nullptr, it->file_size(ec), it->last_write_time(ec)};
        }
        if (ec)
        {
            why = "cannot read the folder " + gameDir.string() + ": " + ec.message();
            return false;
        }

        // What the copy has that the game no longer has, gone.
        if (fs::is_directory(copy, ec))
        {
            std::vector<fs::path> stale;
            for (auto it = fs::recursive_directory_iterator(copy, ec);
                 !ec && it != fs::recursive_directory_iterator(); it.increment(ec))
            {
                if (it->is_regular_file(ec) &&
                    files.find(it->path().lexically_relative(copy).generic_string()) == files.end())
                    stale.push_back(it->path());
            }
            for (const fs::path &one : stale)
                fs::remove(one, ec);
        }
        for (const auto &[name, from] : files)
        {
            const fs::path to = copy / fs::path(name);
            std::error_code there;
            if (fs::is_regular_file(to, there) && fs::file_size(to, there) == from.size &&
                fs::last_write_time(to, there) == from.time && !there)
                continue;
            if (!writeCopy(to, from, why))
                return false;
        }
        out = copy;
        return true;
    }
} // namespace hlds
