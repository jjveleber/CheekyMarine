#include "CallFetcher.h"
#include "CallData.h"
#include "CallDay.h"
#include "CallStore.h"
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSet>
#include <expected>
#include <utility>

namespace {
constexpr qint64 kAreasEveryS = 24 * 3600;
constexpr int kTransferTimeoutMs = 30000; // a stalled hotspot must end the check
const QString kUnreachable = QStringLiteral("Could not reach wa-creel");
const QString kUnreadable = QStringLiteral("wa-creel sent a call the plotter could not read");

// `path` after the base URL's own path, so a staging URL with a path keeps it.
QUrl withPath(const QUrl& base, const QString& path)
{
    QUrl u = base;
    QString prefix = base.path();
    if (prefix.endsWith(QLatin1Char('/')))
        prefix.chop(1);
    u.setPath(prefix + path);
    return u;
}
bool isOffline(QNetworkReply::NetworkError e)
{
    switch (e) {
    case QNetworkReply::HostNotFoundError:
    case QNetworkReply::NetworkSessionFailedError:
    case QNetworkReply::UnknownNetworkError:
    case QNetworkReply::TemporaryNetworkFailureError:
        return true;
    default:
        return false;
    }
}
bool ok(const HttpGetter::Reply& r) { return r.error.isEmpty() && r.status != 0; }
}

QtHttpGetter::QtHttpGetter() : m_nam(std::make_unique<QNetworkAccessManager>()) {}
QtHttpGetter::~QtHttpGetter() = default;

void QtHttpGetter::get(const QUrl& url, const QHash<QByteArray, QByteArray>& headers, std::function<void(Reply)> done)
{
    QNetworkRequest req(url);
    req.setTransferTimeout(kTransferTimeoutMs);
    for (auto it = headers.cbegin(); it != headers.cend(); ++it)
        req.setRawHeader(it.key(), it.value());
    QNetworkReply* rep = m_nam->get(req);
    QObject::connect(rep, &QNetworkReply::finished, rep, [rep, done = std::move(done)] {
        Reply r;
        r.status = rep->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        r.body = rep->readAll();
        for (const auto& p : rep->rawHeaderPairs())
            r.headers.insert(p.first.toLower(), p.second);
        // A 304 reports a protocol error in Qt; it is an answer here.
        if (rep->error() != QNetworkReply::NoError && r.status == 0) {
            r.error = rep->errorString();
            r.offline = isOffline(rep->error());
        }
        rep->deleteLater();
        done(std::move(r));
    });
}

CallFetcher::CallFetcher(HttpGetter& http, CallStore& store, std::function<QDateTime()> now, QObject* parent)
    : QObject(parent), m_http(http), m_store(store), m_now(std::move(now)), m_timer(this)
{
    m_timer.setInterval(kIntervalMs);
    connect(&m_timer, &QTimer::timeout, this, &CallFetcher::updateNow);
}

void CallFetcher::start()
{
    m_timer.start();
    updateNow();
}

QDateTime CallFetcher::lastCheck() const { return m_store.meta().lastCheckAt; }

void CallFetcher::updateNow()
{
    if (m_running)
        return;
    m_running = true;
    emit busyChanged();
    m_changed = false;
    m_offline = false;
    m_pending.reset();
    QHash<QByteArray, QByteArray> h;
    const CallStore::Meta m = m_store.meta();
    if (!m.etag.isEmpty() && m_store.state())
        h.insert("If-None-Match", m.etag.toUtf8());
    // `this` in the callbacks: main.cpp declares the getter before the fetcher, so the getter and its
    // pending replies go right after the fetcher, with no event loop between, and no reply reaches it.
    m_http.get(withPath(m_base, QStringLiteral("/api/onwater/state")), h, [this](HttpGetter::Reply r) { onState(r); });
}

void CallFetcher::onState(const HttpGetter::Reply& r)
{
    if (!ok(r)) {
        m_offline = r.offline;
        finish(kUnreachable);
        return;
    }
    if (r.status == 304) {
        m_stateResult = QStringLiteral("No change");
        fetchAreas();
        return;
    }
    if (r.status != 200) {
        finish(kUnreachable);
        return;
    }
    auto st = parseCallState(r.body);
    if (!st) {
        finish(kUnreadable);
        return;
    }
    // Saved once its areas are settled (keepPending), so a failed areas step can drop it. The only
    // parse of a new call: the store keeps it and FishingCall::reload takes it from there.
    m_stateResult = QStringLiteral("New call from ") + clock12(st->generatedAt);
    const QSet<QString> ids(st->series.keyBegin(), st->series.keyEnd());
    m_pending = Pending{r.body, QString::fromUtf8(r.headers.value("etag")), std::move(*st), ids};
    fetchAreas();
}

bool CallFetcher::unknownIds(const QSet<QString>& areaIds) const
{
    const QSet<QString> ids = m_pending ? m_pending->ids : m_store.stateIds().value_or(QSet<QString>());
    for (const QString& id : ids)
        if (!areaIds.contains(id))
            return true;
    return false;
}

bool CallFetcher::keepPending()
{
    if (!m_pending)
        return true;
    const Pending p = *std::exchange(m_pending, std::nullopt);
    if (!m_store.saveState(p.body, p.etag, p.state))
        return false;
    m_changed = true;
    return true;
}

// The areas step failed. A new state whose ids the cached outlines all have is still kept; one that
// needed the new outlines (an area rebuild) is dropped, so the old call stays until a check gets both.
void CallFetcher::areasFailed(const QString& result)
{
    const auto areaIds = m_store.areaIds();
    if (!areaIds || unknownIds(*areaIds))
        m_pending.reset();
    keepPending();
    finish(result);
}

bool CallFetcher::areasNeeded() const
{
    const auto areaIds = m_store.areaIds();
    if (!areaIds)
        return true;
    // A clock set back puts the last check in the future (age < 0): check now rather than wait for it.
    const QDateTime checked = m_store.meta().areasCheckedAt;
    const qint64 age = checked.isValid() ? checked.secsTo(m_now()) : -1;
    if (age < 0 || age > kAreasEveryS)
        return true;
    return unknownIds(*areaIds);
}

void CallFetcher::fetchAreas()
{
    if (!areasNeeded()) {
        finish(keepPending() ? m_stateResult : kUnreadable);
        return;
    }
    QHash<QByteArray, QByteArray> h;
    const QString lm = m_store.meta().lastModified;
    if (m_store.areas() && !lm.isEmpty())
        h.insert("If-Modified-Since", lm.toUtf8());
    m_http.get(withPath(m_base, QStringLiteral("/static/data/onwater_areas.json")), h,
               [this](HttpGetter::Reply r) { onAreas(r); });
}

void CallFetcher::onAreas(const HttpGetter::Reply& r)
{
    if (!ok(r) || (r.status != 200 && r.status != 304)) {
        m_offline = r.offline;
        areasFailed(kUnreachable);
        return;
    }
    if (r.status == 200) {
        if (!m_store.saveAreas(r.body, QString::fromUtf8(r.headers.value("last-modified")))) {
            areasFailed(kUnreadable);
            return;
        }
        m_changed = true;
    }
    CallStore::Meta m = m_store.meta();
    m.areasCheckedAt = m_now();
    m_store.saveMeta(m);
    finish(keepPending() ? m_stateResult : kUnreadable);
}

void CallFetcher::finish(const QString& result)
{
    CallStore::Meta m = m_store.meta();
    m.lastCheckAt = m_now();
    m_store.saveMeta(m);
    m_result = result;
    m_running = false;
    if (m_changed)
        emit callChanged();
    emit lastResultChanged();
    emit busyChanged();
}
