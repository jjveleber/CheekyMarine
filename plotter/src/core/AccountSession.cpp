#include "core/AccountSession.h"
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QUrl>

namespace {
constexpr qint64 kRefreshAheadMs = 300 * 1000;
const QByteArray kForm = "application/x-www-form-urlencoded";
const QByteArray kJson = "application/json";

QByteArray enc(const QString& s) { return QUrl::toPercentEncoding(s); }
QByteArray form(const QList<QPair<QString, QString>>& kv)
{
    QByteArray out;
    for (const auto& [k, v] : kv) {
        if (!out.isEmpty())
            out += '&';
        out += enc(k) + '=' + enc(v);
    }
    return out;
}
QJsonObject obj(const HttpGetter::Reply& r) { return QJsonDocument::fromJson(r.body).object(); }
bool failed(const HttpGetter::Reply& r) { return !r.error.isEmpty() || r.status == 0; }
qint64 asInt(const QJsonValue& v) { return v.isString() ? v.toString().toLongLong() : v.toInteger(); }
} // namespace

AccountSession::AccountSession(HttpClient& http, QString accountFile, std::function<qint64()> nowMs, QObject* parent)
    : QObject(parent), m_http(http), m_file(std::move(accountFile)), m_now(std::move(nowMs))
{
    m_poll.setSingleShot(true);
    connect(&m_poll, &QTimer::timeout, this, &AccountSession::pollNow);
    load();
}

void AccountSession::load()
{
    // Only the real file is read; a leftover temp file from a cut write is never looked at.
    QFile f(m_file);
    if (!f.open(QIODevice::ReadOnly))
        return;
    const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
    const QString project = o.value("project").toString(), uid = o.value("uid").toString();
    const QString g = o.value("googleRefresh").toString(), fb = o.value("firebaseRefresh").toString();
    if (project.isEmpty() || uid.isEmpty() || g.isEmpty() || fb.isEmpty())
        return;
    m_project = project;
    m_uid = uid;
    m_email = o.value("email").toString();
    m_googleRefresh = g;
    m_firebaseRefresh = fb;
    m_state = QStringLiteral("signedIn");
}

bool AccountSession::save() const
{
    QSaveFile f(m_file);
    if (!f.open(QIODevice::WriteOnly))
        return false;
    if (!f.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner)) // the temp file, before any token is written
        return false;
    const QJsonObject o{{"project", m_project}, {"uid", m_uid}, {"email", m_email},
        {"googleRefresh", m_googleRefresh}, {"firebaseRefresh", m_firebaseRefresh}};
    f.write(QJsonDocument(o).toJson(QJsonDocument::Compact));
    return f.commit();
}

void AccountSession::setState(const QString& s)
{
    m_state = s;
    emit changed();
}

void AccountSession::setTarget(const AccountTarget* t)
{
    const bool differs = !m_target || !t || m_target->projectId != t->projectId;
    m_target = t;
    if (!differs)
        return;
    if (m_state == QStringLiteral("waitingForCode"))
        cancelSignIn();
    else if (m_state == QStringLiteral("signedIn") && (!t || m_project != t->projectId))
        signOut();
}

void AccountSession::clearTokens()
{
    m_googleRefresh.clear();
    m_firebaseRefresh.clear();
    m_fbIdToken.clear();
    m_appCheck.clear();
    m_fbExpMs = m_appCheckExpMs = 0;
    m_uid.clear();
    m_email.clear();
    m_project.clear();
    m_deviceCode.clear();
    m_userCode.clear();
    m_verificationUrl.clear();
}

void AccountSession::endSession(const QString& msg)
{
    const bool wasIn = m_state == QStringLiteral("signedIn");
    ++m_gen;
    m_poll.stop();
    QFile::remove(m_file);
    clearTokens();
    m_message = msg;
    setState(QStringLiteral("signedOut"));
    if (wasIn)
        emit signedOut();
    // Anyone waiting for headers learns the session is gone.
    auto waiters = std::move(m_waiters);
    m_waiters.clear();
    m_refreshing = false;
    for (auto& w : waiters)
        w({});
}

void AccountSession::signOut() { endSession({}); }

void AccountSession::signInFailed(const QString& msg)
{
    ++m_gen;
    m_poll.stop();
    clearTokens();
    m_message = msg;
    setState(QStringLiteral("signedOut"));
}

void AccountSession::post(const QUrl& url, const QByteArray& contentType, const QByteArray& body, const Headers& extra,
    std::function<void(const HttpGetter::Reply&)> done)
{
    HttpRequest r;
    r.method = "POST";
    r.url = url;
    r.headers = extra;
    r.headers.insert("Content-Type", contentType);
    r.body = body;
    m_http.send(r, [done = std::move(done)](HttpGetter::Reply rep) { done(rep); });
}

void AccountSession::signIn()
{
    if (m_state != QStringLiteral("signedOut"))
        return;
    if (!m_target || m_target->tvClientId.isEmpty() || m_target->tvClientSecret.isEmpty()) {
        m_message = QStringLiteral("Account sign-in is not set up in this build.");
        emit changed();
        return;
    }
    m_message.clear();
    const int gen = ++m_gen;
    post(QUrl(QStringLiteral("https://oauth2.googleapis.com/device/code")), kForm,
        form({{"client_id", m_target->tvClientId}, {"scope", "openid email"}}), {}, [this, gen](const HttpGetter::Reply& r) {
            if (gen != m_gen)
                return;
            const QJsonObject o = obj(r);
            if (failed(r) || r.status != 200 || o.value("device_code").toString().isEmpty()) {
                signInFailed(QStringLiteral("Could not start sign-in. Check the connection and try again."));
                return;
            }
            m_deviceCode = o.value("device_code").toString();
            m_userCode = o.value("user_code").toString();
            m_verificationUrl = o.value("verification_url").toString();
            m_codeExpiresMs = m_now() + asInt(o.value("expires_in")) * 1000;
            m_pollMs = int(qMax<qint64>(1, asInt(o.value("interval"))) * 1000);
            setState(QStringLiteral("waitingForCode"));
            m_poll.start(m_pollMs);
        });
}

void AccountSession::cancelSignIn()
{
    if (m_state != QStringLiteral("waitingForCode"))
        return;
    signInFailed({});
}

void AccountSession::pollNow()
{
    if (m_state != QStringLiteral("waitingForCode") || !m_target)
        return;
    if (m_now() >= m_codeExpiresMs) {
        signInFailed(QStringLiteral("Code expired. Sign in again."));
        return;
    }
    const int gen = m_gen;
    post(QUrl(QStringLiteral("https://oauth2.googleapis.com/token")), kForm,
        form({{"client_id", m_target->tvClientId}, {"client_secret", m_target->tvClientSecret},
            {"device_code", m_deviceCode}, {"grant_type", "urn:ietf:params:oauth:grant-type:device_code"}}),
        {}, [this, gen](const HttpGetter::Reply& r) {
            if (gen != m_gen)
                return;
            const QJsonObject o = obj(r);
            if (!failed(r) && r.status == 200 && !o.value("id_token").toString().isEmpty()) {
                m_googleRefresh = o.value("refresh_token").toString();
                finishSignIn(o.value("id_token").toString());
                return;
            }
            const QString err = o.value("error").toString();
            if (err == QStringLiteral("expired_token")) {
                signInFailed(QStringLiteral("Code expired. Sign in again."));
                return;
            }
            if (err == QStringLiteral("access_denied")) {
                signInFailed(QStringLiteral("Sign-in was declined."));
                return;
            }
            if (err == QStringLiteral("slow_down"))
                m_pollMs += 5000;
            // authorization_pending, slow_down, or a transient failure: keep polling.
            m_poll.start(m_pollMs);
        });
}

void AccountSession::callFunction(const QString& idToken, std::function<void(Outcome, const QString&, qint64)> done)
{
    const QByteArray body = QJsonDocument(QJsonObject{{"idToken", idToken}}).toJson(QJsonDocument::Compact);
    post(QUrl(m_target->functionUrl), kJson, body, {}, [this, done = std::move(done)](const HttpGetter::Reply& r) {
        m_offline = r.offline;
        if (!failed(r) && r.status == 403)
            return done(Outcome::NotAllowed, {}, 0);
        const QJsonObject o = obj(r);
        if (failed(r) || r.status != 200 || o.value("token").toString().isEmpty())
            return done(Outcome::Transient, {}, 0);
        done(Outcome::Ok, o.value("token").toString(), asInt(o.value("expiresAt")));
    });
}

void AccountSession::finishSignIn(const QString& googleIdToken)
{
    const int gen = m_gen;
    const QString retry = QStringLiteral("Could not finish sign-in. Check the connection and try again.");
    callFunction(googleIdToken, [this, gen, googleIdToken, retry](Outcome o, const QString& token, qint64 expMs) {
        if (gen != m_gen)
            return;
        if (o == Outcome::NotAllowed)
            return signInFailed(QStringLiteral("This account is not allowed."));
        if (o != Outcome::Ok)
            return signInFailed(retry);
        m_appCheck = token;
        m_appCheckExpMs = expMs;
        const QByteArray body = QJsonDocument(QJsonObject{
            {"postBody", QStringLiteral("id_token=%1&providerId=google.com").arg(googleIdToken)},
            {"requestUri", "http://localhost"}, {"returnSecureToken", true}}).toJson(QJsonDocument::Compact);
        post(QUrl(QStringLiteral("https://identitytoolkit.googleapis.com/v1/accounts:signInWithIdp?key=%1").arg(m_target->apiKey)),
            kJson, body, {{"X-Firebase-AppCheck", m_appCheck.toUtf8()}}, [this, gen, retry](const HttpGetter::Reply& r) {
                if (gen != m_gen)
                    return;
                const QJsonObject j = obj(r);
                if (failed(r) || r.status != 200 || j.value("idToken").toString().isEmpty()
                    || j.value("localId").toString().isEmpty())
                    return signInFailed(retry);
                m_fbIdToken = j.value("idToken").toString();
                m_firebaseRefresh = j.value("refreshToken").toString();
                m_fbExpMs = m_now() + asInt(j.value("expiresIn")) * 1000;
                m_uid = j.value("localId").toString();
                m_email = j.value("email").toString();
                m_project = m_target->projectId;
                if (!save())
                    return signInFailed(QStringLiteral("Could not save the sign-in. Try again."));
                m_deviceCode.clear();
                m_userCode.clear();
                m_verificationUrl.clear();
                m_message.clear();
                setState(QStringLiteral("signedIn"));
                emit signedIn(m_uid);
            });
    });
}

bool AccountSession::fresh(qint64 expMs, const QString& token) const
{
    return !token.isEmpty() && expMs - m_now() > kRefreshAheadMs;
}

AccountSession::Headers AccountSession::headers() const
{
    return {{"authorization", "Bearer " + m_fbIdToken.toUtf8()}, {"x-firebase-appcheck", m_appCheck.toUtf8()}};
}

void AccountSession::invalidate()
{
    m_fbExpMs = 0;
    m_appCheckExpMs = 0;
}

void AccountSession::withHeaders(std::function<void(Headers)> use)
{
    if (m_state != QStringLiteral("signedIn") || !m_target)
        return use({});
    if (fresh(m_fbExpMs, m_fbIdToken) && fresh(m_appCheckExpMs, m_appCheck))
        return use(headers());
    m_waiters.push_back(std::move(use));
    if (!m_refreshing)
        startRefresh();
}

void AccountSession::googleRefresh(std::function<void(Outcome, const QString&)> done)
{
    post(QUrl(QStringLiteral("https://oauth2.googleapis.com/token")), kForm,
        form({{"client_id", m_target->tvClientId}, {"client_secret", m_target->tvClientSecret},
            {"refresh_token", m_googleRefresh}, {"grant_type", "refresh_token"}}),
        {}, [this, done = std::move(done)](const HttpGetter::Reply& r) {
            m_offline = r.offline;
            const QJsonObject o = obj(r);
            if (!failed(r) && r.status == 200 && !o.value("id_token").toString().isEmpty())
                return done(Outcome::Ok, o.value("id_token").toString());
            if (!failed(r) && o.value("error").toString() == QStringLiteral("invalid_grant"))
                return done(Outcome::Expired, {});
            done(Outcome::Transient, {});
        });
}

void AccountSession::startRefresh()
{
    m_refreshing = true;
    m_offline = false;
    const int gen = m_gen;
    if (fresh(m_appCheckExpMs, m_appCheck))
        return refreshFirebase();
    googleRefresh([this, gen](Outcome o, const QString& idToken) {
        if (gen != m_gen)
            return;
        if (o != Outcome::Ok)
            return finishRefresh(o);
        callFunction(idToken, [this, gen](Outcome o2, const QString& token, qint64 expMs) {
            if (gen != m_gen)
                return;
            if (o2 != Outcome::Ok)
                return finishRefresh(o2);
            m_appCheck = token;
            m_appCheckExpMs = expMs;
            refreshFirebase();
        });
    });
}

void AccountSession::refreshFirebase()
{
    if (fresh(m_fbExpMs, m_fbIdToken))
        return finishRefresh(Outcome::Ok);
    const int gen = m_gen;
    post(QUrl(QStringLiteral("https://securetoken.googleapis.com/v1/token?key=%1").arg(m_target->apiKey)), kForm,
        form({{"grant_type", "refresh_token"}, {"refresh_token", m_firebaseRefresh}}),
        {{"X-Firebase-AppCheck", m_appCheck.toUtf8()}}, [this, gen](const HttpGetter::Reply& r) {
            if (gen != m_gen)
                return;
            m_offline = r.offline;
            const QJsonObject o = obj(r);
            if (!failed(r) && r.status == 200 && !o.value("id_token").toString().isEmpty()) {
                m_fbIdToken = o.value("id_token").toString();
                m_fbExpMs = m_now() + asInt(o.value("expires_in")) * 1000;
                const QString nr = o.value("refresh_token").toString();
                if (!nr.isEmpty() && nr != m_firebaseRefresh) {
                    m_firebaseRefresh = nr;
                    save();
                }
                return finishRefresh(Outcome::Ok);
            }
            // 400 is the token endpoint refusing the refresh token (expired, user disabled or gone).
            finishRefresh(!failed(r) && r.status == 400 ? Outcome::Expired : Outcome::Transient);
        });
}

void AccountSession::finishRefresh(Outcome o)
{
    if (o == Outcome::Expired)
        return endSession(QStringLiteral("Sign-in expired. Sign in again."));
    if (o == Outcome::NotAllowed)
        return endSession(QStringLiteral("This account is not allowed."));
    m_refreshing = false;
    auto waiters = std::move(m_waiters);
    m_waiters.clear();
    for (auto& w : waiters)
        w(o == Outcome::Ok ? headers() : Headers{});
}
