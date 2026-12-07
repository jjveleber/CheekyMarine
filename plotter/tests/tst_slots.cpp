#include <QDateTime>
#include "core/Settings.h"
#include "core/Slots.h"
#include "core/Store.h"
#include "core/Units.h"
#include "core/VesselModel.h"
#include <QJsonDocument>
#include <QTemporaryDir>
#include <QtTest>

namespace {
QJsonArray parse(const char* json) { return QJsonDocument::fromJson(json).array(); }

// A Store, Settings and VesselModel in a temporary directory.
struct Env {
    QTemporaryDir dir;
    std::unique_ptr<Store> store;
    std::unique_ptr<Settings> settings;
    VesselModel vessel;
    Env() {
        auto s = Store::open(dir.path());
        if (s) store = std::move(*s);
        if (store) settings = std::make_unique<Settings>(*store);
    }
};
} // namespace

class TstSlots : public QObject {
    Q_OBJECT
private slots:
    void defaults() {
        const QList<SlotConfig> want{
            {SlotId::TL, true, Field::Depth, SlotSize::Large},
            {SlotId::TR, true, Field::Sog, SlotSize::Large},
            {SlotId::BL, false, Field::Cog, SlotSize::Medium},
            {SlotId::BR, false, Field::WaterTemp, SlotSize::Medium},
            {SlotId::Top, false, Field::Time, SlotSize::Small},
            {SlotId::Bottom, false, Field::Position, SlotSize::Small},
            {SlotId::Left, false, Field::Stw, SlotSize::Medium},
            {SlotId::Right, false, Field::Heading, SlotSize::Medium},
        };
        QCOMPARE(defaultSlots(), want);
    }

    void unknownFieldTakesTheSlotDefault() {
        const QList<SlotConfig> got = slotsFromJson(parse(R"([{"id":"TL","on":true,"field":"warp","size":"large"}])"));
        QCOMPARE(got.size(), 8);
        QCOMPARE(got.at(0), (SlotConfig{SlotId::TL, true, Field::Depth, SlotSize::Large}));
        QCOMPARE(got.mid(1), defaultSlots().mid(1));
    }

    void missingAndUnknownEntries() {
        QCOMPARE(slotsFromJson(QJsonArray()), defaultSlots());
        // Unknown id, non-object entries: ignored. A partial entry keeps what it has.
        const QList<SlotConfig> got = slotsFromJson(parse(
            R"([{"id":"XX","on":true}, 5, "TL", {"id":"BL","on":true}, {"id":"BL","on":false},
                {"id":"Right","on":"yes","field":"rpm","size":"huge"}])"));
        QList<SlotConfig> want = defaultSlots();
        want[2].on = true;            // first BL wins
        want[7].field = Field::Rpm;   // on and size unknown: defaults
        QCOMPARE(got, want);
    }

    void pxPerMmOfThePanels() {
        QVERIFY(std::abs(pxPerMm(1024, 600, 10.1) - 4.626) <= 0.001);
        QVERIFY(std::abs(pxPerMm(1280, 800, 10.1) - 5.884) <= 0.001);
        QVERIFY(std::abs(pxPerMm(1280, 800, 7.0) - 8.490) <= 0.001);
    }

    void fieldLabelsAndChoices() {
        QCOMPARE(fieldLabel(Field::Depth), QStringLiteral("Depth"));
        QCOMPARE(fieldLabel(Field::WaterTemp), QStringLiteral("Water temp"));
        const QVariantList c = fieldChoices();
        QCOMPARE(c.size(), 12);
        QCOMPARE(c.at(1).toMap().value("name").toString(), QStringLiteral("sog"));
        QCOMPARE(c.at(1).toMap().value("label").toString(), QStringLiteral("SOG"));
    }

    void cellChoicesExcludeCall() {
        const QStringList call{"area", "call", "bspd"};
        QStringList cells, all;
        for (const QVariant& v : fieldChoices(false)) cells << v.toMap().value("name").toString();
        for (const QVariant& v : fieldChoices()) all << v.toMap().value("name").toString();
        QCOMPARE(cells.size(), 9);
        for (const QString& n : call) {
            QVERIFY(!cells.contains(n));
            QVERIFY(all.contains(n));
        }
    }

    // The formatted and unit texts the slot and cell models show follow the vessel and the unit settings.
    void fieldRoleTextFollowsVesselAndUnits() {
        Env e;
        QVERIFY(e.settings);
        QCOMPARE(fieldRoleText(Field::Depth, FieldText::Value, e.vessel, *e.settings), QStringLiteral("--"));
        QCOMPARE(fieldRoleText(Field::Depth, FieldText::Unit, e.vessel, *e.settings), QStringLiteral("ft"));
        VesselState s;
        s.depthM = 12 * 0.3048;
        s.sogMs = 5.2 * 1852.0 / 3600.0;
        e.vessel.setLive(true);
        e.vessel.setState(s);
        QCOMPARE(fieldRoleText(Field::Depth, FieldText::Value, e.vessel, *e.settings), QStringLiteral("12"));
        QCOMPARE(fieldRoleText(Field::Sog, FieldText::Value, e.vessel, *e.settings), QStringLiteral("5.2"));
        QCOMPARE(fieldRoleText(Field::Sog, FieldText::Unit, e.vessel, *e.settings), QStringLiteral("kn"));
        e.settings->setDepthUnit("m");
        QCOMPARE(fieldRoleText(Field::Depth, FieldText::Value, e.vessel, *e.settings), QStringLiteral("3.7"));
        QCOMPARE(fieldRoleText(Field::Depth, FieldText::Unit, e.vessel, *e.settings), QStringLiteral("m"));
        e.settings->setSpeedUnit("kmh");
        QCOMPARE(fieldRoleText(Field::Sog, FieldText::Unit, e.vessel, *e.settings), QStringLiteral("km/h"));
    }

    void fieldRoleTextValueAndUnit() {
        Env e;
        QVERIFY(e.settings);
        VesselState s;
        s.depthM = 3.0;
        e.vessel.setLive(true);
        e.vessel.setState(s);
        QCOMPARE(fieldRoleText(Field::Depth, FieldText::Value, e.vessel, *e.settings), QStringLiteral("9.8"));
        QCOMPARE(fieldRoleText(Field::Depth, FieldText::Unit, e.vessel, *e.settings), QStringLiteral("ft"));
    }

    // Each unit setting calls the refresh once.
    void unitSettingsCallRefresh_data() {
        QTest::addColumn<QString>("setting");
        for (const char* s : {"depthUnit", "speedUnit", "tempUnit", "applyDepthOffset"}) QTest::newRow(s) << QString(s);
    }
    void unitSettingsCallRefresh() {
        QFETCH(QString, setting);
        Env e;
        QVERIFY(e.settings);
        QObject context;
        int calls = 0;
        onUnitSettingsChanged(*e.settings, &context, [&calls] { ++calls; });
        if (setting == "depthUnit") e.settings->setDepthUnit("m");
        if (setting == "speedUnit") e.settings->setSpeedUnit("kmh");
        if (setting == "tempUnit") e.settings->setTempUnit("C");
        if (setting == "applyDepthOffset") e.settings->setApplyDepthOffset(false);
        QCOMPARE(calls, 1);
    }

    // Each value below is the widest its field's formatter text gets under the default units (the
    // sample counts characters: digits share one advance width in the digit font).
    void widestSamples() {
        VesselState s;
        // 12:59:59 PM local: the widest 12-hour reading, whatever the time zone.
        s.t = QDateTime(QDate(2026, 1, 1), QTime(12, 59, 59)).toSecsSinceEpoch();
        s.gnssTime = s.t;
        s.depthM = 9999 * 0.3048;
        s.sogMs = 99.9 * 1852.0 / 3600.0;
        s.stwMs = s.sogMs;
        s.cogRad = 359.0 * 3.14159265358979 / 180.0;
        s.hdgRad = s.cogRad;
        s.waterTempK = 373.15; // 212.0 F, boiling
        s.lat = 47.98;
        s.lon = -122.23;
        s.rpm = 9999;
        for (Field f : {Field::Depth, Field::Sog, Field::Stw, Field::Cog, Field::Heading, Field::WaterTemp,
                        Field::Position, Field::Time, Field::Rpm}) {
            const QString sample = widestSample(f);
            QVERIFY2(!sample.isEmpty(), qPrintable(fieldName(f)));
            const QStringList want = sample.split('\n');
            const QStringList got = formatValue(f, s, UnitPrefs{}).split('\n');
            // As wide as the formatter's widest text, not wider: the size clamp keeps room for the
            // sample, so a wider one stops a slot's resize early (#67).
            QVERIFY2(got.size() == want.size(), qPrintable(fieldName(f)));
            for (int i = 0; i < got.size(); ++i)
                QVERIFY2(got.at(i).size() == want.at(i).size(),
                         qPrintable(fieldName(f) + ": " + got.at(i) + " vs " + want.at(i)));
        }
        // The most negative depth, the offset at its floor in PGN 128267 under a zero sounding, is no
        // wider than the sample either.
        VesselState neg;
        neg.depthM = 0.0;
        neg.depthOffsetM = -32.767;
        const QString n = formatValue(Field::Depth, neg, UnitPrefs{});
        QVERIFY2(n.size() <= widestSample(Field::Depth).size(), qPrintable(n));
    }
};

QTEST_GUILESS_MAIN(TstSlots)
#include "tst_slots.moc"
