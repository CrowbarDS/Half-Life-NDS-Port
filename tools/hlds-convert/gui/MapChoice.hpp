#pragma once

// The maps of one game, each to tick or not: for players who want only some
// of them on the card. Grouped by the game's parts, with a note of what
// leaving a map out costs (install::leftOut).

#include <QDialog>
#include <QStringList>

#include "HlGame.hpp"

class QLabel;
class QTreeWidget;
class QTreeWidgetItem;

class MapChoice : public QDialog
{
public:
    /// `maps` of `game`, those in `skip` not ticked.
    MapChoice(hldata::GameId game, const QStringList &maps, const QStringList &skip, QWidget *parent = nullptr);
    /// Those not ticked, as it was closed.
    QStringList skipped() const;

private:
    void tickAll(bool on);
    void update();

    hldata::GameId game_;
    QStringList maps_;
    QTreeWidget *tree_ = nullptr;
    QLabel *notes_ = nullptr;
    QLabel *total_ = nullptr;
    QList<QTreeWidgetItem *> items_; ///< one a map, as maps_
};
