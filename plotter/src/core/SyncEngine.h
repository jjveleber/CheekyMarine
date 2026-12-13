#pragma once
#include "core/AccountSession.h"
#include "core/HttpClient.h"
#include "core/Catches.h"
#include "core/Firestore.h"
#include "core/PhotoFiles.h"
#include "core/SyncCore.h"
#include <QByteArray>
#include <QObject>
#include <QString>
#include <QTimer>
#include <QUrl>
#include <QVariantMap>
#include <array>
#include <functional>
#include <memory>

class Settings;
class CatchStore;
class CatchLog;
class SyncStore;
class TrackStore;

// Runs the account sync passes on the main thread (spec 6.2): user touch, device touch, user pull,
// catches, photos, track push, track pull. Each step is a member that takes a continuation. A failed
// touch ends the pass; a failure in a later step is recorded and the pass goes on.
class SyncEngine : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool running READ running NOTIFY statusChanged)
    Q_PROPERTY(QString status READ status NOTIFY statusChanged) // "Last sync: 2:20 PM", "Offline", or the last error in plain words
    Q_PROPERTY(int pending READ pending NOTIFY statusChanged)
    // The phone tracks as stored: {count, firstMs, lastMs} (epoch ms); count 0 when there are none.
    Q_PROPERTY(QVariantMap phoneSummary READ phoneSummary NOTIFY phoneTracksChanged)
public:
    static constexpr int kPeriodMs = 15 * 60 * 1000;
    static constexpr int kPowerPeriodMs = 60'000;
    static constexpr int kWindowMs = 10 * 60 * 1000;
    static constexpr int kWindowStepMs = 30'000;
    static constexpr int kEditDelayMs = 2000;
    static constexpr int kFullEveryMs = 15 * 60 * 1000;
    static constexpr int kHoldCapMs = 2 * 60 * 1000;
    static constexpr int kBackoffFirstS = 60;
    static constexpr int kBackoffMaxS = 900;
    static constexpr qint64 kAccountTrackCap = 500000;

    SyncEngine(AccountSession& account, HttpClient& http, SyncStore& sync, CatchStore& catches, CatchLog& log,
        TrackStore& tracks, Settings& settings, QString photoDir, std::function<qint64()> nowMs, QObject* parent = nullptr);

    bool running() const { return m_running; }
    QString status() const { return m_status; }
    int pending() const;
    QVariantMap phoneSummary() const;
    QList<RemotePoint> remotePoints() const;

    Q_INVOKABLE void syncNow();
    // What sign out would leave unsent on the account (the prompt before signing out).
    Q_INVOKABLE int pendingForSignOut();
    // Runs a pass after delayMs. Coalesces: the earliest request wins. During a pass it queues exactly one more.
    void schedule(int delayMs);

    // Wall power (spec 6.4): the regular period is 1 minute on power while passes end OK, else 15 minutes.
    // Going on power runs a pass at once when the last OK pass ended over a minute ago.
    void setOnPower(bool onPower);

    // Network up (spec 6.5): a full pass, which waits while the sheet hold is on (spec 6.7).
    void networkUp();
    // Sheet hold (spec 6.2, 6.7): the catch sheet is open and the 2 minute cap has not been reached.
    // While held, no pass starts from a timer or trigger; Sync now still runs.
    bool held() const;
    // Test seam: what the cap timer does when it fires.
    void holdCapReached();
    // Test seam: ms left on the cap timer, -1 when it is not running.
    int holdCapRemainingMs() const { return m_holdCap.isActive() ? m_holdCap.remainingTime() : -1; }

    // trackClearedBefore (epoch ms) as the user doc touch last read it; 0 when new or never read.
    qint64 trackClearedBefore() const { return m_trackClearedBefore; }

    // Test seams. The delay the next scheduled pass was set for, -1 when none is waiting.
    int pendingDelayMs() const { return m_nextDelayMs; }
    // The 15 minute timer's interval while it runs, -1 when stopped.
    int periodicIntervalMs() const { return m_periodic.isActive() ? m_periodic.interval() : -1; }
    // Epoch ms the catch window (spec 6.3) ends, 0 when none.
    qint64 windowUntilMs() const { return m_windowUntil; }
    // Test only: the regular timer (fire it with invokeMethod "timeout", read remainingTime()).
    QTimer& periodicTimerForTest() { return m_periodic; }
    // Whether the last started pass was full (spec 6.6): a light pass skips the lastSeenAt PATCH and steps 6 and 7.
    bool lastPassFull() const { return m_passFull; }
    // What the scheduled timer does when it fires.
    void triggerScheduled();
    // Test seam: replaces the body of steps 3 to 7 (index 2 and up). Return what the step ended with.
    enum class TestOutcome { Ok, Failed, Offline };
    void setStepHook(std::function<TestOutcome(int index)> hook) { m_stepHook = std::move(hook); }
    // Test only (the emulator test): the account track cap, kAccountTrackCap unless lowered.
    void setCapForTest(qint64 cap) { m_cap = cap; }

signals:
    void statusChanged();
    void phoneTracksChanged();
    void photosChanged();

private:
    // How one step ended. Ended: the account session is gone, the pass stops without a word.
    struct StepResult {
        enum Kind { Ok, Failed, Offline, Ended } kind = Ok;
        QString error;
    };
    using Done = std::function<void(StepResult)>;
    struct Answer {
        enum Kind { Replied, Offline, Failed, Ended } kind = Replied;
        HttpGetter::Reply reply;
        QString error;
    };
    using Got = std::function<void(const Answer&)>;
    struct StepDef {
        void (SyncEngine::*run)(Done);
        bool fatal;
    };

    static const std::array<StepDef, 7>& steps();
    void requestPass();
    void startPass();
    void runStep(int index);
    void stepDone(int index, const StepResult& r);
    void finishPass();
    void setStatus(const QString& s);
    void failBackoff();
    void startWindow();
    void sheetOpenChanged(); // turns the sheet hold and its cap on and off (spec 6.2, 6.7)
    void updatePeriod(); // sets the periodic interval from power and the last pass; restarts it when running
    void switchAccountIfNeeded(const QString& uid);

    // One Firestore call with the account headers; one retry after a 401.
    void call(const QByteArray& method, const QUrl& url, const QByteArray& body, Got got, bool retried = false);
    QString docs() const; // https://firestore.googleapis.com/v1/projects/{id}/databases/(default)/documents
    QString docName(const QString& rel) const; // projects/{id}/databases/(default)/documents/{rel}
    QString userPath() const { return QStringLiteral("users/") + m_account.uid(); }
    static StepResult fromAnswer(const Answer& a);

    void touchUser(Done done);
    void touchDevice(Done done);
    void pullUser(Done done);
    void syncCatches(Done done);
    void fetchPhotos(Done done);
    void pushTracks(Done done);
    void pullTracks(Done done);

    // Step 6 (spec 6.5): each track's chunks after its uploaded_to, then the account cap.
    void pushTrackFrom(std::shared_ptr<QList<qint64>> ids, int ti, StepResult firstFailure, Done done);
    void pushChunkFrom(std::shared_ptr<QList<qint64>> ids, int ti, std::shared_ptr<QList<fs::Chunk>> chunks, int ci,
        StepResult firstFailure, Done done);
    void trimCap(StepResult firstFailure, Done done);

    // Step 4: pull the account's catches (paged by serverUpdatedAt), then push the pending ones.
    void pullCatchPage(Done done, bool changed);
    // Step 7 (spec 6.6): one page of other devices' track chunks.
    struct TrackPull;
    void pullTrackPage(Done done, std::shared_ptr<TrackPull> st);
    bool mergeRemoteCatch(const Catch& rec); // true when the local row changed
    // Step 5 (spec 6.4): one catch at a time from `list`.
    void fetchPhotoFrom(std::shared_ptr<QList<Catch>> list, int i, StepResult firstFailure, std::shared_ptr<bool> changed, Done done);
    void pushCatchFrom(std::shared_ptr<QList<Catch>> list, int i, StepResult firstFailure, bool changed, Done done);

    AccountSession& m_account;
    HttpClient& m_http;
    SyncStore& m_sync;
    CatchStore& m_catches;
    CatchLog& m_log;
    TrackStore& m_tracks;
    Settings& m_settings;
    QString m_photoDir;
    PhotoFiles m_photos;
    std::function<qint64()> m_now;

    QTimer m_next;     // one shot: the scheduled pass
    QTimer m_holdCap;  // one shot: kHoldCapMs after the sheet hold turned on
    bool m_capReached = false; // the cap timer fired while the sheet stayed open
    QTimer m_periodic; // 1 minute on power after an OK pass, else 15 minutes, while signed in
    int m_nextDelayMs = -1;
    int m_backoffS = kBackoffFirstS;
    bool m_running = false;
    bool m_queued = false;
    bool m_queuedSyncNow = false; // the queued request includes a Sync now, which the sheet hold never waits for
    bool m_wantFull = false;  // a request asked for a full pass; kept in the queued pass too
    bool m_passFull = false;  // the pass that last started is full
    qint64 m_lastFullStart = -1; // m_now() when the last full pass started; not persisted
    bool m_onPower = false;
    bool m_lastOk = true;          // the last pass that ended (not Ended) was OK; true before any pass
    qint64 m_lastPassEnd = -1;     // m_now() when the last pass ended; -1 before any
    qint64 m_windowUntil = 0;      // epoch ms the catch window ends; 0 when none
    bool m_deviceTouched = false;
    qint64 m_trackClearedBefore = 0;
    qint64 m_cap = kAccountTrackCap; // only setCapForTest changes it
    qint64 m_trackPointCount = 0; // the account's count: as the user touch read it, plus what this run sent or trimmed
    QString m_status;
    bool m_failedOffline = false, m_failedOther = false;
    QString m_error;
    bool m_ended = false;
    std::function<TestOutcome(int)> m_stepHook;
};
