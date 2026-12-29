#pragma once

// The card the hub looks at: found by itself as it is plugged in, or a folder
// the player chose, and what is on it (CardState.hpp). Home and My card show
// the same one.

#include <QObject>
#include <QString>

#include <vector>

#include "CardState.hpp"
#include "Install.hpp"

class QTimer;

class CardWatch : public QObject
{
    Q_OBJECT
public:
    explicit CardWatch(QObject *parent = nullptr);

    /// Looking goes on while a page that shows it is seen.
    void look(bool on);
    /// The volumes that may be a card, the likeliest first.
    const std::vector<hlds::install::Volume> &volumes() const { return volumes_; }
    /// The one shown; empty: none.
    QString card() const { return card_; }
    void choose(const QString &card);
    /// (hlds-install-check) this folder, whatever is plugged in: a test
    /// never looks at a real card.
    void fix(const QString &folder);
    /// What is on it; not yet `read()`: being read.
    const std::vector<hlds::install::CardGame> &games() const { return games_; }
    bool read() const { return read_; }
    /// Read again: something has been put on it.
    void again();

    /// The converter's own programs (BundledRom.hpp).
    static hlds::install::Programs programs();

signals:
    void changed();

private:
    void refresh();

    QTimer *timer_ = nullptr;
    std::vector<hlds::install::Volume> volumes_;
    std::vector<hlds::install::CardGame> games_;
    QString card_;
    bool byHand_ = false; ///< card_ is a folder that is no volume's root
    bool fixed_ = false;
    bool read_ = false;
    int asked_ = 0; ///< the last reading asked for: an earlier one's answer is dropped
};
