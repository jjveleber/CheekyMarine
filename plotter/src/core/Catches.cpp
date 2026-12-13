#include "core/Catches.h"
#include "core/CallDay.h"
#include "core/CallModel.h"
#include "core/FishingCall.h"
#include "core/PhotoFiles.h"
#include "core/Settings.h"
#include "core/Store.h"
#include "core/VesselModel.h"
#include <QJsonArray>
#include <QJsonDocument>
#include <QLocale>
#include <QSqlError>
#include <QSqlQuery>
#include <QUrl>
#include <QUuid>
#include <algorithm>

namespace {
QVariant textOrNull(const QString& s) { return s.isEmpty() ? QVariant(QMetaType(QMetaType::QString)) : QVariant(s); }

Catch fromRow(const QSqlQuery& q)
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
constexpr auto kColumns = "id, time, lat, lon, accuracy, species, outcome, has_photo, photo_version, photo_removed, "
                          "device_id, updated_at, model, deleted";
} // namespace

CatchStore::CatchStore(Store& store) : m_store(store) {}

bool CatchStore::save(const Catch& c, QString* error)
{
    QSqlQuery q(m_store.db());
    q.prepare(QStringLiteral(
        "INSERT INTO catches(id, time, lat, lon, accuracy, species, outcome, has_photo, photo_version, "
        "photo_removed, device_id, updated_at, model, deleted) "
        "VALUES(?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?) "
        "ON CONFLICT(id) DO UPDATE SET time = excluded.time, lat = excluded.lat, lon = excluded.lon, "
        "accuracy = excluded.accuracy, species = excluded.species, outcome = excluded.outcome, "
        "has_photo = excluded.has_photo, photo_version = excluded.photo_version, "
        "photo_removed = excluded.photo_removed, device_id = excluded.device_id, "
        "updated_at = excluded.updated_at, model = excluded.model, deleted = excluded.deleted "
        "WHERE catches.deleted = 0"));
    q.addBindValue(c.id);
    q.addBindValue(c.time);
    q.addBindValue(c.lat);
    q.addBindValue(c.lon);
    q.addBindValue(c.accuracy ? QVariant(*c.accuracy) : QVariant(QMetaType(QMetaType::Double)));
    q.addBindValue(textOrNull(c.species));
    q.addBindValue(textOrNull(c.outcome));
    q.addBindValue(c.hasPhoto ? 1 : 0);
    q.addBindValue(textOrNull(c.photoVersion));
    q.addBindValue(textOrNull(c.photoRemoved));
    q.addBindValue(c.deviceId);
    q.addBindValue(c.updatedAt);
    q.addBindValue(c.model.isEmpty() ? QVariant(QMetaType(QMetaType::QString))
                                     : QVariant(QString::fromUtf8(QJsonDocument(c.model).toJson(QJsonDocument::Compact))));
    q.addBindValue(c.deleted ? 1 : 0);
    if (!q.exec()) {
        const QString msg = q.lastError().text();
        qWarning().noquote() << "Catch not saved:" << msg;
        if (error) *error = msg;
        return false;
    }
    if (q.numRowsAffected() < 1) {
        if (error) *error = QStringLiteral("the catch was deleted");
        return false;
    }
    return true;
}

std::optional<Catch> CatchStore::get(const QString& id)
{
    QSqlQuery q(m_store.db());
    q.prepare(QStringLiteral("SELECT %1 FROM catches WHERE id = ?").arg(kColumns));
    q.addBindValue(id);
    if (!q.exec() || !q.next()) return std::nullopt;
    return fromRow(q);
}

QList<Catch> CatchStore::live()
{
    QList<Catch> out;
    QSqlQuery q(m_store.db());
    if (!q.exec(QStringLiteral("SELECT %1 FROM catches WHERE deleted = 0 ORDER BY time, updated_at").arg(kColumns))) {
        qWarning().noquote() << "Catches not read:" << q.lastError().text();
        return out;
    }
    while (q.next()) out.append(fromRow(q));
    return out;
}

QJsonObject catchesGeoJson(const QList<Catch>& live)
{
    QJsonArray features;
    for (const Catch& c : live)
        features.append(QJsonObject{
            {QStringLiteral("type"), QStringLiteral("Feature")},
            {QStringLiteral("geometry"), QJsonObject{{QStringLiteral("type"), QStringLiteral("Point")},
                                                     {QStringLiteral("coordinates"), QJsonArray{c.lon, c.lat}}}},
            {QStringLiteral("properties"), QJsonObject{{QStringLiteral("id"), c.id}}}});
    return QJsonObject{{QStringLiteral("type"), QStringLiteral("FeatureCollection")},
                       {QStringLiteral("features"), features}};
}

CatchLog::CatchLog(CatchStore& store, Settings& settings, VesselModel& vessel, const FishingCall* call,
                   std::function<QDateTime()> now, QObject* parent)
    : QObject(parent), m_store(store), m_settings(settings), m_vessel(vessel), m_call(call), m_now(std::move(now))
{
    if (m_settings.deviceId().isEmpty())
        m_settings.setDeviceId(QUuid::createUuid().toString(QUuid::WithoutBraces));
    m_live = m_store.live();
}

int CatchLog::indexOf(const QString& id) const
{
    for (int i = 0; i < m_live.size(); ++i)
        if (m_live[i].id == id) return i;
    return -1;
}

QString CatchLog::logCatch()
{
    const VesselState& s = m_vessel.state();
    if (!s.lat || !s.lon) return {};
    const QDateTime now = m_now();
    Catch c;
    c.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    c.time = now.toUTC().toString(Qt::ISODateWithMs);
    c.lat = *s.lat;
    c.lon = *s.lon;
    c.species = m_settings.catchSpecies();
    c.deviceId = m_settings.deviceId();
    c.updatedAt = now.toMSecsSinceEpoch();
    if (m_call) c.model = m_call->modelStamp(c.lat, c.lon, now);
    if (!m_store.save(c)) return {};
    m_live.append(c);
    std::stable_sort(m_live.begin(), m_live.end(), [](const Catch& a, const Catch& b) { return a.time < b.time; });
    setSheetOpen(true); // the sheet is about to open (spec 6.2)
    emit catchesChanged();
    emit created(c.id);
    emit edited();
    return c.id;
}

void CatchLog::setSheetOpen(bool open)
{
    if (m_sheetOpen == open) return;
    m_sheetOpen = open;
    emit sheetOpenChanged();
}

bool CatchLog::edit(const QString& id, const std::function<bool(Catch&)>& change)
{
    const int i = indexOf(id);
    if (i < 0) return false;
    Catch c = m_live[i];
    if (!change(c)) return true; // same value: nothing to write
    c.updatedAt = std::max(m_now().toMSecsSinceEpoch(), m_live[i].updatedAt + 1);
    if (!m_store.save(c)) return false;
    if (c.deleted) m_live.removeAt(i);
    else m_live[i] = c;
    emit catchesChanged();
    emit edited();
    return true;
}

bool CatchLog::setSpecies(const QString& id, const QString& species)
{
    if (!kCatchSpecies.contains(species) || indexOf(id) < 0) return false;
    const bool ok = edit(id, [&](Catch& c) {
        if (c.species == species) return false;
        c.species = species;
        return true;
    });
    if (ok) m_settings.setCatchSpecies(species);
    return ok;
}

bool CatchLog::setOutcome(const QString& id, const QString& outcome)
{
    if (!outcome.isEmpty() && !kCatchOutcomes.contains(outcome)) return false;
    return edit(id, [&](Catch& c) {
        if (c.outcome == outcome) return false;
        c.outcome = outcome;
        return true;
    });
}

bool CatchLog::remove(const QString& id)
{
    const bool ok = edit(id, [](Catch& c) {
        c.deleted = true;
        return true;
    });
    if (ok && m_photos) m_photos->removeCatch(id); // a deleted catch keeps no photo files
    return ok;
}

void CatchLog::reload()
{
    m_live = m_store.live();
    emit catchesChanged();
}

QString CatchLog::newestId() const { return m_live.isEmpty() ? QString() : m_live.last().id; }

void CatchLog::setPhotoDir(const QString& dir)
{
    m_photos = dir.isEmpty() ? nullptr : std::make_shared<PhotoFiles>(dir);
}

QVariantMap CatchLog::info(const QString& id) const
{
    const int i = indexOf(id);
    if (i < 0) return {};
    const Catch& c = m_live[i];
    const QDateTime when = QDateTime::fromString(c.time, Qt::ISODateWithMs);
    const QString logged = clock12(when);
    const QDate day = when.toLocalTime().date(), nowDay = m_now().toLocalTime().date();
    const bool today = day == nowDay;
    // Not today: the date, and the year when it is not this year ("Dec 5, 2025, 2:20 PM").
    const QString date = QLocale::c().toString(day, day.year() == nowDay.year() ? QStringLiteral("MMM d, ")
                                                                                : QStringLiteral("MMM d, yyyy, "));
    VesselState s;
    s.lat = c.lat;
    s.lon = c.lon;
    QString area;
    if (!c.model.isEmpty()) {
        const QString areaId = c.model.value(QStringLiteral("areaId")).toString();
        const QString name = m_call ? m_call->areaName(areaId) : QString();
        area = (name.isEmpty() ? areaId : name) + QStringLiteral(": ")
               + callWord(c.model.value(QStringLiteral("state")).toString());
    }
    return QVariantMap{
        {QStringLiteral("id"), c.id},
        {QStringLiteral("title"),
         QStringLiteral("Catch at ")
             + (today ? logged : date + logged)},
        {QStringLiteral("logged"), logged},
        {QStringLiteral("position"), formatValue(Field::Position, s, {}).replace(QLatin1Char('\n'), QStringLiteral(", "))},
        {QStringLiteral("area"), area},
        {QStringLiteral("species"), c.species},
        {QStringLiteral("outcome"), c.outcome},
        {QStringLiteral("photo"),
         m_photos && c.hasPhoto && m_photos->has(c.id, c.photoVersion) ? QUrl::fromLocalFile(m_photos->path(c.id, c.photoVersion)).toString()
                                                                      : QString()}};
}
