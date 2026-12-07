#include "core/CallData.h"
#include "core/CallStore.h"
#include <QTemporaryDir>
#include <QtTest>

namespace {
QByteArray readFixture(const char* name)
{
    QFile f(QStringLiteral(PLOTTER_FIXTURES "/call/") + QLatin1String(name));
    if (!f.open(QIODevice::ReadOnly))
        return {};
    return f.readAll();
}
}

class TstCallStore : public QObject {
    Q_OBJECT
private slots:
    void roundTrip()
    {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const QByteArray state = readFixture("state.json"), areas = readFixture("areas.json");
        QVERIFY(!state.isEmpty() && !areas.isEmpty());
        {
            CallStore s(tmp.path() + QStringLiteral("/call"));
            QVERIFY(s.saveState(state, QStringLiteral("\"etag-1\"")));
            QVERIFY(s.saveAreas(areas, QStringLiteral("Mon, 01 Dec 2026 00:00:00 GMT")));
            CallStore::Meta m = s.meta();
            QCOMPARE(m.etag, QStringLiteral("\"etag-1\""));
            QCOMPARE(m.lastModified, QStringLiteral("Mon, 01 Dec 2026 00:00:00 GMT"));
        }
        CallStore again(tmp.path() + QStringLiteral("/call"));
        QCOMPARE(again.state(), std::optional<QByteArray>(state));
        QCOMPARE(again.areas(), std::optional<QByteArray>(areas));
        QCOMPARE(again.meta().etag, QStringLiteral("\"etag-1\""));
        QCOMPARE(again.meta().lastModified, QStringLiteral("Mon, 01 Dec 2026 00:00:00 GMT"));
    }
    void badBodyKeepsOld()
    {
        QTemporaryDir tmp;
        CallStore s(tmp.path());
        const QByteArray state = readFixture("state.json"), areas = readFixture("areas.json");
        QVERIFY(s.saveState(state, QStringLiteral("good")));
        QVERIFY(s.saveAreas(areas, QStringLiteral("goodlm")));
        QVERIFY(!s.saveState(state.left(state.size() / 2), QStringLiteral("bad")));
        QCOMPARE(s.state(), std::optional<QByteArray>(state));
        QVERIFY(!s.saveState(QByteArrayLiteral("<html>502</html>"), QStringLiteral("bad")));
        QCOMPARE(s.state(), std::optional<QByteArray>(state));
        QCOMPARE(s.meta().etag, QStringLiteral("good"));
        QVERIFY(!s.saveAreas(areas.left(areas.size() / 2), QStringLiteral("bad")));
        QVERIFY(!s.saveAreas(QByteArrayLiteral("<html>502</html>"), QStringLiteral("bad")));
        QCOMPARE(s.areas(), std::optional<QByteArray>(areas));
        QCOMPARE(s.meta().lastModified, QStringLiteral("goodlm"));
    }
    void emptyDir()
    {
        QTemporaryDir tmp;
        CallStore s(tmp.path());
        QVERIFY(!s.state().has_value());
        QVERIFY(!s.areas().has_value());
        const CallStore::Meta m = s.meta();
        QVERIFY(m.etag.isEmpty() && m.lastModified.isEmpty());
        QVERIFY(!m.areasCheckedAt.isValid() && !m.lastCheckAt.isValid());
    }
    void metaSurvives()
    {
        QTemporaryDir tmp;
        const QDateTime a = QDateTime(QDate(2026, 12, 6), QTime(8, 30, 15), QTimeZone::UTC);
        const QDateTime b = QDateTime(QDate(2026, 12, 6), QTime(9, 0, 1), QTimeZone::UTC);
        {
            CallStore s(tmp.path());
            s.saveMeta({QStringLiteral("e"), QStringLiteral("lm"), a, b});
        }
        CallStore s(tmp.path());
        const CallStore::Meta m = s.meta();
        QCOMPARE(m.etag, QStringLiteral("e"));
        QCOMPARE(m.lastModified, QStringLiteral("lm"));
        QCOMPARE(m.areasCheckedAt, a);
        QCOMPARE(m.lastCheckAt, b);
    }
    // The ids come from the files on disk the first time, then from the last save.
    void ids()
    {
        QTemporaryDir tmp;
        const QByteArray state = readFixture("state.json"), areas = readFixture("areas.json");
        {
            CallStore s(tmp.path());
            QVERIFY(!s.areaIds() && !s.stateIds());
            QVERIFY(s.saveState(state, QString()) && s.saveAreas(areas, QString()));
            QCOMPARE(s.stateIds()->size(), 5);
            QCOMPARE(s.areaIds()->size(), 6);
            QByteArray fewer = state;
            fewer.replace("47.7675_122.4608", "47.7455_122.4396"); // a duplicate key: one area fewer
            QVERIFY(s.saveState(fewer, QString()));
            QCOMPARE(s.stateIds()->size(), 4);
            QVERIFY(!s.saveAreas("junk", QString())); // a refused body keeps the ids
            QCOMPARE(s.areaIds()->size(), 6);
        }
        CallStore s(tmp.path());
        QCOMPARE(s.stateIds()->size(), 4);
        QVERIFY(s.areaIds()->contains(QStringLiteral("47.6749_122.2167")));
    }
    // A state saved with the caller's parse keeps it: parsedState() hands it on without reading the
    // file again (a new call is parsed once). A new store reads the file.
    void savedParseHandedOn()
    {
        QTemporaryDir tmp;
        const QByteArray state = readFixture("state.json");
        CallStore s(tmp.path());
        const CallState parsed = *parseCallState(state);
        QVERIFY(s.saveState(state, QStringLiteral("e"), parsed));
        QCOMPARE(s.meta().etag, QStringLiteral("e"));
        QCOMPARE(s.state().value(), state);
        QFile f(tmp.path() + QStringLiteral("/state.json"));
        QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
        f.write("junk");
        f.close();
        QVERIFY(s.parsedState().has_value());
        QCOMPARE(s.parsedState()->generatedAt, parsed.generatedAt);
        QCOMPARE(s.stateIds()->size(), 5);
        QVERIFY(!CallStore(tmp.path()).parsedState().has_value());
    }
};

QTEST_APPLESS_MAIN(TstCallStore)
#include "tst_callstore.moc"
