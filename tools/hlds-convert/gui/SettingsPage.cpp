#include "SettingsPage.hpp"

#include <QCheckBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QVBoxLayout>

#include <filesystem>

#include "Common.hpp"
#include "Fetch.hpp"
#include "Hub.hpp"
#include "UpdatePanel.hpp"
#include "Updater.hpp"
#include "hlds/Converter.hpp"

using namespace common;

SettingsPage::SettingsPage(Hub *hub) : hub_(hub)
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(28, 24, 28, 24);
    layout->setSpacing(12);
    auto *title = new QLabel(QStringLiteral("Settings"));
    title->setStyleSheet(QStringLiteral("font-size: 20pt; font-weight: 700;"));
    layout->addWidget(title);

    auto *updates = new QLabel(QStringLiteral("New versions"));
    updates->setStyleSheet(QStringLiteral("font-size: 12pt; font-weight: 600;"));
    layout->addWidget(updates);
    auto *look = new QCheckBox(QStringLiteral("Look for a new version of this program once a day"));
    look->setChecked(Updater::wanted());
    layout->addWidget(look);
    connect(look, &QCheckBox::toggled, this, [](bool on) { Updater::setWanted(on); });
    layout->addWidget(wrapped(QStringLiteral("It asks GitHub, where the project is. Nothing is installed unless you say so.")));
    auto *row = new QHBoxLayout;
    check_ = new QPushButton(QStringLiteral("Look now"));
    row->addWidget(check_);
    updates_ = wrapped();
    row->addWidget(updates_, 1);
    layout->addLayout(row);
    connect(check_, &QPushButton::clicked, hub_->updater(), &Updater::check);
    connect(hub_->updater(), &Updater::changed, this, &SettingsPage::showUpdates);
    showUpdates();
    layout->addWidget(new UpdatePanel(hub_));
    layout->addSpacing(12);

    auto *heading = new QLabel(QStringLiteral("Converted files"));
    heading->setStyleSheet(QStringLiteral("font-size: 12pt; font-weight: 600;"));
    layout->addWidget(heading);
    layout->addWidget(wrapped(QStringLiteral(
        "What was converted is kept on this computer, so that the next installation takes less time. Nothing on a card is "
        "touched by deleting it.")));
    cache_ = wrapped();
    layout->addWidget(cache_);
    clear_ = new QPushButton(QStringLiteral("Delete the converted files"));
    layout->addWidget(clear_, 0, Qt::AlignLeft);
    connect(clear_, &QPushButton::clicked, this, [this]
            {
                const auto answer = QMessageBox::question(
                    this, QStringLiteral("Delete the converted files?"),
                    QStringLiteral("The next installation then converts every map from the start, and copies a disc image's game again."));
                if (answer == QMessageBox::Yes)
                    hub_->clearCache();
            });
    layout->addStretch(1);
    connect(hub_, &Hub::changed, this, [this]
            {
                if (isVisible())
                    measure();
            });
}

void SettingsPage::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    measure();
}

void SettingsPage::measure()
{
    const bool running = hub_->installer()->running();
    const QString folder = hub_->installer()->cacheFolder();
    clear_->setEnabled(false);
    cache_->setText(running ? QStringLiteral("In use: an installation is going on.") : QStringLiteral("Measuring..."));
    if (running)
        return;
    // (Tens of thousands of files: off the window's thread.)
    const int mine = ++asked_;
    runApart(
        this, [folder]
        {
            std::uint64_t bytes = 0;
            std::error_code ec;
            for (auto it = std::filesystem::recursive_directory_iterator(folder.toStdWString(), ec);
                 !ec && it != std::filesystem::recursive_directory_iterator(); it.increment(ec))
            {
                std::error_code one;
                if (it->is_regular_file(one))
                {
                    const std::uint64_t size = it->file_size(one);
                    bytes += one ? 0 : size;
                }
            }
            return bytes;
        },
        [this, mine, folder](std::uint64_t bytes)
        {
            if (asked_ != mine || hub_->installer()->running())
                return;
            cache_->setText(QStringLiteral("%1 in %2").arg(sizeText(bytes), folder));
            clear_->setEnabled(bytes > 0);
        });
}

void SettingsPage::showUpdates()
{
    const Updater &updater = *hub_->updater();
    const bool idle = updater.state() == Updater::State::Idle || updater.state() == Updater::State::Failed;
    check_->setEnabled(fetch::possible() && idle);
    if (!fetch::possible())
        say(updates_, QStringLiteral("This computer has no OpenSSL for this program to ask with: the website has the newest version."), kOrange);
    else if (updater.state() == Updater::State::Asking)
        say(updates_, QStringLiteral("Asking..."));
    // (With a newer version, the panel below says it all.)
    else if (updater.state() == Updater::State::Failed && updater.newer().isEmpty())
        say(updates_, updater.why(), kBad);
    else if (updater.answered() && updater.newer().isEmpty())
        say(updates_, QStringLiteral("%1 is the newest version.").arg(QLatin1String(hlds::kConverterVersion)), kGood);
    else
        updates_->clear();
}
