#include "core/CallDay.h"
#include "core/CallModel.h"
#include "core/CallStore.h"
#include "core/FishingCall.h"
#include "core/Geo.h"
#include "core/Settings.h"
#include "core/Store.h"
#include "core/VesselModel.h"
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <QtTest>
#include <cmath>
#include <cstdlib>
#include <ctime>

namespace {
const bool kTz = (setenv("TZ", "America/Los_Angeles", 1), tzset(), true);

QByteArray readFixture(const char* name)
{
    QFile f(QStringLiteral(PLOTTER_FIXTURES "/call/") + QLatin1String(name));
    if (!f.open(QIODevice::ReadOnly))
        return {};
    return f.readAll();
}
QJsonObject stateObject() { return QJsonDocument::fromJson(readFixture("state.json")).object(); }
QByteArray toJson(const QJsonObject& o) { return QJsonDocument(o).toJson(QJsonDocument::Compact); }
QDateTime pdt(int month, int day, int h, int m, int s = 0)
{
    return QDateTime(QDate(2026, month, day), QTime(h, m, s), QTimeZone::fromSecondsAheadOfUtc(-7 * 3600));
}

const QString kEast = QStringLiteral("47.7455_122.4396");    // east flank, no fish steps
const QString kNorthEast = QStringLiteral("47.7675_122.4608"); // northeast flank, fish from step 22
const QString kSouth = QStringLiteral("47.7341_122.4610");   // south flank, overlaps 47.7335_122.4724
const QString kLone = QStringLiteral("47.6749_122.2167");    // west flank, no series in the state

// One square ring, (lon, lat) corners, as a GeoJSON feature.
QJsonObject square(const QString& id, const QString& side, double lat0, double lon0, double lat1, double lon1)
{
    const QJsonArray ring{QJsonArray{lon0, lat0}, QJsonArray{lon1, lat0}, QJsonArray{lon1, lat1}, QJsonArray{lon0, lat1},
                          QJsonArray{lon0, lat0}};
    return QJsonObject{
        {QStringLiteral("type"), QStringLiteral("Feature")},
        {QStringLiteral("geometry"), QJsonObject{{QStringLiteral("type"), QStringLiteral("Polygon")},
                                                 {QStringLiteral("coordinates"), QJsonArray{ring}}}},
        {QStringLiteral("properties"),
         QJsonObject{{QStringLiteral("id"), id},
                     {QStringLiteral("name"), QStringLiteral("Test, ") + side},
                     {QStringLiteral("side"), side},
                     {QStringLiteral("depth_min_ft"), 40},
                     {QStringLiteral("depth_max_ft"), 100},
                     {QStringLiteral("centroid_lat"), (lat0 + lat1) / 2},
                     {QStringLiteral("centroid_lon"), (lon0 + lon1) / 2}}}};
}

// A store, settings, vessel and clock around one FishingCall.
struct Rig {
    QTemporaryDir tmp;
    std::unique_ptr<Store> db;
    std::unique_ptr<Settings> settings;
    std::unique_ptr<CallStore> store;
    VesselModel vessel;
    QDateTime now = pdt(10, 25, 16, 7);
    std::unique_ptr<FishingCall> call;

    explicit Rig(const QByteArray& state = readFixture("state.json"), const QByteArray& areas = readFixture("areas.json"))
    {
        db = std::move(*Store::open(tmp.path()));
        settings = std::make_unique<Settings>(*db);
        store = std::make_unique<CallStore>(tmp.path() + QStringLiteral("/call"));
        if (!state.isEmpty()) store->saveState(state, QString());
        if (!areas.isEmpty()) store->saveAreas(areas, QString());
        call = std::make_unique<FishingCall>(*store, vessel, *settings, [this] { return now; });
    }
    void at(double lat, double lon)
    {
        VesselState s;
        s.lat = lat;
        s.lon = lon;
        vessel.setLive(true);
        vessel.setState(s);
    }
    CallState state() const { return *parseCallState(*store->state()); }
    CallArea area(const QString& id) const
    {
        const QList<CallArea> all = *parseCallAreas(*store->areas());
        for (const CallArea& a : all)
            if (a.id == id) return a;
        return {};
    }
    QJsonObject feature(const QString& id) const
    {
        for (const QJsonValue& f : call->areasGeoJson().value(QStringLiteral("features")).toArray())
            if (f[QStringLiteral("properties")][QStringLiteral("id")].toString() == id) return f.toObject();
        return {};
    }
};

QString oneDecimalKt(double kt) { return QString::number(std::round(kt * 10.0) / 10.0 + 0.0, 'f', 1); }
} // namespace

class TstFishingCall : public QObject {
    Q_OBJECT
private slots:
    void freshChip()
    {
        Rig r;
        QVERIFY(r.call->hasCall());
        QVERIFY(r.call->atNow());
        QCOMPARE(r.call->step(), 28); // 16:00 is 28 steps after 09:00
        // The call ends 10-26 21:00, the day after now.
        QCOMPARE(r.call->chip(), QStringLiteral("Call from 3:39 PM, good to tomorrow 9:00 PM"));
        QVERIFY(!r.call->chipAlert());
    }
    void pastEndOfCall()
    {
        Rig r;
        const CallArea a = r.area(kNorthEast);
        r.at(a.centroid.lat, a.centroid.lon);
        r.now = pdt(10, 27, 8, 0); // the last time is 10-26 21:00
        r.call->reload();
        QCOMPARE(r.call->step(), -1);
        QCOMPARE(r.call->chip(), QStringLiteral("No call for this time"));
        QVERIFY(r.call->chipAlert());
        QCOMPARE(r.call->fieldValue(Field::Call), QStringLiteral("No call"));
        QCOMPARE(r.call->fieldValue(Field::BottomSpeed), QStringLiteral("--"));
        QCOMPARE(r.call->fieldValue(Field::Area), QStringLiteral("northeast flank"));
        const QJsonArray s = r.feature(kNorthEast)[QStringLiteral("properties")][QStringLiteral("s")].toArray();
        QCOMPARE(s.size(), r.state().times.size());
        QCOMPARE(s.at(0).toDouble(), r.state().series.value(kNorthEast).score.at(0));
        QCOMPARE(r.call->sheet(kNorthEast).value(QStringLiteral("word")).toString(), QStringLiteral("No call"));
    }
    void staleAt7h()
    {
        Rig r;
        const QDateTime gen = r.state().generatedAt;
        r.now = gen.addSecs(6 * 3600 + 59 * 60);
        r.call->reload();
        QCOMPARE(r.call->chip(), QStringLiteral("Call from 3:39 PM, good to tomorrow 9:00 PM"));
        QVERIFY(!r.call->chipAlert());
        r.now = gen.addSecs(7 * 3600 + 60);
        r.call->reload();
        QVERIFY(r.call->step() >= 0);
        QCOMPARE(r.call->chip(), QStringLiteral("Call from 3:39 PM is old"));
        QVERIFY(r.call->chipAlert());

        QJsonObject o = stateObject();
        o.insert(QStringLiteral("stale"), true);
        Rig flagged(toJson(o));
        QCOMPARE(flagged.call->chip(), QStringLiteral("Call from 3:39 PM is old"));
        QVERIFY(flagged.call->chipAlert());
    }
    // The end time says its day: none on the same day, "tomorrow" the next day, else the weekday.
    void chipEndDay()
    {
        QJsonObject o = stateObject();
        o.insert(QStringLiteral("generated_at"), QStringLiteral("2026-10-26T08:00:00-07:00"));
        Rig sameDay(toJson(o));
        sameDay.now = pdt(10, 26, 10, 0);
        sameDay.call->reload();
        QCOMPARE(sameDay.call->chip(), QStringLiteral("Call from 8:00 AM, good to 9:00 PM"));

        // 30 min steps from 10-25 09:00: the last of the 145 times is 10-28 09:00, a Wednesday.
        o = stateObject();
        QJsonArray times;
        for (int i = 0; i < 145; ++i) times.append(pdt(10, 25, 9, 0).addSecs(i * 1800).toString(Qt::ISODate));
        o.insert(QStringLiteral("times"), times);
        o.insert(QStringLiteral("step_minutes"), 30);
        Rig later(toJson(o));
        QVERIFY(later.call->step() >= 0);
        QCOMPARE(later.call->chip(), QStringLiteral("Call from 3:39 PM, good to Wed 9:00 AM"));
    }
    // "Call from" says its day the same way: "yesterday" the day before, else the weekday.
    void chipFromDay()
    {
        QJsonObject o = stateObject();
        o.insert(QStringLiteral("generated_at"), QStringLiteral("2026-10-25T21:00:00-07:00"));
        Rig lastNight(toJson(o));
        lastNight.now = pdt(10, 26, 1, 0);
        lastNight.call->reload();
        QCOMPARE(lastNight.call->chip(), QStringLiteral("Call from yesterday 9:00 PM, good to 9:00 PM"));

        o.insert(QStringLiteral("generated_at"), QStringLiteral("2026-10-23T15:39:00-07:00")); // a Friday
        Rig older(toJson(o));
        QCOMPARE(older.call->chip(), QStringLiteral("Call from Fri 3:39 PM is old"));
    }
    void missing()
    {
        Rig r{QByteArray(), QByteArray()};
        QVERIFY(!r.call->hasCall());
        QCOMPARE(r.call->step(), -1);
        QCOMPARE(r.call->chip(), QStringLiteral("No fishing call yet: connect to a network"));
        QVERIFY(r.call->chipAlert());
        QCOMPARE(r.call->fieldValue(Field::Call), QStringLiteral("No call"));
        QVERIFY(r.call->areasGeoJson().value(QStringLiteral("features")).toArray().isEmpty());
        QVERIFY(!r.call->property("generated").toDateTime().isValid());
    }
    void missingAfterFailedDownload()
    {
        Rig r{QByteArray(), QByteArray()};
        r.call->setCheckOffline(false);
        QCOMPARE(r.call->chip(), QStringLiteral("No fishing call yet: download failed"));
        QVERIFY(r.call->chipAlert());
        r.call->setCheckOffline(true);
        QCOMPARE(r.call->chip(), QStringLiteral("No fishing call yet: connect to a network"));
    }
    void generatedTime()
    {
        Rig r;
        QCOMPARE(r.call->property("generated").toDateTime(), r.state().generatedAt);
        QVERIFY(r.call->property("generated").toDateTime().isValid());
    }
    void areaFieldCases()
    {
        Rig r;
        QCOMPARE(r.call->fieldValue(Field::Area), QStringLiteral("No position"));
        QCOMPARE(r.call->fieldUnit(Field::Area), QString());
        QCOMPARE(r.call->areaForSheet(), QString());

        const CallArea east = r.area(kEast);
        r.at(east.centroid.lat, east.centroid.lon);
        QCOMPARE(r.call->fieldValue(Field::Area), QStringLiteral("east flank"));
        QCOMPARE(r.call->fieldUnit(Field::Area), QString());
        QCOMPARE(r.call->areaForSheet(), kEast);

        // East of the lone area's ring, 0.27 nm from its centroid.
        r.at(47.6749, -122.2100);
        QCOMPARE(r.call->areaAt(47.6749, -122.2100), QString());
        QCOMPARE(r.call->fieldValue(Field::Area), QStringLiteral("Open water"));
        QCOMPARE(r.call->fieldUnit(Field::Area), QStringLiteral("Nearest: west flank, 0.3 nm"));
        QCOMPARE(r.call->areaForSheet(), kLone);

        // 7 nm from the nearest centroid.
        r.at(47.60, -122.35);
        QCOMPARE(r.call->fieldValue(Field::Area), QStringLiteral("Open water"));
        QCOMPARE(r.call->fieldUnit(Field::Area), QString());
        QCOMPARE(r.call->areaForSheet(), QString());

        // The fixture's south flank ring overlaps the next one; the file's first wins.
        QCOMPARE(r.call->areaAt(47.7341, -122.4610), kSouth);

        // Synthetic: a big square first, a small one inside it second. Inside both gives the first,
        // even though the second's centroid is nearer.
        const QJsonObject areas{{QStringLiteral("type"), QStringLiteral("FeatureCollection")},
                                {QStringLiteral("features"),
                                 QJsonArray{square(QStringLiteral("big"), QStringLiteral("big side"), 47.0, -123.0, 47.1, -122.9),
                                            square(QStringLiteral("small"), QStringLiteral("small side"), 47.01, -122.99, 47.02, -122.98)}}};
        Rig s{QByteArray(), toJson(areas)};
        s.at(47.015, -122.985);
        QCOMPARE(s.call->areaAt(47.015, -122.985), QStringLiteral("big"));
        QCOMPARE(s.call->fieldValue(Field::Area), QStringLiteral("big side"));
        QCOMPARE(s.call->areaAt(47.2, -122.985), QString());
    }
    // reload takes the store's parse of the state, not a new parse of the file.
    void reloadReusesStoreParse()
    {
        Rig r;
        QFile f(r.tmp.path() + QStringLiteral("/call/state.json"));
        QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
        f.write("junk");
        f.close();
        r.call->reload();
        QVERIFY(r.call->hasCall());
        QCOMPARE(r.call->generated(), r.store->parsedState()->generatedAt);
    }
    // The area own ship is in is kept per position; a reload with new outlines asks again.
    void containingFollowsReload()
    {
        const auto areasWith = [](double lat0) {
            return toJson(QJsonObject{{QStringLiteral("type"), QStringLiteral("FeatureCollection")},
                                      {QStringLiteral("features"),
                                       QJsonArray{square(QStringLiteral("sq"), QStringLiteral("sq side"), lat0, -123.0,
                                                         lat0 + 0.1, -122.9)}}});
        };
        Rig s{QByteArray(), areasWith(47.0)};
        s.at(47.05, -122.95);
        QCOMPARE(s.call->fieldValue(Field::Area), QStringLiteral("sq side"));
        QVERIFY(s.store->saveAreas(areasWith(48.0), QString()));
        s.call->reload();
        QCOMPARE(s.call->fieldValue(Field::Area), QStringLiteral("Open water"));
        QCOMPARE(s.call->areaAt(47.05, -122.95), QString());
        QCOMPARE(s.call->areaAt(48.05, -122.95), QStringLiteral("sq"));
    }
    // A chosen time that moves the fields (bar open) keeps the vessel's change check current: the
    // next update at the same place does not signal again.
    void fieldsKeyFollowsChosen()
    {
        Rig r;
        const CallArea ne = r.area(kNorthEast);
        r.at(ne.centroid.lat, ne.centroid.lon);
        const QString before = r.call->fieldValue(Field::BottomSpeed);
        r.call->setBarOpen(true);
        r.call->choose(r.state().times[40].toMSecsSinceEpoch());
        QVERIFY(r.call->fieldValue(Field::BottomSpeed) != before);
        QSignalSpy spy(r.call.get(), &FishingCall::timeChanged);
        r.at(ne.centroid.lat + 0.00001, ne.centroid.lon);
        QCOMPARE(spy.count(), 0);
    }
    // An area with no side shows its name in the Area slot and the nearest line.
    void emptySideShowsName()
    {
        QJsonObject f = square(QStringLiteral("sq"), QString(), 47.0, -123.0, 47.01, -122.99);
        QJsonObject p = f.value(QStringLiteral("properties")).toObject();
        p.insert(QStringLiteral("name"), QStringLiteral("Jeff Head"));
        f.insert(QStringLiteral("properties"), p);
        Rig s{QByteArray(), toJson(QJsonObject{{QStringLiteral("type"), QStringLiteral("FeatureCollection")},
                                               {QStringLiteral("features"), QJsonArray{f}}})};
        s.at(47.005, -122.995);
        QCOMPARE(s.call->fieldValue(Field::Area), QStringLiteral("Jeff Head"));
        s.at(47.005, -122.98); // east of the ring, 0.6 nm from its centroid
        QCOMPARE(s.call->fieldUnit(Field::Area), QStringLiteral("Nearest: Jeff Head, 0.6 nm"));
    }
    // The map's box from its four corners (main.cpp feeds it to setVisibleBounds): a rotated view's
    // box holds every corner, so no area in view is missed.
    void viewBoxFromCorners()
    {
        // 45 degrees: each px is 0.0001 degree along both axes.
        const auto rotated = [](QPointF p) { return LatLon{47.70 - (p.x() + p.y()) * 0.0001, -122.45 + (p.x() - p.y()) * 0.0001}; };
        QVERIFY(!viewBox(0, 300, rotated));
        QVERIFY(!viewBox(500, 0.5, rotated));
        const auto b = viewBox(500, 300, rotated);
        QVERIFY(b);
        QVERIFY(qFuzzyCompare(b->south, 47.62));
        QVERIFY(qFuzzyCompare(b->north, 47.70));
        QVERIFY(qFuzzyCompare(b->west, -122.48));
        QVERIFY(qFuzzyCompare(b->east, -122.40));
    }
    void vesselMoveSignalsOnFieldChange()
    {
        Rig r;
        const CallArea east = r.area(kEast);
        r.at(east.centroid.lat, east.centroid.lon);
        QSignalSpy spy(r.call.get(), &FishingCall::timeChanged);
        r.at(east.centroid.lat + 0.00001, east.centroid.lon); // same area, same fields
        QCOMPARE(spy.count(), 0);
        const CallArea ne = r.area(kNorthEast);
        r.at(ne.centroid.lat, ne.centroid.lon);
        QCOMPARE(spy.count(), 1);
    }
    void unknownIdsSkipped()
    {
        QJsonObject o = stateObject();
        QJsonObject areas = o.value(QStringLiteral("areas")).toObject();
        areas.insert(QStringLiteral("48.0000_123.0000"), areas.value(kNorthEast));
        o.insert(QStringLiteral("areas"), areas);
        QTest::ignoreMessage(QtInfoMsg, QRegularExpression(QStringLiteral("^Fishing call: 1 area id\\(s\\) .*skipped")));
        Rig r(toJson(o));
        QVERIFY(r.call->hasCall());
        QCOMPARE(r.call->areasGeoJson().value(QStringLiteral("features")).toArray().size(), 6);
        QVERIFY(r.feature(QStringLiteral("48.0000_123.0000")).isEmpty());
        const QJsonArray s = r.feature(kNorthEast)[QStringLiteral("properties")][QStringLiteral("s")].toArray();
        QCOMPARE(s.at(30).toDouble(), r.state().series.value(kNorthEast).score.at(30));
        // The unknown id is not counted in the day bar: the counts match the five known series.
        const CallState st = r.state();
        QList<const CallSeries*> known;
        for (auto it = st.series.cbegin(); it != st.series.cend(); ++it)
            if (it.key() != QLatin1String("48.0000_123.0000")) known.append(&it.value());
        QCOMPARE(known.size(), 5);
        for (const QVariant& v : r.call->day().value(QStringLiteral("steps")).toList()) {
            const QVariantMap m = v.toMap();
            const int k = stepIndex(st.times, QDateTime::fromMSecsSinceEpoch(m.value(QStringLiteral("t")).toLongLong()));
            if (k >= 0) QCOMPARE(m.value(QStringLiteral("count")).toInt(), fishCounts(known, k, k).at(0));
        }
    }
    void missingSeriesGray()
    {
        Rig r;
        const QJsonArray s = r.feature(kLone)[QStringLiteral("properties")][QStringLiteral("s")].toArray();
        QCOMPARE(s.size(), r.state().times.size());
        for (const QJsonValue& v : s) QCOMPARE(v.toDouble(), -1.0);
        const QVariantMap sheet = r.call->sheet(kLone);
        QCOMPARE(sheet.value(QStringLiteral("word")).toString(), QStringLiteral("No call"));
        QCOMPARE(sheet.value(QStringLiteral("color")).toString(), QStringLiteral("#9aa3ab"));
        const CallArea lone = r.area(kLone);
        r.at(lone.centroid.lat, lone.centroid.lon);
        QCOMPARE(r.call->fieldValue(Field::Call), QStringLiteral("No call"));
        QCOMPARE(r.call->fieldValue(Field::BottomSpeed), QStringLiteral("--"));
    }
    void chosenFollowsBarOpen()
    {
        Rig r;
        const CallArea ne = r.area(kNorthEast);
        r.at(ne.centroid.lat, ne.centroid.lon);
        const CallState st = r.state();
        const CallSeries& cs = st.series[kNorthEast];
        const int nowIdx = 28;
        const int laterIdx = 40; // 19:00
        QVERIFY(cs.speedKt[nowIdx] != cs.speedKt[laterIdx]);
        const QString atNow = oneDecimalKt(cs.speedKt[nowIdx]);
        const QString atLater = oneDecimalKt(cs.speedKt[laterIdx]);
        QVERIFY(atNow != atLater);
        QCOMPARE(r.call->fieldValue(Field::BottomSpeed), atNow);
        QCOMPARE(r.call->fieldUnit(Field::BottomSpeed), QStringLiteral("kn"));
        QCOMPARE(r.call->fieldValue(Field::Call),
                 callWord(cs.state[nowIdx]) + QStringLiteral(", ") + QString::number(std::lround(cs.score[nowIdx] * 100)));

        // Chosen with the bar closed: the map moves, the fields stay at now.
        QSignalSpy spy(r.call.get(), &FishingCall::timeChanged);
        r.call->choose(st.times[laterIdx].toMSecsSinceEpoch());
        QVERIFY(spy.count() >= 1);
        QCOMPARE(r.call->step(), laterIdx);
        QVERIFY(!r.call->atNow());
        QCOMPARE(r.call->fieldValue(Field::BottomSpeed), atNow);

        r.call->setBarOpen(true);
        r.call->choose(st.times[laterIdx].toMSecsSinceEpoch());
        QVERIFY(r.call->barOpen());
        QCOMPARE(r.call->fieldValue(Field::BottomSpeed), atLater);
        QCOMPARE(r.call->fieldValue(Field::Call),
                 callWord(cs.state[laterIdx]) + QStringLiteral(", ") + QString::number(std::lround(cs.score[laterIdx] * 100)));

        r.call->setBarOpen(false);
        QVERIFY(r.call->atNow());
        QCOMPARE(r.call->step(), nowIdx);
        QCOMPARE(r.call->fieldValue(Field::BottomSpeed), atNow);

        r.call->setBarOpen(true);
        r.call->choose(st.times[laterIdx].toMSecsSinceEpoch());
        r.call->backToNow();
        QVERIFY(r.call->atNow());
        QCOMPARE(r.call->step(), nowIdx);
    }
    void stepBySnaps()
    {
        Rig r; // now 16:07
        r.call->stepBy(1);
        QCOMPARE(r.call->chosen(), pdt(10, 25, 16, 15));
        r.call->stepBy(1);
        QCOMPARE(r.call->chosen(), pdt(10, 25, 16, 30));
        r.call->stepBy(-1);
        QCOMPARE(r.call->chosen(), pdt(10, 25, 16, 15));
        r.call->choose(pdt(10, 25, 17, 22).toMSecsSinceEpoch());
        QCOMPARE(r.call->chosen(), pdt(10, 25, 17, 15));
        r.call->choose(pdt(10, 25, 17, 23).toMSecsSinceEpoch());
        QCOMPARE(r.call->chosen(), pdt(10, 25, 17, 30));

        const QVariantMap day = r.call->day();
        const QDateTime start = QDateTime::fromMSecsSinceEpoch(day.value(QStringLiteral("start")).toLongLong());
        const QDateTime end = QDateTime::fromMSecsSinceEpoch(day.value(QStringLiteral("end")).toLongLong());
        QVERIFY(start < pdt(10, 25, 9, 0) && end > pdt(10, 25, 21, 0));
        r.call->stepBy(-1000);
        QCOMPARE(r.call->chosen(), start);
        r.call->stepBy(-1);
        QCOMPARE(r.call->chosen(), start);
        r.call->stepBy(1000);
        QCOMPARE(r.call->chosen(), end);
        r.call->choose(end.addDays(2).toMSecsSinceEpoch());
        QCOMPARE(r.call->chosen(), end);
        r.call->choose(start.addDays(-2).toMSecsSinceEpoch());
        QCOMPARE(r.call->chosen(), start);
    }
    void sheetContents()
    {
        Rig r;
        const CallState st = r.state();
        const CallArea east = r.area(kEast);
        const int idx = 36; // 18:00
        r.call->choose(st.times[idx].toMSecsSinceEpoch());
        QCOMPARE(r.call->step(), idx);
        const AreaInfo info = areaAt(st.series[kEast], idx, st.times);
        const SheetLines lines = sheetLines(info, east, r.settings->unitPrefs());

        QVariantMap sh = r.call->sheet(kEast);
        QCOMPARE(sh.value(QStringLiteral("title")).toString(), QStringLiteral("Jeff Head"));
        QCOMPARE(sh.value(QStringLiteral("subtitle")).toString(), QStringLiteral("east flank"));
        QCOMPARE(sh.value(QStringLiteral("word")).toString(), lines.verdict);
        QCOMPARE(sh.value(QStringLiteral("color")).toString(), scoreColor(info.score).name());
        QCOMPARE(sh.value(QStringLiteral("bottom")).toString(), lines.bottom);
        QCOMPARE(sh.value(QStringLiteral("bait")).toString(), lines.bait);
        QCOMPARE(sh.value(QStringLiteral("depth")).toString(), lines.depth);
        QCOMPARE(sh.value(QStringLiteral("best")).toString(), lines.best);
        QCOMPARE(sh.value(QStringLiteral("distance")).toString(), QString());

        const QVariantList steps = r.call->day().value(QStringLiteral("steps")).toList();
        const QVariantList strip = sh.value(QStringLiteral("strip")).toList();
        QCOMPARE(strip.size(), steps.size());
        int stripIndex = -1;
        for (int i = 0; i < steps.size(); ++i) {
            const QDateTime t = QDateTime::fromMSecsSinceEpoch(steps[i].toMap().value(QStringLiteral("t")).toLongLong());
            if (t == st.times[idx]) stripIndex = i;
            const int k = stepIndex(st.times, t);
            QCOMPARE(strip[i].toString(), k < 0 ? QStringLiteral("#9aa3ab") : scoreColor(st.series[kEast].score[k]).name());
        }
        QVERIFY(stripIndex > 0);
        QCOMPARE(sh.value(QStringLiteral("stripIndex")).toInt(), stripIndex);

        r.at(east.centroid.lat, east.centroid.lon);
        QCOMPARE(r.call->sheet(kEast).value(QStringLiteral("distance")).toString(), QStringLiteral("You are here"));
        const CallArea lone = r.area(kLone);
        r.at(lone.centroid.lat, lone.centroid.lon);
        const double nm = distanceM(lone.centroid, east.centroid) / 1852.0;
        QCOMPARE(r.call->sheet(kEast).value(QStringLiteral("distance")).toString(),
                 QString::number(nm, 'f', 1) + QStringLiteral(" nm"));
        // An id not in the areas file has no sheet.
        QCOMPARE(r.call->sheet(QStringLiteral("nope")), QVariantMap());
    }
    void dayCounts()
    {
        Rig r;
        const CallState st = r.state();
        QList<const CallSeries*> all;
        for (const CallSeries& s : st.series) all.append(&s);
        const QVariantMap day = r.call->day();
        QVERIFY(!day.value(QStringLiteral("tomorrow")).toBool());
        const QVariantList steps = day.value(QStringLiteral("steps")).toList();
        QVERIFY(steps.size() > 4);
        int outside = 0, fish = 0;
        for (int i = 0; i < steps.size(); ++i) {
            const QVariantMap m = steps[i].toMap();
            const QDateTime t = QDateTime::fromMSecsSinceEpoch(m.value(QStringLiteral("t")).toLongLong());
            QCOMPARE(m.value(QStringLiteral("label")).toString(), QLocale::c().toString(t.toLocalTime(), QStringLiteral("h:mm AP")));
            const int k = stepIndex(st.times, t);
            QCOMPARE(m.value(QStringLiteral("inCall")).toBool(), k >= 0);
            if (k < 0) {
                ++outside;
                QCOMPARE(m.value(QStringLiteral("count")).toInt(), 0);
            } else {
                QCOMPARE(m.value(QStringLiteral("count")).toInt(), fishCounts(all, k, k).at(0));
                fish += m.value(QStringLiteral("count")).toInt();
            }
            if (t == pdt(10, 25, 16, 0)) QCOMPARE(day.value(QStringLiteral("nowIndex")).toInt(), i);
        }
        QVERIFY(outside > 0);
        QVERIFY(fish > 0);
        QCOMPARE(day.value(QStringLiteral("lookingAt")).toString(), QStringLiteral("Now · 4:07 PM"));
        QVERIFY(day.contains(QStringLiteral("dawn")) && day.contains(QStringLiteral("dusk")));
    }
    // Spec 6.5: the bars count only the areas in view. The box below holds 47.7388_122.4417 (fish
    // steps) and the no-fish areas east and south, but not the northeast flank (fish from step 22).
    void dayCountsInView()
    {
        Rig r;
        const CallState st = r.state();
        QList<const CallSeries*> inView;
        for (auto it = st.series.cbegin(); it != st.series.cend(); ++it)
            if (it.key() != kNorthEast) inView.append(&it.value());

        QSignalSpy spy(r.call.get(), &FishingCall::timeChanged);
        r.call->setVisibleBounds(47.70, -122.475, 47.743, -122.40);
        QCOMPARE(spy.count(), 1);
        const QVariantList steps = r.call->day().value(QStringLiteral("steps")).toList();
        int fishSteps = 0;
        for (const QVariant& v : steps) {
            const QVariantMap m = v.toMap();
            const int k = stepIndex(st.times, QDateTime::fromMSecsSinceEpoch(m.value(QStringLiteral("t")).toLongLong()));
            if (k < 0) continue;
            QCOMPARE(m.value(QStringLiteral("count")).toInt(), fishCounts(inView, k, k).at(0));
            fishSteps += m.value(QStringLiteral("count")).toInt();
        }
        QVERIFY(fishSteps > 0);

        // A pan that keeps the same areas in view does not signal.
        r.call->setVisibleBounds(47.701, -122.474, 47.742, -122.41);
        QCOMPARE(spy.count(), 1);

        // Bounds over open water only: every count is 0.
        r.call->setVisibleBounds(47.0, -123.0, 47.1, -122.9);
        QCOMPARE(spy.count(), 2);
        for (const QVariant& v : r.call->day().value(QStringLiteral("steps")).toList())
            QCOMPARE(v.toMap().value(QStringLiteral("count")).toInt(), 0);
    }

    void stampInsideArea()
    {
        Rig r;
        const LatLon c = r.area(kEast).centroid;
        const QJsonObject m = r.call->modelStamp(c.lat, c.lon, r.now);
        QCOMPARE(m.keys(), (QStringList{"areaId", "modelTime", "score", "state"}));
        QCOMPARE(m.value("areaId").toString(), kEast);
        QCOMPARE(m.value("score").toDouble(), r.state().series[kEast].score[28]);
        QCOMPARE(m.value("state").toString(), r.state().series[kEast].state[28]);
        QCOMPARE(m.value("state").toString(), QStringLiteral("none"));
        QCOMPARE(m.value("modelTime").toString(), QStringLiteral("2026-10-25T16:00:00-07:00"));
    }
    void stampUsesNowNotChosen()
    {
        Rig r;
        r.call->setBarOpen(true);
        r.call->choose(pdt(10, 25, 18, 0).toMSecsSinceEpoch());
        const LatLon c = r.area(kEast).centroid;
        QCOMPARE(r.call->modelStamp(c.lat, c.lon, r.now).value("modelTime").toString(),
                 QStringLiteral("2026-10-25T16:00:00-07:00"));
    }
    void stampNullCases()
    {
        Rig r;
        QVERIFY(r.call->modelStamp(47.60, -122.35, r.now).isEmpty());
        const LatLon lone = r.area(kLone).centroid;
        QVERIFY(r.call->modelStamp(lone.lat, lone.lon, r.now).isEmpty());
        const LatLon c = r.area(kEast).centroid;
        QVERIFY(r.call->modelStamp(c.lat, c.lon, pdt(10, 26, 22, 0)).isEmpty());
        Rig none({}, {});
        QVERIFY(none.call->modelStamp(c.lat, c.lon, none.now).isEmpty());
    }
    void stampModelTimeVerbatim()
    {
        Rig r;
        const LatLon c = r.area(kEast).centroid;
        const QJsonArray times = stateObject().value("times").toArray();
        QVERIFY(times.size() > 0);
        for (int i = 0; i < times.size(); ++i) {
            const QDateTime now = QDateTime::fromString(times[i].toString(), Qt::ISODate).addSecs(14 * 60);
            QCOMPARE(r.call->modelStamp(c.lat, c.lon, now).value("modelTime").toString(), times[i].toString());
        }
    }
    // A time string not in Qt's own form (milliseconds, Z) is kept as the file wrote it.
    void stampModelTimeVerbatimOtherForms()
    {
        QJsonObject o = stateObject();
        const QJsonArray src = o.value("times").toArray();
        QJsonArray times;
        for (int i = 0; i < src.size(); ++i)
            times.append(QDateTime::fromString(src[i].toString(), Qt::ISODate).toUTC().toString(Qt::ISODateWithMs));
        QVERIFY(times[0].toString().endsWith(QStringLiteral(".000Z")));
        o.insert(QStringLiteral("times"), times);
        Rig r(toJson(o));
        const LatLon c = r.area(kEast).centroid;
        for (int i = 0; i < times.size(); ++i) {
            const QDateTime now = QDateTime::fromString(times[i].toString(), Qt::ISODate).addSecs(14 * 60);
            QCOMPARE(r.call->modelStamp(c.lat, c.lon, now).value("modelTime").toString(), times[i].toString());
        }
    }
    void areaNameKnown()
    {
        Rig r;
        QCOMPARE(r.call->areaName(kEast), r.area(kEast).name);
        QCOMPARE(r.call->areaName("nope"), QString());
    }
};

QTEST_GUILESS_MAIN(TstFishingCall)
#include "tst_fishingcall.moc"
