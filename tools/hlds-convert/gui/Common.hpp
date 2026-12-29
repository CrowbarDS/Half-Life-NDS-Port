#pragma once

// What the window's pages share: its colours, and how they say things.

#include <QObject>
#include <QString>
#include <QStringList>
#include <QThread>

#include <cstdint>
#include <filesystem>
#include <memory>
#include <utility>

class QApplication;
class QIcon;
class QLabel;

namespace common
{
    /// The program's name, as the player is shown it.
    inline constexpr const char *kProgramName = "Half-Life DS Hub";

    // The website's colours (site/src/styles/global.css).
    inline constexpr const char *kBack = "#11110f";
    inline constexpr const char *kBackDeep = "#0b0b0a";
    inline constexpr const char *kPanel = "#1b1c19";
    inline constexpr const char *kPanelRaised = "#23241f";
    inline constexpr const char *kLine = "#34352f";
    inline constexpr const char *kText = "#e9e3d4";
    inline constexpr const char *kDim = "#a29d90";
    inline constexpr const char *kFaint = "#6f6b62";
    inline constexpr const char *kOrange = "#ff9b1a";
    inline constexpr const char *kGood = "#8fbf5a";
    inline constexpr const char *kBad = "#e8705c";

    /// The whole program in those colours, with its icon: the same on every
    /// system, light or dark.
    void applyTheme(QApplication &app);
    /// The ROM's icon (Logo.bmp), enlarged with its pixels sharp.
    QIcon programIcon();

    QString fromPath(const std::filesystem::path &path);
    QString sizeText(std::uint64_t bytes);
    QLabel *wrapped(const QString &text = {});
    /// `text` in the label, in `colour` if one is given.
    void say(QLabel *label, const QString &text, const char *colour = nullptr);
    /// A game's name (HlGame.hpp's GameId), as a sentence has it.
    QString gameTitle(int game);
    /// "a", "a and b", "a, b and c".
    QString listed(const QStringList &items);

    /// `work` on a thread of its own, then what it gave to `done`, back on
    /// the window's -- unless `owner` is gone by then.
    template <typename Work, typename Done>
    void runApart(QObject *owner, Work work, Done done)
    {
        using Result = decltype(work());
        auto result = std::make_shared<Result>();
        QThread *thread = QThread::create([work = std::move(work), result]() mutable { *result = work(); });
        // (Its end is told to `owner`, on whose thread this then runs.)
        QObject::connect(thread, &QThread::finished, owner,
                         [result, done = std::move(done)]() mutable { done(std::move(*result)); });
        QObject::connect(thread, &QThread::finished, thread, &QObject::deleteLater);
        thread->start();
    }
}
