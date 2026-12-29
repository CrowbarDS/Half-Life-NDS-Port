#pragma once

// The program's window: a menu down the side, and a page for each thing a
// player does with it. Installing games is the Installer's, unchanged, inside
// the Install page; the other pages are each in a file of their own.

#include <QString>
#include <QWidget>

#include "Installer.hpp"

class CardWatch;
class OnlineWatch;
class QButtonGroup;
class QPushButton;
class QStackedWidget;
class QVBoxLayout;
class Updater;

class Hub : public QWidget
{
    Q_OBJECT
public:
    enum Page
    {
        Home,
        Install,
        Card,
        Online,
        Help,
        Settings,
        PageCount,
    };
    /// `cache`: the converter's cache folder, in place of the user's own
    /// (hlds-install-check).
    explicit Hub(const QString &cache = {}, QWidget *parent = nullptr);
    /// The card Home and My card show.
    CardWatch *cards() const { return cards_; }
    /// Who is playing, for Home, Online and the menu.
    OnlineWatch *online() const { return online_; }
    Updater *updater() const { return updater_; }

    void show(Page page);
    using QWidget::show;
    /// The installer in the Install page: there is always one, made anew once
    /// one is done with.
    Installer *installer() const { return installer_; }
    /// The Install page, with the unfinished run carried on.
    void carryOn();
    /// The Install page, with every game of that card and its maps chosen,
    /// to be converted again.
    void convertAgain();
    /// My card is writing to it: no installation begins, and the window stays.
    void setWriting(bool writing);
    /// A card is being written to, or an installation is going on.
    bool busy() const { return writing_ || installer_->running(); }
    /// What was converted, of an unfinished run or a finished one, deleted
    /// from this computer. Not while a run is going on.
    void clearCache();

signals:
    /// Something a page shows may have changed: a run begun or ended, the
    /// cache cleared.
    void changed();
    void progressed(int permille, const QString &now);

protected:
    void showEvent(QShowEvent *event) override;
    void hideEvent(QHideEvent *event) override;
    void closeEvent(QCloseEvent *event) override;

private:
    void newInstaller();
    void watch();

    QString cache_;
    CardWatch *cards_ = nullptr;
    OnlineWatch *online_ = nullptr;
    Updater *updater_ = nullptr;
    bool writing_ = false;
    QButtonGroup *menu_ = nullptr;
    QPushButton *buttons_[PageCount] = {};
    QStackedWidget *pages_ = nullptr;
    QWidget *installPage_ = nullptr; ///< the strip of steps, over the installer
    QVBoxLayout *installLayout_ = nullptr;
    QWidget *installHolder_ = nullptr;
    Installer *installer_ = nullptr;
    bool closing_ = false; ///< the window closes once the run has stopped
};
