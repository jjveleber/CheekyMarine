#include "core/Catches.h"
#include "core/Store.h"
#include "core/SyncCore.h"
#include "core/SyncStore.h"
#include "core/Tracks.h"
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QtTest>

namespace {
const QString kBoat = QStringLiteral("boat-1");
const QString kPhone = QStringLiteral("phone-1");

Catch mk(const QString& id, const QString& dev, qint64 updated)
{
    Catch c;
    c.id = id;
    c.time = QStringLiteral("2026-12-01T10:00:00.000Z");
    c.lat = 47.9;
    c.lon = -122.3;
    c.deviceId = dev;
    c.updatedAt = updated;
    return c;
}

struct Rig {
    QTemporaryDir tmp;
    std::unique_ptr<Store> db;
    std::unique_ptr<CatchStore> catches;
    std::unique_ptr<SyncStore> sync;
    std::unique_ptr<TrackStore> tracks;
    Rig()
    {
        db = std::move(*Store::open(tmp.path()));
        catches = std::make_unique<CatchStore>(*db);
        sync = std::make_unique<SyncStore>(*db);
        tracks = std::make_unique<TrackStore>(*db);
    }
};

QList<TrackPoint> pts(double from, int n)
{
    QList<TrackPoint> out;
    for (int i = 0; i < n; ++i) {
        TrackPoint p;
        p.t = from + i;
        p.lat = 47.0;
        p.lon = -122.0;
        out.append(p);
    }
    return out;
}
} // namespace

class TstSyncStore : public QObject {
    Q_OBJECT
private slots:
    void values()
    {
        Rig r;
        QCOMPARE(r.sync->value("uid"), QString());
        QVERIFY(r.sync->setValue("uid", "abc"));
        QVERIFY(r.sync->setValue("uid", "def"));
        QCOMPARE(r.sync->value("uid"), QStringLiteral("def"));
    }
    void pendingAndMark()
    {
        Rig r;
        QVERIFY(r.catches->save(mk("a", kBoat, 100)));
        QCOMPARE(r.sync->pendingCatches().size(), 1);
        QVERIFY(r.sync->markCatchSynced("a", 100));
        QVERIFY(r.sync->pendingCatches().isEmpty());
        QVERIFY(r.catches->save(mk("a", kBoat, 200)));
        QCOMPARE(r.sync->pendingCatches().size(), 1);
        QVERIFY(!r.sync->markCatchSynced("a", 100));
        QCOMPARE(r.sync->pendingCatches().size(), 1);
        QVERIFY(r.sync->markCatchSynced("a", 200));
        QVERIFY(r.sync->pendingCatches().isEmpty());
    }
    void markUnsentMakesPending()
    {
        Rig r;
        QVERIFY(r.catches->save(mk("a", kBoat, 100)));
        QVERIFY(r.sync->markCatchSynced("a", 100));
        QVERIFY(r.sync->markCatchUnsent("a"));
        QCOMPARE(r.sync->pendingCatches().size(), 1);
        QVERIFY(!r.sync->markCatchUnsent("nope")); // unknown id
    }
    void pendingIncludesTombstones()
    {
        Rig r;
        Catch c = mk("a", kBoat, 100);
        QVERIFY(r.catches->save(c));
        QVERIFY(r.sync->markCatchSynced("a", 100));
        c.updatedAt = 200;
        c.deleted = true;
        QVERIFY(r.catches->save(c));
        const QList<Catch> p = r.sync->pendingCatches();
        QCOMPARE(p.size(), 1);
        QVERIFY(p[0].deleted);
    }
    void remoteInsertIsSynced()
    {
        Rig r;
        QVERIFY(r.sync->applyRemoteCatch(mk("p", kPhone, 50)));
        QCOMPARE(r.catches->get("p")->updatedAt, qint64(50));
        QVERIFY(r.sync->pendingCatches().isEmpty());
    }
    void remoteTombstoneOverLive()
    {
        Rig r;
        QVERIFY(r.catches->save(mk("a", kBoat, 100)));
        Catch t = mk("a", kBoat, 300);
        t.deleted = true;
        QVERIFY(r.sync->applyRemoteCatch(t));
        QVERIFY(r.catches->get("a")->deleted);
        QVERIFY(r.sync->pendingCatches().isEmpty());
    }
    void remoteLiveOverTombstoneRefused()
    {
        Rig r;
        Catch t = mk("a", kBoat, 100);
        t.deleted = true;
        QVERIFY(r.catches->save(t));
        QVERIFY(!r.sync->applyRemoteCatch(mk("a", kBoat, 500)));
        QVERIFY(r.catches->get("a")->deleted);
    }
    void remoteLiveOverLive()
    {
        Rig r;
        QVERIFY(r.catches->save(mk("a", kBoat, 100)));
        Catch n = mk("a", kBoat, 300);
        n.species = "Coho";
        QVERIFY(r.sync->applyRemoteCatch(n));
        QCOMPARE(r.catches->get("a")->species, QStringLiteral("Coho"));
        QVERIFY(r.sync->pendingCatches().isEmpty());
    }
    void deleteCatchesNotFrom()
    {
        Rig r;
        QVERIFY(r.catches->save(mk("a", kBoat, 100)));
        QVERIFY(r.catches->save(mk("p", kPhone, 100)));
        Catch t = mk("q", kPhone, 100);
        t.deleted = true;
        QVERIFY(r.catches->save(t));
        QVERIFY(r.sync->deleteCatchesNotFrom(kBoat));
        QVERIFY(r.catches->get("a").has_value());
        QVERIFY(!r.catches->get("p").has_value());
        QVERIFY(!r.catches->get("q").has_value());
    }
    void markAllUnsent()
    {
        Rig r;
        QVERIFY(r.catches->save(mk("a", kBoat, 100)));
        QVERIFY(r.sync->markCatchSynced("a", 100));
        const qint64 id = r.tracks->create(1000);
        QVERIFY(r.tracks->append(id, pts(1000, 3)));
        QVERIFY(r.sync->setUploadedTo(id, 1002));
        QVERIFY(r.sync->markAllUnsent());
        QCOMPARE(r.sync->pendingCatches().size(), 1);
        QVERIFY(!r.sync->uploadedTo(id).has_value());
    }
    void pendingCountCounts()
    {
        Rig r;
        QCOMPARE(r.sync->pendingCount(), 0);
        QVERIFY(r.catches->save(mk("a", kBoat, 100)));
        QCOMPARE(r.sync->pendingCount(), 1);
        const qint64 id = r.tracks->create(1000);
        QVERIFY(r.tracks->append(id, pts(1000, 5)));
        QCOMPARE(r.sync->pendingCount(), 6);
        QVERIFY(r.sync->setUploadedTo(id, 1002));
        QCOMPARE(r.sync->pendingCount(), 3); // catch + points at 1003, 1004
        QVERIFY(r.sync->markCatchSynced("a", 100));
        QCOMPARE(r.sync->pendingCount(), 2);
    }
    void pendingCountIgnoresFractionalUploadedSecond()
    {
        Rig r;
        const qint64 id = r.tracks->create(1000);
        TrackPoint a, b;
        a.t = 1000.4;
        b.t = 1001.4;
        a.lat = b.lat = 47.0;
        a.lon = b.lon = -122.0;
        QVERIFY(r.tracks->append(id, {a, b}));
        QCOMPARE(r.sync->pendingCount(), 2);
        QVERIFY(r.sync->setUploadedTo(id, 1001)); // a whole second: the chunk end
        QCOMPARE(r.sync->pendingCount(), 0);
    }
    void pendingCountIgnoresPointsBeforeClear()
    {
        Rig r;
        const qint64 id = r.tracks->create(1000);
        QVERIFY(r.tracks->append(id, pts(1000, 3))); // 1000 to 1002, never uploaded
        QCOMPARE(r.sync->pendingCount(), 3);
        QVERIFY(r.sync->setValue("clearedBefore", "1002000")); // ms
        QCOMPARE(r.sync->pendingCount(), 0);
        QVERIFY(r.sync->setValue("clearedBefore", "1001000"));
        QCOMPARE(r.sync->pendingCount(), 1); // only the point at 1002
    }
    void pendingCountIncludesEditedPhoneCatch()
    {
        Rig r;
        QVERIFY(r.sync->applyRemoteCatch(mk("p", kPhone, 50)));
        QCOMPARE(r.sync->pendingCount(), 0);
        Catch e = mk("p", kPhone, 90);
        QVERIFY(r.catches->save(e));
        QCOMPARE(r.sync->pendingCatches().size(), 1);
        QCOMPARE(r.sync->pendingCount(), 1);
    }
    void tracksAndPoints()
    {
        Rig r;
        const qint64 a = r.tracks->create(1000), b = r.tracks->create(500);
        QVERIFY(r.tracks->append(a, pts(1000, 3)));
        QVERIFY(r.tracks->append(b, pts(500, 2)));
        const QList<TrackInfo> t = r.sync->tracksOldestFirst();
        QCOMPARE(t.size(), 2);
        QCOMPARE(t[0].id, b);
        QCOMPARE(t[1].id, a);
        QVERIFY(!r.sync->uploadedTo(a).has_value());
        QVERIFY(r.sync->setUploadedTo(a, 1001.5));
        QCOMPARE(*r.sync->uploadedTo(a), 1001.5);
    }
    void pointsAfterAscending()
    {
        Rig r;
        const qint64 id = r.tracks->create(1000);
        QList<TrackPoint> shuffled = pts(1000, 6);
        std::swap(shuffled[0], shuffled[5]);
        std::swap(shuffled[1], shuffled[3]);
        QVERIFY(r.tracks->append(id, shuffled));
        const QList<TrackPoint> got = r.sync->pointsAfter(id, 1001);
        QCOMPARE(got.size(), 4);
        for (qsizetype i = 0; i < got.size(); ++i)
            QCOMPARE(got[i].t, 1002.0 + i);
        QCOMPARE(r.sync->pointsAfter(id, -1).size(), 6);
    }
    void remoteCapKeepsNewest()
    {
        Rig r;
        QList<RemotePoint> in;
        for (int i = 0; i < 10005; ++i) in.append({kPhone, 1000 + i, 47.0, -122.0});
        QVERIFY(r.sync->addRemotePoints(in));
        const QList<RemotePoint> got = r.sync->remotePoints();
        QCOMPARE(got.size(), 10000);
        QCOMPARE(got.first().t, qint64(1005));
        QCOMPARE(got.last().t, qint64(11004));
    }
    void remoteDuplicatesReplaced()
    {
        Rig r;
        QVERIFY(r.sync->addRemotePoints({{kPhone, 10, 1.0, 2.0}}));
        QVERIFY(r.sync->addRemotePoints({{kPhone, 10, 3.0, 4.0}}));
        const QList<RemotePoint> got = r.sync->remotePoints();
        QCOMPARE(got.size(), 1);
        QCOMPARE(got[0].lat, 3.0);
    }
    void dropRemoteUpTo()
    {
        Rig r;
        QVERIFY(r.sync->addRemotePoints({{kPhone, 10, 1, 1}, {kPhone, 20, 1, 1}, {"p2", 30, 1, 1}}));
        QVERIFY(r.sync->dropRemoteUpTo(20));
        const QList<RemotePoint> got = r.sync->remotePoints();
        QCOMPARE(got.size(), 1);
        QCOMPARE(got[0].t, qint64(30));
        QVERIFY(r.sync->clearRemote());
        QVERIFY(r.sync->remotePoints().isEmpty());
    }
    void accountSwitchDropsPhotoKeys()
    {
        Rig r;
        r.sync->setValue("photoMiss:c1:v1", "123");
        r.sync->setValue("photoTries:c1:v1", "5");
        r.sync->setValue("uid", "keep");
        QVERIFY(r.sync->clearPhotoOfOwn(kBoat));
        QCOMPARE(r.sync->value("photoMiss:c1:v1"), QString());
        QCOMPARE(r.sync->value("photoTries:c1:v1"), QString());
        QCOMPARE(r.sync->value("uid"), QStringLiteral("keep"));
    }
};

QTEST_GUILESS_MAIN(TstSyncStore)
#include "tst_syncstore.moc"
