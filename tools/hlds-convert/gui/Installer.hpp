#pragma once

// The installer: a few pages, each with one thing to confirm. It finds
// the games and the card by itself, and the player only has to look.

#include <QWizard>

#include <algorithm>
#include <iterator>
#include <vector>

#include "Install.hpp"
#include "RomHeader.hpp"

class QCheckBox;
class QLabel;
class QListWidget;
class QPlainTextEdit;
class QProgressBar;
class InstallWorker;

class Installer : public QWizard
{
    Q_OBJECT
public:
    enum PageId
    {
        Welcome,
        Game,
        Console,
        Choose,
        Card,
        Ready,
        Installing,
        Finished,
    };
    /// `inHub`: a part of the hub's window (Hub.hpp), not one of its own.
    explicit Installer(QWidget *parent = nullptr, bool inHub = false);
    /// In the hub: the steps, and where it has got to, for the hub to put
    /// above it. Null otherwise.
    QLabel *stepStrip() const { return strip_; }

    // What is chosen, as the pages say.
    QString gameFolder() const { return game_; }
    QString cardFolder() const { return card_; }
    void setGameFolder(const QString &folder) { game_ = folder; }
    void setCardFolder(const QString &folder) { card_ = folder; }
    /// The console the card is for (the Console page's choice).
    void setDevice(hlds::install::Device device)
    {
        device_ = device;
        deviceChosen_ = true;
    }
    /// How many maps are to be installed, of every game chosen.
    int chosenMapCount() const;
    /// About how much they come to on the card.
    std::uint64_t neededSpace() const;
    /// (hlds-install-check) these maps alone; and its cache elsewhere.
    void limitMaps(const QStringList &maps) { limit_ = maps; }
    /// (hlds-install-check) these games alone, by their folders' names
    /// (valve, bshift, gearbox), whatever was chosen last.
    void presetGames(const QStringList &games) { preset_ = games; }
    /// (hlds-install-check) these maps left out, of any game, whatever was
    /// chosen last.
    void skipMaps(const QStringList &maps)
    {
        skipPreset_ = maps;
        skipPresetOn_ = true;
    }
    /// (hlds-install-check) what becomes of every game's maps on the card,
    /// in place of Replace.
    void presetCardMode(hlds::install::CardMode mode) { modePreset_ = static_cast<int>(mode); }
    /// (hlds-install-check) whether Decay's add-on is used, in place of what
    /// was chosen last.
    void presetAddon(bool used) { presetAddon_ = used ? 1 : 0; }
    void presetHd(bool used) { presetHd_ = used ? 1 : 0; }
    /// Games whose maps on the card stay (ReadyPage), of those chosen.
    int keptCount() const { return static_cast<int>(std::count(std::begin(kept_), std::end(kept_), true)); }
    void setCacheFolder(const QString &folder) { cache_ = folder; }
    QString cacheFolder() const;
    void start();
    /// A run is going on (or stopping).
    bool running() const;
    /// Asks whether to stop the run, and stops it if so; false: it goes on.
    bool askToStop();
    /// The run going on stopped, without asking (the Cancel button asks).
    void stopRun();
    bool succeeded() const { return succeeded_; }
    /// What the Installing page's details say.
    QString logText() const;

    /// An installation that did not finish, as its cache says (install.ini,
    /// written as it starts and removed once it has finished).
    struct Unfinished
    {
        bool found = false;
        QString version;  ///< the converter's that started it
        QString valve, card, language, ptexconv, stage; ///< stage: convert, copy
        hlds::install::Device device = hlds::install::kDefaultDevice;
        bool textures = true, pakTier = false, addon = true, hd = false;
        QStringList maps[hldata::kGameCount]; ///< each game's to install; empty: not one
        hlds::install::CardMode modes[hldata::kGameCount] = {}; ///< ... and what of its maps on the card
        int done = 0, total = 0; ///< maps converted, as their stamps say, of all
        std::uint64_t cacheBytes = 0;
    };
    Unfinished unfinished() const;
    /// The pages filled in as it was, then gone through up to Ready, or the
    /// first that needs the player (a card not plugged in).
    void carryOn(const Unfinished &was);
    /// The games on the card at `card` to be converted again, each with the
    /// maps it has there (one no longer in the game's folder stays on it).
    /// Gone through up to Ready, or the first page that needs the player.
    void convertAgain(const QString &card);
    /// What was converted gone (a disc image's copy kept: the game, not
    /// what was made of it), and with it the note of an unfinished run.
    void clearConverted();

signals:
    void runStarted();
    void progressed(int permille, const QString &now); ///< permille < 0: not known
    void installDone(bool ok);

protected:
    void reject() override;

private:
    friend class GamePage;
    friend class CardPage;
    friend class ConsolePage;
    friend class ChoosePage;
    friend class ReadyPage;
    friend class InstallingPage;
    friend class FinishedPage;
    void showStep(int id);
    /// From where it is up to Ready, or the first page that is not complete.
    void goToReady(bool askLanguage);
    QString markerFile() const;
    void writeMarker(const QString &stage) const;

    QString game_, card_, ptexconv_, why_; ///< game_: the valve folder (an expansion needs it too)
    QString confirmedCard_; ///< a folder on the computer's own disk the player said to install to anyway
    /// Each game's folder (GameId's order; empty: not there), and its maps
    /// to install (ChoosePage; empty: the game is not installed).
    QString gameFolders_[hldata::kGameCount];
    QStringList gameMaps_[hldata::kGameCount];
    /// What becomes of each game's maps on the card: replaced by those
    /// chosen, added to, or those chosen taken off (ChoosePage).
    hlds::install::CardMode cardMode_[hldata::kGameCount] = {};
    hlds::install::CardMode presetModes_[hldata::kGameCount] = {}; ///< (carryOn, presetMapsOn_)
    int modePreset_ = -1; ///< (presetCardMode) -1: none
    QStringList preset_;
    int presetParts_ = -1;      ///< Half-Life's parts (bits of Part) to tick; -1: as chosen last
    QStringList presetMaps_[hldata::kGameCount]; ///< (carryOn) each game's maps exactly, presetMapsOn_
    bool presetMapsOn_ = false;
    QStringList skipPreset_;    ///< (skipMaps)
    bool skipPresetOn_ = false;
    QString presetLanguage_;    ///< the language to pick once the game is (carryOn)
    QString language_; ///< a translation beside the game (french); empty: English
    QStringList limit_;
    QString cache_;
    bool succeeded_ = false;
    hlds::install::Device device_ = hlds::install::kDefaultDevice;
    bool deviceChosen_ = false;
    bool textures_ = true;
    bool pakTier_ = false; ///< also for a DS with an Expansion Pak (ReadyPage)
    /// The add-on beside a game (Decay's) is used (ChoosePage). True with none.
    bool addon_ = true;
    /// The maps on the card stand as they are: this game's program alone is
    /// put on it (ReadyPage; CardState.hpp's mapsStand).
    bool kept_[hldata::kGameCount] = {};
    bool convertAnyway_ = false; ///< ... and the player wants them converted again all the same
    bool hd_ = false; ///< the high definition packs' models, for the games that have one
    int presetAddon_ = -1; ///< (presetAddon, carryOn) -1: as chosen last
    int presetHd_ = -1;    ///< (presetHd, carryOn) the same
    int threads_ = 0; ///< threads the conversion keeps busy; 0: what suits the computer
    bool stopping_ = false;
    int failed_ = 0;
    InstallWorker *worker_ = nullptr;
    std::vector<QLabel *> steps_;
    bool inHub_ = false;
    QLabel *strip_ = nullptr;
    QStringList stepWords_;
};
