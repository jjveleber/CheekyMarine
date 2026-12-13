#include "FakeHttpClient.h"
#include "core/AccountSession.h"
#include "core/Catches.h"
#include "core/Firestore.h"
#include "core/PhotoFiles.h"
#include "core/Settings.h"
#include "core/Store.h"
#include "core/SyncEngine.h"
#include "core/SyncStore.h"
#include "core/Tracks.h"
#include "core/VesselModel.h"
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>
#include <deque>

namespace {
const QString kBase = QStringLiteral("https://firestore.googleapis.com/v1/projects/wa-creel-staging/databases/(default)/documents");
const QString kUser = kBase + QStringLiteral("/users/uid-1");
const QString kBoat = QStringLiteral("0b0a7b0e-1c2d-4e3f-8a4b-5c6d7e8f9a0b");
const QString kDevice = kUser + QStringLiteral("/devices/") + kBoat;
const QString kPhoto = QStringLiteral("https://firebasestorage.googleapis.com/v0/b/b/o/");
const QByteArray kJpeg("\xFF\xD8\xFF\xE0 jpeg", 9);

HttpGetter::Reply reply(int status, const QJsonObject& o = {})
{
    HttpGetter::Reply r;
    r.status = status;
    r.body = QJsonDocument(o).toJson(QJsonDocument::Compact);
    return r;
}
// runQuery answers an array of rows; no document means the empty-result marker.
HttpGetter::Reply rowsReply(const QList<QJsonObject>& docs)
{
    QJsonArray rows;
    for (const QJsonObject& d : docs)
        rows.append(QJsonObject{{"document", d}, {"readTime", "2026-12-06T10:00:00Z"}});
    if (rows.isEmpty())
        rows.append(QJsonObject{{"readTime", "2026-12-06T10:00:00Z"}});
    HttpGetter::Reply r;
    r.status = 200;
    r.body = QJsonDocument(rows).toJson(QJsonDocument::Compact);
    return r;
}
Catch mk(const QString& id, qint64 updatedAt, const QString& species = QStringLiteral("Coho"), const QString& device = kBoat)
{
    Catch c;
    c.id = id;
    c.time = QStringLiteral("2026-12-01T10:00:00.000Z");
    c.lat = 48.1;
    c.lon = -122.3;
    c.species = species;
    c.deviceId = device;
    c.updatedAt = updatedAt;
    return c;
}
QString catchName(const QString& id)
{
    return QStringLiteral("projects/wa-creel-staging/databases/(default)/documents/users/uid-1/catches/") + id;
}
QJsonObject remoteDoc(const Catch& c, const QString& serverText)
{
    QJsonObject f = c.deleted ? fs::tombstoneFields(c) : fs::catchFields(c);
    f["serverUpdatedAt"] = QJsonObject{{"timestampValue", serverText}};
    return {{"name", catchName(c.id)}, {"fields", f}};
}
HttpGetter::Reply docReply(const Catch& c, const QString& serverText = QStringLiteral("2026-12-06T10:00:00Z"))
{
    return reply(200, remoteDoc(c, serverText));
}
HttpGetter::Reply offlineReply()
{
    HttpGetter::Reply r;
    r.error = QStringLiteral("offline");
    r.offline = true;
    return r;
}

// Holds every request until pump(), so a test can act while a pass is in flight.
class DeferHttp : public HttpClient {
public:
    FakeHttpClient inner;
    void send(const HttpRequest& req, std::function<void(HttpGetter::Reply)> done) override
    {
        m_queue.push_back({req, std::move(done)});
    }
    void pump()
    {
        while (!m_queue.empty()) {
            auto item = std::move(m_queue.front());
            m_queue.pop_front();
            inner.send(item.first, std::move(item.second));
        }
    }
    bool holding() const { return !m_queue.empty(); }
    // Releases requests until the one at the front is a POST to a URL ending in `suffix` (it stays held).
    void pumpUntil(const QString& suffix)
    {
        while (!m_queue.empty() && !m_queue.front().first.url.toString().endsWith(suffix)) {
            auto item = std::move(m_queue.front());
            m_queue.pop_front();
            inner.send(item.first, std::move(item.second));
        }
    }

private:
    std::deque<std::pair<HttpRequest, std::function<void(HttpGetter::Reply)>>> m_queue;
};
} // namespace

class TstSyncEngine : public QObject {
    Q_OBJECT
    AccountTarget m_target;
    qint64 m_now = 1'000'000;
    QTemporaryDir m_dir;
    int m_n = 0;

    struct Rig {
        QTemporaryDir tmp;
        std::unique_ptr<Store> db;
        std::unique_ptr<Settings> settings;
        std::unique_ptr<CatchStore> catches;
        std::unique_ptr<SyncStore> sync;
        std::unique_ptr<TrackStore> tracks;
        VesselModel vessel;
        std::unique_ptr<CatchLog> log;
        Rig()
        {
            db = std::move(*Store::open(tmp.path()));
            settings = std::make_unique<Settings>(*db);
            settings->setDeviceId(kBoat);
            catches = std::make_unique<CatchStore>(*db);
            sync = std::make_unique<SyncStore>(*db);
            tracks = std::make_unique<TrackStore>(*db);
            log = std::make_unique<CatchLog>(*catches, *settings, vessel, nullptr, [] { return QDateTime::currentDateTime(); });
        }
    };

    void scriptSignIn(FakeHttpClient& http)
    {
        http.expect("POST", "https://oauth2.googleapis.com/device/code",
            reply(200, {{"device_code", "dc"}, {"user_code", "KQX-WPLM"}, {"verification_url", "https://www.google.com/device"},
                           {"expires_in", 1800}, {"interval", 5}}));
        http.expect("POST", "https://oauth2.googleapis.com/token",
            reply(200, {{"id_token", "g-id"}, {"refresh_token", "g-refresh"}, {"expires_in", 3600}}));
        http.expect("POST", "https://fn.test/plotter_app_check", reply(200, {{"token", "appcheck-1"}, {"expiresAt", double(m_now + 3'600'000)}}));
        http.expect("POST", "https://identitytoolkit.googleapis.com/v1/accounts:signInWithIdp?key=KEY",
            reply(200, {{"idToken", "fb-id-1"}, {"refreshToken", "fb-refresh"}, {"localId", "uid-1"}, {"email", "me@example.com"}, {"expiresIn", "3600"}}));
    }
    std::unique_ptr<AccountSession> makeSession(FakeHttpClient& accHttp)
    {
        auto s = std::make_unique<AccountSession>(accHttp, m_dir.filePath(QStringLiteral("account%1.json").arg(++m_n)), [this] { return m_now; });
        s->setTarget(&m_target);
        return s;
    }
    void signIn(AccountSession& s, FakeHttpClient& accHttp)
    {
        scriptSignIn(accHttp);
        s.signIn();
        s.pollNow();
        QCOMPARE(s.state(), QStringLiteral("signedIn"));
    }
    std::unique_ptr<SyncEngine> makeEngine(Rig& r, AccountSession& a, HttpClient& http)
    {
        return std::make_unique<SyncEngine>(a, http, *r.sync, *r.catches, *r.log, *r.tracks, *r.settings, r.tmp.path() + "/photos",
            [this] { return m_now; });
    }
    void userExists(FakeHttpClient& http, qint64 cleared = 0, qint64 count = 0)
    {
        http.expect("GET", kUser, reply(200, {{"fields", QJsonObject{{"trackClearedBefore", QJsonObject{{"integerValue", QString::number(cleared)}}},
                                                                     {"trackPointCount", QJsonObject{{"integerValue", QString::number(count)}}}}}}));
        http.expect("PATCH", kUser + "?updateMask.fieldPaths=lastSeenAt", reply(200));
    }
    // A light pass (spec 6.6): the user GET without the lastSeenAt PATCH, and one empty catch runQuery.
    void lightPass(FakeHttpClient& http)
    {
        http.expect("GET", kUser, reply(200, {{"fields", QJsonObject{}}}));
        http.expect("POST", kUser + ":runQuery", rowsReply({}));
    }
    void deviceNew(FakeHttpClient& http)
    {
        http.expect("GET", kDevice, reply(404));
        http.expect("PATCH", kDevice, reply(200));
    }
    // An empty runQuery answer for the catch pull, and one more for the phone track pull (step 7) that follows.
    void noCatches(FakeHttpClient& http)
    {
        http.expect("POST", kUser + ":runQuery", rowsReply({}));
        http.expect("POST", kUser + ":runQuery", rowsReply({}));
    }
    // A live catch with a phone photo version, already synced, so a pass sends no catch commit for it.
    void seedPhoto(Rig& r, const QString& id, const QString& version)
    {
        Catch c = mk(id, 100);
        c.hasPhoto = true;
        c.photoVersion = version;
        r.catches->save(c);
        r.sync->markCatchSynced(id, 100);
        r.log->reload();
    }
    // The user and catch steps of a pass that has nothing to say (the device doc only on the first).
    void quietPass(FakeHttpClient& http, bool first)
    {
        userExists(http);
        if (first)
            deviceNew(http);
        noCatches(http);
    }
    // A track of n stored points one second apart from startSec; returns its id.
    static qint64 seedTrack(Rig& r, int n, qint64 startSec, int from = 0)
    {
        const qint64 id = from == 0 ? r.tracks->create(double(startSec)) : r.tracks->list().first().id;
        QList<TrackPoint> pts;
        for (int i = from; i < from + n; ++i) {
            TrackPoint p;
            p.t = double(startSec + i);
            p.lat = 48.0 + i * 0.00001;
            p.lon = -122.0;
            pts << p;
        }
        r.tracks->append(id, pts);
        return id;
    }
    // The user, device and catch steps of a first pass with no catches.
    void firstPassTo(FakeHttpClient& http, qint64 cleared = 0, qint64 count = 0)
    {
        userExists(http, cleared, count);
        deviceNew(http);
        noCatches(http);
    }
    // The first pass up to and including the catch pull, leaving the track pull for the test to script.
    void firstPassBeforeTracks(FakeHttpClient& http, qint64 cleared = 0)
    {
        userExists(http, cleared);
        deviceNew(http);
        http.expect("POST", kUser + ":runQuery", rowsReply({}));
    }
    static HttpGetter::Reply chunkDocReply(const fs::Chunk& c)
    {
        return reply(200, {{"name", "x"}, {"fields", fs::chunkFields(c)}});
    }
    static HttpGetter::Reply statusReply(int status, const QString& code)
    {
        return reply(status, {{"error", QJsonObject{{"code", status}, {"status", code}}}});
    }
    static HttpGetter::Reply bodyReply(int status, const QByteArray& body)
    {
        HttpGetter::Reply r;
        r.status = status;
        r.body = body;
        return r;
    }
    static QStringList seq(const FakeHttpClient& http)
    {
        QStringList out;
        for (const HttpRequest& q : http.sent)
            out << QString::fromLatin1(q.method) + " " + q.url.toString();
        return out;
    }

private slots:
    void init()
    {
        m_target = {"wa-creel-staging", "", "KEY", "b", "app", "tv-client", "tv-secret", "https://fn.test/plotter_app_check"};
        m_now = 1'000'000;
    }

    void passOrder()
    {
        Rig r;
        FakeHttpClient acc, http;
        auto s = makeSession(acc);
        signIn(*s, acc);
        userExists(http, 7);
        deviceNew(http);
        noCatches(http);
        auto e = makeEngine(r, *s, http);
        e->syncNow();
        const QStringList got = seq(http);
        QCOMPARE(got.size(), 6);
        QVERIFY(got[0].startsWith("GET " + kUser));
        QVERIFY(got[1].startsWith("PATCH " + kUser + "?updateMask.fieldPaths=lastSeenAt"));
        QVERIFY(got[2].startsWith("GET " + kDevice));
        QVERIFY(got[3].startsWith("PATCH " + kDevice));
        QCOMPARE(http.sent[0].headers.value("authorization"), QByteArray("Bearer fb-id-1"));
        QCOMPARE(http.sent[0].headers.value("x-firebase-appcheck"), QByteArray("appcheck-1"));
        QVERIFY(!e->running());
        QCOMPARE(e->trackClearedBefore(), qint64(7));
        const QJsonObject body = QJsonDocument::fromJson(http.sent[1].body).object();
        QCOMPARE(body["fields"].toObject()["lastSeenAt"].toObject()["integerValue"].toString(), QString::number(m_now));
        const QJsonObject dev = QJsonDocument::fromJson(http.sent[3].body).object()["fields"].toObject();
        QCOMPARE(dev["label"].toObject()["stringValue"].toString(), QStringLiteral("CheekyMarine plotter"));
        QVERIFY(dev.contains("firstSeen") && dev.contains("lastSeen"));
        QVERIFY(got[3].contains("updateMask.fieldPaths=lastSeen"));
        QVERIFY(got[3].contains("updateMask.fieldPaths=firstSeen"));
        QVERIFY(got[3].contains("updateMask.fieldPaths=label"));
    }
    void deviceTouchedOncePerRun()
    {
        Rig r;
        FakeHttpClient acc, http;
        auto s = makeSession(acc);
        signIn(*s, acc);
        userExists(http);
        deviceNew(http);
        noCatches(http);
        userExists(http);
        noCatches(http);
        auto e = makeEngine(r, *s, http);
        e->syncNow();
        QCOMPARE(http.sent.size(), 6);
        e->syncNow();
        QCOMPARE(seq(http).mid(6), (QStringList{"GET " + kUser, "PATCH " + kUser + "?updateMask.fieldPaths=lastSeenAt", "POST " + kUser + ":runQuery", "POST " + kUser + ":runQuery"}));
    }
    void existingDeviceOnlyTouchesLastSeen()
    {
        Rig r;
        FakeHttpClient acc, http;
        auto s = makeSession(acc);
        signIn(*s, acc);
        userExists(http);
        http.expect("GET", kDevice, reply(200, {{"fields", QJsonObject{}}}));
        http.expect("PATCH", kDevice, reply(200));
        auto e = makeEngine(r, *s, http);
        e->syncNow();
        const QString u = http.sent[3].url.toString();
        QVERIFY(u.contains("updateMask.fieldPaths=lastSeen"));
        QVERIFY(!u.contains("firstSeen") && !u.contains("label"));
    }
    void newUserDocGetsDefaults()
    {
        Rig r;
        FakeHttpClient acc, http;
        auto s = makeSession(acc);
        signIn(*s, acc);
        http.expect("GET", kUser, reply(404));
        http.expect("POST", kBase + ":commit", reply(200));
        deviceNew(http);
        noCatches(http);
        auto e = makeEngine(r, *s, http);
        e->syncNow();
        QCOMPARE(http.sent.size(), 6);
        const QJsonObject w = QJsonDocument::fromJson(http.sent[1].body).object()["writes"].toArray()[0].toObject();
        QCOMPARE(w["update"].toObject()["name"].toString(), QStringLiteral("projects/wa-creel-staging/databases/(default)/documents/users/uid-1"));
        const QJsonObject f = w["update"].toObject()["fields"].toObject();
        QCOMPARE(f["createdAt"].toObject()["integerValue"].toString(), QString::number(m_now));
        QCOMPARE(f["lastSeenAt"].toObject()["integerValue"].toString(), QString::number(m_now));
        QCOMPARE(f["trackPointCount"].toObject()["integerValue"].toString(), QStringLiteral("0"));
        QCOMPARE(f["trackClearedBefore"].toObject()["integerValue"].toString(), QStringLiteral("0"));
        QVERIFY(!w.contains("updateTransforms"));
        QCOMPARE(w["currentDocument"].toObject()["exists"].toBool(true), false); // never replaces a doc made meanwhile
        QCOMPARE(e->trackClearedBefore(), qint64(0));
    }
    void touchFailEndsPass()
    {
        Rig r;
        FakeHttpClient acc, http;
        auto s = makeSession(acc);
        signIn(*s, acc);
        http.expect("GET", kUser, reply(500));
        auto e = makeEngine(r, *s, http);
        e->syncNow();
        QCOMPARE(http.sent.size(), 1);
        QVERIFY(!e->running());
        QVERIFY(!e->status().startsWith("Last sync"));
        QVERIFY(e->status() != QStringLiteral("Offline"));
        QVERIFY(!e->status().isEmpty());
        QCOMPARE(e->pendingDelayMs(), 60'000);
    }
    void deviceTouchFailEndsPass()
    {
        Rig r;
        FakeHttpClient acc, http;
        auto s = makeSession(acc);
        signIn(*s, acc);
        userExists(http);
        http.expect("GET", kDevice, reply(403));
        auto e = makeEngine(r, *s, http);
        e->syncNow();
        QCOMPARE(http.sent.size(), 3);
        QVERIFY(!e->status().startsWith("Last sync"));
        QCOMPARE(e->pendingDelayMs(), 60'000);
        // Not marked touched: the next pass tries the device again.
        userExists(http);
        deviceNew(http);
        noCatches(http);
        e->triggerScheduled();
        QVERIFY(seq(http).last().endsWith(":runQuery")); // the pass got through the device touch
        QVERIFY(e->status().startsWith("Last sync"));
        QCOMPARE(e->pendingDelayMs(), -1);
    }
    void offlineNoBackoffGrowth()
    {
        Rig r;
        FakeHttpClient acc, http;
        auto s = makeSession(acc);
        signIn(*s, acc);
        http.expect("GET", kUser, offlineReply());
        http.expect("GET", kUser, offlineReply());
        http.expect("GET", kUser, reply(500));
        auto e = makeEngine(r, *s, http);
        e->syncNow();
        QCOMPARE(e->status(), QStringLiteral("Offline"));
        QCOMPARE(e->pendingDelayMs(), -1);
        e->syncNow();
        QCOMPARE(e->status(), QStringLiteral("Offline"));
        QCOMPARE(e->pendingDelayMs(), -1);
        e->syncNow(); // a real failure: the first backoff step, not a later one
        QCOMPARE(e->pendingDelayMs(), 60'000);
    }
    void backoffDoubles()
    {
        Rig r;
        FakeHttpClient acc, http;
        auto s = makeSession(acc);
        signIn(*s, acc);
        for (int i = 0; i < 7; ++i)
            http.expect("GET", kUser, reply(500));
        auto e = makeEngine(r, *s, http);
        e->syncNow();
        QList<int> got{e->pendingDelayMs()};
        for (int i = 0; i < 5; ++i) {
            e->triggerScheduled();
            got << e->pendingDelayMs();
        }
        QCOMPARE(got, (QList<int>{60'000, 120'000, 240'000, 480'000, 900'000, 900'000}));
    }
    void successResetsBackoff()
    {
        Rig r;
        FakeHttpClient acc, http;
        auto s = makeSession(acc);
        signIn(*s, acc);
        http.expect("GET", kUser, reply(500));
        http.expect("GET", kUser, reply(500));
        http.expect("GET", kUser, reply(200, {{"fields", QJsonObject{}}})); // a light pass: no PATCH, one runQuery
        deviceNew(http);
        http.expect("POST", kUser + ":runQuery", rowsReply({}));
        http.expect("GET", kUser, reply(500));
        auto e = makeEngine(r, *s, http);
        e->syncNow();
        e->triggerScheduled();
        QCOMPARE(e->pendingDelayMs(), 120'000);
        e->triggerScheduled();
        QCOMPARE(e->pendingDelayMs(), -1);
        e->syncNow();
        QCOMPARE(e->pendingDelayMs(), 60'000);
    }
    void editDebounce()
    {
        Rig r;
        FakeHttpClient acc, http;
        auto s = makeSession(acc);
        signIn(*s, acc);
        userExists(http);
        deviceNew(http);
        noCatches(http);
        auto e = makeEngine(r, *s, http);
        e->triggerScheduled(); // the start-up pass queued by the constructor
        http.sent.clear();
        emit r.log->edited();
        emit r.log->edited();
        emit r.log->edited();
        QCOMPARE(e->pendingDelayMs(), 2000);
        QVERIFY(http.sent.isEmpty());
        lightPass(http);
        e->triggerScheduled();
        QCOMPARE(http.sent.size(), 2); // one pass, not three
        QCOMPARE(e->pendingDelayMs(), -1);
    }
    void scheduledPassIsLight()
    {
        Rig r;
        FakeHttpClient acc, http;
        auto s = makeSession(acc);
        signIn(*s, acc);
        quietPass(http, true);
        auto e = makeEngine(r, *s, http);
        e->triggerScheduled();
        QVERIFY(e->lastPassFull());
        QCOMPARE(http.sent.size(), 6); // user GET, PATCH, device GET, PATCH, 2 runQuery
        http.sent.clear();
        lightPass(http);
        emit r.log->edited();
        e->triggerScheduled();
        QCOMPARE(seq(http), (QStringList{"GET " + kUser, "POST " + kUser + ":runQuery"}));
        QVERIFY(!e->lastPassFull());
        QVERIFY(http.allUsed());
    }
    void fullAfter15Minutes()
    {
        Rig r;
        FakeHttpClient acc, http;
        auto s = makeSession(acc);
        signIn(*s, acc);
        quietPass(http, true);
        auto e = makeEngine(r, *s, http);
        e->triggerScheduled();
        http.sent.clear();
        m_now += SyncEngine::kFullEveryMs - 1;
        lightPass(http);
        e->triggerScheduled();
        QVERIFY(!e->lastPassFull());
        http.sent.clear();
        m_now += 1;
        quietPass(http, false);
        e->triggerScheduled();
        QVERIFY(e->lastPassFull());
        QCOMPARE(seq(http), (QStringList{"GET " + kUser, "PATCH " + kUser + "?updateMask.fieldPaths=lastSeenAt",
                                "POST " + kUser + ":runQuery", "POST " + kUser + ":runQuery"}));
        QVERIFY(http.allUsed());
    }
    void syncNowIsFull()
    {
        Rig r;
        FakeHttpClient acc, http;
        auto s = makeSession(acc);
        signIn(*s, acc);
        quietPass(http, true);
        auto e = makeEngine(r, *s, http);
        e->syncNow();
        QVERIFY(e->lastPassFull());
        quietPass(http, false);
        e->syncNow();
        QVERIFY(e->lastPassFull());
        QVERIFY(http.allUsed());
    }
    void queuedKeepsFull()
    {
        Rig r;
        FakeHttpClient acc;
        DeferHttp http;
        auto s = makeSession(acc);
        signIn(*s, acc);
        quietPass(http.inner, true);
        auto e = makeEngine(r, *s, http);
        e->syncNow();
        QVERIFY(e->running());
        e->schedule(0);
        e->syncNow(); // the full request is absorbed after a light one
        quietPass(http.inner, false);
        http.pump();
        QVERIFY(!e->running());
        QVERIFY(e->lastPassFull());
        QVERIFY(http.inner.allUsed());
    }
    void queuedDuringPass()
    {
        Rig r;
        FakeHttpClient acc;
        DeferHttp http;
        auto s = makeSession(acc);
        signIn(*s, acc);
        http.inner.expect("GET", kUser, reply(404));
        http.inner.expect("POST", kBase + ":commit", reply(200));
        http.inner.expect("GET", kDevice, reply(404));
        http.inner.expect("PATCH", kDevice, reply(200));
        userExists(http.inner);
        auto e = makeEngine(r, *s, http);
        e->syncNow();
        QVERIFY(e->running());
        e->syncNow();
        e->syncNow();
        e->schedule(0);
        http.pump();
        QVERIFY(!e->running());
        int userGets = 0;
        for (const HttpRequest& q : http.inner.sent)
            if (q.method == "GET" && q.url.toString() == kUser)
                ++userGets;
        QCOMPARE(userGets, 2); // exactly one more pass, however many triggers
        QVERIFY(http.inner.allUsed());
    }
    void statusTwelveHour()
    {
        Rig r;
        FakeHttpClient acc, http;
        auto s = makeSession(acc);
        signIn(*s, acc);
        userExists(http);
        deviceNew(http);
        noCatches(http);
        const qint64 at = QDateTime(QDate(2026, 12, 7), QTime(14, 20)).toMSecsSinceEpoch();
        SyncEngine eng(*s, http, *r.sync, *r.catches, *r.log, *r.tracks, *r.settings, r.tmp.path() + "/photos", [at] { return at; });
        SyncEngine* e = &eng;
        QSignalSpy spy(e, &SyncEngine::statusChanged);
        e->syncNow();
        QCOMPARE(e->status(), QStringLiteral("Last sync: 2:20 PM"));
        QVERIFY(spy.count() >= 2);
    }
    void notSignedInDoesNothing()
    {
        Rig r;
        FakeHttpClient acc, http;
        auto s = makeSession(acc);
        auto e = makeEngine(r, *s, http);
        e->syncNow();
        QVERIFY(http.sent.isEmpty());
        QVERIFY(!e->running());
        QCOMPARE(e->pendingDelayMs(), -1);
    }
    void signInRunsAPassAndStartsTheTimer()
    {
        Rig r;
        FakeHttpClient acc, http;
        auto s = makeSession(acc);
        auto e = makeEngine(r, *s, http);
        QCOMPARE(e->periodicIntervalMs(), -1);
        userExists(http);
        deviceNew(http);
        noCatches(http);
        signIn(*s, acc);
        QCOMPARE(http.sent.size(), 6);
        QCOMPARE(e->periodicIntervalMs(), 900'000);
        s->signOut();
        QCOMPARE(e->periodicIntervalMs(), -1);
    }
    void unauthorizedRefreshesAndRetriesOnce()
    {
        Rig r;
        FakeHttpClient acc, http;
        auto s = makeSession(acc);
        signIn(*s, acc);
        http.expect("GET", kUser, reply(401));
        acc.expect("POST", "https://oauth2.googleapis.com/token", reply(200, {{"id_token", "g-id-2"}, {"expires_in", 3600}}));
        acc.expect("POST", "https://fn.test/plotter_app_check", reply(200, {{"token", "appcheck-2"}, {"expiresAt", double(m_now + 3'600'000)}}));
        acc.expect("POST", "https://securetoken.googleapis.com/v1/token?key=KEY",
            reply(200, {{"id_token", "fb-id-2"}, {"refresh_token", "fb-refresh-2"}, {"user_id", "uid-1"}, {"expires_in", "3600"}}));
        http.expect("GET", kUser, reply(401));
        auto e = makeEngine(r, *s, http);
        e->syncNow();
        QCOMPARE(http.sent.size(), 2); // one retry, then the pass fails
        QCOMPARE(http.sent[1].headers.value("authorization"), QByteArray("Bearer fb-id-2"));
        QCOMPARE(e->pendingDelayMs(), 60'000);
    }
    void laterStepOfflineEndsPass()
    {
        Rig r;
        FakeHttpClient acc, http;
        auto s = makeSession(acc);
        signIn(*s, acc);
        userExists(http);
        deviceNew(http);
        noCatches(http);
        auto e = makeEngine(r, *s, http);
        QList<int> ran;
        e->setStepHook([&](int i) {
            ran << i;
            return i == 3 ? SyncEngine::TestOutcome::Offline : SyncEngine::TestOutcome::Ok;
        });
        e->syncNow();
        QCOMPARE(ran, (QList<int>{2, 3})); // nothing after the offline step runs
        QCOMPARE(e->status(), QStringLiteral("Offline"));
        QCOMPARE(e->pendingDelayMs(), -1);
    }
    void earlierFailureWinsOverLaterOffline()
    {
        Rig r;
        FakeHttpClient acc, http;
        auto s = makeSession(acc);
        signIn(*s, acc);
        userExists(http);
        deviceNew(http);
        noCatches(http);
        auto e = makeEngine(r, *s, http);
        QList<int> ran;
        e->setStepHook([&](int i) {
            ran << i;
            return i == 2 ? SyncEngine::TestOutcome::Failed : i == 3 ? SyncEngine::TestOutcome::Offline : SyncEngine::TestOutcome::Ok;
        });
        e->syncNow();
        QCOMPARE(ran, (QList<int>{2, 3}));
        QVERIFY(e->status() != QStringLiteral("Offline"));
        QVERIFY(!e->status().startsWith("Last sync"));
        QCOMPARE(e->pendingDelayMs(), 60'000);
    }
    void laterStepFailureStillContinues()
    {
        Rig r;
        FakeHttpClient acc, http;
        auto s = makeSession(acc);
        signIn(*s, acc);
        userExists(http);
        deviceNew(http);
        noCatches(http);
        auto e = makeEngine(r, *s, http);
        QList<int> ran;
        e->setStepHook([&](int i) {
            ran << i;
            return i == 3 ? SyncEngine::TestOutcome::Failed : SyncEngine::TestOutcome::Ok;
        });
        e->syncNow();
        QCOMPARE(ran, (QList<int>{2, 3, 4, 5, 6}));
        QCOMPARE(e->pendingDelayMs(), 60'000);
    }
    void staleTokensAndOfflineRefreshShowsOffline()
    {
        Rig r;
        FakeHttpClient acc, http;
        auto s = makeSession(acc);
        signIn(*s, acc);
        m_now += 4'000'000; // both tokens now expired
        acc.expect("POST", "https://oauth2.googleapis.com/token", offlineReply());
        auto e = makeEngine(r, *s, http);
        e->syncNow();
        QVERIFY(http.sent.isEmpty());
        QCOMPARE(e->status(), QStringLiteral("Offline"));
        QCOMPARE(e->pendingDelayMs(), -1);
        // A real refresh failure is still an error with the first backoff step, not a later one.
        acc.expect("POST", "https://oauth2.googleapis.com/token", reply(500));
        e->syncNow();
        QVERIFY(e->status() != QStringLiteral("Offline"));
        QCOMPARE(e->pendingDelayMs(), 60'000);
    }
    void newAccountGetsItsDeviceDoc()
    {
        Rig r;
        FakeHttpClient acc, http;
        auto s = makeSession(acc);
        signIn(*s, acc);
        userExists(http);
        deviceNew(http);
        noCatches(http);
        auto e = makeEngine(r, *s, http);
        e->syncNow();
        QCOMPARE(http.sent.size(), 6);
        s->signOut();
        userExists(http);
        deviceNew(http);
        noCatches(http);
        signIn(*s, acc); // a pass runs on sign-in
        QCOMPARE(http.sent.size(), 12);
        QVERIFY(seq(http)[8].startsWith("GET " + kDevice));
        QVERIFY(seq(http)[9].startsWith("PATCH " + kDevice));
    }
    void sessionEndedEndsQuietly()
    {
        Rig r;
        FakeHttpClient acc;
        DeferHttp http;
        auto s = makeSession(acc);
        signIn(*s, acc);
        http.inner.expect("GET", kUser, reply(200, {{"fields", QJsonObject{}}}));
        auto e = makeEngine(r, *s, http);
        e->syncNow();
        s->signOut();
        http.pump();
        // The PATCH after the GET finds no headers and the session gone: no error, no retry.
        QVERIFY(!e->running());
        QCOMPARE(e->pendingDelayMs(), -1);
    }

    // ---- catches (Task 8) ----
    QList<QJsonObject> queryBodies(const FakeHttpClient& http)
    {
        QList<QJsonObject> out;
        for (const HttpRequest& q : http.sent)
            if (q.url.toString().endsWith(":runQuery"))
                out << QJsonDocument::fromJson(q.body).object();
        return out;
    }
    QJsonObject queryAt(const FakeHttpClient& http, int i)
    {
        const auto q = queryBodies(http);
        return i < q.size() ? q[i] : QJsonObject();
    }
    static QString cursorOf(const QJsonObject& body)
    {
        return body["structuredQuery"].toObject()["where"].toObject()["fieldFilter"].toObject()["value"].toObject()["timestampValue"].toString();
    }
    QList<QJsonObject> commits(const FakeHttpClient& http)
    {
        QList<QJsonObject> out;
        for (const HttpRequest& q : http.sent)
            if (q.method == "POST" && q.url.toString() == kBase + ":commit")
                out << QJsonDocument::fromJson(q.body).object();
        return out;
    }
    static QStringList pendingIds(Rig& r)
    {
        QStringList ids;
        for (const Catch& c : r.sync->pendingCatches())
            ids << c.id;
        ids.sort();
        return ids;
    }

    void pullAppliesNewer()
    {
        Rig r;
        FakeHttpClient acc, http;
        auto s = makeSession(acc);
        signIn(*s, acc);
        userExists(http);
        deviceNew(http);
        r.catches->save(mk("a", 100, "Coho"));
        r.sync->markCatchSynced("a", 100);
        http.expect("POST", kUser + ":runQuery", rowsReply({remoteDoc(mk("a", 200, "Chinook", "phone"), "2026-12-06T10:00:00.123456Z")}));
        auto e = makeEngine(r, *s, http);
        e->syncNow();
        const auto got = r.catches->get("a");
        QVERIFY(got);
        QCOMPARE(got->species, QStringLiteral("Chinook"));
        QCOMPARE(got->updatedAt, qint64(200));
        QVERIFY(pendingIds(r).isEmpty());
        QVERIFY(commits(http).isEmpty());
        QVERIFY(!cursorOf(queryAt(http, 0)).size()); // first pull has no lower bound
        QCOMPARE(r.sync->value("lastCatchPull"), QStringLiteral("2026-12-06T10:00:00.123456Z"));
    }
    void pullKeepsNewerLocal()
    {
        Rig r;
        FakeHttpClient acc, http;
        auto s = makeSession(acc);
        signIn(*s, acc);
        userExists(http);
        deviceNew(http);
        r.catches->save(mk("a", 300, "Coho"));
        http.expect("POST", kUser + ":runQuery", rowsReply({remoteDoc(mk("a", 200, "Chinook", "phone"), "2026-12-06T10:00:00Z")}));
        auto e = makeEngine(r, *s, http); // the push has no scripted answer, so the row stays pending
        e->syncNow();
        QCOMPARE(r.catches->get("a")->species, QStringLiteral("Coho"));
        QCOMPARE(pendingIds(r), QStringList{"a"});
    }
    void pullTombstoneHidesPin()
    {
        Rig r;
        FakeHttpClient acc, http;
        auto s = makeSession(acc);
        signIn(*s, acc);
        userExists(http);
        deviceNew(http);
        r.catches->save(mk("a", 100));
        r.sync->markCatchSynced("a", 100);
        r.log->reload();
        QCOMPARE(r.log->live().size(), 1);
        Catch t = mk("a", 150, "", "phone");
        t.deleted = true;
        http.expect("POST", kUser + ":runQuery", rowsReply({remoteDoc(t, "2026-12-06T10:00:00Z")}));
        auto e = makeEngine(r, *s, http);
        e->syncNow();
        QVERIFY(r.catches->get("a")->deleted);
        QVERIFY(r.log->live().isEmpty());
        QVERIFY(pendingIds(r).isEmpty());
    }
    void pullCursorMoves()
    {
        Rig r;
        FakeHttpClient acc, http;
        auto s = makeSession(acc);
        signIn(*s, acc);
        // 01.5 is later than 01: as plain text ".5Z" sorts before "Z", so a string compare gets it wrong.
        userExists(http);
        deviceNew(http);
        http.expect("POST", kUser + ":runQuery",
            rowsReply({remoteDoc(mk("a", 10, "Coho", "phone"), "2026-12-06T10:00:01Z"), remoteDoc(mk("b", 10, "Coho", "phone"), "2026-12-06T10:00:01.5Z")}));
        auto e = makeEngine(r, *s, http);
        e->syncNow();
        QCOMPARE(r.sync->value("lastCatchPull"), QStringLiteral("2026-12-06T10:00:01.5Z"));
        userExists(http);
        http.expect("POST", kUser + ":runQuery", rowsReply({}));
        e->syncNow();
        QCOMPARE(cursorOf(queryAt(http, 2)), QStringLiteral("2026-12-06T10:00:01.5Z"));
        QCOMPARE(r.sync->value("lastCatchPull"), QStringLiteral("2026-12-06T10:00:01.5Z")); // an empty page keeps it
    }
    void pullCursorKeepsMicros()
    {
        Rig r;
        FakeHttpClient acc, http;
        auto s = makeSession(acc);
        signIn(*s, acc);
        userExists(http);
        deviceNew(http);
        http.expect("POST", kUser + ":runQuery", rowsReply({remoteDoc(mk("a", 10, "Coho", "phone"), "2026-12-06T10:00:00.123456Z")}));
        auto e = makeEngine(r, *s, http);
        e->syncNow();
        userExists(http);
        http.expect("POST", kUser + ":runQuery", rowsReply({}));
        e->syncNow();
        QCOMPARE(cursorOf(queryAt(http, 2)), QStringLiteral("2026-12-06T10:00:00.123456Z"));
    }
    void pagesUntilShort()
    {
        Rig r;
        FakeHttpClient acc, http;
        auto s = makeSession(acc);
        signIn(*s, acc);
        userExists(http);
        deviceNew(http);
        QList<QJsonObject> page;
        for (int i = 0; i < 300; ++i)
            page << remoteDoc(mk(QStringLiteral("p%1").arg(i), 10, "Coho", "phone"), QStringLiteral("2026-12-06T10:00:%1Z").arg(i % 60, 2, 10, QChar('0')) );
        // 300 docs: the newest is :59
        http.expect("POST", kUser + ":runQuery", rowsReply(page));
        http.expect("POST", kUser + ":runQuery", rowsReply({remoteDoc(mk("last", 10, "Coho", "phone"), "2026-12-06T10:01:00Z")}));
        auto e = makeEngine(r, *s, http);
        e->syncNow();
        const auto q = queryBodies(http);
        QCOMPARE(q.size(), 3);
        QCOMPARE(cursorOf(queryAt(http, 1)), QStringLiteral("2026-12-06T10:00:59Z"));
        QCOMPARE(r.sync->value("lastCatchPull"), QStringLiteral("2026-12-06T10:01:00Z"));
        QVERIFY(r.catches->get("last"));
        QVERIFY(r.catches->get("p299"));
    }
    void fullPageSameTimeStops()
    {
        Rig r;
        FakeHttpClient acc, http;
        auto s = makeSession(acc);
        signIn(*s, acc);
        userExists(http);
        deviceNew(http);
        r.sync->setValue("lastCatchPull", "2026-12-06T10:00:00.5Z");
        QList<QJsonObject> page;
        for (int i = 0; i < 300; ++i)
            page << remoteDoc(mk(QStringLiteral("s%1").arg(i), 10, "Coho", "phone"), "2026-12-06T10:00:00.5Z");
        for (int i = 0; i < 5; ++i) // would be asked again if the loop did not stop
            http.expect("POST", kUser + ":runQuery", rowsReply(page));
        auto e = makeEngine(r, *s, http);
        e->syncNow();
        QCOMPARE(queryBodies(http).size(), 3); // one catch page, then the track pull (not chunks: it ends on a page that does not move)
        QVERIFY(!e->running());
        QCOMPARE(r.sync->value("lastCatchPull"), QStringLiteral("2026-12-06T10:00:00.5Z"));
    }
    void fetchesShownVersion()
    {
        Rig r;
        FakeHttpClient acc, http;
        auto s = makeSession(acc);
        signIn(*s, acc);
        quietPass(http, true);
        http.expect("GET", kPhoto, bodyReply(200, kJpeg));
        seedPhoto(r, "c1", "v2");
        PhotoFiles old(r.tmp.path() + "/photos");
        QVERIFY(old.write("c1", "v1", kJpeg)); // an older version's file
        auto e = makeEngine(r, *s, http);
        QSignalSpy changed(e.get(), &SyncEngine::photosChanged);
        e->syncNow();
        QCOMPARE(http.sent.size(), 7);
        const HttpRequest& q = http.sent[5]; // after the catch pull, before the track pull
        QCOMPARE(q.method, QByteArray("GET"));
        QCOMPARE(q.url.toEncoded(), QByteArray("https://firebasestorage.googleapis.com/v0/b/b/o/users%2Fuid-1%2Fcatches%2Fc1%2Fv2.jpg?alt=media"));
        QCOMPARE(q.headers.value("authorization"), QByteArray("Bearer fb-id-1"));
        QCOMPARE(q.headers.value("x-firebase-appcheck"), QByteArray("appcheck-1"));
        QVERIFY(old.has("c1", "v2"));
        QVERIFY(!old.has("c1", "v1"));
        QCOMPARE(changed.count(), 1);
        r.log->setPhotoDir(r.tmp.path() + "/photos");
        QVERIFY(r.log->info("c1").value("photo").toString().endsWith("/photos/c1/v2.jpg"));
        QVERIFY(!e->running());
        QCOMPARE(e->status().left(10), QStringLiteral("Last sync:")); // a fetched photo is a clean pass
    }
    void alreadyHaveFileSendsNothing()
    {
        Rig r;
        FakeHttpClient acc, http;
        auto s = makeSession(acc);
        signIn(*s, acc);
        quietPass(http, true);
        seedPhoto(r, "c1", "v2");
        PhotoFiles p(r.tmp.path() + "/photos");
        QVERIFY(p.write("c1", "v2", kJpeg));
        auto e = makeEngine(r, *s, http);
        e->syncNow();
        QCOMPARE(http.sent.size(), 6);
    }
    // A 404 starts a 5 hour clock for that version (spec 6.9) and is no failure: every pass until then asks again.
    void notFoundRetriesFiveHours()
    {
        Rig r;
        FakeHttpClient acc, http;
        auto s = makeSession(acc);
        signIn(*s, acc);
        seedPhoto(r, "c1", "v1");
        auto e = makeEngine(r, *s, http);
        const qint64 start = m_now;
        auto pass = [&](qint64 at, bool first, int status) -> int {
            m_now = at;
            if (!first) { // the one-hour tokens have lapsed: a refresh, valid for a day
                acc.expect("POST", "https://oauth2.googleapis.com/token", reply(200, {{"id_token", "g-id-2"}, {"expires_in", 3600}}));
                acc.expect("POST", "https://fn.test/plotter_app_check", reply(200, {{"token", "appcheck-2"}, {"expiresAt", double(m_now + 86'400'000)}}));
                acc.expect("POST", "https://securetoken.googleapis.com/v1/token?key=KEY",
                    reply(200, {{"id_token", "fb-id-2"}, {"refresh_token", "fb-refresh-2"}, {"user_id", "uid-1"}, {"expires_in", "86400"}}));
            }
            quietPass(http, first);
            if (status)
                http.expect("GET", kPhoto, reply(status));
            const qsizetype before = http.sent.size();
            e->syncNow();
            int photoGets = 0;
            for (const HttpRequest& q : http.sent.mid(before))
                photoGets += q.url.toString().startsWith(kPhoto);
            if (e->running())
                return -1;
            return photoGets;
        };
        QCOMPARE(pass(start, true, 404), 1);
        QCOMPARE(r.sync->value("photoMiss:c1:v1"), QString::number(start));
        QCOMPARE(pass(start + 3600 * 1000, false, 404), 1);
        QCOMPARE(pass(start + (4 * 3600 + 59 * 60) * 1000, false, 404), 1);
        QCOMPARE(pass(start + 5 * 3600 * 1000, false, 0), 0);
        QCOMPARE(r.sync->value("photoMiss:c1:v1"), QString::number(start));
        // A new version starts again.
        seedPhoto(r, "c1", "v2");
        quietPass(http, false);
        http.expect("GET", kPhoto, bodyReply(200, kJpeg));
        e->syncNow();
        QVERIFY(PhotoFiles(r.tmp.path() + "/photos").has("c1", "v2"));
    }
    // A photoTries:* row left by a 0.5.x build neither skips the photo nor is read again.
    void oldTriesKeyIgnored()
    {
        Rig r;
        FakeHttpClient acc, http;
        auto s = makeSession(acc);
        signIn(*s, acc);
        seedPhoto(r, "c1", "v1");
        r.sync->setValue("photoTries:c1:v1", "20");
        quietPass(http, true);
        http.expect("GET", kPhoto, bodyReply(200, kJpeg));
        auto e = makeEngine(r, *s, http);
        e->syncNow();
        QVERIFY(PhotoFiles(r.tmp.path() + "/photos").has("c1", "v1"));
    }
    void serverErrorIsNotATry()
    {
        Rig r;
        FakeHttpClient acc, http;
        auto s = makeSession(acc);
        signIn(*s, acc);
        quietPass(http, true);
        http.expect("GET", kPhoto, reply(500));
        seedPhoto(r, "c1", "v1");
        auto e = makeEngine(r, *s, http);
        e->syncNow();
        QCOMPARE(r.sync->value("photoMiss:c1:v1"), QString());
        QVERIFY(e->status().contains("500"));
    }
    void deletedCatchRemovesFiles()
    {
        Rig r;
        FakeHttpClient acc, http;
        auto s = makeSession(acc);
        signIn(*s, acc);
        userExists(http);
        deviceNew(http);
        seedPhoto(r, "c1", "v1");
        PhotoFiles p(r.tmp.path() + "/photos");
        QVERIFY(p.write("c1", "v1", kJpeg));
        Catch gone = mk("c1", 200, "Coho", "phone");
        gone.deleted = true;
        http.expect("POST", kUser + ":runQuery", rowsReply({remoteDoc(gone, "2026-12-06T10:00:00Z")}));
        auto e = makeEngine(r, *s, http);
        e->syncNow();
        QVERIFY(r.catches->get("c1")->deleted);
        QVERIFY(!p.has("c1", "v1"));
        QVERIFY(!QDir(r.tmp.path() + "/photos/c1").exists());
    }
    void photoRemovedDeletesFile()
    {
        Rig r;
        FakeHttpClient acc, http;
        auto s = makeSession(acc);
        signIn(*s, acc);
        userExists(http);
        deviceNew(http);
        seedPhoto(r, "c1", "v1");
        PhotoFiles p(r.tmp.path() + "/photos");
        QVERIFY(p.write("c1", "v1", kJpeg));
        Catch rc = mk("c1", 100, "Coho", "phone");
        rc.photoRemoved = "v1";
        http.expect("POST", kUser + ":runQuery", rowsReply({remoteDoc(rc, "2026-12-06T10:00:00Z")}));
        auto e = makeEngine(r, *s, http);
        e->syncNow();
        QVERIFY(!r.catches->get("c1")->hasPhoto);
        QVERIFY(!p.has("c1", "v1"));
    }
    void notJpegIgnored()
    {
        Rig r;
        FakeHttpClient acc, http;
        auto s = makeSession(acc);
        signIn(*s, acc);
        quietPass(http, true);
        http.expect("GET", kPhoto, bodyReply(200, "<html>sign in</html>"));
        seedPhoto(r, "c1", "v1");
        auto e = makeEngine(r, *s, http);
        QSignalSpy changed(e.get(), &SyncEngine::photosChanged);
        e->syncNow();
        QVERIFY(!PhotoFiles(r.tmp.path() + "/photos").has("c1", "v1"));
        QCOMPARE(changed.count(), 0);
        QCOMPARE(r.sync->value("photoMiss:c1:v1"), QString::number(m_now)); // starts the clock, so it cannot repeat forever
    }
    void photoRemovedApplied()
    {
        Rig r;
        FakeHttpClient acc, http;
        auto s = makeSession(acc);
        signIn(*s, acc);
        userExists(http);
        deviceNew(http);
        // "a": local is newer and still pending. "b": same updatedAt and already synced.
        Catch a = mk("a", 300);
        a.hasPhoto = true;
        a.photoVersion = "v1";
        r.catches->save(a);
        Catch b = mk("b", 200);
        b.hasPhoto = true;
        b.photoVersion = "v1";
        r.catches->save(b);
        r.sync->markCatchSynced("b", 200);
        Catch ra = mk("a", 200, "Coho", "phone");
        ra.photoRemoved = "v1";
        Catch rb = mk("b", 200, "Coho", "phone");
        rb.photoRemoved = "v1";
        http.expect("POST", kUser + ":runQuery",
            rowsReply({remoteDoc(ra, "2026-12-06T10:00:00Z"), remoteDoc(rb, "2026-12-06T10:00:01Z")}));
        auto e = makeEngine(r, *s, http);
        e->syncNow();
        const auto ga = r.catches->get("a");
        QCOMPARE(ga->photoRemoved, QStringLiteral("v1"));
        QCOMPARE(ga->photoVersion, QString());
        QVERIFY(!ga->hasPhoto);
        QCOMPARE(ga->updatedAt, qint64(300)); // no new edit time
        const auto gb = r.catches->get("b");
        QCOMPARE(gb->photoRemoved, QStringLiteral("v1"));
        QCOMPARE(gb->photoVersion, QString());
        QVERIFY(!gb->hasPhoto);
        QCOMPARE(gb->updatedAt, qint64(200));
        QCOMPARE(pendingIds(r), QStringList{"a"}); // a was pending before; b did not become pending
    }
    void localWinOverSyncedRowIsPushedAgain()
    {
        Rig r;
        FakeHttpClient acc, http;
        auto s = makeSession(acc);
        signIn(*s, acc);
        userExists(http);
        deviceNew(http);
        // "a": live, synced at 300. "b": tombstone, synced at 300. The account holds older (200) versions.
        r.catches->save(mk("a", 300, "Chinook"));
        r.sync->markCatchSynced("a", 300);
        Catch b = mk("b", 300);
        b.deleted = true;
        r.catches->save(b);
        r.sync->markCatchSynced("b", 300);
        http.expect("POST", kUser + ":runQuery",
            rowsReply({remoteDoc(mk("a", 200, "Coho", "phone"), "2026-12-06T10:00:00Z"), remoteDoc(mk("b", 200, "Coho", "phone"), "2026-12-06T10:00:01Z")}));
        http.expect("POST", kBase + ":commit", reply(200));
        http.expect("POST", kBase + ":commit", reply(200));
        auto e = makeEngine(r, *s, http);
        e->syncNow();
        QCOMPARE(commits(http).size(), 2);
        QCOMPARE(r.catches->get("a")->species, QStringLiteral("Chinook"));
        QVERIFY(r.catches->get("b")->deleted);
        const QJsonObject w = commits(http)[1]["writes"].toArray()[0].toObject();
        QCOMPARE(w["update"].toObject()["fields"].toObject()["deleted"].toObject()["booleanValue"].toBool(), true);
        QVERIFY(pendingIds(r).isEmpty()); // pushed and marked sent
    }
    void pushLiveAndTombstone()
    {
        Rig r;
        FakeHttpClient acc, http;
        auto s = makeSession(acc);
        signIn(*s, acc);
        userExists(http);
        deviceNew(http);
        http.expect("POST", kUser + ":runQuery", rowsReply({}));
        http.expect("POST", kUser + ":runQuery", rowsReply({})); // the track pull
        Catch live = mk("live", 500, "Chinook");
        live.model = QJsonObject{{"areaId", "a1"}, {"score", 0.5}};
        Catch dead = mk("dead", 600);
        dead.deleted = true;
        r.catches->save(live);
        r.catches->save(dead);
        http.expect("POST", kBase + ":commit", reply(200));
        http.expect("POST", kBase + ":commit", reply(200));
        auto e = makeEngine(r, *s, http);
        e->syncNow();
        const auto cs = commits(http);
        QCOMPARE(cs.size(), 2);
        QJsonObject byName;
        for (const QJsonObject& c : cs) {
            const QJsonArray w = c["writes"].toArray();
            QCOMPARE(w.size(), 1);
            byName[w[0].toObject()["update"].toObject()["name"].toString()] = w[0];
        }
        QCOMPARE(byName[catchName("live")].toObject(), fs::updateWrite(catchName("live"), fs::catchFields(live), true));
        const QJsonObject tw = byName[catchName("dead")].toObject();
        QCOMPARE(tw, fs::updateWrite(catchName("dead"), fs::tombstoneFields(dead), true));
        QCOMPARE(tw["update"].toObject()["fields"].toObject().keys(), (QStringList{"deleted", "deviceId", "id", "updatedAt"}));
        QCOMPARE(tw["updateTransforms"].toArray()[0].toObject()["setToServerValue"].toString(), QStringLiteral("REQUEST_TIME"));
        QVERIFY(pendingIds(r).isEmpty());
        QVERIFY(e->status().startsWith("Last sync"));
    }
    void editDuringPushStaysPending()
    {
        Rig r;
        FakeHttpClient acc;
        DeferHttp http;
        auto s = makeSession(acc);
        signIn(*s, acc);
        userExists(http.inner);
        deviceNew(http.inner);
        http.inner.expect("POST", kUser + ":runQuery", rowsReply({}));
        http.inner.expect("POST", kBase + ":commit", reply(200));
        r.catches->save(mk("a", 100, "Coho"));
        r.log->reload();
        auto e = makeEngine(r, *s, http);
        e->syncNow();
        http.pumpUntil(":commit");
        QVERIFY(http.holding()); // the commit is in flight
        QVERIFY(r.log->setSpecies("a", "Chinook"));
        http.pump();
        QCOMPARE(pendingIds(r), QStringList{"a"}); // the reply was for the older version
        QCOMPARE(r.catches->get("a")->species, QStringLiteral("Chinook"));
    }
    void editHitsRemoteTombstone()
    {
        Rig r;
        FakeHttpClient acc, http;
        auto s = makeSession(acc);
        signIn(*s, acc);
        userExists(http);
        deviceNew(http);
        http.expect("POST", kUser + ":runQuery", rowsReply({}));
        http.expect("POST", kUser + ":runQuery", rowsReply({})); // the track pull
        r.catches->save(mk("a", 400));
        r.log->reload();
        Catch t = mk("a", 250, "", "phone");
        t.deleted = true;
        http.expect("POST", kBase + ":commit", reply(403));
        http.expect("GET", kUser + "/catches/a", docReply(t));
        auto e = makeEngine(r, *s, http);
        e->syncNow();
        QVERIFY(r.catches->get("a")->deleted);
        QVERIFY(pendingIds(r).isEmpty());
        QVERIFY(r.log->live().isEmpty());
        QVERIFY(e->status().startsWith("Last sync"));
    }
    void otherRefusalStaysPending()
    {
        Rig r;
        FakeHttpClient acc, http;
        auto s = makeSession(acc);
        signIn(*s, acc);
        userExists(http);
        deviceNew(http);
        http.expect("POST", kUser + ":runQuery", rowsReply({}));
        r.catches->save(mk("a", 100));
        r.catches->save(mk("b", 200));
        http.expect("POST", kBase + ":commit", reply(403)); // for a (pending order is by updated_at)
        http.expect("GET", kUser + "/catches/a", docReply(mk("a", 50, "Coho", "phone")));
        http.expect("POST", kBase + ":commit", reply(200)); // for b
        auto e = makeEngine(r, *s, http);
        e->syncNow();
        QCOMPARE(commits(http).size(), 2); // the refusal did not stop the pass
        QCOMPARE(pendingIds(r), QStringList{"a"});
        QVERIFY(!r.catches->get("a")->deleted);
    }
    void lostReplyKeepsPending()
    {
        Rig r;
        FakeHttpClient acc, http;
        auto s = makeSession(acc);
        signIn(*s, acc);
        userExists(http);
        deviceNew(http);
        http.expect("POST", kUser + ":runQuery", rowsReply({}));
        r.catches->save(mk("a", 100));
        http.expect("POST", kBase + ":commit", offlineReply());
        auto e = makeEngine(r, *s, http);
        e->syncNow();
        QCOMPARE(pendingIds(r), QStringList{"a"});
        QCOMPARE(e->status(), QStringLiteral("Offline"));
        userExists(http);
        http.expect("POST", kUser + ":runQuery", rowsReply({}));
        http.expect("POST", kBase + ":commit", reply(200));
        e->syncNow();
        QCOMPARE(commits(http).size(), 2);
        QVERIFY(pendingIds(r).isEmpty());
    }
    void firstSignInUploadsAll()
    {
        Rig r;
        FakeHttpClient acc, http;
        auto s = makeSession(acc);
        signIn(*s, acc);
        userExists(http);
        deviceNew(http);
        http.expect("POST", kUser + ":runQuery", rowsReply({}));
        r.catches->save(mk("a", 100));
        r.catches->save(mk("b", 200));
        Catch d = mk("c", 300);
        d.deleted = true;
        r.catches->save(d);
        for (int i = 0; i < 3; ++i)
            http.expect("POST", kBase + ":commit", reply(200));
        auto e = makeEngine(r, *s, http);
        QCOMPARE(pendingIds(r).size(), 3);
        e->syncNow();
        QCOMPARE(commits(http).size(), 3);
        QVERIFY(pendingIds(r).isEmpty());
        QCOMPARE(e->pending(), 0);
    }

    // ---- Task 10: boat track upload and the account cap ----
    static qint64 chunkN(const QJsonObject& commit)
    {
        return commit["writes"].toArray()[0].toObject()["update"].toObject()["fields"].toObject()["n"].toObject()["integerValue"].toString().toLongLong();
    }
    static QString chunkName(const QJsonObject& commit)
    {
        return commit["writes"].toArray()[0].toObject()["update"].toObject()["name"].toString();
    }
    void uploadsInChunks()
    {
        Rig r;
        FakeHttpClient acc, http;
        auto s = makeSession(acc);
        signIn(*s, acc);
        firstPassTo(http);
        const qint64 id = seedTrack(r, 2500, 1'700'000'000);
        for (int i = 0; i < 3; ++i)
            http.expect("POST", kBase + ":commit", reply(200));
        auto e = makeEngine(r, *s, http);
        e->syncNow();
        const QList<QJsonObject> c = commits(http);
        QCOMPARE(c.size(), 3);
        QCOMPARE(chunkN(c[0]), qint64(1000));
        QCOMPARE(chunkN(c[1]), qint64(1000));
        QCOMPARE(chunkN(c[2]), qint64(500));
        QCOMPARE(chunkName(c[0]), QStringLiteral("projects/wa-creel-staging/databases/(default)/documents/users/uid-1/trackChunks/") + kBoat + "-1700000000");
        QCOMPARE(chunkName(c[1]), QStringLiteral("projects/wa-creel-staging/databases/(default)/documents/users/uid-1/trackChunks/") + kBoat + "-1700001000");
        const QJsonObject w0 = c[0]["writes"].toArray()[0].toObject();
        QCOMPARE(w0["currentDocument"].toObject()["exists"].toBool(true), false);
        QCOMPARE(w0["updateTransforms"].toArray()[0].toObject()["setToServerValue"].toString(), QStringLiteral("REQUEST_TIME"));
        const QJsonObject inc = c[2]["writes"].toArray()[1].toObject();
        QCOMPARE(inc["update"].toObject()["name"].toString(), QStringLiteral("projects/wa-creel-staging/databases/(default)/documents/users/uid-1"));
        QCOMPARE(inc["updateTransforms"].toArray()[0].toObject()["fieldPath"].toString(), QStringLiteral("trackPointCount"));
        QCOMPARE(inc["updateTransforms"].toArray()[0].toObject()["increment"].toObject()["integerValue"].toString(), QStringLiteral("500"));
        QCOMPARE(*r.sync->uploadedTo(id), double(1'700'000'000 + 2499));
        QCOMPARE(e->status().left(10), QStringLiteral("Last sync:"));
    }
    void resumesFromUploadedTo()
    {
        Rig r;
        FakeHttpClient acc, http;
        auto s = makeSession(acc);
        signIn(*s, acc);
        firstPassTo(http);
        const qint64 id = seedTrack(r, 1500, 1'700'000'000);
        r.sync->setUploadedTo(id, double(1'700'000'000 + 999));
        http.expect("POST", kBase + ":commit", reply(200));
        auto e = makeEngine(r, *s, http);
        e->syncNow();
        const QList<QJsonObject> c = commits(http);
        QCOMPARE(c.size(), 1);
        QCOMPARE(chunkN(c[0]), qint64(500));
        QVERIFY(chunkName(c[0]).endsWith("-1700001000"));
        QCOMPARE(*r.sync->uploadedTo(id), double(1'700'000'000 + 1499));
        e->syncNow(); // nothing new: no more commits
        QCOMPARE(commits(http).size(), 1);
    }
    void skipsBeforeCleared()
    {
        Rig r;
        FakeHttpClient acc, http;
        auto s = makeSession(acc);
        signIn(*s, acc);
        firstPassTo(http);
        seedTrack(r, 300, 1'700'000'000);
        r.sync->setValue("clearedBefore", QString::number((1'700'000'000 + 99) * 1000LL));
        http.expect("POST", kBase + ":commit", reply(200));
        auto e = makeEngine(r, *s, http);
        e->syncNow();
        const QList<QJsonObject> c = commits(http);
        QCOMPARE(c.size(), 1);
        QCOMPARE(chunkN(c[0]), qint64(200));
        QVERIFY(chunkName(c[0]).endsWith("-1700000100"));
    }
    void tracksGoOldestFirst()
    {
        Rig r;
        FakeHttpClient acc, http;
        auto s = makeSession(acc);
        signIn(*s, acc);
        firstPassTo(http);
        seedTrack(r, 10, 1'700'000'000);
        seedTrack(r, 10, 1'600'000'000); // created later, older
        http.expect("POST", kBase + ":commit", reply(200));
        http.expect("POST", kBase + ":commit", reply(200));
        auto e = makeEngine(r, *s, http);
        e->syncNow();
        const QList<QJsonObject> c = commits(http);
        QCOMPARE(c.size(), 2);
        QVERIFY(chunkName(c[0]).endsWith("-1600000000"));
        QVERIFY(chunkName(c[1]).endsWith("-1700000000"));
    }
    void lostChunkReplyResumesAtEnd()
    {
        Rig r;
        FakeHttpClient acc, http;
        auto s = makeSession(acc);
        signIn(*s, acc);
        firstPassTo(http);
        const qint64 base = 1'700'000'000;
        const qint64 id = seedTrack(r, 200, base);
        http.expect("POST", kBase + ":commit", offlineReply()); // applied on the account, reply lost
        auto e = makeEngine(r, *s, http);
        e->syncNow();
        QCOMPARE(e->status(), QStringLiteral("Offline"));
        QVERIFY(!r.sync->uploadedTo(id).has_value() || *r.sync->uploadedTo(id) == 0.0);
        seedTrack(r, 300, base, 200); // the track grew
        userExists(http);
        noCatches(http);
        http.expect("POST", kBase + ":commit", statusReply(409, "ALREADY_EXISTS"));
        fs::Chunk have;
        have.deviceId = kBoat;
        have.start = base;
        have.end = base + 199;
        for (int i = 0; i < 200; ++i)
            have.points.append({double(base + i), 48.0, -122.0});
        http.expect("GET", kUser + "/trackChunks/" + kBoat + "-1700000000", chunkDocReply(have));
        http.expect("POST", kBase + ":commit", reply(200));
        const int before = http.sent.size();
        e->syncNow();
        const QStringList got = seq(http).mid(before);
        QCOMPARE(got.size(), 7);
        QVERIFY(got[3].startsWith("POST " + kBase + ":commit"));
        QVERIFY(got[4].startsWith("GET " + kUser + "/trackChunks/" + kBoat + "-1700000000"));
        QVERIFY(got[5].startsWith("POST " + kBase + ":commit"));
        const QList<QJsonObject> c = commits(http);
        QCOMPARE(c.size(), 3);
        QCOMPARE(chunkN(c[1]), qint64(500));
        QCOMPARE(chunkN(c[2]), qint64(300));
        QVERIFY(chunkName(c[2]).endsWith("-1700000200"));
        QCOMPARE(*r.sync->uploadedTo(id), double(base + 499));
    }
    void failedPreconditionAsBadRequestResumesToo()
    {
        Rig r;
        FakeHttpClient acc, http;
        auto s = makeSession(acc);
        signIn(*s, acc);
        firstPassTo(http);
        const qint64 base = 1'700'000'000;
        const qint64 id = seedTrack(r, 50, base);
        http.expect("POST", kBase + ":commit", statusReply(400, "FAILED_PRECONDITION"));
        fs::Chunk have;
        have.deviceId = kBoat;
        have.start = base;
        have.end = base + 49;
        have.points.append({double(base), 48.0, -122.0});
        http.expect("GET", kUser + "/trackChunks/" + kBoat + "-1700000000", chunkDocReply(have));
        auto e = makeEngine(r, *s, http);
        e->syncNow();
        QCOMPARE(commits(http).size(), 1);
        QCOMPARE(*r.sync->uploadedTo(id), double(base + 49));
        QCOMPARE(e->status().left(10), QStringLiteral("Last sync:"));
    }
    void otherBadRequestIsAFailureAndMovesOn()
    {
        Rig r;
        FakeHttpClient acc, http;
        auto s = makeSession(acc);
        signIn(*s, acc);
        firstPassTo(http);
        const qint64 first = seedTrack(r, 10, 1'600'000'000);
        const qint64 second = seedTrack(r, 10, 1'700'000'000);
        http.expect("POST", kBase + ":commit", statusReply(400, "INVALID_ARGUMENT"));
        http.expect("POST", kBase + ":commit", reply(200));
        auto e = makeEngine(r, *s, http);
        e->syncNow();
        QCOMPARE(commits(http).size(), 2);
        QVERIFY(!r.sync->uploadedTo(first).has_value() || *r.sync->uploadedTo(first) == 0.0);
        QCOMPARE(*r.sync->uploadedTo(second), double(1'700'000'009));
        QVERIFY(!e->status().startsWith("Last sync"));
        QCOMPARE(e->pendingDelayMs(), 60'000);
    }
    void capTrimsOldest()
    {
        Rig r;
        FakeHttpClient acc, http;
        auto s = makeSession(acc);
        signIn(*s, acc);
        userExists(http, 0, 499'990);
        deviceNew(http);
        http.expect("POST", kUser + ":runQuery", rowsReply({})); // catches
        seedTrack(r, 20, 1'700'000'000);
        http.expect("POST", kBase + ":commit", reply(200)); // 20 sent: 500010
        auto oldChunk = [&](const QString& name, int n) {
            return QJsonObject{{"name", QStringLiteral("projects/wa-creel-staging/databases/(default)/documents/users/uid-1/trackChunks/") + name},
                {"fields", QJsonObject{{"n", QJsonObject{{"integerValue", QString::number(n)}}}}}};
        };
        http.expect("POST", kUser + ":runQuery", rowsReply({oldChunk("d1-100", 4), oldChunk("d2-200", 4)}));
        http.expect("POST", kBase + ":commit", reply(200)); // -8: 500002, still over
        http.expect("POST", kUser + ":runQuery", rowsReply({oldChunk("d1-300", 10), oldChunk("d3-400", 10)}));
        http.expect("POST", kBase + ":commit", reply(200)); // -10: 499992, under: the second doc stays
        http.expect("POST", kUser + ":runQuery", rowsReply({})); // the track pull
        auto e = makeEngine(r, *s, http);
        e->syncNow();
        const QList<QJsonObject> c = commits(http);
        QCOMPARE(c.size(), 3);
        QJsonObject q;
        for (const HttpRequest& h : http.sent)
            if (q.isEmpty() && h.url.toString().endsWith("users/uid-1:runQuery") && QJsonDocument::fromJson(h.body).object()["structuredQuery"].toObject()["from"].toArray()[0].toObject()["collectionId"] == "trackChunks")
                q = QJsonDocument::fromJson(h.body).object()["structuredQuery"].toObject();
        QCOMPARE(q["limit"].toInt(), 50);
        QCOMPARE(q["orderBy"].toArray()[0].toObject()["field"].toObject()["fieldPath"].toString(), QStringLiteral("start"));
        QCOMPARE(q["orderBy"].toArray()[0].toObject()["direction"].toString(), QStringLiteral("ASCENDING"));
        QVERIFY(!q.contains("where"));
        const QString pre = QStringLiteral("projects/wa-creel-staging/databases/(default)/documents/users/uid-1/trackChunks/");
        const QJsonArray w1 = c[1]["writes"].toArray();
        QCOMPARE(w1.size(), 3);
        QCOMPARE(w1[0].toObject()["delete"].toString(), pre + "d1-100");
        QCOMPARE(w1[1].toObject()["delete"].toString(), pre + "d2-200");
        QCOMPARE(w1[2].toObject()["updateTransforms"].toArray()[0].toObject()["increment"].toObject()["integerValue"].toString(), QStringLiteral("-8"));
        const QJsonArray w2 = c[2]["writes"].toArray();
        QCOMPARE(w2.size(), 2);
        QCOMPARE(w2[0].toObject()["delete"].toString(), pre + "d1-300");
        QCOMPARE(w2[1].toObject()["updateTransforms"].toArray()[0].toObject()["increment"].toObject()["integerValue"].toString(), QStringLiteral("-10"));
        QCOMPARE(e->status().left(10), QStringLiteral("Last sync:"));
    }
    void underCapSendsNoScan()
    {
        Rig r;
        FakeHttpClient acc, http;
        auto s = makeSession(acc);
        signIn(*s, acc);
        firstPassTo(http, 0, 499'980);
        seedTrack(r, 20, 1'700'000'000);
        http.expect("POST", kBase + ":commit", reply(200)); // exactly 500000: not over
        auto e = makeEngine(r, *s, http);
        e->syncNow();
        QCOMPARE(http.sent.size(), 7); // user get+patch, device get+patch, catches query, one commit: no scan
        QCOMPARE(seq(http)[5], "POST " + kBase + ":commit"); // the track pull follows
    }
    void localDeleteNoRemoteCall()
    {
        Rig r;
        FakeHttpClient acc, http;
        auto s = makeSession(acc);
        signIn(*s, acc);
        auto e = makeEngine(r, *s, http);
        const qint64 id = seedTrack(r, 10, 1'700'000'000);
        double now = 5000;
        TrackRecorder rec(*r.tracks, *r.settings, [&] { return now; });
        TracksController ctl(*r.tracks, rec);
        ctl.remove(id);
        QVERIFY(r.tracks->list().isEmpty());
        QCOMPARE(http.sent.size(), 0);
    }
    void laterStepFailureContinues()
    {
        Rig r;
        FakeHttpClient acc, http;
        auto s = makeSession(acc);
        signIn(*s, acc);
        firstPassTo(http);
        seedPhoto(r, "c1", "v1");
        http.expect("GET", kPhoto, bodyReply(403, "{}"));
        const qint64 id = seedTrack(r, 10, 1'700'000'000);
        http.expect("POST", kBase + ":commit", reply(200));
        auto e = makeEngine(r, *s, http);
        e->syncNow();
        QCOMPARE(commits(http).size(), 1); // the photo failure did not stop the track push
        QCOMPARE(*r.sync->uploadedTo(id), double(1'700'000'009));
        QCOMPARE(e->pendingDelayMs(), 60'000);
    }
    // ---- Task 11: phone tracks pull and Clear ----
    // A trackChunks doc from `device` with n whole-second points from startSec, as the account holds it.
    static QJsonObject remoteChunk(const QString& device, qint64 startSec, int n, const QString& serverText)
    {
        fs::Chunk c;
        c.deviceId = device;
        c.start = startSec;
        c.end = startSec + n - 1;
        for (int i = 0; i < n; ++i)
            c.points.append({double(startSec + i), 47.5, -122.5});
        QJsonObject f = fs::chunkFields(c);
        f["serverUpdatedAt"] = QJsonObject{{"timestampValue", serverText}};
        return {{"name", "projects/wa-creel-staging/databases/(default)/documents/users/uid-1/trackChunks/" + c.id()}, {"fields", f}};
    }
    static QList<QJsonObject> queries(const FakeHttpClient& http)
    {
        QList<QJsonObject> out;
        for (const HttpRequest& q : http.sent)
            if (q.method == "POST" && q.url.toString() == kUser + ":runQuery")
                out << QJsonDocument::fromJson(q.body).object()["structuredQuery"].toObject();
        return out;
    }
    void firstPullStopsAt10000()
    {
        Rig r;
        FakeHttpClient acc, http;
        auto s = makeSession(acc);
        signIn(*s, acc);
        firstPassBeforeTracks(http);
        // Two full pages of 50 chunks x 100 points, newest first. A third page must not be asked for.
        const qint64 base = 1'800'000'000'000;
        for (int page = 0; page < 2; ++page) {
            QList<QJsonObject> docs;
            for (int i = 0; i < 50; ++i) {
                const int k = page * 50 + i;
                docs << remoteChunk("phone-1", 1'700'000'000 + (1000 - k) * 1000, 100, fs::timestampText(base - k * 1000) );
            }
            http.expect("POST", kUser + ":runQuery", rowsReply(docs));
        }
        auto e = makeEngine(r, *s, http);
        QSignalSpy changed(e.get(), &SyncEngine::phoneTracksChanged);
        e->syncNow();
        const QList<QJsonObject> q = queries(http);
        QCOMPARE(q.size(), 3); // catches, then two track pages
        QCOMPARE(q[1]["orderBy"].toArray()[0].toObject()["direction"].toString(), QStringLiteral("DESCENDING"));
        QCOMPARE(q[1]["limit"].toInt(), 50);
        QVERIFY(!q[1].contains("where"));
        const QJsonObject f2 = q[2]["where"].toObject()["fieldFilter"].toObject();
        QCOMPARE(f2["op"].toString(), QStringLiteral("LESS_THAN"));
        QCOMPARE(f2["value"].toObject()["timestampValue"].toString(), fs::timestampText(base - 49 * 1000)); // the oldest of page 1
        QCOMPARE(r.sync->remotePoints().size(), 10000);
        QCOMPARE(r.sync->value("lastTrackPull"), fs::timestampText(base)); // the newest seen, kept as text
        QVERIFY(changed.count() >= 1);
        QCOMPARE(e->status().left(10), QStringLiteral("Last sync:"));
    }
    void ownChunksSkipped()
    {
        Rig r;
        FakeHttpClient acc, http;
        auto s = makeSession(acc);
        signIn(*s, acc);
        firstPassBeforeTracks(http);
        http.expect("POST", kUser + ":runQuery",
            rowsReply({remoteChunk("phone-1", 1'700'000'000, 10, "2026-12-06T10:00:02Z"),
                remoteChunk(kBoat, 1'700'005'000, 10, "2026-12-06T10:00:01Z")}));
        auto e = makeEngine(r, *s, http);
        e->syncNow();
        const QList<RemotePoint> pts = r.sync->remotePoints();
        QCOMPARE(pts.size(), 10);
        for (const RemotePoint& p : pts)
            QCOMPARE(p.deviceId, QStringLiteral("phone-1"));
        QCOMPARE(r.sync->value("lastTrackPull"), QStringLiteral("2026-12-06T10:00:02Z")); // own chunks still move the cursor
    }
    void laterPullUsesCursor()
    {
        Rig r;
        FakeHttpClient acc, http;
        auto s = makeSession(acc);
        signIn(*s, acc);
        firstPassBeforeTracks(http);
        r.sync->setValue("lastTrackPull", "2026-12-06T10:00:00.123456Z");
        http.expect("POST", kUser + ":runQuery",
            rowsReply({remoteChunk("phone-1", 1'700'000'000, 5, "2026-12-06T11:00:00.654321Z")}));
        auto e = makeEngine(r, *s, http);
        QSignalSpy changed(e.get(), &SyncEngine::phoneTracksChanged);
        e->syncNow();
        const QList<QJsonObject> q = queries(http);
        QCOMPARE(q.size(), 2);
        const QJsonObject f = q[1]["where"].toObject()["fieldFilter"].toObject();
        QCOMPARE(f["op"].toString(), QStringLiteral("GREATER_THAN"));
        QCOMPARE(f["value"].toObject()["timestampValue"].toString(), QStringLiteral("2026-12-06T10:00:00.123456Z"));
        QCOMPARE(q[1]["orderBy"].toArray()[0].toObject()["direction"].toString(), QStringLiteral("ASCENDING"));
        QCOMPARE(q[1]["limit"].toInt(), 50);
        QCOMPARE(r.sync->remotePoints().size(), 5);
        QCOMPARE(r.sync->value("lastTrackPull"), QStringLiteral("2026-12-06T11:00:00.654321Z"));
        QCOMPARE(changed.count(), 1);
    }
    void clearKeepsBoatTracks()
    {
        Rig r;
        FakeHttpClient acc, http;
        auto s = makeSession(acc);
        signIn(*s, acc);
        const qint64 cutoffMs = (1'700'000'000 + 99) * 1000LL + 500;
        firstPassBeforeTracks(http, cutoffMs);
        const qint64 id = seedTrack(r, 300, 1'700'000'000);
        const QList<TrackInfo> before = r.tracks->list();
        QCOMPARE(before.size(), 1);
        r.sync->addRemotePoints({{"phone-1", 1'699'999'000, 47.0, -122.0}, {"phone-1", 1'700'000'099, 47.0, -122.0},
            {"phone-1", 1'700'000'200, 47.0, -122.0}});
        http.expect("POST", kBase + ":commit", reply(200));
        // The pull returns a chunk that straddles the cutoff: only points after it are kept.
        http.expect("POST", kUser + ":runQuery", rowsReply({remoteChunk("phone-1", 1'700'000'090, 20, "2026-12-06T10:00:00Z")}));
        auto e = makeEngine(r, *s, http);
        QSignalSpy changed(e.get(), &SyncEngine::phoneTracksChanged);
        e->syncNow();
        QCOMPARE(r.sync->value("clearedBefore"), QString::number(cutoffMs));
        QVERIFY(changed.count() >= 1);
        // One pass: the boat points at or before the cutoff are in no chunk commit.
        const QList<QJsonObject> c = commits(http);
        QCOMPARE(c.size(), 1);
        QCOMPARE(chunkN(c[0]), qint64(200));
        QVERIFY(chunkName(c[0]).endsWith("-1700000100"));
        // The phone's points up to the cutoff are gone, later ones stay.
        QList<qint64> ts;
        for (const RemotePoint& p : r.sync->remotePoints())
            ts << p.t;
        QVERIFY(!ts.contains(1'699'999'000));
        QVERIFY(!ts.contains(1'700'000'099));
        QVERIFY(ts.contains(1'700'000'200));
        QVERIFY(!ts.contains(1'700'000'095)); // pulled, but at or before the cutoff
        QVERIFY(ts.contains(1'700'000'100));
        // The boat's own track is untouched.
        const QList<TrackInfo> after = r.tracks->list();
        QCOMPARE(after.size(), before.size());
        QCOMPARE(after[0].id, id);
        QCOMPARE(after[0].points, before[0].points);
        QCOMPARE(r.tracks->points(id).size(), 300);
    }
    void clearOnlyAppliedWhenNewer()
    {
        Rig r;
        FakeHttpClient acc, http;
        auto s = makeSession(acc);
        signIn(*s, acc);
        firstPassBeforeTracks(http, 5000);
        r.sync->setValue("clearedBefore", "9000");
        r.sync->addRemotePoints({{"phone-1", 2, 47.0, -122.0}});
        http.expect("POST", kUser + ":runQuery", rowsReply({}));
        auto e = makeEngine(r, *s, http);
        e->syncNow();
        QCOMPARE(r.sync->value("clearedBefore"), QStringLiteral("9000")); // a smaller cutoff changes nothing
        QCOMPARE(r.sync->remotePoints().size(), 1);
    }

    // ---- sign out, account switch, pending count (Task 12) ----
    // Rows for an account switch: a phone catch with a photo, a boat catch, a phone track point, cursors.
    void seedOtherAccount(Rig& r, const QString& uid)
    {
        r.catches->save(mk("boat1", 100));
        r.sync->markCatchSynced("boat1", 100);
        r.catches->save(mk("phone1", 100, "Coho", "phone"));
        r.sync->markCatchSynced("phone1", 100);
        Catch ph = mk("phone2", 100, "Coho", "phone");
        ph.deleted = true;
        r.catches->save(ph);
        r.sync->markCatchSynced("phone2", 100);
        r.sync->addRemotePoints({{"phone-1", 2, 47.0, -122.0}});
        r.sync->setValue("uid", uid);
        r.sync->setValue("lastCatchPull", "2026-12-01T00:00:00Z");
        r.sync->setValue("lastTrackPull", "2026-12-01T00:00:00Z");
        r.sync->setValue("clearedBefore", "5000");
        const qint64 t = seedTrack(r, 3, 1'700'000'000);
        r.sync->setUploadedTo(t, 1'700'000'002.0);
        PhotoFiles p(r.tmp.path() + "/photos");
        QVERIFY(p.write("phone1", "v1", kJpeg));
        QVERIFY(p.write("phone2", "v2", kJpeg));
    }
    void signOutKeepsData()
    {
        Rig r;
        FakeHttpClient acc, http;
        auto s = makeSession(acc);
        auto e = makeEngine(r, *s, http);
        signIn(*s, acc); // the pass fails at the first touch: unscripted
        r.catches->save(mk("c1", 100));
        r.sync->addRemotePoints({{"phone-1", 2, 47.0, -122.0}});
        r.sync->setValue("lastCatchPull", "2026-12-01T00:00:00Z");
        QVERIFY(!e->status().isEmpty());
        s->signOut();
        QVERIFY(r.catches->get("c1").has_value());
        QCOMPARE(r.sync->remotePoints().size(), 1);
        QCOMPARE(r.sync->value("lastCatchPull"), QStringLiteral("2026-12-01T00:00:00Z"));
        QCOMPARE(r.sync->value("uid"), QStringLiteral("uid-1"));
        QCOMPARE(e->status(), QString());
        QCOMPARE(e->periodicIntervalMs(), -1);
        QCOMPARE(e->pendingDelayMs(), -1);
    }
    void signOutStopsRetryAndInFlightPass()
    {
        Rig r;
        FakeHttpClient acc;
        DeferHttp http;
        auto s = makeSession(acc);
        signIn(*s, acc);
        auto e = makeEngine(r, *s, http);
        e->syncNow();
        QVERIFY(e->running());
        s->signOut();
        // The held touch now fails (unscripted): the finished pass must not arm a retry.
        http.pump();
        QVERIFY(!e->running());
        QCOMPARE(e->pendingDelayMs(), -1);
        QCOMPARE(e->periodicIntervalMs(), -1);
        QCOMPARE(e->status(), QString());
    }
    void signOutCancelsWaitingRetryAndResetsBackoff()
    {
        Rig r;
        FakeHttpClient acc, http;
        auto s = makeSession(acc);
        auto e = makeEngine(r, *s, http);
        signIn(*s, acc); // fails: retry at 60 s
        QCOMPARE(e->pendingDelayMs(), 60'000);
        e->syncNow(); // fails: next retry at 120 s
        QCOMPARE(e->pendingDelayMs(), 120'000);
        s->signOut();
        QCOMPARE(e->pendingDelayMs(), -1);
        scriptSignIn(acc);
        s->signIn();
        s->pollNow();
        QCOMPARE(e->pendingDelayMs(), 60'000); // backoff started over
    }
    void sameUidKeepsCursors()
    {
        Rig r;
        FakeHttpClient acc, http;
        auto s = makeSession(acc);
        auto e = makeEngine(r, *s, http);
        seedOtherAccount(r, "uid-1");
        signIn(*s, acc);
        QVERIFY(r.catches->get("phone1").has_value());
        QCOMPARE(r.sync->remotePoints().size(), 1);
        QCOMPARE(r.sync->value("lastCatchPull"), QStringLiteral("2026-12-01T00:00:00Z"));
        QCOMPARE(r.sync->value("lastTrackPull"), QStringLiteral("2026-12-01T00:00:00Z"));
        QCOMPARE(r.sync->value("clearedBefore"), QStringLiteral("5000"));
        QVERIFY(r.sync->pendingCatches().isEmpty());
        QCOMPARE(r.sync->uploadedTo(r.tracks->list().first().id).value_or(0), 1'700'000'002.0);
        PhotoFiles p(r.tmp.path() + "/photos");
        QVERIFY(p.has("phone1", "v1"));
    }
    void firstEverSignInStoresUidAndKeepsData()
    {
        Rig r;
        FakeHttpClient acc, http;
        auto s = makeSession(acc);
        auto e = makeEngine(r, *s, http);
        r.catches->save(mk("boat1", 100));
        r.sync->markCatchSynced("boat1", 100);
        r.sync->setValue("lastCatchPull", "2026-12-01T00:00:00Z");
        signIn(*s, acc);
        QCOMPARE(r.sync->value("uid"), QStringLiteral("uid-1"));
        QVERIFY(r.sync->pendingCatches().isEmpty()); // not made unsent
        QCOMPARE(r.sync->value("lastCatchPull"), QStringLiteral("2026-12-01T00:00:00Z"));
    }
    void otherUidResets()
    {
        Rig r;
        FakeHttpClient acc, http;
        auto s = makeSession(acc);
        auto e = makeEngine(r, *s, http);
        seedOtherAccount(r, "uid-old");
        QSignalSpy changed(r.log.get(), &CatchLog::catchesChanged);
        signIn(*s, acc);
        QVERIFY(!r.catches->get("phone1").has_value());
        QVERIFY(!r.catches->get("phone2").has_value()); // deleted outright, tombstones too
        QVERIFY(r.catches->get("boat1").has_value());
        QCOMPARE(pendingIds(r), QStringList{"boat1"});
        QVERIFY(r.sync->remotePoints().isEmpty());
        QCOMPARE(r.sync->value("lastCatchPull"), QString());
        QCOMPARE(r.sync->value("lastTrackPull"), QString());
        QCOMPARE(r.sync->value("clearedBefore"), QString());
        QCOMPARE(r.sync->value("uid"), QStringLiteral("uid-1"));
        QVERIFY(!r.sync->uploadedTo(r.tracks->list().first().id).has_value());
        PhotoFiles p(r.tmp.path() + "/photos");
        QVERIFY(!p.has("phone1", "v1"));
        QVERIFY(!p.has("phone2", "v2"));
        QVERIFY(!QDir(r.tmp.path() + "/photos/phone1").exists());
        QVERIFY(changed.count() >= 1); // CatchLog::reload()
        QVERIFY(r.log->live().size() == 1);
    }
    void restoredSessionWithOtherUidResetsOnFirstPass()
    {
        Rig r;
        FakeHttpClient acc, http;
        auto s = makeSession(acc);
        signIn(*s, acc); // signed in before the engine exists: no signedIn signal reaches it (a restored session)
        seedOtherAccount(r, "uid-old");
        auto e = makeEngine(r, *s, http);
        QCOMPARE(r.sync->value("uid"), QStringLiteral("uid-old"));
        e->syncNow(); // the pass fails at the first touch: unscripted
        QVERIFY(!r.catches->get("phone1").has_value());
        QVERIFY(!r.catches->get("phone2").has_value());
        QCOMPARE(pendingIds(r), QStringList{"boat1"});
        QVERIFY(r.sync->remotePoints().isEmpty());
        QCOMPARE(r.sync->value("lastCatchPull"), QString());
        QCOMPARE(r.sync->value("lastTrackPull"), QString());
        QCOMPARE(r.sync->value("clearedBefore"), QString());
        QVERIFY(!r.sync->uploadedTo(r.tracks->list().first().id).has_value());
        QCOMPARE(r.sync->value("uid"), QStringLiteral("uid-1"));
    }
    void resetFinishesBeforeTheFirstRequest()
    {
        Rig r;
        FakeHttpClient acc, http;
        auto s = makeSession(acc);
        seedOtherAccount(r, "uid-old");
        // The first call of the new account's pass: the account switch must already be done.
        int phoneRows = -1;
        QString uidAtFirstSend;
        struct Probe : HttpClient {
            FakeHttpClient& in;
            std::function<void()> on;
            explicit Probe(FakeHttpClient& i) : in(i) {}
            void send(const HttpRequest& q, std::function<void(HttpGetter::Reply)> d) override
            {
                if (on) on();
                in.send(q, std::move(d));
            }
        } probe(http);
        auto e2 = makeEngine(r, *s, probe);
        probe.on = [&] {
            if (phoneRows < 0) {
                phoneRows = r.catches->get("phone1").has_value() ? 1 : 0;
                uidAtFirstSend = r.sync->value("uid");
            }
        };
        signIn(*s, acc);
        QCOMPARE(phoneRows, 0);
        QCOMPARE(uidAtFirstSend, QStringLiteral("uid-1"));
    }
    void interruptedResetIsRedone()
    {
        Rig r;
        FakeHttpClient acc, http;
        auto s = makeSession(acc);
        auto e = makeEngine(r, *s, http);
        // What a power cut leaves after some steps: the old uid is still stored, so the reset is not done.
        seedOtherAccount(r, "uid-old");
        r.sync->deleteCatchesNotFrom(kBoat);
        r.catches->save(mk("phone3", 100, "Coho", "phone")); // a row the first run had not reached yet
        r.sync->clearRemote();
        r.sync->setValue("lastCatchPull", "");
        signIn(*s, acc);
        QVERIFY(!r.catches->get("phone3").has_value());
        QCOMPARE(pendingIds(r), QStringList{"boat1"});
        QCOMPARE(r.sync->value("clearedBefore"), QString());
        QCOMPARE(r.sync->value("uid"), QStringLiteral("uid-1"));
    }
    void switchDropsOwnPhotoFields()
    {
        Rig r;
        FakeHttpClient acc, http;
        auto s = makeSession(acc);
        auto e = makeEngine(r, *s, http);
        Catch b = mk("boatp", 100);
        b.hasPhoto = true;
        b.photoVersion = "v9";
        b.photoRemoved = "v3";
        r.catches->save(b);
        r.sync->markCatchSynced("boatp", 100);
        r.sync->setValue("uid", "uid-old");
        r.sync->setValue("photoTries:phone9:v1", "5");
        r.sync->setValue("photoMiss:phone9:v1", "5");
        PhotoFiles p(r.tmp.path() + "/photos");
        QVERIFY(p.write("boatp", "v9", kJpeg));
        userExists(http);
        deviceNew(http);
        http.expect("POST", kUser + ":runQuery", rowsReply({}));
        http.expect("POST", kBase + ":commit", reply(200));
        http.expect("POST", kUser + ":runQuery", rowsReply({}));
        signIn(*s, acc);
        const Catch after = *r.catches->get("boatp");
        QVERIFY(!after.hasPhoto);
        QCOMPARE(after.photoVersion, QString());
        QCOMPARE(after.photoRemoved, QString());
        QVERIFY(!p.has("boatp", "v9"));
        QCOMPARE(r.sync->value("photoTries:phone9:v1"), QString());
        QCOMPARE(r.sync->value("photoMiss:phone9:v1"), QString());
        const auto cs = commits(http);
        QCOMPARE(cs.size(), 1);
        const QJsonObject f = cs[0]["writes"].toArray()[0].toObject()["update"].toObject()["fields"].toObject();
        QVERIFY(f["photoVersion"].toObject().contains("nullValue"));
        QVERIFY(f["photoRemoved"].toObject().contains("nullValue"));
        QVERIFY(!f.contains("photoVersion") || !f["photoVersion"].toObject().contains("stringValue"));
    }
    // The UI binds pending, which notifies with statusChanged: a catch edit must emit it.
    void pendingFollowsCatchEdits()
    {
        Rig r;
        FakeHttpClient acc, http;
        auto s = makeSession(acc);
        auto e = makeEngine(r, *s, http);
        QSignalSpy spy(e.get(), &SyncEngine::statusChanged);
        r.catches->save(mk("c1", 100));
        emit r.log->edited();
        QCOMPARE(spy.count(), 1);
        QCOMPARE(e->pending(), 1);
    }
    void phoneSummaryCountsAndSpans()
    {
        Rig r;
        FakeHttpClient acc, http;
        auto s = makeSession(acc);
        auto e = makeEngine(r, *s, http);
        QCOMPARE(e->phoneSummary().value("count").toInt(), 0);
        r.sync->addRemotePoints({{"phone-1", 1'700'000'200, 47.0, -122.0}, {"phone-1", 1'700'000'000, 47.0, -122.0}});
        const QVariantMap m = e->phoneSummary();
        QCOMPARE(m.value("count").toInt(), 2);
        QCOMPARE(m.value("firstMs").toLongLong(), 1'700'000'000'000);
        QCOMPARE(m.value("lastMs").toLongLong(), 1'700'000'200'000);
        QCOMPARE(e->remotePoints().size(), 2);
    }
    void pendingForSignOutCounts()
    {
        Rig r;
        FakeHttpClient acc, http;
        auto s = makeSession(acc);
        auto e = makeEngine(r, *s, http);
        QCOMPARE(e->pendingForSignOut(), 0);
        r.catches->save(mk("c1", 100)); // unsent
        r.catches->save(mk("c2", 100));
        r.sync->markCatchSynced("c2", 100); // sent
        seedTrack(r, 3, 1'700'000'000);     // 3 points never uploaded
        QCOMPARE(e->pendingForSignOut(), 4);
        QCOMPARE(e->pendingForSignOut(), r.sync->pendingCount());
    }

    // Spec 6.3, 6.4, 6.8: power period, catch window, offline and failed rules.
    void onPowerPeriodIsOneMinute()
    {
        Rig r;
        FakeHttpClient acc, http;
        auto s = makeSession(acc);
        signIn(*s, acc);
        quietPass(http, true);
        auto e = makeEngine(r, *s, http);
        e->setOnPower(true);
        e->syncNow();
        QCOMPARE(e->periodicIntervalMs(), 60'000);
        e->setOnPower(false);
        QCOMPARE(e->periodicIntervalMs(), 900'000);
    }
    void powerOnRunsStalePass()
    {
        for (const int gap : {120'000, 30'000}) {
            Rig r;
            FakeHttpClient acc, http;
            auto s = makeSession(acc);
            signIn(*s, acc);
            quietPass(http, true);
            auto e = makeEngine(r, *s, http);
            e->syncNow();
            m_now += gap;
            e->setOnPower(true);
            QCOMPARE(e->pendingDelayMs(), gap == 120'000 ? 0 : -1);
        }
    }
    void offlineDropsToFifteen()
    {
        Rig r;
        FakeHttpClient acc, http;
        auto s = makeSession(acc);
        signIn(*s, acc);
        http.expect("GET", kUser, offlineReply());
        auto e = makeEngine(r, *s, http);
        e->setOnPower(true);
        emit r.log->created("c1");
        e->syncNow();
        QCOMPARE(e->status(), QStringLiteral("Offline"));
        QCOMPARE(e->periodicIntervalMs(), 900'000);
        QCOMPARE(e->pendingDelayMs(), -1);
        QVERIFY(e->windowUntilMs() > m_now); // the window keeps its wall-clock end
    }
    void windowResumesAfterOfflineWhenTimeLeft()
    {
        Rig r;
        FakeHttpClient acc, http;
        auto s = makeSession(acc);
        signIn(*s, acc);
        http.expect("GET", kUser, offlineReply());
        quietPass(http, true);
        auto e = makeEngine(r, *s, http);
        emit r.log->created("c1");
        e->syncNow();
        m_now += 60'000;
        e->syncNow();
        QCOMPARE(e->pendingDelayMs(), 30'000);
    }
    void failureBackoffBeatsWindowAndPower()
    {
        Rig r;
        FakeHttpClient acc, http;
        auto s = makeSession(acc);
        signIn(*s, acc);
        http.expect("GET", kUser, reply(500));
        auto e = makeEngine(r, *s, http);
        e->setOnPower(true);
        emit r.log->created("c1");
        e->syncNow();
        QCOMPARE(e->pendingDelayMs(), 60'000);
        QCOMPARE(e->periodicIntervalMs(), 900'000);
    }
    void failingAccountWithWindowNeverFasterThanBackoff()
    {
        Rig r;
        FakeHttpClient acc, http;
        auto s = makeSession(acc);
        signIn(*s, acc);
        for (int i = 0; i < 4; ++i)
            http.expect("GET", kUser, reply(500));
        auto e = makeEngine(r, *s, http);
        e->setOnPower(true);
        emit r.log->created("c1");
        e->syncNow();
        QCOMPARE(e->pendingDelayMs(), 60'000);
        e->triggerScheduled();
        QCOMPARE(e->pendingDelayMs(), 120'000);
        e->triggerScheduled();
        QCOMPARE(e->pendingDelayMs(), 240'000);
        QCOMPARE(http.sent.size(), 3); // one call per pass, no App Check refresh storm
    }
    void fishTapStartsWindow()
    {
        Rig r;
        FakeHttpClient acc, http;
        auto s = makeSession(acc);
        signIn(*s, acc);
        quietPass(http, true);
        auto e = makeEngine(r, *s, http);
        QCOMPARE(e->windowUntilMs(), qint64(0));
        emit r.log->created("c1");
        QCOMPARE(e->windowUntilMs(), m_now + 600'000);
        e->syncNow();
        QCOMPARE(e->pendingDelayMs(), 30'000);
    }
    void windowEnds()
    {
        Rig r;
        FakeHttpClient acc, http;
        auto s = makeSession(acc);
        signIn(*s, acc);
        quietPass(http, true);
        auto e = makeEngine(r, *s, http);
        emit r.log->created("c1");
        m_now += 600'000;
        e->syncNow();
        QCOMPARE(e->pendingDelayMs(), -1);
    }
    void pulledNewCatchStartsWindow()
    {
        Rig r;
        FakeHttpClient acc, http;
        auto s = makeSession(acc);
        signIn(*s, acc);
        userExists(http);
        deviceNew(http);
        http.expect("POST", kUser + ":runQuery", rowsReply({remoteDoc(mk("n", 100, "Coho", "phone"), "2026-12-06T10:00:00Z")}));
        http.expect("POST", kUser + ":runQuery", rowsReply({}));
        auto e = makeEngine(r, *s, http);
        e->syncNow();
        QCOMPARE(e->windowUntilMs(), m_now + 600'000);
        QCOMPARE(e->pendingDelayMs(), 30'000);
    }
    void pulledEditNoWindow()
    {
        Rig r;
        FakeHttpClient acc, http;
        auto s = makeSession(acc);
        signIn(*s, acc);
        userExists(http);
        deviceNew(http);
        r.catches->save(mk("a", 100, "Coho", "phone"));
        r.sync->markCatchSynced("a", 100);
        http.expect("POST", kUser + ":runQuery", rowsReply({remoteDoc(mk("a", 200, "Chinook", "phone"), "2026-12-06T10:00:00Z")}));
        http.expect("POST", kUser + ":runQuery", rowsReply({}));
        auto e = makeEngine(r, *s, http);
        e->syncNow();
        QCOMPARE(r.catches->get("a")->species, QStringLiteral("Chinook"));
        QCOMPARE(e->windowUntilMs(), qint64(0));
        QCOMPARE(e->pendingDelayMs(), -1);
    }
    void signOutEndsWindow()
    {
        Rig r;
        FakeHttpClient acc, http;
        auto s = makeSession(acc);
        signIn(*s, acc);
        auto e = makeEngine(r, *s, http);
        emit r.log->created("c1");
        QVERIFY(e->windowUntilMs() > 0);
        s->signOut();
        QCOMPARE(e->windowUntilMs(), qint64(0));
    }
    void periodicTimeoutRunsLightScheduledPass()
    {
        Rig r;
        FakeHttpClient acc, http;
        auto s = makeSession(acc);
        signIn(*s, acc);
        quietPass(http, true);
        auto e = makeEngine(r, *s, http);
        e->setOnPower(true);
        e->syncNow();
        QVERIFY(e->lastPassFull());
        http.sent.clear();
        lightPass(http);
        QMetaObject::invokeMethod(&e->periodicTimerForTest(), "timeout"); // same m_now: a scheduled pass is light, syncNow would be full
        QVERIFY(!e->lastPassFull());
        QVERIFY(http.allUsed());
    }
    void periodicRestartsAtPassEnd()
    {
        Rig r;
        FakeHttpClient acc, http;
        auto s = makeSession(acc);
        signIn(*s, acc);
        quietPass(http, true);
        quietPass(http, false);
        auto e = makeEngine(r, *s, http);
        e->setOnPower(true);
        e->syncNow();
        QVERIFY(e->periodicTimerForTest().remainingTime() > 55'000);
        QVERIFY(e->periodicTimerForTest().remainingTime() <= 61'000);
        e->setOnPower(false);
        e->syncNow();
        QVERIFY(e->periodicTimerForTest().remainingTime() > 895'000);
        QVERIFY(e->periodicTimerForTest().remainingTime() <= 901'000);
    }
    void powerOnAfterFailureDoesNotSchedule()
    {
        Rig r;
        FakeHttpClient acc, http;
        auto s = makeSession(acc);
        signIn(*s, acc);
        http.expect("GET", kUser, reply(500));
        auto e = makeEngine(r, *s, http);
        e->syncNow();
        QCOMPARE(e->pendingDelayMs(), 60'000);
        m_now += 120'000;
        e->setOnPower(true);
        QCOMPARE(e->pendingDelayMs(), 60'000);
    }
    void batteryPeriodicPassIsFull()
    {
        Rig r;
        FakeHttpClient acc, http;
        auto s = makeSession(acc);
        signIn(*s, acc);
        quietPass(http, true);
        auto e = makeEngine(r, *s, http);
        e->syncNow();
        m_now += SyncEngine::kPeriodMs; // the periodic timer fires 15 minutes after the pass ended
        quietPass(http, false);
        e->triggerScheduled();
        QVERIFY(e->lastPassFull());
        QVERIFY(http.allUsed());
    }
    // Spec 6.2, 6.5, 6.7: the sheet hold, its 2 minute cap, and network up.
    void heldEditsSendNothing()
    {
        Rig r;
        FakeHttpClient acc, http;
        auto s = makeSession(acc);
        signIn(*s, acc);
        quietPass(http, true);
        auto e = makeEngine(r, *s, http);
        e->triggerScheduled(); // the start-up pass
        http.sent.clear();
        r.log->setSheetOpen(true);
        QVERIFY(e->held());
        emit r.log->edited();
        e->triggerScheduled();
        QVERIFY(http.sent.isEmpty());
        QMetaObject::invokeMethod(&e->periodicTimerForTest(), "timeout");
        QVERIFY(http.sent.isEmpty());
    }
    void closeRunsAtOnce()
    {
        Rig r;
        FakeHttpClient acc, http;
        auto s = makeSession(acc);
        signIn(*s, acc);
        quietPass(http, true);
        auto e = makeEngine(r, *s, http);
        e->triggerScheduled();
        http.sent.clear();
        r.log->setSheetOpen(true);
        emit r.log->edited();
        e->triggerScheduled();
        QVERIFY(http.sent.isEmpty());
        r.log->setSheetOpen(false);
        QVERIFY(!e->held());
        QCOMPARE(e->holdCapRemainingMs(), -1);
        QCOMPARE(e->pendingDelayMs(), 0);
        lightPass(http);
        e->triggerScheduled();
        QCOMPARE(http.sent.size(), 2);
        QVERIFY(http.allUsed());
    }
    void capRunsOnePass()
    {
        Rig r;
        FakeHttpClient acc, http;
        auto s = makeSession(acc);
        signIn(*s, acc);
        quietPass(http, true);
        auto e = makeEngine(r, *s, http);
        e->triggerScheduled();
        http.sent.clear();
        r.log->setSheetOpen(true);
        // A coarse QTimer may report up to 5% over its interval.
        QVERIFY(e->holdCapRemainingMs() > SyncEngine::kHoldCapMs * 95 / 100);
        QVERIFY(e->holdCapRemainingMs() <= SyncEngine::kHoldCapMs * 105 / 100);
        emit r.log->edited();
        e->triggerScheduled();
        QVERIFY(http.sent.isEmpty());
        lightPass(http);
        e->holdCapReached();
        QCOMPARE(http.sent.size(), 2); // one pass at once
        QVERIFY(!e->held());
        QVERIFY(r.log->sheetOpen());
        http.sent.clear();
        lightPass(http);
        emit r.log->edited();
        e->triggerScheduled();
        QCOMPARE(http.sent.size(), 2); // normal triggers again, the sheet still open
        QVERIFY(http.allUsed());
    }
    void fishTapWithSheetOpenRestartsCap()
    {
        Rig r;
        FakeHttpClient acc, http;
        auto s = makeSession(acc);
        signIn(*s, acc);
        quietPass(http, true);
        auto e = makeEngine(r, *s, http);
        e->triggerScheduled();
        http.sent.clear();
        r.log->setSheetOpen(true);
        e->holdCapReached();
        QVERIFY(!e->held());
        http.sent.clear();
        // A Fish tap with the sheet already open: setSheetOpen(true) is a no-op, created fires.
        emit r.log->created(QStringLiteral("c2"));
        emit r.log->edited();
        e->triggerScheduled();
        QVERIFY(http.sent.isEmpty()); // held again: the new catch is not pushed bare
        QVERIFY(e->held());
        QVERIFY(e->holdCapRemainingMs() > SyncEngine::kHoldCapMs * 95 / 100);
    }
    void pinSwitchKeepsCap()
    {
        Rig r;
        FakeHttpClient acc, http;
        auto s = makeSession(acc);
        signIn(*s, acc);
        auto e = makeEngine(r, *s, http);
        r.log->setSheetOpen(true);
        const int before = e->holdCapRemainingMs();
        QVERIFY(before > 0);
        QTest::qWait(30);
        r.log->setSheetOpen(true); // a pin tap switching catches keeps the sheet open
        const int after = e->holdCapRemainingMs();
        QVERIFY(after > 0);
        QVERIFY(after < before); // not restarted
        e->holdCapReached();
        QVERIFY(!e->held()); // one cap releases it
    }
    void syncNowNotHeld()
    {
        Rig r;
        FakeHttpClient acc, http;
        auto s = makeSession(acc);
        signIn(*s, acc);
        quietPass(http, true);
        auto e = makeEngine(r, *s, http);
        r.log->setSheetOpen(true);
        QVERIFY(e->held());
        e->syncNow();
        QCOMPARE(http.sent.size(), 6);
        QVERIFY(e->lastPassFull());
        QVERIFY(http.allUsed());
    }
    void syncNowQueuedDuringPassNotHeld()
    {
        Rig r;
        FakeHttpClient acc;
        DeferHttp http;
        auto s = makeSession(acc);
        signIn(*s, acc);
        quietPass(http.inner, true);
        auto e = makeEngine(r, *s, http);
        e->syncNow();
        QVERIFY(e->running());
        r.log->setSheetOpen(true);
        e->syncNow(); // queued behind the running pass
        quietPass(http.inner, false);
        http.pump();
        QVERIFY(!e->running());
        QVERIFY(http.inner.allUsed()); // the queued Sync now ran while held
    }
    void queuedTriggerWaitsWhileHeld()
    {
        Rig r;
        FakeHttpClient acc;
        DeferHttp http;
        auto s = makeSession(acc);
        signIn(*s, acc);
        quietPass(http.inner, true);
        auto e = makeEngine(r, *s, http);
        e->syncNow();
        QVERIFY(e->running());
        r.log->setSheetOpen(true);
        emit r.log->edited(); // queued behind the running pass
        http.pump(); // the running pass finishes
        QVERIFY(!e->running());
        QVERIFY(!http.holding()); // the queued one did not start
        QCOMPARE(http.inner.sent.size(), 6);
        r.log->setSheetOpen(false);
        QCOMPARE(e->pendingDelayMs(), 0);
    }
    void networkUpRunsAFullPass()
    {
        Rig r;
        FakeHttpClient acc, http;
        auto s = makeSession(acc);
        signIn(*s, acc);
        quietPass(http, true);
        auto e = makeEngine(r, *s, http);
        e->triggerScheduled();
        e->networkUp();
        QCOMPARE(e->pendingDelayMs(), 0);
        quietPass(http, false);
        e->triggerScheduled();
        QVERIFY(e->lastPassFull()); // a light pass otherwise: same m_now as the last full one
        QVERIFY(http.allUsed());
    }
    void networkUpWaitsForClose()
    {
        // Fish tap while offline, then the hotspot comes up with the sheet still open.
        Rig r;
        FakeHttpClient acc, http;
        auto s = makeSession(acc);
        signIn(*s, acc);
        http.expect("GET", kUser, offlineReply());
        auto e = makeEngine(r, *s, http);
        e->triggerScheduled();
        QCOMPARE(e->status(), QStringLiteral("Offline"));
        http.sent.clear();
        r.log->setSheetOpen(true);
        emit r.log->created("c1");
        emit r.log->edited();
        e->networkUp();
        e->triggerScheduled();
        QVERIFY(http.sent.isEmpty());
        r.log->setSheetOpen(false);
        QCOMPARE(e->pendingDelayMs(), 0);
        quietPass(http, true);
        e->triggerScheduled();
        QVERIFY(e->lastPassFull());
        const QStringList sq = seq(http);
        QVERIFY(sq.contains("PATCH " + kUser + "?updateMask.fieldPaths=lastSeenAt"));
        QCOMPARE(sq.count("POST " + kUser + ":runQuery"), 2); // catch query and track query
        QVERIFY(http.allUsed());
    }
    void signOutClearsCap()
    {
        Rig r;
        FakeHttpClient acc, http;
        auto s = makeSession(acc);
        signIn(*s, acc);
        auto e = makeEngine(r, *s, http);
        r.log->setSheetOpen(true);
        QVERIFY(e->holdCapRemainingMs() > 0);
        e->holdCapReached();
        QVERIFY(!e->held());
        s->signOut();
        QCOMPARE(e->holdCapRemainingMs(), -1);
        QVERIFY(e->held()); // capReached cleared: the open sheet holds again
    }
};

QTEST_GUILESS_MAIN(TstSyncEngine)
#include "tst_syncengine.moc"
