#include "HttpClient.h"
#include <QNetworkAccessManager>
#include <QNetworkRequest>
#include <utility>

namespace {
constexpr int kTransferTimeoutMs = 20000;
}

bool isOfflineError(QNetworkReply::NetworkError e)
{
    switch (e) {
    case QNetworkReply::HostNotFoundError:
    case QNetworkReply::NetworkSessionFailedError:
    case QNetworkReply::UnknownNetworkError:
    case QNetworkReply::TemporaryNetworkFailureError:
    case QNetworkReply::TimeoutError:
    case QNetworkReply::OperationCanceledError: // Qt 6 reports a setTransferTimeout expiry this way
        return true;
    default:
        return false;
    }
}

QtHttpClient::QtHttpClient() : m_nam(std::make_unique<QNetworkAccessManager>()) {}
QtHttpClient::~QtHttpClient() = default;

void QtHttpClient::send(const HttpRequest& req, std::function<void(HttpGetter::Reply)> done)
{
    QNetworkRequest nr(req.url);
    nr.setTransferTimeout(kTransferTimeoutMs);
    for (auto it = req.headers.cbegin(); it != req.headers.cend(); ++it)
        nr.setRawHeader(it.key(), it.value());
    QNetworkReply* rep = m_nam->sendCustomRequest(nr, req.method, req.body);
    QObject::connect(rep, &QNetworkReply::finished, rep, [rep, done = std::move(done)] {
        HttpGetter::Reply r;
        r.status = rep->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        r.body = rep->readAll();
        for (const auto& p : rep->rawHeaderPairs())
            r.headers.insert(p.first.toLower(), p.second);
        // An HTTP error status is an answer; only a failure with no status is an error.
        if (rep->error() != QNetworkReply::NoError && r.status == 0) {
            r.error = rep->errorString();
            r.offline = isOfflineError(rep->error());
        }
        rep->deleteLater();
        done(std::move(r));
    });
}
