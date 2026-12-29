#pragma once

// Who is playing online now: how many, and each game that is open.

#include <QWidget>

#include <string>
#include <vector>

class Hub;
class QLabel;
class QTreeWidget;

class OnlinePage : public QWidget
{
public:
    explicit OnlinePage(Hub *hub);

protected:
    void showEvent(QShowEvent *event) override;

private:
    void refresh();

    Hub *hub_;
    QLabel *status_ = nullptr;
    QLabel *counts_[3] = {};
    QTreeWidget *rooms_ = nullptr;
    QLabel *note_ = nullptr;
    std::vector<std::string> own_; ///< the maps in the player's own game folder
};
