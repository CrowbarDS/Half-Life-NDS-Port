#pragma once

// The installation itself, off the window's thread: the game converted into
// this computer's cache, then what that made copied to the card. Maps a past
// run already converted, from the same game by the same program, are not done
// again.

#include <QString>
#include <QStringList>
#include <QThread>

#include <atomic>
#include <string>

#include "Install.hpp"

namespace hlds
{
    struct MapResult;
}

class InstallWorker : public QThread
{
    Q_OBJECT
public:
    struct Job
    {
        struct Game
        {
            QString folder;   ///< its folder: valve, bshift, gearbox
            QStringList maps; ///< those to install (to take off, `mode` Remove)
            QString startMap; ///< where NEW GAME starts (install::startMapOf); empty: the converter's choice
            /// What becomes of its maps already on the card.
            hlds::install::CardMode mode = hlds::install::CardMode::Replace;
            bool addon = true; ///< the add-on beside it is used, if there is one (ConvertOptions::addon)
            bool hd = false;   ///< the models of the high definition pack beside it (ConvertOptions::hd)
        };
        QList<Game> games; ///< those to install, Half-Life first if it is one
        QString card;     ///< the card's root
        QString cache;    ///< this computer's folder for the conversion
        QStringList roms; ///< each game's program, by its GameId (Detect.hpp's findRom); empty: none to copy
        QString ptexconv; ///< empty: look for it
        bool textures = true;
        bool pakTier = false; ///< ConvertOptions::pakTier
        int threads = 0;  ///< threads the conversion keeps busy (ConvertOptions::jobs); 0: what suits the computer
        QString language; ///< a translation beside the game (french); empty: the game's own
        /// Games whose maps on the card stay as they are (CardState.hpp's
        /// mapsStand), by GameId, none of them in `games`: their programs
        /// alone are put on it, made for `device`.
        QList<int> kept;
        hlds::install::Device device = hlds::install::kDefaultDevice;
    };

    explicit InstallWorker(Job job, QObject *parent = nullptr) : QThread(parent), job_(std::move(job)) {}

    void stop() { stop_.store(true); }
    /// How many maps could not be converted, as the run ended.
    int failedMaps() const { return failed_; }

    /// The program started again to convert one map (its first argument
    /// kCookOne): a map that crashes the converter takes that program down,
    /// not the installer. Each of the installer's programs calls this first.
    static constexpr const char *kCookOne = "--cook-one";
    /// How long a map's program is given to stop once told, before it is ended.
    static constexpr int kStopWaitMs = 10000;
    static int cookOneMain(int argc, char *argv[]);

    /// Of `maps` of the game at `folder`, how many a past run in `cache`
    /// converted that this program would keep (their stamps).
    static int mapsDone(const QString &cache, const QString &folder, const QStringList &maps, bool textures,
                        const QString &language, bool pakTier, bool addon, bool hd);

signals:
    void step(int step);                  ///< 0 checking, 1 converting, 2 copying, 3 done
    void progress(int permille, const QString &now);
    void logLine(const QString &line);
    void finishedRun(bool ok, const QString &why);

protected:
    void run() override;

private:
    /// The programs of the games whose maps stay (Job::kept).
    bool putKept(QString &why);
    bool convert(QString &why);
    /// One game's maps into the card's cache.
    bool convertGame(const Job::Game &game, QString &why);
    /// One map converted by a program of its own (cookOneMain), and what it
    /// said; a program that ended without saying has failed on the map.
    hlds::MapResult cookApart(const Job::Game &game, const QString &cardCache, const QString &stage,
                              const QString &results, int jobs, const std::string &map) const;
    bool copy(QString &why);

    Job job_;
    std::atomic<bool> stop_{false};
    int failed_ = 0;
};
