#pragma once

// What only the running system can say: where Steam is, and which volumes are
// mounted. The decisions are hlds::install's.

#include <QString>

#include <filesystem>
#include <vector>

#include "Install.hpp"
#include "RomHeader.hpp"

namespace detect
{
    /// Where Steam may be, for this user.
    std::vector<std::filesystem::path> steam();
    /// Every Half-Life that can be found, `remembered` (the last one used) too.
    std::vector<hlds::install::GameFolder> games(const QString &remembered);
    /// All the volumes, looked at.
    std::vector<hlds::install::Volume> volumes();
    /// The volume `path` is on, looked at.
    hlds::install::Volume volumeOf(const QString &path);
    /// Game `game`'s console program (HlGame.hpp's GameId), made for
    /// `device` (RomHeader.hpp), in this computer's cache folder to be copied
    /// from: the one built into this converter; or, with none built in, one
    /// beside this program, or in the folders above it (a build tree).
    /// Empty: not there, or not for that console (Opposing Force's on a DS).
    QString findRom(int game, hlds::install::Device device);
    /// A volume, ejected if the system has a way; false if not.
    bool eject(const QString &root);
}
