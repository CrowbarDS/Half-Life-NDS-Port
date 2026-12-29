#pragma once

// The hub's first page: what there is to say now, and the way to the rest.

#include <QWidget>

class Hub;
class QFrame;
class QLabel;
class QProgressBar;
class QPushButton;

class HomePage : public QWidget
{
public:
    explicit HomePage(Hub *hub);

protected:
    void showEvent(QShowEvent *event) override;

private:
    void refresh();
    void showCard();
    void showOnline();

    Hub *hub_;
    QFrame *unfinished_ = nullptr; ///< a run left unfinished
    QLabel *unfinishedText_ = nullptr;
    QFrame *run_ = nullptr;        ///< the one going on
    QLabel *runText_ = nullptr;
    QProgressBar *runBar_ = nullptr;
    QFrame *card_ = nullptr;       ///< the card, and what is on it
    QLabel *cardTitle_ = nullptr, *cardGames_ = nullptr;
    QLabel *online_ = nullptr;
    QPushButton *install_ = nullptr;
};
