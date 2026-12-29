#pragma once

// Who is playing online, as the project's relay says it (tools/relay's
// README, "The website's counts"): numbers alone. Read every 30 seconds
// while the hub is on the screen.

#include <QObject>
#include <QUrl>

#include <cstdint>
#include <vector>

class QTimer;

class OnlineWatch : public QObject
{
    Q_OBJECT
public:
    struct Room
    {
        int game = 0, mode = 0;
        std::uint32_t map = 0;
        int players = 0, most = 0;
        bool open = false;
    };
    struct Status
    {
        bool ok = false; ///< the relay answered, just now
        qint64 updated = 0;
        int consoles = 0, rooms = 0, inRooms = 0;
        bool listed = false; ///< it says which rooms (v0.7.1 and older do not)
        std::vector<Room> list;
    };

    explicit OnlineWatch(QObject *parent = nullptr);
    void look(bool on);
    const Status &status() const { return status_; }
    /// It has been asked, and has answered or not.
    bool asked() const { return asked_; }
    /// (hlds-install-check)
    void setAddress(const QUrl &address) { address_ = address; }

    /// The relay's file, if it is whole, and fresh at `now` (seconds since
    /// 1970): every number in it checked, a room that makes no sense left out.
    static Status parse(const QByteArray &json, qint64 now);

signals:
    void changed();

private:
    void read();

    QUrl address_;
    QTimer *timer_ = nullptr;
    Status status_;
    bool asked_ = false, asking_ = false;
};
