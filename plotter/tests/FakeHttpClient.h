#pragma once
#include "core/HttpClient.h"
#include <QList>
#include <QString>
#include <vector>

// Answers synchronously, inside send(), from replies scripted with expect(); no event loop needed.
class FakeHttpClient : public HttpClient {
public:
    void expect(QByteArray method, QString urlPrefix, HttpGetter::Reply reply)
    {
        m_script.push_back({std::move(method), std::move(urlPrefix), std::move(reply), false});
    }
    bool allUsed() const
    {
        for (const Entry& e : m_script)
            if (!e.used)
                return false;
        return true;
    }
    void send(const HttpRequest& req, std::function<void(HttpGetter::Reply)> done) override
    {
        sent.append(req);
        for (Entry& e : m_script) {
            if (!e.used && e.method == req.method && req.url.toString().startsWith(e.prefix)) {
                e.used = true;
                done(e.reply);
                return;
            }
        }
        HttpGetter::Reply r;
        r.error = QStringLiteral("unexpected");
        done(std::move(r));
    }
    QList<HttpRequest> sent;

private:
    struct Entry {
        QByteArray method;
        QString prefix;
        HttpGetter::Reply reply;
        bool used;
    };
    std::vector<Entry> m_script;
};
