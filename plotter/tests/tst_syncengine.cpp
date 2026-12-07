#include "FakeHttpClient.h"
#include "core/AccountSession.h"
#include "core/Catches.h"
#include "core/Settings.h"
#include "core/Store.h"
#include "core/SyncEngine.h"
#include "core/SyncStore.h"
#include "core/Tracks.h"
#include "core/VesselModel.h"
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

HttpGetter::Reply reply(int status, const QJsonObject& o = {})
{
    HttpGetter::Reply r;
    r.status = status;
    r.body = QJsonDocument(o).toJson(QJsonDocument::Compact);
    return r;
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
    void userExists(FakeHttpClient& http, qint64 cleared = 0)
    {
        http.expect("GET", kUser, reply(200, {{"fields", QJsonObject{{"trackClearedBefore", QJsonObject{{"integerValue", QString::number(cleared)}}}}}}));
        http.expect("PATCH", kUser + "?updateMask.fieldPaths=lastSeenAt", reply(200));
    }
    void deviceNew(FakeHttpClient& http)
    {
        http.expect("GET", kDevice, reply(404));
        http.expect("PATCH", kDevice, reply(200));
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
        auto e = makeEngine(r, *s, http);
        e->syncNow();
        const QStringList got = seq(http);
        QCOMPARE(got.size(), 4);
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
        userExists(http);
        auto e = makeEngine(r, *s, http);
        e->syncNow();
        QCOMPARE(http.sent.size(), 4);
        e->syncNow();
        QCOMPARE(seq(http).mid(4), (QStringList{"GET " + kUser, "PATCH " + kUser + "?updateMask.fieldPaths=lastSeenAt"}));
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
        auto e = makeEngine(r, *s, http);
        e->syncNow();
        QCOMPARE(http.sent.size(), 4);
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
        e->triggerScheduled();
        QCOMPARE(seq(http).last().left(5), QStringLiteral("PATCH"));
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
        userExists(http);
        deviceNew(http);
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
        auto e = makeEngine(r, *s, http);
        e->triggerScheduled(); // the start-up pass queued by the constructor
        http.sent.clear();
        emit r.log->edited();
        emit r.log->edited();
        emit r.log->edited();
        QCOMPARE(e->pendingDelayMs(), 2000);
        QVERIFY(http.sent.isEmpty());
        userExists(http);
        e->triggerScheduled();
        QCOMPARE(http.sent.size(), 2); // one pass, not three
        QCOMPARE(e->pendingDelayMs(), -1);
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
        signIn(*s, acc);
        QCOMPARE(http.sent.size(), 4);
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
        auto e = makeEngine(r, *s, http);
        e->syncNow();
        QCOMPARE(http.sent.size(), 4);
        s->signOut();
        userExists(http);
        deviceNew(http);
        signIn(*s, acc); // a pass runs on sign-in
        QCOMPARE(http.sent.size(), 8);
        QVERIFY(seq(http)[6].startsWith("GET " + kDevice));
        QVERIFY(seq(http)[7].startsWith("PATCH " + kDevice));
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
};

QTEST_GUILESS_MAIN(TstSyncEngine)
#include "tst_syncengine.moc"
