#include "SettingsPage.hpp"

#include <QCoreApplication>
#include <QLabel>
#include <QMessageBox>
#include <QPointer>
#include <QPushButton>
#include <QThread>
#include <QVBoxLayout>

#include <filesystem>

#include "Common.hpp"
#include "Hub.hpp"

using namespace common;

SettingsPage::SettingsPage(Hub *hub) : hub_(hub)
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(28, 24, 28, 24);
    layout->setSpacing(12);
    auto *title = new QLabel(QStringLiteral("Settings"));
    title->setStyleSheet(QStringLiteral("font-size: 20pt; font-weight: 700;"));
    layout->addWidget(title);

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
    const QPointer<SettingsPage> page(this);
    QThread *worker = QThread::create([page, mine, folder]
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
        QMetaObject::invokeMethod(qApp, [page, mine, bytes, folder]
                                  {
            if (!page || page->asked_ != mine || page->hub_->installer()->running())
                return;
            page->cache_->setText(QStringLiteral("%1 in %2").arg(sizeText(bytes), folder));
            page->clear_->setEnabled(bytes > 0);
        }, Qt::QueuedConnection); });
    QObject::connect(worker, &QThread::finished, worker, &QObject::deleteLater);
    worker->start();
}
