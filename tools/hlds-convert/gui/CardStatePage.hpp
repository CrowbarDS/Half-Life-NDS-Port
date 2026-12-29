#pragma once

// My card: which games are on it, whether they are this converter's, and what
// can be done about it: the programs alone put on it, its maps converted
// again, the player's saves kept on the computer and put back.

#include <QWidget>

class Hub;
class QComboBox;
class QLabel;
class QPushButton;
class QVBoxLayout;

namespace hlds::install
{
    struct CardGame;
}

class CardStatePage : public QWidget
{
public:
    explicit CardStatePage(Hub *hub);

    /// A game's state in a line, as Home shows it too; `colour` one of
    /// Common.hpp's.
    static QString stateOf(const hlds::install::CardGame &game, const char *&colour);
    /// Its name: Half-Life's PlayStation 2 version said to be that.
    static QString titleOf(const hlds::install::CardGame &game);
    /// Where the backups go: Documents/Half-Life DS/Saves.
    static QString backupFolder();
    /// (hlds-install-check) somewhere else.
    static void setBackupFolder(const QString &folder);

private:
    void refresh();
    void putPrograms();
    void backUp();
    void restore();
    /// While something is being written: nothing else may begin.
    void setBusy(bool busy, const QString &what = {});

    Hub *hub_;
    QComboBox *cards_ = nullptr;
    QLabel *status_ = nullptr;
    QWidget *gamesBox_ = nullptr;
    QVBoxLayout *games_ = nullptr;
    QWidget *actions_ = nullptr;
    QComboBox *device_ = nullptr;
    QPushButton *programs_ = nullptr, *convert_ = nullptr;
    QLabel *programsNote_ = nullptr, *convertNote_ = nullptr;
    QPushButton *backUp_ = nullptr, *restore_ = nullptr, *open_ = nullptr;
    QLabel *said_ = nullptr;
    bool busy_ = false;
};
