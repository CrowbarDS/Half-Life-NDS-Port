#include "Fetch.hpp"

#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSslSocket>
#include <QTimer>

#include "hlds/Converter.hpp"

namespace
{
    bool any = false;
}

namespace fetch
{
    bool possible() { return any || QSslSocket::supportsSsl(); }
    void allowAny() { any = true; }
    bool allowed(const QUrl &url) { return any || url.scheme() == QLatin1String("https"); }

    void get(QObject *owner, const QUrl &url, qint64 most, std::function<void(const Answer &)> done)
    {
        if (!possible() || !allowed(url))
        {
            // (Answered later, as any other is.)
            QTimer::singleShot(0, owner, [done = std::move(done)] { done({false, {}, QStringLiteral("no secure connection can be made")}); });
            return;
        }
        auto *net = new QNetworkAccessManager(owner);
        QNetworkRequest request(url);
        request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
        request.setAttribute(QNetworkRequest::CacheLoadControlAttribute, QNetworkRequest::AlwaysNetwork);
        request.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("hlds-convert"));
        request.setTransferTimeout(10000);
        QNetworkReply *reply = net->get(request);
        QObject::connect(reply, &QNetworkReply::downloadProgress, reply, [reply, most](qint64 got, qint64)
                         {
                             if (got > most)
                                 reply->abort();
                         });
        QObject::connect(reply, &QNetworkReply::finished, owner, [net, reply, most, done = std::move(done)]
                         {
                             Answer answer;
                             answer.bytes = reply->readAll();
                             answer.ok = reply->error() == QNetworkReply::NoError && answer.bytes.size() <= most;
                             if (!answer.ok)
                             {
                                 answer.bytes.clear();
                                 answer.why = reply->errorString();
                             }
                             net->deleteLater();
                             done(answer);
                         });
    }
}
