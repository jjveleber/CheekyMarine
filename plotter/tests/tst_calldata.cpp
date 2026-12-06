#include "core/CallData.h"
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QtTest>
#include <cmath>

namespace {
QByteArray readFixture(const char* name)
{
    QFile f(QStringLiteral(PLOTTER_FIXTURES "/call/") + QLatin1String(name));
    if (!f.open(QIODevice::ReadOnly))
        return {};
    return f.readAll();
}
QJsonObject stateObject() { return QJsonDocument::fromJson(readFixture("state.json")).object(); }
QByteArray toJson(const QJsonObject& o) { return QJsonDocument(o).toJson(QJsonDocument::Compact); }
// Edits the first area's object through fn and returns the whole state as JSON.
template <class F> QByteArray withFirstArea(F fn)
{
    QJsonObject o = stateObject();
    QJsonObject areas = o.value(QStringLiteral("areas")).toObject();
    const QString id = areas.keys().first();
    QJsonObject a = areas.value(id).toObject();
    fn(a);
    areas.insert(id, a);
    o.insert(QStringLiteral("areas"), areas);
    return toJson(o);
}
}

class TstCallData : public QObject {
    Q_OBJECT
private slots:
    void parsesFixtureState()
    {
        const QJsonObject o = stateObject();
        const auto s = parseCallState(readFixture("state.json"));
        QVERIFY2(s.has_value(), s ? "" : qPrintable(s.error()));
        QCOMPARE(s->times.size(), o.value(QStringLiteral("times")).toArray().size());
        QCOMPARE(s->stepMinutes, 15);
        QVERIFY(!s->stale);
        QCOMPARE(s->series.size(), o.value(QStringLiteral("areas")).toObject().size());
        for (const CallSeries& cs : s->series) {
            QCOMPARE(cs.speedKt.size(), s->times.size());
            QCOMPARE(cs.fed.size(), s->times.size());
            QCOMPARE(cs.score.size(), s->times.size());
            QCOMPARE(cs.state.size(), s->times.size());
        }
        QCOMPARE(s->generatedAt, QDateTime::fromString(o.value(QStringLiteral("generated_at")).toString(), Qt::ISODate));
        QCOMPARE(s->generatedAt.toUTC().date(), QDate(2026, 10, 25));
        QCOMPARE(s->times.first().offsetFromUtc(), -7 * 3600);
    }
    void parsesFixtureAreas()
    {
        const int want = QJsonDocument::fromJson(readFixture("areas.json")).object().value(QStringLiteral("features")).toArray().size();
        const auto areas = parseCallAreas(readFixture("areas.json"));
        QVERIFY2(areas.has_value(), areas ? "" : qPrintable(areas.error()));
        QCOMPARE(areas->size(), want);
        const CallArea* a = nullptr;
        for (const CallArea& c : *areas)
            if (c.id == QStringLiteral("47.7675_122.4608"))
                a = &c;
        QVERIFY(a);
        QCOMPARE(a->name, QStringLiteral("Jeff Head, northeast flank"));
        QCOMPARE(a->side, QStringLiteral("northeast flank"));
        QVERIFY(a->depthMinFt > 0 && a->depthMaxFt >= a->depthMinFt);
        QVERIFY(a->ring.size() > 3);
        QVERIFY(std::fabs(a->ring[0].lat - 47.7) < 0.1);
        QVERIFY(a->ring[0].lon < -122.0); // (lon, lat) order was swapped
        QVERIFY(std::fabs(a->centroid.lat - 47.7675) < 0.001);
        QVERIFY(std::fabs(a->centroid.lon + 122.4608) < 0.001);
    }
    void stateIdAbsentFromStateIsInAreas()
    {
        const auto s = parseCallState(readFixture("state.json"));
        const auto areas = parseCallAreas(readFixture("areas.json"));
        QVERIFY(s && areas);
        int missing = 0;
        for (const CallArea& c : *areas)
            missing += s->series.contains(c.id) ? 0 : 1;
        QCOMPARE(missing, 1);
    }
    void rejectsShortArray()
    {
        const QByteArray j = withFirstArea([](QJsonObject& a) {
            QJsonArray sc = a.value(QStringLiteral("score")).toArray();
            sc.removeLast();
            a.insert(QStringLiteral("score"), sc);
        });
        QVERIFY(!parseCallState(j).has_value());
    }
    void rejectsUnevenTimes()
    {
        QJsonObject o = stateObject();
        QJsonArray t = o.value(QStringLiteral("times")).toArray();
        const QDateTime moved = QDateTime::fromString(t.at(5).toString(), Qt::ISODate).addSecs(5 * 60);
        t.replace(5, moved.toString(Qt::ISODate));
        o.insert(QStringLiteral("times"), t);
        QVERIFY(!parseCallState(toJson(o)).has_value());
    }
    void rejectsEmptyTimes()
    {
        QJsonObject o = stateObject();
        o.insert(QStringLiteral("times"), QJsonArray());
        QVERIFY(!parseCallState(toJson(o)).has_value());
    }
    void rejectsMalformedJson()
    {
        QVERIFY(!parseCallState("{\"times\": [").has_value());
        QVERIFY(!parseCallState("<html>502</html>").has_value());
        QVERIFY(!parseCallAreas("{\"features\": [").has_value());
    }
    void rejectsUnavailable()
    {
        QJsonObject o = stateObject();
        o.insert(QStringLiteral("available"), false);
        QVERIFY(!parseCallState(toJson(o)).has_value());
    }
    void rejectsAreaWithoutId()
    {
        QJsonObject o = QJsonDocument::fromJson(readFixture("areas.json")).object();
        QJsonArray f = o.value(QStringLiteral("features")).toArray();
        QJsonObject first = f.at(0).toObject();
        QJsonObject p = first.value(QStringLiteral("properties")).toObject();
        p.remove(QStringLiteral("id"));
        first.insert(QStringLiteral("properties"), p);
        f.replace(0, first);
        o.insert(QStringLiteral("features"), f);
        QVERIFY(!parseCallAreas(toJson(o)).has_value());
    }
};

QTEST_APPLESS_MAIN(TstCallData)
#include "tst_calldata.moc"
