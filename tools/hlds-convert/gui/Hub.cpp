#include "Hub.hpp"

#include <QApplication>
#include <QButtonGroup>
#include <QCloseEvent>
#include <QDir>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QStackedWidget>
#include <QVBoxLayout>

#include "CardStatePage.hpp"
#include "CardWatch.hpp"
#include "Common.hpp"
#include "HelpPage.hpp"
#include "HomePage.hpp"
#include "OnlinePage.hpp"
#include "OnlineWatch.hpp"
#include "SettingsPage.hpp"
#include "Updater.hpp"
#include "hlds/Converter.hpp"

using namespace common;

Hub::Hub(const QString &cache, QWidget *parent) : QWidget(parent), cache_(cache)
{
    cards_ = new CardWatch(this);
    online_ = new OnlineWatch(this);
    updater_ = new Updater(this);
    updater_->busy = [this] { return busy(); };
    connect(updater_, &Updater::replaced, qApp, &QCoreApplication::quit);
    setWindowTitle(QString::fromLatin1(kProgramName));
    resize(960, 640);
    auto *across = new QHBoxLayout(this);
    across->setContentsMargins(0, 0, 0, 0);
    across->setSpacing(0);

    auto *side = new QWidget;
    side->setObjectName(QStringLiteral("side"));
    side->setAttribute(Qt::WA_StyledBackground);
    // (As wide as its words, in whatever font the system has.)
    side->setMinimumWidth(190);
    side->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Preferred);
    side->setStyleSheet(QStringLiteral(
        "#side { background: %1; border-right: 1px solid %2; }"
        "#side QPushButton { border: 0; border-left: 3px solid transparent; padding: 10px 14px; color: %3;"
        " font-size: 11pt; text-align: left; }"
        "#side QPushButton:hover { color: %4; background: %5; }"
        "#side QPushButton:focus { color: %4; }"
        "#side QPushButton:checked { color: %6; border-left-color: %6; background: %5; font-weight: 600; }")
                            .arg(QLatin1String(kBackDeep), QLatin1String(kLine), QLatin1String(kDim), QLatin1String(kText),
                                 QLatin1String(kPanel), QLatin1String(kOrange)));
    auto *column = new QVBoxLayout(side);
    column->setContentsMargins(0, 20, 0, 14);
    column->setSpacing(2);
    auto *title = new QLabel(QStringLiteral("<span style='color:%1'>HALF-LIFE</span> DS").arg(QLatin1String(kOrange)));
    title->setStyleSheet(QStringLiteral("font-size: 15pt; font-weight: 700; padding: 0 17px 14px 17px;"));
    column->addWidget(title);
    menu_ = new QButtonGroup(this);
    static constexpr const char *kNames[PageCount] = {"Home", "Install games", "My card", "Online", "Help", "Settings"};
    for (int n = 0; n < PageCount; ++n)
    {
        buttons_[n] = new QPushButton;
        buttons_[n]->setText(QLatin1String(kNames[n]));
        buttons_[n]->setCheckable(true);
        buttons_[n]->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        menu_->addButton(buttons_[n], n);
        column->addWidget(buttons_[n]);
    }
    column->addStretch();
    // (Without the commit a development build has after it: Help says it all.)
    auto *version = new QLabel(QString::fromLatin1(hlds::kConverterVersion).section(QStringLiteral("-g"), 0, 0));
    version->setStyleSheet(QStringLiteral("color: %1; padding: 0 17px;").arg(QLatin1String(kFaint)));
    column->addWidget(version);
    across->addWidget(side);

    pages_ = new QStackedWidget;
    across->addWidget(pages_, 1);
    installPage_ = new QWidget;
    installLayout_ = new QVBoxLayout(installPage_);
    installLayout_->setContentsMargins(0, 0, 0, 0);
    // (Before the pages: they ask it whether a run was left unfinished.)
    newInstaller();
    auto *home = new HomePage(this);
    pages_->addWidget(home);
    pages_->addWidget(installPage_);
    pages_->addWidget(new CardStatePage(this));
    pages_->addWidget(new OnlinePage(this));
    pages_->addWidget(new HelpPage);
    pages_->addWidget(new SettingsPage(this));
    connect(menu_, &QButtonGroup::idClicked, this, [this](int id) { show(static_cast<Page>(id)); });
    connect(online_, &OnlineWatch::changed, this, [this]
            {
                const int consoles = online_->status().consoles;
                buttons_[Online]->setText(consoles > 0 ? QStringLiteral("Online (%1)").arg(consoles) : QStringLiteral("Online"));
            });
    show(Home);
}

void Hub::show(Page page)
{
    buttons_[page]->setChecked(true);
    pages_->setCurrentIndex(page);
    watch();
}

void Hub::watch()
{
    const int page = pages_->currentIndex();
    cards_->look(isVisible() && (page == Home || page == Card));
    online_->look(isVisible());
}

void Hub::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    watch();
    updater_->daily();
}

void Hub::hideEvent(QHideEvent *event)
{
    QWidget::hideEvent(event);
    watch();
}

void Hub::newInstaller()
{
    // (The one before may be what called this: deleted once it has returned.)
    if (installHolder_ != nullptr)
    {
        installHolder_->hide();
        installHolder_->deleteLater();
    }
    installHolder_ = new QWidget;
    auto *layout = new QVBoxLayout(installHolder_);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    installer_ = new Installer(installHolder_, true);
    if (!cache_.isEmpty())
        installer_->setCacheFolder(cache_);
    QLabel *strip = installer_->stepStrip();
    strip->setContentsMargins(18, 12, 18, 12);
    layout->addWidget(strip);
    layout->addWidget(installer_, 1);
    installLayout_->addWidget(installHolder_);
    connect(installer_, &Installer::runStarted, this, &Hub::changed);
    connect(installer_, &Installer::progressed, this, &Hub::progressed);
    connect(installer_, &Installer::installDone, this, [this](bool)
            {
                emit changed();
                cards_->again();
                if (closing_)
                    close();
            });
    // (Cancelled, or closed on its last page.)
    connect(installer_, &QDialog::finished, this, [this](int)
            {
                newInstaller();
                emit changed();
                show(Home);
            });
}

void Hub::carryOn()
{
    const Installer::Unfinished was = installer_->unfinished();
    if (!was.found || installer_->running())
        return;
    // (From its first page, wherever the player had got to in this one.)
    newInstaller();
    show(Install);
    installer_->carryOn(was);
}

void Hub::convertAgain()
{
    if (installer_->running() || writing_ || cards_->card().isEmpty())
        return;
    newInstaller();
    show(Install);
    installer_->convertAgain(cards_->card());
}

void Hub::setWriting(bool writing)
{
    writing_ = writing;
    emit changed();
    // (The Install page would let one begin.)
    installPage_->setEnabled(!writing);
}

void Hub::clearCache()
{
    if (installer_->running())
        return;
    QDir(installer_->cacheFolder()).removeRecursively();
    // (What it had found may have been in there: a disc image's copy.)
    newInstaller();
    emit changed();
}

void Hub::closeEvent(QCloseEvent *event)
{
    // (It takes seconds, and says so.)
    if (writing_)
    {
        event->ignore();
        return;
    }
    // A run going on is stopped, not abandoned: the window goes when it has.
    if (installer_->running())
    {
        event->ignore();
        if (!closing_ && installer_->askToStop())
        {
            closing_ = true;
            if (installer_->running())
                show(Install);
            else
                close();
        }
        return;
    }
    event->accept();
}
