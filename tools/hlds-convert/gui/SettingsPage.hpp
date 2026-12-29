#pragma once

// The hub's own settings, and what it keeps on this computer.

#include <QWidget>

class Hub;
class QLabel;
class QPushButton;

class SettingsPage : public QWidget
{
public:
    explicit SettingsPage(Hub *hub);

protected:
    void showEvent(QShowEvent *event) override;

private:
    void measure();
    void showUpdates();

    Hub *hub_;
    QLabel *updates_ = nullptr;
    QPushButton *check_ = nullptr;
    QLabel *cache_ = nullptr;
    QPushButton *clear_ = nullptr;
    int asked_ = 0; ///< the last measure asked for: an earlier one's answer is dropped
};
