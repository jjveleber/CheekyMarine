#include "core/SyncCore.h"
#include <QtTest>

namespace {
Catch cat(qint64 updatedAt, bool deleted = false)
{
    Catch c;
    c.updatedAt = updatedAt;
    c.deleted = deleted;
    return c;
}
QList<TrackPoint> pts(int n, double t0 = 1000.0)
{
    QList<TrackPoint> out;
    for (int i = 0; i < n; ++i) {
        TrackPoint p;
        p.t = t0 + i;
        p.lat = 47.0 + i * 0.0001;
        p.lon = -122.0;
        out.append(p);
    }
    return out;
}
RemotePoint rp(const QString& dev, qint64 t)
{
    RemotePoint p;
    p.deviceId = dev;
    p.t = t;
    p.lat = 47.0 + t * 1e-6;
    p.lon = -122.0;
    return p;
}
}

class TstSyncCore : public QObject {
    Q_OBJECT
private slots:
    // Cases ported from wa-creel sync-core.test.js, describe("resolveCatch") (lines 41-49).
    void resolveTable_data()
    {
        QTest::addColumn<qint64>("lu");
        QTest::addColumn<bool>("ld");
        QTest::addColumn<qint64>("ru");
        QTest::addColumn<bool>("rd");
        QTest::addColumn<int>("want");
        const int L = int(Winner::Local), R = int(Winner::Remote), S = int(Winner::Same);
        QTest::newRow("local newer") << 2LL << false << 1LL << false << L;          // sync-core.test.js:41
        QTest::newRow("remote newer") << 1LL << false << 2LL << false << R;         // sync-core.test.js:42
        QTest::newRow("equal") << 3LL << false << 3LL << false << S;                // sync-core.test.js:43
        QTest::newRow("local deleted beats newer remote") << 1LL << true << 9LL << false << L; // sync-core.test.js:47
        QTest::newRow("remote deleted beats newer local") << 9LL << false << 1LL << true << R; // sync-core.test.js:48
        QTest::newRow("both deleted") << 1LL << true << 9LL << true << S;           // sync-core.test.js:49
    }
    void resolveTable()
    {
        QFETCH(qint64, lu);
        QFETCH(bool, ld);
        QFETCH(qint64, ru);
        QFETCH(bool, rd);
        QFETCH(int, want);
        QCOMPARE(int(resolveCatch(cat(lu, ld), cat(ru, rd))), want);
    }

    void chunksSplitAt1000()
    {
        const auto cs = makeChunks("dev-1", pts(2500, 1000.0), 0);
        QCOMPARE(cs.size(), 3);
        QCOMPARE(cs[0].points.size(), 1000);
        QCOMPARE(cs[1].points.size(), 1000);
        QCOMPARE(cs[2].points.size(), 500);
        QCOMPARE(cs[0].start, 1000);
        QCOMPARE(cs[0].end, 1999);
        QCOMPARE(cs[1].start, 2000);
        QCOMPARE(cs[2].start, 3000);
        QCOMPARE(cs[2].end, 3499);
        QCOMPARE(cs[0].id(), QString("dev-1-1000"));
        QCOMPARE(cs[1].id(), QString("dev-1-2000"));
        QCOMPARE(cs[2].id(), QString("dev-1-3000"));
        for (const auto& c : cs)
            QCOMPARE(c.deviceId, QString("dev-1"));
    }
    void chunksRoundAndFloor()
    {
        TrackPoint p;
        p.t = 100.9;
        p.lat = 47.1234567;
        p.lon = -122.6543249;
        const auto cs = makeChunks("d", {p}, 0);
        QCOMPARE(cs.size(), 1);
        QCOMPARE(cs[0].points.size(), 1);
        QCOMPARE(cs[0].points[0][0], 100.0);
        QCOMPARE(cs[0].points[0][1], 47.12346);
        QCOMPARE(cs[0].points[0][2], -122.65432);
        QCOMPARE(cs[0].start, 100);
    }
    void chunksSkipSameSecond()
    {
        TrackPoint a, b;
        a.t = 100.1;
        b.t = 100.7;
        const auto cs = makeChunks("d", {a, b}, 0);
        QCOMPARE(cs.size(), 1);
        QCOMPARE(cs[0].points.size(), 1);
    }
    void chunksAfter()
    {
        const auto in = pts(10, 1000.0); // 1000..1009
        const auto cs = makeChunks("d", in, 1004);
        QCOMPARE(cs.size(), 1);
        QCOMPARE(cs[0].points.size(), 5);
        QCOMPARE(cs[0].start, 1005);
        QVERIFY(makeChunks("d", in, 1009).isEmpty());
        QVERIFY(makeChunks("d", {}, 0).isEmpty());
        // 1004.9 is whole second 1004: not after 1004
        TrackPoint p;
        p.t = 1004.9;
        QVERIFY(makeChunks("d", {p}, 1004).isEmpty());
    }
    void phoneLinesSplitOnGap()
    {
        auto two = phoneLines({rp("a", 1000), rp("a", 1010), rp("a", 1311), rp("a", 1320)});
        QCOMPARE(two.size(), 2);
        QCOMPARE(two[0].size(), 2);
        QCOMPARE(two[1].size(), 2);
        auto one = phoneLines({rp("a", 1000), rp("a", 1010), rp("a", 1310), rp("a", 1320)});
        QCOMPARE(one.size(), 1);
        QCOMPARE(one[0].size(), 4);
    }
    void phoneLinesSortsByTime()
    {
        auto l = phoneLines({rp("a", 1020), rp("a", 1000), rp("a", 1010)});
        QCOMPARE(l.size(), 1);
        QCOMPARE(l[0].size(), 3);
        QVERIFY(l[0][0].lat < l[0][1].lat && l[0][1].lat < l[0][2].lat);
    }
    void phoneLinesPerDevice()
    {
        auto l = phoneLines({rp("a", 1000), rp("b", 1001), rp("a", 1002), rp("b", 1003)});
        QCOMPARE(l.size(), 2);
        QCOMPARE(l[0].size(), 2);
        QCOMPARE(l[1].size(), 2);
    }
    void phoneLinesDropsSinglePoint()
    {
        // wa-creel segments(): a segment of one point is not a line
        QVERIFY(phoneLines({rp("a", 1000)}).isEmpty());
        QCOMPARE(phoneLines({rp("a", 1000), rp("a", 1001), rp("a", 5000)}).size(), 1);
    }
};

QTEST_GUILESS_MAIN(TstSyncCore)
#include "tst_synccore.moc"
