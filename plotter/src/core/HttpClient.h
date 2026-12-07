#pragma once
#include "core/CallFetcher.h"
#include <QByteArray>
#include <QHash>
#include <QNetworkReply>
#include <QUrl>
#include <functional>
#include <memory>

class QNetworkAccessManager;

struct HttpRequest {
    QByteArray method;
    QUrl url;
    QHash<QByteArray, QByteArray> headers;
    QByteArray body;
};

// Any method with a body, answered through a callback. A non-2xx status is an answer, not an error.
class HttpClient {
public:
    virtual ~HttpClient() = default;
    virtual void send(const HttpRequest& req, std::function<void(HttpGetter::Reply)> done) = 0;
};

class QtHttpClient : public HttpClient {
public:
    QtHttpClient();
    ~QtHttpClient() override;
    void send(const HttpRequest& req, std::function<void(HttpGetter::Reply)> done) override;

private:
    std::unique_ptr<QNetworkAccessManager> m_nam;
};

bool isOfflineError(QNetworkReply::NetworkError e);
