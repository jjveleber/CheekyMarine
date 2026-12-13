#include "core/CallDay.h"
#include "core/CallModel.h"
#include "core/CallStore.h"
#include "core/Catches.h"
#include "core/FishingCall.h"
#include "core/PhotoFiles.h"
#include "core/Settings.h"
#include "core/Store.h"
#include "core/VesselModel.h"
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QtTest>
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
QDateTime pdt(int month, int day, int h, int m, int s = 0)
{
    return QDateTime(QDate(2026, month, day), QTime(h, m, s), QTimeZone::fromSecondsAheadOfUtc(-7 * 3600));
}

const QString kEast = QStringLiteral("47.7455_122.4396");    // east flank, no fish steps

// A store, settings, vessel and clock around one FishingCall.
struct Rig {
    QTemporaryDir tmp;
    std::unique_ptr<Store> db;
    std::unique_ptr<Settings> settings;
    std::unique_ptr<CallStore> store;
    VesselModel vessel;
    QDateTime now = pdt(10, 25, 16, 7);
    std::unique_ptr<FishingCall> call;
    std::unique_ptr<CatchStore> cstore;
    std::unique_ptr<CatchLog> log;

    explicit Rig(const QByteArray& state = readFixture("state.json"), const QByteArray& areas = readFixture("areas.json"))
    {
        db = std::move(*Store::open(tmp.path()));
        settings = std::make_unique<Settings>(*db);
        store = std::make_unique<CallStore>(tmp.path() + QStringLiteral("/call"));
        if (!state.isEmpty()) store->saveState(state, QString());
        if (!areas.isEmpty()) store->saveAreas(areas, QString());
        call = std::make_unique<FishingCall>(*store, vessel, *settings, [this] { return now; });
        cstore = std::make_unique<CatchStore>(*db);
        remake();
    }
    void remake()
    {
        log = std::make_unique<CatchLog>(*cstore, *settings, vessel, call.get(), [this] { return now; });
    }
    void at(double lat, double lon)
    {
        VesselState s;
        s.lat = lat;
        s.lon = lon;
        vessel.setLive(true);
        vessel.setState(s);
    }
    QVariant sql(const QString& id, const QString& col) const
    {
        QSqlQuery q(db->db());
        q.prepare("SELECT " + col + " FROM catches WHERE id = ?");
        q.addBindValue(id);
        q.exec();
        return q.next() ? q.value(0) : QVariant(QStringLiteral("<no row>"));
    }
    int rows() const
    {
        QSqlQuery q(db->db());
        q.exec("SELECT COUNT(*) FROM catches");
        return q.next() ? q.value(0).toInt() : -1;
    }
    CallState state() const { return *parseCallState(*store->state()); }
    CallArea area(const QString& id) const
    {
        const QList<CallArea> all = *parseCallAreas(*store->areas());
        for (const CallArea& a : all)
            if (a.id == id) return a;
        return {};
    }
};

}
const QRegularExpression kUuid(QStringLiteral("^[0-9a-f]{8}-[0-9a-f]{4}-4[0-9a-f]{3}-[89ab][0-9a-f]{3}-[0-9a-f]{12}$"));

class TstCatches : public QObject {
    Q_OBJECT
private slots:
    void logCatchHoldsBeforeEdited()
    {
        Rig r;
        const CallArea c = r.area(kEast);
        r.at(c.centroid.lat, c.centroid.lon);
        QList<bool> held;
        connect(r.log.get(), &CatchLog::edited, this, [&] { held.append(r.log->sheetOpen()); });
        QSignalSpy created(r.log.get(), &CatchLog::created);
        const QString id = r.log->logCatch();
        QCOMPARE(held, QList<bool>{true});
        QCOMPARE(created.count(), 1);
        QCOMPARE(created.at(0).at(0).toString(), id);
    }
    void failedLogCatchNoHold()
    {
        Rig r;
        QSignalSpy hold(r.log.get(), &CatchLog::sheetOpenChanged);
        QSignalSpy created(r.log.get(), &CatchLog::created);
        QCOMPARE(r.log->logCatch(), QString());
        QVERIFY(!r.log->sheetOpen());
        QCOMPARE(hold.count(), 0);
        QCOMPARE(created.count(), 0);
    }
    void setSheetOpenEmitsOnChange()
    {
        Rig r;
        QSignalSpy hold(r.log.get(), &CatchLog::sheetOpenChanged);
        r.log->setSheetOpen(false);
        r.log->setSheetOpen(true);
        r.log->setSheetOpen(true);
        r.log->setSheetOpen(false);
        QCOMPARE(hold.count(), 2);
    }
    void logNeedsPosition()
    {
        Rig r;
        QSignalSpy spy(r.log.get(), &CatchLog::catchesChanged);
        QCOMPARE(r.log->logCatch(), QString());
        QVERIFY(r.log->live().isEmpty());
        QCOMPARE(spy.count(), 0);
        QCOMPARE(r.rows(), 0);
    }
    void logWritesRecord()
    {
        Rig r;
        const CallArea c = r.area(kEast);
        r.at(c.centroid.lat, c.centroid.lon);
        QSignalSpy spy(r.log.get(), &CatchLog::catchesChanged);
        const QString id = r.log->logCatch();
        QVERIFY(kUuid.match(id).hasMatch());
        const auto g = r.cstore->get(id);
        QVERIFY(g);
        QCOMPARE(g->time, QStringLiteral("2026-10-25T23:07:00.000Z"));
        QCOMPARE(g->lat, c.centroid.lat);
        QCOMPARE(g->lon, c.centroid.lon);
        QVERIFY(!g->accuracy);
        QCOMPARE(g->species, QString());
        QCOMPARE(g->outcome, QString());
        QVERIFY(!g->hasPhoto);
        QCOMPARE(g->deviceId, r.settings->deviceId());
        QVERIFY(kUuid.match(g->deviceId).hasMatch());
        QCOMPARE(g->updatedAt, r.now.toMSecsSinceEpoch());
        QCOMPARE(g->model, r.call->modelStamp(c.centroid.lat, c.centroid.lon, r.now));
        QVERIFY(!g->model.isEmpty());
        QVERIFY(!g->deleted);
        for (const char* col : {"accuracy", "species", "outcome", "photo_version", "photo_removed"})
            QVERIFY2(r.sql(id, col).isNull(), col);
        QCOMPARE(spy.count(), 1);
    }
    void logCommittedOnReturn()
    {
        Rig r;
        r.at(47.7455, -122.4396);
        QVERIFY(!r.log->logCatch().isEmpty());
        {
            QSqlDatabase d = QSqlDatabase::addDatabase("QSQLITE", "second");
            d.setDatabaseName(r.tmp.path() + "/plotter.db");
            QVERIFY(d.open());
            QSqlQuery q(d);
            QVERIFY(q.exec("SELECT COUNT(*) FROM catches") && q.next());
            QCOMPARE(q.value(0).toInt(), 1);
        }
        QSqlDatabase::removeDatabase("second");
    }
    void noStampOutsideAreas()
    {
        Rig r;
        r.at(47.60, -122.35);
        const QString id = r.log->logCatch();
        QVERIFY(!id.isEmpty());
        QVERIFY(r.sql(id, "model").isNull());
        QCOMPARE(r.log->info(id).value("area").toString(), QString());
    }
    void stickySpecies()
    {
        Rig r;
        r.at(47.7455, -122.4396);
        const QString a = r.log->logCatch();
        QVERIFY(r.log->setSpecies(a, "Coho"));
        QCOMPARE(r.settings->catchSpecies(), QStringLiteral("Coho"));
        const QString b = r.log->logCatch();
        QCOMPARE(r.cstore->get(b)->species, QStringLiteral("Coho"));
        QVERIFY(!r.log->setSpecies(b, ""));
        QCOMPARE(r.cstore->get(b)->species, QStringLiteral("Coho"));
        QCOMPARE(r.settings->catchSpecies(), QStringLiteral("Coho"));
    }
    void badValuesRefused()
    {
        Rig r;
        r.at(47.7455, -122.4396);
        const QString id = r.log->logCatch();
        const auto before = r.cstore->get(id);
        QVERIFY(!r.log->setSpecies(id, "Trout"));
        QVERIFY(!r.log->setOutcome(id, "kept"));
        QVERIFY(!r.log->setSpecies("nope", "Coho"));
        QVERIFY(!r.log->setOutcome("nope", "retained"));
        QCOMPARE(*r.cstore->get(id), *before);
        QCOMPARE(r.settings->catchSpecies(), QString());
    }
    void editBumpsUpdatedAt()
    {
        Rig r;
        r.at(47.7455, -122.4396);
        const QString id = r.log->logCatch();
        r.now = r.now.addSecs(60);
        QVERIFY(r.log->setOutcome(id, "retained"));
        QCOMPARE(r.cstore->get(id)->updatedAt, r.now.toMSecsSinceEpoch());
        r.now = r.now.addSecs(60);
        QVERIFY(r.log->setOutcome(id, ""));
        QVERIFY(r.sql(id, "outcome").isNull());
        const qint64 u = r.cstore->get(id)->updatedAt;
        r.now = r.now.addSecs(60);
        QSignalSpy spy(r.log.get(), &CatchLog::catchesChanged);
        QVERIFY(r.log->setOutcome(id, ""));
        QCOMPARE(r.cstore->get(id)->updatedAt, u);
        QCOMPARE(spy.count(), 0);
    }
    void updatedAtNeverGoesBack()
    {
        Rig r;
        r.at(47.7455, -122.4396);
        const QString id = r.log->logCatch();
        const qint64 prev = r.cstore->get(id)->updatedAt;
        r.now = r.now.addSecs(-600);
        QVERIFY(r.log->setOutcome(id, "released"));
        QCOMPARE(r.cstore->get(id)->updatedAt, prev + 1);
    }
    void deleteIsTombstone()
    {
        Rig r;
        r.at(47.7455, -122.4396);
        const QString id = r.log->logCatch();
        const Catch old = *r.cstore->get(id);
        r.now = r.now.addSecs(60);
        QVERIFY(r.log->remove(id));
        QVERIFY(r.log->live().isEmpty());
        QVERIFY(r.cstore->get(id)->deleted);
        QVERIFY(r.cstore->get(id)->updatedAt > old.updatedAt);
        QVERIFY(r.log->info(id).isEmpty());
        QVERIFY(!r.log->setSpecies(id, "Coho"));
        QVERIFY(!r.cstore->save(old));
        QVERIFY(r.cstore->get(id)->deleted);
    }
    void deviceIdMadeOnce()
    {
        Rig r;
        r.log.reset();
        r.settings->setDeviceId(QString());
        QCOMPARE(r.settings->deviceId(), QString());
        r.remake();
        QVERIFY(!r.settings->deviceId().isEmpty());
        const QString first = r.settings->deviceId();
        QVERIFY(kUuid.match(first).hasMatch());
        r.remake();
        QCOMPARE(r.settings->deviceId(), first);
    }
    void infoPhotoUrl()
    {
        Rig r;
        const CallArea c = r.area(kEast);
        r.at(c.centroid.lat, c.centroid.lon);
        const QString id = r.log->logCatch();
        QCOMPARE(r.log->info(id).value("photo").toString(), QString()); // no photo dir set
        r.log->setPhotoDir(r.tmp.path() + "/photos");
        QCOMPARE(r.log->info(id).value("photo").toString(), QString());
        Catch with = *r.cstore->get(id);
        with.hasPhoto = true;
        with.photoVersion = "v1";
        QVERIFY(r.cstore->save(with));
        r.log->reload();
        QCOMPARE(r.log->info(id).value("photo").toString(), QString()); // version known, file not there yet
        PhotoFiles(r.tmp.path() + "/photos").write(id, "v1", QByteArray("\xFF\xD8", 2));
        QCOMPARE(r.log->info(id).value("photo").toString(), QUrl::fromLocalFile(r.tmp.path() + "/photos/" + id + "/v1.jpg").toString());
        QVERIFY(r.log->info(id).value("photo").toString().startsWith("file://"));
        QVERIFY(r.log->remove(id)); // deleting the catch takes its files
        QVERIFY(!PhotoFiles(r.tmp.path() + "/photos").has(id, "v1"));
    }
    void infoTexts()
    {
        Rig r;
        const CallArea c = r.area(kEast);
        r.at(c.centroid.lat, c.centroid.lon);
        const QString id = r.log->logCatch();
        const QVariantMap m = r.log->info(id);
        QCOMPARE(m.value("title").toString(), QStringLiteral("Catch at 4:07 PM"));
        QCOMPARE(m.value("logged").toString(), QStringLiteral("4:07 PM"));
        VesselState s;
        s.lat = c.centroid.lat;
        s.lon = c.centroid.lon;
        QCOMPARE(m.value("position").toString(), formatValue(Field::Position, s, {}).replace('\n', ", "));
        QCOMPARE(m.value("area").toString(), c.name + ": Nothing yet");
        QCOMPARE(m.value("id").toString(), id);

        r.now = pdt(10, 25, 23, 58);
        const QString late = r.log->logCatch();
        r.now = pdt(10, 26, 0, 10);
        QCOMPARE(r.log->info(late).value("title").toString(), QStringLiteral("Catch at Oct 25, 11:58 PM"));
        // Another year: the year too.
        r.now = QDateTime(QDate(2027, 1, 2), QTime(9, 0), QTimeZone::fromSecondsAheadOfUtc(-8 * 3600));
        QCOMPARE(r.log->info(late).value("title").toString(), QStringLiteral("Catch at Oct 25, 2026, 11:58 PM"));
    }
    void infoUnknownArea()
    {
        Rig r;
        Catch c;
        c.id = "11111111-1111-4111-8111-111111111111";
        c.time = "2026-10-25T23:07:00.000Z";
        c.lat = 47.6;
        c.lon = -122.3;
        c.deviceId = r.settings->deviceId();
        c.updatedAt = 1;
        c.model = QJsonObject{{"areaId", "99.0000_123.0000"}, {"score", 1}, {"state", "fish"},
                              {"modelTime", "2026-10-25T16:00:00-07:00"}};
        QVERIFY(r.cstore->save(c));
        r.remake();
        QCOMPARE(r.log->info(c.id).value("area").toString(), QStringLiteral("99.0000_123.0000: Fish now"));
    }
    void geoJsonPoints()
    {
        Rig r;
        r.at(47.7455, -122.4396);
        const QString a = r.log->logCatch();
        r.at(47.60, -122.35);
        r.now = r.now.addSecs(60);
        const QString b = r.log->logCatch();
        const QJsonObject g = catchesGeoJson(r.log->live());
        const QJsonArray f = g.value("features").toArray();
        QCOMPARE(f.size(), 2);
        QCOMPARE(f[0]["geometry"]["type"].toString(), QStringLiteral("Point"));
        QCOMPARE(f[0]["geometry"]["coordinates"][0].toDouble(), -122.4396);
        QCOMPARE(f[0]["geometry"]["coordinates"][1].toDouble(), 47.7455);
        QCOMPARE(f[0]["properties"]["id"].toString(), a);
        QCOMPARE(f[1]["properties"]["id"].toString(), b);
    }
    void newestId()
    {
        Rig r;
        QCOMPARE(r.log->newestId(), QString());
        r.at(47.7455, -122.4396);
        r.log->logCatch();
        r.now = r.now.addSecs(60);
        const QString b = r.log->logCatch();
        QCOMPARE(r.log->newestId(), b);
    }
    void editedOnlyOnUserEdits()
    {
        Rig r;
        r.at(47.7455, -122.4396);
        QSignalSpy edited(r.log.get(), &CatchLog::edited);
        QSignalSpy changed(r.log.get(), &CatchLog::catchesChanged);
        const QString id = r.log->logCatch();
        QCOMPARE(edited.count(), 1);
        r.now = r.now.addSecs(1);
        QVERIFY(r.log->setSpecies(id, "Coho"));
        QCOMPARE(edited.count(), 2);
        r.now = r.now.addSecs(1);
        QVERIFY(r.log->setOutcome(id, "released"));
        QCOMPARE(edited.count(), 3);
        // A write behind the log's back, then reload: catchesChanged yes, edited no.
        Catch c = *r.cstore->get(id);
        c.species = "Chum";
        c.updatedAt += 10;
        QVERIFY(r.cstore->save(c));
        edited.clear();
        changed.clear();
        r.log->reload();
        QCOMPARE(changed.count(), 1);
        QCOMPARE(edited.count(), 0);
        QCOMPARE(r.log->live().first().species, QStringLiteral("Chum"));
        r.now = r.now.addSecs(1);
        QVERIFY(r.log->remove(id));
        QCOMPARE(edited.count(), 1);
    }
};

QTEST_GUILESS_MAIN(TstCatches)
#include "tst_catches.moc"
