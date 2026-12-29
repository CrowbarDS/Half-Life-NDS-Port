#include "UpdatePanel.hpp"

#include <QDesktopServices>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QProgressBar>
#include <QPushButton>
#include <QVBoxLayout>
#include <QVariant>

#include "Common.hpp"
#include "Hub.hpp"
#include "Updater.hpp"
#include "hlds/Converter.hpp"

using namespace common;

// (The hub's from the start: shown with no parent, it would be a window.)
UpdatePanel::UpdatePanel(Hub *hub) : QFrame(hub), hub_(hub)
{
    setProperty("notice", true);
    auto *layout = new QVBoxLayout(this);
    title_ = wrapped();
    title_->setStyleSheet(QStringLiteral("font-weight: 700;"));
    layout->addWidget(title_);
    text_ = wrapped();
    layout->addWidget(text_);
    bar_ = new QProgressBar;
    bar_->setTextVisible(false);
    layout->addWidget(bar_);
    auto *row = new QHBoxLayout;
    go_ = new QPushButton;
    go_->setProperty("main", true);
    row->addWidget(go_);
    stop_ = new QPushButton(QStringLiteral("Stop"));
    row->addWidget(stop_);
    page_ = new QPushButton(QStringLiteral("Open the download page"));
    row->addWidget(page_);
    notes_ = new QPushButton(QStringLiteral("What is new"));
    row->addWidget(notes_);
    row->addStretch(1);
    layout->addLayout(row);
    connect(go_, &QPushButton::clicked, this, [this] { act(); });
    connect(stop_, &QPushButton::clicked, hub_->updater(), &Updater::stop);
    connect(page_, &QPushButton::clicked, this, [] { QDesktopServices::openUrl(Updater::downloadPage()); });
    connect(notes_, &QPushButton::clicked, this, [this] { QDesktopServices::openUrl(hub_->updater()->notes()); });
    connect(hub_->updater(), &Updater::changed, this, &UpdatePanel::refresh);
    connect(hub_, &Hub::changed, this, &UpdatePanel::refresh);
    refresh();
}

void UpdatePanel::refresh()
{
    const Updater &updater = *hub_->updater();
    const QString newer = updater.newer();
    const Updater::State state = updater.state();
    const bool here = updater.kind() != Updater::Kind::Elsewhere, busy = hub_->busy();
    const bool fetching = state == Updater::State::Fetching, waiting = state == Updater::State::Waiting;
    setVisible(!newer.isEmpty());
    title_->setText(QStringLiteral("Version %1 is out").arg(newer));
    QString text = QStringLiteral("You have %1.").arg(QLatin1String(hlds::kConverterVersion));
    if (state == Updater::State::Failed)
        text = updater.why();
    else if (waiting || (busy && here))
        text = QStringLiteral("It can be put in once the card is done with.");
    else if (fetching)
        text = QStringLiteral("Downloading it...");
    else if (updater.kind() == Updater::Kind::Portable)
        text += QStringLiteral(" The new one comes with a setup: from then on it updates itself. The folder you run this one from can then be deleted.");
    say(text_, text, state == Updater::State::Failed ? kBad : nullptr);
    bar_->setVisible(fetching);
    bar_->setRange(0, updater.permille() < 0 ? 0 : 1000);
    bar_->setValue(qMax(updater.permille(), 0));
    go_->setText(state == Updater::State::Failed ? QStringLiteral("Try again")
                 : updater.kind() == Updater::Kind::Portable ? QStringLiteral("Get the setup")
                                                             : QStringLiteral("Update now"));
    go_->setVisible(here && !fetching);
    go_->setEnabled(!busy && state != Updater::State::Asking);
    stop_->setVisible(fetching);
    page_->setVisible(!here || state == Updater::State::Failed);
}

void UpdatePanel::act()
{
    // What an unfinished installation has converted is of no use to another
    // version: said before, not found out after.
    if (hub_->installer()->unfinished().found)
    {
        const auto answer = QMessageBox::question(
            this, QStringLiteral("Update now?"),
            QStringLiteral("An installation was stopped before it finished. The new version converts its maps again from the start.\n\nUpdate anyway?"));
        if (answer != QMessageBox::Yes)
            return;
    }
    hub_->updater()->update();
}
