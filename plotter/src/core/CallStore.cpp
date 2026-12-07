#include "core/CallStore.h"
#include "core/CallData.h"
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>

namespace {
const QString kState = QStringLiteral("state.json");
const QString kAreas = QStringLiteral("areas.json");
const QString kMeta = QStringLiteral("meta.json");

QString stamp(const QDateTime& t) { return t.isValid() ? t.toUTC().toString(Qt::ISODate) : QString(); }
QDateTime unstamp(const QString& s) { return s.isEmpty() ? QDateTime() : QDateTime::fromString(s, Qt::ISODate); }
QSet<QString> idsOf(const CallState& s) { return QSet<QString>(s.series.keyBegin(), s.series.keyEnd()); }
QSet<QString> idsOf(const QList<CallArea>& areas)
{
    QSet<QString> ids;
    for (const CallArea& a : areas)
        ids.insert(a.id);
    return ids;
}
}

CallStore::CallStore(QString dir)
    : m_dir(std::move(dir))
{
    QDir().mkpath(m_dir);
}

std::optional<QByteArray> CallStore::read(const QString& name) const
{
    QFile f(m_dir + QLatin1Char('/') + name);
    if (!f.open(QIODevice::ReadOnly))
        return std::nullopt;
    return f.readAll();
}

bool CallStore::write(const QString& name, const QByteArray& body) const
{
    QSaveFile f(m_dir + QLatin1Char('/') + name);
    if (!f.open(QIODevice::WriteOnly))
        return false;
    if (f.write(body) != body.size()) {
        f.cancelWriting();
        return false;
    }
    return f.commit();
}

std::optional<QByteArray> CallStore::state() const { return read(kState); }
std::optional<QByteArray> CallStore::areas() const { return read(kAreas); }

CallStore::Meta CallStore::meta() const
{
    Meta m;
    const auto raw = read(kMeta);
    if (!raw)
        return m;
    const QJsonObject o = QJsonDocument::fromJson(*raw).object();
    m.etag = o.value(QStringLiteral("etag")).toString();
    m.lastModified = o.value(QStringLiteral("lastModified")).toString();
    m.areasCheckedAt = unstamp(o.value(QStringLiteral("areasCheckedAt")).toString());
    m.lastCheckAt = unstamp(o.value(QStringLiteral("lastCheckAt")).toString());
    return m;
}

void CallStore::saveMeta(const Meta& meta)
{
    QJsonObject o;
    o.insert(QStringLiteral("etag"), meta.etag);
    o.insert(QStringLiteral("lastModified"), meta.lastModified);
    o.insert(QStringLiteral("areasCheckedAt"), stamp(meta.areasCheckedAt));
    o.insert(QStringLiteral("lastCheckAt"), stamp(meta.lastCheckAt));
    write(kMeta, QJsonDocument(o).toJson(QJsonDocument::Compact));
}

std::optional<QSet<QString>> CallStore::areaIds() const
{
    if (!m_areaIds)
        if (const auto body = areas())
            if (const auto parsed = parseCallAreas(*body))
                m_areaIds = idsOf(*parsed);
    return m_areaIds;
}

std::optional<CallState> CallStore::parsedState() const
{
    if (!m_state)
        if (const auto body = state())
            if (auto parsed = parseCallState(*body))
                m_state = std::move(*parsed);
    return m_state;
}

std::optional<QSet<QString>> CallStore::stateIds() const
{
    const auto s = parsedState();
    return s ? std::optional(idsOf(*s)) : std::nullopt;
}

bool CallStore::saveState(const QByteArray& body, const QString& etag)
{
    auto parsed = parseCallState(body);
    return parsed && saveState(body, etag, std::move(*parsed));
}

bool CallStore::saveState(const QByteArray& body, const QString& etag, CallState parsed)
{
    if (!write(kState, body))
        return false;
    m_state = std::move(parsed);
    Meta m = meta();
    m.etag = etag;
    saveMeta(m);
    return true;
}

bool CallStore::saveAreas(const QByteArray& body, const QString& lastModified)
{
    const auto parsed = parseCallAreas(body);
    if (!parsed || !write(kAreas, body))
        return false;
    m_areaIds = idsOf(*parsed);
    Meta m = meta();
    m.lastModified = lastModified;
    saveMeta(m);
    return true;
}
