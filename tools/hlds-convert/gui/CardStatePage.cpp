#include "CardStatePage.hpp"

#include <QComboBox>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFileDialog>
#include <QFrame>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QScrollArea>
#include <QSettings>
#include <QStandardPaths>
#include <QUrl>
#include <QVBoxLayout>
#include <QVariant>

#include "CardWatch.hpp"
#include "Common.hpp"
#include "HlGame.hpp"
#include "Hub.hpp"
#include "SaveBackup.hpp"

using namespace common;
using namespace hlds::install;

namespace
{
    QString backupsAt;

    QLabel *heading(const QString &text)
    {
        auto *label = new QLabel(text);
        label->setStyleSheet(QStringLiteral("font-size: 12pt; font-weight: 600;"));
        return label;
    }
}

QString CardStatePage::backupFolder()
{
    return !backupsAt.isEmpty() ? backupsAt
                                : QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation) + QStringLiteral("/Half-Life DS/Saves");
}

void CardStatePage::setBackupFolder(const QString &folder) { backupsAt = folder; }

QString CardStatePage::titleOf(const CardGame &game)
{
    return game.place == kPlacePs2 ? QStringLiteral("Half-Life (PlayStation 2 version)") : gameTitle(gameOfPlace(game.place));
}

QString CardStatePage::stateOf(const CardGame &game, const char *&colour)
{
    colour = kOrange;
    if (game.newer)
        return QStringLiteral("Made by a newer version of this program: update this one.");
    switch (game.mapsAre)
    {
    case MapsAre::TooOld:
        colour = kBad;
        return QStringLiteral("Too old for the latest game: convert it again.");
    case MapsAre::Damaged:
        colour = kBad;
        return QStringLiteral("Its list of maps can't be read: convert it again.");
    case MapsAre::Older:
        return game.programWanted() ? QStringLiteral("There is a newer version. Converting it again brings all that is new.")
                                    : QStringLiteral("It plays, but converting it again brings all that is new.");
    case MapsAre::Newer:
    case MapsAre::Current:
        break;
    }
    if (game.program == ProgramIs::Missing)
        return QStringLiteral("Its program is not on the card.");
    if (game.program == ProgramIs::Other)
        return game.newer ? QStringLiteral("Its program is not this version's.")
                          : QStringLiteral("Its program can be updated in seconds. The maps stay as they are.");
    colour = kGood;
    return QStringLiteral("Up to date.");
}

CardStatePage::CardStatePage(Hub *hub) : hub_(hub)
{
    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    auto *scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    outer->addWidget(scroll);
    auto *inside = new QWidget;
    inside->setAutoFillBackground(false);
    scroll->viewport()->setAutoFillBackground(false);
    scroll->setWidget(inside);
    auto *layout = new QVBoxLayout(inside);
    layout->setContentsMargins(28, 24, 28, 24);
    layout->setSpacing(12);
    auto *title = new QLabel(QStringLiteral("My card"));
    title->setStyleSheet(QStringLiteral("font-size: 20pt; font-weight: 700;"));
    layout->addWidget(title);

    auto *row = new QHBoxLayout;
    cards_ = new QComboBox;
    cards_->setSizeAdjustPolicy(QComboBox::AdjustToContents);
    row->addWidget(cards_);
    auto *browse = new QPushButton(QStringLiteral("Choose folder..."));
    row->addWidget(browse);
    row->addStretch(1);
    layout->addLayout(row);
    connect(cards_, qOverload<int>(&QComboBox::activated), this, [this](int n) { hub_->cards()->choose(cards_->itemData(n).toString()); });
    connect(browse, &QPushButton::clicked, this, [this]
            {
                const QString folder = QFileDialog::getExistingDirectory(this, QStringLiteral("Where is your SD card?"), QDir::rootPath());
                if (!folder.isEmpty())
                    hub_->cards()->choose(folder);
            });
    status_ = wrapped();
    layout->addWidget(status_);
    gamesBox_ = new QWidget;
    games_ = new QVBoxLayout(gamesBox_);
    games_->setContentsMargins(0, 0, 0, 0);
    games_->setSpacing(8);
    layout->addWidget(gamesBox_);

    actions_ = new QWidget;
    auto *actions = new QVBoxLayout(actions_);
    actions->setContentsMargins(0, 8, 0, 0);
    actions->setSpacing(10);
    layout->addWidget(actions_);
    auto *deviceRow = new QHBoxLayout;
    deviceRow->addWidget(new QLabel(QStringLiteral("This card is for")));
    device_ = new QComboBox;
    device_->addItem(QStringLiteral("(choose your console)"), QString());
    for (const Device device : {Device::Dsi, Device::ThreeDs, Device::Ds, Device::Emulator})
        device_->addItem(QString::fromLatin1(deviceTitle(device)), QString::fromLatin1(deviceName(device)));
    deviceRow->addWidget(device_);
    deviceRow->addStretch(1);
    actions->addLayout(deviceRow);
    connect(device_, qOverload<int>(&QComboBox::activated), this, [this](int n)
            {
                if (n > 0)
                    QSettings().setValue(QStringLiteral("device"), device_->itemData(n));
                refresh();
            });

    const auto action = [&](const char *name, QPushButton *&button, QLabel *&note)
    {
        auto *line = new QHBoxLayout;
        button = new QPushButton(QLatin1String(name));
        button->setMinimumWidth(210);
        line->addWidget(button);
        note = wrapped();
        line->addWidget(note, 1);
        actions->addLayout(line);
    };
    action("Update the program", programs_, programsNote_);
    action("Convert again...", convert_, convertNote_);
    connect(programs_, &QPushButton::clicked, this, &CardStatePage::putPrograms);
    connect(convert_, &QPushButton::clicked, this, [this] { hub_->convertAgain(); });

    actions->addSpacing(6);
    actions->addWidget(heading(QStringLiteral("Saved games")));
    actions->addWidget(wrapped(QStringLiteral(
        "Keeps every game's saves, achievements and settings on this computer. The Wi-Fi connections typed on the console "
        "are left out: they hold your network's key.")));
    auto *saves = new QHBoxLayout;
    backUp_ = new QPushButton(QStringLiteral("Back up now"));
    restore_ = new QPushButton(QStringLiteral("Put a backup back..."));
    open_ = new QPushButton(QStringLiteral("Open the backups' folder"));
    for (QPushButton *button : {backUp_, restore_, open_})
        saves->addWidget(button);
    saves->addStretch(1);
    actions->addLayout(saves);
    connect(backUp_, &QPushButton::clicked, this, &CardStatePage::backUp);
    connect(restore_, &QPushButton::clicked, this, &CardStatePage::restore);
    connect(open_, &QPushButton::clicked, this, [] { QDesktopServices::openUrl(QUrl::fromLocalFile(backupFolder())); });
    said_ = wrapped();
    layout->addWidget(said_);
    layout->addStretch(1);

    connect(hub_->cards(), &CardWatch::changed, this, [this]
            {
                if (!busy_)
                    refresh();
            });
    connect(hub_, &Hub::changed, this, &CardStatePage::refresh);
    refresh();
}

void CardStatePage::refresh()
{
    const CardWatch &watch = *hub_->cards();
    const QString card = watch.card();
    cards_->clear();
    for (const Volume &volume : watch.volumes())
        cards_->addItem(QStringLiteral("%1   (%2)").arg(QString::fromStdString(volume.name), fromPath(volume.root)), fromPath(volume.root));
    if (!card.isEmpty() && cards_->findData(card) < 0)
        cards_->addItem(card, card);
    cards_->setCurrentIndex(cards_->findData(card));
    cards_->setVisible(cards_->count() > 0);

    while (QLayoutItem *item = games_->takeAt(0))
    {
        delete item->widget();
        delete item;
    }
    bool programs = false, convert = false, newer = false, builtIn = false;
    for (const CardGame &game : watch.games())
    {
        auto *panel = new QFrame;
        panel->setProperty("panel", true);
        auto *lines = new QVBoxLayout(panel);
        lines->setSpacing(3);
        auto *name = new QLabel(titleOf(game));
        name->setStyleSheet(QStringLiteral("font-weight: 700;"));
        lines->addWidget(name);
        const QString count = game.maps == 1 ? QStringLiteral("1 map") : QStringLiteral("%1 maps").arg(game.maps);
        auto *what = new QLabel(game.version.empty() ? count
                                                     : QStringLiteral("%1, converted by %2").arg(count, QString::fromStdString(game.version)));
        what->setStyleSheet(QStringLiteral("color: %1;").arg(QLatin1String(kDim)));
        lines->addWidget(what);
        const char *colour = nullptr;
        const QString state = stateOf(game, colour);
        auto *line = wrapped();
        say(line, state, colour);
        lines->addWidget(line);
        games_->addWidget(panel);
        programs = programs || game.programWanted();
        convert = convert || game.convertWanted();
        newer = newer || game.newer;
        builtIn = builtIn || game.program != ProgramIs::Unknown;
    }
    gamesBox_->setVisible(!watch.games().empty());
    if (card.isEmpty())
        say(status_, QStringLiteral("No SD card found. Plug it in, and it will appear here."), kOrange);
    else if (!watch.read())
        say(status_, QStringLiteral("Looking at the card..."));
    else if (watch.games().empty())
        say(status_, QStringLiteral("None of the games is on this card yet."));
    else
        say(status_, {});
    status_->setVisible(!status_->text().isEmpty());
    actions_->setVisible(!card.isEmpty() && watch.read() && !watch.games().empty());

    const int device = device_->findData(QSettings().value(QStringLiteral("device")).toString());
    device_->setCurrentIndex(std::max(0, device));
    // Nothing is written to a card while games are being installed.
    const bool running = hub_->installer()->running();
    const bool free = !busy_ && !running;
    device_->setEnabled(free);
    programs_->setEnabled(free && !newer && builtIn && device_->currentIndex() > 0);
    programsNote_->setText(!builtIn  ? QStringLiteral("This program was built without the console's programs.")
                           : newer   ? QStringLiteral("The card is a newer version's: update this program first.")
                           : programs ? QStringLiteral("Puts this version's programs on the card. It takes seconds, and the maps stay as they are.")
                                     : QStringLiteral("Every program on the card is this version's. Use it to change the console the card is for."));
    convert_->setEnabled(free && !newer);
    convertNote_->setText(convert ? QStringLiteral("Converts the card's maps with this version, from your own games. This can take hours.")
                                  : QStringLiteral("Not needed: the card's maps are in the latest format."));
    backUp_->setEnabled(free);
    restore_->setEnabled(free && !backupsIn(backupFolder().toStdWString()).empty());
    open_->setEnabled(QDir(backupFolder()).exists());
    if (running)
        say(said_, QStringLiteral("Games are being installed: the card can be changed here once that is done."), kOrange);
}

void CardStatePage::setBusy(bool busy, const QString &what)
{
    busy_ = busy;
    hub_->setWriting(busy);
    say(said_, what);
    refresh();
}

void CardStatePage::putPrograms()
{
    Device device;
    if (busy_ || !deviceFromName(device_->currentData().toString().toStdString(), device))
        return;
    const std::filesystem::path card = hub_->cards()->card().toStdWString();
    setBusy(true, QStringLiteral("Writing to the card: leave it in."));
    struct Done
    {
        bool ok = false;
        std::string why;
        std::vector<ProgramPut> programs;
    };
    runApart(
        this, [card, device]
        {
            Done done;
            done.ok = hlds::install::putPrograms(card, device, CardWatch::programs(), done.programs, done.why);
            return done;
        },
        [this, device](const Done &done)
        {
            QStringList put, not_;
            for (const ProgramPut &one : done.programs)
            {
                if (!one.forDevice)
                    not_ << gameTitle(one.game);
                else if (one.put == RomPut::Written)
                    put << gameTitle(one.game);
            }
            setBusy(false);
            if (!done.ok)
                say(said_, QStringLiteral("It could not be done: %1").arg(QString::fromStdString(done.why)), kBad);
            else
            {
                QString text = put.isEmpty() ? QStringLiteral("The programs were on the card already.")
                                             : QStringLiteral("Updated: %1. Eject the card before you take it out.").arg(listed(put));
                if (!not_.isEmpty())
                    text += QStringLiteral(" %1 can't be played on a %2.").arg(listed(not_), QString::fromLatin1(deviceTitle(device)));
                say(said_, text, kGood);
            }
            hub_->cards()->again();
        });
}

void CardStatePage::backUp()
{
    if (busy_)
        return;
    const std::filesystem::path card = hub_->cards()->card().toStdWString();
    const QString folder = backupFolder() + QLatin1Char('/') + QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd HH.mm.ss"));
    setBusy(true, QStringLiteral("Copying from the card..."));
    using Done = std::pair<bool, std::string>;
    runApart(
        this, [card, to = std::filesystem::path(folder.toStdWString())]
        {
            Done done;
            done.first = backUpSaves(card, to, done.second);
            return done;
        },
        [this, folder](const Done &done)
        {
            setBusy(false);
            if (done.first)
                say(said_, QStringLiteral("Kept in %1").arg(folder), kGood);
            else
                say(said_, QStringLiteral("Not kept: %1").arg(QString::fromStdString(done.second)), kBad);
        });
}

void CardStatePage::restore()
{
    if (busy_)
        return;
    const std::vector<Backup> backups = backupsIn(backupFolder().toStdWString());
    QStringList names;
    for (const Backup &backup : backups)
        names << QStringLiteral("%1   (%2 files)").arg(QString::fromStdWString(backup.folder.filename().wstring())).arg(backup.files);
    if (names.isEmpty())
        return;
    bool ok = false;
    const QString picked = QInputDialog::getItem(
        this, QStringLiteral("Put a backup back"),
        QStringLiteral("Its saves, achievements and settings go in place of the card's.\nWhat is on the card now is backed up first."),
        names, 0, false, &ok);
    const int n = static_cast<int>(names.indexOf(picked));
    if (!ok || n < 0)
        return;
    const std::filesystem::path from = backups[static_cast<std::size_t>(n)].folder;
    const std::filesystem::path card = hub_->cards()->card().toStdWString();
    const std::filesystem::path before =
        (backupFolder() + QLatin1Char('/') + QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd HH.mm.ss"))).toStdWString();
    setBusy(true, QStringLiteral("Writing to the card: leave it in."));
    using Done = std::pair<bool, std::string>;
    runApart(
        this, [from, card, before]
        {
            Done done;
            // (A card with nothing of the player's on it has nothing to lose.)
            if (!playersFiles(card).empty() && !backUpSaves(card, before, done.second))
                return done;
            done.first = restoreSaves(from, card, done.second);
            return done;
        },
        [this](const Done &done)
        {
            setBusy(false);
            if (done.first)
                say(said_, QStringLiteral("The backup is on the card. Eject it before you take it out."), kGood);
            else
                say(said_, QStringLiteral("It could not be done: %1").arg(QString::fromStdString(done.second)), kBad);
        });
}
