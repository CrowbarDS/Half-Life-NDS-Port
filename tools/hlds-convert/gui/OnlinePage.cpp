#include "OnlinePage.hpp"

#include <QDateTime>
#include <QDesktopServices>
#include <QFrame>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLocale>
#include <QPushButton>
#include <QSettings>
#include <QTreeWidget>
#include <QUrl>
#include <QVBoxLayout>
#include <QVariant>

#include "Common.hpp"
#include "Fetch.hpp"
#include "Hub.hpp"
#include "Install.hpp"
#include "MapNames.hpp"
#include "OnlineWatch.hpp"
#include "hlds/Converter.hpp"

using namespace common;

OnlinePage::OnlinePage(Hub *hub) : hub_(hub)
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(28, 24, 28, 24);
    layout->setSpacing(12);
    auto *title = new QLabel(QStringLiteral("Who is playing now"));
    title->setStyleSheet(QStringLiteral("font-size: 20pt; font-weight: 700;"));
    layout->addWidget(title);
    status_ = wrapped();
    layout->addWidget(status_);
    auto *row = new QHBoxLayout;
    static constexpr const char *kWords[3] = {"consoles online", "games", "players in them"};
    for (int n = 0; n < 3; ++n)
    {
        auto *panel = new QFrame;
        panel->setProperty("panel", true);
        auto *lines = new QVBoxLayout(panel);
        counts_[n] = new QLabel(QStringLiteral("-"));
        counts_[n]->setStyleSheet(QStringLiteral("font-size: 22pt; font-weight: 700; color: %1;").arg(QLatin1String(kOrange)));
        lines->addWidget(counts_[n]);
        auto *word = new QLabel(QLatin1String(kWords[n]));
        word->setStyleSheet(QStringLiteral("color: %1;").arg(QLatin1String(kDim)));
        lines->addWidget(word);
        row->addWidget(panel, 1);
    }
    layout->addLayout(row);
    rooms_ = new QTreeWidget;
    rooms_->setRootIsDecorated(false);
    rooms_->setSelectionMode(QAbstractItemView::NoSelection);
    rooms_->setFocusPolicy(Qt::NoFocus);
    rooms_->setStyleSheet(QStringLiteral("QTreeWidget::item { padding: 5px 8px; }"));
    rooms_->setHeaderLabels({QStringLiteral("Game"), QStringLiteral("Match"), QStringLiteral("Map"), QStringLiteral("Players"), QString()});
    rooms_->header()->setSectionResizeMode(QHeaderView::ResizeToContents);
    layout->addWidget(rooms_, 1);
    note_ = wrapped();
    layout->addWidget(note_);
    auto *how = new QHBoxLayout;
    how->addWidget(wrapped(QStringLiteral("You join from your console: MULTIPLAYER, then ONLINE. Only numbers are shown here, never names.")), 1);
    auto *guide = new QPushButton(QStringLiteral("How to play online"));
    how->addWidget(guide);
    layout->addLayout(how);
    connect(guide, &QPushButton::clicked, this,
            [] { QDesktopServices::openUrl(QUrl(QStringLiteral("https://crowbards.github.io/Half-Life-NDS-Port/guide.html#online"))); });
    // (The room the list leaves when it is not shown.)
    layout->addStretch(0);
    connect(hub_->online(), &OnlineWatch::changed, this, &OnlinePage::refresh);
    refresh();
}

void OnlinePage::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    // A map of the player's own is known by its name too.
    hlds::ConvertOptions look;
    look.gameDir = QSettings().value(QStringLiteral("game")).toString().toStdWString();
    own_ = look.gameDir.empty() ? std::vector<std::string>() : hlds::Converter(look).listMaps();
    refresh();
}

void OnlinePage::refresh()
{
    const OnlineWatch &watch = *hub_->online();
    const OnlineWatch::Status &status = watch.status();
    if (!fetch::possible())
        say(status_, QStringLiteral("This computer has no OpenSSL for this program to read the server with: the website shows who is online."), kOrange);
    else if (!watch.asked())
        say(status_, QStringLiteral("Asking the server..."));
    else if (!status.ok)
        say(status_, QStringLiteral("The server is not answering right now."), kOrange);
    else if (status.consoles == 0)
        say(status_, QStringLiteral("Nobody is online right now: host a game, and others can join it."));
    else
        say(status_, QStringLiteral("As of %1.").arg(QLocale().toString(QDateTime::fromSecsSinceEpoch(status.updated).time(), QLocale::ShortFormat)));
    const int numbers[3] = {status.consoles, status.rooms, status.inRooms};
    for (int n = 0; n < 3; ++n)
        counts_[n]->setText(status.ok ? QString::number(numbers[n]) : QStringLiteral("-"));
    rooms_->clear();
    for (const OnlineWatch::Room &room : status.list)
    {
        const std::string map = hlds::install::mapNamed(room.map, own_);
        auto *item = new QTreeWidgetItem(
            rooms_, {gameTitle(room.game), QString::fromStdString(hlds::install::matchKind(room.game, room.mode, map)),
                     !map.empty()  ? QString::fromStdString(map)
                     : room.map != 0 ? QStringLiteral("another map")
                                     : QStringLiteral("not chosen yet"),
                     QStringLiteral("%1 of %2").arg(room.players).arg(room.most),
                     room.open                    ? QStringLiteral("Open: you can ask to join")
                     : room.players >= room.most ? QStringLiteral("Full")
                                                 : QStringLiteral("Closed")});
        item->setForeground(4, QColor(QLatin1String(room.open ? kGood : kDim)));
    }
    rooms_->setVisible(!status.list.empty());
    note_->setText(status.ok && !status.listed && status.rooms > 0 ? QStringLiteral("The server does not say which games they are.")
                   : status.rooms > static_cast<int>(status.list.size()) && status.listed
                       ? QStringLiteral("%1 more not shown.").arg(status.rooms - static_cast<int>(status.list.size()))
                       : QString());
    note_->setVisible(!note_->text().isEmpty());
}
