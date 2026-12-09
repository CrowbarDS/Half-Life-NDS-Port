#include "MapChoice.hpp"

#include <QDialogButtonBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QPushButton>
#include <QTreeWidget>
#include <QVBoxLayout>

#include <string>
#include <vector>

#include "Install.hpp"

using namespace hlds::install;

namespace
{
    const char *partName(Part part)
    {
        switch (part)
        {
        case Part::Campaign:
            return "Campaign";
        case Part::HazardCourse:
            return "Hazard Course";
        case Part::Uplink:
            return "Uplink";
        case Part::Multiplayer:
            break;
        }
        return "Multiplayer";
    }

    std::vector<std::string> names(const QStringList &maps)
    {
        std::vector<std::string> out;
        out.reserve(static_cast<std::size_t>(maps.size()));
        for (const QString &map : maps)
            out.push_back(map.toStdString());
        return out;
    }
}

MapChoice::MapChoice(hldata::GameId game, const QStringList &maps, const QStringList &skip, QWidget *parent)
    : QDialog(parent), game_(game), maps_(maps)
{
    setWindowTitle(QStringLiteral("Choose maps"));
    resize(420, 560);
    auto *layout = new QVBoxLayout(this);
    auto *intro = new QLabel(QStringLiteral("Only the maps ticked are converted and put on the card."));
    intro->setWordWrap(true);
    layout->addWidget(intro);

    tree_ = new QTreeWidget;
    tree_->setHeaderHidden(true);
    tree_->setColumnCount(1);
    layout->addWidget(tree_, 1);
    // (The parts in the game's order, campaign first.)
    QTreeWidgetItem *groups[4] = {};
    for (int part = 0; part < 4; ++part)
    {
        for (const QString &map : maps_)
        {
            if (static_cast<int>(partOfMap(game_, map.toStdString())) != part)
                continue;
            groups[part] = new QTreeWidgetItem(tree_, {QLatin1String(partName(static_cast<Part>(part)))});
            groups[part]->setFlags(groups[part]->flags() | Qt::ItemIsUserCheckable | Qt::ItemIsAutoTristate);
            break;
        }
    }
    for (const QString &map : maps_)
    {
        QTreeWidgetItem *group = groups[static_cast<int>(partOfMap(game_, map.toStdString()))];
        auto *item = new QTreeWidgetItem(group, {map});
        item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
        item->setCheckState(0, skip.contains(map) ? Qt::Unchecked : Qt::Checked);
        items_ << item;
    }
    // (Each closed but a small one.)
    for (QTreeWidgetItem *group : groups)
    {
        if (group != nullptr)
            group->setExpanded(group->childCount() <= 12);
    }

    auto *row = new QHBoxLayout;
    auto *all = new QPushButton(QStringLiteral("Tick all"));
    auto *none = new QPushButton(QStringLiteral("Tick none"));
    row->addWidget(all);
    row->addWidget(none);
    row->addStretch();
    layout->addLayout(row);
    connect(all, &QPushButton::clicked, this, [this]() { tickAll(true); });
    connect(none, &QPushButton::clicked, this, [this]() { tickAll(false); });

    total_ = new QLabel;
    layout->addWidget(total_);
    notes_ = new QLabel;
    notes_->setWordWrap(true);
    notes_->setStyleSheet(QStringLiteral("color: #d97a1e;"));
    layout->addWidget(notes_);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    layout->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(tree_, &QTreeWidget::itemChanged, this, [this]() { update(); });
    update();
}

QStringList MapChoice::skipped() const
{
    QStringList out;
    for (int n = 0; n < items_.size(); ++n)
    {
        if (items_[n]->checkState(0) != Qt::Checked)
            out << maps_[n];
    }
    return out;
}

void MapChoice::tickAll(bool on)
{
    const QSignalBlocker quiet(tree_);
    for (QTreeWidgetItem *item : items_)
        item->setCheckState(0, on ? Qt::Checked : Qt::Unchecked);
    // (The groups' boxes follow their maps' once told something changed.)
    for (int g = 0; g < tree_->topLevelItemCount(); ++g)
    {
        QTreeWidgetItem *group = tree_->topLevelItem(g);
        group->setCheckState(0, on ? Qt::Checked : Qt::Unchecked);
    }
    update();
}

void MapChoice::update()
{
    const QStringList skip = skipped();
    QStringList kept;
    for (const QString &map : maps_)
    {
        if (!skip.contains(map))
            kept << map;
    }
    const LeftOut out = leftOut(game_, names(maps_), names(kept));
    total_->setText(QStringLiteral("%1 of %2 maps ticked.").arg(kept.size()).arg(maps_.size()));

    QStringList notes;
    if (kept.isEmpty())
        notes << QStringLiteral("Not one map is ticked: the game is not installed.");
    else
    {
        if (out.start)
            notes << QStringLiteral("The game's first map is left out: NEW GAME starts at %1.")
                         .arg(QString::fromStdString(startMapOf(game_, names(kept))));
        if (out.campaign > 0)
            notes << QStringLiteral("%1 campaign map(s) left out: the game stops at the level changes that lead to them.")
                         .arg(out.campaign);
        if (out.hazardCourse)
            notes << QStringLiteral("Part of the Hazard Course is left out: it can't be sent to other consoles as a demo.");
        if (out.uplink)
            notes << QStringLiteral("Part of Uplink is left out: it can't be sent to other consoles as a demo.");
    }
    if (out.count > 0)
        notes << QStringLiteral("Maps left out that are on the card already are removed from it, and saved games in "
                                "them no longer load.");
    notes_->setText(notes.join(QStringLiteral("\n")));
    notes_->setVisible(!notes.isEmpty());
}
