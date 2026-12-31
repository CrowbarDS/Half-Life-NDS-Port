// hlds-install-check: the installer's own pages, driven with no display, for a
// test: each page's picture taken, and a real installation of the maps named.
//
//   QT_QPA_PLATFORM=offscreen hlds-install-check <shots> <card> <cache> [map,map,... [game,game,...]]
//
// The games by their folders' names (valve, bshift, gearbox, Hunger); without, those
// chosen last.
//
//   hlds-install-check --hub <shots> <cache> [<card> <map,map,...>]
//
// The hub (Hub.hpp) in place of the installer alone: its pages' pictures, and
// the Install page cancelled, carried on and left as a player would. With a card
// (a folder made for the test) and maps, those installed on it from there.
//
// HLDS_CHECK_UNFINISHED=carry|over: an unfinished run in the cache carried
// on (the pages as it had them) or cleared, as its dialog would.
// HLDS_CHECK_STOP_AFTER=<seconds>: the run stopped that long after it starts.
// HLDS_CHECK_SKIP=<map,map,...>: those maps left out, as Choose maps would;
// the Choose maps window's picture taken too, with Half-Life's maps.
// HLDS_CHECK_MODE=add|remove: the maps named added to the card's, or taken
// off it, in place of replacing them.
// HLDS_CHECK_ADDON=0|1: Decay's add-on left out, or used, as its box would.
// HLDS_CHECK_HD=0|1: the high definition models left out, or used, the same.

#include <QApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QMessageBox>
#include <QPixmap>
#include <QPushButton>
#include <QSettings>
#include <QThread>
#include <QTime>
#include <QTimer>
#include <QToolButton>
#include <QTextStream>

#include <clocale>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>

#include "CardStatePage.hpp"
#include "CardWatch.hpp"
#include "Common.hpp"
#include "Fetch.hpp"
#include "HlManifest.hpp"
#include "Hub.hpp"
#include "InstallWorker.hpp"
#include "Installer.hpp"
#include "MapChoice.hpp"
#include "OnlineWatch.hpp"
#include "Release.hpp"
#include "Updater.hpp"
#include "SaveBackup.hpp"
#include "hlds/Converter.hpp"

namespace
{
    /// Two games on a card, their maps' names alone: one of this version, one
    /// of an older format; and a player's save.
    void makeCard(const QString &card)
    {
        const std::filesystem::path data = std::filesystem::path(card.toStdWString()) / "_nds" / "hl_nds" / "data";
        const auto put = [](const std::filesystem::path &file, const std::vector<std::uint8_t> &bytes)
        {
            std::filesystem::create_directories(file.parent_path());
            std::ofstream(file, std::ios::binary).write(reinterpret_cast<const char *>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
        };
        hldata::Manifest manifest;
        manifest.converterVersion = hlds::kConverterVersion;
        put(data / "manifest.bin", hldata::writeManifest(manifest));
        for (const char *map : {"c0a0", "c0a0a", "crossfire"})
            put(data / "maps" / (std::string(map) + ".npac"), {1});
        manifest.converterVersion = "v0.7.0";
        std::vector<std::uint8_t> older = hldata::writeManifest(manifest);
        hldata::ManifestHeader header;
        std::memcpy(&header, older.data(), sizeof(header));
        --header.levelVersion;
        std::memcpy(older.data(), &header, sizeof(header));
        put(data / "bshift" / "manifest.bin", older);
        put(data / "bshift" / "maps" / "ba_tram1.npac", {1});
        put(data / "saves" / "save1.sav", {1, 2, 3});
        put(data / "settings.dat", {4});
    }

    int checkHub(const QString &shots, const QString &cache, const QString &card, const QString &maps)
    {
        QTextStream out(stdout);
        int failed = 0;
        const auto check = [&](bool ok, const char *what)
        {
            out << (ok ? "ok: " : "FAILED: ") << what << Qt::endl;
            failed += ok ? 0 : 1;
        };
        QDir().mkpath(shots);
        // (Nothing of this is asked of GitHub.)
        QSettings().remove(QStringLiteral("updates"));
        Updater::setWanted(false);
        Hub hub(cache);
        // (A card made up for the test: never one that is plugged in.)
        const QString made = QFileInfo(cache).absoluteFilePath() + QStringLiteral("/made-card");
        const QString kept = QFileInfo(cache).absoluteFilePath() + QStringLiteral("/made-backups");
        QDir(made).removeRecursively();
        QDir(kept).removeRecursively();
        makeCard(made);
        hub.cards()->fix(made);
        CardStatePage::setBackupFolder(kept);
        // (The relay's file, as it writes it: this one's own, not the Internet's.)
        const QString said = QFileInfo(cache).absoluteFilePath() + QStringLiteral("/status.json");
        const auto relaySays = [&](const QByteArray &text)
        {
            QFile file(said);
            if (file.open(QIODevice::WriteOnly))
                file.write(text);
        };
        const QByteArray now = QByteArray::number(QDateTime::currentSecsSinceEpoch());
        const QByteArray counts = "{\"updated\":" + now + ",\"consoles\":7,\"rooms\":3,\"inRooms\":6";
        relaySays(counts + ",\"list\":[{\"game\":0,\"mode\":0,\"map\":" + QByteArray::number(hldata::nameHash("crossfire")) +
                  ",\"players\":2,\"most\":4,\"open\":true},{\"game\":2,\"mode\":1,\"map\":" + QByteArray::number(hldata::nameHash("op4ctf_dam")) +
                  ",\"players\":3,\"most\":8,\"open\":false},{\"game\":0,\"mode\":1,\"map\":77,\"players\":2,\"most\":2,\"open\":false},"
                  "{\"game\":99,\"mode\":0,\"map\":0,\"players\":1,\"most\":2,\"open\":true},\"no room\"]}\n");
        fetch::allowAny();
        hub.online()->setAddress(QUrl::fromLocalFile(said));
        const qint64 at = QDateTime::currentSecsSinceEpoch();
        check(!OnlineWatch::parse(counts + "}", at + 61).ok, "an old answer is none");
        check(OnlineWatch::parse(counts + "}", at).ok && !OnlineWatch::parse(counts + "}", at).listed, "a relay that does not say which rooms");
        for (const char *bad : {"", "[]", "{", "{\"updated\":1}", "<html>"})
            check(!OnlineWatch::parse(bad, 1).ok, "no answer in what is not one");
        check(!OnlineWatch::parse("{\"updated\":" + now + ",\"consoles\":-1,\"rooms\":0,\"inRooms\":0}", at).ok &&
                  !OnlineWatch::parse("{\"updated\":" + now + ",\"consoles\":1.5,\"rooms\":0,\"inRooms\":0}", at).ok,
              "... nor in numbers that count nothing");
        QSettings().setValue(QStringLiteral("device"), QStringLiteral("dsi"));
        hub.show();
        const auto shot = [&](const char *name)
        {
            QApplication::processEvents();
            hub.grab().save(QStringLiteral("%1/hub-%2.png").arg(shots, QLatin1String(name)));
        };
        // (What is done on a thread, waited for.)
        const auto until = [&](const std::function<bool()> &there)
        {
            for (int n = 0; n < 500 && !there(); ++n)
            {
                QApplication::processEvents();
                QThread::msleep(10);
            }
            QApplication::processEvents();
            return there();
        };
        const auto press = [&](const char *name)
        {
            for (QPushButton *button : hub.findChildren<QPushButton *>())
            {
                if (button->isVisible() && button->isEnabled() && button->text() == QLatin1String(name))
                {
                    button->click();
                    return true;
                }
            }
            return false;
        };
        check(until([&] { return hub.cards()->read(); }) && hub.cards()->games().size() == 2, "the card's two games read");
        check(until([&] { return hub.online()->asked(); }) && hub.online()->status().consoles == 7 && hub.online()->status().list.size() == 3,
              "the relay's answer read, a room that makes no sense left out");
        shot("1-home");
        hub.show(Hub::Online);
        shot("1-online");
        hub.show(Hub::Card);
        shot("1-card");
        const bool built = !CardWatch::programs()[0].empty();
        check(press("Update the program") == built, "its programs can be updated, if there are any");
        if (built)
        {
            const QString rom = made + QLatin1Char('/') + QLatin1String(hlds::install::kRomNames[0]);
            check(until([&] { return hub.cards()->read() && !hub.cards()->games().empty() &&
                                     hub.cards()->games()[0].program == hlds::install::ProgramIs::Same; }) &&
                      QFileInfo(rom).size() == static_cast<qint64>(CardWatch::programs()[0].size()),
                  "... and are on it");
        }
        // A new version, out and put in: files of the check's own, for a
        // release's. (A build that has no version, from a copy without the
        // tags, is never offered one.)
        if (!hlds::install::versionOf(hlds::kConverterVersion).ok)
            out << "left out: updates, this build has no version" << Qt::endl;
        else
        {
            const QString place = QFileInfo(cache).absoluteFilePath() + QStringLiteral("/made-update");
            QDir(place).removeRecursively();
            QDir().mkpath(place);
            const auto put = [&](const QString &name, const QByteArray &bytes)
            {
                QFile file(place + QLatin1Char('/') + name);
                if (file.open(QIODevice::WriteOnly))
                    file.write(bytes);
            };
            const auto release = [&](const QByteArray &tag, const QByteArray &sums)
            {
                const QByteArray at = QUrl::fromLocalFile(place).toEncoded() + '/';
                put(QStringLiteral("SHA256SUMS.txt"), sums);
                put(QStringLiteral("latest.json"), "{\"tag_name\":\"" + tag + "\",\"assets\":[{\"name\":\"SHA256SUMS.txt\",\"browser_download_url\":\"" + at +
                                                       "SHA256SUMS.txt\"},{\"name\":\"hlds-convert-" + tag + "-made\",\"browser_download_url\":\"" + at + "new\"}]}");
            };
            Updater &updater = *hub.updater();
            const auto idle = [&] { return updater.state() == Updater::State::Idle || updater.state() == Updater::State::Failed; };
            updater.setSource(QUrl::fromLocalFile(place + QStringLiteral("/latest.json")));
            release("v0.0.1", "");
            updater.check();
            check(until(idle) && updater.answered() && updater.newer().isEmpty(), "an older release is no update");
            release("v99.0.0", QByteArray(64, '0') + "  hlds-convert-v99.0.0-made\n");
            updater.check();
            check(until(idle) && updater.newer() == QLatin1String("v99.0.0"), "a newer one is");
            hub.show(Hub::Home);
            shot("1-home-update");
            hub.show(Hub::Settings);
            shot("1-settings-update");
            check(!press("Update now") && idle(), "a package's program is left to its package, or to the page");
#ifdef Q_OS_LINUX
            const auto get = [&](const QString &name)
            {
                QFile file(place + QLatin1Char('/') + name);
                return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
            };
            QString started;
            int replaced = 0;
            updater.start = [&](const QString &program)
            {
                started = program;
                return true;
            };
            // (The check goes on after it.)
            QObject::disconnect(&updater, &Updater::replaced, nullptr, nullptr);
            QObject::connect(&updater, &Updater::replaced, &updater, [&] { ++replaced; });
            const QString old = place + QStringLiteral("/old");
            updater.setInstalled(QStringLiteral("made"), old);
            put(QStringLiteral("old"), "the old program");
            put(QStringLiteral("new"), "the new program");
            const QByteArray sum = QCryptographicHash::hash("the new program", QCryptographicHash::Sha256).toHex();
            check(press("Update now") && until(idle) && updater.state() == Updater::State::Failed && get(QStringLiteral("old")) == "the old program" &&
                      !QFile::exists(old + QStringLiteral(".new")) && started.isEmpty(),
                  "one that does not sum to what it must is not put in");
            shot("1-settings-failed");
            release("v99.0.0", "");
            updater.update();
            check(until(idle) && updater.state() == Updater::State::Failed && started.isEmpty(), "nor one with no sum");
            release("v99.0.0", sum + "  hlds-convert-v99.0.0-made\n");
            hub.setWriting(true);
            updater.update();
            check(until([&] { return updater.state() == Updater::State::Waiting; }) && get(QStringLiteral("old")) == "the old program",
                  "one that is waits for the card to be done with");
            hub.setWriting(false);
            check(press("Update now") && replaced == 1 && get(QStringLiteral("old")) == "the new program" && started == old, "... and is put in");
            updater.setInstalled({}, {});
#endif
            updater.setSource(QUrl::fromLocalFile(place + QStringLiteral("/none")));
            updater.check();
            check(until(idle) && updater.state() == Updater::State::Failed, "nobody answers");
            QSettings().remove(QStringLiteral("updates"));
            Updater::setWanted(false);
            hub.show(Hub::Card);
        }
        const QString save = made + QStringLiteral("/_nds/hl_nds/data/saves/save1.sav");
        check(press("Back up now") && until([&] { return hlds::install::backupsIn(kept.toStdWString()).size() == 1; }), "its saves kept");
        shot("1-card-after");
        std::string why;
        QFile::remove(save);
        const std::vector<hlds::install::Backup> backups = hlds::install::backupsIn(kept.toStdWString());
        check(!backups.empty() && hlds::install::restoreSaves(backups[0].folder, made.toStdWString(), why) && QFile::exists(save), "... and put back");
        hub.show(Hub::Install);
        shot("2-install");
        check(!hub.installer()->isWindow() && hub.installer()->isVisible(), "the installer is inside the hub");
        hub.installer()->next();
        shot("3-install-game");
        check(hub.installer()->currentId() == Installer::Game, "its pages go on");
        const Installer *before = hub.installer();
        hub.installer()->button(QWizard::CancelButton)->click();
        QApplication::processEvents();
        check(hub.installer() != before, "cancelled: a new installer");
        shot("4-home-again");
        hub.show(Hub::Install);
        QApplication::processEvents();
        check(hub.installer()->isVisible() && hub.installer()->currentId() == Installer::Welcome, "... which starts at its first page");
        hub.show(Hub::Help);
        shot("5-help");
        hub.show(Hub::Settings);
        // (The cache is measured on a thread.)
        QThread::msleep(300);
        shot("6-settings");
        // The card's games to be converted again: chosen, as they are on it.
        hub.show(Hub::Card);
        const bool haveGame = hlds::install::checkGame(QSettings().value(QStringLiteral("game")).toString().toStdWString()).ok;
        check(press("Convert again..."), "convert again");
        shot("7-convert-again");
        if (haveGame)
            check(hub.installer()->currentId() >= Installer::Game && hub.installer()->cardFolder() == made, "... goes on by itself, for that card");
        out << "convert again: page " << hub.installer()->currentId() << ", maps " << hub.installer()->chosenMapCount() << Qt::endl;
        hub.installer()->button(QWizard::CancelButton)->click();
        QApplication::processEvents();
        const bool was = hub.installer()->unfinished().found;
        if (was)
        {
            hub.carryOn();
            shot("7-carried-on");
            check(hub.installer()->currentId() > Installer::Welcome, "an unfinished run carried on");
        }
        out << "unfinished: " << was << Qt::endl;
        if (!card.isEmpty())
        {
            hub.show(Hub::Install);
            QSettings().remove(QStringLiteral("choice"));
            Installer &wizard = *hub.installer();
            wizard.limitMaps(maps.split(QLatin1Char(',')));
            wizard.presetGames({QStringLiteral("valve")});
            while (wizard.currentId() < Installer::Ready && wizard.currentPage() != nullptr)
            {
                const int at = wizard.currentId();
                if (at == Installer::Console)
                    wizard.setDevice(hlds::install::Device::Emulator);
                // (Before its page is shown, as a card chosen last time is:
                // the page then knows what kind of place it is.)
                if (at == Installer::Choose)
                    wizard.setCardFolder(card);
                if (at == Installer::Card)
                {
                    // (A folder on the computer's own disk: it asks, and is
                    // told yes. A card made in memory is not asked about.)
                    QTimer::singleShot(300, &wizard, [&]
                                       {
                                           auto *ask = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
                                           if (ask == nullptr)
                                               return;
                                           ask->grab().save(QStringLiteral("%1/7-ask-folder.png").arg(shots));
                                           out << "asked: " << ask->text() << Qt::endl;
                                           ask->defaultButton()->click();
                                       });
                }
                wizard.next();
                if (wizard.currentId() == at)
                    break;
            }
            // (Never onto another card than the one given.)
            check(wizard.currentId() == Installer::Ready && wizard.cardFolder() == card, "ready, for the card given");
            if (failed != 0)
                return 1;
            QEventLoop wait;
            bool ok = false;
            QObject::connect(&wizard, &Installer::installDone, &wait, [&](bool done)
                             {
                                 ok = done;
                                 wait.quit();
                             });
            wizard.next();
            hub.show(Hub::Home);
            QTimer::singleShot(5000, &wait, [&]
                               {
                                   check(hub.installer()->running(), "it goes on with another page shown");
                                   shot("8-home-running");
                                   hub.show(Hub::Settings);
                                   shot("9-settings-running");
                                   hub.show(Hub::Home);
                               });
            wait.exec();
            out << hub.installer()->logText() << Qt::endl;
            check(ok, "installed");
            hub.show(Hub::Install);
            shot("10-finished");
            hub.installer()->button(QWizard::FinishButton)->click();
            QApplication::processEvents();
            check(hub.installer()->currentId() != Installer::Finished, "closed: a new installer");
            // The same again: the maps stand, and the program alone is put.
            if (built && hlds::install::versionOf(hlds::kConverterVersion).ok)
            {
                Installer &again = *hub.installer();
                hub.show(Hub::Install);
                again.limitMaps(maps.split(QLatin1Char(',')));
                again.presetGames({QStringLiteral("valve")});
                const QString rom = card + QLatin1Char('/') + QLatin1String(hlds::install::kRomNames[0]);
                QFile::remove(rom);
                const auto list = [&]
                {
                    QFile file(card + QStringLiteral("/_nds/hl_nds/data/manifest.bin"));
                    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
                };
                const QByteArray before = list();
                while (again.currentId() < Installer::Ready && again.currentPage() != nullptr)
                {
                    const int at = again.currentId();
                    if (at == Installer::Console)
                        again.setDevice(hlds::install::Device::Emulator);
                    if (at == Installer::Choose)
                        again.setCardFolder(card);
                    if (at == Installer::Card)
                    {
                        QTimer::singleShot(300, &again, []
                                           {
                                               if (auto *ask = qobject_cast<QMessageBox *>(QApplication::activeModalWidget()))
                                                   ask->defaultButton()->click();
                                           });
                    }
                    again.next();
                    if (again.currentId() == at)
                        break;
                }
                check(again.currentId() == Installer::Ready && again.cardFolder() == card && again.keptCount() == 1, "installed again: its maps stay");
                shot("11-ready-again");
                if (failed != 0)
                    return 1;
                QEventLoop second;
                QObject::connect(&again, &Installer::installDone, &second, [&](bool done)
                                 {
                                     ok = done;
                                     second.quit();
                                 });
                QElapsedTimer clock;
                clock.start();
                again.next();
                second.exec();
                out << again.logText() << Qt::endl << "in " << clock.elapsed() << " ms" << Qt::endl;
                check(ok && QFile::exists(rom) && list() == before && !again.logText().contains(QStringLiteral("Converting")), "... and its program is put");
                shot("12-finished-again");
                again.button(QWizard::FinishButton)->click();
                QApplication::processEvents();
            }
        }
        check(hub.close(), "closes");
        return failed == 0 ? 0 : 1;
    }
}

int main(int argc, char *argv[])
{
    // (Started again by the installer to convert one map, as the installer is.)
    if (argc > 1 && std::strcmp(argv[1], InstallWorker::kCookOne) == 0)
        return InstallWorker::cookOneMain(argc, argv);
    QApplication app(argc, argv);
    // (Qt took the system's locale for the C library: numbers with a '.'.)
    std::setlocale(LC_NUMERIC, "C");
    QApplication::setOrganizationName(QStringLiteral("hlds-check"));
    QApplication::setApplicationName(QStringLiteral("hlds-check"));
    common::applyTheme(app);
    if (argc < 4)
        return 2;
    if (std::strcmp(argv[1], "--hub") == 0)
        return checkHub(QString::fromLocal8Bit(argv[2]), QString::fromLocal8Bit(argv[3]),
                        argc > 5 ? QString::fromLocal8Bit(argv[4]) : QString(), argc > 5 ? QString::fromLocal8Bit(argv[5]) : QString());
    const QString shots = QString::fromLocal8Bit(argv[1]);
    const QString card = QString::fromLocal8Bit(argv[2]);
    QDir().mkpath(shots);
    QDir().mkpath(card);
    QTextStream out(stdout);

    Installer wizard;
    wizard.setCacheFolder(QString::fromLocal8Bit(argv[3]));
    if (argc > 4)
        wizard.limitMaps(QString::fromLocal8Bit(argv[4]).split(QLatin1Char(',')));
    if (argc > 5)
        wizard.presetGames(QString::fromLocal8Bit(argv[5]).split(QLatin1Char(',')));
    // (Maps left out one by one, as the Choose maps window would.)
    const QByteArray skip = qgetenv("HLDS_CHECK_SKIP");
    if (!skip.isEmpty())
        wizard.skipMaps(QString::fromLocal8Bit(skip).split(QLatin1Char(',')));
    const QByteArray mode = qgetenv("HLDS_CHECK_MODE");
    if (mode == "add")
        wizard.presetCardMode(hlds::install::CardMode::Add);
    else if (mode == "remove")
        wizard.presetCardMode(hlds::install::CardMode::Remove);
    else if (!mode.isEmpty() && mode != "replace")
        return 2;
    const QByteArray addon = qgetenv("HLDS_CHECK_ADDON");
    if (!addon.isEmpty())
        wizard.presetAddon(addon != "0");
    const QByteArray hd = qgetenv("HLDS_CHECK_HD");
    if (!hd.isEmpty())
        wizard.presetHd(hd != "0");
    wizard.show();
    const QByteArray unfinished = qgetenv("HLDS_CHECK_UNFINISHED");
    if (!unfinished.isEmpty())
    {
        const Installer::Unfinished was = wizard.unfinished();
        out << "unfinished: " << (was.found ? 1 : 0) << ", " << was.done << " of " << was.total << " maps done, stage "
            << was.stage << Qt::endl;
        if (was.found && unfinished == "carry")
        {
            wizard.carryOn(was);
            QApplication::processEvents();
            wizard.grab().save(QStringLiteral("%1/0-carried-on.png").arg(shots));
            out << "carried on to page " << wizard.currentId() << " (Ready is " << Installer::Ready << "), maps "
                << wizard.chosenMapCount() << ", card " << wizard.cardFolder() << Qt::endl;
            // (Never onto another card than the run's: a test must not write
            // to a card that happens to be plugged in.)
            if (wizard.currentId() != Installer::Ready || wizard.cardFolder() != was.card)
                return 1;
            QObject::connect(&wizard, &Installer::installDone, &app, [&](bool ok)
                             {
                                 out << "done: " << ok << Qt::endl << wizard.logText() << Qt::endl;
                                 QApplication::exit(wizard.succeeded() ? 0 : 1);
                             });
            wizard.next();
            return app.exec();
        }
        if (was.found && unfinished == "over")
        {
            wizard.clearConverted();
            out << "cleared: " << (wizard.unfinished().found ? 0 : 1) << Qt::endl;
        }
        return 0;
    }
    const auto shot = [&](const char *name)
    {
        QApplication::processEvents();
        wizard.grab().save(QStringLiteral("%1/%2.png").arg(shots, QLatin1String(name)));
    };
    shot("1-welcome");
    wizard.next();
    shot("2-game");
    out << "game: " << wizard.gameFolder() << Qt::endl;
    wizard.next();
    wizard.setDevice(hlds::install::Device::Emulator);
    shot("3-console");
    wizard.next();
    shot("4-choose");
    if (!skip.isEmpty())
    {
        hlds::ConvertOptions look;
        look.gameDir = std::filesystem::path(wizard.gameFolder().toStdWString());
        QStringList maps;
        for (const std::string &map : hlds::Converter(look).listMaps())
            maps << QString::fromStdString(map);
        MapChoice choice(hldata::kGameHalfLife, maps, QString::fromLocal8Bit(skip).split(QLatin1Char(',')));
        choice.show();
        QApplication::processEvents();
        choice.grab().save(QStringLiteral("%1/4-choose-maps.png").arg(shots));
        out << "choose maps: " << choice.skipped().join(QLatin1Char(',')) << " left out" << Qt::endl;
    }
    out << "maps chosen: " << wizard.chosenMapCount() << Qt::endl;
    wizard.next();
    shot("5-card-as-found");
    out << "card found: " << wizard.cardFolder() << Qt::endl;
    wizard.setCardFolder(card);
    wizard.next();
    shot("6-ready");
    // (... and with its "more" open: the threads, and what the computer is.)
    if (wizard.currentPage() != nullptr)
    {
        for (QToolButton *more : wizard.currentPage()->findChildren<QToolButton *>())
            more->setChecked(true);
        shot("6-ready-more");
    }
    QObject::connect(&wizard, &Installer::installDone, &app, [&](bool ok)
                     {
                         out << "done: " << ok << " at " << QTime::currentTime().toString(Qt::ISODateWithMs) << Qt::endl
                             << wizard.logText() << Qt::endl;
                         QTimer::singleShot(200, &app, [&]()
                                            {
                                                shot("8-finished");
                                                QApplication::exit(wizard.succeeded() ? 0 : 1);
                                            });
                     });
    if (argc <= 4)
        return 0; // (the pages alone)
    if (wizard.cardFolder() != card)
    {
        out << "the card is not the one given: " << wizard.cardFolder() << Qt::endl;
        return 1;
    }
    wizard.next();
    QTimer::singleShot(4000, &app, [&]() { shot("7-installing"); });
    const int stopAfter = qEnvironmentVariableIntValue("HLDS_CHECK_STOP_AFTER");
    if (stopAfter > 0)
        QTimer::singleShot(stopAfter * 1000, &app, [&]()
                           {
                               out << "stopping at " << QTime::currentTime().toString(Qt::ISODateWithMs) << Qt::endl;
                               wizard.stopRun();
                           });
    return app.exec();
}
