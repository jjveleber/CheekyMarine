#include "core/CallData.h"
#include "core/CallFetcher.h"
#include "core/CallStore.h"
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTimer>
#include <QtTest>
#include <deque>

namespace {
QByteArray readFixture(const char* name)
{
    QFile f(QStringLiteral(PLOTTER_FIXTURES "/call/") + QLatin1String(name));
    if (!f.open(QIODevice::ReadOnly))
        return {};
    return f.readAll();
}

using Headers = QHash<QByteArray, QByteArray>;

// Records requests and holds each one until the test answers it.
class FakeHttp : public HttpGetter {
public:
    struct Req {
        QUrl url;
        Headers headers;
        std::function<void(Reply)> done;
    };
    void get(const QUrl& url, const Headers& headers, std::function<void(Reply)> done) override
    {
        sent.push_back({url, headers, std::move(done)});
        pending.push_back(sent.size() - 1);
    }
    void answer(int status, const QByteArray& body, const Headers& h = {}, const QString& error = {}, bool offline = false)
    {
        QVERIFY(!pending.empty());
        const size_t i = pending.front();
        pending.pop_front();
        Reply r;
        r.status = status;
        r.body = body;
        r.headers = h;
        r.error = error;
        r.offline = offline;
        sent[i].done(r);
    }
    std::vector<Req> sent;
    std::deque<size_t> pending;
};

QString hhmm(const QByteArray& stateJson)
{
    return QStringLiteral("New call from ") + QLocale::c().toString(parseCallState(stateJson)->generatedAt.toLocalTime(), QStringLiteral("h:mm AP"));
}
}

class TstCallFetcher : public QObject {
    Q_OBJECT
    QByteArray state = readFixture("state.json"), areas = readFixture("areas.json");
    QDateTime clock = QDateTime(QDate(2026, 12, 6), QTime(12, 0), QTimeZone::UTC);

    // First check on an empty store, both files answered.
    void firstCheck(FakeHttp& http, CallFetcher& f)
    {
        f.updateNow();
        http.answer(200, state, {{"etag", "\"e1\""}});
        http.answer(200, areas, {{"last-modified", "Mon, 01 Dec 2026 00:00:00 GMT"}});
    }

private slots:
    void firstCheckFetchesBoth()
    {
        QVERIFY(!state.isEmpty() && !areas.isEmpty());
        QTemporaryDir tmp;
        CallStore store(tmp.path());
        FakeHttp http;
        CallFetcher f(http, store, [&] { return clock; });
        f.setBaseUrl(QUrl(QStringLiteral("https://example.test")));
        QSignalSpy changed(&f, &CallFetcher::callChanged);
        f.updateNow();
        QCOMPARE(http.sent.size(), size_t(1));
        QCOMPARE(http.sent[0].url.toString(), QStringLiteral("https://example.test/api/onwater/state"));
        http.answer(200, state, {{"etag", "\"e1\""}});
        QCOMPARE(http.sent.size(), size_t(2));
        QCOMPARE(http.sent[1].url.toString(), QStringLiteral("https://example.test/static/data/onwater_areas.json"));
        http.answer(200, areas, {{"last-modified", "Mon, 01 Dec 2026 00:00:00 GMT"}});
        QVERIFY(store.state().has_value());
        QVERIFY(store.areas().has_value());
        QCOMPARE(store.meta().etag, QStringLiteral("\"e1\""));
        QCOMPARE(changed.count(), 1);
        QCOMPARE(f.lastResult(), hhmm(state));
        QCOMPARE(f.lastCheck(), clock);
    }
    void sendsEtag()
    {
        QTemporaryDir tmp;
        CallStore store(tmp.path());
        FakeHttp http;
        CallFetcher f(http, store, [&] { return clock; });
        f.setBaseUrl(QUrl(QStringLiteral("https://example.test")));
        firstCheck(http, f);
        QSignalSpy changed(&f, &CallFetcher::callChanged);
        f.updateNow();
        QCOMPARE(http.sent.size(), size_t(3));
        QCOMPARE(http.sent[2].headers.value("If-None-Match"), QByteArray("\"e1\""));
        http.answer(304, {});
        QCOMPARE(http.sent.size(), size_t(3)); // areas not due
        QCOMPARE(f.lastResult(), QStringLiteral("No change"));
        QCOMPARE(changed.count(), 0);
    }
    void htmlBodyKeepsOld()
    {
        QTemporaryDir tmp;
        CallStore store(tmp.path());
        FakeHttp http;
        CallFetcher f(http, store, [&] { return clock; });
        f.setBaseUrl(QUrl(QStringLiteral("https://example.test")));
        firstCheck(http, f);
        QSignalSpy changed(&f, &CallFetcher::callChanged);
        f.updateNow();
        http.answer(200, "<html>oops</html>", {{"etag", "\"bad\""}});
        QCOMPARE(f.lastResult(), QStringLiteral("wa-creel sent a call the plotter could not read"));
        QCOMPARE(store.state().value(), state);
        QCOMPARE(store.meta().etag, QStringLiteral("\"e1\""));
        QCOMPARE(changed.count(), 0);
    }
    void networkError()
    {
        QTemporaryDir tmp;
        CallStore store(tmp.path());
        FakeHttp http;
        CallFetcher f(http, store, [&] { return clock; });
        f.setBaseUrl(QUrl(QStringLiteral("https://example.test")));
        firstCheck(http, f);
        f.updateNow();
        http.answer(0, {}, {}, QStringLiteral("Host not found"));
        QCOMPARE(f.lastResult(), QStringLiteral("Could not reach wa-creel"));
        QCOMPARE(store.state().value(), state);
        QCOMPARE(store.areas().value(), areas);
    }
    void offlineOnlyWhenNoNetwork()
    {
        QTemporaryDir tmp;
        CallStore store(tmp.path());
        FakeHttp http;
        CallFetcher f(http, store, [&] { return clock; });
        f.setBaseUrl(QUrl(QStringLiteral("https://example.test")));
        QVERIFY(f.lastCheckOffline()); // no check yet
        f.updateNow();
        http.answer(0, {}, {}, QStringLiteral("Host not found"), true);
        QVERIFY(f.lastCheckOffline());
        f.updateNow();
        http.answer(0, {}, {}, QStringLiteral("No functional TLS backend"));
        QVERIFY(!f.lastCheckOffline());
        f.updateNow();
        http.answer(500, {});
        QVERIFY(!f.lastCheckOffline());
        f.updateNow();
        http.answer(200, state, {{"etag", "\"a\""}});
        http.answer(0, {}, {}, QStringLiteral("Host not found"), true); // areas step
        QVERIFY(f.lastCheckOffline());
        f.updateNow();
        http.answer(200, QByteArray("junk"));
        QVERIFY(!f.lastCheckOffline());
    }
    void unknownIdRefetchesAreas()
    {
        QTemporaryDir tmp;
        CallStore store(tmp.path());
        FakeHttp http;
        CallFetcher f(http, store, [&] { return clock; });
        f.setBaseUrl(QUrl(QStringLiteral("https://example.test")));
        firstCheck(http, f);
        // Cached areas lose every id the state names.
        QByteArray other = areas;
        other.replace("47.7675_122.4608", "9.9_9.9").replace("47.7455_122.4396", "8.8_8.8")
            .replace("47.7388_122.4417", "7.7_7.7").replace("47.7341_122.4610", "6.6_6.6")
            .replace("47.7335_122.4724", "5.5_5.5");
        QVERIFY(store.saveAreas(other, QStringLiteral("Mon, 01 Dec 2026 00:00:00 GMT")));
        QSignalSpy changed(&f, &CallFetcher::callChanged);
        f.updateNow();
        http.answer(200, state, {{"etag", "\"e2\""}});
        QCOMPARE(http.sent.size(), size_t(4));
        QVERIFY(http.sent[3].url.path().endsWith(QLatin1String("onwater_areas.json")));
        http.answer(200, areas, {{"last-modified", "Tue, 02 Dec 2026 00:00:00 GMT"}});
        QCOMPARE(store.areas().value(), areas);
        QVERIFY(changed.count() >= 1);
    }
    void areasDailyWithIfModifiedSince()
    {
        QTemporaryDir tmp;
        CallStore store(tmp.path());
        FakeHttp http;
        CallFetcher f(http, store, [&] { return clock; });
        f.setBaseUrl(QUrl(QStringLiteral("https://example.test")));
        firstCheck(http, f);
        clock = clock.addSecs(25 * 3600);
        QSignalSpy changed(&f, &CallFetcher::callChanged);
        f.updateNow();
        http.answer(304, {});
        QCOMPARE(http.sent.size(), size_t(4));
        QCOMPARE(http.sent[3].headers.value("If-Modified-Since"), QByteArray("Mon, 01 Dec 2026 00:00:00 GMT"));
        http.answer(304, {});
        QCOMPARE(store.meta().areasCheckedAt, clock);
        QCOMPARE(store.meta().lastModified, QStringLiteral("Mon, 01 Dec 2026 00:00:00 GMT"));
        QCOMPARE(store.areas().value(), areas);
        QCOMPARE(changed.count(), 0);
        QCOMPARE(f.lastResult(), QStringLiteral("No change"));
    }
    void timeoutErrorEndsCheck()
    {
        QTemporaryDir tmp;
        CallStore store(tmp.path());
        FakeHttp http;
        CallFetcher f(http, store, [&] { return clock; });
        f.setBaseUrl(QUrl(QStringLiteral("https://example.test")));
        f.updateNow();
        http.answer(0, {}, {}, QStringLiteral("Operation canceled"));
        QCOMPARE(f.lastResult(), QStringLiteral("Could not reach wa-creel"));
        f.updateNow();
        QCOMPARE(http.sent.size(), size_t(2));
    }
    void busyWhileChecking()
    {
        QTemporaryDir tmp;
        CallStore store(tmp.path());
        FakeHttp http;
        CallFetcher f(http, store, [&] { return clock; });
        f.setBaseUrl(QUrl(QStringLiteral("https://example.test")));
        QSignalSpy busy(&f, &CallFetcher::busyChanged);
        QVERIFY(!f.busy());
        f.updateNow();
        QVERIFY(f.busy());
        QCOMPARE(busy.count(), 1);
        f.updateNow(); // ignored: no second signal
        QCOMPARE(busy.count(), 1);
        http.answer(200, state, {{"etag", "\"e1\""}});
        QVERIFY(f.busy()); // the areas step is still running
        http.answer(200, areas, {{"last-modified", "Mon, 01 Dec 2026 00:00:00 GMT"}});
        QVERIFY(!f.busy());
        QCOMPARE(busy.count(), 2);
    }
    void busyClearsOnFailureAndTimeout()
    {
        QTemporaryDir tmp;
        CallStore store(tmp.path());
        FakeHttp http;
        CallFetcher f(http, store, [&] { return clock; });
        f.setBaseUrl(QUrl(QStringLiteral("https://example.test")));
        QSignalSpy busy(&f, &CallFetcher::busyChanged);
        f.updateNow();
        http.answer(500, {});
        QVERIFY(!f.busy());
        QCOMPARE(busy.count(), 2);
        f.updateNow();
        http.answer(0, {}, {}, QStringLiteral("Operation canceled")); // timeout
        QVERIFY(!f.busy());
        QCOMPARE(busy.count(), 4);
    }
    void oneAtATime()
    {
        QTemporaryDir tmp;
        CallStore store(tmp.path());
        FakeHttp http;
        CallFetcher f(http, store, [&] { return clock; });
        f.setBaseUrl(QUrl(QStringLiteral("https://example.test")));
        f.updateNow();
        f.updateNow();
        QCOMPARE(http.sent.size(), size_t(1));
    }
    void interval()
    {
        QTemporaryDir tmp;
        CallStore store(tmp.path());
        FakeHttp http;
        CallFetcher f(http, store, [&] { return clock; });
        f.setBaseUrl(QUrl(QStringLiteral("https://example.test")));
        f.start();
        QCOMPARE(http.sent.size(), size_t(1));
        auto* t = f.findChild<QTimer*>();
        QVERIFY(t);
        QCOMPARE(t->interval(), CallFetcher::kIntervalMs);
        QVERIFY(t->isActive());
    }
};

QTEST_MAIN(TstCallFetcher)
#include "tst_callfetcher.moc"
