#pragma once

// What a player made on a card -- saved games, settings, achievements --
// copied to the computer, and put back.

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace hlds::install
{
    /// Those files under `root` (a card's, or a backup's: they are laid out
    /// alike), by their place from it, in order: each game's saves, its
    /// achievements, the settings, and what a console sent the game keeps on
    /// its own card. Never wifi.ini: it says a network's key, as typed.
    std::vector<std::filesystem::path> playersFiles(const std::filesystem::path &root);

    /// Them, from `card` into `folder`, which must not be there yet: whole,
    /// or not made. False, and why, if it was not (nothing on the card to
    /// keep is a reason).
    bool backUpSaves(const std::filesystem::path &card, const std::filesystem::path &folder, std::string &why);

    /// Those in `folder` onto `card`, each in place of the card's; a file
    /// the card has and the backup has not stays. Each is written beside its
    /// place and read back first. False, and why, at the first that fails:
    /// that one is then as the card had it (those before it are put back).
    bool restoreSaves(const std::filesystem::path &folder, const std::filesystem::path &card, std::string &why);

    struct Backup
    {
        std::filesystem::path folder;
        int files = 0;
    };
    /// The backups in `folder`, the newest first (by their names, which are
    /// their dates).
    std::vector<Backup> backupsIn(const std::filesystem::path &folder);
} // namespace hlds::install
