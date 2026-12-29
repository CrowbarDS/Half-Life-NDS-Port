#include "Common.hpp"

#include <QApplication>
#include <QDir>
#include <QIcon>
#include <QLabel>
#include <QPalette>
#include <QPixmap>
#include <QStyleFactory>

#include "HlGame.hpp"

namespace common
{
    void applyTheme(QApplication &app)
    {
        app.setStyle(QStyleFactory::create(QStringLiteral("Fusion")));
        const auto colour = [](const char *name) { return QColor(QLatin1String(name)); };
        QPalette palette;
        palette.setColor(QPalette::Window, colour(kBack));
        palette.setColor(QPalette::WindowText, colour(kText));
        palette.setColor(QPalette::Base, colour(kPanel));
        palette.setColor(QPalette::AlternateBase, colour(kPanelRaised));
        palette.setColor(QPalette::Text, colour(kText));
        palette.setColor(QPalette::Button, colour(kPanelRaised));
        palette.setColor(QPalette::ButtonText, colour(kText));
        palette.setColor(QPalette::BrightText, colour(kOrange));
        palette.setColor(QPalette::ToolTipBase, colour(kPanelRaised));
        palette.setColor(QPalette::ToolTipText, colour(kText));
        palette.setColor(QPalette::PlaceholderText, colour(kDim));
        palette.setColor(QPalette::Highlight, colour("#b86d0e"));
        palette.setColor(QPalette::HighlightedText, QColor(Qt::white));
        palette.setColor(QPalette::Link, colour("#ffb547"));
        palette.setColor(QPalette::LinkVisited, colour("#ffb547"));
        for (const QPalette::ColorRole role : {QPalette::WindowText, QPalette::Text, QPalette::ButtonText})
            palette.setColor(QPalette::Disabled, role, colour(kFaint));
        app.setPalette(palette);
        // (The one thing a page asks the player to do: an amber button. The
        // rest is Fusion's, in the palette above.)
        app.setStyleSheet(QStringLiteral(
            "QPushButton { padding: 6px 14px; }"
            "QCheckBox::indicator { width: 12px; height: 12px; border: 1px solid #a29d90; background: #0b0b0a; }"
            "QCheckBox::indicator:checked { background: #ff9b1a; border-color: #ff9b1a; }"
            "QCheckBox::indicator:disabled { border-color: #34352f; }"
            "QCheckBox::indicator:checked:disabled { background: #6f6b62; }"
            "QPushButton[main=\"true\"] { background: #ff9b1a; color: #1a1004; border: 0; padding: 9px 18px; font-weight: 700; }"
            "QPushButton[main=\"true\"]:hover { background: #ffb547; }"
            "QPushButton[main=\"true\"]:focus { border: 2px solid #e9e3d4; padding: 7px 16px; }"
            "QPushButton[main=\"true\"]:disabled { background: #34352f; color: #6f6b62; }"
            "QFrame[panel=\"true\"] { background: #1b1c19; border: 1px solid #34352f; }"
            "QFrame[notice=\"true\"] { background: #23241f; border: 1px solid #34352f; border-left: 3px solid #ff9b1a; }"
            "QLabel { border: 0; background: transparent; }"));
        app.setWindowIcon(programIcon());
    }

    QIcon programIcon()
    {
        const QPixmap logo(QStringLiteral(":/hub/logo.bmp"));
        QIcon icon;
        for (const int times : {1, 2, 4, 8})
            icon.addPixmap(logo.scaled(logo.size() * times, Qt::KeepAspectRatio, Qt::FastTransformation));
        return icon;
    }

    QString fromPath(const std::filesystem::path &path)
    {
        return QDir::cleanPath(QString::fromStdWString(path.wstring()));
    }

    QString sizeText(std::uint64_t bytes)
    {
        const double gb = static_cast<double>(bytes) / (1024.0 * 1024.0 * 1024.0);
        return gb >= 1.0 ? QStringLiteral("%1 GB").arg(gb, 0, 'f', 1)
                         : QStringLiteral("%1 MB").arg(bytes / (1024 * 1024));
    }

    QLabel *wrapped(const QString &text)
    {
        auto *label = new QLabel(text);
        label->setWordWrap(true);
        return label;
    }

    void say(QLabel *label, const QString &text, const char *colour)
    {
        label->setText(text);
        label->setStyleSheet(colour != nullptr ? QStringLiteral("color: %1; font-weight: 600;").arg(QLatin1String(colour)) : QString());
    }

    QString gameTitle(int game)
    {
        static const char *const kTitles[hldata::kGameCount] = {"Half-Life", "Blue Shift", "Opposing Force",
                                                                "They Hunger", "Decay"};
        return QLatin1String(game >= 0 && game < hldata::kGameCount ? kTitles[game] : kTitles[0]);
    }

    QString listed(const QStringList &items)
    {
        if (items.size() <= 1)
            return items.join(QString());
        return items.mid(0, items.size() - 1).join(QStringLiteral(", ")) + QStringLiteral(" and ") + items.back();
    }
}
