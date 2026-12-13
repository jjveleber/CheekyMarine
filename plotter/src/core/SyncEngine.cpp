#include "core/SyncEngine.h"
#include "core/Firestore.h"
#include "core/Catches.h"
#include "core/Settings.h"
#include "core/SyncCore.h"
#include "core/SyncStore.h"
#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QDebug>
#include <QUrlQuery>
#include <algorithm>
#include <array>
#include <cmath>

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
constexpr int kCatchPage = 300;
constexpr int kCapScan = 50;

// A remote tombstone carries only id, deviceId, updatedAt and deleted: put it on the local row, which keeps
// its other columns (a bare tombstone would break the NOT NULL columns of an existing row).
Catch tombstoneOver(Catch local, const Catch& remote)
{
    local.deleted = true;
    local.updatedAt = remote.updatedAt;
    return local;
}
} // namespace

SyncEngine::SyncEngine(AccountSession& account, HttpClient& http, SyncStore& sync, CatchStore& catches, CatchLog& log,
    TrackStore& tracks, Settings& settings, QString photoDir, std::function<qint64()> nowMs, QObject* parent)
    : QObject(parent), m_account(account), m_http(http), m_sync(sync), m_catches(catches), m_log(log), m_tracks(tracks),
      m_settings(settings), m_photoDir(std::move(photoDir)), m_photos(m_photoDir), m_now(std::move(nowMs))
{
    m_next.setSingleShot(true);
    connect(&m_next, &QTimer::timeout, this, &SyncEngine::triggerScheduled);
    m_periodic.setInterval(kPeriodMs);
    m_holdCap.setSingleShot(true);
    connect(&m_holdCap, &QTimer::timeout, this, &SyncEngine::holdCapReached);
    connect(&m_log, &CatchLog::sheetOpenChanged, this, &SyncEngine::sheetOpenChanged);
    connect(&m_periodic, &QTimer::timeout, this, &SyncEngine::triggerScheduled);
    connect(&m_account, &AccountSession::signedIn, this, [this](const QString& uid) {
        switchAccountIfNeeded(uid); // before the first pass of this account
        m_periodic.start();
        syncNow();
    });
    connect(&m_account, &AccountSession::signedOut, this, [this] {
        // Sign out keeps every row; it only stops the engine (spec 6.8).
        m_periodic.stop();
        m_backoffS = kBackoffFirstS;
        setStatus(QString());
        m_deviceTouched = false; // the next account gets its own device doc
        m_trackClearedBefore = 0;
        m_trackPointCount = 0;
        m_next.stop();
        m_nextDelayMs = -1;
        m_queued = false;
        m_queuedSyncNow = false;
        m_wantFull = false;
        m_lastFullStart = -1;
        m_holdCap.stop(); // the hold is never kept across accounts (spec 6.2)
        m_capReached = false;
        m_windowUntil = 0;
        m_lastOk = true;
        m_lastPassEnd = -1;
        updatePeriod();
    });
    connect(&m_log, &CatchLog::created, this, [this] {
        startWindow();
        // A Fish tap with the sheet already open leaves setSheetOpen(true) a no-op, so no
        // sheetOpenChanged: a create (not a pin tap) puts the hold and its cap back (spec 6.2, 6.7).
        if (m_log.sheetOpen()) {
            m_capReached = false;
            m_holdCap.start(kHoldCapMs);
        }
    });
    connect(&m_log, &CatchLog::edited, this, [this] {
        emit statusChanged(); // pending (a NOTIFY of statusChanged) changed with the edit
        schedule(kEditDelayMs);
    });
    if (m_account.state() == QStringLiteral("signedIn")) {
        m_periodic.start();
        schedule(0);
    }
}

void SyncEngine::startWindow() { m_windowUntil = m_now() + kWindowMs; }

void SyncEngine::updatePeriod()
{
    const int want = m_onPower && m_lastOk ? kPowerPeriodMs : kPeriodMs;
    if (m_periodic.interval() == want)
        return; // unchanged on a power change: the timer is left running (spec 6.4 says restart; leaving it is equivalent or better)
    m_periodic.setInterval(want); // restarts a running timer
}

void SyncEngine::setOnPower(bool onPower)
{
    if (m_onPower == onPower)
        return;
    m_onPower = onPower;
    updatePeriod();
    if (onPower && m_periodic.isActive() && m_lastOk && m_lastPassEnd >= 0 && m_now() - m_lastPassEnd >= kPowerPeriodMs)
        schedule(0);
}

void SyncEngine::networkUp()
{
    m_wantFull = true;
    schedule(0);
}

bool SyncEngine::held() const { return m_log.sheetOpen() && !m_capReached; }

// Spec 6.7: the cap ends the pause while the sheet is still open: one pass at once, then the normal timers.
void SyncEngine::holdCapReached()
{
    if (!m_log.sheetOpen())
        return;
    m_capReached = true;
    triggerScheduled();
}

void SyncEngine::sheetOpenChanged()
{
    if (m_log.sheetOpen()) {
        if (!m_holdCap.isActive() && !m_capReached)
            m_holdCap.start(kHoldCapMs); // counts from when the hold turned on, not restarted by a pin switch
        return;
    }
    m_holdCap.stop();
    m_capReached = false;
    schedule(0); // spec 6.2: what came due while held runs now
}

int SyncEngine::pendingForSignOut() { return m_sync.pendingCount(); }

// Spec 6.8. The new uid is stored LAST, so a power cut part way leaves the old uid and the next pass (startPass
// calls this too, so a restored session is covered) runs the whole reset again. Every step is safe to repeat: the photo files go first, while the rows that name them still
// exist, so a repeat still finds them.
void SyncEngine::switchAccountIfNeeded(const QString& uid)
{
    const QString stored = m_sync.value(QStringLiteral("uid"));
    if (stored == uid)
        return;
    if (!stored.isEmpty()) {
        for (const QString& id : m_sync.catchIdsToReset(m_settings.deviceId()))
            m_photos.removeCatch(id);
        m_sync.deleteCatchesNotFrom(m_settings.deviceId());
        m_sync.clearPhotoOfOwn(m_settings.deviceId()); // after the files are gone, before the unsent marks
        m_sync.clearRemote();
        m_sync.markAllUnsent();
        m_sync.setValue(QStringLiteral("lastCatchPull"), QStringLiteral(""));
        m_sync.setValue(QStringLiteral("lastTrackPull"), QStringLiteral(""));
        m_sync.setValue(QStringLiteral("clearedBefore"), QStringLiteral(""));
    }
    m_sync.setValue(QStringLiteral("uid"), uid);
    if (!stored.isEmpty()) {
        m_log.reload();
        emit phoneTracksChanged();
        emit photosChanged();
    }
}

int SyncEngine::pending() const { return m_sync.pendingCount(); }

QList<RemotePoint> SyncEngine::remotePoints() const { return m_sync.remotePoints(); }

QVariantMap SyncEngine::phoneSummary() const
{
    const QList<RemotePoint> pts = m_sync.remotePoints(); // by t ascending
    if (pts.isEmpty())
        return {{QStringLiteral("count"), 0}, {QStringLiteral("firstMs"), 0}, {QStringLiteral("lastMs"), 0}};
    return {{QStringLiteral("count"), static_cast<int>(pts.size())},
            {QStringLiteral("firstMs"), pts.first().t * 1000},
            {QStringLiteral("lastMs"), pts.last().t * 1000}};
}

void SyncEngine::syncNow()
{
    m_wantFull = true;
    if (m_running)
        m_queuedSyncNow = true;
    requestPass();
}

void SyncEngine::requestPass()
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
    if (held())
        return; // spec 6.7: the hold turning off schedules the pass (m_wantFull is kept for it)
    requestPass();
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
    switchAccountIfNeeded(m_account.uid()); // also covers a restored session whose uid was saved before the reset ran
    m_next.stop();
    m_nextDelayMs = -1;
    m_running = true;
    m_queued = false;
    m_queuedSyncNow = false;
    const qint64 now = m_now();
    m_passFull = m_wantFull || m_lastFullStart < 0 || now - m_lastFullStart >= kFullEveryMs;
    m_wantFull = false;
    if (m_passFull)
        m_lastFullStart = now;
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
    if (!m_passFull && index >= 5)
        return finishPass(); // a light pass skips the track steps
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
    if (m_account.state() != QStringLiteral("signedIn"))
        return; // signed out during the pass: no status, no retry timer
    if (!m_ended) {
        m_lastOk = !m_failedOffline && !m_failedOther;
        m_lastPassEnd = m_now();
    }
    if (m_ended) {
        emit statusChanged();
    } else if (m_failedOffline && !m_failedOther) {
        setStatus(QStringLiteral("Offline")); // no backoff growth, no window step: the 15 minute timer or a trigger tries again
    } else if (m_failedOther || m_failedOffline) {
        setStatus(m_error.isEmpty() ? QStringLiteral("Sync failed, trying again soon") : m_error);
        failBackoff();
    } else {
        m_backoffS = kBackoffFirstS;
        const QDateTime t = QDateTime::fromMSecsSinceEpoch(m_now()).toLocalTime();
        setStatus(QStringLiteral("Last sync: ") + QLocale::c().toString(t, QStringLiteral("h:mm AP")));
        if (m_now() < m_windowUntil)
            schedule(kWindowStepMs); // spec 6.3: 30 s after the pass ended
    }
    if (!m_ended) {
        updatePeriod();
        m_periodic.start(); // the period counts from the end of the pass, so a window never stacks with it
    }
    if (m_queued && !m_ended) {
        if (held() && !m_queuedSyncNow)
            m_queued = false; // spec 6.7: a queued trigger waits for the hold to turn off, which schedules it
        else
            requestPass();
    }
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
            m_trackPointCount = 0;
            const QJsonObject fields{{"createdAt", intV(now)}, {"lastSeenAt", intV(now)}, {"trackPointCount", intV(0)},
                {"trackClearedBefore", intV(0)}};
            const QJsonObject body{{"writes", QJsonArray{fs::updateWrite(docName(userPath()), fields, false, false)}}};
            return call("POST", QUrl(docs() + ":commit"), json(body), [=](const Answer& c) { done(fromAnswer(c)); });
        }
        if (a.kind != Answer::Replied || fromAnswer(a).kind != StepResult::Ok)
            return done(fromAnswer(a));
        const QJsonObject userFields = QJsonDocument::fromJson(a.reply.body).object()["fields"].toObject();
        m_trackClearedBefore = msOf(userFields["trackClearedBefore"]);
        m_trackPointCount = msOf(userFields["trackPointCount"]);
        if (!m_passFull)
            return done({});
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

// Step 3 (spec 6.6): a phone Clear. When the user doc's trackClearedBefore (read by step 1) is newer than the one
// stored, the phone's points up to it go and the new cutoff is stored. This runs before the track push (step 6),
// which reads the stored cutoff, so the same pass already skips the boat's points up to it. The boat's own tracks
// and track_points are never touched: a Clear removes them from the account only.
void SyncEngine::pullUser(Done done)
{
    const qint64 stored = m_sync.value(QStringLiteral("clearedBefore")).toLongLong();
    if (m_trackClearedBefore > stored) {
        m_sync.dropRemoteUpTo(m_trackClearedBefore / 1000);
        m_sync.setValue(QStringLiteral("clearedBefore"), QString::number(m_trackClearedBefore));
        emit phoneTracksChanged();
    }
    done({});
}

// Step 7 (spec 6.6). Chunks from this device are skipped, and so are points at or before the stored Clear cutoff
// (whole seconds against a cutoff in ms). The cursor lastTrackPull is the exact serverUpdatedAt text of the newest
// chunk seen (like lastCatchPull), compared through timestampSortKey.
// Later pulls: sinceQuery ascending, paged by moving the cursor after each page; the cursor is stored per page.
// First pull (cursor empty): serverUpdatedAt DESCENDING, pages of 50, each page after the oldest text seen
// (LESS_THAN), until 10000 points from other devices are collected, a short page, or a page that does not move
// the cursor (a full page of equal times would be asked for forever). The cursor is stored once, at the end, as the
// newest text seen; a failure part way leaves it empty so the next pass starts over (adds are idempotent).
// Chunks sharing one exact serverUpdatedAt across a page edge could be skipped on a descending first pull: wa-creel
// stamps each chunk with its own commit time, so that is accepted.
struct SyncEngine::TrackPull {
    bool first = false;
    QString cursor; // later: lastTrackPull so far; first: the oldest text seen, empty before the first page
    QString newest, newestKey;
    int collected = 0;
    bool changed = false;
};

namespace {
constexpr int kTrackPage = 50;
constexpr int kFirstPullPoints = 10000;

QJsonObject beforeQueryDesc(const QString& beforeText, int limit)
{
    const QJsonObject field{{"fieldPath", "serverUpdatedAt"}};
    QJsonObject q{{"from", QJsonArray{QJsonObject{{"collectionId", "trackChunks"}}}},
        {"orderBy", QJsonArray{QJsonObject{{"field", field}, {"direction", "DESCENDING"}}}}, {"limit", limit}};
    if (!beforeText.isEmpty())
        q["where"] = QJsonObject{{"fieldFilter", QJsonObject{{"field", field}, {"op", "LESS_THAN"},
            {"value", QJsonObject{{"timestampValue", beforeText}}}}}};
    return {{"structuredQuery", q}};
}
} // namespace

void SyncEngine::pullTracks(Done done)
{
    auto st = std::make_shared<TrackPull>();
    st->cursor = m_sync.value(QStringLiteral("lastTrackPull"));
    st->first = st->cursor.isEmpty();
    pullTrackPage(done, st);
}

void SyncEngine::pullTrackPage(Done done, std::shared_ptr<TrackPull> st)
{
    const QJsonObject query = st->first ? beforeQueryDesc(st->cursor, kTrackPage) : fs::sinceQuery("trackChunks", st->cursor, kTrackPage);
    call("POST", QUrl(docs() + "/" + userPath() + ":runQuery"), json(query), [=, this](const Answer& a) {
        const StepResult r = fromAnswer(a);
        if (r.kind != StepResult::Ok) {
            if (st->changed)
                emit phoneTracksChanged();
            return done(r);
        }
        const qint64 clearedMs = m_sync.value(QStringLiteral("clearedBefore")).toLongLong();
        const QString cursorKey = fs::timestampSortKey(st->cursor);
        QString oldestKey;
        QList<RemotePoint> add;
        int n = 0;
        for (const QJsonValue& row : QJsonDocument::fromJson(a.reply.body).array()) {
            const QJsonObject doc = row.toObject()["document"].toObject();
            if (doc.isEmpty())
                continue; // the empty-result marker
            ++n;
            QString text;
            const std::optional<fs::Chunk> chunk = fs::chunkFromDoc(doc, nullptr, &text);
            const QString key = fs::timestampSortKey(text);
            if (!key.isEmpty()) {
                if (key > st->newestKey) {
                    st->newest = text;
                    st->newestKey = key;
                }
                if (oldestKey.isEmpty() || key < oldestKey) {
                    oldestKey = key;
                    if (st->first)
                        st->cursor = text;
                }
            }
            if (!chunk || chunk->deviceId == m_settings.deviceId())
                continue;
            for (const auto& p : chunk->points)
                if (qint64(p[0]) * 1000 > clearedMs)
                    add.append({chunk->deviceId, qint64(p[0]), p[1], p[2]});
        }
        if (!add.isEmpty()) {
            m_sync.addRemotePoints(add, kFirstPullPoints);
            st->collected += add.size();
            st->changed = true;
        }
        bool moved;
        if (st->first) {
            moved = !oldestKey.isEmpty() && (cursorKey.isEmpty() || oldestKey < cursorKey);
        } else {
            moved = st->newestKey > cursorKey;
            if (moved) {
                st->cursor = st->newest;
                m_sync.setValue(QStringLiteral("lastTrackPull"), st->newest);
            }
        }
        // A full page that did not move the cursor would be asked for again forever: stop.
        if (n >= kTrackPage && moved && (!st->first || st->collected < kFirstPullPoints))
            return pullTrackPage(done, st);
        if (st->first && !st->newest.isEmpty())
            m_sync.setValue(QStringLiteral("lastTrackPull"), st->newest);
        if (st->changed)
            emit phoneTracksChanged();
        done({});
    });
}

// Step 5 (spec 6.4). Every live catch with a photo version and no file is fetched, one at a time. A 404 (the phone
// may not have uploaded yet) is no failure: the first one for a version stores its time in sync_state,
// photoMiss:<id>:<version>, and the version is left alone once kPhotoGiveUpMs have passed since then (spec 6.9). A 200
// that is not a JPEG starts the clock too, so it cannot repeat forever. Old photoTries:* rows from earlier builds are
// not read. Any other status is a failure that does not count (the server may be having a bad moment); offline ends the pass.
constexpr qint64 kPhotoGiveUpMs = 5LL * 3600 * 1000;

void SyncEngine::fetchPhotos(Done done)
{
    auto list = std::make_shared<QList<Catch>>();
    for (const Catch& c : m_catches.live())
        if (c.hasPhoto && !c.photoVersion.isEmpty() && !m_photos.has(c.id, c.photoVersion))
            list->append(c);
    auto changed = std::make_shared<bool>(false);
    // One reload for the whole step (CatchLog::reload runs off photosChanged), so the open catch sheet shows each
    // photo once the step ends.
    fetchPhotoFrom(list, 0, {}, changed, [=, this](StepResult r) {
        if (*changed)
            emit photosChanged();
        done(r);
    });
}

void SyncEngine::fetchPhotoFrom(std::shared_ptr<QList<Catch>> list, int i, StepResult firstFailure, std::shared_ptr<bool> changed, Done done)
{
    auto gaveUp = [this](const Catch& c) {
        const QString first = m_sync.value(QStringLiteral("photoMiss:%1:%2").arg(c.id, c.photoVersion));
        return !first.isEmpty() && m_now() - first.toLongLong() >= kPhotoGiveUpMs;
    };
    while (i < list->size() && gaveUp(list->at(i)))
        ++i;
    if (i >= list->size())
        return done(firstFailure);
    const Catch c = list->at(i);
    const QString missKey = QStringLiteral("photoMiss:%1:%2").arg(c.id, c.photoVersion);
    // The object path is one URL segment: its slashes stay %2F (QUrl::fromEncoded keeps the text as given).
    const QByteArray object = QUrl::toPercentEncoding(
        QStringLiteral("users/%1/catches/%2/%3.jpg").arg(m_account.uid(), c.id, c.photoVersion));
    const QUrl url = QUrl::fromEncoded("https://firebasestorage.googleapis.com/v0/b/" + m_account.target()->bucket.toUtf8()
                                       + "/o/" + object + "?alt=media");
    auto countMiss = [=, this] {
        if (m_sync.value(missKey).isEmpty())
            m_sync.setValue(missKey, QString::number(m_now()));
    };
    call("GET", url, {}, [=, this](const Answer& a) {
        auto next = [=, this](StepResult failure) { fetchPhotoFrom(list, i + 1, failure, changed, done); };
        if (a.kind == Answer::Replied && a.reply.status == 404) {
            countMiss();
            return next(firstFailure);
        }
        const StepResult r = fromAnswer(a);
        if (r.kind == StepResult::Offline || r.kind == StepResult::Ended)
            return done(r);
        if (r.kind != StepResult::Ok)
            return next(firstFailure.kind == StepResult::Ok ? r : firstFailure);
        if (!a.reply.body.startsWith("\xFF\xD8")) {
            countMiss();
            return next(firstFailure);
        }
        if (m_photos.write(c.id, c.photoVersion, a.reply.body)) {
            *changed = true;
        } else {
            qWarning().noquote() << "Photo not saved:" << c.id;
        }
        next(firstFailure);
    });
}

// Step 4 (spec 6.3). lastCatchPull is the exact serverUpdatedAt text of the newest doc seen (microseconds kept),
// so the next query's "greater than" never skips or repeats a doc. Texts with different fraction lengths are
// compared through timestampSortKey, never as raw strings.
void SyncEngine::syncCatches(Done done) { pullCatchPage(done, false); }

void SyncEngine::pullCatchPage(Done done, bool changed)
{
    const QString after = m_sync.value("lastCatchPull");
    const QByteArray body = json(fs::sinceQuery("catches", after, kCatchPage));
    call("POST", QUrl(docs() + "/" + userPath() + ":runQuery"), body, [=, this](const Answer& a) {
        const StepResult r = fromAnswer(a);
        if (r.kind != StepResult::Ok) {
            if (changed)
                m_log.reload();
            return done(r);
        }
        const QString afterKey = fs::timestampSortKey(after);
        QString newest = after, newestKey = afterKey;
        int n = 0;
        bool applied = changed;
        const QJsonArray rows = QJsonDocument::fromJson(a.reply.body).array();
        for (const QJsonValue& row : rows) {
            const QJsonObject doc = row.toObject()["document"].toObject();
            if (doc.isEmpty())
                continue; // the empty-result marker
            ++n;
            QString text;
            const std::optional<Catch> rec = fs::catchFromDoc(doc, nullptr, &text);
            const QString key = fs::timestampSortKey(text);
            if (!key.isEmpty() && key > newestKey) {
                newest = text;
                newestKey = key;
            }
            if (rec)
                applied = mergeRemoteCatch(*rec) || applied;
        }
        const bool moved = newestKey > afterKey;
        if (moved)
            m_sync.setValue("lastCatchPull", newest);
        // A full page that did not move the cursor would be asked for again forever: stop.
        if (n >= kCatchPage && moved)
            return pullCatchPage(done, applied);
        if (applied)
            m_log.reload();
        pushCatchFrom(std::make_shared<QList<Catch>>(m_sync.pendingCatches()), 0, {}, false, done);
    });
}

// wa-creel pullCatches (sync.js). A local win keeps the row and queues it again (live or tombstone), so a copy that fell behind on the account converges.
bool SyncEngine::mergeRemoteCatch(const Catch& rec)
{
    std::optional<Catch> local = m_catches.get(rec.id);
    if (!local)
    {
        const bool applied = !rec.deleted && m_sync.applyRemoteCatch(rec);
        if (applied)
            startWindow(); // spec 6.3: a catch new to this plotter, from any other device
        return applied;
    }
    bool changed = false;
    if (!local->deleted && !rec.photoRemoved.isEmpty() && local->photoRemoved != rec.photoRemoved) {
        // The account flagged a photo as removed: applies whichever side is newer. Saving does not touch
        // updated_at or synced_updated_at, so this alone never makes the row pending.
        local->photoRemoved = rec.photoRemoved;
        if (local->photoVersion == rec.photoRemoved) {
            const bool hadFile = m_photos.has(local->id, local->photoVersion);
            local->hasPhoto = false;
            local->photoVersion.clear();
            m_photos.removeCatch(local->id); // no version remains
            if (hadFile)
                emit photosChanged();
        }
        changed = m_catches.save(*local);
    }
    switch (resolveCatch(*local, rec)) {
    case Winner::Remote: {
        const bool won = m_sync.applyRemoteCatch(rec.deleted ? tombstoneOver(*local, rec) : rec);
        if (won && rec.deleted)
            m_photos.removeCatch(local->id); // a deleted catch keeps no photo files
        return won || changed;
    }
    case Winner::Same: m_sync.markCatchSynced(local->id, local->updatedAt); break; // the account has this edit
    case Winner::Local: m_sync.markCatchUnsent(local->id); break; // the account is behind: push ours back
    }
    return changed;
}

// Each pending catch is one commit. 200: mark it sent (not when it was edited meanwhile). 403: an edit hit a
// remote tombstone, so read the doc and let the delete win; any other refusal is logged and the row stays pending.
void SyncEngine::pushCatchFrom(std::shared_ptr<QList<Catch>> list, int i, StepResult firstFailure, bool changed, Done done)
{
    if (i >= list->size()) {
        if (changed)
            m_log.reload();
        return done(firstFailure);
    }
    const Catch c = list->at(i);
    const QJsonObject write = fs::updateWrite(docName(userPath() + "/catches/" + c.id),
        c.deleted ? fs::tombstoneFields(c) : fs::catchFields(c), true);
    auto next = [=, this](StepResult failure, bool ch) { pushCatchFrom(list, i + 1, failure, ch, done); };
    auto stop = [=, this](const StepResult& r) {
        if (changed)
            m_log.reload();
        done(r);
    };
    call("POST", QUrl(docs() + ":commit"), json({{"writes", QJsonArray{write}}}), [=, this](const Answer& a) {
        const StepResult r = fromAnswer(a);
        if (r.kind == StepResult::Ok) {
            m_sync.markCatchSynced(c.id, c.updatedAt);
            return next(firstFailure, changed);
        }
        if (a.kind == Answer::Replied && a.reply.status == 403) {
            return call("GET", QUrl(docs() + "/" + userPath() + "/catches/" + c.id), {}, [=, this](const Answer& g) {
                const StepResult gr = fromAnswer(g);
                if (gr.kind == StepResult::Offline || gr.kind == StepResult::Ended)
                    return stop(gr);
                if (gr.kind == StepResult::Ok) {
                    const std::optional<Catch> rec = fs::catchFromDoc(QJsonDocument::fromJson(g.reply.body).object(), nullptr);
                    if (rec && rec->deleted) {
                        const Catch now = m_catches.get(c.id).value_or(c);
                        return next(firstFailure, m_sync.applyRemoteCatch(tombstoneOver(now, *rec)) || changed);
                    }
                }
                qWarning().noquote() << "Catch refused, kept pending:" << c.id;
                next(firstFailure, changed);
            });
        }
        if (r.kind == StepResult::Offline || r.kind == StepResult::Ended)
            return stop(r);
        next(firstFailure.kind == StepResult::Ok ? r : firstFailure, changed);
    });
}

// Step 6 (spec 6.5). Per track, oldest first: the stored points after max(uploaded_to, clearedBefore), as chunks
// of at most 1000, each one commit (create the chunk, must not exist, plus the count increment). 200 moves
// uploaded_to to the chunk's end. A failed precondition means an earlier pass got through and its reply was lost
// (409 ALREADY_EXISTS or 400 FAILED_PRECONDITION, by path): GET that chunk, move uploaded_to to its end only (it may
// hold fewer points than ours, the track having grown), and rebuild from there. Offline or an ended session stops the
// step; any other failure is kept (the first one) and the step moves to the next track. The active track's buffered
// points are not in the store and wait for a later pass.
void SyncEngine::pushTracks(Done done)
{
    auto ids = std::make_shared<QList<qint64>>();
    for (const TrackInfo& t : m_sync.tracksOldestFirst())
        ids->append(t.id);
    pushTrackFrom(ids, 0, {}, done);
}

void SyncEngine::pushTrackFrom(std::shared_ptr<QList<qint64>> ids, int ti, StepResult firstFailure, Done done)
{
    if (ti >= ids->size())
        return trimCap(firstFailure, done);
    const qint64 id = ids->at(ti);
    const double cleared = m_sync.value(QStringLiteral("clearedBefore")).toLongLong() / 1000.0;
    const qint64 afterSec = qint64(std::floor(std::max(m_sync.uploadedTo(id).value_or(0.0), cleared)));
    auto chunks = std::make_shared<QList<fs::Chunk>>(
        makeChunks(m_settings.deviceId(), m_sync.pointsAfter(id, double(afterSec)), afterSec));
    pushChunkFrom(ids, ti, chunks, 0, firstFailure, done);
}

void SyncEngine::pushChunkFrom(std::shared_ptr<QList<qint64>> ids, int ti, std::shared_ptr<QList<fs::Chunk>> chunks, int ci,
    StepResult firstFailure, Done done)
{
    if (ci >= chunks->size())
        return pushTrackFrom(ids, ti + 1, firstFailure, done);
    const qint64 trackId = ids->at(ti);
    const fs::Chunk chunk = chunks->at(ci);
    const QString chunkRel = userPath() + "/trackChunks/" + chunk.id();
    const QJsonArray writes{fs::updateWrite(docName(chunkRel), fs::chunkFields(chunk), true, false),
        fs::incrementWrite(docName(userPath()), QStringLiteral("trackPointCount"), chunk.points.size())};
    auto nextTrack = [=, this](StepResult failure) { pushTrackFrom(ids, ti + 1, failure, done); };
    call("POST", QUrl(docs() + ":commit"), json({{"writes", writes}}), [=, this](const Answer& a) {
        const StepResult r = fromAnswer(a);
        if (r.kind == StepResult::Ok) {
            m_sync.setUploadedTo(trackId, double(chunk.end));
            m_trackPointCount += chunk.points.size();
            return pushChunkFrom(ids, ti, chunks, ci + 1, firstFailure, done);
        }
        const bool precondition = a.kind == Answer::Replied
            && (a.reply.status == 409 || (a.reply.status == 400 && a.reply.body.contains("FAILED_PRECONDITION")));
        if (!precondition) {
            if (r.kind == StepResult::Offline || r.kind == StepResult::Ended)
                return done(r);
            return nextTrack(firstFailure.kind == StepResult::Ok ? r : firstFailure);
        }
        call("GET", QUrl(docs() + "/" + chunkRel), {}, [=, this](const Answer& g) {
            const StepResult gr = fromAnswer(g);
            if (gr.kind != StepResult::Ok) {
                if (gr.kind == StepResult::Offline || gr.kind == StepResult::Ended)
                    return done(gr);
                return nextTrack(firstFailure.kind == StepResult::Ok ? gr : firstFailure);
            }
            const std::optional<fs::Chunk> have = fs::chunkFromDoc(QJsonDocument::fromJson(g.reply.body).object(), nullptr);
            const qint64 uploaded = qint64(std::floor(m_sync.uploadedTo(trackId).value_or(0.0)));
            if (!have || have->end <= uploaded) { // no way forward: would ask for the same chunk again
                StepResult bad;
                bad.kind = StepResult::Failed;
                bad.error = QStringLiteral("Sync failed: a track chunk on the account could not be read");
                return nextTrack(firstFailure.kind == StepResult::Ok ? bad : firstFailure);
            }
            m_sync.setUploadedTo(trackId, double(have->end));
            pushTrackFrom(ids, ti, firstFailure, done); // rebuild from the existing chunk's end
        });
    });
}

// wa-creel enforceCap: while the account count is over the cap, read the oldest 50 chunks (by start, every device)
// and delete from the front until the count would be under, in one commit with a matching negative increment.
// Stops when under the cap, when a scan returns nothing, or on any failure (the next pass tries again).
void SyncEngine::trimCap(StepResult firstFailure, Done done)
{
    if (m_trackPointCount <= m_cap)
        return done(firstFailure);
    const QJsonObject query{{"structuredQuery",
        QJsonObject{{"from", QJsonArray{QJsonObject{{"collectionId", "trackChunks"}}}},
            {"orderBy", QJsonArray{QJsonObject{{"field", QJsonObject{{"fieldPath", "start"}}}, {"direction", "ASCENDING"}}}},
            {"limit", kCapScan}}}};
    auto fail = [=](const StepResult& r) { done(firstFailure.kind == StepResult::Ok ? r : firstFailure); };
    call("POST", QUrl(docs() + "/" + userPath() + ":runQuery"), json(query), [=, this](const Answer& a) {
        const StepResult r = fromAnswer(a);
        if (r.kind != StepResult::Ok)
            return (r.kind == StepResult::Offline || r.kind == StepResult::Ended) ? done(r) : fail(r);
        QJsonArray writes;
        qint64 left = m_trackPointCount, dropped = 0;
        for (const QJsonValue& row : QJsonDocument::fromJson(a.reply.body).array()) {
            const QJsonObject doc = row.toObject()["document"].toObject();
            if (doc.isEmpty())
                continue;
            if (left <= m_cap)
                break;
            const QJsonObject f = doc["fields"].toObject();
            qint64 n = msOf(f["n"]);
            if (n == 0)
                n = f["points"].toObject()["arrayValue"].toObject()["values"].toArray().size() / 3;
            writes.append(QJsonObject{{"delete", doc["name"].toString()}});
            left -= n;
            dropped += n;
        }
        if (writes.isEmpty())
            return done(firstFailure); // nothing left to drop
        writes.append(fs::incrementWrite(docName(userPath()), QStringLiteral("trackPointCount"), -dropped));
        call("POST", QUrl(docs() + ":commit"), json({{"writes", writes}}), [=, this](const Answer& c) {
            const StepResult cr = fromAnswer(c);
            if (cr.kind != StepResult::Ok)
                return (cr.kind == StepResult::Offline || cr.kind == StepResult::Ended) ? done(cr) : fail(cr);
            m_trackPointCount -= dropped;
            trimCap(firstFailure, done);
        });
    });
}
