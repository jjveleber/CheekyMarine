#pragma once
#include "core/CallData.h"
#include <QByteArray>
#include <QDateTime>
#include <QHash>
#include <QObject>
#include <QSet>
#include <QString>
#include <QTimer>
#include <QUrl>
#include <functional>
#include <memory>
#include <optional>

class CallStore;
class QNetworkAccessManager;

// One GET at a time, answered through a callback. Header names in a Reply are lower case.
class HttpGetter {
public:
    struct Reply {
        int status = 0;
        QByteArray body;
        QHash<QByteArray, QByteArray> headers;
        QString error; // set when the request did not complete
        bool offline = false; // the request failed because there is no network
    };
    virtual ~HttpGetter() = default;
    virtual void get(const QUrl& url, const QHash<QByteArray, QByteArray>& headers, std::function<void(Reply)> done) = 0;
};

// The request sets no Accept-Encoding, so Qt asks for gzip and inflates the body itself.
class QtHttpGetter : public HttpGetter {
public:
    QtHttpGetter();
    ~QtHttpGetter() override;
    void get(const QUrl& url, const QHash<QByteArray, QByteArray>& headers, std::function<void(Reply)> done) override;

private:
    std::unique_ptr<QNetworkAccessManager> m_nam;
};

// Keeps the CallStore current from wa-creel (spec 6.2): the state first, then the areas when they are
// missing, a day old or lack an id the state names. A new state is saved once its areas step is done.
class CallFetcher : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString lastResult READ lastResult NOTIFY lastResultChanged)
    Q_PROPERTY(QDateTime lastCheck READ lastCheck NOTIFY lastResultChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
public:
    static constexpr int kIntervalMs = 15 * 60 * 1000;
    CallFetcher(HttpGetter& http, CallStore& store, std::function<QDateTime()> now, QObject* parent = nullptr);

    void setBaseUrl(const QUrl& base) { m_base = base; }
    void start(); // one check now, then every kIntervalMs
    Q_INVOKABLE void updateNow(); // a check now; ignored while one is running
    bool busy() const { return m_running; } // a check is running
    QString lastResult() const { return m_result; }
    bool lastCheckOffline() const { return m_offline; } // no network, or no check yet
    QDateTime lastCheck() const;

signals:
    void callChanged(); // a new state or areas file was saved
    void lastResultChanged();
    void busyChanged();

private:
    void onState(const HttpGetter::Reply& r);
    void fetchAreas();
    void onAreas(const HttpGetter::Reply& r);
    bool areasNeeded() const;
    bool unknownIds(const QSet<QString>& areaIds) const; // the new (else the stored) state names an id not in areaIds
    bool keepPending(); // save the new state, if any; false when it could not be saved
    void areasFailed(const QString& result);
    void finish(const QString& result);

    HttpGetter& m_http;
    CallStore& m_store;
    std::function<QDateTime()> m_now;
    QUrl m_base;
    QTimer m_timer;
    QString m_result;
    bool m_offline = true;
    bool m_running = false;
    bool m_changed = false;
    QString m_stateResult; // result line for the state step, kept while areas run
    struct Pending {
        QByteArray body;
        QString etag;
        CallState state; // parsed once, handed to the store and from it to FishingCall
        QSet<QString> ids;
    };
    std::optional<Pending> m_pending; // a new state, held until its areas step settles
};
