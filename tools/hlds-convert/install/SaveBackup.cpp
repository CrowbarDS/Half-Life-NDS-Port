#include "SaveBackup.hpp"

#include <algorithm>
#include <fstream>
#include <iterator>

#include "HlDlCache.hpp"
#include "Install.hpp"

namespace fs = std::filesystem;

namespace hlds::install
{
    namespace
    {
        bool readAll(const fs::path &file, std::vector<char> &out)
        {
            std::ifstream in(file, std::ios::binary);
            if (!in)
                return false;
            out.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
            return !in.bad();
        }

        std::string shown(const fs::path &path)
        {
            const std::u8string text = path.generic_u8string();
            return {text.begin(), text.end()};
        }

        /// `from` at `to`: beside it first, read back, then in its place.
        bool copyWhole(const fs::path &from, const fs::path &to, std::string &why)
        {
            std::vector<char> bytes, back;
            if (!readAll(from, bytes))
            {
                why = "could not read " + shown(from);
                return false;
            }
            std::error_code ec;
            fs::create_directories(to.parent_path(), ec);
            fs::path beside = to;
            beside += ".new";
            {
                std::ofstream out(beside, std::ios::binary | std::ios::trunc);
                out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
                out.flush();
                if (!out)
                    why = "could not write " + shown(to);
            }
            if (why.empty() && (!readAll(beside, back) || back != bytes))
                why = "what was written to " + shown(to) + " does not read back the same";
            if (why.empty())
            {
                fs::rename(beside, to, ec);
                if (ec)
                    why = "could not write " + shown(to) + ": " + ec.message();
            }
            if (!why.empty())
            {
                fs::remove(beside, ec);
                return false;
            }
            return true;
        }
    } // namespace

    std::vector<fs::path> playersFiles(const fs::path &root)
    {
        std::vector<fs::path> files;
        const auto one = [&](const fs::path &relative)
        {
            std::error_code ec;
            if (fs::is_regular_file(fs::symlink_status(root / relative, ec)))
                files.push_back(relative);
        };
        const auto tree = [&](const fs::path &relative)
        {
            std::error_code ec;
            for (auto it = fs::recursive_directory_iterator(root / relative, ec);
                 !ec && it != fs::recursive_directory_iterator(); it.increment(ec))
            {
                std::error_code bad;
                // (Not what a write that was cut short left.)
                if (fs::is_regular_file(it->symlink_status(bad)) && it->path().extension() != ".new")
                    files.push_back(relative / it->path().lexically_relative(root / relative));
            }
        };
        const fs::path data = fs::path("_nds") / "hl_nds" / "data";
        one(data / "settings.dat");
        for (int place = 0; place < kPlaces; ++place)
        {
            const fs::path folder = data / placeFolder(place);
            one(folder / "achievements.dat");
            tree(folder / "saves");
        }
        tree(fs::path(hldata::kDlFolder) / "saves");
        std::sort(files.begin(), files.end());
        files.erase(std::unique(files.begin(), files.end()), files.end());
        return files;
    }

    bool backUpSaves(const fs::path &card, const fs::path &folder, std::string &why)
    {
        why.clear();
        std::error_code ec;
        const std::vector<fs::path> files = playersFiles(card);
        if (files.empty())
        {
            why = "there are no saved games or settings on this card";
            return false;
        }
        if (fs::exists(folder, ec))
        {
            why = shown(folder) + " is there already";
            return false;
        }
        fs::path making = folder;
        making += ".part";
        fs::remove_all(making, ec);
        for (const fs::path &file : files)
        {
            if (!copyWhole(card / file, making / file, why))
            {
                fs::remove_all(making, ec);
                return false;
            }
        }
        fs::rename(making, folder, ec);
        if (ec)
        {
            why = "could not write " + shown(folder) + ": " + ec.message();
            fs::remove_all(making, ec);
            return false;
        }
        return true;
    }

    bool restoreSaves(const fs::path &folder, const fs::path &card, std::string &why)
    {
        why.clear();
        const std::vector<fs::path> files = playersFiles(folder);
        if (files.empty())
        {
            why = "that backup holds no saved games or settings";
            return false;
        }
        for (const fs::path &file : files)
        {
            if (!copyWhole(folder / file, card / file, why))
                return false;
        }
        return true;
    }

    std::vector<Backup> backupsIn(const fs::path &folder)
    {
        std::vector<Backup> backups;
        std::error_code ec;
        for (auto it = fs::directory_iterator(folder, ec); !ec && it != fs::directory_iterator(); it.increment(ec))
        {
            std::error_code bad;
            if (!it->is_directory(bad) || it->path().extension() == ".part")
                continue;
            const int files = static_cast<int>(playersFiles(it->path()).size());
            if (files > 0)
                backups.push_back({it->path(), files});
        }
        std::sort(backups.begin(), backups.end(), [](const Backup &a, const Backup &b) { return a.folder.filename() > b.folder.filename(); });
        return backups;
    }
} // namespace hlds::install
