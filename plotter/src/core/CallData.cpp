#include "core/CallData.h"
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

namespace {
std::unexpected<QString> fail(const QString& why) { return std::unexpected(why); }

bool numbers(const QJsonValue& v, qsizetype n, QList<double>& out)
{
    if (!v.isArray() || v.toArray().size() != n)
        return false;
    for (const QJsonValue& x : v.toArray()) {
        if (!x.isDouble())
            return false;
        out.append(x.toDouble());
    }
    return true;
}
}

std::expected<CallState, QString> parseCallState(const QByteArray& json)
{
    QJsonParseError pe;
    const QJsonDocument doc = QJsonDocument::fromJson(json, &pe);
    if (pe.error != QJsonParseError::NoError || !doc.isObject())
        return fail(QStringLiteral("Call file is not valid JSON."));
    const QJsonObject o = doc.object();
    if (!o.value(QStringLiteral("available")).toBool(false))
        return fail(QStringLiteral("Call is not available."));

    CallState s;
    s.generatedAt = QDateTime::fromString(o.value(QStringLiteral("generated_at")).toString(), Qt::ISODate);
    if (!s.generatedAt.isValid())
        return fail(QStringLiteral("Call has no valid generated_at."));
    s.stepMinutes = o.value(QStringLiteral("step_minutes")).toInt(0);
    if (s.stepMinutes <= 0)
        return fail(QStringLiteral("Call has no valid step_minutes."));
    s.stale = o.value(QStringLiteral("stale")).toBool(false);

    const QJsonArray times = o.value(QStringLiteral("times")).toArray();
    if (times.isEmpty())
        return fail(QStringLiteral("Call has no times."));
    for (const QJsonValue& t : times) {
        const QDateTime dt = QDateTime::fromString(t.toString(), Qt::ISODate);
        if (!dt.isValid())
            return fail(QStringLiteral("Call has an unreadable time."));
        if (!s.times.isEmpty() && s.times.last().msecsTo(dt) != qint64(s.stepMinutes) * 60000)
            return fail(QStringLiteral("Call times are not evenly spaced."));
        s.times.append(dt);
        s.timeTexts.append(t.toString());
    }

    const QJsonObject areas = o.value(QStringLiteral("areas")).toObject();
    for (auto it = areas.begin(); it != areas.end(); ++it) {
        const QJsonObject a = it.value().toObject();
        CallSeries cs;
        const qsizetype n = s.times.size();
        if (!numbers(a.value(QStringLiteral("speed")), n, cs.speedKt) || !numbers(a.value(QStringLiteral("fed")), n, cs.fed)
            || !numbers(a.value(QStringLiteral("score")), n, cs.score))
            return fail(QStringLiteral("Area %1 has a bad series length.").arg(it.key()));
        const QJsonValue st = a.value(QStringLiteral("state"));
        if (!st.isArray() || st.toArray().size() != n)
            return fail(QStringLiteral("Area %1 has a bad state length.").arg(it.key()));
        for (const QJsonValue& x : st.toArray())
            cs.state.append(x.toString());
        s.series.insert(it.key(), cs);
    }
    return s;
}

std::expected<QList<CallArea>, QString> parseCallAreas(const QByteArray& geojson)
{
    QJsonParseError pe;
    const QJsonDocument doc = QJsonDocument::fromJson(geojson, &pe);
    if (pe.error != QJsonParseError::NoError || !doc.isObject())
        return fail(QStringLiteral("Areas file is not valid JSON."));
    const QJsonArray feats = doc.object().value(QStringLiteral("features")).toArray();
    if (feats.isEmpty())
        return fail(QStringLiteral("Areas file has no features."));

    QList<CallArea> out;
    for (const QJsonValue& fv : feats) {
        const QJsonObject f = fv.toObject();
        const QJsonObject p = f.value(QStringLiteral("properties")).toObject();
        CallArea a;
        a.id = p.value(QStringLiteral("id")).toString();
        if (a.id.isEmpty())
            return fail(QStringLiteral("An area has no id."));
        a.name = p.value(QStringLiteral("name")).toString();
        a.side = p.value(QStringLiteral("side")).toString();
        a.depthMinFt = p.value(QStringLiteral("depth_min_ft")).toInt();
        a.depthMaxFt = p.value(QStringLiteral("depth_max_ft")).toInt();
        a.centroid = {p.value(QStringLiteral("centroid_lat")).toDouble(), p.value(QStringLiteral("centroid_lon")).toDouble()};
        const QJsonObject g = f.value(QStringLiteral("geometry")).toObject();
        if (g.value(QStringLiteral("type")).toString() != QStringLiteral("Polygon"))
            return fail(QStringLiteral("Area %1 is not a Polygon.").arg(a.id));
        const QJsonArray ring = g.value(QStringLiteral("coordinates")).toArray().first().toArray();
        for (const QJsonValue& pt : ring) {
            const QJsonArray c = pt.toArray();
            if (c.size() < 2)
                return fail(QStringLiteral("Area %1 has a bad point.").arg(a.id));
            a.ring.append({c.at(1).toDouble(), c.at(0).toDouble()});
        }
        if (a.ring.size() < 4)
            return fail(QStringLiteral("Area %1 has too few ring points.").arg(a.id));
        out.append(a);
    }
    return out;
}
