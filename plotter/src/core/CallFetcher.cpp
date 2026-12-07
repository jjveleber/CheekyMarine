#include "CallFetcher.h"
#include "CallData.h"
#include "CallDay.h"
#include "CallStore.h"
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSet>

namespace {
constexpr qint64 kAreasEveryS = 24 * 3600;
constexpr int kTransferTimeoutMs = 30000; // a stalled hotspot must end the check
const QString kUnreachable = QStringLiteral("Could not reach wa-creel");
const QString kUnreadable = QStringLiteral("wa-creel sent a call the plotter could not read");

QUrl withPath(const QUrl& base, const QString& path)
{
    QUrl u = base;
    u.setPath(path);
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

QtHttpGetter::QtHttpGetter() : m_nam(new QNetworkAccessManager) {}
QtHttpGetter::~QtHttpGetter() { delete m_nam; }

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
    QHash<QByteArray, QByteArray> h;
    const CallStore::Meta m = m_store.meta();
    if (!m.etag.isEmpty() && m_store.state())
        h.insert("If-None-Match", m.etag.toUtf8());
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
    if (!m_store.saveState(r.body, QString::fromUtf8(r.headers.value("etag")))) {
        finish(kUnreadable);
        return;
    }
    m_changed = true;
    const auto st = parseCallState(r.body);
    if (!st) { // saveState parsed the same body, so this cannot happen; do not dereference if it does
        finish(kUnreadable);
        return;
    }
    m_stateResult = QStringLiteral("New call from ") + clock12(st->generatedAt);
    fetchAreas();
}

bool CallFetcher::areasNeeded() const
{
    const auto areas = m_store.areas();
    if (!areas)
        return true;
    const QDateTime checked = m_store.meta().areasCheckedAt;
    if (!checked.isValid() || checked.secsTo(m_now()) > kAreasEveryS)
        return true;
    const auto parsedAreas = parseCallAreas(*areas);
    const auto state = m_store.state();
    const auto parsedState = state ? parseCallState(*state) : std::unexpected(QString());
    if (!parsedAreas || !parsedState)
        return !parsedAreas;
    QSet<QString> known;
    for (const CallArea& a : *parsedAreas)
        known.insert(a.id);
    for (auto it = parsedState->series.cbegin(); it != parsedState->series.cend(); ++it)
        if (!known.contains(it.key()))
            return true;
    return false;
}

void CallFetcher::fetchAreas()
{
    if (!areasNeeded()) {
        finish(m_stateResult);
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
        finish(kUnreachable);
        return;
    }
    if (r.status == 200) {
        if (!m_store.saveAreas(r.body, QString::fromUtf8(r.headers.value("last-modified")))) {
            finish(kUnreadable);
            return;
        }
        m_changed = true;
    }
    CallStore::Meta m = m_store.meta();
    m.areasCheckedAt = m_now();
    m_store.saveMeta(m);
    finish(m_stateResult);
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
