#include "HelpPage.hpp"

#include <QClipboard>
#include <QDesktopServices>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QSysInfo>
#include <QUrl>
#include <QVBoxLayout>

#include "Common.hpp"
#include "hlds/Converter.hpp"
#include "hlds/WorkPlan.hpp"

using namespace common;

HelpPage::HelpPage()
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(28, 24, 28, 24);
    layout->setSpacing(12);
    auto *title = new QLabel(QStringLiteral("Help"));
    title->setStyleSheet(QStringLiteral("font-size: 20pt; font-weight: 700;"));
    layout->addWidget(title);

    struct Link
    {
        const char *button, *words, *address;
    };
    static constexpr Link kLinks[] = {
        {"Guide", "How to set up the card, start a game, and play with others.",
         "https://crowbards.github.io/Half-Life-NDS-Port/guide.html"},
        {"Questions", "Which consoles, which versions of the games, and what to do when something fails.",
         "https://crowbards.github.io/Half-Life-NDS-Port/faq.html"},
        {"Report a problem", "On GitHub. Say what you did, and paste the details below.",
         "https://github.com/CrowbarDS/Half-Life-NDS-Port/issues"},
    };
    for (const Link &link : kLinks)
    {
        auto *row = new QHBoxLayout;
        auto *open = new QPushButton(QLatin1String(link.button));
        open->setMinimumWidth(150);
        row->addWidget(open);
        row->addWidget(wrapped(QLatin1String(link.words)), 1);
        layout->addLayout(row);
        const QUrl url(QLatin1String(link.address));
        connect(open, &QPushButton::clicked, this, [url] { QDesktopServices::openUrl(url); });
    }

    // (Nothing of the player's: no folder, no name.)
    const QString details = QStringLiteral("Half-Life DS converter %1\n%2, %3\nQt %4\n%5")
                                .arg(QString::fromLatin1(hlds::kConverterVersion), QSysInfo::prettyProductName(),
                                     QSysInfo::currentCpuArchitecture(), QString::fromLatin1(qVersion()),
                                     QString::fromStdString(hlds::describe(hlds::thisComputer())));
    layout->addSpacing(10);
    auto *what = new QLabel(details);
    what->setTextInteractionFlags(Qt::TextSelectableByMouse);
    what->setStyleSheet(QStringLiteral("background: %1; border: 1px solid %2; padding: 10px;").arg(QLatin1String(kBackDeep), QLatin1String(kLine)));
    layout->addWidget(what);
    auto *copy = new QPushButton(QStringLiteral("Copy these details"));
    layout->addWidget(copy, 0, Qt::AlignLeft);
    connect(copy, &QPushButton::clicked, this, [copy, details]
            {
                QGuiApplication::clipboard()->setText(details);
                copy->setText(QStringLiteral("Copied"));
            });
    layout->addStretch(1);
}
