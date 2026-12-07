#include "core/CallDay.h"
#include <QtTest>
#include <cstdlib>
#include <ctime>

namespace {
// Set before any QDateTime use.
const bool kTz = (setenv("TZ", "America/Los_Angeles", 1), tzset(), true);

const LatLon kSeattle{47.6, -122.3};
QDateTime D(const char* s) { return QDateTime::fromString(QString::fromLatin1(s), Qt::ISODate); }
qint64 ms(const QDateTime& d) { return d.toMSecsSinceEpoch(); }
QString hm(const QDateTime& d) { return QLocale::c().toString(d.toLocalTime(), QStringLiteral("h:mm AP")); }
int minutesApart(const QDateTime& a, const QDateTime& b) { return int(qAbs(ms(a) - ms(b)) / 60000); }
} // namespace

class TstCallDay : public QObject {
    Q_OBJECT
private slots:
    void floorCeil15()
    {
        QCOMPARE(ms(floor15(D("2026-10-19T07:03:00-07:00"))), ms(D("2026-10-19T07:00:00-07:00")));
        QCOMPARE(ms(ceil15(D("2026-10-19T18:45:00-07:00"))), ms(D("2026-10-19T18:45:00-07:00")));
        QCOMPARE(ms(ceil15(D("2026-10-19T18:46:00-07:00"))), ms(D("2026-10-19T19:00:00-07:00")));
    }
    void seattle20261019()
    {
        const DayWindow w = dayWindow(D("2026-10-19T12:00:00-07:00"), kSeattle);
        QVERIFY(!w.tomorrow);
        QVERIFY(minutesApart(w.dawn, D("2026-10-19T07:03:00-07:00")) <= 2);
        QVERIFY(minutesApart(w.dusk, D("2026-10-19T18:47:00-07:00")) <= 2);
        QCOMPARE(hm(w.start), QStringLiteral("3:00 AM"));
        QCOMPARE(hm(w.end), QStringLiteral("10:45 PM"));
    }
    void flipsToTomorrow()
    {
        const DayWindow today = dayWindow(D("2026-10-19T12:00:00-07:00"), kSeattle);
        const QDateTime after = today.end.addSecs(60);
        const DayWindow w = dayWindow(after, kSeattle);
        QVERIFY(w.tomorrow);
        QCOMPARE(w.start.toLocalTime().date(), QDate(2026, 10, 20));
        // Not at the end instant minus a minute.
        QVERIFY(!dayWindow(today.end.addSecs(-60), kSeattle).tomorrow);
        QVERIFY(dayWindow(today.end, kSeattle).tomorrow);
    }
    void stretchesStartToNow()
    {
        const DayWindow w = dayWindow(D("2026-10-19T02:07:00-07:00"), kSeattle);
        QVERIFY(!w.tomorrow);
        QCOMPARE(ms(w.start), ms(D("2026-10-19T02:00:00-07:00")));
    }
    void summerWindowCrossesMidnight()
    {
        // Late June at 47.6 N: dusk plus 4 h passes midnight, so the window ends on the next date.
        const DayWindow w = dayWindow(D("2026-06-22T00:30:00-07:00"), kSeattle);
        QVERIFY(!w.tomorrow);
        QCOMPARE(w.start.toLocalTime().date(), QDate(2026, 6, 22));
        QCOMPARE(w.end.toLocalTime().date(), QDate(2026, 6, 23));
        QCOMPARE(ms(w.start), ms(D("2026-06-22T00:30:00-07:00")));
    }
    void stepIndexOnAndOffAxis()
    {
        QList<QDateTime> times;
        for (int i = 0; i < 13; ++i) times << D("2026-10-19T04:00:00-07:00").addSecs(i * 900);
        QCOMPARE(stepIndex(times, D("2026-10-19T04:15:00-07:00")), 1);
        QCOMPARE(stepIndex(times, D("2026-10-19T04:29:00-07:00")), 1);
        QCOMPARE(stepIndex(times, D("2026-10-19T07:00:00-07:00")), 12);
        QCOMPARE(stepIndex(times, D("2026-10-19T03:00:00-07:00")), -1);
        QCOMPARE(stepIndex(times, D("2026-10-19T07:15:00-07:00")), -1);
        QCOMPARE(stepIndex({}, D("2026-10-19T07:15:00-07:00")), -1);
    }
    void lookingAt()
    {
        const QDateTime now = D("2026-10-19T10:25:30-07:00");
        DayWindow today, tomorrow;
        tomorrow.tomorrow = true;
        const QString dot = QStringLiteral(" · ");
        QCOMPARE(lookingAtCopy(D("2026-10-19T10:25:00-07:00"), now, today), QStringLiteral("Now") + dot + QStringLiteral("10:25 AM"));
        QCOMPARE(lookingAtCopy(D("2026-10-19T13:00:00-07:00"), now, today), QStringLiteral("1:00 PM") + dot + QStringLiteral("in 2 h 34 m"));
        QCOMPARE(lookingAtCopy(D("2026-10-19T09:00:00-07:00"), now, today), QStringLiteral("9:00 AM") + dot + QStringLiteral("1 h 25 m ago"));
        QCOMPARE(lookingAtCopy(D("2026-10-20T13:00:00-07:00"), now, tomorrow), QStringLiteral("Tomorrow 1:00 PM") + dot + QStringLiteral("in 26 h 34 m"));
        QCOMPARE(lookingAtCopy(D("2026-10-19T10:50:30-07:00"), now, today), QStringLiteral("10:50 AM") + dot + QStringLiteral("in 25 min"));
    }
    void dstDays()
    {
        // Fall back (2026-11-01) and spring forward (2027-03-14), Seattle. Start is dawn - 4 h floored:
        // after the fall back on 11-01, before the spring forward on 03-14.
        const struct { const char* now; QDate day; const char *dawn, *dusk, *start, *end; } cases[] = {
            {"2026-11-01T12:00:00-08:00", QDate(2026, 11, 1), "6:21 AM", "5:23 PM", "2:15 AM", "9:30 PM"},
            {"2027-03-14T12:00:00-07:00", QDate(2027, 3, 14), "6:53 AM", "7:43 PM", "1:45 AM", "11:45 PM"},
        };
        for (const auto& c : cases) {
            const DayWindow w = dayWindow(D(c.now), kSeattle);
            QVERIFY(!w.tomorrow);
            QCOMPARE(w.dawn.toLocalTime().date(), c.day);
            QCOMPARE(w.dusk.toLocalTime().date(), c.day);
            QCOMPARE(w.start.toLocalTime().date(), c.day);
            QVERIFY(ms(w.end) > ms(w.start));
            QCOMPARE(hm(w.dawn), QLatin1String(c.dawn));
            QCOMPARE(hm(w.dusk), QLatin1String(c.dusk));
            QCOMPARE(hm(w.start), QLatin1String(c.start));
            QCOMPARE(hm(w.end), QLatin1String(c.end));
            // Tomorrow's window from the evening after the end is on the next local date.
            const DayWindow next = dayWindow(w.end, kSeattle);
            QVERIFY(next.tomorrow);
            QCOMPARE(next.start.toLocalTime().date(), c.day.addDays(1));
            QVERIFY(ms(next.end) > ms(next.start));
        }
    }
    // Where the sun never reaches civil twilight (polar night, midnight sun), dawn and dusk fall back
    // to local 6:00 AM and 6:00 PM.
    void polarFallback()
    {
        const LatLon svalbard{78.2, 15.6};
        for (const char* now : {"2026-12-21T12:00:00-08:00", "2026-06-21T12:00:00-07:00"}) {
            const DayWindow w = dayWindow(D(now), svalbard);
            QVERIFY(!w.tomorrow);
            QCOMPARE(w.dawn.toLocalTime().date(), D(now).toLocalTime().date());
            QCOMPARE(hm(w.dawn), QStringLiteral("6:00 AM"));
            QCOMPARE(hm(w.dusk), QStringLiteral("6:00 PM"));
            QCOMPARE(hm(w.start), QStringLiteral("2:00 AM"));
            QCOMPARE(hm(w.end), QStringLiteral("10:00 PM"));
        }
    }
};

QTEST_APPLESS_MAIN(TstCallDay)
#include "tst_callday.moc"
