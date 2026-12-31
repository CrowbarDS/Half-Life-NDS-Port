#include "InstallWorker.hpp"

#include <QCoreApplication>
#include <QDateTime>
#include <QElapsedTimer>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QSaveFile>
#include <QStringList>
#include <QTextStream>

#include <algorithm>
#include <chrono>
#include <clocale>
#include <thread>

#include <set>
#ifdef Q_OS_WIN
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <cerrno>
#include <unistd.h>
#endif

#include "BoxArt.hpp"
#include "BundledRom.hpp"
#include "CardState.hpp"
#include "CardWatch.hpp"
#include "Detect.hpp"
#include "Install.hpp"
#include "hlds/Converter.hpp"
#include "hlds/Ps2Disc.hpp"
#include "hlds/WorkPlan.hpp"

namespace
{
    constexpr int kConvertShare = 880; ///< of the bar's 1000, the rest the copy's

    std::filesystem::path toPath(const QString &text) { return std::filesystem::path(text.toStdWString()); }

    /// What says a map's conversion is still good: this program (its
    /// version, and the file itself), that file, the language it was made
    /// in, and whether it was cut for a DS with an Expansion Pak too. A new
    /// recipe cooks every map again, whatever its file says; a new version,
    /// those from before kMapsSince (CardState.hpp's stampStands).
    QString stampOf(const QString &bsp, bool textures, const QString &language, bool pakTier)
    {
        const QFileInfo program(QCoreApplication::applicationFilePath());
        const QFileInfo map(bsp);
        return QStringLiteral("%1 r%2 %3 %4 %5 %6 %7 %8%9")
            .arg(QString::fromLatin1(hlds::kConverterVersion))
            .arg(hlds::kCookRecipe)
            .arg(program.size())
            .arg(program.lastModified().toSecsSinceEpoch())
            .arg(map.size())
            .arg(map.lastModified().toSecsSinceEpoch())
            .arg(textures ? 1 : 0)
            .arg(language.isEmpty() ? QStringLiteral("english") : language)
            .arg(pakTier ? QStringLiteral(" pak") : QString());
    }

    /// What a stamp says of the add-on beside the game (Decay's) and of its
    /// high definition models: their files, how many and how new, so that one
    /// put there, taken away or changed cooks the maps again. Nothing without
    /// one, or with one not used.
    QString packsOf(const QString &game, bool addon, bool hd)
    {
        const std::string said = hlds::packsStamp(toPath(game), addon, hd);
        return said.empty() ? QString() : QLatin1Char(' ') + QString::fromStdString(said);
    }

    /// The file of `map` in the game's maps folder, whatever its case.
    QString bspOf(const QString &game, const QString &map)
    {
        QDir dir(game);
        for (const QString &sub : dir.entryList(QDir::Dirs | QDir::NoDotAndDotDot))
        {
            if (sub.compare(QStringLiteral("maps"), Qt::CaseInsensitive) != 0)
                continue;
            QDir maps(dir.filePath(sub));
            for (const QString &file : maps.entryList(QDir::Files))
            {
                if (file.compare(map + QStringLiteral(".bsp"), Qt::CaseInsensitive) == 0)
                    return maps.filePath(file);
            }
        }
        return {};
    }

    /// Waits for 'q' on what this program reads, or for that to close; read
    /// below the C library's stdin, whose lock a thread blocked in it would
    /// hold as the program ends (Windows' exit takes every stream's).
    void waitToBeStopped()
    {
        char c = 0;
        for (;;)
        {
#ifdef Q_OS_WIN
            DWORD got = 0;
            if (!ReadFile(GetStdHandle(STD_INPUT_HANDLE), &c, 1, &got, nullptr) || got == 0)
                return;
#else
            const ssize_t got = ::read(0, &c, 1);
            if (got < 0 && errno == EINTR)
                continue;
            if (got <= 0)
                return;
#endif
            if (c == 'q')
                return;
        }
    }

    /// A line of a map's result file: no line breaks of its own.
    QString oneLine(const std::string &text)
    {
        QString line = QString::fromStdString(text);
        line.replace(QLatin1Char('\n'), QLatin1Char(' ')).replace(QLatin1Char('\r'), QLatin1Char(' '));
        return line;
    }
}

int InstallWorker::cookOneMain(int argc, char *argv[])
{
    // (Before any thread or encoder of its own: the computer stays usable
    // while it converts, and the installer's window answers.)
    hlds::lowerPriority();
    // (A QCoreApplication for the arguments as the system gave them: a
    // folder's name in any language, on Windows too.)
    QCoreApplication app(argc, argv);
    // (Qt took the system's locale for the C library: numbers go back to a
    // '.', as the game's files write them. NumberText.hpp reads them so
    // anyway; this keeps any other C call honest too.)
    std::setlocale(LC_NUMERIC, "C");
    const QStringList a = QCoreApplication::arguments();
    // program, kCookOne, result, game, card, stage, map, textures, pak,
    // jobs, language, ptexconv, add-on, high definition models
    if (a.size() < 14)
        return 2;
    hlds::ConvertOptions options;
    options.gameDir = toPath(a[3]);
    options.cardRoot = toPath(a[4]);
    options.stageRoot = toPath(a[5]);
    options.textures = a[7] == QLatin1String("1");
    options.pakTier = a[8] == QLatin1String("1");
    options.jobs = a[9].toInt();
    options.addon = a[12] == QLatin1String("1");
    options.hd = a[13] == QLatin1String("1");
    hlds::MapResult result;
    result.name = a[6].toStdString();
    // Stopped by the installer: a line on what it reads of this program, or
    // that closed -- as it is when the installer itself has gone, so a map
    // left converting does not go on alone. (static: the thread may outlive
    // main's return, blocked in its read.)
    static std::atomic<bool> stop{false};
    std::thread([]
                {
                    waitToBeStopped();
                    stop.store(true);
                })
        .detach();
    if (!a[10].isEmpty() && !hlds::chooseLanguage(options, a[10].toStdString()))
        result.error = "the " + a[10].toStdString() + " translation is no longer beside the game";
    else
    {
        if (!a[11].isEmpty())
            options.ptexconv = toPath(a[11]);
        hlds::Converter converter(options);
        result = converter.cookOneSafely(result.name, &stop);
    }
    QSaveFile file(a[2]);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text))
        return 3;
    QTextStream out(&file);
    out << "ok " << (result.ok ? 1 : 0) << '\n';
    if (!result.error.empty())
        out << "error " << oneLine(result.error) << '\n';
    for (const std::string &warning : result.warnings)
        out << "warning " << oneLine(warning) << '\n';
    out << "curve " << result.curveTextures << ' ' << result.curveMs << ' ' << result.curveEncoded << ' '
        << result.textureMs << ' ' << result.curveExtraKb << '\n';
    out << "colour " << (result.colourPlanApplied ? 1 : 0) << ' ' << result.coloursUp << ' ' << result.coloursDown << ' '
        << result.colourPsnrBefore << ' ' << result.colourPsnrAfter << '\n';
    out.flush();
    if (!file.commit())
        return 3;
    return result.ok ? 0 : 1;
}

hlds::MapResult InstallWorker::cookApart(const Job::Game &game, const QString &cardCache, const QString &stage,
                                         const QString &results, int jobs, const std::string &map) const
{
    hlds::MapResult result;
    result.name = map;
    const QString file = results + QLatin1Char('/') + QString::fromStdString(map) + QStringLiteral(".txt");
    QFile::remove(file);
    QProcess child;
    child.setProgram(QCoreApplication::applicationFilePath());
    child.setArguments({QString::fromLatin1(kCookOne), file, game.folder, cardCache, stage, QString::fromStdString(map),
                        job_.textures ? QStringLiteral("1") : QStringLiteral("0"),
                        job_.pakTier ? QStringLiteral("1") : QStringLiteral("0"), QString::number(jobs), job_.language,
                        job_.ptexconv, game.addon ? QStringLiteral("1") : QStringLiteral("0"),
                        game.hd ? QStringLiteral("1") : QStringLiteral("0")});
    // (Nothing it prints is wanted; a pipe nobody reads would stop it once full.)
    child.setStandardOutputFile(QProcess::nullDevice());
    child.setStandardErrorFile(QProcess::nullDevice());
    child.start();
    if (!child.waitForStarted(-1))
    {
        result.error = "the converter could not be started for it: " + child.errorString().toStdString();
        return result;
    }
    // Stopped: it is told (what it reads closes), and it stops between two
    // textures or two stages of the map; one that has not within a while is
    // ended.
    QElapsedTimer told;
    while (!child.waitForFinished(250) && child.state() != QProcess::NotRunning)
    {
        if (!told.isValid() && stop_.load())
        {
            child.write("q\n");
            child.waitForBytesWritten(1000);
            child.closeWriteChannel();
            told.start();
        }
        else if (told.isValid() && told.elapsed() > kStopWaitMs)
        {
            child.kill();
            child.waitForFinished(5000);
            break;
        }
    }
    QFile said(file);
    if (!said.open(QIODevice::ReadOnly | QIODevice::Text))
    {
        result.error = child.exitStatus() == QProcess::CrashExit
                           ? std::string("the converter crashed on it")
                           : "the converter stopped on it (" + std::to_string(child.exitCode()) + ")";
        return result;
    }
    QTextStream in(&said);
    while (!in.atEnd())
    {
        const QString line = in.readLine();
        const QString key = line.section(QLatin1Char(' '), 0, 0);
        const QString rest = line.section(QLatin1Char(' '), 1);
        const QStringList n = rest.split(QLatin1Char(' '));
        if (key == QLatin1String("ok"))
            result.ok = rest == QLatin1String("1");
        else if (key == QLatin1String("error"))
            result.error = rest.toStdString();
        else if (key == QLatin1String("warning"))
            result.warnings.push_back(rest.toStdString());
        else if (key == QLatin1String("curve") && n.size() == 5)
        {
            result.curveTextures = n[0].toInt();
            result.curveMs = n[1].toInt();
            result.curveEncoded = n[2].toInt();
            result.textureMs = n[3].toInt();
            result.curveExtraKb = n[4].toInt();
        }
        else if (key == QLatin1String("colour") && n.size() == 5)
        {
            result.colourPlanApplied = n[0] == QLatin1String("1");
            result.coloursUp = n[1].toInt();
            result.coloursDown = n[2].toInt();
            result.colourPsnrBefore = n[3].toDouble();
            result.colourPsnrAfter = n[4].toDouble();
        }
    }
    said.close();
    QFile::remove(file);
    return result;
}

void InstallWorker::run()
{
    // What the programs of maps that were ended left in the system's
    // temporary folder (Converter.cpp's hlds-convert-<process>-<map>): of
    // half a day ago or more, none still in use.
    {
        namespace fs = std::filesystem;
        std::error_code ec;
        const auto now = fs::file_time_type::clock::now();
        const fs::path temp = fs::temp_directory_path(ec);
        for (auto it = fs::directory_iterator(temp, ec); !ec && it != fs::directory_iterator(); it.increment(ec))
        {
            std::error_code one;
            if (it->path().filename().string().rfind("hlds-convert-", 0) == 0 && it->is_directory(one) &&
                now - fs::last_write_time(it->path(), one) > std::chrono::hours(12) && !one)
                fs::remove_all(it->path(), one);
        }
    }
    QString why;
    // (First: a run that is stopped, or carried on, has them already.)
    if (!putKept(why))
    {
        emit finishedRun(false, why);
        return;
    }
    if (job_.games.isEmpty())
    {
        emit step(3);
        emit finishedRun(true, {});
        return;
    }
    emit step(1);
    if (!convert(why))
    {
        emit finishedRun(false, why);
        return;
    }
    emit step(2);
    if (!copy(why))
    {
        emit finishedRun(false, why);
        return;
    }
    emit step(3);
    emit finishedRun(true, {});
}

bool InstallWorker::putKept(QString &why)
{
    if (job_.kept.isEmpty())
        return true;
    emit progress(-1, QStringLiteral("Copying the programs"));
    hlds::install::Programs programs{};
    const hlds::install::Programs all = CardWatch::programs();
    for (const int game : job_.kept)
        programs[static_cast<std::size_t>(game)] = all[static_cast<std::size_t>(game)];
    std::vector<hlds::install::ProgramPut> done;
    std::string failed;
    const bool ok = hlds::install::putPrograms(toPath(job_.card), job_.device, programs, done, failed);
    for (const hlds::install::ProgramPut &one : done)
    {
        const QString file = QLatin1String(hlds::install::kRomNames[one.game]);
        emit logLine(!one.forDevice                                      ? QStringLiteral("%1 is not for this console").arg(file)
                     : one.put == hlds::install::RomPut::Written ? QStringLiteral("%1 copied; its maps on the card stay").arg(file)
                                                                 : QStringLiteral("%1 is on the card already; its maps stay").arg(file));
        if (!one.iconNote.empty())
            emit logLine(QStringLiteral("%1 keeps its own icon: %2").arg(file, QString::fromStdString(one.iconNote)));
    }
    if (!ok)
        why = QString::fromStdString(failed);
#ifndef Q_OS_WIN
    ::sync();
#endif
    return ok;
}

bool InstallWorker::convert(QString &why)
{
    failed_ = 0;
    // Each game chosen, into the folder of its own on the card. (An
    // expansion takes what it lacks from the valve folder beside it, not
    // from Half-Life converted: it needs none of that.)
    for (const Job::Game &game : job_.games)
    {
        emit logLine(QStringLiteral("%1: %2 maps").arg(game.folder).arg(game.maps.size()));
        if (!convertGame(game, why))
            return false;
    }
    // (The last conversion said which game the shared code asks after:
    // Half-Life's again, for what comes next.)
    hldata::activeGame = hldata::kGameHalfLife;
    return true;
}

namespace
{
    /// Where the game in `folder` is kept on a card.
    int placeOfFolder(const QString &folder)
    {
        return hlds::install::placeOf(hlds::gameOfFolder(toPath(folder)), hlds::isPs2Copy(toPath(folder)));
    }

    /// Where a game's stamps are kept in the cache (an expansion's in a
    /// folder of its own, and the PlayStation 2 version's).
    QString stampsOf(const QString &cache, const QString &game)
    {
        const int place = placeOfFolder(game);
        const QString stamps = cache + QStringLiteral("/stamps");
        if (place == hldata::kGameHalfLife)
            return stamps;
        if (place == hlds::install::kPlacePs2)
            return stamps + QStringLiteral("/ps2");
        return stamps + QLatin1Char('/') + QString::fromLatin1(hldata::gameInfo(static_cast<hldata::GameId>(place)).steamDir);
    }
}

int InstallWorker::mapsDone(const QString &cache, const QString &folder, const QStringList &maps, bool textures,
                            const QString &language, bool pakTier, bool addon, bool hd)
{
    const QString stamps = stampsOf(cache, folder), packs = packsOf(folder, addon, hd);
    int done = 0;
    for (const QString &map : maps)
    {
        QFile stamp(stamps + QLatin1Char('/') + map);
        done += stamp.open(QIODevice::ReadOnly) &&
                hlds::install::stampStands(stamp.readAll().toStdString(),
                                           (stampOf(bspOf(folder, map), textures, language, pakTier) + packs).toStdString(),
                                           hlds::kMapsSince);
    }
    return done;
}

bool InstallWorker::convertGame(const Job::Game &chosen, QString &why)
{
    const QString &game = chosen.folder;
    const QStringList &maps = chosen.maps;
    QDir().mkpath(job_.cache);
    const QString cardCache = job_.cache + QStringLiteral("/card");
    const QString stage = job_.cache + QStringLiteral("/stage");
    // (An expansion's in a folder of its own, as on the card: HlGame.hpp.)
    const int place = placeOfFolder(game);
    const QString own = QString::fromStdString(hlds::install::placeFolder(place));
    const QString stamps = stampsOf(job_.cache, game), packs = packsOf(game, chosen.addon, chosen.hd);
    if (chosen.hd)
        emit logLine(QStringLiteral("The high definition pack's models are used"));
    if (!packsOf(game, chosen.addon, false).isEmpty())
        emit logLine(QStringLiteral("The add-on beside the game is used: its files before the game's own"));
    else if (!chosen.addon)
        emit logLine(QStringLiteral("The add-on beside the game is not used"));
    QDir().mkpath(cardCache);
    QDir().mkpath(stamps);

    // The maps the card is to have of this game: those chosen, with or
    // without those on it (or those on it less those chosen).
    const hlds::install::CardMode mode = chosen.mode;
    std::vector<std::string> chosenNames, onCard = hlds::install::mapsOnCard(toPath(job_.card), place);
    for (const QString &map : maps)
        chosenNames.push_back(map.toLower().toStdString());
    const std::vector<std::string> after = hlds::install::mapsAfter(mode, chosenNames, onCard);
    if (after.empty())
    {
        why = QStringLiteral("Every map of the game in %1 would be taken off the card: nothing is changed.").arg(game);
        return false;
    }
    if (mode != hlds::install::CardMode::Replace)
        emit logLine(QStringLiteral("%1 maps on the card, %2 after").arg(onCard.size()).arg(after.size()));

    hlds::ConvertOptions options;
    options.gameDir = toPath(game);
    options.cardRoot = toPath(cardCache);
    options.stageRoot = toPath(stage);
    options.textures = job_.textures;
    options.pakTier = job_.pakTier;
    options.jobs = job_.threads;
    options.addon = chosen.addon;
    options.hd = chosen.hd;
    // (Said each time: with some maps left out, the game's own first may be
    // one of them. Adding maps or taking some off: the converter's choice,
    // the start the card had if it is still there -- adding a match's map
    // does not start a new game in it.)
    options.startMap = mode == hlds::install::CardMode::Replace ? chosen.startMap.toStdString() : std::string();
    if (!job_.language.isEmpty())
    {
        if (!hlds::chooseLanguage(options, job_.language.toStdString()))
        {
            why = QStringLiteral("The %1 translation is no longer beside the game.").arg(job_.language);
            return false;
        }
    }
    if (!job_.ptexconv.isEmpty())
        options.ptexconv = toPath(job_.ptexconv);
    options.status = [this](const std::string &what)
    { emit progress(-1, QString::fromStdString(what)); };
    hlds::Converter converter(options);
    const std::string problem = converter.preflight();
    if (!problem.empty())
    {
        why = QString::fromStdString(problem);
        return false;
    }

    // What was wanted before and is not now goes, or it would be listed.
    const QString cacheData = cardCache + QStringLiteral("/_nds/hl_nds/data/") + own;
    const auto forget = [&](const QString &map)
    {
        QFile::remove(cacheData + QStringLiteral("maps/") + map + QStringLiteral(".npac"));
        QDir air(cacheData + QStringLiteral("air"));
        for (const QString &file : air.entryList({map + QStringLiteral(".*")}, QDir::Files))
            air.remove(file);
        QFile::remove(stage + QStringLiteral("/_nds/hl_nds/data/") + own + QStringLiteral("maps/") + map + QStringLiteral(".hlm"));
        QFile::remove(stamps + QLatin1Char('/') + map);
    };
    std::set<QString> wanted;
    for (const std::string &map : after)
        wanted.insert(QString::fromStdString(map));
    for (const QString &stamp : QDir(stamps).entryList(QDir::Files))
    {
        if (!wanted.count(stamp))
            forget(stamp);
    }
    // (... and one an earlier run took off the card, with no stamp.)
    for (const QString &archive : QDir(cacheData + QStringLiteral("maps")).entryList({QStringLiteral("*.npac")}, QDir::Files))
    {
        const QString map = QFileInfo(archive).completeBaseName().toLower();
        if (!wanted.count(map))
            forget(map);
    }

    // The maps to convert: those chosen -- and, to add to the card or take
    // some off it, those it keeps that this computer has not converted (a
    // card converted on another): what they all share, Download Play's
    // above all, is made of every one. Those still good from a past run are
    // not done again.
    const std::vector<std::string> inGame = converter.listMaps();
    QStringList toDo;
    if (mode != hlds::install::CardMode::Remove)
        toDo = maps;
    {
        const QString cardData = QDir::cleanPath(job_.card) + QStringLiteral("/_nds/hl_nds/data/") + own;
        int taken = 0;
        for (const std::string &name : after)
        {
            const QString map = QString::fromStdString(name);
            if (toDo.contains(map, Qt::CaseInsensitive))
                continue;
            if (std::find(inGame.begin(), inGame.end(), name) != inGame.end())
            {
                toDo << map;
                continue;
            }
            if (QFile::exists(cacheData + QStringLiteral("maps/") + map + QStringLiteral(".npac")))
                continue;
            // (Not one of the game folder's: taken off the card as it is,
            // with what it is sent as. Its group for Download Play is then
            // kept as the card has it.)
            QDir().mkpath(cacheData + QStringLiteral("maps"));
            QDir().mkpath(cacheData + QStringLiteral("air"));
            if (!QFile::copy(cardData + QStringLiteral("maps/") + map + QStringLiteral(".npac"),
                             cacheData + QStringLiteral("maps/") + map + QStringLiteral(".npac")))
            {
                why = QStringLiteral("%1 could not be read off the card.").arg(map);
                return false;
            }
            const QDir air(cardData + QStringLiteral("air"));
            for (const QString &file : air.entryList({map + QStringLiteral(".*"), QStringLiteral("*.base.hgs")}, QDir::Files))
            {
                if (!QFile::exists(cacheData + QStringLiteral("air/") + file))
                    QFile::copy(air.filePath(file), cacheData + QStringLiteral("air/") + file);
            }
            ++taken;
        }
        if (taken != 0)
        {
            const QDir music(cardData + QStringLiteral("music"));
            QDir().mkpath(cacheData + QStringLiteral("music"));
            for (const QString &file : music.entryList({QStringLiteral("*.hsd")}, QDir::Files))
            {
                if (!QFile::exists(cacheData + QStringLiteral("music/") + file))
                    QFile::copy(music.filePath(file), cacheData + QStringLiteral("music/") + file);
            }
            emit logLine(QStringLiteral("%1 maps not in the game folder kept as they are on the card").arg(taken));
        }
    }

    std::vector<std::string> names;
    QStringList todo;
    for (const QString &map : toDo)
    {
        QFile stamp(stamps + QLatin1Char('/') + map);
        const QString now = stampOf(bspOf(game, map), job_.textures, job_.language, job_.pakTier) + packs;
        if (stamp.open(QIODevice::ReadOnly) &&
            hlds::install::stampStands(stamp.readAll().toStdString(), now.toStdString(), hlds::kMapsSince))
            continue;
        names.push_back(map.toStdString());
        todo << map;
    }
    const int total = static_cast<int>(names.size());
    const bool someKept = total < static_cast<int>(after.size());
    if (mode == hlds::install::CardMode::Remove)
        emit logLine(QStringLiteral("%1 maps taken off the card").arg(onCard.size() - after.size()));
    emit logLine(QStringLiteral("%1 maps to convert, %2 still good from last time").arg(total).arg(toDo.size() - total));

    std::string error;
    if (total > 0)
    {
        // Each map by a program of its own, and what each said kept beside
        // the stage until it is read. (The threads shared between the maps
        // converted at once: each program encodes with its part of them.)
        const QString results = job_.cache + QStringLiteral("/results");
        QDir().mkpath(results);
        const hlds::Computer computer = hlds::thisComputer();
        const hlds::WorkPlan plan = hlds::planWork(computer, job_.threads, names.size());
        const int childJobs = static_cast<int>(plan.each);
        emit logLine(QStringLiteral("This computer: %1; %2")
                         .arg(QString::fromStdString(hlds::describe(computer)), QString::fromStdString(hlds::describe(plan))));
        std::atomic<int> done{0};
        failed_ += converter.cookMaps(
            names, [this](std::size_t, const std::string &name)
            { emit logLine(QStringLiteral("Converting %1").arg(QString::fromStdString(name))); },
            [&](const hlds::MapResult &r)
            {
                const QString name = QString::fromStdString(r.name);
                // (What stopping it left unfinished is no fault of the map's.)
                const bool stopped = !r.ok && stop_.load();
                for (const std::string &warning : r.warnings)
                {
                    if (!stopped)
                        emit logLine(name + QStringLiteral(": ") + QString::fromStdString(warning));
                }
                if (!r.ok && !stopped)
                    emit logLine(name + QStringLiteral(": FAILED: ") + QString::fromStdString(r.error));
                else if (r.ok)
                {
                    if (r.curveTextures != 0)
                        emit logLine(QStringLiteral("%1: colour curves %2 s (%3 encoded), textures %4 s, %5 KB more in "
                                                    "the stage")
                                         .arg(name)
                                         .arg(r.curveMs / 1000.0, 0, 'f', 1)
                                         .arg(r.curveEncoded)
                                         .arg(r.textureMs / 1000.0, 0, 'f', 1)
                                         .arg(r.curveExtraKb));
                    if (r.colourPlanApplied)
                        emit logLine(QStringLiteral("%1: colours shared out again, %2 more, %3 fewer, %4 -> %5 dB")
                                         .arg(name)
                                         .arg(r.coloursUp)
                                         .arg(r.coloursDown)
                                         .arg(r.colourPsnrBefore, 0, 'f', 2)
                                         .arg(r.colourPsnrAfter, 0, 'f', 2));
                    QFile stamp(stamps + QLatin1Char('/') + name);
                    if (stamp.open(QIODevice::WriteOnly))
                        stamp.write((stampOf(bspOf(game, name), job_.textures, job_.language, job_.pakTier) + packs).toUtf8());
                }
                const int now = ++done;
                emit progress(kConvertShare * now / total, QStringLiteral("Converted %1 of %2 maps").arg(now).arg(total));
            },
            &stop_, error,
            [&](const std::string &map) { return cookApart(chosen, cardCache, stage, results, childJobs, map); });
        for (const std::string &warning : converter.common().warnings)
            emit logLine(QString::fromStdString(warning));
    }
    if (stop_.load())
    {
        why = QStringLiteral("Stopped. What was converted is kept, and the next run carries on from there.");
        return false;
    }
    // (Maps kept say nothing of what fits a guest until they are packed again.)
    if (someKept)
    {
        emit progress(kConvertShare, QStringLiteral("Packing the maps"));
        std::string packError;
        converter.cookCommon();
        converter.packAll({}, packError);
        if (!packError.empty())
            error = packError;
    }
    if (!error.empty())
    {
        why = QString::fromStdString(error);
        return false;
    }
    return true;
}

bool InstallWorker::copy(QString &why)
{
    emit progress(kConvertShare, QStringLiteral("Comparing with what is on the card"));
    const auto data = toPath(job_.cache + QStringLiteral("/card")) / "_nds" / "hl_nds" / "data";
    std::vector<std::filesystem::path> roms;
    for (const QString &rom : job_.roms)
    {
        if (rom.isEmpty())
            continue;
        roms.push_back(toPath(rom));
        // Each with its game's own icon, if the converter made one (the
        // copy made for this card: its own otherwise).
        const int game = hlds::install::romGameOf(roms.back().filename().string());
        std::vector<std::uint8_t> icon;
        QFile file(rom);
        if (game < 0 || !hlds::install::iconIn(data, game, icon) || !file.open(QIODevice::ReadOnly))
            continue;
        const QByteArray bytes = file.readAll();
        file.close();
        std::vector<std::uint8_t> made(bytes.begin(), bytes.end());
        std::string iconWhy;
        if (!hlds::install::putIcon(made, icon, iconWhy) ||
            hlds::install::putRom(made, roms.back(), iconWhy) == hlds::install::RomPut::Failed)
            emit logLine(QStringLiteral("%1 keeps its own icon: %2").arg(QFileInfo(rom).fileName(), QString::fromStdString(iconWhy)));
    }
    // (Only the games chosen: what another has on the card stays as it is.)
    unsigned games = 0;
    for (const Job::Game &game : job_.games)
        games |= 1u << placeOfFolder(game.folder);
    const hlds::install::CopyPlan plan = hlds::install::planCopy(data, roms, toPath(job_.card), games);
    emit logLine(QStringLiteral("%1 files to copy, %2 already on the card").arg(plan.copy.size()).arg(plan.same));
    std::string error;
    const bool ok = hlds::install::runCopy(
        plan,
        [this](std::uint64_t done, std::uint64_t all, const std::string &file)
        {
            const int share = all == 0 ? 0 : static_cast<int>(done * (1000 - kConvertShare) / all);
            emit progress(kConvertShare + share, QStringLiteral("Copying %1").arg(QString::fromStdString(file)));
        },
        &stop_, error);
    if (!ok)
    {
        why = QString::fromStdString(error);
        return false;
    }
    // Where the relay for online play is, unless the card says already.
    {
        std::string iniWhy;
        const hlds::install::IniPut ini = hlds::install::putServerIni(toPath(job_.card), iniWhy);
        if (ini == hlds::install::IniPut::Failed)
        {
            why = QString::fromStdString(iniWhy);
            return false;
        }
        emit logLine(ini == hlds::install::IniPut::Written ? QStringLiteral("Online play: the project's relay")
                     : ini == hlds::install::IniPut::Moved
                         ? QStringLiteral("Online play: the project's relay, at its new address")
                         : QStringLiteral("Online play: the card's own server.ini is kept"));
    }
    // The games' covers, for a card's menu that shows them. (The games are
    // on the card without them: one that can't be written is only said.)
    {
        std::vector<std::filesystem::path> steam = detect::steam();
        for (const Job::Game &game : job_.games)
            steam.push_back(hlds::install::steamOf(toPath(game.folder)));
        hlds::install::Covers covers;
        std::string coverWhy;
        if (!hlds::install::putCovers(toPath(job_.card), steam, covers, coverWhy))
            emit logLine(QStringLiteral("A cover could not be written: %1").arg(QString::fromStdString(coverWhy)));
        else if (const std::string said = hlds::install::describe(covers); !said.empty())
            emit logLine(QString::fromStdString(said));
    }
#ifndef Q_OS_WIN
    // All of it on the card itself, not waiting in the system's memory.
    ::sync();
#endif
    return true;
}
