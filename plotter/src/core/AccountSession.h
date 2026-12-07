#pragma once
#include "core/AccountTargets.h"
#include "core/HttpClient.h"
#include <QByteArray>
#include <QHash>
#include <QObject>
#include <QString>
#include <QTimer>
#include <functional>
#include <vector>

// Google device-code sign-in, the wa-creel App Check token and Firebase tokens for the account sync.
// Short-lived tokens live in memory only. The two refresh tokens, uid and email live in accountFile
// (mode 0600, replaced atomically) and never reach a log line.
class AccountSession : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString state READ state NOTIFY changed) // "signedOut", "waitingForCode", "signedIn"
    Q_PROPERTY(QString email READ email NOTIFY changed)
    Q_PROPERTY(QString userCode READ userCode NOTIFY changed)
    Q_PROPERTY(QString verificationUrl READ verificationUrl NOTIFY changed)
    Q_PROPERTY(QString message READ message NOTIFY changed)
public:
    AccountSession(HttpClient& http, QString accountFile, std::function<qint64()> nowMs, QObject* parent = nullptr);

    QString state() const { return m_state; }
    QString email() const { return m_email; }
    QString userCode() const { return m_userCode; }
    QString verificationUrl() const { return m_verificationUrl; }
    QString message() const { return m_message; }
    QString uid() const { return m_uid; }
    const AccountTarget* target() const { return m_target; }
    // True when the last token refresh failed because there was no network (see withHeaders).
    bool offline() const { return m_offline; }

    // Signs out first when signed in to a different project. The pointer must outlive the session.
    void setTarget(const AccountTarget* t);
    Q_INVOKABLE void signIn();
    Q_INVOKABLE void cancelSignIn();
    Q_INVOKABLE void signOut(); // deletes accountFile, keeps all data

    // Calls back with "authorization" and "x-firebase-appcheck", refreshing first when either token
    // expires within 300 s. The callback gets {} when the headers cannot be had. Then state() tells
    // why: signedOut means the session ended; signedIn means a transient failure (offline, a 5xx),
    // the session is kept and the caller retries later. After a 401 from a sync call, call
    // invalidate() and then withHeaders() again, once.
    void withHeaders(std::function<void(QHash<QByteArray, QByteArray>)> use);
    void invalidate();

    // One poll of Google's token endpoint. The timer calls it; tests call it directly.
    void pollNow();
    int pollIntervalMs() const { return m_pollMs; }

signals:
    void changed();
    void signedIn(QString uid);
    void signedOut();

private:
    enum class Outcome { Ok, Transient, Expired, NotAllowed };
    using Headers = QHash<QByteArray, QByteArray>;

    void post(const QUrl& url, const QByteArray& contentType, const QByteArray& body, const Headers& extra,
        std::function<void(const HttpGetter::Reply&)> done);
    void callFunction(const QString& googleIdToken, std::function<void(Outcome, const QString&, qint64)> done);
    void googleRefresh(std::function<void(Outcome, const QString&)> done);
    void startRefresh();
    void refreshFirebase();
    void finishRefresh(Outcome o);
    bool fresh(qint64 expMs, const QString& token) const;
    Headers headers() const;
    void signInFailed(const QString& msg);
    void finishSignIn(const QString& googleIdToken);
    void endSession(const QString& msg);
    void clearTokens();
    void load();
    bool save() const;
    void setState(const QString& s);

    HttpClient& m_http;
    QString m_file;
    std::function<qint64()> m_now;
    const AccountTarget* m_target = nullptr;
    QString m_state = QStringLiteral("signedOut");
    QString m_email, m_uid, m_userCode, m_verificationUrl, m_message;
    QString m_project, m_googleRefresh, m_firebaseRefresh;
    QString m_fbIdToken, m_appCheck;
    qint64 m_fbExpMs = 0, m_appCheckExpMs = 0;
    QString m_deviceCode;
    qint64 m_codeExpiresMs = 0;
    int m_pollMs = 5000;
    int m_gen = 0; // bumps whenever a sign-in or a session ends, so late replies are dropped
    QTimer m_poll;
    bool m_refreshing = false;
    bool m_offline = false;
    std::vector<std::function<void(Headers)>> m_waiters;
};
