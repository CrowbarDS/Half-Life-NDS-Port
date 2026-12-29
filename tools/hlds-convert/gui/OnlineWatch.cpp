#include "OnlineWatch.hpp"

#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTimer>

#include "Fetch.hpp"
#include "HlGame.hpp"
#include "HlRelayHost.hpp"

namespace
{
    constexpr int kEveryMs = 30000;
    /// The relay writes it each 5 s: older than this, it has stopped.
    constexpr qint64 kStaleSeconds = 60;

    /// A whole number from `least` to `most`; false for anything else.
    bool number(const QJsonValue &value, double least, double most, double &out)
    {
        if (!value.isDouble())
            return false;
        out = value.toDouble();
        return out >= least && out <= most && out == static_cast<double>(static_cast<qint64>(out));
    }
}

OnlineWatch::OnlineWatch(QObject *parent) : QObject(parent), address_(QStringLiteral("https://" HL_RELAY_HOST "/status.json"))
{
    timer_ = new QTimer(this);
    timer_->setInterval(kEveryMs);
    connect(timer_, &QTimer::timeout, this, &OnlineWatch::read);
}

void OnlineWatch::look(bool on)
{
    if (on == timer_->isActive())
        return;
    if (!on)
    {
        timer_->stop();
        return;
    }
    timer_->start();
    read();
}

void OnlineWatch::read()
{
    if (asking_)
        return;
    asking_ = true;
    fetch::get(this, address_, 64 * 1024, [this](const fetch::Answer &answer)
               {
                   asking_ = false;
                   asked_ = true;
                   status_ = answer.ok ? parse(answer.bytes, QDateTime::currentSecsSinceEpoch()) : Status();
                   emit changed();
               });
}

OnlineWatch::Status OnlineWatch::parse(const QByteArray &json, qint64 now)
{
    Status status;
    const QJsonObject all = QJsonDocument::fromJson(json).object();
    double updated = 0, consoles = 0, rooms = 0, inRooms = 0;
    if (!number(all.value(QLatin1String("updated")), 1, 1e12, updated) || !number(all.value(QLatin1String("consoles")), 0, 99999, consoles) ||
        !number(all.value(QLatin1String("rooms")), 0, 99999, rooms) || !number(all.value(QLatin1String("inRooms")), 0, 99999, inRooms))
        return status;
    status.updated = static_cast<qint64>(updated);
    if (now - status.updated >= kStaleSeconds)
        return status;
    status.ok = true;
    status.consoles = static_cast<int>(consoles);
    status.rooms = static_cast<int>(rooms);
    status.inRooms = static_cast<int>(inRooms);
    const QJsonValue list = all.value(QLatin1String("list"));
    status.listed = list.isArray();
    for (const QJsonValue &one : list.toArray())
    {
        if (status.list.size() == 32)
            break;
        const QJsonObject room = one.toObject();
        double game = 0, mode = 0, map = 0, players = 0, most = 0;
        if (!number(room.value(QLatin1String("game")), 0, hldata::kGameCount - 1, game) || !number(room.value(QLatin1String("mode")), 0, 255, mode) ||
            !number(room.value(QLatin1String("map")), 0, 4294967295.0, map) || !number(room.value(QLatin1String("players")), 1, 64, players) ||
            !number(room.value(QLatin1String("most")), 1, 64, most) || !room.value(QLatin1String("open")).isBool())
            continue;
        status.list.push_back({static_cast<int>(game), static_cast<int>(mode), static_cast<std::uint32_t>(map), static_cast<int>(players),
                               static_cast<int>(most), room.value(QLatin1String("open")).toBool()});
    }
    return status;
}
