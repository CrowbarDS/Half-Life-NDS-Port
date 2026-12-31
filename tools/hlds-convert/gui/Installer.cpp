#include "Installer.hpp"
#include "hlds/Converter.hpp"

#include <algorithm>
#include <set>
#include <atomic>

#include <QApplication>
#include <QCheckBox>
#include <QButtonGroup>
#include <QComboBox>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QMessageBox>
#include <QPainter>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QProgressDialog>
#include <QPushButton>
#include <QRadioButton>
#include <QSettings>
#include <QSpinBox>
#include <QStandardPaths>
#include <QStorageInfo>
#include <QThread>
#include <QTimer>
#include <QToolButton>
#include <QUrl>
#include <QVBoxLayout>
#include <QWizardPage>

#include "CardState.hpp"
#include "CardWatch.hpp"
#include "Common.hpp"
#include "Detect.hpp"
#include "DiscImage.hpp"
#include "InstallWorker.hpp"
#include "MapChoice.hpp"
#include "hlds/Converter.hpp"
#include "hlds/Ps2Disc.hpp"
#include "hlds/TextureEncoder.hpp"
#include "hlds/WorkPlan.hpp"

using namespace hlds::install;
using namespace common;

namespace
{
    /// The games a folder has.
    QStringList gamesOf(const GameFolder &game)
    {
        // (Still on its disc: what is there is known once it is unpacked.)
        if (game.onDisc)
            return {QStringLiteral("Half-Life"), QStringLiteral("Decay")};
        QStringList games;
        if (game.campaign)
            games << gameTitle(hldata::kGameHalfLife);
        else if (game.halfLife)
        {
            QStringList parts;
            if (game.hazardCourse)
                parts << QStringLiteral("Hazard Course");
            if (game.uplink)
                parts << QStringLiteral("Uplink");
            games << QStringLiteral("Half-Life's %1").arg(listed(parts));
        }
        for (const std::filesystem::path &expansion : game.expansions)
            games << gameTitle(hlds::gameOfFolder(expansion));
        return games;
    }

    QStringList allMaps(const QString &game)
    {
        hlds::ConvertOptions options;
        options.gameDir = std::filesystem::path(game.toStdWString());
        const hlds::Converter converter(options);
        QStringList maps;
        for (const std::string &map : converter.listMaps())
            maps << QString::fromStdString(map);
        return maps;
    }

    // ------------------------------------------------------------------ pages

    class WelcomePage : public QWizardPage
    {
    public:
        WelcomePage()
        {
            setTitle(QStringLiteral("Half-Life on your DS"));
            auto *layout = new QVBoxLayout(this);
            layout->addWidget(wrapped(QStringLiteral(
                "This puts Half-Life, Blue Shift, Opposing Force, Decay or They Hunger on your console's SD card, using your own copy of "
                "the games.")));
            layout->addSpacing(10);
            layout->addWidget(wrapped(QStringLiteral("<b>You will need:</b>")));
            layout->addWidget(wrapped(QStringLiteral(
                u"\u2022 Half-Life, or one of its expansions: installed on this computer, or on a disc or in a disc image (PlayStation 2 version included)")));
            layout->addWidget(wrapped(QStringLiteral(u"\u2022 Your console's SD card, plugged in")));
            layout->addWidget(wrapped(QStringLiteral(u"\u2022 About 1 GB free on this computer, for a while")));
            layout->addSpacing(10);
            layout->addWidget(wrapped(QStringLiteral(
                "It finds both by itself, then takes from half an hour to a few hours the first time, depending on the computer. Saved games already on the card are kept.")));
            layout->addStretch();
        }
    };
}

class GamePage : public QWizardPage
{
public:
    explicit GamePage(Installer *owner) : owner_(owner)
    {
        setTitle(QStringLiteral("Your games"));
        auto *layout = new QVBoxLayout(this);
        status_ = wrapped();
        layout->addWidget(status_);
        list_ = new QListWidget;
        layout->addWidget(list_, 1);
        auto *row = new QHBoxLayout;
        hint_ = wrapped(QString::fromLatin1(kHint));
        row->addWidget(hint_, 1);
        auto *browse = new QPushButton(QStringLiteral("Choose folder..."));
        row->addWidget(browse);
        auto *image = new QPushButton(QStringLiteral("Choose disc image..."));
        row->addWidget(image);
        layout->addLayout(row);
        connect(browse, &QPushButton::clicked, this, &GamePage::browse);
        connect(image, &QPushButton::clicked, this, &GamePage::browseImage);
        connect(list_, &QListWidget::currentRowChanged, this, [this](int) { choose(); });
        // The language: the game's own (English), or a translation Steam put
        // beside it (valve_french), whose text and voices then go on the card.
        auto *languageRow = new QHBoxLayout;
        languageLabel_ = new QLabel(QStringLiteral("Language:"));
        languageRow->addWidget(languageLabel_);
        language_ = new QComboBox;
        languageRow->addWidget(language_);
        languageRow->addStretch(1);
        layout->addLayout(languageRow);
        connect(language_, qOverload<int>(&QComboBox::currentIndexChanged), this, [this](int)
                { owner_->language_ = language_->currentData().toString(); });
    }

    void initializePage() override
    {
        const QSettings settings;
        found_ = detect::games(settings.value(QStringLiteral("game")).toString());
        // (Given beforehand: that one.)
        if (!owner_->game_.isEmpty())
            add(checkGame(owner_->game_.toStdWString()));
        fill();
    }
    bool isComplete() const override { return !owner_->game_.isEmpty(); }
    /// A PlayStation 2 disc is unpacked when it is the one gone on with.
    bool validatePage() override
    {
        const int row = list_->currentRow();
        if (row < 0 || row >= static_cast<int>(found_.size()))
            return !owner_->game_.isEmpty();
        const GameFolder game = found_[static_cast<std::size_t>(row)];
        if (!game.onDisc)
            return true;
        GameFolder copy;
        if (!copied(QStringLiteral("Unpacking the PlayStation 2 disc's games..."),
                    QStringLiteral("The disc's games were not all unpacked: go on again to carry on."), copy,
                    [&game](const std::filesystem::path &cache, const CopyProgress &progress, const std::atomic<bool> *stop,
                            GameFolder &out, std::string &why) { return unpackGame(game, cache, progress, stop, out, why); }))
            return false;
        found_.erase(found_.begin() + row);
        add(copy);
        fill();
        return isComplete();
    }

private:
    void add(const GameFolder &game)
    {
        if (!game.ok)
            return;
        for (std::size_t n = 0; n < found_.size(); ++n)
        {
            if (fromPath(found_[n].valve) == fromPath(game.valve))
            {
                found_[n] = game;
                std::swap(found_[0], found_[n]);
                return;
            }
        }
        found_.insert(found_.begin(), game);
    }
    void fill()
    {
        const QSignalBlocker quiet(list_);
        list_->clear();
        for (const GameFolder &game : found_)
            list_->addItem(QStringLiteral("%1%2\n%3").arg(gamesOf(game).join(QStringLiteral(", ")),
                                                          game.ps2 ? QStringLiteral(" (PlayStation 2 version)") : QString(),
                                                          whereOf(game)));
        list_->setVisible(!found_.empty());
        if (found_.empty())
        {
            owner_->game_.clear();
            say(status_, QStringLiteral("Neither Half-Life nor its expansions were found on this computer."), kBad);
            emit completeChanged();
            return;
        }
        list_->setCurrentRow(0);
        choose();
    }
    void choose()
    {
        const int row = list_->currentRow();
        if (row < 0 || row >= static_cast<int>(found_.size()))
            return;
        const GameFolder &game = found_[static_cast<std::size_t>(row)];
        owner_->game_ = fromPath(game.valve);
        fillLanguages();
        const bool partial = game.halfLife && !game.campaign && game.expansions.empty();
        say(status_, game.ps2  ? QStringLiteral("PlayStation 2 version: %1. Best on a DSi.").arg(listed(gamesOf(game)))
                     : partial ? QStringLiteral("Found part of Half-Life: only what is there can be installed.")
                               : QStringLiteral("Found %1.").arg(listed(gamesOf(game))),
            partial ? kOrange : kGood);
        emit completeChanged();
    }
    void fillLanguages()
    {
        const QSignalBlocker quiet(language_);
        language_->clear();
        language_->addItem(QStringLiteral("English"), QString());
        for (const std::string &found : hlds::gameLanguages(owner_->game_.toStdWString()))
        {
            QString name = QString::fromStdString(found);
            if (!name.isEmpty())
                name[0] = name[0].toUpper();
            language_->addItem(name, QString::fromStdString(found));
        }
        // (Carrying on a run: its language, if it is still there.)
        const int wanted = owner_->presetLanguage_.isEmpty() ? -1 : language_->findData(owner_->presetLanguage_);
        owner_->presetLanguage_.clear();
        language_->setCurrentIndex(std::max(0, wanted));
        owner_->language_ = language_->currentData().toString();
        // (Only the game's own: nothing to choose.)
        languageLabel_->setVisible(language_->count() > 1);
        language_->setVisible(language_->count() > 1);
    }
    void browse()
    {
        const QString folder = QFileDialog::getExistingDirectory(this, QStringLiteral("Where are your games?"), QDir::homePath());
        if (folder.isEmpty())
            return;
        const GameFolder game = checkGame(folder.toStdWString());
        if (!game.ok)
        {
            say(hint_, QString::fromStdString(game.why), kBad);
            return;
        }
        say(hint_, QString::fromLatin1(kHint));
        add(game);
        fill();
    }
    /// Where a game is, as the list says it: a disc image's by the image.
    QString whereOf(const GameFolder &game) const
    {
        if (!game.image.empty())
            return QStringLiteral("%1 (copied to this computer)").arg(fromPath(game.image.filename()));
        const QString where = fromPath(game.valve);
        if (where.startsWith(owner_->cacheFolder() + QStringLiteral("/disc/")))
            return QStringLiteral("From a disc image (copied to this computer)");
        return where;
    }
    /// Runs `copy` (into the cache's folder for discs) beside a window that
    /// shows how far it is and can stop it. False: it failed, and the page
    /// says why (`stopped`, if it was stopped).
    template <typename Copy>
    bool copied(const QString &title, const QString &stopped, GameFolder &out, const Copy &copy)
    {
        QProgressDialog dialog(title, QStringLiteral("Stop"), 0, 1000, this);
        dialog.setWindowModality(Qt::WindowModal);
        dialog.setMinimumDuration(0);
        dialog.setValue(0);
        std::atomic<bool> stop{false};
        connect(&dialog, &QProgressDialog::canceled, this, [&stop] { stop = true; });
        std::string why;
        bool done = false;
        int shown = 0;
        const std::filesystem::path cache = (owner_->cacheFolder() + QStringLiteral("/disc")).toStdWString();
        const CopyProgress progress = [&dialog, &shown](std::uint64_t now, std::uint64_t all, const std::string &)
        {
            const int value = all == 0 ? 1000 : static_cast<int>(now * 1000 / all);
            if (value == shown)
                return;
            shown = value;
            QMetaObject::invokeMethod(&dialog, [&dialog, value] { dialog.setValue(value); }, Qt::QueuedConnection);
        };
        QThread *worker = QThread::create([&] { done = copy(cache, progress, &stop, out, why); });
        QEventLoop wait;
        connect(worker, &QThread::finished, &wait, &QEventLoop::quit);
        worker->start();
        wait.exec();
        worker->wait();
        delete worker;
        dialog.reset();
        if (!done)
            say(hint_, why == "Stopped." ? stopped : QString::fromStdString(why), kBad);
        return done;
    }
    void browseImage()
    {
        QSettings settings;
        const QString last = settings.value(QStringLiteral("gameImage")).toString();
        const QString file = QFileDialog::getOpenFileName(
            this, QStringLiteral("Choose a disc image of Half-Life or an expansion"),
            last.isEmpty() ? QDir::homePath() : QFileInfo(last).absolutePath(),
            QStringLiteral("Disc images (*.iso *.ISO *.img *.IMG *.bin *.BIN *.cue *.CUE);;All files (*)"));
        if (file.isEmpty())
            return;
        // Copied off it into the cache, once (what is there already is
        // kept): the converter reads the copy as any other folder.
        GameFolder copy;
        if (!copied(QStringLiteral("Copying the game off the disc image..."),
                    QStringLiteral("The copy was stopped: choose the image again to carry on."), copy,
                    [&file](const std::filesystem::path &cache, const CopyProgress &progress, const std::atomic<bool> *stop,
                            GameFolder &out, std::string &why)
                    { return gameFromImage(file.toStdWString(), cache, progress, stop, out, why); }))
            return;
        settings.setValue(QStringLiteral("gameImage"), file);
        say(hint_, QString::fromLatin1(kHint));
        add(copy);
        fill();
    }

    static constexpr const char *kHint = "Is it somewhere else? Choose its folder, or a disc image of it.";

    Installer *owner_;
    std::vector<GameFolder> found_;
    QLabel *status_ = nullptr, *hint_ = nullptr, *languageLabel_ = nullptr;
    QListWidget *list_ = nullptr;
    QComboBox *language_ = nullptr;
};

class CardPage : public QWizardPage
{
public:
    explicit CardPage(Installer *owner) : owner_(owner)
    {
        setTitle(QStringLiteral("Your SD card"));
        auto *layout = new QVBoxLayout(this);
        status_ = wrapped();
        layout->addWidget(status_);
        list_ = new QListWidget;
        layout->addWidget(list_, 1);
        warning_ = wrapped();
        layout->addWidget(warning_);
        auto *row = new QHBoxLayout;
        row->addWidget(wrapped(QStringLiteral("Not listed? Choose it yourself.")), 1);
        auto *browse = new QPushButton(QStringLiteral("Choose folder..."));
        row->addWidget(browse);
        layout->addLayout(row);
        connect(browse, &QPushButton::clicked, this, &CardPage::browse);
        connect(list_, &QListWidget::currentRowChanged, this, [this](int) { choose(); });
        // A card plugged in while this page is up appears by itself.
        timer_ = new QTimer(this);
        timer_->setInterval(2000);
        connect(timer_, &QTimer::timeout, this, &CardPage::refresh);
    }

    void initializePage() override
    {
        std::fill(std::begin(owner_->kept_), std::end(owner_->kept_), false);
        needed_ = owner_->neededSpace();
        // (A folder chosen before -- by hand, or by a run carried on -- stays
        // the one, a whole volume or not.)
        if (!owner_->card_.isEmpty())
        {
            chosen_ = detect::volumeOf(owner_->card_);
            chosen_.root = owner_->card_.toStdWString();
            haveChosen_ = true;
        }
        refresh();
        timer_->start();
    }
    void cleanupPage() override { timer_->stop(); }
    bool validatePage() override
    {
        timer_->stop();
        // (Not asked again of a folder the player said yes to: a run carried
        // on was begun there.)
        if (haveChosen_ && chosen_.system && owner_->confirmedCard_ != owner_->card_)
        {
            QMessageBox ask(QMessageBox::Question, QStringLiteral("A folder on your computer"),
                            QStringLiteral("This folder is on your computer, not on an SD card. Put the games here?"),
                            QMessageBox::NoButton, this);
            ask.setInformativeText(QStringLiteral("Nothing is formatted, and your own files are left alone: the games are only "
                                                  "added to this folder. You can copy them to your SD card later.\n\n%1")
                                       .arg(QDir::toNativeSeparators(owner_->card_)));
            QPushButton *use = ask.addButton(QStringLiteral("Use this folder"), QMessageBox::AcceptRole);
            ask.setEscapeButton(ask.addButton(QStringLiteral("Choose another"), QMessageBox::RejectRole));
            ask.setDefaultButton(use);
            ask.exec();
            if (ask.clickedButton() != use)
            {
                timer_->start();
                return false;
            }
            owner_->confirmedCard_ = owner_->card_;
        }
        return true;
    }
    bool isComplete() const override
    {
        return !owner_->card_.isEmpty() && !chosen_.readOnly && QDir(owner_->card_).exists();
    }

private:
    void refresh()
    {
        const std::vector<Volume> ranked = rankVolumes(detect::volumes(), needed_);
        QString was;
        if (list_->currentRow() >= 0 && list_->currentRow() < static_cast<int>(ranked_.size()))
            was = fromPath(ranked_[static_cast<std::size_t>(list_->currentRow())].root);
        if (!owner_->card_.isEmpty() && was.isEmpty())
            was = owner_->card_;
        // (Nothing has changed: the player's place in the list is left alone.)
        bool same = ranked.size() == ranked_.size();
        for (std::size_t n = 0; same && n < ranked.size(); ++n)
            same = ranked[n].root == ranked_[n].root;
        if (same && !first_)
            return;
        first_ = false;
        ranked_ = ranked;
        const QSignalBlocker quiet(list_);
        list_->clear();
        int select = ranked_.empty() ? -1 : 0;
        for (std::size_t n = 0; n < ranked_.size(); ++n)
        {
            const Volume &volume = ranked_[n];
            list_->addItem(QStringLiteral("%1   %2 free of %3%4\n%5")
                               .arg(QString::fromStdString(volume.name), sizeText(volume.free), sizeText(volume.total),
                                    volume.hasNds ? QStringLiteral("   -   used in a console") : QString(), fromPath(volume.root)));
            if (fromPath(volume.root) == was)
                select = static_cast<int>(n);
        }
        list_->setVisible(!ranked_.empty());
        // A folder chosen that is none of these: it, not the first of them.
        if (select >= 0 && !was.isEmpty() && fromPath(ranked_[static_cast<std::size_t>(select)].root) != was && haveChosen_)
        {
            list_->clearSelection();
            describe();
            return;
        }
        if (select >= 0)
        {
            list_->setCurrentRow(select);
            choose();
            return;
        }
        if (haveChosen_)
        {
            describe();
            return;
        }
        owner_->card_.clear();
        say(status_, QStringLiteral("No SD card found. Plug it in, and it will appear here."), kOrange);
        say(warning_, {});
        emit completeChanged();
    }
    void choose()
    {
        const int row = list_->currentRow();
        if (row < 0 || row >= static_cast<int>(ranked_.size()))
            return;
        chosen_ = ranked_[static_cast<std::size_t>(row)];
        haveChosen_ = true;
        owner_->card_ = fromPath(chosen_.root);
        describe();
    }
    void describe()
    {
        say(status_, chosen_.system   ? QStringLiteral("A folder on your computer: %1").arg(QDir::toNativeSeparators(owner_->card_))
                     : chosen_.hasNds ? QStringLiteral("Found your console's card.")
                                      : QStringLiteral("Found a card."), kGood);
        const Format format = formatOf(chosen_.format);
        if (chosen_.readOnly)
            say(warning_, chosen_.system ? QStringLiteral("This folder cannot be written to: choose another.")
                                         : QStringLiteral("This card cannot be written to. Is its lock switch on?"), kBad);
        else if (chosen_.free < needed_ && !chosen_.hasNds)
            say(warning_, QStringLiteral("It has %1 free, and about %2 is needed.").arg(sizeText(chosen_.free), sizeText(needed_)), kOrange);
        else if (chosen_.system)
            say(warning_, QStringLiteral("The games are added to it; nothing is formatted. Copy them to your SD card afterwards."));
        else if (format == Format::Warn)
            say(warning_, QStringLiteral("This one is formatted as exFAT. Some consoles' loaders cannot read that: FAT32 is safer."), kOrange);
        else if (format == Format::Other)
            say(warning_, QStringLiteral("This one is formatted as %1. Most consoles' loaders read only FAT32: check that yours reads this one.")
                              .arg(chosen_.format.empty() ? QStringLiteral("something unknown") : QString::fromStdString(chosen_.format)), kOrange);
        else
            say(warning_, {});
        emit completeChanged();
    }
    void browse()
    {
        const QString folder = QFileDialog::getExistingDirectory(this, QStringLiteral("Where is your SD card?"), QDir::rootPath());
        if (folder.isEmpty())
            return;
        chosen_ = detect::volumeOf(folder);
        chosen_.root = folder.toStdWString();
        haveChosen_ = true;
        owner_->card_ = QDir::cleanPath(folder);
        list_->clearSelection();
        describe();
    }

    Installer *owner_;
    std::vector<Volume> ranked_;
    Volume chosen_;
    bool haveChosen_ = false, first_ = true;
    std::uint64_t needed_ = 0;
    QLabel *status_ = nullptr, *warning_ = nullptr;
    QListWidget *list_ = nullptr;
    QTimer *timer_ = nullptr;
};

/// Which console the card is for: the program is made for it (RomHeader.hpp).
class ConsolePage : public QWizardPage
{
public:
    explicit ConsolePage(Installer *owner) : owner_(owner)
    {
        setTitle(QStringLiteral("Your console"));
        setSubTitle(QStringLiteral("Which console will play from this card? The game is the same on all of them; "
                                   "this is about how it is started."));
        auto *layout = new QVBoxLayout(this);
        group_ = new QButtonGroup(this);
        struct Choice
        {
            hlds::install::Device device;
            const char *name;
            const char *line;
        };
        static const Choice kChoices[] = {
            {hlds::install::Device::Dsi, "DSi", "From TWiLight Menu++, hiyaCFW or Unlaunch, on the SD card."},
            {hlds::install::Device::ThreeDs, "3DS",
             "From TWiLight Menu++, which can then offer the wide screen (16:10) for it."},
            {hlds::install::Device::Ds, "DS, DS Lite, or a DS flashcard",
             "Any console that starts it from a DS flashcard (R4 and the like)."},
            {hlds::install::Device::Emulator, "An emulator", "melonDS, or another, on a computer or a phone."},
        };
        for (const Choice &choice : kChoices)
        {
            auto *button = new QRadioButton(QString::fromLatin1(choice.name));
            QFont bold = button->font();
            bold.setBold(true);
            button->setFont(bold);
            group_->addButton(button, static_cast<int>(choice.device));
            layout->addWidget(button);
            auto *line = wrapped();
            line->setText(QString::fromLatin1(choice.line));
            line->setContentsMargins(24, 0, 0, 8);
            layout->addWidget(line);
        }
        layout->addStretch();
        connect(group_, &QButtonGroup::idClicked, this, [this](int id)
                {
                    owner_->setDevice(static_cast<hlds::install::Device>(id));
                    QSettings().setValue(QStringLiteral("device"), QString::fromLatin1(hlds::install::deviceName(owner_->device_)));
                    emit completeChanged();
                });
    }

    void initializePage() override
    {
        // The last one chosen, if there was one: else none, to be chosen.
        hlds::install::Device saved;
        if (!owner_->deviceChosen_ &&
            hlds::install::deviceFromName(QSettings().value(QStringLiteral("device")).toString().toStdString(), saved))
            owner_->setDevice(saved);
        if (owner_->deviceChosen_)
            group_->button(static_cast<int>(owner_->device_))->setChecked(true);
    }
    bool isComplete() const override { return owner_->deviceChosen_; }

private:
    Installer *owner_;
    QButtonGroup *group_ = nullptr;
};

/// What goes on the card: any of the games found, Half-Life's in its parts.
/// A game left out is left as it is on the card (planCopy).
class ChoosePage : public QWizardPage
{
public:
    explicit ChoosePage(Installer *owner) : owner_(owner)
    {
        setTitle(QStringLiteral("What to install"));
        setSubTitle(QStringLiteral("Each game has its own program and its own folder on the card. "
                                   "A game left out here is left as it is on the card."));
        auto *layout = new QVBoxLayout(this);
        for (int g = 0; g < hldata::kGameCount; ++g)
        {
            games_[g] = new QCheckBox;
            QFont bold = games_[g]->font();
            bold.setBold(true);
            games_[g]->setFont(bold);
            layout->addWidget(games_[g]);
            connect(games_[g], &QCheckBox::toggled, this, &ChoosePage::update);
            notes_[g] = wrapped();
            notes_[g]->setContentsMargins(24, 0, 0, 0);
            layout->addWidget(notes_[g]);
            if (g == hldata::kGameHalfLife)
            {
                auto *inner = new QVBoxLayout;
                inner->setContentsMargins(24, 0, 0, 0);
                for (int part = 0; part < 4; ++part)
                {
                    parts_[part] = new QCheckBox;
                    inner->addWidget(parts_[part]);
                    connect(parts_[part], &QCheckBox::toggled, this, &ChoosePage::update);
                }
                layout->addLayout(inner);
            }
            // (Its add-on, if there is one beside it: Decay's Classic pack.)
            if (g == hldata::kGameDecay)
            {
                auto *inner = new QVBoxLayout;
                inner->setContentsMargins(24, 0, 0, 0);
                addon_ = new QCheckBox;
                addon_->setToolTip(QStringLiteral("Ticked: the pack's files are used in place of the game's.\n"
                                                  "Not ticked: the game is converted as it was released."));
                inner->addWidget(addon_);
                addonNote_ = new QLabel(QStringLiteral("The Classic pack's models are simpler, and easier on the console."));
                addonNote_->setStyleSheet(QStringLiteral("color: #a29d90;"));
                addonNote_->setContentsMargins(24, 0, 0, 0);
                inner->addWidget(addonNote_);
                connect(addon_, &QCheckBox::toggled, this, &ChoosePage::update);
                layout->addLayout(inner);
            }
            // (For those who want some maps and not others.)
            auto *row = new QHBoxLayout;
            row->setContentsMargins(24, 0, 0, 0);
            choose_[g] = new QPushButton(QStringLiteral("Choose maps..."));
            choose_[g]->setAutoDefault(false);
            chosen_[g] = new QLabel;
            chosen_[g]->setStyleSheet(QStringLiteral("color: #a29d90;"));
            row->addWidget(choose_[g]);
            row->addWidget(chosen_[g], 1);
            layout->addLayout(row);
            connect(choose_[g], &QPushButton::clicked, this, [this, g]() { chooseMaps(g); });
            // What becomes of the game's maps already on the card (CardMode's
            // order).
            auto *modeRow = new QHBoxLayout;
            modeRow->setContentsMargins(24, 0, 0, 0);
            mode_[g] = new QComboBox;
            mode_[g]->addItem(QStringLiteral("Install these maps, in place of the game's maps on the card"));
            mode_[g]->addItem(QStringLiteral("Add these maps, keeping the game's others on the card"));
            mode_[g]->addItem(QStringLiteral("Take these maps off the card"));
            modeRow->addWidget(mode_[g]);
            modeRow->addStretch(1);
            layout->addLayout(modeRow);
            connect(mode_[g], qOverload<int>(&QComboBox::currentIndexChanged), this, &ChoosePage::update);
            layout->addSpacing(8);
        }
        // (One box for the three games that may have a pack of them.)
        hd_ = new QCheckBox;
        hd_->setToolTip(QStringLiteral("Ticked: these games' people, monsters and weapons are those of the\n"
                                       "high definition pack, as with \"Enable HD models\" on a PC.\n"
                                       "Not ticked: the games' own."));
        layout->addWidget(hd_);
        hdNote_ = new QLabel(QStringLiteral("Best on a DSi or a 3DS: a DS gives up some sounds for them."));
        hdNote_->setStyleSheet(QStringLiteral("color: #a29d90;"));
        hdNote_->setContentsMargins(24, 0, 0, 0);
        layout->addWidget(hdNote_);
        connect(hd_, &QCheckBox::toggled, this, &ChoosePage::update);
        layout->addStretch();
        total_ = wrapped();
        layout->addWidget(total_);
    }

    void initializePage() override
    {
        const GameFolder found = checkGame(owner_->game_.toStdWString());
        for (int g = 0; g < hldata::kGameCount; ++g)
        {
            folders_[g].clear();
            maps_[g].clear();
        }
        if (found.halfLife)
        {
            folders_[hldata::kGameHalfLife] = owner_->game_;
            maps_[hldata::kGameHalfLife] = limited(allMaps(owner_->game_));
        }
        for (const std::filesystem::path &folder : found.expansions)
        {
            const hldata::GameId g = hlds::gameOfFolder(folder);
            if (g == hldata::kGameHalfLife || g >= hldata::kGameCount)
                continue;
            hlds::ConvertOptions look;
            look.gameDir = folder;
            QStringList maps;
            for (const std::string &map : hlds::Converter(look).listMaps())
            {
                if (hlds::install::expansionMap(map))
                    maps << QString::fromStdString(map);
            }
            hldata::activeGame = hldata::kGameHalfLife; // (as the look left it)
            folders_[g] = fromPath(folder);
            maps_[g] = limited(maps);
        }

        const QSettings settings;
        // The maps left out, as last time (or as the run carried on had them).
        for (int g = 0; g < hldata::kGameCount; ++g)
        {
            const hldata::GameInfo &info = hldata::gameInfo(static_cast<hldata::GameId>(g));
            const QStringList was = owner_->presetMapsOn_ ? QStringList()
                                    : owner_->skipPresetOn_
                                        ? owner_->skipPreset_
                                        : settings.value(QStringLiteral("choice/skip/%1").arg(QLatin1String(info.steamDir))).toStringList();
            skip_[g].clear();
            for (const QString &map : maps_[g])
            {
                const bool out = owner_->presetMapsOn_ ? !owner_->presetMaps_[g].isEmpty() && !owner_->presetMaps_[g].contains(map)
                                                       : was.contains(map);
                if (out)
                    skip_[g] << map;
            }
        }
        {
            const QString &decay = folders_[hldata::kGameDecay];
            const std::filesystem::path pack =
                decay.isEmpty() ? std::filesystem::path() : hlds::addonFolder(decay.toStdWString());
            const QSignalBlocker quiet(addon_);
            hasAddon_ = !pack.empty() && !maps_[hldata::kGameDecay].isEmpty();
            addon_->setVisible(hasAddon_);
            addonNote_->setVisible(hasAddon_);
            addon_->setText(QStringLiteral("Use its add-on pack (%1)").arg(fromPath(pack.filename())));
            addon_->setChecked(owner_->presetAddon_ >= 0 ? owner_->presetAddon_ != 0
                                                         : settings.value(QStringLiteral("choice/addon"), true).toBool());
        }
        {
            QStringList with;
            for (int g = 0; g < hldata::kGameCount; ++g)
            {
                hasHd_[g] = !maps_[g].isEmpty() && !hlds::hdFolder(folders_[g].toStdWString()).empty();
                if (hasHd_[g])
                    with << gameTitle(g);
            }
            const QSignalBlocker quiet(hd_);
            hd_->setVisible(!with.isEmpty());
            hdNote_->setVisible(!with.isEmpty());
            hd_->setText(QStringLiteral("Use the high definition models (%1)").arg(with.join(QStringLiteral(", "))));
            hd_->setChecked(owner_->presetHd_ >= 0 ? owner_->presetHd_ != 0
                                                   : settings.value(QStringLiteral("choice/hd"), false).toBool());
        }
        int counts[4] = {};
        for (const QString &map : maps_[hldata::kGameHalfLife])
            ++counts[static_cast<int>(partOfMap(map.toStdString()))];
        static const char *const kNames[4] = {"The full game", "Hazard Course", "Uplink", "Multiplayer maps"};
        const int parts = owner_->presetParts_ >= 0 ? owner_->presetParts_ : settings.value(QStringLiteral("choice/parts"), 15).toInt();
        for (int part = 0; part < 4; ++part)
        {
            parts_[part]->setText(QStringLiteral("%1 (about %2)").arg(QLatin1String(kNames[part]),
                                                                      sizeText(spaceFor(counts[part]) - spaceFor(0))));
            parts_[part]->setVisible(counts[part] > 0);
            const QSignalBlocker quiet(parts_[part]);
            parts_[part]->setChecked(counts[part] > 0 && (parts >> part & 1) != 0);
        }
        for (int g = 0; g < hldata::kGameCount; ++g)
        {
            const hldata::GameInfo &info = hldata::gameInfo(static_cast<hldata::GameId>(g));
            const bool there = !maps_[g].isEmpty();
            const bool fits = !(info.dsiOnly && owner_->device_ == hlds::install::Device::Ds);
            // (A converter built without Decay's program says so, rather than
            // put maps on the card nothing can play.)
            const bool made = g != hldata::kGameDecay || !there || !fits || !detect::findRom(g, owner_->device_).isEmpty();
            bool wanted = settings.value(QStringLiteral("choice/%1").arg(QLatin1String(info.steamDir)), true).toBool();
            if (!owner_->preset_.isEmpty())
                wanted = owner_->preset_.contains(QLatin1String(info.steamDir));
            const QSignalBlocker quiet(games_[g]);
            games_[g]->setText(there && g != hldata::kGameHalfLife
                                   ? QStringLiteral("%1   (about %2)").arg(gameTitle(g), sizeText(spaceFor(static_cast<int>(maps_[g].size()))))
                                   : gameTitle(g));
            games_[g]->setEnabled(there && fits && made);
            games_[g]->setChecked(there && fits && made && wanted);
            const QString note = !there ? (g == hldata::kGameHalfLife ? QStringLiteral("Its maps are not in this folder.")
                                                                      : QStringLiteral("Not found beside Half-Life."))
                                 : !fits ? QStringLiteral("For a DSi or a 3DS: a DS has not the memory for it.")
                                 : !made ? QStringLiteral("Found, but this converter was built without its console program.")
                                         : QString();
            notes_[g]->setText(note);
            notes_[g]->setStyleSheet(QStringLiteral("color: #a29d90;"));
            notes_[g]->setVisible(!note.isEmpty());
            // (Each time in place of what is there, unless a run carried on
            // said otherwise: taking maps off is never what is left chosen.)
            const QSignalBlocker quietMode(mode_[g]);
            mode_[g]->setCurrentIndex(owner_->presetMapsOn_    ? static_cast<int>(owner_->presetModes_[g])
                                      : owner_->modePreset_ >= 0 ? owner_->modePreset_
                                                                 : static_cast<int>(hlds::install::CardMode::Replace));
        }
        update();
    }
    bool validatePage() override
    {
        // The choice is remembered, for the next time.
        QSettings settings;
        for (int g = 0; g < hldata::kGameCount; ++g)
        {
            if (games_[g]->isEnabled())
                settings.setValue(QStringLiteral("choice/%1").arg(QLatin1String(hldata::gameInfo(static_cast<hldata::GameId>(g)).steamDir)),
                                  games_[g]->isChecked());
        }
        if (hasAddon_ && games_[hldata::kGameDecay]->isEnabled())
            settings.setValue(QStringLiteral("choice/addon"), addon_->isChecked());
        if (hd_->isEnabled())
            settings.setValue(QStringLiteral("choice/hd"), hd_->isChecked());
        if (games_[hldata::kGameHalfLife]->isEnabled())
        {
            int parts = settings.value(QStringLiteral("choice/parts"), 15).toInt();
            for (int part = 0; part < 4; ++part)
            {
                if (parts_[part]->isVisible())
                    parts = parts_[part]->isChecked() ? parts | (1 << part) : parts & ~(1 << part);
            }
            settings.setValue(QStringLiteral("choice/parts"), parts);
        }
        for (int g = 0; g < hldata::kGameCount; ++g)
        {
            if (games_[g]->isEnabled())
                settings.setValue(QStringLiteral("choice/skip/%1").arg(QLatin1String(hldata::gameInfo(static_cast<hldata::GameId>(g)).steamDir)),
                                  skip_[g]);
        }
        return true;
    }
    bool isComplete() const override { return owner_->chosenMapCount() > 0; }

private:
    void update()
    {
        const bool halfLife = games_[hldata::kGameHalfLife]->isEnabled() && games_[hldata::kGameHalfLife]->isChecked();
        for (QCheckBox *part : parts_)
            part->setEnabled(halfLife);
        addon_->setEnabled(games_[hldata::kGameDecay]->isEnabled() && games_[hldata::kGameDecay]->isChecked());
        owner_->addon_ = !hasAddon_ || addon_->isChecked();
        bool anyHd = false;
        for (int g = 0; g < hldata::kGameCount; ++g)
            anyHd = anyHd || (hasHd_[g] && games_[g]->isEnabled() && games_[g]->isChecked());
        hd_->setEnabled(anyHd);
        owner_->hd_ = anyHd && hd_->isChecked();
        for (int g = 0; g < hldata::kGameCount; ++g)
        {
            owner_->gameFolders_[g] = folders_[g];
            owner_->gameMaps_[g].clear();
            owner_->cardMode_[g] = static_cast<hlds::install::CardMode>(mode_[g]->currentIndex());
            const bool on = games_[g]->isEnabled() && games_[g]->isChecked();
            choose_[g]->setVisible(!maps_[g].isEmpty());
            chosen_[g]->setVisible(!maps_[g].isEmpty());
            mode_[g]->setVisible(!maps_[g].isEmpty());
            choose_[g]->setEnabled(on);
            mode_[g]->setEnabled(on);
            if (!on)
            {
                chosen_[g]->clear();
                continue;
            }
            int out = 0;
            for (const QString &map : maps_[g])
            {
                if (!partTicked(g, map))
                    continue;
                if (skip_[g].contains(map))
                    ++out;
                else
                    owner_->gameMaps_[g] << map;
            }
            const int count = static_cast<int>(owner_->gameMaps_[g].size());
            const QString what = owner_->cardMode_[g] == hlds::install::CardMode::Remove
                                     ? QStringLiteral("%1 maps to take off").arg(count)
                                     : QStringLiteral("%1 maps").arg(count);
            chosen_[g]->setText(out == 0 ? what : QStringLiteral("%1, %2 left out").arg(what).arg(out));
        }
        if (owner_->chosenMapCount() == 0)
            say(total_, QStringLiteral("Choose at least one game."), kOrange);
        else
            say(total_, QStringLiteral("About %1 on the card.").arg(sizeText(owner_->neededSpace())));
        emit completeChanged();
    }
    /// Whether `map`'s part is ticked (Half-Life's; an expansion has one).
    bool partTicked(int g, const QString &map) const
    {
        return g != hldata::kGameHalfLife || parts_[static_cast<int>(partOfMap(map.toStdString()))]->isChecked();
    }
    /// The maps of game `g`, one by one (MapChoice).
    void chooseMaps(int g)
    {
        // (A part not ticked: its maps shown not ticked.)
        QStringList skip = skip_[g];
        for (const QString &map : maps_[g])
        {
            if (!partTicked(g, map) && !skip.contains(map))
                skip << map;
        }
        MapChoice dialog(static_cast<hldata::GameId>(g), maps_[g], skip, this);
        if (dialog.exec() != QDialog::Accepted)
            return;
        skip = dialog.skipped();
        if (skip.size() == maps_[g].size())
        {
            // Not one: the game left out, its parts and maps as they were.
            const QSignalBlocker quiet(games_[g]);
            games_[g]->setChecked(false);
            update();
            return;
        }
        if (g == hldata::kGameHalfLife)
        {
            // A part with not one map ticked is not ticked, and its maps come
            // back whole when it is again.
            int kept[4] = {}, all[4] = {};
            for (const QString &map : maps_[g])
            {
                const int part = static_cast<int>(partOfMap(map.toStdString()));
                ++all[part];
                kept[part] += !skip.contains(map);
            }
            for (int part = 0; part < 4; ++part)
            {
                if (all[part] == 0)
                    continue;
                const QSignalBlocker quiet(parts_[part]);
                parts_[part]->setChecked(kept[part] > 0);
            }
            QStringList inParts;
            for (const QString &map : skip)
            {
                if (kept[static_cast<int>(partOfMap(map.toStdString()))] > 0)
                    inParts << map;
            }
            skip = inParts;
        }
        skip_[g] = skip;
        update();
    }
    /// (hlds-install-check) those of `maps` it is limited to.
    QStringList limited(const QStringList &maps) const
    {
        if (owner_->limit_.isEmpty())
            return maps;
        QStringList out;
        for (const QString &map : maps)
        {
            if (owner_->limit_.contains(map))
                out << map;
        }
        return out;
    }

    Installer *owner_;
    QCheckBox *games_[hldata::kGameCount] = {};
    QLabel *notes_[hldata::kGameCount] = {};
    QCheckBox *parts_[4] = {};
    QCheckBox *addon_ = nullptr; ///< Decay's add-on used
    QLabel *addonNote_ = nullptr;
    bool hasAddon_ = false; ///< ... there is one
    QCheckBox *hd_ = nullptr; ///< the high definition packs' models used
    QLabel *hdNote_ = nullptr;
    bool hasHd_[hldata::kGameCount] = {}; ///< ... which games have a pack
    QPushButton *choose_[hldata::kGameCount] = {};
    QLabel *chosen_[hldata::kGameCount] = {};
    QComboBox *mode_[hldata::kGameCount] = {};
    QLabel *total_ = nullptr;
    QString folders_[hldata::kGameCount];
    QStringList maps_[hldata::kGameCount];
    QStringList skip_[hldata::kGameCount]; ///< maps left out (MapChoice), of maps_
};

class ReadyPage : public QWizardPage
{
public:
    explicit ReadyPage(Installer *owner) : owner_(owner)
    {
        setTitle(QStringLiteral("Ready to install"));
        setCommitPage(true);
        setButtonText(QWizard::CommitButton, QStringLiteral("Install"));
        auto *layout = new QVBoxLayout(this);
        summary_ = wrapped();
        layout->addWidget(summary_);
        // Maps the card has already, as this version makes them.
        kept_ = wrapped();
        layout->addWidget(kept_);
        again_ = new QCheckBox(QStringLiteral("Convert the maps again anyway"));
        layout->addWidget(again_);
        connect(again_, &QCheckBox::clicked, this, [this](bool on)
                {
                    owner_->convertAnyway_ = on;
                    update();
                });
        problem_ = wrapped();
        layout->addWidget(problem_);
        // A DS's: a lighter cut of its heaviest maps for one with an
        // Expansion Pak in its GBA slot (ConvertOptions::pakTier). The
        // choice is remembered.
        pak_ = new QCheckBox(QStringLiteral("Also for a DS with a Memory Expansion Pak in slot 2 (the card still "
                                            "plays without one)"));
        pak_->setVisible(false);
        layout->addWidget(pak_);
        connect(pak_, &QCheckBox::toggled, this, [this](bool on)
                {
                    QSettings().setValue(QStringLiteral("pakTier"), on);
                    update();
                });
        layout->addStretch();
        auto *more = new QToolButton;
        more->setText(QStringLiteral("Advanced"));
        more->setCheckable(true);
        more->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        more->setArrowType(Qt::RightArrow);
        more->setAutoRaise(true);
        layout->addWidget(more);
        advanced_ = new QWidget;
        auto *inner = new QVBoxLayout(advanced_);
        inner->setContentsMargins(16, 0, 0, 0);
        textures_ = new QCheckBox(QStringLiteral("Convert the textures (without them the world is plain colours)"));
        textures_->setChecked(true);
        inner->addWidget(textures_);
        connect(textures_, &QCheckBox::toggled, this, &ReadyPage::update);
        auto *row = new QHBoxLayout;
        encoder_ = wrapped();
        row->addWidget(encoder_, 1);
        encoderBrowse_ = new QPushButton(QStringLiteral("Find ptexconv..."));
        row->addWidget(encoderBrowse_);
        inner->addLayout(row);
        // How much of the computer the conversion takes: textures encoded at
        // once, and maps. Automatic unless one is chosen: the number that
        // suits the computer (WorkPlan.hpp).
        auto *threadRow = new QHBoxLayout;
        threadRow->addWidget(new QLabel(QStringLiteral("Threads to use")));
        threads_ = new QSpinBox;
        const int most = std::max(1, QThread::idealThreadCount());
        threads_->setRange(0, most);
        threads_->setSpecialValueText(QStringLiteral("Automatic (%1)").arg(hlds::automaticThreads(static_cast<unsigned>(most))));
        const int saved = QSettings().value(QStringLiteral("threads"), 0).toInt();
        threads_->setValue(saved >= 1 && saved <= most ? saved : 0);
        threads_->setToolTip(QStringLiteral("Fewer leaves the computer free for other things; the conversion takes longer. "
                                            "The game made is the same."));
        threadRow->addWidget(threads_);
        threadRow->addStretch(1);
        inner->addLayout(threadRow);
        computer_ = wrapped();
        inner->addWidget(computer_);
        owner_->threads_ = threads_->value();
        sayComputer();
        connect(threads_, qOverload<int>(&QSpinBox::valueChanged), this, [this](int value)
                {
                    owner_->threads_ = value;
                    QSettings().setValue(QStringLiteral("threads"), value);
                    sayComputer();
                    update();
                });
        connect(encoderBrowse_, &QPushButton::clicked, this, [this]()
                {
                    const QString file = QFileDialog::getOpenFileName(this, QStringLiteral("Where is ptexconv?"));
                    if (!file.isEmpty())
                    {
                        owner_->ptexconv_ = file;
                        update();
                    }
                });
        advanced_->setVisible(false);
        layout->addWidget(advanced_);
        connect(more, &QToolButton::toggled, this, [this, more](bool on)
                {
                    more->setArrowType(on ? Qt::DownArrow : Qt::RightArrow);
                    advanced_->setVisible(on);
                });
    }

    void initializePage() override
    {
        // (A DS's alone: a DSi or a 3DS has no GBA slot.)
        pak_->setVisible(owner_->device_ == hlds::install::Device::Ds);
        pak_->setChecked(QSettings().value(QStringLiteral("pakTier"), false).toBool());
        sayComputer();
        update();
    }
    bool isComplete() const override { return problem_->text().isEmpty(); }

private:
    std::size_t mapsChosen() const
    {
        std::size_t maps = 0;
        for (const QStringList &chosen : owner_->gameMaps_)
            maps += static_cast<std::size_t>(chosen.size());
        return maps;
    }

    /// About how long this computer takes over all of them.
    QString roughTime() const
    {
        const std::size_t maps = mapsChosen();
        const unsigned minutes = hlds::roughMinutes(hlds::planWork(hlds::thisComputer(), owner_->threads_, maps), maps);
        // (To five minutes: it is no better known than that.)
        const unsigned about = std::max(5u, (minutes + 2) / 5 * 5);
        const QString time = about < 60       ? QStringLiteral("%1 minutes").arg(about)
                             : about % 60 == 0 ? QStringLiteral("%1 h").arg(about / 60)
                                               : QStringLiteral("%1 h %2").arg(about / 60).arg(about % 60, 2, 10, QLatin1Char('0'));
        return QStringLiteral("about %1, up to twice that on an older processor; less if some was done before").arg(time);
    }

    /// What the conversion takes of this computer, as it is now.
    void sayComputer()
    {
        const std::size_t maps = mapsChosen();
        const hlds::Computer computer = hlds::thisComputer();
        const hlds::WorkPlan plan = hlds::planWork(computer, owner_->threads_, std::max<std::size_t>(1, maps));
        say(computer_, QStringLiteral("This computer: %1. The conversion: %2, after any other program that wants "
                                      "the processor.")
                           .arg(QString::fromStdString(hlds::describe(computer)), QString::fromStdString(hlds::describe(plan))));
    }

    /// The games whose maps on the card stand as they are (kept_), and said.
    void findKept()
    {
        using hlds::install::CardMode;
        const hlds::install::Programs programs = CardWatch::programs();
        bool any = false;
        QStringList names;
        for (int g = 0; g < hldata::kGameCount; ++g)
        {
            std::vector<std::string> chosen;
            for (const QString &map : owner_->gameMaps_[g])
                chosen.push_back(map.toLower().toStdString());
            // (With no program of its own in this converter there is nothing
            // to put on the card.)
            const bool ps2 = hlds::isPs2Copy(owner_->gameFolders_[g].toStdWString());
            const bool stands = !chosen.empty() && !programs[static_cast<std::size_t>(g)].empty() &&
                                hlds::install::mapsStand(owner_->card_.toStdWString(), hlds::install::placeOf(g, ps2), ps2,
                                                         owner_->cardMode_[g], chosen, hlds::kConverterVersion, hlds::kMapsSince);
            any = any || stands;
            owner_->kept_[g] = stands && !owner_->convertAnyway_;
            if (stands)
                names << gameTitle(g);
        }
        again_->setVisible(any);
        again_->setChecked(owner_->convertAnyway_);
        kept_->setVisible(any);
        if (any)
            say(kept_, owner_->convertAnyway_
                           ? QStringLiteral("The maps of %1 on the card are still good: converting them again is only needed for "
                                            "another language, other models or other options.").arg(listed(names))
                           : QStringLiteral("The maps of %1 on the card are still good, so they are not converted again: only the "
                                            "programs are copied. For another language, other models or other options, tick the box "
                                            "below.").arg(listed(names)),
                kGood);
    }

    void update()
    {
        owner_->textures_ = textures_->isChecked();
        owner_->pakTier_ = pak_->isVisible() && pak_->isChecked();
        findKept();
        const std::uint64_t needed = owner_->neededSpace();
        const Volume card = detect::volumeOf(owner_->card_);
        // What is on the card of ours is replaced, not added to.
        std::uint64_t ours = 0;
        std::error_code ec;
        for (auto it = std::filesystem::recursive_directory_iterator(std::filesystem::path(owner_->card_.toStdWString()) / "_nds" / "hl_nds" / "data", ec);
             !ec && it != std::filesystem::recursive_directory_iterator(); it.increment(ec))
        {
            if (it->is_regular_file(ec))
                ours += it->file_size(ec);
        }
        // The games, what becomes of their maps on the card, and their
        // programs this converter has for the console.
        QStringList games, missing;
        QString modeProblem, replacing;
        bool converting = false, removing = false;
        for (int g = 0; g < hldata::kGameCount; ++g)
        {
            if (owner_->gameMaps_[g].isEmpty())
                continue;
            using hlds::install::CardMode;
            const CardMode mode = owner_->cardMode_[g];
            std::vector<std::string> chosen;
            for (const QString &map : owner_->gameMaps_[g])
                chosen.push_back(map.toLower().toStdString());
            // (Half-Life's PlayStation 2 version has a place of its own on
            // the card, beside the PC's.)
            const bool ps2 = hlds::isPs2Copy(owner_->gameFolders_[g].toStdWString());
            const int place = hlds::install::placeOf(g, ps2);
            const std::vector<std::string> there = hlds::install::mapsOnCard(owner_->card_.toStdWString(), place);
            const std::vector<std::string> after = hlds::install::mapsAfter(mode, chosen, there);
            const std::set<std::string> was(there.begin(), there.end());
            int stay = 0;
            for (const std::string &map : after)
                stay += was.count(map) != 0 && std::find(chosen.begin(), chosen.end(), map) == chosen.end() ? 1 : 0;
            const int count = static_cast<int>(chosen.size());
            if (owner_->kept_[g])
            {
                games << QStringLiteral("%1 (%2 on the card, its program is updated)")
                             .arg(gameTitle(g), there.size() == 1 ? QStringLiteral("1 map") : QStringLiteral("%1 maps").arg(there.size()));
                continue;
            }
            // (In one place the PC's maps and the PlayStation 2 version's are
            // not kept side by side, and a game saved on one does not go on
            // on the other: Decay's.)
            const int edition = there.empty() ? -1 : hlds::install::editionOnCard(owner_->card_.toStdWString(), place);
            if (edition >= 0 && (edition == hldata::kEditionPs2) != ps2)
            {
                const QString other = ps2 ? QStringLiteral("PC version") : QStringLiteral("PlayStation 2 version");
                if (mode != CardMode::Replace)
                    modeProblem = QStringLiteral("The card has the %1 of %2, and the two can't be mixed. Go back and choose to "
                                                 "install these maps in place of the game's maps on the card.")
                                      .arg(other, gameTitle(g));
                else
                    replacing += QStringLiteral("<p><b>The %1 of %2 on the card will be replaced, and games saved on it "
                                                "can't be loaded any more.</b></p>")
                                     .arg(other, gameTitle(g).toHtmlEscaped());
            }
            // (Both Half-Lifes on one card: said, as it is new to whoever has
            // one of them.)
            if (g == hldata::kGameHalfLife && mode != CardMode::Remove &&
                !hlds::install::mapsOnCard(owner_->card_.toStdWString(), hlds::install::placeOf(g, !ps2)).empty())
                replacing += QStringLiteral("<p>The %1 of Half-Life on the card stays, with its saved games: the title "
                                            "screen goes from one to the other.</p>")
                                 .arg(ps2 ? QStringLiteral("PC version") : QStringLiteral("PlayStation 2 version"));
            QString line;
            if (mode == CardMode::Remove)
            {
                removing = true;
                const int off = static_cast<int>(there.size() - after.size());
                line = QStringLiteral("%1 (%2 maps taken off, %3 stay)").arg(gameTitle(g)).arg(off).arg(after.size());
                if (after.empty())
                    modeProblem = QStringLiteral("That would take every map of %1 off the card. Keep at least one.").arg(gameTitle(g));
                else if (off == 0)
                    modeProblem = QStringLiteral("None of the maps of %1 chosen to take off is on the card.").arg(gameTitle(g));
            }
            else
            {
                converting = true;
                // (Replace: those on the card not chosen go.)
                const int replaced = mode == CardMode::Replace ? static_cast<int>(there.size()) - stay -
                                                                     static_cast<int>(std::count_if(there.begin(), there.end(), [&](const std::string &m)
                                                                                                    { return std::find(chosen.begin(), chosen.end(), m) != chosen.end(); }))
                                                               : 0;
                const bool allThere = std::all_of(chosen.begin(), chosen.end(), [&](const std::string &m) { return was.count(m) != 0; });
                line = mode == CardMode::Add && allThere
                           ? (stay == 0 ? QStringLiteral("%1 (its %2 maps, converted again)").arg(gameTitle(g)).arg(count)
                                        : QStringLiteral("%1 (%2 maps converted again, %3 others on the card stay)").arg(gameTitle(g)).arg(count).arg(stay))
                       : mode == CardMode::Add ? QStringLiteral("%1 (%2 maps added, %3 others on the card stay)").arg(gameTitle(g)).arg(count).arg(stay)
                       : replaced == 0       ? QStringLiteral("%1 (%2 maps)").arg(gameTitle(g)).arg(count)
                                             : QStringLiteral("%1 (%2 maps, in place of the %3 others on the card)").arg(gameTitle(g)).arg(count).arg(replaced);
            }
            if (g == hldata::kGameDecay && mode != CardMode::Remove && !hlds::addonFolder(owner_->gameFolders_[g].toStdWString()).empty())
                line += owner_->addon_ ? QStringLiteral(", with its add-on pack") : QStringLiteral(", without its add-on pack");
            if (owner_->hd_ && mode != CardMode::Remove && !hlds::hdFolder(owner_->gameFolders_[g].toStdWString()).empty())
                line += QStringLiteral(", with high definition models");
            games << line;
            if (detect::findRom(g, owner_->device_).isEmpty())
                missing << QStringLiteral("<b>%1</b>").arg(QLatin1String(hlds::install::kRomNames[g]));
        }
        summary_->setText(QStringLiteral(
            "<table cellspacing=6>"
            "<tr><td><b>Games</b></td><td>%7</td></tr>"
            "<tr><td><b>From</b></td><td>%1</td></tr>"
            "<tr><td><b>To</b></td><td>%2</td></tr>"
            "<tr><td><b>For</b></td><td>%6</td></tr>"
            "<tr><td><b>On the card</b></td><td>%3 (%4 free)</td></tr>"
            "<tr><td><b>Time</b></td><td>%8</td></tr>"
            "</table>%9<p>Your saved games and settings on the card are kept.</p>%5")
            .arg(owner_->game_.toHtmlEscaped(), owner_->card_.toHtmlEscaped(),
                 needed == 0 ? QStringLiteral("nothing more") : QStringLiteral("about %1").arg(sizeText(needed)), sizeText(card.free),
                 missing.isEmpty() ? QString()
                                   : QStringLiteral("<p>The console's program, %1, was not found beside this "
                                                    "application: you will have to copy it to the card yourself.</p>")
                                         .arg(listed(missing)),
                 QString::fromLatin1(hlds::install::deviceTitle(owner_->device_)), listed(games).toHtmlEscaped(),
                 converting                  ? roughTime()
                 : owner_->keptCount() != 0 && !removing ? QStringLiteral("a few seconds")
                            : QStringLiteral("a few minutes, more if the card's maps were converted on another computer"),
                 replacing));

        const QString cache = owner_->cacheFolder();
        QDir().mkpath(cache);
        const auto cacheFree = static_cast<std::uint64_t>(QStorageInfo(cache).bytesAvailable());
        hlds::ConvertOptions options;
        options.gameDir = owner_->game_.toStdWString();
        options.cardRoot = owner_->card_.toStdWString();
        options.textures = textures_->isChecked();
        if (!owner_->ptexconv_.isEmpty())
            options.ptexconv = owner_->ptexconv_.toStdWString();
        const bool encoderFound = !hlds::Converter(options).preflight().starts_with("ptexconv");
        encoder_->setText(owner_->ptexconv_.isEmpty() ? (encoderFound ? QStringLiteral("Texture converter found.") : QStringLiteral("Texture converter not found."))
                                                      : owner_->ptexconv_);
        QString problem;
        if (owner_->chosenMapCount() == 0)
            problem = QStringLiteral("Nothing is chosen to install.");
        else if (!modeProblem.isEmpty())
            problem = modeProblem;
        else if (card.free + ours < needed)
            problem = QStringLiteral("The card is too small: about %1 is needed, and it has %2 free.").arg(sizeText(needed), sizeText(card.free + ours));
        else if (cacheFree < needed * 2)
            problem = QStringLiteral("This computer needs about %1 free while converting, and has %2.").arg(sizeText(needed * 2), sizeText(cacheFree));
        else if (!encoderFound && textures_->isChecked() && (converting || removing))
            problem = QStringLiteral("The texture converter, ptexconv, was not found. Under Advanced, show where it is, or go without textures.");
        say(problem_, problem, kBad);
        emit completeChanged();
    }

    Installer *owner_;
    QLabel *summary_ = nullptr, *problem_ = nullptr, *encoder_ = nullptr, *kept_ = nullptr;
    QCheckBox *again_ = nullptr;
    QWidget *advanced_ = nullptr;
    QCheckBox *textures_ = nullptr;
    QCheckBox *pak_ = nullptr;
    QSpinBox *threads_ = nullptr;
    QLabel *computer_ = nullptr; ///< what it is, and what the conversion takes of it
    QPushButton *encoderBrowse_ = nullptr;
};

class InstallingPage : public QWizardPage
{
public:
    explicit InstallingPage(Installer *owner) : owner_(owner)
    {
        setTitle(QStringLiteral("Installing"));
        auto *layout = new QVBoxLayout(this);
        for (int n = 0; n < 2; ++n)
        {
            lines_[n] = new QLabel;
            layout->addWidget(lines_[n]);
        }
        showLines(0);
        layout->addSpacing(8);
        bar_ = new QProgressBar;
        // (Moving by itself until there is a measure of how far it has got.)
        bar_->setRange(0, 0);
        bar_->setTextVisible(false);
        layout->addWidget(bar_);
        now_ = wrapped();
        layout->addWidget(now_);
        left_ = wrapped();
        layout->addWidget(left_);
        layout->addStretch();
        auto *more = new QToolButton;
        more->setText(QStringLiteral("Show details"));
        more->setCheckable(true);
        more->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        more->setArrowType(Qt::RightArrow);
        more->setAutoRaise(true);
        layout->addWidget(more);
        log_ = new QPlainTextEdit;
        log_->setReadOnly(true);
        log_->setMaximumBlockCount(5000);
        log_->setVisible(false);
        layout->addWidget(log_, 1);
        connect(more, &QToolButton::toggled, this, [this, more](bool on)
                {
                    more->setArrowType(on ? Qt::DownArrow : Qt::RightArrow);
                    log_->setVisible(on);
                });
    }
    void initializePage() override
    {
        finished_ = false;
        QTimer::singleShot(0, owner_, &Installer::start);
    }
    bool isComplete() const override { return finished_; }

    /// (A run that only puts programs on the card has one line to show.)
    void setConverting(bool converting)
    {
        lines_[0]->setVisible(converting);
        showLines(converting ? 0 : 1);
    }

    void showLines(int at)
    {
        static const char *const kWords[2] = {"Converting the game", "Copying to the card, and checking it"};
        for (int n = 0; n < 2; ++n)
        {
            const bool done = n < at, here = n == at;
            lines_[n]->setText(QStringLiteral("%1  %2").arg(done ? QStringLiteral("\u2713") : here ? QStringLiteral("\u25B6") : QStringLiteral("\u2022"),
                                                            QLatin1String(kWords[n])));
            lines_[n]->setStyleSheet(here ? QStringLiteral("font-weight: 600; color: %1;").arg(QLatin1String(kOrange))
                                          : done ? QStringLiteral("color: %1;").arg(QLatin1String(kGood)) : QStringLiteral("color: #a29d90;"));
        }
    }
    void setProgress(int permille, const QString &now)
    {
        if (permille >= 0)
        {
            bar_->setRange(0, 1000);
            bar_->setValue(permille);
            // How long is left, once there is enough to go by.
            if (!clock_.isValid())
                clock_.start();
            const qint64 spent = clock_.elapsed();
            if (permille > 30 && permille > startedAt_ && spent > 20000)
            {
                const qint64 left = spent * (1000 - permille) / (permille - startedAt_);
                const qint64 minutes = left / 60000 + 1;
                left_->setText(minutes <= 1 ? QStringLiteral("About a minute left") : QStringLiteral("About %1 minutes left").arg(minutes));
            }
        }
        now_->setText(now);
    }
    void addLog(const QString &line) { log_->appendPlainText(line); }
    QString logText() const { return log_->toPlainText(); }
    void setFinished()
    {
        finished_ = true;
        emit completeChanged();
    }

private:
    Installer *owner_;
    QLabel *lines_[2] = {};
    QProgressBar *bar_ = nullptr;
    QLabel *now_ = nullptr, *left_ = nullptr;
    QPlainTextEdit *log_ = nullptr;
    QElapsedTimer clock_;
    int startedAt_ = 0;
    bool finished_ = false;
};

class FinishedPage : public QWizardPage
{
public:
    explicit FinishedPage(Installer *owner) : owner_(owner)
    {
        auto *layout = new QVBoxLayout(this);
        words_ = wrapped();
        words_->setTextFormat(Qt::RichText);
        layout->addWidget(words_);
        layout->addStretch();
        eject_ = new QPushButton(QStringLiteral("Eject the card"));
        layout->addWidget(eject_, 0, Qt::AlignLeft);
        ejected_ = wrapped();
        layout->addWidget(ejected_);
        free_ = new QPushButton(QStringLiteral("Free up this computer's disk space"));
        layout->addWidget(free_, 0, Qt::AlignLeft);
        // (Not finished: what was converted for it, kept to carry on from.)
        clear_ = new QPushButton(QStringLiteral("Delete the converted files"));
        layout->addWidget(clear_, 0, Qt::AlignLeft);
        cleared_ = wrapped();
        layout->addWidget(cleared_);
        connect(clear_, &QPushButton::clicked, this, [this]()
                {
                    owner_->clearConverted();
                    clear_->setEnabled(false);
                    say(cleared_, QStringLiteral("Deleted. The next run starts from the beginning."));
                });
        connect(eject_, &QPushButton::clicked, this, [this]()
                {
                    say(ejected_, detect::eject(owner_->card_) ? QStringLiteral("You can take the card out now.")
                                                               : QStringLiteral("Eject it from your system's file manager, then take it out."));
                });
        connect(free_, &QPushButton::clicked, this, [this]()
                {
                    QDir(owner_->cacheFolder()).removeRecursively();
                    free_->setEnabled(false);
                    free_->setText(QStringLiteral("Disk space freed"));
                });
    }
    void initializePage() override
    {
        setFinalPage(true);
        QStringList titles, start, missing;
        for (int g = 0; g < hldata::kGameCount; ++g)
        {
            if (owner_->gameMaps_[g].isEmpty())
                continue;
            titles << gameTitle(g);
            const QString rom = QStringLiteral("<b>%1</b>").arg(QLatin1String(hlds::install::kRomNames[g]));
            (detect::findRom(g, owner_->device_).isEmpty() ? missing : start) << rom;
        }
        if (owner_->succeeded_)
        {
            const bool folder = detect::volumeOf(owner_->card_).system;
            setTitle(QStringLiteral("%1 %2 %3").arg(listed(titles), titles.size() > 1 ? QStringLiteral("are") : QStringLiteral("is"),
                                                    folder ? QStringLiteral("ready") : QStringLiteral("on your card")));
            QString text;
            if (owner_->failed_ > 0)
                text += QStringLiteral("<p style='color:%1'><b>%2 maps could not be converted</b>, and are left out. Show details on the last page says which.</p>")
                            .arg(QLatin1String(kOrange)).arg(owner_->failed_);
            text += folder ? QStringLiteral("<p><b>What to do now:</b></p><ol><li>To play on a console, copy everything in %1 to the "
                                            "root of its SD card.</li>").arg(QDir::toNativeSeparators(owner_->card_).toHtmlEscaped())
                           : QStringLiteral("<p><b>What to do now:</b></p><ol><li>Eject the card, and put it in your console.</li>");
            if (!missing.isEmpty())
                text += QStringLiteral("<li>Copy %1 to the root of the card; %2 not found here.</li>")
                            .arg(listed(missing), missing.size() > 1 ? QStringLiteral("they were") : QStringLiteral("it was"));
            start << missing;
            text += start.size() > 1 ? QStringLiteral("<li>Start a game from your console's menu: each has its own "
                                                      "program, %1.</li>").arg(listed(start))
                                     : QStringLiteral("<li>Start %1 from your console's menu.</li>").arg(listed(start));
            text += QStringLiteral("</ol>");
            words_->setText(text);
        }
        else if (owner_->stopping_)
        {
            setTitle(QStringLiteral("Stopped"));
            words_->setText(QStringLiteral("<p>The installation was stopped before it finished.</p>"
                                           "<p>What was converted is kept on this computer: run this again to carry on "
                                           "from there, or delete it below. Your card still works as it did.</p>"));
        }
        else
        {
            setTitle(QStringLiteral("The installation did not finish"));
            words_->setText(QStringLiteral("<p>%1</p><p>Run this again to carry on: nothing done so far is lost, and your card still works as it did.</p>")
                                .arg(owner_->why_.toHtmlEscaped()));
        }
        eject_->setVisible(owner_->succeeded_ && !detect::volumeOf(owner_->card_).system);
        free_->setVisible(owner_->succeeded_);
        clear_->setVisible(!owner_->succeeded_);
    }

private:
    Installer *owner_;
    QLabel *words_ = nullptr, *ejected_ = nullptr, *cleared_ = nullptr;
    QPushButton *eject_ = nullptr, *free_ = nullptr, *clear_ = nullptr;
};

Installer::Installer(QWidget *parent, bool inHub) : QWizard(parent), inHub_(inHub)
{
    // (In the hub it is a part of its window, not a window of its own.)
    if (inHub_)
        setWindowFlags(Qt::Widget);
    setWindowTitle(QStringLiteral("Half-Life DS Installer %1").arg(QString::fromLatin1(hlds::kConverterVersion)));
    setWizardStyle(inHub_ ? QWizard::ClassicStyle : QWizard::ModernStyle);
    setOption(QWizard::NoBackButtonOnLastPage);
    setOption(QWizard::NoCancelButtonOnLastPage);
    resize(720, 500);
    setPage(Welcome, new WelcomePage);
    setPage(Game, new GamePage(this));
    setPage(Console, new ConsolePage(this));
    setPage(Choose, new ChoosePage(this));
    setPage(Card, new CardPage(this));
    setPage(Ready, new ReadyPage(this));
    setPage(Installing, new InstallingPage(this));
    setPage(Finished, new FinishedPage(this));
    setButtonText(QWizard::FinishButton, QStringLiteral("Close"));

    // Where it has got to: down the side; in the hub, whose menu is there, a
    // strip the hub puts above (stepStrip).
    static constexpr const char *kSteps[] = {"Welcome", "Your games", "Console", "What to install", "SD card", "Ready", "Installing", "Finished"};
    if (inHub_)
    {
        strip_ = new QLabel;
        strip_->setTextFormat(Qt::RichText);
        for (const char *word : kSteps)
            stepWords_ << QLatin1String(word);
    }
    else
    {
        auto *side = new QWidget;
        side->setStyleSheet(QStringLiteral("background: #1b1b1f;"));
        side->setMinimumWidth(170);
        auto *column = new QVBoxLayout(side);
        column->setContentsMargins(18, 24, 12, 18);
        column->setSpacing(14);
        auto *title = new QLabel(QStringLiteral("Half-Life DS"));
        title->setStyleSheet(QStringLiteral("color: %1; font-size: 16pt; font-weight: 700;").arg(QLatin1String(kOrange)));
        column->addWidget(title);
        column->addSpacing(10);
        for (const char *word : kSteps)
        {
            auto *label = new QLabel(QLatin1String(word));
            steps_.push_back(label);
            column->addWidget(label);
        }
        column->addStretch();
        setSideWidget(side);
    }
    connect(this, &QWizard::currentIdChanged, this, &Installer::showStep);
    showStep(Welcome);
}

void Installer::showStep(int id)
{
    if (strip_ != nullptr)
    {
        QStringList words;
        for (int n = 0; n < stepWords_.size(); ++n)
            words << QStringLiteral("<span style='color:%1;%2'>%3</span>")
                         .arg(QLatin1String(n == id ? kOrange : n < id ? kDim : kFaint),
                              n == id ? QStringLiteral("font-weight:700") : QString(), stepWords_[n]);
        strip_->setText(words.join(QStringLiteral("<span style='color:%1'> &nbsp;\u203A&nbsp; </span>").arg(QLatin1String(kFaint))));
    }
    for (std::size_t n = 0; n < steps_.size(); ++n)
    {
        const int at = static_cast<int>(n);
        steps_[n]->setStyleSheet(at == id ? QStringLiteral("color: white; font-weight: 700;")
                                 : at < id ? QStringLiteral("color: #9a9aa2;")
                                           : QStringLiteral("color: #5c5c64;"));
    }
}

QString Installer::cacheFolder() const
{
    return cache_.isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + QStringLiteral("/install") : cache_;
}

int Installer::chosenMapCount() const
{
    int count = 0;
    for (const QStringList &maps : gameMaps_)
        count += static_cast<int>(maps.size());
    return count;
}

std::uint64_t Installer::neededSpace() const
{
    // (Each game has its own shared archive: spaceFor counts it.)
    // (Maps taken off take nothing.)
    std::uint64_t needed = 0;
    for (int g = 0; g < hldata::kGameCount; ++g)
    {
        if (!gameMaps_[g].isEmpty() && !kept_[g] && cardMode_[g] != hlds::install::CardMode::Remove)
            needed += spaceFor(static_cast<int>(gameMaps_[g].size()));
    }
    return needed;
}

void Installer::start()
{
    if (worker_ != nullptr)
        return;
    QSettings().setValue(QStringLiteral("game"), game_);
    auto *page = static_cast<InstallingPage *>(this->page(Installing));
    InstallWorker::Job job;
    for (int g = 0; g < hldata::kGameCount; ++g)
    {
        if (gameMaps_[g].isEmpty())
            continue;
        if (kept_[g])
        {
            job.kept << g;
            continue;
        }
        std::vector<std::string> maps;
        for (const QString &map : gameMaps_[g])
            maps.push_back(map.toStdString());
        job.games.push_back({gameFolders_[g], gameMaps_[g],
                             QString::fromStdString(startMapOf(static_cast<hldata::GameId>(g), maps)), cardMode_[g],
                             g != hldata::kGameDecay || addon_, hd_ && !hlds::hdFolder(gameFolders_[g].toStdWString()).empty()});
    }
    job.card = card_;
    job.cache = cacheFolder();
    // (Every game's program there is: the copy takes an expansion's only
    // with its data.)
    for (int g = 0; g < hldata::kGameCount; ++g)
        job.roms << detect::findRom(g, device_);
    job.ptexconv = ptexconv_;
    job.textures = textures_;
    job.pakTier = pakTier_;
    job.threads = threads_;
    job.language = language_;
    job.device = device_;
    const bool converts = !job.games.isEmpty();
    // A note of what this run is, for the next to offer to carry on if it
    // does not finish (unfinished()).
    // (None of one that only copies programs: it is done in seconds.)
    if (converts)
        writeMarker(QStringLiteral("convert"));
    page->setConverting(converts);
    worker_ = new InstallWorker(std::move(job), this);
    connect(worker_, &InstallWorker::step, this, [this, page](int step)
            {
                page->showLines(step - 1);
                if (step == 2)
                    writeMarker(QStringLiteral("copy"));
            });
    connect(worker_, &InstallWorker::progress, this, [this, page](int permille, const QString &now)
            {
                page->setProgress(permille, now);
                emit progressed(permille, now);
            });
    connect(worker_, &InstallWorker::logLine, this, [page](const QString &line) { page->addLog(line); });
    connect(worker_, &InstallWorker::finishedRun, this, [this, page, onlyPrograms = !converts](bool ok, const QString &why)
            {
                succeeded_ = ok;
                why_ = why;
                failed_ = worker_->failedMaps();
                worker_->wait();
                if (ok && !onlyPrograms)
                    QFile::remove(markerFile());
                page->setFinished();
                button(QWizard::CancelButton)->setEnabled(true);
                emit installDone(ok);
                next();
            });
    worker_->start();
    emit runStarted();
}

bool Installer::running() const { return worker_ != nullptr && worker_->isRunning(); }

void Installer::reject()
{
    // A run going on: asked first, and it is stopped, not abandoned.
    if (running())
    {
        askToStop();
        return;
    }
    QWizard::reject();
}

bool Installer::askToStop()
{
    if (!running() || stopping_)
        return true;
    const auto answer = QMessageBox::question(this, QStringLiteral("Stop installing?"),
                                              QStringLiteral("What is done so far is kept, and running this again carries on from there."));
    if (answer != QMessageBox::Yes)
        return false;
    stopRun();
    return true;
}

void Installer::stopRun()
{
    if (!running() || stopping_)
        return;
    stopping_ = true;
    worker_->stop();
    static_cast<InstallingPage *>(page(Installing))->setProgress(-1, QStringLiteral("Stopping..."));
    button(QWizard::CancelButton)->setEnabled(false);
}

QString Installer::logText() const
{
    return static_cast<const InstallingPage *>(page(Installing))->logText();
}

QString Installer::markerFile() const
{
    return cacheFolder() + QStringLiteral("/install.ini");
}

void Installer::writeMarker(const QString &stage) const
{
    QDir().mkpath(cacheFolder());
    QSettings note(markerFile(), QSettings::IniFormat);
    note.clear();
    note.setValue(QStringLiteral("version"), QString::fromLatin1(hlds::kConverterVersion));
    note.setValue(QStringLiteral("started"), QDateTime::currentDateTime().toString(Qt::ISODate));
    note.setValue(QStringLiteral("stage"), stage);
    note.setValue(QStringLiteral("valve"), game_);
    note.setValue(QStringLiteral("card"), card_);
    note.setValue(QStringLiteral("device"), QString::fromLatin1(hlds::install::deviceName(device_)));
    note.setValue(QStringLiteral("textures"), textures_);
    note.setValue(QStringLiteral("pakTier"), pakTier_);
    note.setValue(QStringLiteral("addon"), addon_);
    note.setValue(QStringLiteral("hd"), hd_);
    note.setValue(QStringLiteral("language"), language_);
    note.setValue(QStringLiteral("ptexconv"), ptexconv_);
    for (int g = 0; g < hldata::kGameCount; ++g)
    {
        const hldata::GameInfo &info = hldata::gameInfo(static_cast<hldata::GameId>(g));
        note.setValue(QStringLiteral("folders/%1").arg(QLatin1String(info.steamDir)), gameFolders_[g]);
        note.setValue(QStringLiteral("maps/%1").arg(QLatin1String(info.steamDir)), kept_[g] ? QStringList() : gameMaps_[g]);
        note.setValue(QStringLiteral("modes/%1").arg(QLatin1String(info.steamDir)), static_cast<int>(cardMode_[g]));
    }
    note.sync();
}

Installer::Unfinished Installer::unfinished() const
{
    Unfinished was;
    if (!QFileInfo::exists(markerFile()))
        return was;
    const QSettings note(markerFile(), QSettings::IniFormat);
    was.found = true;
    was.version = note.value(QStringLiteral("version")).toString();
    was.stage = note.value(QStringLiteral("stage")).toString();
    was.valve = note.value(QStringLiteral("valve")).toString();
    was.card = note.value(QStringLiteral("card")).toString();
    hlds::install::deviceFromName(note.value(QStringLiteral("device")).toString().toStdString(), was.device);
    was.textures = note.value(QStringLiteral("textures"), true).toBool();
    was.pakTier = note.value(QStringLiteral("pakTier"), false).toBool();
    was.addon = note.value(QStringLiteral("addon"), true).toBool();
    was.hd = note.value(QStringLiteral("hd"), false).toBool();
    was.language = note.value(QStringLiteral("language")).toString();
    was.ptexconv = note.value(QStringLiteral("ptexconv")).toString();
    for (int g = 0; g < hldata::kGameCount; ++g)
    {
        const hldata::GameInfo &info = hldata::gameInfo(static_cast<hldata::GameId>(g));
        was.maps[g] = note.value(QStringLiteral("maps/%1").arg(QLatin1String(info.steamDir))).toStringList();
        const int mode = note.value(QStringLiteral("modes/%1").arg(QLatin1String(info.steamDir)), 0).toInt();
        was.modes[g] = mode >= 0 && mode <= 2 ? static_cast<hlds::install::CardMode>(mode) : hlds::install::CardMode::Replace;
        const QString folder = note.value(QStringLiteral("folders/%1").arg(QLatin1String(info.steamDir))).toString();
        was.total += static_cast<int>(was.maps[g].size());
        if (!was.maps[g].isEmpty() && !folder.isEmpty())
            was.done += InstallWorker::mapsDone(cacheFolder(), folder, was.maps[g], was.textures, was.language, was.pakTier,
                                                g != hldata::kGameDecay || was.addon,
                                                was.hd && !hlds::hdFolder(folder.toStdWString()).empty());
    }
    std::error_code ec;
    for (auto it = std::filesystem::recursive_directory_iterator(cacheFolder().toStdWString(), ec);
         !ec && it != std::filesystem::recursive_directory_iterator(); it.increment(ec))
    {
        std::error_code one;
        if (it->is_regular_file(one))
            was.cacheBytes += it->file_size(one);
    }
    return was;
}

void Installer::carryOn(const Unfinished &was)
{
    game_ = was.valve;
    card_ = was.card;
    convertAnyway_ = true;
    confirmedCard_ = was.card;
    setDevice(was.device);
    textures_ = was.textures;
    pakTier_ = was.pakTier;
    presetAddon_ = was.addon ? 1 : 0;
    presetHd_ = was.hd ? 1 : 0;
    QSettings().setValue(QStringLiteral("pakTier"), was.pakTier);
    presetLanguage_ = was.language;
    ptexconv_ = was.ptexconv;
    preset_.clear();
    presetParts_ = 0;
    // (The very maps it had: some may have been left out one by one.)
    presetMapsOn_ = true;
    for (int g = 0; g < hldata::kGameCount; ++g)
    {
        presetMaps_[g] = was.maps[g];
        presetModes_[g] = was.modes[g];
        if (was.maps[g].isEmpty())
            continue;
        preset_ << QLatin1String(hldata::gameInfo(static_cast<hldata::GameId>(g)).steamDir);
        if (g == hldata::kGameHalfLife)
        {
            for (const QString &map : was.maps[g])
                presetParts_ |= 1 << static_cast<int>(partOfMap(map.toStdString()));
        }
    }
    // Each page as it was, up to Ready, unless one needs the player.
    goToReady(false);
}

void Installer::goToReady(bool askLanguage)
{
    if (currentId() == -1)
        restart();
    while (currentId() < Ready && currentPage() != nullptr && currentPage()->isComplete())
    {
        const int at = currentId();
        // (What language the card was converted in, it does not say.)
        if (askLanguage && at == Game && !hlds::gameLanguages(game_.toStdWString()).empty())
            break;
        next();
        if (currentId() == at)
            break;
    }
}

void Installer::convertAgain(const QString &card)
{
    game_ = QSettings().value(QStringLiteral("game")).toString();
    if (!checkGame(game_.toStdWString()).ok)
        game_.clear();
    card_ = card;
    convertAnyway_ = true;
    confirmedCard_ = card;
    preset_.clear();
    presetParts_ = 0;
    presetMapsOn_ = true;
    const bool ps2 = !game_.isEmpty() && hlds::isPs2Copy(game_.toStdWString());
    for (int g = 0; g < hldata::kGameCount; ++g)
    {
        presetMaps_[g].clear();
        // (Added, not in place of the others: one this computer's copy of
        // the game has not got is then kept as it is.)
        presetModes_[g] = CardMode::Add;
        for (const std::string &map : mapsOnCard(card.toStdWString(), placeOf(g, ps2)))
        {
            presetMaps_[g] << QString::fromStdString(map);
            if (g == hldata::kGameHalfLife)
                presetParts_ |= 1 << static_cast<int>(partOfMap(map));
        }
        // (An empty choice would be every game: a name no game has.)
        if (!presetMaps_[g].isEmpty())
            preset_ << QLatin1String(hldata::gameInfo(static_cast<hldata::GameId>(g)).steamDir);
    }
    if (preset_.isEmpty())
        preset_ << QStringLiteral("-");
    goToReady(true);
}

void Installer::clearConverted()
{
    const QString cache = cacheFolder();
    for (const char *folder : {"card", "stage", "stamps", "results"})
        QDir(cache + QLatin1Char('/') + QLatin1String(folder)).removeRecursively();
    QFile::remove(markerFile());
}
