#pragma once

// "Version X is out", with what can be done about it: on Home, and in
// Settings. Not shown while there is none.

#include <QFrame>

class Hub;
class QLabel;
class QProgressBar;
class QPushButton;

class UpdatePanel : public QFrame
{
public:
    explicit UpdatePanel(Hub *hub);

private:
    void refresh();
    void act();

    Hub *hub_;
    QLabel *title_ = nullptr, *text_ = nullptr;
    QProgressBar *bar_ = nullptr;
    QPushButton *go_ = nullptr, *notes_ = nullptr, *page_ = nullptr, *stop_ = nullptr;
};
