#include "Fetch.hpp"

#include <QCryptographicHash>
#include <QFile>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPointer>
#include <QSslSocket>
#include <QTimer>

#include <memory>

namespace
{
    bool any = false;

    /// Asks for `url`; null if it may not be asked for, which `failed` is told
    /// of later, as of any other failure.
    QNetworkReply *ask(QObject *owner, const QUrl &url, std::function<void(const fetch::Answer &)> failed)
    {
        if (!fetch::possible() || !fetch::allowed(url))
        {
            QTimer::singleShot(0, owner, [failed = std::move(failed)] { failed({false, {}, QStringLiteral("no secure connection can be made")}); });
            return nullptr;
        }
        auto *net = new QNetworkAccessManager(owner);
        QNetworkRequest request(url);
        // (From HTTPS to HTTPS alone.)
        request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
        request.setAttribute(QNetworkRequest::CacheLoadControlAttribute, QNetworkRequest::AlwaysNetwork);
        request.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("hlds-convert"));
        // (With nothing coming in for that long.)
        request.setTransferTimeout(10000);
        return net->get(request);
    }
}

namespace fetch
{
    bool possible() { return any || QSslSocket::supportsSsl(); }
    void allowAny() { any = true; }
    bool allowed(const QUrl &url) { return any || url.scheme() == QLatin1String("https"); }

    void get(QObject *owner, const QUrl &url, qint64 most, std::function<void(const Answer &)> done)
    {
        QNetworkReply *reply = ask(owner, url, done);
        if (reply == nullptr)
            return;
        QObject::connect(reply, &QNetworkReply::downloadProgress, reply, [reply, most](qint64 got, qint64)
                         {
                             if (got > most)
                                 reply->abort();
                         });
        QObject::connect(reply, &QNetworkReply::finished, owner, [reply, most, done = std::move(done)]
                         {
                             Answer answer;
                             answer.bytes = reply->readAll();
                             answer.ok = reply->error() == QNetworkReply::NoError && answer.bytes.size() <= most;
                             if (!answer.ok)
                             {
                                 answer.bytes.clear();
                                 answer.why = reply->errorString();
                             }
                             reply->manager()->deleteLater();
                             done(answer);
                         });
    }

#ifdef Q_OS_LINUX
    std::function<void()> toFile(QObject *owner, const QUrl &url, const QString &to, qint64 most, std::function<void(int)> progress,
                                 std::function<void(const Answer &)> done)
    {
        struct State
        {
            QFile file;
            QCryptographicHash sum{QCryptographicHash::Sha256};
            qint64 size = 0;
            QString why;
        };
        auto state = std::make_shared<State>();
        state->file.setFileName(to);
        if (!state->file.open(QIODevice::WriteOnly | QIODevice::Truncate))
        {
            const QString why = QStringLiteral("%1 cannot be written: %2").arg(to, state->file.errorString());
            QTimer::singleShot(0, owner, [done = std::move(done), why] { done({false, {}, why}); });
            return [] {};
        }
        QNetworkReply *reply = ask(owner, url, [state, done](const Answer &answer)
                                   {
                                       state->file.remove();
                                       done(answer);
                                   });
        if (reply == nullptr)
            return [] {};
        const auto take = [reply, state, most]
        {
            const QByteArray bytes = reply->readAll();
            state->size += bytes.size();
            state->sum.addData(bytes);
            if (state->why.isEmpty() && state->size > most)
                state->why = QStringLiteral("it is larger than it should be");
            else if (state->why.isEmpty() && state->file.write(bytes) != bytes.size())
                state->why = state->file.errorString();
        };
        QObject::connect(reply, &QNetworkReply::readyRead, reply, [reply, state, take]
                         {
                             take();
                             if (!state->why.isEmpty())
                                 reply->abort();
                         });
        QObject::connect(reply, &QNetworkReply::downloadProgress, owner, [progress = std::move(progress)](qint64 got, qint64 whole)
                         { progress(whole > 0 ? static_cast<int>(got * 1000 / whole) : -1); });
        QObject::connect(reply, &QNetworkReply::finished, owner, [reply, state, take, done = std::move(done)]
                         {
                             if (reply->error() == QNetworkReply::NoError)
                                 take();
                             if (state->why.isEmpty() && !state->file.flush())
                                 state->why = state->file.errorString();
                             state->file.close();
                             Answer answer;
                             answer.ok = reply->error() == QNetworkReply::NoError && state->why.isEmpty();
                             if (answer.ok)
                                 answer.bytes = state->sum.result().toHex();
                             else
                             {
                                 answer.why = state->why.isEmpty() ? reply->errorString() : state->why;
                                 state->file.remove();
                             }
                             reply->manager()->deleteLater();
                             done(answer);
                         });
        return [reply = QPointer<QNetworkReply>(reply)]
        {
            if (reply)
                reply->abort();
        };
    }
#endif
}
