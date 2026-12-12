#include "FakeHttpClient.h"
#include "core/AccountSession.h"
#include "core/AccountTargets.h"
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QUrlQuery>
#include <QtTest>

namespace {
const char* kGoogleRefresh = "g-refresh-SECRET-1";
const char* kGoogleIdToken = "g-idtoken-SECRET-2";
const char* kFbRefresh = "fb-refresh-SECRET-3";
const char* kFbIdToken = "fb-idtoken-SECRET-4";
const char* kAppCheck = "appcheck-SECRET-5";

HttpGetter::Reply reply(int status, const QJsonObject& o)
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

QStringList g_log;
void captureHandler(QtMsgType, const QMessageLogContext&, const QString& m) { g_log << m; }
} // namespace

class TstAccountSession : public QObject {
    Q_OBJECT
    AccountTarget m_target;
    qint64 m_now = 1'000'000;
    QTemporaryDir m_dir;
    QString m_file;

    void devFlowHappy(FakeHttpClient& http, int interval = 5)
    {
        http.expect("POST", "https://oauth2.googleapis.com/device/code",
            reply(200, {{"device_code", "dc"}, {"user_code", "KQX-WPLM"}, {"verification_url", "https://www.google.com/device"},
                           {"expires_in", 1800}, {"interval", interval}}));
    }
    void tokenOk(FakeHttpClient& http)
    {
        http.expect("POST", "https://oauth2.googleapis.com/token",
            reply(200, {{"id_token", kGoogleIdToken}, {"refresh_token", kGoogleRefresh}, {"expires_in", 3600}}));
    }
    void functionOk(FakeHttpClient& http)
    {
        http.expect("POST", "https://fn.test/plotter_app_check",
            reply(200, {{"token", kAppCheck}, {"expiresAt", double(m_now + 3'600'000)}}));
    }
    void idpOk(FakeHttpClient& http)
    {
        http.expect("POST", "https://identitytoolkit.googleapis.com/v1/accounts:signInWithIdp?key=KEY",
            reply(200, {{"idToken", kFbIdToken}, {"refreshToken", kFbRefresh}, {"localId", "uid-1"},
                           {"email", "me@example.com"}, {"expiresIn", "3600"}}));
    }
    void refreshAllOk(FakeHttpClient& http)
    {
        http.expect("POST", "https://oauth2.googleapis.com/token", reply(200, {{"id_token", "g-id-2"}, {"expires_in", 3600}}));
        http.expect("POST", "https://fn.test/plotter_app_check",
            reply(200, {{"token", "appcheck-2"}, {"expiresAt", double(m_now + 3'600'000)}}));
        http.expect("POST", "https://securetoken.googleapis.com/v1/token?key=KEY",
            reply(200, {{"id_token", "fb-id-2"}, {"refresh_token", "fb-refresh-2"}, {"user_id", "uid-1"}, {"expires_in", "3600"}}));
    }
    std::unique_ptr<AccountSession> make(FakeHttpClient& http)
    {
        auto s = std::make_unique<AccountSession>(http, m_file, [this] { return m_now; });
        s->setTarget(&m_target);
        return s;
    }
    void signInFully(AccountSession& s)
    {
        s.signIn();
        s.pollNow();
        QCOMPARE(s.state(), QStringLiteral("signedIn"));
    }
    void scriptSignIn(FakeHttpClient& http)
    {
        devFlowHappy(http);
        tokenOk(http);
        functionOk(http);
        idpOk(http);
    }
    QJsonObject readFile()
    {
        QFile f(m_file);
        if (!f.open(QIODevice::ReadOnly))
            return {};
        return QJsonDocument::fromJson(f.readAll()).object();
    }

private slots:
    void init()
    {
        m_target = {"wa-creel-staging", "", "KEY", "b", "app", "tv-client", "tv-secret", "https://fn.test/plotter_app_check"};
        m_now = 1'000'000;
        m_file = m_dir.filePath("account.json");
        QFile::remove(m_file);
    }

    void targetsTable()
    {
        const AccountTarget* p = accountTarget("wa-creel");
        const AccountTarget* s = accountTarget("wa-creel-staging");
        QVERIFY(p && s);
        QCOMPARE(p->projectId, QStringLiteral("wa-creel"));
        QCOMPARE(p->bucket, QStringLiteral("wa-creel.firebasestorage.app"));
        QCOMPARE(s->projectId, QStringLiteral("wa-creel-staging"));
        QCOMPARE(s->bucket, QStringLiteral("wa-creel-staging.firebasestorage.app"));
        QVERIFY(!p->apiKey.isEmpty() && !s->apiKey.isEmpty());
        // a wrong or missing value turns that project's sign-in off with no error: tie each to its project
        for (const AccountTarget* t : {p, s}) {
            QVERIFY2(t->appId.startsWith(QStringLiteral("1:") + t->projectNumber + QStringLiteral(":web:")), qPrintable(t->projectId));
            QVERIFY2(t->tvClientId.startsWith(t->projectNumber + QStringLiteral("-")), qPrintable(t->projectId));
            QCOMPARE(t->functionUrl, QStringLiteral("https://us-west1-") + t->projectId + QStringLiteral(".cloudfunctions.net/plotter_app_check"));
        }
        QVERIFY(accountTarget("nope") == nullptr);
    }
    void notSetUpWithoutClientId()
    {
        FakeHttpClient http;
        m_target.tvClientId.clear();
        auto s = make(http);
        s->signIn();
        QCOMPARE(s->state(), QStringLiteral("signedOut"));
        QCOMPARE(s->message(), QStringLiteral("Account sign-in is not set up in this build."));
        QVERIFY(http.sent.isEmpty());
    }
    void notSetUpWithoutClientSecret()
    {
        // The secret comes from the build (CM_TV_SECRET_*), not from git; a build without it cannot sign in.
        FakeHttpClient http;
        m_target.tvClientSecret.clear();
        auto s = make(http);
        s->signIn();
        QCOMPARE(s->state(), QStringLiteral("signedOut"));
        QCOMPARE(s->message(), QStringLiteral("Account sign-in is not set up in this build."));
        QVERIFY(http.sent.isEmpty());
    }
    void deviceFlowHappyPath()
    {
        FakeHttpClient http;
        scriptSignIn(http);
        auto s = make(http);
        QStringList states;
        connect(s.get(), &AccountSession::changed, this, [&] {
            if (states.isEmpty() || states.last() != s->state())
                states << s->state();
        });
        QSignalSpy signedIn(s.get(), &AccountSession::signedIn);
        QCOMPARE(s->state(), QStringLiteral("signedOut"));
        s->signIn();
        QCOMPARE(s->state(), QStringLiteral("waitingForCode"));
        QCOMPARE(s->userCode(), QStringLiteral("KQX-WPLM"));
        QCOMPARE(s->verificationUrl(), QStringLiteral("https://www.google.com/device"));
        s->pollNow();
        QCOMPARE(s->state(), QStringLiteral("signedIn"));
        QCOMPARE(s->uid(), QStringLiteral("uid-1"));
        QCOMPARE(s->email(), QStringLiteral("me@example.com"));
        QCOMPARE(states, (QStringList{"waitingForCode", "signedIn"}));
        QCOMPARE(signedIn.count(), 1);
        QVERIFY(http.allUsed());
        QCOMPARE(http.sent[0].body, QByteArray("client_id=tv-client&scope=openid%20email"));
        QVERIFY(http.sent[1].body.contains("client_secret=tv-secret"));
        QVERIFY(http.sent[1].body.contains("grant_type=urn%3Aietf%3Aparams%3Aoauth%3Agrant-type%3Adevice_code"));
        QCOMPARE(QJsonDocument::fromJson(http.sent[2].body).object().value("idToken").toString(), QString(kGoogleIdToken));
        QCOMPARE(http.sent[3].headers.value("X-Firebase-AppCheck"), QByteArray(kAppCheck));
        const QJsonObject idp = QJsonDocument::fromJson(http.sent[3].body).object();
        QCOMPARE(idp.value("requestUri").toString(), QStringLiteral("http://localhost"));
        QCOMPARE(idp.value("postBody").toString(), QStringLiteral("id_token=%1&providerId=google.com").arg(kGoogleIdToken));
        QVERIFY(idp.value("returnSecureToken").toBool());
        const QJsonObject f = readFile();
        QCOMPARE(f.value("project").toString(), QStringLiteral("wa-creel-staging"));
        QCOMPARE(f.value("uid").toString(), QStringLiteral("uid-1"));
        QCOMPARE(f.value("email").toString(), QStringLiteral("me@example.com"));
        QCOMPARE(f.value("googleRefresh").toString(), QString(kGoogleRefresh));
        QCOMPARE(f.value("firebaseRefresh").toString(), QString(kFbRefresh));
        // Headers come straight from memory: no refresh needed right after sign-in.
        QHash<QByteArray, QByteArray> got;
        s->withHeaders([&](QHash<QByteArray, QByteArray> h) { got = h; });
        QCOMPARE(got.value("authorization"), QByteArray("Bearer ") + kFbIdToken);
        QCOMPARE(got.value("x-firebase-appcheck"), QByteArray(kAppCheck));
        QCOMPARE(http.sent.size(), 4);
    }
    void pendingKeepsPolling()
    {
        FakeHttpClient http;
        devFlowHappy(http);
        http.expect("POST", "https://oauth2.googleapis.com/token", reply(428, {{"error", "authorization_pending"}}));
        auto s = make(http);
        s->signIn();
        s->pollNow();
        QCOMPARE(s->state(), QStringLiteral("waitingForCode"));
        QCOMPARE(s->pollIntervalMs(), 5000);
    }
    void codeExpires()
    {
        FakeHttpClient http;
        devFlowHappy(http);
        http.expect("POST", "https://oauth2.googleapis.com/token", reply(400, {{"error", "expired_token"}}));
        auto s = make(http);
        s->signIn();
        s->pollNow();
        QCOMPARE(s->state(), QStringLiteral("signedOut"));
        QCOMPARE(s->message(), QStringLiteral("Code expired. Sign in again."));
        QVERIFY(!QFile::exists(m_file));
    }
    void codeExpiresByClock()
    {
        FakeHttpClient http;
        devFlowHappy(http);
        auto s = make(http);
        s->signIn();
        m_now += 1801 * 1000;
        s->pollNow();
        QCOMPARE(s->state(), QStringLiteral("signedOut"));
        QCOMPARE(s->message(), QStringLiteral("Code expired. Sign in again."));
        QCOMPARE(http.sent.size(), 1); // no token poll after the code is dead
    }
    void slowDownBacksOff()
    {
        FakeHttpClient http;
        devFlowHappy(http, 5);
        http.expect("POST", "https://oauth2.googleapis.com/token", reply(400, {{"error", "slow_down"}}));
        auto s = make(http);
        s->signIn();
        QCOMPARE(s->pollIntervalMs(), 5000);
        s->pollNow();
        QCOMPARE(s->pollIntervalMs(), 10000);
        QCOMPARE(s->state(), QStringLiteral("waitingForCode"));
    }
    void cancelSignIn()
    {
        FakeHttpClient http;
        devFlowHappy(http);
        auto s = make(http);
        s->signIn();
        s->cancelSignIn();
        QCOMPARE(s->state(), QStringLiteral("signedOut"));
        QCOMPARE(s->message(), QString());
        s->pollNow();
        QCOMPARE(http.sent.size(), 1);
    }
    void notAllowedMessage()
    {
        FakeHttpClient http;
        devFlowHappy(http);
        tokenOk(http);
        http.expect("POST", "https://fn.test/plotter_app_check", reply(403, {{"error", "not allowed"}}));
        auto s = make(http);
        s->signIn();
        s->pollNow();
        QCOMPARE(s->state(), QStringLiteral("signedOut"));
        QCOMPARE(s->message(), QStringLiteral("This account is not allowed."));
        QVERIFY(!QFile::exists(m_file));
    }
    void function500DuringSignInIsRetryable()
    {
        FakeHttpClient http;
        devFlowHappy(http);
        tokenOk(http);
        http.expect("POST", "https://fn.test/plotter_app_check", reply(500, {{"error", "unavailable"}}));
        auto s = make(http);
        s->signIn();
        s->pollNow();
        QCOMPARE(s->state(), QStringLiteral("signedOut"));
        QVERIFY(!s->message().isEmpty());
        QVERIFY(s->message() != QStringLiteral("This account is not allowed."));
        QVERIFY(!QFile::exists(m_file));
    }
    void accountFileMode0600()
    {
        FakeHttpClient http;
        scriptSignIn(http);
        auto s = make(http);
        signInFully(*s);
        // Qt reports the owner bits twice (Owner and User); mode 0600 means only those, no group or other.
        const auto p = QFile::permissions(m_file);
        QVERIFY(p.testFlag(QFileDevice::ReadOwner) && p.testFlag(QFileDevice::WriteOwner));
        QVERIFY(!p.testFlag(QFileDevice::ExeOwner));
        QVERIFY(!(p & (QFileDevice::ReadGroup | QFileDevice::WriteGroup | QFileDevice::ExeGroup | QFileDevice::ReadOther
                          | QFileDevice::WriteOther | QFileDevice::ExeOther)));
    }
    void accountFileAtomic()
    {
        FakeHttpClient http;
        scriptSignIn(http);
        {
            auto s = make(http);
            signInFully(*s);
        }
        // A cut write leaves a partial temp file next to the real one.
        QFile tmp(m_file + ".tmp");
        QVERIFY(tmp.open(QIODevice::WriteOnly));
        tmp.write("{\"project\":\"wa-cre");
        tmp.close();
        FakeHttpClient http2;
        auto s2 = make(http2);
        QCOMPARE(s2->state(), QStringLiteral("signedIn"));
        QCOMPARE(s2->uid(), QStringLiteral("uid-1"));
    }
    void restoresOnStart()
    {
        FakeHttpClient http;
        scriptSignIn(http);
        {
            auto s = make(http);
            signInFully(*s);
        }
        FakeHttpClient http2;
        refreshAllOk(http2);
        auto s2 = make(http2);
        QCOMPARE(s2->state(), QStringLiteral("signedIn"));
        QCOMPARE(s2->email(), QStringLiteral("me@example.com"));
        QVERIFY(http2.sent.isEmpty());
        QHash<QByteArray, QByteArray> got;
        s2->withHeaders([&](QHash<QByteArray, QByteArray> h) { got = h; });
        QVERIFY(http2.allUsed());
        QCOMPARE(got.value("authorization"), QByteArray("Bearer fb-id-2"));
        QCOMPARE(got.value("x-firebase-appcheck"), QByteArray("appcheck-2"));
        QCOMPARE(readFile().value("firebaseRefresh").toString(), QStringLiteral("fb-refresh-2"));
        // The Google refresh token was sent to the token endpoint, and the Firebase call carried App Check.
        QVERIFY(http2.sent[0].body.contains(QByteArray("refresh_token=") + kGoogleRefresh));
        QVERIFY(http2.sent[0].body.contains("grant_type=refresh_token"));
        QVERIFY(http2.sent[1].body.contains("g-id-2"));
        QCOMPARE(http2.sent[2].headers.value("X-Firebase-AppCheck"), QByteArray("appcheck-2"));
        QVERIFY(http2.sent[2].body.contains(QByteArray("refresh_token=") + kFbRefresh));
    }
    void refreshBeforeExpiry()
    {
        FakeHttpClient http;
        scriptSignIn(http);
        auto s = make(http);
        signInFully(*s);
        const int before = http.sent.size();
        m_now += (3600 - 301) * 1000;
        int calls = 0;
        s->withHeaders([&](QHash<QByteArray, QByteArray>) { ++calls; });
        QCOMPARE(calls, 1);
        QCOMPARE(http.sent.size(), before); // 301 s left: no refresh
        refreshAllOk(http);
        m_now += 2 * 1000; // 299 s left
        QHash<QByteArray, QByteArray> got;
        s->withHeaders([&](QHash<QByteArray, QByteArray> h) { got = h; });
        QVERIFY(http.allUsed());
        QCOMPARE(got.value("authorization"), QByteArray("Bearer fb-id-2"));
    }
    void refreshOn401()
    {
        FakeHttpClient http;
        scriptSignIn(http);
        auto s = make(http);
        signInFully(*s);
        refreshAllOk(http);
        s->invalidate();
        QHash<QByteArray, QByteArray> got;
        s->withHeaders([&](QHash<QByteArray, QByteArray> h) { got = h; });
        QVERIFY(http.allUsed());
        QCOMPARE(got.value("authorization"), QByteArray("Bearer fb-id-2"));
        QCOMPARE(got.value("x-firebase-appcheck"), QByteArray("appcheck-2"));
    }
    void revokedEndsSession()
    {
        FakeHttpClient http;
        scriptSignIn(http);
        auto s = make(http);
        signInFully(*s);
        QSignalSpy out(s.get(), &AccountSession::signedOut);
        http.expect("POST", "https://oauth2.googleapis.com/token", reply(400, {{"error", "invalid_grant"}}));
        s->invalidate();
        bool called = false;
        QHash<QByteArray, QByteArray> got{{"x", "y"}};
        s->withHeaders([&](QHash<QByteArray, QByteArray> h) { called = true; got = h; });
        QVERIFY(called);
        QVERIFY(got.isEmpty());
        QCOMPARE(s->state(), QStringLiteral("signedOut"));
        QCOMPARE(s->message(), QStringLiteral("Sign-in expired. Sign in again."));
        QCOMPARE(out.count(), 1);
        QVERIFY(!QFile::exists(m_file));
    }
    void function403DuringRefreshEndsSession()
    {
        FakeHttpClient http;
        scriptSignIn(http);
        auto s = make(http);
        signInFully(*s);
        http.expect("POST", "https://oauth2.googleapis.com/token", reply(200, {{"id_token", "g-id-2"}, {"expires_in", 3600}}));
        http.expect("POST", "https://fn.test/plotter_app_check", reply(403, {{"error", "not allowed"}}));
        s->invalidate();
        s->withHeaders([](QHash<QByteArray, QByteArray>) {});
        QCOMPARE(s->state(), QStringLiteral("signedOut"));
        QCOMPARE(s->message(), QStringLiteral("This account is not allowed."));
    }
    void function500DuringRefreshKeepsSession()
    {
        FakeHttpClient http;
        scriptSignIn(http);
        auto s = make(http);
        signInFully(*s);
        http.expect("POST", "https://oauth2.googleapis.com/token", reply(200, {{"id_token", "g-id-2"}, {"expires_in", 3600}}));
        http.expect("POST", "https://fn.test/plotter_app_check", reply(500, {{"error", "unavailable"}}));
        s->invalidate();
        bool called = false;
        QHash<QByteArray, QByteArray> got{{"x", "y"}};
        s->withHeaders([&](QHash<QByteArray, QByteArray> h) { called = true; got = h; });
        QVERIFY(called);
        QVERIFY(got.isEmpty());
        QCOMPARE(s->state(), QStringLiteral("signedIn"));
        QVERIFY(QFile::exists(m_file));
        QCOMPARE(readFile().value("googleRefresh").toString(), QString(kGoogleRefresh));
        // A later attempt works.
        refreshAllOk(http);
        QHash<QByteArray, QByteArray> got2;
        s->withHeaders([&](QHash<QByteArray, QByteArray> h) { got2 = h; });
        QCOMPARE(got2.value("authorization"), QByteArray("Bearer fb-id-2"));
    }
    void offlineDuringRefreshKeepsSession()
    {
        FakeHttpClient http;
        scriptSignIn(http);
        auto s = make(http);
        signInFully(*s);
        http.expect("POST", "https://oauth2.googleapis.com/token", offlineReply());
        s->invalidate();
        QHash<QByteArray, QByteArray> got{{"x", "y"}};
        s->withHeaders([&](QHash<QByteArray, QByteArray> h) { got = h; });
        QVERIFY(got.isEmpty());
        QCOMPARE(s->state(), QStringLiteral("signedIn"));
        QVERIFY(s->offline());
    }
    void serverErrorDuringRefreshIsNotOffline()
    {
        FakeHttpClient http;
        scriptSignIn(http);
        auto s = make(http);
        signInFully(*s);
        http.expect("POST", "https://oauth2.googleapis.com/token", reply(500, {}));
        s->invalidate();
        QHash<QByteArray, QByteArray> got{{"x", "y"}};
        s->withHeaders([&](QHash<QByteArray, QByteArray> h) { got = h; });
        QVERIFY(got.isEmpty());
        QCOMPARE(s->state(), QStringLiteral("signedIn"));
        QVERIFY(!s->offline());
    }
    void signOutKeepsNothingSecret()
    {
        FakeHttpClient http;
        scriptSignIn(http);
        auto s = make(http);
        signInFully(*s);
        s->signOut();
        QVERIFY(!QFile::exists(m_file));
        QCOMPARE(s->state(), QStringLiteral("signedOut"));
        QVERIFY(s->uid().isEmpty());
        QVERIFY(s->email().isEmpty());
        QHash<QByteArray, QByteArray> got{{"x", "y"}};
        s->withHeaders([&](QHash<QByteArray, QByteArray> h) { got = h; });
        QVERIFY(got.isEmpty());
        QCOMPARE(http.sent.size(), 4); // no refresh attempt with cleared tokens
    }
    void targetChangeSignsOut()
    {
        FakeHttpClient http;
        scriptSignIn(http);
        auto s = make(http);
        signInFully(*s);
        s->setTarget(&m_target); // same target: stays signed in
        QCOMPARE(s->state(), QStringLiteral("signedIn"));
        AccountTarget other = m_target;
        other.projectId = "wa-creel";
        s->setTarget(&other);
        QCOMPARE(s->state(), QStringLiteral("signedOut"));
        QVERIFY(!QFile::exists(m_file));
    }
    void noTokenInLogs()
    {
        g_log.clear();
        const QtMessageHandler old = qInstallMessageHandler(captureHandler);
        {
            FakeHttpClient http;
            scriptSignIn(http);
            auto s = make(http);
            signInFully(*s);
            refreshAllOk(http);
            s->invalidate();
            s->withHeaders([](QHash<QByteArray, QByteArray>) {});
            s->signOut();
        }
        qInstallMessageHandler(old);
        const QString all = g_log.join('\n');
        for (const char* t : {kGoogleRefresh, kGoogleIdToken, kFbRefresh, kFbIdToken, kAppCheck, "me@example.com", "g-id-2", "fb-id-2", "appcheck-2"})
            QVERIFY2(!all.contains(QString::fromLatin1(t)), t);
    }
};

QTEST_GUILESS_MAIN(TstAccountSession)
#include "tst_accountsession.moc"
