// The account sync against wa-creel's real Firestore and Storage rules, in the Firebase emulators.
// Skipped unless CM_FIREBASE_EMULATOR=1; plotter/tools/sync-emulator-test.sh starts the emulators and runs it.
// The engine and the session run unchanged: EmulatorHttp sends their requests to localhost (auth 9099,
// firestore 8085, storage 9199) and answers the two Google calls the emulators do not have (the device-code
// sign-in and the App Check function) with fixed test replies. The test also acts as the phone: it writes the
// docs the way wa-creel's web app does (static/js/firebase-remote.js, on-water/sync-core.js), with the same
// account and another deviceId. The slots share one emulator run and run in order.
#include "core/AccountSession.h"
#include "core/Catches.h"
#include "core/HttpClient.h"
#include "core/PhotoFiles.h"
#include "core/Settings.h"
#include "core/Store.h"
#include "core/SyncEngine.h"
#include "core/SyncStore.h"
#include "core/Tracks.h"
#include "core/VesselModel.h"
#include <QDateTime>
#include <QEventLoop>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QTimeZone>
#include <QUuid>
#include <QtTest>
#include <cmath>

namespace {
const QString kProject = QStringLiteral("demo-wa-creel");
const QString kApiKey = QStringLiteral("fake-api-key");
const QString kBucket = QStringLiteral("demo-wa-creel.appspot.com");
const QString kFunction = QStringLiteral("http://app-check.test/plotter_app_check");
const QString kBoat = QStringLiteral("5d1f3c2a-8b4e-4f6a-9c7d-0e1f2a3b4c5d");
const QString kPhone = QStringLiteral("9a8b7c6d-5e4f-4a3b-8c2d-1e0f9a8b7c6d");
const QByteArray kAuthHost = "http://localhost:9099";
const QByteArray kFirestoreHost = "http://localhost:8085";
const QByteArray kStorageHost = "http://localhost:9199";
const QString kDocs = QStringLiteral("http://localhost:8085/v1/projects/demo-wa-creel/databases/(default)/documents");
const QByteArray kJpeg("\xFF\xD8\xFF\xE0\x00\x10JFIF\x00\x01\x01\x00\x00\x01\x00\x01\x00\x00\xFF\xD9", 22);

QByteArray b64url(const QByteArray& b) { return b.toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals); }

// An unsigned Google ID token: the Auth emulator reads its claims without checking a signature.
QString fakeGoogleIdToken()
{
    const qint64 now = QDateTime::currentSecsSinceEpoch();
    const QJsonObject claims{{"iss", "https://accounts.google.com"}, {"aud", "test-client"}, {"sub", "boat-test-sub"},
        {"email", "angler@example.com"}, {"email_verified", true}, {"iat", now}, {"exp", now + 3600}};
    return QString::fromLatin1(b64url(R"({"alg":"none","typ":"JWT"})") + "."
        + b64url(QJsonDocument(claims).toJson(QJsonDocument::Compact)) + ".");
}

HttpGetter::Reply jsonReply(const QJsonObject& o)
{
    HttpGetter::Reply r;
    r.status = 200;
    r.body = QJsonDocument(o).toJson(QJsonDocument::Compact);
    return r;
}

// Sends the engine's and the session's production URLs to the emulators. Every refusal is printed with its body.
class EmulatorHttp : public HttpClient {
public:
    // Requests counted by kind since the last resetCounts(): document GET, runQuery, PATCH or commit, other.
    struct Counts { int get = 0, query = 0, write = 0, other = 0; };
    Counts counts;
    void resetCounts() { counts = {}; }

    void send(const HttpRequest& req, std::function<void(HttpGetter::Reply)> done) override
    {
        const QString host = req.url.host();
        if (host == QStringLiteral("firestore.googleapis.com")) {
            const QString path = req.url.path();
            if (path.endsWith(QStringLiteral(":runQuery"))) ++counts.query;
            else if (req.method == "PATCH" || path.endsWith(QStringLiteral(":commit"))) ++counts.write;
            else if (req.method == "GET") ++counts.get;
            else ++counts.other;
        } else {
            ++counts.other;
        }
        if (host == QStringLiteral("oauth2.googleapis.com")) {
            if (req.url.path() == QStringLiteral("/device/code"))
                return done(jsonReply({{"device_code", "dc"}, {"user_code", "TEST-CODE"},
                    {"verification_url", "https://www.google.com/device"}, {"expires_in", 1800}, {"interval", 5}}));
            return done(jsonReply({{"id_token", fakeGoogleIdToken()}, {"refresh_token", "google-refresh"}, {"expires_in", 3600}}));
        }
        if (req.url == QUrl(kFunction))
            return done(jsonReply({{"token", "emulator-dummy-app-check"},
                {"expiresAt", double(QDateTime::currentMSecsSinceEpoch() + 3'600'000)}}));
        QByteArray enc = req.url.toEncoded();
        auto swap = [&](const QByteArray& from, const QByteArray& to) {
            if (enc.startsWith(from))
                enc = to + enc.mid(from.size());
        };
        swap("https://identitytoolkit.googleapis.com", kAuthHost + "/identitytoolkit.googleapis.com");
        swap("https://securetoken.googleapis.com", kAuthHost + "/securetoken.googleapis.com");
        swap("https://firestore.googleapis.com", kFirestoreHost);
        swap("https://firebasestorage.googleapis.com", kStorageHost);
        if (!enc.startsWith("http://localhost:")) {
            qWarning().noquote() << "Not an emulator URL:" << enc;
            HttpGetter::Reply r;
            r.error = QStringLiteral("not an emulator URL");
            return done(r);
        }
        HttpRequest out = req;
        out.url = QUrl::fromEncoded(enc);
        const QByteArray method = req.method;
        m_real.send(out, [method, enc, done = std::move(done)](HttpGetter::Reply r) {
            if (r.status >= 400 || r.status == 0)
                qWarning().noquote() << "HTTP" << r.status << method << enc << ":" << r.body.left(600) << r.error;
            done(std::move(r));
        });
    }

private:
    QtHttpClient m_real;
};

QJsonObject jsFields(const QJsonObject& o);

// The phone's typed values, as the Firestore JS SDK encodes them: a safe integer is an integerValue.
QJsonObject jsValue(const QJsonValue& v)
{
    switch (v.type()) {
    case QJsonValue::Null: return {{"nullValue", QJsonValue::Null}};
    case QJsonValue::Bool: return {{"booleanValue", v.toBool()}};
    case QJsonValue::String: return {{"stringValue", v.toString()}};
    case QJsonValue::Double: {
        const double d = v.toDouble();
        if (std::floor(d) == d && std::abs(d) <= 9007199254740991.0)
            return {{"integerValue", QString::number(qint64(d))}};
        return {{"doubleValue", d}};
    }
    case QJsonValue::Array: {
        QJsonArray vals;
        for (const QJsonValue& x : v.toArray())
            vals.append(jsValue(x));
        return {{"arrayValue", QJsonObject{{"values", vals}}}};
    }
    case QJsonValue::Object: return {{"mapValue", QJsonObject{{"fields", jsFields(v.toObject())}}}};
    default: return {{"nullValue", QJsonValue::Null}};
    }
}

QJsonObject jsFields(const QJsonObject& o)
{
    QJsonObject f;
    for (auto it = o.begin(); it != o.end(); ++it)
        f[it.key()] = jsValue(it.value());
    return f;
}
} // namespace

class TstSyncEmulator : public QObject {
    Q_OBJECT
    QTemporaryDir m_tmp;
    std::unique_ptr<Store> m_db;
    std::unique_ptr<Settings> m_settings;
    std::unique_ptr<CatchStore> m_catches;
    std::unique_ptr<SyncStore> m_sync;
    std::unique_ptr<TrackStore> m_tracks;
    VesselModel m_vessel;
    std::unique_ptr<CatchLog> m_log;
    EmulatorHttp m_http;
    QtHttpClient m_phoneHttp;
    AccountTarget m_target;
    std::unique_ptr<AccountSession> m_session;
    std::unique_ptr<SyncEngine> m_engine;
    QString m_uid, m_phoneToken;
    qint64 m_t0 = 0;           // epoch seconds: the start of the boat's 1500 point track
    qint64 m_trackId = 0;

    // ---- the phone and the checks: plain REST calls with the phone's token, waited for in place ----
    HttpGetter::Reply rest(const QByteArray& method, const QString& url, const QByteArray& body = {},
        const QByteArray& contentType = "application/json", const QByteArray& auth = {}) // auth "-": none
    {
        HttpRequest r;
        r.method = method;
        r.url = QUrl(url);
        if (auth != "-")
            r.headers.insert("authorization", auth.isEmpty() ? "Bearer " + m_phoneToken.toUtf8() : auth);
        if (!body.isEmpty())
            r.headers.insert("content-type", contentType);
        r.body = body;
        HttpGetter::Reply out;
        QEventLoop loop;
        bool got = false;
        m_phoneHttp.send(r, [&](HttpGetter::Reply rep) {
            out = std::move(rep);
            got = true;
            loop.quit();
        });
        if (!got)
            loop.exec();
        if (out.status >= 400 || out.status == 0)
            qWarning().noquote() << "Phone HTTP" << out.status << method << url << ":" << out.body.left(600) << out.error;
        return out;
    }
    QString name(const QString& rel) const
    {
        return QStringLiteral("projects/%1/databases/(default)/documents/users/%2%3").arg(kProject, m_uid, rel);
    }
    QString url(const QString& rel) const { return kDocs + "/users/" + m_uid + rel; }
    // One commit as the phone; the status code.
    int phoneCommit(const QJsonArray& writes)
    {
        return rest("POST", kDocs + ":commit", QJsonDocument(QJsonObject{{"writes", writes}}).toJson(QJsonDocument::Compact)).status;
    }
    // remote.putCatch: setDoc (no merge) of toRemoteCatch(rec) plus serverUpdatedAt = serverTimestamp().
    int phonePutCatch(const QJsonObject& remote)
    {
        return phoneCommit({QJsonObject{{"update", QJsonObject{{"name", name("/catches/" + remote["id"].toString())}, {"fields", jsFields(remote)}}},
            {"updateTransforms", QJsonArray{QJsonObject{{"fieldPath", "serverUpdatedAt"}, {"setToServerValue", "REQUEST_TIME"}}}}}});
    }
    // sync-core toRemoteCatch for a live catch: every REMOTE_FIELDS key (missing ones null), deleted false.
    static QJsonObject phoneLiveCatch(const QString& id, qint64 now, const QJsonObject& set)
    {
        QJsonObject c{{"id", id}, {"time", QDateTime::fromMSecsSinceEpoch(now, QTimeZone::UTC).toString(Qt::ISODateWithMs)},
            {"lat", 47.91234}, {"lon", -122.40567}, {"accuracy", 8}, {"species", "Coho"}, {"outcome", QJsonValue::Null},
            {"hasPhoto", false}, {"deviceId", kPhone}, {"updatedAt", double(now)}, {"photoVersion", QJsonValue::Null},
            {"model", QJsonObject{{"areaId", "possession-bar"}, {"score", 0.82}, {"state", "good"}, {"modelTime", "2026-12-07T18:00:00Z"}}},
            {"photoRemoved", QJsonValue::Null}, {"deleted", false}};
        for (auto it = set.begin(); it != set.end(); ++it)
            c[it.key()] = it.value();
        return c;
    }
    // remote.putChunk's transaction: set the chunk (read as missing) and increment the user's count.
    int phonePutChunk(qint64 start, int n)
    {
        QJsonArray pts;
        for (int i = 0; i < n; ++i) {
            pts.append(double(start + i));
            pts.append(std::round((47.8 + i * 0.000137) * 1e5) / 1e5);
            pts.append(std::round((-122.3 - i * 0.000113) * 1e5) / 1e5);
        }
        const QJsonObject body{{"deviceId", kPhone}, {"start", double(start)}, {"end", double(start + n - 1)}, {"n", n}, {"points", pts}};
        return phoneCommit({
            QJsonObject{{"update", QJsonObject{{"name", name(QStringLiteral("/trackChunks/%1-%2").arg(kPhone).arg(start))}, {"fields", jsFields(body)}}},
                {"updateTransforms", QJsonArray{QJsonObject{{"fieldPath", "serverUpdatedAt"}, {"setToServerValue", "REQUEST_TIME"}}}},
                {"currentDocument", QJsonObject{{"exists", false}}}},
            QJsonObject{{"update", QJsonObject{{"name", name({})}, {"fields", QJsonObject{}}}},
                {"updateMask", QJsonObject{{"fieldPaths", QJsonArray{}}}},
                {"updateTransforms", QJsonArray{QJsonObject{{"fieldPath", "trackPointCount"}, {"increment", jsValue(n)}}}},
                {"currentDocument", QJsonObject{{"exists", true}}}}});
    }
    QJsonObject fields(const QString& rel)
    {
        const HttpGetter::Reply r = rest("GET", url(rel));
        return r.status == 200 ? QJsonDocument::fromJson(r.body).object()["fields"].toObject() : QJsonObject{};
    }
    // Every doc of one of the user's collections (owner reads pass the rules).
    QList<QJsonObject> docsOf(const QString& collection, const QJsonObject& where = {})
    {
        QJsonObject q{{"from", QJsonArray{QJsonObject{{"collectionId", collection}}}}};
        if (!where.isEmpty())
            q["where"] = where;
        const HttpGetter::Reply r = rest("POST", url(":runQuery"), QJsonDocument(QJsonObject{{"structuredQuery", q}}).toJson(QJsonDocument::Compact));
        QList<QJsonObject> out;
        for (const QJsonValue& row : QJsonDocument::fromJson(r.body).array())
            if (row.toObject().contains("document"))
                out.append(row.toObject()["document"].toObject());
        return out;
    }
    qint64 userCount() { return fields({})["trackPointCount"].toObject()["integerValue"].toString().toLongLong(); }
    static QStringList keysOf(const QJsonObject& f)
    {
        QStringList k = f.keys();
        k.sort();
        return k;
    }

    // One engine pass to the end; every step must have succeeded.
    void pass()
    {
        m_engine->syncNow();
        QTRY_VERIFY_WITH_TIMEOUT(!m_engine->running(), 60000);
        QVERIFY2(m_engine->status().startsWith(QStringLiteral("Last sync: ")), qPrintable(m_engine->status()));
    }
    Catch boatCatch(qint64 now)
    {
        Catch c;
        c.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        c.time = QDateTime::fromMSecsSinceEpoch(now, QTimeZone::UTC).toString(Qt::ISODateWithMs);
        c.lat = 48.01234;
        c.lon = -122.33456;
        c.species = QStringLiteral("Chinook");
        c.deviceId = kBoat;
        c.updatedAt = now;
        c.model = QJsonObject{{"areaId", "jeff-head"}, {"score", 0.61}, {"state", "fair"}, {"modelTime", "2026-12-07T17:45:00Z"}};
        return c;
    }
    qint64 addTrack(qint64 startSec, int n)
    {
        const qint64 id = m_tracks->create(double(startSec));
        QList<TrackPoint> pts;
        for (int i = 0; i < n; ++i) {
            TrackPoint p;
            p.t = double(startSec + i);
            p.lat = 47.9 + i * 0.0000123;
            p.lon = -122.4 + i * 0.0000071;
            pts << p;
        }
        m_tracks->append(id, pts);
        return id;
    }
    QStringList chunkIds()
    {
        QStringList out;
        for (const QJsonObject& d : docsOf(QStringLiteral("trackChunks")))
            out << d["name"].toString().section('/', -1);
        out.sort();
        return out;
    }

private slots:
    void initTestCase()
    {
        if (qEnvironmentVariable("CM_FIREBASE_EMULATOR") != QStringLiteral("1"))
            QSKIP("Set CM_FIREBASE_EMULATOR=1 (plotter/tools/sync-emulator-test.sh) to run against the emulators");
        QVERIFY(m_tmp.isValid());
        m_db = std::move(*Store::open(m_tmp.path()));
        m_settings = std::make_unique<Settings>(*m_db);
        m_settings->setDeviceId(kBoat);
        m_catches = std::make_unique<CatchStore>(*m_db);
        m_sync = std::make_unique<SyncStore>(*m_db);
        m_tracks = std::make_unique<TrackStore>(*m_db);
        m_log = std::make_unique<CatchLog>(*m_catches, *m_settings, m_vessel, nullptr, [] { return QDateTime::currentDateTime(); });
        m_log->setPhotoDir(m_tmp.path() + "/photos");
        m_target = {kProject, {}, kApiKey, kBucket, QStringLiteral("app"), QStringLiteral("tv-client"), QStringLiteral("tv-secret"), kFunction};
        m_session = std::make_unique<AccountSession>(m_http, m_tmp.filePath("account.json"), [] { return QDateTime::currentMSecsSinceEpoch(); });
        m_session->setTarget(&m_target);
        m_engine = std::make_unique<SyncEngine>(*m_session, m_http, *m_sync, *m_catches, *m_log, *m_tracks, *m_settings,
            m_tmp.path() + "/photos", [] { return QDateTime::currentMSecsSinceEpoch(); });

        // The real sign-in: device code, the App Check function, then signInWithIdp at the Auth emulator.
        m_session->signIn();
        QTRY_COMPARE_WITH_TIMEOUT(m_session->state(), QStringLiteral("waitingForCode"), 10000);
        m_session->pollNow();
        QTRY_COMPARE_WITH_TIMEOUT(m_session->state(), QStringLiteral("signedIn"), 20000);
        m_uid = m_session->uid();
        QVERIFY(!m_uid.isEmpty());

        // The phone signs in to the same Google account, so the rules see the same uid.
        const QByteArray body = QJsonDocument(QJsonObject{{"postBody", "id_token=" + fakeGoogleIdToken() + "&providerId=google.com"},
            {"requestUri", "http://localhost"}, {"returnSecureToken", true}}).toJson(QJsonDocument::Compact);
        const HttpGetter::Reply r = rest("POST", QStringLiteral("http://localhost:9099/identitytoolkit.googleapis.com/v1/accounts:signInWithIdp?key=") + kApiKey,
            body, "application/json", "-");
        QCOMPARE(r.status, 200);
        const QJsonObject j = QJsonDocument::fromJson(r.body).object();
        QCOMPARE(j["localId"].toString(), m_uid);
        m_phoneToken = j["idToken"].toString();

        // signedIn started the first pass: a new user doc (created with its defaults) and a new device doc.
        QTRY_VERIFY_WITH_TIMEOUT(!m_engine->running(), 60000);
        QVERIFY2(m_engine->status().startsWith(QStringLiteral("Last sync: ")), qPrintable(m_engine->status()));
        const QJsonObject user = fields({});
        QCOMPARE(keysOf(user), (QStringList{"createdAt", "lastSeenAt", "trackClearedBefore", "trackPointCount"}));
        const QJsonObject dev = fields("/devices/" + kBoat);
        QCOMPARE(dev["label"].toObject()["stringValue"].toString(), QStringLiteral("CheekyMarine plotter"));
        QCOMPARE(keysOf(dev), (QStringList{"firstSeen", "label", "lastSeen"}));
        pass(); // an existing user doc: the lastSeenAt touch
    }

    void catchCreateEditDelete()
    {
        const Catch c = boatCatch(QDateTime::currentMSecsSinceEpoch());
        QVERIFY(m_catches->save(c));
        m_log->reload();
        QCOMPARE(m_engine->pending(), 1);
        pass();
        QCOMPARE(m_engine->pending(), 0);
        QJsonObject f = fields("/catches/" + c.id);
        QCOMPARE(f["species"].toObject()["stringValue"].toString(), QStringLiteral("Chinook"));
        QCOMPARE(f["deviceId"].toObject()["stringValue"].toString(), kBoat);
        QVERIFY(f.contains("serverUpdatedAt"));

        QVERIFY(m_log->setSpecies(c.id, QStringLiteral("Coho")));
        QCOMPARE(m_engine->pending(), 1);
        pass();
        QCOMPARE(m_engine->pending(), 0);
        f = fields("/catches/" + c.id);
        QCOMPARE(f["species"].toObject()["stringValue"].toString(), QStringLiteral("Coho"));

        QVERIFY(m_log->remove(c.id));
        pass();
        QCOMPARE(m_engine->pending(), 0);
        f = fields("/catches/" + c.id);
        QCOMPARE(keysOf(f), (QStringList{"deleted", "deviceId", "id", "serverUpdatedAt", "updatedAt"}));
        QCOMPARE(f["deleted"].toObject()["booleanValue"].toBool(), true);
    }

    // The phone deletes a catch; the boat edits it before it has pulled the tombstone. The rules refuse the live
    // write over the tombstone, and the engine lets the delete win.
    void editAfterPhoneTombstone()
    {
        const Catch c = boatCatch(QDateTime::currentMSecsSinceEpoch());
        QVERIFY(m_catches->save(c));
        m_log->reload();
        pass();
        QCOMPARE(m_engine->pending(), 0);

        const qint64 phoneNow = QDateTime::currentMSecsSinceEpoch() + 5;
        QCOMPARE(phonePutCatch(QJsonObject{{"id", c.id}, {"deviceId", kPhone}, {"updatedAt", double(phoneNow)}, {"deleted", true}}), 200);
        // Hide the tombstone from this pass's pull, so the push meets it (as when the phone deletes mid-pass).
        const QString cursor = m_sync->value(QStringLiteral("lastCatchPull"));
        m_sync->setValue(QStringLiteral("lastCatchPull"), QStringLiteral("2099-01-01T00:00:00.000000Z"));
        QVERIFY(m_log->setOutcome(c.id, QStringLiteral("released")));
        pass();
        m_sync->setValue(QStringLiteral("lastCatchPull"), cursor);
        QCOMPARE(m_catches->get(c.id)->deleted, true);
        QCOMPARE(m_engine->pending(), 0);
        const QJsonObject f = fields("/catches/" + c.id);
        QCOMPARE(f["deleted"].toObject()["booleanValue"].toBool(), true);
        QCOMPARE(f["deviceId"].toObject()["stringValue"].toString(), kPhone);
        pass(); // the restored cursor pulls the tombstone again: same on both sides, nothing to push
        QCOMPARE(m_engine->pending(), 0);
    }

    void phoneLiveCatchPulled()
    {
        const QString id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        QCOMPARE(phonePutCatch(phoneLiveCatch(id, now, {{"outcome", "retained"}})), 200);
        pass();
        const std::optional<Catch> got = m_catches->get(id);
        QVERIFY(got);
        QCOMPARE(got->deviceId, kPhone);
        QCOMPARE(got->updatedAt, now);
        QCOMPARE(got->lat, 47.91234);
        QCOMPARE(got->lon, -122.40567);
        QCOMPARE(got->accuracy.value_or(-1), 8.0);
        QCOMPARE(got->species, QStringLiteral("Coho"));
        QCOMPARE(got->outcome, QStringLiteral("retained"));
        QCOMPARE(got->model["areaId"].toString(), QStringLiteral("possession-bar"));
        QCOMPARE(got->model["score"].toDouble(), 0.82);
        QVERIFY(!got->deleted);
        QCOMPARE(m_engine->pending(), 0);

        // A boat edit of the phone's catch is accepted (validCatch, keepsRemoval) and keeps the phone's fields.
        QVERIFY(m_log->setSpecies(id, QStringLiteral("Pink")));
        pass();
        QCOMPARE(m_engine->pending(), 0);
        const QJsonObject f = fields("/catches/" + id);
        QCOMPARE(f["species"].toObject()["stringValue"].toString(), QStringLiteral("Pink"));
        QCOMPARE(f["deviceId"].toObject()["stringValue"].toString(), kPhone);
    }

    // 1500 points go up as 1000 + 500; a second pass sends nothing; a lost reply (uploaded_to back at 0) neither.
    void trackPushNoDuplicate()
    {
        m_t0 = QDateTime::currentSecsSinceEpoch() - 20000;
        m_trackId = addTrack(m_t0, 1500);
        pass();
        const QStringList want{QStringLiteral("%1-%2").arg(kBoat).arg(m_t0), QStringLiteral("%1-%2").arg(kBoat).arg(m_t0 + 1000)};
        QCOMPARE(chunkIds(), want);
        QCOMPARE(userCount(), qint64(1500));
        const QJsonObject first = fields("/trackChunks/" + want[0]);
        QCOMPARE(first["n"].toObject()["integerValue"].toString(), QStringLiteral("1000"));
        QCOMPARE(first["end"].toObject()["integerValue"].toString(), QString::number(m_t0 + 999));

        pass();
        QCOMPARE(chunkIds(), want);
        QCOMPARE(userCount(), qint64(1500));

        QVERIFY(m_sync->setUploadedTo(m_trackId, 0.0));
        pass();
        QCOMPARE(chunkIds(), want);
        QCOMPARE(userCount(), qint64(1500));
        QCOMPARE(m_sync->uploadedTo(m_trackId).value_or(0), double(m_t0 + 1499));
    }

    void phoneTrackPulled()
    {
        QCOMPARE(phonePutChunk(m_t0 + 5000, 300), 200);
        QCOMPARE(userCount(), qint64(1800));
        pass();
        const QList<RemotePoint> pts = m_engine->remotePoints();
        QCOMPARE(pts.size(), 300);
        QCOMPARE(pts.first().deviceId, kPhone);
        QCOMPARE(pts.first().t, m_t0 + 5000);
        QCOMPARE(pts.first().lat, 47.8);
    }

    void capTrim()
    {
        m_engine->setCapForTest(1000);
        pass();
        m_engine->setCapForTest(SyncEngine::kAccountTrackCap);
        // The oldest chunk by start (the boat's first 1000) went; the count is 800.
        QCOMPARE(chunkIds(), (QStringList{QStringLiteral("%1-%2").arg(kBoat).arg(m_t0 + 1000), QStringLiteral("%1-%2").arg(kPhone).arg(m_t0 + 5000)}));
        QCOMPARE(userCount(), qint64(800));
    }

    // remote.setClearedBefore: the phone deletes the chunks the Clear covers, sets the count, then the cutoff.
    void phoneClear()
    {
        const qint64 ms = QDateTime::currentMSecsSinceEpoch();
        const QList<QJsonObject> covered = docsOf(QStringLiteral("trackChunks"),
            QJsonObject{{"fieldFilter", QJsonObject{{"field", QJsonObject{{"fieldPath", "end"}}}, {"op", "LESS_THAN_OR_EQUAL"},
                {"value", jsValue(double(ms / 1000))}}}});
        QCOMPARE(covered.size(), 2);
        QJsonArray writes;
        qint64 sum = 0;
        for (const QJsonObject& d : covered) {
            sum += d["fields"].toObject()["n"].toObject()["integerValue"].toString().toLongLong();
            writes.append(QJsonObject{{"delete", d["name"].toString()}});
        }
        writes.append(QJsonObject{{"update", QJsonObject{{"name", name({})}, {"fields", jsFields({{"trackPointCount", double(std::max<qint64>(0, userCount() - sum))}})}}},
            {"updateMask", QJsonObject{{"fieldPaths", QJsonArray{"trackPointCount"}}}}, {"currentDocument", QJsonObject{{"exists", true}}}});
        QCOMPARE(phoneCommit(writes), 200);
        QCOMPARE(phoneCommit({QJsonObject{{"update", QJsonObject{{"name", name({})}, {"fields", jsFields({{"trackClearedBefore", double(ms)}})}}},
            {"updateMask", QJsonObject{{"fieldPaths", QJsonArray{"trackClearedBefore"}}}}, {"currentDocument", QJsonObject{{"exists", true}}}}}), 200);

        // A new boat track straddles the cutoff: only its points after it go up.
        const qint64 cut = ms / 1000;
        const qint64 id = addTrack(cut - 9, 20); // 10 points at or before the cutoff, 10 after
        pass();
        QCOMPARE(m_engine->trackClearedBefore(), ms);
        QCOMPARE(m_engine->remotePoints().size(), 0);
        QCOMPARE(chunkIds(), (QStringList{QStringLiteral("%1-%2").arg(kBoat).arg(cut + 1)}));
        QCOMPARE(fields(QStringLiteral("/trackChunks/%1-%2").arg(kBoat).arg(cut + 1))["n"].toObject()["integerValue"].toString(), QStringLiteral("10"));
        QCOMPARE(userCount(), qint64(10));
        QCOMPARE(m_sync->uploadedTo(id).value_or(0), double(cut + 10));
    }

    // The phone writes a catch with a photo version, then uploads the JPEG (storage rules need the doc first).
    void photoDownload()
    {
        const QString id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        const QString version = QString::number(now, 36) + QStringLiteral("a1b2");
        QCOMPARE(phonePutCatch(phoneLiveCatch(id, now, {{"hasPhoto", true}, {"photoVersion", version}})), 200);
        auto upload = [&](const QString& v) {
            const QString object = QStringLiteral("users/%1/catches/%2/%3.jpg").arg(m_uid, id, v);
            return rest("POST",
                QStringLiteral("http://localhost:9199/v0/b/%1/o?uploadType=media&name=%2").arg(kBucket, QString::fromLatin1(QUrl::toPercentEncoding(object))),
                kJpeg, "image/jpeg", "Firebase " + m_phoneToken.toUtf8()).status;
        };
        QCOMPARE(upload(QStringLiteral("notthisversion")), 403); // the storage rules are in force
        QCOMPARE(upload(version), 200);
        pass();
        QVERIFY(PhotoFiles(m_tmp.path() + "/photos").has(id, version));
        QFile f(PhotoFiles(m_tmp.path() + "/photos").path(id, version));
        QVERIFY(f.open(QIODevice::ReadOnly));
        QCOMPARE(f.readAll(), kJpeg);
    }

    // Spec 6.6: the cost of one idle pass, full (Sync now) and light (a scheduled pass inside the 15 minute full cadence).
    void idlePassCost()
    {
        auto run = [&](bool full, EmulatorHttp::Counts& out) {
            m_http.resetCounts();
            if (full)
                m_engine->syncNow();
            else
                m_engine->triggerScheduled();
            QTRY_VERIFY_WITH_TIMEOUT(!m_engine->running(), 60000);
            QVERIFY2(m_engine->status().startsWith(QStringLiteral("Last sync: ")), qPrintable(m_engine->status()));
            QCOMPARE(m_engine->lastPassFull(), full);
            out = m_http.counts;
        };
        EmulatorHttp::Counts f, l;
        run(true, f);
        qInfo("IDLE PASS full: get=%d runQuery=%d patch/commit=%d other=%d", f.get, f.query, f.write, f.other);
        run(false, l);
        qInfo("IDLE PASS light: get=%d runQuery=%d patch/commit=%d other=%d", l.get, l.query, l.write, l.other);
        QVERIFY2(l.get + l.query <= 10, "a light idle pass reads more than 10 documents (spec 6.6 stop rule)");
    }

    void cleanupTestCase()
    {
        m_engine.reset();
        m_session.reset();
    }
};

QTEST_MAIN(TstSyncEmulator)
#include "tst_sync_emulator.moc"
