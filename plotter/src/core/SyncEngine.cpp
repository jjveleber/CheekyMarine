#include "core/SyncEngine.h"
#include "core/Firestore.h"
#include "core/Settings.h"
#include "core/SyncStore.h"
#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QUrlQuery>
#include <algorithm>
#include <array>

namespace {
QJsonObject intV(qint64 n) { return {{"integerValue", QString::number(n)}}; }
QJsonObject strV(const QString& s) { return {{"stringValue", s}}; }
QByteArray json(const QJsonObject& o) { return QJsonDocument(o).toJson(QJsonDocument::Compact); }

// A Firestore field that may be an integer, a double or a timestamp, as epoch ms. 0 when absent.
qint64 msOf(const QJsonValue& tv)
{
    const QJsonObject o = tv.toObject();
    if (o.contains("integerValue")) {
        const QJsonValue v = o["integerValue"];
        return v.isString() ? v.toString().toLongLong() : qint64(v.toDouble());
    }
    if (o.contains("doubleValue"))
        return qint64(o["doubleValue"].toDouble());
    if (o.contains("timestampValue"))
        return fs::timestampMs(o["timestampValue"].toString());
    return 0;
}
} // namespace

SyncEngine::SyncEngine(AccountSession& account, HttpClient& http, SyncStore& sync, CatchStore& catches, CatchLog& log,
    TrackStore& tracks, Settings& settings, QString photoDir, std::function<qint64()> nowMs, QObject* parent)
    : QObject(parent), m_account(account), m_http(http), m_sync(sync), m_catches(catches), m_log(log), m_tracks(tracks),
      m_settings(settings), m_photoDir(std::move(photoDir)), m_now(std::move(nowMs))
{
    m_next.setSingleShot(true);
    connect(&m_next, &QTimer::timeout, this, &SyncEngine::triggerScheduled);
    m_periodic.setInterval(kPeriodMs);
    connect(&m_periodic, &QTimer::timeout, this, &SyncEngine::syncNow);
    connect(&m_account, &AccountSession::signedIn, this, [this] {
        m_periodic.start();
        syncNow();
    });
    connect(&m_account, &AccountSession::signedOut, this, [this] {
        m_periodic.stop();
        m_deviceTouched = false; // the next account gets its own device doc
        m_trackClearedBefore = 0;
        m_next.stop();
        m_nextDelayMs = -1;
        m_queued = false;
    });
    connect(&m_log, &CatchLog::edited, this, [this] { schedule(kEditDelayMs); });
    if (m_account.state() == QStringLiteral("signedIn")) {
        m_periodic.start();
        schedule(0);
    }
}

int SyncEngine::pending() const { return m_sync.pendingCount(); }

void SyncEngine::syncNow()
{
    if (m_running) {
        m_queued = true;
        return;
    }
    startPass();
}

void SyncEngine::schedule(int delayMs)
{
    if (m_running) {
        m_queued = true;
        return;
    }
    if (m_nextDelayMs >= 0 && m_next.isActive() && m_next.remainingTime() <= delayMs)
        return;
    m_nextDelayMs = delayMs;
    m_next.start(delayMs);
}

void SyncEngine::triggerScheduled()
{
    m_next.stop();
    m_nextDelayMs = -1;
    syncNow();
}

void SyncEngine::setStatus(const QString& s)
{
    m_status = s;
    emit statusChanged();
}

// Steps in the order of spec 6.2. The first two are touches: a failure there ends the pass.
void SyncEngine::startPass()
{
    if (m_account.state() != QStringLiteral("signedIn") || !m_account.target())
        return;
    m_next.stop();
    m_nextDelayMs = -1;
    m_running = true;
    m_queued = false;
    m_failedOffline = m_failedOther = m_ended = false;
    m_error.clear();
    emit statusChanged();
    runStep(0);
}

const std::array<SyncEngine::StepDef, 7>& SyncEngine::steps()
{
    static const std::array<StepDef, 7> table{{
        {&SyncEngine::touchUser, true},
        {&SyncEngine::touchDevice, true},
        {&SyncEngine::pullUser, false},
        {&SyncEngine::syncCatches, false},
        {&SyncEngine::fetchPhotos, false},
        {&SyncEngine::pushTracks, false},
        {&SyncEngine::pullTracks, false},
    }};
    return table;
}

void SyncEngine::runStep(int index)
{
    if (index >= int(steps().size()))
        return finishPass();
    if (m_stepHook && index >= 2) {
        const TestOutcome o = m_stepHook(index);
        StepResult r;
        if (o == TestOutcome::Failed) {
            r.kind = StepResult::Failed;
            r.error = QStringLiteral("Sync failed: test step");
        } else if (o == TestOutcome::Offline) {
            r.kind = StepResult::Offline;
        }
        return stepDone(index, r);
    }
    (this->*steps()[index].run)([this, index](StepResult r) { stepDone(index, r); });
}

void SyncEngine::stepDone(int index, const StepResult& r)
{
    if (r.kind == StepResult::Ended) {
        m_ended = true;
        return finishPass();
    }
    if (r.kind == StepResult::Offline) {
        m_failedOffline = true;
    } else if (r.kind == StepResult::Failed) {
        m_failedOther = true;
        m_error = r.error;
    }
    if (r.kind == StepResult::Offline || (r.kind != StepResult::Ok && steps()[index].fatal))
        return finishPass();
    runStep(index + 1);
}

void SyncEngine::finishPass()
{
    m_running = false;
    if (m_ended) {
        emit statusChanged();
    } else if (m_failedOffline && !m_failedOther) {
        setStatus(QStringLiteral("Offline")); // no backoff growth: the 15 minute timer or a trigger tries again
    } else if (m_failedOther || m_failedOffline) {
        setStatus(m_error.isEmpty() ? QStringLiteral("Sync failed, trying again soon") : m_error);
        failBackoff();
    } else {
        m_backoffS = kBackoffFirstS;
        const QDateTime t = QDateTime::fromMSecsSinceEpoch(m_now()).toLocalTime();
        setStatus(QStringLiteral("Last sync: ") + QLocale::c().toString(t, QStringLiteral("h:mm AP")));
    }
    if (m_queued && !m_ended)
        syncNow();
}

void SyncEngine::failBackoff()
{
    schedule(m_backoffS * 1000);
    m_backoffS = std::min(m_backoffS * 2, kBackoffMaxS);
}

QString SyncEngine::docs() const
{
    return QStringLiteral("https://firestore.googleapis.com/v1/projects/%1/databases/(default)/documents")
        .arg(m_account.target()->projectId);
}

QString SyncEngine::docName(const QString& rel) const
{
    return QStringLiteral("projects/%1/databases/(default)/documents/%2").arg(m_account.target()->projectId, rel);
}

void SyncEngine::call(const QByteArray& method, const QUrl& url, const QByteArray& body, Got got, bool retried)
{
    m_account.withHeaders([=, this](QHash<QByteArray, QByteArray> headers) {
        Answer a;
        if (headers.isEmpty()) {
            if (m_account.state() == QStringLiteral("signedIn") && m_account.offline()) {
                a.kind = Answer::Offline;
            } else if (m_account.state() == QStringLiteral("signedIn")) {
                a.kind = Answer::Failed;
                a.error = QStringLiteral("Could not refresh the account sign-in, trying again soon");
            } else {
                a.kind = Answer::Ended;
            }
            return got(a);
        }
        HttpRequest req;
        req.method = method;
        req.url = url;
        req.headers = headers;
        if (!body.isEmpty())
            req.headers.insert("content-type", "application/json");
        req.body = body;
        m_http.send(req, [=, this](HttpGetter::Reply r) {
            Answer a;
            if (r.offline) {
                a.kind = Answer::Offline;
            } else if (r.status == 0) {
                a.kind = Answer::Failed;
                a.error = QStringLiteral("Sync failed: ") + (r.error.isEmpty() ? QStringLiteral("no answer") : r.error);
            } else if (r.status == 401 && !retried) {
                m_account.invalidate();
                return call(method, url, body, got, true);
            }
            a.reply = std::move(r);
            got(a);
        });
    });
}

SyncEngine::StepResult SyncEngine::fromAnswer(const Answer& a)
{
    StepResult r;
    switch (a.kind) {
    case Answer::Offline: r.kind = StepResult::Offline; break;
    case Answer::Ended: r.kind = StepResult::Ended; break;
    case Answer::Failed:
        r.kind = StepResult::Failed;
        r.error = a.error;
        break;
    case Answer::Replied:
        if (a.reply.status < 200 || a.reply.status >= 300) {
            r.kind = StepResult::Failed;
            r.error = QStringLiteral("Sync failed: the server answered %1").arg(a.reply.status);
        }
        break;
    }
    return r;
}

// Step 1: GET the user doc. A missing one is created with its defaults, as wa-creel does.
void SyncEngine::touchUser(Done done)
{
    const qint64 now = m_now();
    call("GET", QUrl(docs() + "/" + userPath()), {}, [=, this](const Answer& a) {
        if (a.kind == Answer::Replied && a.reply.status == 404) {
            m_trackClearedBefore = 0;
            const QJsonObject fields{{"createdAt", intV(now)}, {"lastSeenAt", intV(now)}, {"trackPointCount", intV(0)},
                {"trackClearedBefore", intV(0)}};
            const QJsonObject body{{"writes", QJsonArray{fs::updateWrite(docName(userPath()), fields, false, false)}}};
            return call("POST", QUrl(docs() + ":commit"), json(body), [=](const Answer& c) { done(fromAnswer(c)); });
        }
        if (a.kind != Answer::Replied || fromAnswer(a).kind != StepResult::Ok)
            return done(fromAnswer(a));
        m_trackClearedBefore = msOf(QJsonDocument::fromJson(a.reply.body).object()["fields"].toObject()["trackClearedBefore"]);
        QUrl url(docs() + "/" + userPath());
        QUrlQuery q;
        q.addQueryItem("updateMask.fieldPaths", "lastSeenAt");
        url.setQuery(q);
        call("PATCH", url, json({{"fields", QJsonObject{{"lastSeenAt", intV(now)}}}}),
            [=](const Answer& p) { done(fromAnswer(p)); });
    });
}

// Step 2: once per run of the app. A new device doc also gets firstSeen and label (spec 6.7).
void SyncEngine::touchDevice(Done done)
{
    if (m_deviceTouched)
        return done({});
    const qint64 now = m_now();
    const QString path = userPath() + "/devices/" + m_settings.deviceId();
    call("GET", QUrl(docs() + "/" + path), {}, [=, this](const Answer& a) {
        const bool isNew = a.kind == Answer::Replied && a.reply.status == 404;
        if (!isNew && fromAnswer(a).kind != StepResult::Ok)
            return done(fromAnswer(a));
        QJsonObject fields{{"lastSeen", intV(now)}};
        QUrlQuery q;
        q.addQueryItem("updateMask.fieldPaths", "lastSeen");
        if (isNew) {
            fields["firstSeen"] = intV(now);
            fields["label"] = strV(QStringLiteral("CheekyMarine plotter"));
            q.addQueryItem("updateMask.fieldPaths", "firstSeen");
            q.addQueryItem("updateMask.fieldPaths", "label");
        }
        QUrl url(docs() + "/" + path);
        url.setQuery(q);
        call("PATCH", url, json({{"fields", fields}}), [=, this](const Answer& p) {
            const StepResult r = fromAnswer(p);
            if (r.kind == StepResult::Ok)
                m_deviceTouched = true;
            done(r);
        });
    });
}

// Steps 3 to 7 are filled in by the tasks that own them (user pull, catches, photos, tracks).
void SyncEngine::pullUser(Done done) { done({}); }
void SyncEngine::syncCatches(Done done) { done({}); }
void SyncEngine::fetchPhotos(Done done) { done({}); }
void SyncEngine::pushTracks(Done done) { done({}); }
void SyncEngine::pullTracks(Done done) { done({}); }
