#include "core/SyncStore.h"
#include "core/Store.h"
#include <QJsonDocument>
#include <QSqlError>
#include <QSqlQuery>

namespace {
QVariant textOrNull(const QString& s) { return s.isEmpty() ? QVariant(QMetaType(QMetaType::QString)) : QVariant(s); }

constexpr auto kCatchColumns = "id, time, lat, lon, accuracy, species, outcome, has_photo, photo_version, "
                               "photo_removed, device_id, updated_at, model, deleted";

Catch catchFromRow(const QSqlQuery& q)
{
    Catch c;
    c.id = q.value(0).toString();
    c.time = q.value(1).toString();
    c.lat = q.value(2).toDouble();
    c.lon = q.value(3).toDouble();
    if (!q.value(4).isNull()) c.accuracy = q.value(4).toDouble();
    c.species = q.value(5).toString();
    c.outcome = q.value(6).toString();
    c.hasPhoto = q.value(7).toInt() != 0;
    c.photoVersion = q.value(8).toString();
    c.photoRemoved = q.value(9).toString();
    c.deviceId = q.value(10).toString();
    c.updatedAt = q.value(11).toLongLong();
    c.model = QJsonDocument::fromJson(q.value(12).toString().toUtf8()).object();
    c.deleted = q.value(13).toInt() != 0;
    return c;
}

constexpr auto kPending = "(synced_updated_at IS NULL OR updated_at > synced_updated_at)";
} // namespace

SyncStore::SyncStore(Store& store) : m_store(store) {}

bool SyncStore::run(const QString& sql, const QVariantList& args, int* affected)
{
    QSqlQuery q(m_store.db());
    q.prepare(sql);
    for (const QVariant& a : args) q.addBindValue(a);
    if (!q.exec()) {
        qWarning().noquote() << "Sync store write failed:" << q.lastError().text();
        return false;
    }
    if (affected) *affected = q.numRowsAffected();
    return true;
}

QString SyncStore::value(const QString& key) const
{
    QSqlQuery q(m_store.db());
    q.prepare(QStringLiteral("SELECT value FROM sync_state WHERE key = ?"));
    q.addBindValue(key);
    return q.exec() && q.next() ? q.value(0).toString() : QString();
}

bool SyncStore::setValue(const QString& key, const QString& v)
{
    return run(QStringLiteral("INSERT INTO sync_state(key, value) VALUES(?, ?) "
                              "ON CONFLICT(key) DO UPDATE SET value = excluded.value"),
               {key, v});
}

QList<Catch> SyncStore::pendingCatches()
{
    QList<Catch> out;
    QSqlQuery q(m_store.db());
    if (!q.exec(QStringLiteral("SELECT %1 FROM catches WHERE %2 ORDER BY updated_at, id").arg(kCatchColumns, kPending))) {
        qWarning().noquote() << "Pending catches not read:" << q.lastError().text();
        return out;
    }
    while (q.next()) out.append(catchFromRow(q));
    return out;
}

bool SyncStore::markCatchUnsent(const QString& id)
{
    int n = 0;
    return run(QStringLiteral("UPDATE catches SET synced_updated_at = NULL WHERE id = ?"), {id}, &n) && n == 1;
}

bool SyncStore::markCatchSynced(const QString& id, qint64 updatedAt)
{
    int n = 0;
    return run(QStringLiteral("UPDATE catches SET synced_updated_at = ? WHERE id = ? AND updated_at = ?"),
               {updatedAt, id, updatedAt}, &n) && n == 1;
}

bool SyncStore::applyRemoteCatch(const Catch& c)
{
    int n = 0;
    const bool ok = run(
        QStringLiteral(
            "INSERT INTO catches(id, time, lat, lon, accuracy, species, outcome, has_photo, photo_version, "
            "photo_removed, device_id, updated_at, model, deleted, synced_updated_at) "
            "VALUES(?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?) "
            "ON CONFLICT(id) DO UPDATE SET time = excluded.time, lat = excluded.lat, lon = excluded.lon, "
            "accuracy = excluded.accuracy, species = excluded.species, outcome = excluded.outcome, "
            "has_photo = excluded.has_photo, photo_version = excluded.photo_version, "
            "photo_removed = excluded.photo_removed, device_id = excluded.device_id, "
            "updated_at = excluded.updated_at, model = excluded.model, deleted = excluded.deleted, "
            "synced_updated_at = excluded.synced_updated_at "
            "WHERE catches.deleted = 0 OR excluded.deleted = 1"),
        {c.id, c.time, c.lat, c.lon,
         c.accuracy ? QVariant(*c.accuracy) : QVariant(QMetaType(QMetaType::Double)),
         textOrNull(c.species), textOrNull(c.outcome), c.hasPhoto ? 1 : 0, textOrNull(c.photoVersion),
         textOrNull(c.photoRemoved), c.deviceId, c.updatedAt,
         c.model.isEmpty() ? QVariant(QMetaType(QMetaType::QString))
                           : QVariant(QString::fromUtf8(QJsonDocument(c.model).toJson(QJsonDocument::Compact))),
         c.deleted ? 1 : 0, c.updatedAt},
        &n);
    return ok && n >= 1;
}

bool SyncStore::deleteCatchesNotFrom(const QString& deviceId)
{
    return run(QStringLiteral("DELETE FROM catches WHERE device_id <> ?"), {deviceId});
}

QStringList SyncStore::catchIdsToReset(const QString& deviceId)
{
    QStringList ids;
    QSqlQuery q(m_store.db());
    q.prepare(QStringLiteral("SELECT id FROM catches WHERE device_id <> ? OR photo_version IS NOT NULL"));
    q.addBindValue(deviceId);
    if (q.exec())
        while (q.next())
            ids << q.value(0).toString();
    return ids;
}

bool SyncStore::clearPhotoOfOwn(const QString& deviceId)
{
    QSqlDatabase db = m_store.db();
    if (!db.transaction()) return false;
    if (!run(QStringLiteral("UPDATE catches SET has_photo = 0, photo_version = NULL, photo_removed = NULL "
                            "WHERE device_id = ?"), {deviceId})
        || !run(QStringLiteral("DELETE FROM sync_state WHERE key LIKE 'photoTries:%' OR key LIKE 'photoMiss:%'"), {})) {
        db.rollback();
        return false;
    }
    return db.commit();
}

bool SyncStore::markAllUnsent()
{
    QSqlDatabase db = m_store.db();
    if (!db.transaction()) return false;
    if (!run(QStringLiteral("UPDATE catches SET synced_updated_at = NULL"), {})
        || !run(QStringLiteral("UPDATE tracks SET uploaded_to = NULL"), {})) {
        db.rollback();
        return false;
    }
    return db.commit();
}

int SyncStore::pendingCount()
{
    // Points have positive times, so CAST truncates like floor. The same whole-second rule as makeChunks: a point is pending when its second is past both the uploaded
    // second and the Clear cutoff (the cutoff is in ms; points at or before it are never sent).
    const qint64 clearedSec = value(QStringLiteral("clearedBefore")).toLongLong() / 1000;
    QSqlQuery q(m_store.db());
    q.prepare(QStringLiteral(
        "SELECT (SELECT count(*) FROM catches WHERE %1) + "
        "(SELECT count(*) FROM track_points p JOIN tracks t ON t.id = p.track_id "
        " WHERE CAST(p.t AS INTEGER) > MAX(COALESCE(t.uploaded_to, 0), ?))").arg(QLatin1String(kPending)));
    q.addBindValue(clearedSec);
    return q.exec() && q.next() ? q.value(0).toInt() : 0;
}

QList<TrackInfo> SyncStore::tracksOldestFirst()
{
    QList<TrackInfo> out;
    QSqlQuery q(m_store.db());
    if (!q.exec(QStringLiteral("SELECT id, name, started, ended, visible FROM tracks ORDER BY started, id"))) {
        qWarning().noquote() << "Tracks not read:" << q.lastError().text();
        return out;
    }
    while (q.next()) {
        TrackInfo t;
        t.id = q.value(0).toLongLong();
        t.name = q.value(1).toString();
        t.started = q.value(2).toDouble();
        t.ended = q.value(3).toDouble();
        t.visible = q.value(4).toInt() != 0;
        out.append(t);
    }
    return out;
}

std::optional<double> SyncStore::uploadedTo(qint64 trackId)
{
    QSqlQuery q(m_store.db());
    q.prepare(QStringLiteral("SELECT uploaded_to FROM tracks WHERE id = ?"));
    q.addBindValue(trackId);
    if (!q.exec() || !q.next() || q.value(0).isNull()) return std::nullopt;
    return q.value(0).toDouble();
}

QList<TrackPoint> SyncStore::pointsAfter(qint64 trackId, double afterT)
{
    QList<TrackPoint> out;
    QSqlQuery q(m_store.db());
    q.prepare(QStringLiteral("SELECT t, lat, lon, sog, cog, depth FROM track_points "
                             "WHERE track_id = ? AND t > ? ORDER BY t, rowid"));
    q.addBindValue(trackId);
    q.addBindValue(afterT);
    if (!q.exec()) {
        qWarning().noquote() << "Track points not read:" << q.lastError().text();
        return out;
    }
    while (q.next()) {
        TrackPoint p;
        p.t = q.value(0).toDouble();
        p.lat = q.value(1).toDouble();
        p.lon = q.value(2).toDouble();
        if (!q.value(3).isNull()) p.sog = q.value(3).toDouble();
        if (!q.value(4).isNull()) p.cog = q.value(4).toDouble();
        if (!q.value(5).isNull()) p.depth = q.value(5).toDouble();
        out.append(p);
    }
    return out;
}

bool SyncStore::setUploadedTo(qint64 trackId, double t)
{
    return run(QStringLiteral("UPDATE tracks SET uploaded_to = ? WHERE id = ?"), {t, trackId});
}

bool SyncStore::addRemotePoints(const QList<RemotePoint>& pts, int keepNewest)
{
    QSqlDatabase db = m_store.db();
    if (!db.transaction()) return false;
    bool ok = true;
    for (const RemotePoint& p : pts)
        if (!run(QStringLiteral("INSERT OR REPLACE INTO remote_track_points(device_id, t, lat, lon) VALUES(?, ?, ?, ?)"),
                 {p.deviceId, p.t, p.lat, p.lon})) {
            ok = false;
            break;
        }
    ok = ok && run(QStringLiteral("DELETE FROM remote_track_points WHERE rowid IN "
                                  "(SELECT rowid FROM remote_track_points ORDER BY t DESC, device_id DESC LIMIT -1 OFFSET ?)"),
                   {keepNewest});
    if (!ok) {
        db.rollback();
        return false;
    }
    return db.commit();
}

QList<RemotePoint> SyncStore::remotePoints()
{
    QList<RemotePoint> out;
    QSqlQuery q(m_store.db());
    if (!q.exec(QStringLiteral("SELECT device_id, t, lat, lon FROM remote_track_points ORDER BY t, device_id"))) {
        qWarning().noquote() << "Remote points not read:" << q.lastError().text();
        return out;
    }
    while (q.next()) out.append({q.value(0).toString(), q.value(1).toLongLong(), q.value(2).toDouble(), q.value(3).toDouble()});
    return out;
}

bool SyncStore::dropRemoteUpTo(qint64 tSec)
{
    return run(QStringLiteral("DELETE FROM remote_track_points WHERE t <= ?"), {tSec});
}

bool SyncStore::clearRemote()
{
    return run(QStringLiteral("DELETE FROM remote_track_points"), {});
}
