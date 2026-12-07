#include "core/Settings.h"
#include "core/Store.h"
#include <QSignalSpy>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QtTest>

namespace {
void rawSql(Store& s, const QString& sql) {
    QSqlQuery q(s.db());
    QVERIFY2(q.exec(sql), qPrintable(sql));
}
QString rawValue(Store& s, const QString& key) {
    QSqlQuery q(s.db());
    q.prepare("SELECT value FROM settings WHERE key=?");
    q.addBindValue(key);
    return q.exec() && q.next() ? q.value(0).toString() : QString();
}
} // namespace

class TstSettings : public QObject {
    Q_OBJECT
private slots:
    void defaultsWhenEmpty() {
        QTemporaryDir t;
        auto st = Store::open(t.path());
        QVERIFY(st.has_value());
        Settings s(**st);
        QCOMPARE(s.depthUnit(), QStringLiteral("ft"));
        QCOMPARE(s.speedUnit(), QStringLiteral("kn"));
        QCOMPARE(s.tempUnit(), QStringLiteral("F"));
        QVERIFY(s.applyDepthOffset());
        QCOMPARE(s.shallowM(), 1.8288);
        QCOMPARE(s.safetyM(), 3.048);
        QCOMPARE(s.deepM(), 9.144);
        QCOMPARE(s.orientation(), QStringLiteral("head"));
        QCOMPARE(s.paletteMode(), QStringLiteral("auto"));
        QCOMPARE(s.lastPalette(), QStringLiteral("day"));
        QCOMPARE(s.lastLat(), 47.98); // the home port, Everett
        QCOMPARE(s.lastLon(), -122.22);
        QCOMPARE(s.lastViewId(), QString());
        QCOMPARE(s.tabBarHideS(), 8);
        QVERIFY(!s.property("touchLockTimeoutS").isValid()); // no idle lock any more
        QCOMPARE(s.panelDiagonalIn(), 10.1);
        QVERIFY(!s.trackRecording());
        QCOMPARE(s.trackIntervalS(), 5);
        QCOMPARE(s.trackMinDistanceM(), 10.0);
        const UnitPrefs p = s.unitPrefs();
        QCOMPARE(p.depth, DepthUnit::Feet);
        QCOMPARE(p.speed, SpeedUnit::Knots);
        QCOMPARE(p.temp, TempUnit::F);
        QVERIFY(p.applyDepthOffset);
    }
    void setThenReopenKeepsValue() {
        QTemporaryDir t;
        {
            auto st = Store::open(t.path());
            Settings s(**st);
            QSignalSpy spy(&s, &Settings::orientationChanged);
            s.setOrientation("north");
            s.setOrientation("north"); // unchanged: no second notify
            QCOMPARE(spy.count(), 1);
            s.setDepthUnit("m");
            s.setSpeedUnit("kmh");
            s.setTempUnit("C");
            s.setApplyDepthOffset(false);
            s.setTabBarHideS(15);
            s.setTrackRecording(true);
            QTest::ignoreMessage(QtWarningMsg, QRegularExpression("paletteMode"));
            s.setPaletteMode("bogus"); // rejected
            QCOMPARE(s.paletteMode(), QStringLiteral("auto"));
            QSignalSpy viewSpy(&s, &Settings::lastViewIdChanged);
            s.setLastViewId("shipped-big");
            QCOMPARE(viewSpy.count(), 1);
            QSignalSpy lastSpy(&s, &Settings::lastPaletteChanged);
            s.setLastPalette("night");
            QCOMPARE(lastSpy.count(), 1);
            QTest::ignoreMessage(QtWarningMsg, QRegularExpression("lastPalette"));
            s.setLastPalette("auto"); // rejected: only an applied palette is stored
            QCOMPARE(s.lastPalette(), QStringLiteral("night"));
        }
        auto st = Store::open(t.path());
        Settings s(**st);
        QCOMPARE(s.orientation(), QStringLiteral("north"));
        QCOMPARE(s.tabBarHideS(), 15);
        QCOMPARE(s.lastPalette(), QStringLiteral("night"));
        QCOMPARE(s.lastViewId(), QStringLiteral("shipped-big"));
        QVERIFY(s.trackRecording());
        const UnitPrefs p = s.unitPrefs();
        QCOMPARE(p.depth, DepthUnit::Metres);
        QCOMPARE(p.speed, SpeedUnit::Kmh);
        QCOMPARE(p.temp, TempUnit::C);
        QVERIFY(!p.applyDepthOffset);
    }
    void displayDefaults() {
        QTemporaryDir t;
        auto st = Store::open(t.path());
        Settings s(**st);
        QVERIFY(s.showHeadingLine());
        QVERIFY(s.showCogLine());
        QCOMPARE(s.cogLineMin(), 1);
        QCOMPARE(s.trackLineType(), QStringLiteral("dashed"));
        QCOMPARE(s.trackColor(), QStringLiteral("#444444"));
        QVERIFY(s.legendOpenIds().isEmpty());
    }
    void callBaseUrlDefaultAndValidation() {
        QTemporaryDir t;
        auto st = Store::open(t.path());
        Settings s(**st);
        QCOMPARE(s.callBaseUrl(), QStringLiteral("https://wa-creel.jeremyveleber.com"));
        s.setCallBaseUrl("http://192.168.1.5:8000");
        QCOMPARE(s.callBaseUrl(), QStringLiteral("http://192.168.1.5:8000"));
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression("callBaseUrl"));
        s.setCallBaseUrl("ftp://x");
        QCOMPARE(s.callBaseUrl(), QStringLiteral("http://192.168.1.5:8000"));
    }
    void callBaseUrlReset() {
        QTemporaryDir t;
        auto st = Store::open(t.path());
        Settings s(**st);
        s.setCallBaseUrl("http://192.168.1.5:8000");
        QSignalSpy spy(&s, &Settings::callBaseUrlChanged);
        QVERIFY(QMetaObject::invokeMethod(&s, "resetCallBaseUrl"));
        QCOMPARE(s.callBaseUrl(), QStringLiteral("https://wa-creel.jeremyveleber.com"));
        QCOMPARE(spy.count(), 1);
        Settings reread(**st);
        QCOMPARE(reread.callBaseUrl(), QStringLiteral("https://wa-creel.jeremyveleber.com"));
    }
    void cogLineMinRange() {
        QTemporaryDir t;
        auto st = Store::open(t.path());
        Settings s(**st);
        s.setCogLineMin(60);
        QCOMPARE(s.cogLineMin(), 60);
        QSignalSpy spy(&s, &Settings::cogLineMinChanged);
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression("cogLineMin"));
        s.setCogLineMin(0);
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression("cogLineMin"));
        s.setCogLineMin(61);
        QCOMPARE(s.cogLineMin(), 60);
        QCOMPARE(spy.count(), 0);
    }
    void trackLineTypeDomain() {
        QTemporaryDir t;
        auto st = Store::open(t.path());
        Settings s(**st);
        for (const char* v : {"solid", "dashed", "dotted", "dashdot"}) {
            s.setTrackLineType(v);
            QCOMPARE(s.trackLineType(), QString::fromLatin1(v));
        }
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression("trackLineType"));
        s.setTrackLineType("wavy");
        QCOMPARE(s.trackLineType(), QStringLiteral("dashdot"));
    }
    void trackColorRejectsBadText() {
        QTemporaryDir t;
        {
            auto st = Store::open(t.path());
            Settings s(**st);
            s.setTrackColor("#1a2B3c");
            QCOMPARE(s.trackColor(), QStringLiteral("#1a2B3c"));
            for (const char* bad : {"red", "#12345", "#1234567", "#444444\n"}) {
                QTest::ignoreMessage(QtWarningMsg, QRegularExpression("trackColor"));
                s.setTrackColor(bad);
                QCOMPARE(s.trackColor(), QStringLiteral("#1a2B3c"));
            }
            rawSql(**st, "INSERT INTO settings(key, value) VALUES('trackColor', '\"blue\"') "
                         "ON CONFLICT(key) DO UPDATE SET value=excluded.value");
        }
        auto st = Store::open(t.path());
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression("trackColor"));
        Settings s(**st);
        QCOMPARE(s.trackColor(), QStringLiteral("#444444"));
    }
    void legendOpenRoundTrip() {
        QTemporaryDir t;
        {
            auto st = Store::open(t.path());
            Settings s(**st);
            QSignalSpy spy(&s, &Settings::legendOpenIdsChanged);
            s.setLegendOpenIds({"ais", "hazards"});
            QCOMPARE(spy.count(), 1);
            s.setLegendOpenIds({"ais", "hazards"});
            QCOMPARE(spy.count(), 1);
        }
        auto st = Store::open(t.path());
        Settings s(**st);
        QCOMPARE(s.legendOpenIds(), (QStringList{"ais", "hazards"}));
    }
    void tabBarHideSRejectsOtherValues() {
        QTemporaryDir t;
        auto st = Store::open(t.path());
        Settings s(**st);
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression("tabBarHideS"));
        s.setTabBarHideS(6);
        QCOMPARE(s.tabBarHideS(), 8);
        QCOMPARE(rawValue(**st, "tabBarHideS"), QString());
        QSignalSpy spy(&s, &Settings::tabBarHideSChanged);
        s.setTabBarHideS(15);
        QCOMPARE(s.tabBarHideS(), 15);
        QCOMPARE(spy.count(), 1);
        QCOMPARE(rawValue(**st, "tabBarHideS"), QStringLiteral("15"));
    }
    void showChartNoticeDefaultsOnAndPersists() {
        QTemporaryDir t;
        {
            auto st = Store::open(t.path());
            Settings s(**st);
            QVERIFY(s.showChartNotice());
            QSignalSpy spy(&s, &Settings::showChartNoticeChanged);
            s.setShowChartNotice(false);
            s.setShowChartNotice(false); // unchanged: no second notify
            QCOMPARE(spy.count(), 1);
            QVERIFY(!s.showChartNotice());
            QCOMPARE(rawValue(**st, "showChartNotice"), QStringLiteral("false"));
        }
        auto st = Store::open(t.path());
        Settings s(**st);
        QVERIFY(!s.showChartNotice());
    }
    void showChartNoticeRejectsANonBool() {
        QTemporaryDir t;
        auto st = Store::open(t.path());
        rawSql(**st, R"(INSERT INTO settings VALUES('showChartNotice','"no"'))");
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression("showChartNotice"));
        Settings s(**st);
        QVERIFY(s.showChartNotice());
    }
    // chartMode is no longer a setting: a stored row is an unknown key, left alone and unread.
    void storedChartModeIsIgnored() {
        QTemporaryDir t;
        auto st = Store::open(t.path());
        rawSql(**st, R"(INSERT INTO settings VALUES('chartMode','"fish"'))");
        Settings s(**st);
        QVERIFY(s.property("chartMode").isNull());
        s.setOrientation("north");
        QCOMPARE(rawValue(**st, "chartMode"), QStringLiteral("\"fish\""));
    }
    void unitStringMapping() {
        QTemporaryDir t;
        auto st = Store::open(t.path());
        Settings s(**st);
        s.setDepthUnit("fm");
        s.setSpeedUnit("mph");
        QCOMPARE(s.unitPrefs().depth, DepthUnit::Fathoms);
        QCOMPARE(s.unitPrefs().speed, SpeedUnit::Mph);
    }
    void unknownKeySurvivesSave() {
        QTemporaryDir t;
        {
            auto st = Store::open(t.path());
            rawSql(**st, R"(INSERT INTO settings VALUES('futureKey','{"a":[1,2]}'))");
            Settings s(**st);
            s.setOrientation("course");
            QVERIFY(s.setDepths(1.5, 3.5, 10));
        }
        auto st = Store::open(t.path());
        QCOMPARE(rawValue(**st, "futureKey"), QStringLiteral(R"({"a":[1,2]})"));
        Settings s(**st);
        QCOMPARE(s.orientation(), QStringLiteral("course"));
    }
    void unparseableValueFallsBackToDefault() {
        QTemporaryDir t;
        auto st = Store::open(t.path());
        rawSql(**st, "INSERT INTO settings VALUES('speedUnit','{not json')");
        rawSql(**st, "INSERT INTO settings VALUES('orientation','\"sideways\"')"); // parses, not allowed
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression("speedUnit"));
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression("orientation"));
        Settings s(**st);
        QCOMPARE(s.speedUnit(), QStringLiteral("kn"));
        QCOMPARE(s.orientation(), QStringLiteral("head"));
    }
    void invalidDepthsRejected_data() {
        QTest::addColumn<double>("a");
        QTest::addColumn<double>("b");
        QTest::addColumn<double>("c");
        QTest::newRow("descending") << 3.0 << 2.0 << 9.0;
        QTest::newRow("equal") << 1.0 << 1.0 << 9.0;
        QTest::newRow("below range") << 0.4 << 3.0 << 9.0;
        QTest::newRow("above range") << 1.0 << 3.0 << 61.0;
    }
    void invalidDepthsRejected() {
        QFETCH(double, a);
        QFETCH(double, b);
        QFETCH(double, c);
        QTemporaryDir t;
        auto st = Store::open(t.path());
        Settings s(**st);
        QSignalSpy sp1(&s, &Settings::shallowMChanged), sp2(&s, &Settings::safetyMChanged), sp3(&s, &Settings::deepMChanged);
        QVERIFY(!s.setDepths(a, b, c));
        QVERIFY(!Settings::depthsProblem(a, b, c).isEmpty());
        QCOMPARE(s.shallowM(), 1.8288);
        QCOMPARE(s.safetyM(), 3.048);
        QCOMPARE(s.deepM(), 9.144);
        QCOMPARE(sp1.count() + sp2.count() + sp3.count(), 0);
        QCOMPARE(rawValue(**st, "shallowM"), QString());
    }
    // A code and, for a range problem, the limit in metres: the page words it in the user's unit.
    void depthsProblemGivesCodeAndLimit_data() {
        QTest::addColumn<double>("a");
        QTest::addColumn<double>("b");
        QTest::addColumn<double>("c");
        QTest::addColumn<QString>("code");
        QTest::addColumn<double>("limitM");
        QTest::newRow("ok") << 0.5 << 1.0 << 60.0 << QString() << -1.0;
        QTest::newRow("below range") << 0.4 << 3.0 << 9.0 << "belowMin" << 0.5;
        QTest::newRow("above range") << 1.0 << 3.0 << 61.0 << "aboveMax" << 60.0;
        QTest::newRow("shallow not below safety") << 3.0 << 3.0 << 9.0 << "shallowSafety" << -1.0;
        QTest::newRow("safety not below deep") << 1.0 << 9.0 << 9.0 << "safetyDeep" << -1.0;
    }
    void depthsProblemGivesCodeAndLimit() {
        QFETCH(double, a);
        QFETCH(double, b);
        QFETCH(double, c);
        QFETCH(QString, code);
        QFETCH(double, limitM);
        const QVariantMap p = Settings::depthsProblem(a, b, c);
        if (code.isEmpty()) {
            QVERIFY(p.isEmpty());
            return;
        }
        QCOMPARE(p.value("code").toString(), code);
        QCOMPARE(p.contains("limitM"), limitM >= 0);
        if (limitM >= 0) QCOMPARE(p.value("limitM").toDouble(), limitM);
    }
    void depthBoundsAreInclusive() {
        QTemporaryDir t;
        auto st = Store::open(t.path());
        Settings s(**st);
        QVERIFY(s.setDepths(0.5, 1.0, 60.0));
        QCOMPARE(s.shallowM(), 0.5);
        QCOMPARE(s.deepM(), 60.0);
    }
    void validDepthsEmitEachChangeOnce() {
        QTemporaryDir t;
        auto st = Store::open(t.path());
        Settings s(**st);
        QSignalSpy sp1(&s, &Settings::shallowMChanged), sp2(&s, &Settings::safetyMChanged), sp3(&s, &Settings::deepMChanged);
        QVERIFY(s.setDepths(1.5, 3.5, 10));
        QCOMPARE(sp1.count(), 1);
        QCOMPARE(sp2.count(), 1);
        QCOMPARE(sp3.count(), 1);
        QVERIFY(s.setDepths(1.5, 3.5, 12)); // only deep changes
        QCOMPARE(sp1.count(), 1);
        QCOMPARE(sp2.count(), 1);
        QCOMPARE(sp3.count(), 2);
        QCOMPARE(s.deepM(), 12.0);
    }
    void catchKeys() {
        QTemporaryDir t;
        const QString uuid = QStringLiteral("0b6f3f6e-5c1d-4e0a-8a53-2f7d9a1c4b10");
        {
            auto st = Store::open(t.path());
            Settings s(**st);
            QCOMPARE(s.deviceId(), QString());
            QCOMPARE(s.catchSpecies(), QString());
            s.setCatchSpecies("Trout");
            s.setDeviceId("x");
            s.setDeviceId(uuid.toUpper());
            QCOMPARE(s.catchSpecies(), QString());
            QCOMPARE(s.deviceId(), QString());
            s.setCatchSpecies("Coho");
            s.setDeviceId(uuid);
        }
        auto st = Store::open(t.path());
        Settings s(**st);
        QCOMPARE(s.catchSpecies(), QStringLiteral("Coho"));
        QCOMPARE(s.deviceId(), uuid);
    }
    void accountDefaults() {
        QTemporaryDir t;
        auto st = Store::open(t.path());
        Settings s(**st);
        QCOMPARE(s.accountProject(), QStringLiteral("wa-creel"));
        QVERIFY(s.phoneTracksVisible());
        s.setAccountProject("wa-creel-staging");
        s.setPhoneTracksVisible(false);
        Settings reread(**st);
        QCOMPARE(reread.accountProject(), QStringLiteral("wa-creel-staging"));
        QVERIFY(!reread.phoneTracksVisible());
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression("accountProject"));
        s.setAccountProject("other");
        QCOMPARE(s.accountProject(), QStringLiteral("wa-creel-staging"));
    }
};

QTEST_GUILESS_MAIN(TstSettings)
#include "tst_settings.moc"
