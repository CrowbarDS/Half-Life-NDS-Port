#include "HomePage.hpp"

#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QProgressBar>
#include <QPushButton>
#include <QVBoxLayout>
#include <QVariant>

#include "CardStatePage.hpp"
#include "CardWatch.hpp"
#include "Common.hpp"
#include "Hub.hpp"
#include "OnlineWatch.hpp"
#include "UpdatePanel.hpp"
#include "HlGame.hpp"
#include "hlds/Converter.hpp"

using namespace common;

HomePage::HomePage(Hub *hub) : hub_(hub)
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(28, 24, 28, 24);
    layout->setSpacing(14);
    auto *title = new QLabel(QStringLiteral("Half-Life on your DS"));
    title->setStyleSheet(QStringLiteral("font-size: 20pt; font-weight: 700;"));
    layout->addWidget(title);

    layout->addWidget(new UpdatePanel(hub_));

    run_ = new QFrame;
    run_->setProperty("notice", true);
    auto *runLayout = new QVBoxLayout(run_);
    auto *runTitle = new QLabel(QStringLiteral("Installing"));
    runTitle->setStyleSheet(QStringLiteral("font-weight: 700;"));
    runLayout->addWidget(runTitle);
    runBar_ = new QProgressBar;
    runBar_->setTextVisible(false);
    runBar_->setRange(0, 0);
    runLayout->addWidget(runBar_);
    auto *runRow = new QHBoxLayout;
    runText_ = wrapped();
    runRow->addWidget(runText_, 1);
    auto *look = new QPushButton(QStringLiteral("Show"));
    runRow->addWidget(look);
    runLayout->addLayout(runRow);
    layout->addWidget(run_);
    connect(look, &QPushButton::clicked, hub_, [this] { hub_->show(Hub::Install); });

    unfinished_ = new QFrame;
    unfinished_->setProperty("notice", true);
    auto *leftLayout = new QVBoxLayout(unfinished_);
    unfinishedText_ = wrapped();
    leftLayout->addWidget(unfinishedText_);
    auto *leftRow = new QHBoxLayout;
    auto *carry = new QPushButton(QStringLiteral("Carry on"));
    leftRow->addWidget(carry);
    auto *over = new QPushButton(QStringLiteral("Delete what was converted"));
    leftRow->addWidget(over);
    leftRow->addStretch(1);
    leftLayout->addLayout(leftRow);
    layout->addWidget(unfinished_);
    connect(carry, &QPushButton::clicked, hub_, &Hub::carryOn);
    connect(over, &QPushButton::clicked, this, [this]
            {
                const auto answer = QMessageBox::question(
                    this, QStringLiteral("Delete what was converted?"),
                    QStringLiteral("The next installation then converts every map from the start. The card is left as it is."));
                if (answer != QMessageBox::Yes)
                    return;
                hub_->installer()->clearConverted();
                emit hub_->changed();
            });

    card_ = new QFrame;
    card_->setProperty("panel", true);
    auto *cardLayout = new QVBoxLayout(card_);
    cardTitle_ = wrapped();
    cardTitle_->setStyleSheet(QStringLiteral("font-weight: 700;"));
    cardLayout->addWidget(cardTitle_);
    cardGames_ = wrapped();
    cardGames_->setTextFormat(Qt::RichText);
    cardLayout->addWidget(cardGames_);
    auto *cardLook = new QPushButton(QStringLiteral("My card"));
    cardLayout->addWidget(cardLook, 0, Qt::AlignLeft);
    layout->addWidget(card_);
    connect(cardLook, &QPushButton::clicked, hub_, [this] { hub_->show(Hub::Card); });
    connect(hub_->cards(), &CardWatch::changed, this, &HomePage::showCard);

    layout->addWidget(wrapped(QStringLiteral(
        "Put Half-Life, Blue Shift, Opposing Force, Decay or They Hunger on your console's SD card, from your own copy of the games.")));
    install_ = new QPushButton(QStringLiteral("Install games on a card"));
    install_->setProperty("main", true);
    layout->addWidget(install_, 0, Qt::AlignLeft);
    connect(install_, &QPushButton::clicked, hub_, [this] { hub_->show(Hub::Install); });
    layout->addStretch(1);
    online_ = wrapped();
    online_->setTextFormat(Qt::RichText);
    layout->addWidget(online_);
    connect(online_, &QLabel::linkActivated, hub_, [this] { hub_->show(Hub::Online); });
    connect(hub_->online(), &OnlineWatch::changed, this, &HomePage::showOnline);
    showOnline();

    showCard();
    connect(hub_, &Hub::changed, this, &HomePage::refresh);
    connect(hub_, &Hub::progressed, this, [this](int permille, const QString &now)
            {
                if (permille >= 0)
                {
                    runBar_->setRange(0, 1000);
                    runBar_->setValue(permille);
                }
                runText_->setText(now);
            });
}

void HomePage::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    refresh();
}

void HomePage::refresh()
{
    // (Looking for an unfinished run goes through the cache: only for a page
    // that is seen.)
    const bool running = hub_->installer()->running();
    if (!run_->isVisibleTo(this) && running)
    {
        runBar_->setRange(0, 0);
        runText_->clear();
    }
    run_->setVisible(running);
    install_->setVisible(!running);
    if (!isVisible())
        return;
    const Installer::Unfinished was = running ? Installer::Unfinished() : hub_->installer()->unfinished();
    unfinished_->setVisible(was.found);
    if (!was.found)
        return;
    QStringList games;
    for (int g = 0; g < hldata::kGameCount; ++g)
    {
        if (!was.maps[g].isEmpty())
            games << gameTitle(g);
    }
    QString text = QStringLiteral("<p><b>An installation was stopped before it finished.</b></p>"
                                  "<p>%1, to %2: %3 of %4 maps converted (%5 on this computer).</p>")
                       .arg(listed(games).toHtmlEscaped(), was.card.toHtmlEscaped())
                       .arg(was.done)
                       .arg(was.total)
                       .arg(sizeText(was.cacheBytes));
    if (was.stage == QLatin1String("copy"))
        text += QStringLiteral("<p>It had begun copying to the card: the card may lack some maps until you carry on.</p>");
    if (was.version != QLatin1String(hlds::kConverterVersion))
        text += QStringLiteral("<p>It was started by another version of this program: this one converts every map again.</p>");
    unfinishedText_->setText(text);
}

void HomePage::showCard()
{
    const CardWatch &watch = *hub_->cards();
    card_->setVisible(!watch.card().isEmpty());
    cardTitle_->setText(QStringLiteral("Your card (%1)").arg(watch.card()));
    QString rows;
    for (const hlds::install::CardGame &game : watch.games())
    {
        const char *colour = nullptr;
        const QString state = CardStatePage::stateOf(game, colour);
        rows += QStringLiteral("<tr><td><b>%1</b></td><td style='padding-left:16px; color:%2'>%3</td></tr>")
                    .arg(CardStatePage::titleOf(game), QLatin1String(colour), state);
    }
    cardGames_->setText(!rows.isEmpty() ? QStringLiteral("<table cellspacing=3>%1</table>").arg(rows)
                        : watch.read()  ? QStringLiteral("None of the games is on it yet.")
                                        : QStringLiteral("Looking at the card..."));
}

void HomePage::showOnline()
{
    const OnlineWatch::Status &status = hub_->online()->status();
    // (Said only when there is something to say.)
    online_->setVisible(status.ok);
    online_->setText(status.consoles == 0
                         ? QStringLiteral("Online: nobody is playing right now. <a href='online'>Online</a>")
                         : QStringLiteral("Online now: <b>%1</b>, <b>%2</b>. <a href='online'>See them</a>")
                               .arg(status.consoles == 1 ? QStringLiteral("1 console") : QStringLiteral("%1 consoles").arg(status.consoles),
                                    status.rooms == 1 ? QStringLiteral("1 game") : QStringLiteral("%1 games").arg(status.rooms)));
}
