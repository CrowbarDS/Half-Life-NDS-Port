#include "CardWatch.hpp"

#include <QDir>
#include <QTimer>

#include "Common.hpp"
#include "Detect.hpp"
#include "hlds/Converter.hpp"

using namespace common;
using namespace hlds::install;

CardWatch::CardWatch(QObject *parent) : QObject(parent)
{
    timer_ = new QTimer(this);
    timer_->setInterval(2000);
    connect(timer_, &QTimer::timeout, this, &CardWatch::refresh);
}

Programs CardWatch::programs()
{
    Programs all;
    for (int game = 0; game < kRomGames; ++game)
        all[static_cast<std::size_t>(game)] = bundledRom(game);
    return all;
}

void CardWatch::look(bool on)
{
    if (on == timer_->isActive())
        return;
    if (!on)
    {
        timer_->stop();
        return;
    }
    timer_->start();
    refresh();
}

void CardWatch::choose(const QString &card)
{
    const QString folder = QDir::cleanPath(card);
    byHand_ = true;
    for (const Volume &volume : volumes_)
        byHand_ = byHand_ && fromPath(volume.root) != folder;
    if (folder == card_)
        return;
    card_ = folder;
    again();
}

void CardWatch::fix(const QString &folder)
{
    fixed_ = true;
    byHand_ = true;
    volumes_.clear();
    card_ = QDir::cleanPath(folder);
    again();
}

void CardWatch::refresh()
{
    if (fixed_)
        return;
    std::vector<Volume> now = rankVolumes(detect::volumes(), 0);
    bool same = now.size() == volumes_.size();
    for (std::size_t n = 0; same && n < now.size(); ++n)
        same = now[n].root == volumes_[n].root;
    volumes_ = std::move(now);
    // The card taken out: the likeliest of those left, or none.
    bool there = byHand_ && QDir(card_).exists();
    for (const Volume &volume : volumes_)
        there = there || fromPath(volume.root) == card_;
    if (there && !card_.isEmpty())
    {
        if (!same)
            emit changed();
        return;
    }
    byHand_ = false;
    // (One with our games on it before any other.)
    const Volume *best = volumes_.empty() ? nullptr : &volumes_.front();
    for (const Volume &volume : volumes_)
    {
        bool ours = false;
        for (int place = 0; place < kPlaces; ++place)
            ours = ours || gameDataIn(volume.root / "_nds" / "hl_nds" / "data", place);
        if (ours)
        {
            best = &volume;
            break;
        }
    }
    const QString was = card_;
    card_ = best != nullptr ? fromPath(best->root) : QString();
    if (card_ != was)
        again();
    else if (!same)
        emit changed();
}

void CardWatch::again()
{
    games_.clear();
    read_ = card_.isEmpty();
    const int mine = ++asked_;
    if (!card_.isEmpty())
    {
        // (A card is slow, and its programs are read whole.)
        const std::filesystem::path card = card_.toStdWString();
        runApart(
            this, [card] { return gamesOnCard(card, programs(), hlds::kConverterVersion); },
            [this, mine](std::vector<CardGame> games)
            {
                if (asked_ != mine)
                    return;
                games_ = std::move(games);
                read_ = true;
                emit changed();
            });
    }
    emit changed();
}
