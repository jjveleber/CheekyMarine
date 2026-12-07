#include "core/Firestore.h"
#include <QDateTime>
#include <QJsonArray>
#include <QJsonValue>
#include <QRegularExpression>
#include <QTimeZone>
#include <cmath>

namespace fs {
namespace {

QJsonObject nullV() { return {{"nullValue", QJsonValue::Null}}; }
QJsonObject strV(const QString& s) { return {{"stringValue", s}}; }
QJsonObject optStrV(const QString& s) { return s.isEmpty() ? nullV() : strV(s); }
QJsonObject intV(qint64 n) { return {{"integerValue", QString::number(n)}}; }
QJsonObject dblV(double d) { return {{"doubleValue", d}}; }
QJsonObject boolV(bool b) { return {{"booleanValue", b}}; }

QJsonObject modelValue(const QJsonObject& m) {
    if (m.isEmpty()) return nullV();
    QJsonObject f;
    for (auto it = m.begin(); it != m.end(); ++it) {
        const QJsonValue& v = it.value();
        if (v.isString()) f[it.key()] = strV(v.toString());
        else if (v.isDouble()) f[it.key()] = dblV(v.toDouble());
        else if (v.isBool()) f[it.key()] = boolV(v.toBool());
        else f[it.key()] = nullV();
    }
    return {{"mapValue", QJsonObject{{"fields", f}}}};
}

// Decoders: a Firestore typed value to a plain value; either number type is a number.
bool numOf(const QJsonValue& tv, double* out) {
    const QJsonObject o = tv.toObject();
    if (o.contains("doubleValue")) { *out = o["doubleValue"].toDouble(); return true; }
    if (o.contains("integerValue")) {
        const QJsonValue v = o["integerValue"];
        bool ok = true;
        *out = v.isString() ? double(v.toString().toLongLong(&ok)) : v.toDouble();
        return ok;
    }
    return false;
}
bool intOf(const QJsonValue& tv, qint64* out) {
    const QJsonObject o = tv.toObject();
    if (o.contains("integerValue")) {
        const QJsonValue v = o["integerValue"];
        bool ok = true;
        *out = v.isString() ? v.toString().toLongLong(&ok) : qint64(v.toDouble());
        return ok;
    }
    double d;
    if (!numOf(tv, &d)) return false;
    *out = qint64(std::llround(d));
    return true;
}
QString strOf(const QJsonValue& tv) { return tv.toObject()["stringValue"].toString(); } // null gives ""
qint64 serverOf(const QJsonObject& f) {
    const QJsonValue t = f["serverUpdatedAt"].toObject()["timestampValue"];
    return t.isString() ? timestampMs(t.toString()) : 0;
}

QString serverTextOf(const QJsonObject& f) {
    const QJsonValue t = f["serverUpdatedAt"].toObject()["timestampValue"];
    return t.isString() ? t.toString() : QString();
}

} // namespace

QString timestampSortKey(const QString& s) {
    static const QRegularExpression re(R"(^(\d{4}-\d\d-\d\dT\d\d:\d\d:\d\d)(?:\.(\d{1,9}))?Z$)");
    const auto m = re.match(s);
    return m.hasMatch() ? m.captured(1) + "." + m.captured(2).leftJustified(9, '0') : QString();
}

QString timestampText(qint64 ms) {
    return QDateTime::fromMSecsSinceEpoch(ms, QTimeZone::UTC).toString(u"yyyy-MM-dd'T'HH:mm:ss.zzz'Z'");
}

qint64 timestampMs(const QString& s) {
    // Firestore sends 0 to 9 fraction digits; keep the first 3.
    static const QRegularExpression re(R"(^(\d{4}-\d\d-\d\dT\d\d:\d\d:\d\d)(?:\.(\d+))?Z$)");
    const auto m = re.match(s);
    if (!m.hasMatch()) return 0;
    const QDateTime dt = QDateTime::fromString(m.captured(1), Qt::ISODate);
    if (!dt.isValid()) return 0;
    const QString frac = m.captured(2).leftJustified(3, '0').left(3);
    return QDateTime(dt.date(), dt.time(), QTimeZone::UTC).toMSecsSinceEpoch() + frac.toInt();
}

QJsonObject catchFields(const Catch& c) {
    QJsonObject f;
    f["id"] = strV(c.id);
    f["time"] = strV(c.time);
    f["lat"] = dblV(c.lat);
    f["lon"] = dblV(c.lon);
    f["accuracy"] = c.accuracy ? dblV(*c.accuracy) : nullV();
    f["species"] = optStrV(c.species);
    f["outcome"] = optStrV(c.outcome);
    f["hasPhoto"] = boolV(c.hasPhoto);
    f["deviceId"] = strV(c.deviceId);
    f["updatedAt"] = intV(c.updatedAt);
    f["photoVersion"] = optStrV(c.photoVersion);
    f["model"] = modelValue(c.model);
    f["photoRemoved"] = optStrV(c.photoRemoved);
    f["deleted"] = boolV(false);
    return f;
}

QJsonObject tombstoneFields(const Catch& c) {
    return {{"id", strV(c.id)}, {"deviceId", strV(c.deviceId)}, {"updatedAt", intV(c.updatedAt)}, {"deleted", boolV(true)}};
}

std::optional<Catch> catchFromDoc(const QJsonObject& doc, qint64* serverMs, QString* serverText) {
    const QJsonObject f = doc["fields"].toObject();
    if (serverText) *serverText = serverTextOf(f);
    Catch c;
    c.id = strOf(f["id"]);
    if (c.id.isEmpty()) return std::nullopt;
    if (serverMs) *serverMs = serverOf(f);
    c.deleted = f["deleted"].toObject()["booleanValue"].toBool(false);
    c.deviceId = strOf(f["deviceId"]);
    qint64 u = 0;
    if (!intOf(f["updatedAt"], &u)) return std::nullopt;
    c.updatedAt = u;
    if (c.deleted) return c; // a tombstone carries only the keys above
    c.time = strOf(f["time"]);
    if (!numOf(f["lat"], &c.lat) || !numOf(f["lon"], &c.lon)) return std::nullopt;
    double a;
    if (numOf(f["accuracy"], &a)) c.accuracy = a;
    c.species = strOf(f["species"]);
    c.outcome = strOf(f["outcome"]);
    c.hasPhoto = f["hasPhoto"].toObject()["booleanValue"].toBool(false);
    c.photoVersion = strOf(f["photoVersion"]);
    c.photoRemoved = strOf(f["photoRemoved"]);
    const QJsonObject mf = f["model"].toObject()["mapValue"].toObject()["fields"].toObject();
    for (auto it = mf.begin(); it != mf.end(); ++it) {
        const QJsonObject tv = it.value().toObject();
        double d;
        if (tv.contains("stringValue")) c.model[it.key()] = tv["stringValue"].toString();
        else if (numOf(tv, &d)) c.model[it.key()] = d;
        else if (tv.contains("booleanValue")) c.model[it.key()] = tv["booleanValue"].toBool();
        else c.model[it.key()] = QJsonValue::Null;
    }
    return c;
}

QJsonObject chunkFields(const Chunk& c) {
    QJsonArray vals;
    for (const auto& p : c.points) {
        vals.append(intV(qint64(std::llround(p[0]))));
        vals.append(dblV(p[1]));
        vals.append(dblV(p[2]));
    }
    return {{"deviceId", strV(c.deviceId)},
            {"start", intV(c.start)},
            {"end", intV(c.end)},
            {"n", intV(c.points.size())},
            {"points", QJsonObject{{"arrayValue", QJsonObject{{"values", vals}}}}}};
}

std::optional<Chunk> chunkFromDoc(const QJsonObject& doc, qint64* serverMs, QString* serverText) {
    const QJsonObject f = doc["fields"].toObject();
    if (serverText) *serverText = serverTextOf(f);
    Chunk c;
    c.deviceId = strOf(f["deviceId"]);
    if (!intOf(f["start"], &c.start) || !intOf(f["end"], &c.end)) return std::nullopt;
    const QJsonArray v = f["points"].toObject()["arrayValue"].toObject()["values"].toArray();
    if (v.size() % 3 != 0) return std::nullopt;
    for (int i = 0; i < v.size(); i += 3) {
        std::array<double, 3> p;
        if (!numOf(v[i], &p[0]) || !numOf(v[i + 1], &p[1]) || !numOf(v[i + 2], &p[2])) return std::nullopt;
        c.points.append(p);
    }
    if (serverMs) *serverMs = serverOf(f);
    return c;
}

QJsonObject updateWrite(const QString& docName, const QJsonObject& fields, bool serverTime, std::optional<bool> mustExist) {
    QJsonObject w{{"update", QJsonObject{{"name", docName}, {"fields", fields}}}};
    if (serverTime)
        w["updateTransforms"] = QJsonArray{QJsonObject{{"fieldPath", "serverUpdatedAt"}, {"setToServerValue", "REQUEST_TIME"}}};
    if (mustExist) w["currentDocument"] = QJsonObject{{"exists", *mustExist}};
    return w;
}

QJsonObject incrementWrite(const QString& docName, const QString& field, qint64 by) {
    // An empty update mask writes no field, so only the transform applies (and a missing doc is created).
    return {{"update", QJsonObject{{"name", docName}}},
            {"updateMask", QJsonObject{{"fieldPaths", QJsonArray{}}}},
            {"updateTransforms", QJsonArray{QJsonObject{{"fieldPath", field}, {"increment", intV(by)}}}}};
}

QJsonObject sinceQuery(const QString& collection, qint64 afterMs, int limit) {
    const QJsonObject field{{"fieldPath", "serverUpdatedAt"}};
    return {{"structuredQuery",
             QJsonObject{{"from", QJsonArray{QJsonObject{{"collectionId", collection}}}},
                         {"where", QJsonObject{{"fieldFilter", QJsonObject{{"field", field},
                                                                           {"op", "GREATER_THAN"},
                                                                           {"value", QJsonObject{{"timestampValue", timestampText(afterMs)}}}}}}},
                         {"orderBy", QJsonArray{QJsonObject{{"field", field}, {"direction", "ASCENDING"}}}},
                         {"limit", limit}}}};
}

QJsonObject sinceQuery(const QString& collection, const QString& afterText, int limit) {
    const QJsonObject field{{"fieldPath", "serverUpdatedAt"}};
    QJsonObject q{{"from", QJsonArray{QJsonObject{{"collectionId", collection}}}},
                  {"orderBy", QJsonArray{QJsonObject{{"field", field}, {"direction", "ASCENDING"}}}},
                  {"limit", limit}};
    if (!afterText.isEmpty())
        q["where"] = QJsonObject{{"fieldFilter", QJsonObject{{"field", field}, {"op", "GREATER_THAN"},
                                                              {"value", QJsonObject{{"timestampValue", afterText}}}}}};
    return {{"structuredQuery", q}};
}

} // namespace fs
