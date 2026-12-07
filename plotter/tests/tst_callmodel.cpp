#include "core/CallModel.h"
#include <QtTest>
#include <cstdlib>
#include <ctime>

namespace {
// Local-time labels are checked in Seattle time, as in wa-creel's tests. Set before any QDateTime use.
const bool kTz = (setenv("TZ", "America/Los_Angeles", 1), tzset(), true);

const qint64 T0 = QDateTime::fromString(QStringLiteral("2026-10-22T12:00:00-07:00"), Qt::ISODate).toMSecsSinceEpoch();

QList<QDateTime> makeTimes()
{
    QList<QDateTime> t;
    for (int i = 0; i < 13; ++i) t << QDateTime::fromMSecsSinceEpoch(T0 + i * 900000, QTimeZone::UTC);
    return t;
}
QString hm(const QList<QDateTime>& t, int i) { return QLocale::c().toString(t[i].toLocalTime(), QStringLiteral("h:mm AP")); }
qint64 ms(const QDateTime& d) { return d.toMSecsSinceEpoch(); }

CallSeries series()
{
    CallSeries s;
    s.speedKt = {0.6, 0.5, 0.4, 0.3, 0.2, 0.2, 0.2, 0.3, 0.4, 0.5, 0.6, 0.7, 0.8};
    s.fed = {0.0, 0.15, 0.3, 0.5, 0.5, 0.45, 0.4, 0.35, 0.3, 0.25, 0.2, 0.1, 0.05};
    s.score = {0.0, 0.05, 0.2, 0.4, 0.6, 0.55, 0.5, 0.3, 0.2, 0.1, 0.05, 0.02, 0.0};
    s.state = {"none", "none", "marginal", "fair", "fish", "fish", "fish", "fair", "marginal", "marginal", "none", "none", "none"};
    return s;
}
CallArea south()
{
    CallArea a;
    a.name = QStringLiteral("South");
    a.depthMinFt = 90;
    a.depthMaxFt = 180;
    a.side = QStringLiteral("west");
    return a;
}
} // namespace

class TstCallModel : public QObject {
    Q_OBJECT
private slots:
    // One knot factor for the sheet and the Bottom speed field.
    void fromKnots()
    {
        QCOMPARE(::fromKnots(10, SpeedUnit::Knots), 10.0);
        QVERIFY(qFuzzyCompare(::fromKnots(10, SpeedUnit::Kmh), 18.52));
        QVERIFY(qFuzzyCompare(::fromKnots(10, SpeedUnit::Mph), 18520.0 / 1609.344));
    }
    void areaAtBestFishRun()
    {
        const auto times = makeTimes();
        const AreaInfo a = areaAt(series(), 1, times);
        QCOMPARE(a.state, QStringLiteral("none"));
        QVERIFY(a.pushing);
        QCOMPARE(ms(*a.lastPush), T0 + 900000);
        QVERIFY(a.best);
        QCOMPARE(a.best->tier, QStringLiteral("fish"));
        QCOMPARE(ms(a.best->start), T0 + 4 * 900000);
        QCOMPARE(ms(a.best->end), T0 + 7 * 900000);
        QCOMPARE(ms(a.best->peakAt), T0 + 4 * 900000);
    }
    void areaAtForwardOnlyAndClamp()
    {
        const auto times = makeTimes();
        const AreaInfo a = areaAt(series(), 8, times);
        QCOMPARE(a.best->tier, QStringLiteral("marginal"));
        QCOMPARE(ms(a.best->end), T0 + 10 * 900000);
        QVERIFY(!a.pushing);
        QCOMPARE(ms(*a.lastPush), T0 + 3 * 900000);

        CallSeries tail = series();
        for (int i = 10; i < 13; ++i) {
            tail.score[i] = 0.3;
            tail.state[i] = QStringLiteral("fair");
        }
        const auto b = areaAt(tail, 10, times).best;
        QVERIFY(b);
        QCOMPARE(b->tier, QStringLiteral("fair"));
        QCOMPARE(ms(b->peakAt), T0 + 10 * 900000);
        QCOMPARE(ms(b->end), T0 + 12 * 900000); // run reaches the file end: end = last time, not beyond
    }
    void areaAtNullBestWhenPeakNone() { QVERIFY(!areaAt(series(), 11, makeTimes()).best); }
    void areaAtOldSchema()
    {
        CallSeries s;
        s.speedKt = {0.5, 0.5};
        s.state = {"fish", "fish"};
        const AreaInfo a = areaAt(s, 0, makeTimes());
        QCOMPARE(a.state, QStringLiteral("none"));
        QVERIFY(!a.best);
        QCOMPARE(a.score, 0.0);
        QCOMPARE(a.fed, 0.0);
        QVERIFY(!a.pushing);
        QVERIFY(!a.lastPush);
    }
    void areaAtTrend()
    {
        const auto t = makeTimes();
        QCOMPARE(areaAt(series(), 1, t).trend, QStringLiteral("easing"));
        QCOMPARE(areaAt(series(), 5, t).trend, QStringLiteral("steady"));
        QCOMPARE(areaAt(series(), 8, t).trend, QStringLiteral("building"));
        QCOMPARE(areaAt(series(), 12, t).trend, QStringLiteral("building"));
    }
    void sheetLinesKnots()
    {
        const auto t = makeTimes();
        const CallArea area = south();
        const UnitPrefs u;
        const SheetLines l = sheetLines(areaAt(series(), 4, t), area, u);
        QCOMPARE(l.verdict, QStringLiteral("Fish now"));
        QCOMPARE(l.bottom, QStringLiteral("0.2 kn, steady"));
        QCOMPARE(l.bait, QStringLiteral("Moderate, last push ") + hm(t, 3));
        QCOMPARE(l.best, hm(t, 4) + QStringLiteral(" to ") + hm(t, 7) + QStringLiteral(", peak ") + hm(t, 4));
        QCOMPARE(l.depth, QStringLiteral("90 to 180 ft west"));
        QCOMPARE(sheetLines(areaAt(series(), 1, t), area, u).bait, QStringLiteral("Light, pushing up now"));
        QCOMPARE(sheetLines(areaAt(series(), 8, t), area, u).best,
                 hm(t, 8) + QStringLiteral(" to ") + hm(t, 10) + QStringLiteral(", peak ") + hm(t, 8) + QStringLiteral(", marginal"));
        QCOMPARE(sheetLines(areaAt(series(), 11, t), area, u).best, QStringLiteral("No window in the next 12 h"));
        CallSeries nofed = series();
        nofed.fed = QList<double>(13, 0.0);
        QCOMPARE(sheetLines(areaAt(nofed, 0, t), area, u).bait, QStringLiteral("No bait memory"));
    }
    void sheetLinesUnits()
    {
        const auto t = makeTimes();
        UnitPrefs u;
        u.speed = SpeedUnit::Mph;
        u.depth = DepthUnit::Metres;
        const SheetLines l = sheetLines(areaAt(series(), 0, t), south(), u); // 0.6 kn = 0.69 mph
        QCOMPARE(l.bottom, QStringLiteral("0.7 mph, easing"));
        QCOMPARE(l.depth, QStringLiteral("27 to 55 m west"));
        u.depth = DepthUnit::Fathoms;
        QCOMPARE(sheetLines(areaAt(series(), 0, t), south(), u).depth, QStringLiteral("15 to 30 fm west"));
    }
    void baitWording()
    {
        const auto t = makeTimes();
        const CallArea area = south();
        const UnitPrefs u;
        AreaInfo i;
        i.state = QStringLiteral("none");
        i.trend = QStringLiteral("steady");
        i.fed = 0.05;
        QCOMPARE(sheetLines(i, area, u).bait, QStringLiteral("No bait memory"));
        i.fed = 0.5;
        i.pushing = true;
        QCOMPARE(sheetLines(i, area, u).bait, QStringLiteral("Moderate, pushing up now"));
        i.pushing = false;
        i.lastPush = QDateTime::fromMSecsSinceEpoch(T0 - 2 * 3600000 - 20 * 60000, QTimeZone::UTC); // 09:40 local
        QCOMPARE(sheetLines(i, area, u).bait, QStringLiteral("Moderate, last push 9:40 AM"));
        i.lastPush.reset();
        QCOMPARE(sheetLines(i, area, u).bait, QStringLiteral("Moderate, fading"));
    }
    void strengthWords()
    {
        QCOMPARE(strengthWord(0.66), QStringLiteral("strong"));
        QCOMPARE(strengthWord(0.4), QStringLiteral("moderate"));
        QCOMPARE(strengthWord(0.2), QStringLiteral("light"));
        QCOMPARE(strengthWord(0.1), QStringLiteral("none"));
    }
    void callWords()
    {
        QCOMPARE(callWord("fish"), QStringLiteral("Fish now"));
        QCOMPARE(callWord("fair"), QStringLiteral("Fair"));
        QCOMPARE(callWord("marginal"), QStringLiteral("Marginal"));
        QCOMPARE(callWord("slow"), QStringLiteral("Nothing yet"));
    }
    void rampStops()
    {
        QCOMPARE(scoreColor(0).name(), QStringLiteral("#5b6b7b"));
        QCOMPARE(scoreColor(0.1).name(), QStringLiteral("#f08c3c"));
        QCOMPARE(scoreColor(0.25).name(), QStringLiteral("#f0c34c"));
        QCOMPARE(scoreColor(0.5).name(), QStringLiteral("#a8d94c"));
        QCOMPARE(scoreColor(0.75).name(), QStringLiteral("#35d07f"));
        QCOMPARE(scoreColor(1).name(), QStringLiteral("#5effa8"));
        QCOMPARE(scoreColor(-1).name(), QStringLiteral("#5b6b7b"));
    }
    void rampMixAndClamp()
    {
        QCOMPARE(scoreColor(0.3).name(), QStringLiteral("#e2c74c"));
        QCOMPARE(scoreColor(0.625).name(), QStringLiteral("#6fd566"));
        QCOMPARE(scoreColor(-0.2).name(), QStringLiteral("#5b6b7b"));
        QCOMPARE(scoreColor(1.4).name(), QStringLiteral("#5effa8"));
        QCOMPARE(scoreColor(std::nan("")).name(), QStringLiteral("#5b6b7b"));
    }
    void fishCountsCases()
    {
        CallSeries a, b;
        a.state = {"none", "fish", "fish"};
        b.state = {"fish", "fish", "slow"};
        QCOMPARE(fishCounts({&a, &b}, -1, 3), (QList<int>{0, 1, 2, 1, 0}));
        QCOMPARE(fishCounts({}, 0, 1), (QList<int>{0, 0}));
    }
};

QTEST_APPLESS_MAIN(TstCallModel)
#include "tst_callmodel.moc"
