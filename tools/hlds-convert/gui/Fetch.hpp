#pragma once

// What the hub reads from the Internet: over HTTPS alone, no more than asked
// for, and never for longer than it is wanted.

#include <QByteArray>
#include <QString>
#include <QUrl>

#include <functional>

class QObject;

namespace fetch
{
    /// Whether this computer can make a secure connection at all (Qt finds no
    /// OpenSSL on some Linux systems).
    bool possible();
    /// (hlds-install-check) files and plain HTTP too: its own, on this
    /// computer.
    void allowAny();
    bool allowed(const QUrl &url);

    struct Answer
    {
        bool ok = false;
        QByteArray bytes;
        QString why;
    };
    /// What is at `url`, `most` bytes at the most, to `done` -- unless
    /// `owner` is gone by then.
    void get(QObject *owner, const QUrl &url, qint64 most, std::function<void(const Answer &)> done);
#ifdef Q_OS_LINUX
    /// (The AppImage's own new version: Updater.hpp says why nowhere else.)
    /// The same into the file `to`: `bytes` is then its SHA-256, in lower-case
    /// digits, and no file is left if it failed. `progress` is told the
    /// thousandths there, or -1 when the whole is not known. What it gives
    /// stops it (`done` is told so); it may be called at any time.
    std::function<void()> toFile(QObject *owner, const QUrl &url, const QString &to, qint64 most, std::function<void(int)> progress,
                                 std::function<void(const Answer &)> done);
#endif
}
