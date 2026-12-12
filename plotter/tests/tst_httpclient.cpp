#include "FakeHttpClient.h"
#include "core/HttpClient.h"
#include <QtTest>

class TstHttpClient : public QObject {
    Q_OBJECT
private slots:
    void fakeMatchesInOrder()
    {
        FakeHttpClient f;
        HttpGetter::Reply a, b;
        a.status = 200;
        b.status = 201;
        f.expect("POST", "https://x.test/a", a);
        f.expect("POST", "https://x.test/a", b);
        QList<int> got;
        for (int i = 0; i < 2; ++i)
            f.send({"POST", QUrl("https://x.test/a/1"), {}, {}}, [&](HttpGetter::Reply r) { got << r.status; });
        QCOMPARE(got, (QList<int>{200, 201}));
        QVERIFY(f.allUsed());
    }
    void fakeUnexpectedFails()
    {
        FakeHttpClient f;
        HttpGetter::Reply a;
        a.status = 200;
        f.expect("GET", "https://x.test/a", a);
        HttpGetter::Reply ok, bad;
        f.send({"GET", QUrl("https://x.test/a"), {}, {}}, [&](HttpGetter::Reply r) { ok = r; });
        f.send({"DELETE", QUrl("https://x.test/z"), {}, {}}, [&](HttpGetter::Reply r) { bad = r; });
        QCOMPARE(ok.status, 200);
        QCOMPARE(bad.error, QStringLiteral("unexpected"));
        QVERIFY(f.allUsed());
    }
    void fakeRecordsBody()
    {
        FakeHttpClient f;
        f.send({"PATCH", QUrl("https://x.test/p"), {{"Authorization", "Bearer t"}}, "{\"a\":1}"}, [](HttpGetter::Reply) {});
        QCOMPARE(f.sent.size(), 1);
        QCOMPARE(f.sent[0].method, QByteArray("PATCH"));
        QCOMPARE(f.sent[0].body, QByteArray("{\"a\":1}"));
        QCOMPARE(f.sent[0].headers.value("Authorization"), QByteArray("Bearer t"));
    }
    void offlineErrors_data()
    {
        QTest::addColumn<QNetworkReply::NetworkError>("error");
        QTest::addColumn<bool>("offline");
        QTest::newRow("host not found") << QNetworkReply::HostNotFoundError << true;
        QTest::newRow("unknown network") << QNetworkReply::UnknownNetworkError << true;
        // Qt 6 ends a request that hits setTransferTimeout with OperationCanceledError: with no
        // network the 20 s timeout is often the only answer, so it reads as offline (CapnButts, 2026-12-12).
        QTest::newRow("transfer timeout") << QNetworkReply::OperationCanceledError << true;
        QTest::newRow("socket timeout") << QNetworkReply::TimeoutError << true;
        QTest::newRow("connection refused") << QNetworkReply::ConnectionRefusedError << false;
        QTest::newRow("ssl") << QNetworkReply::SslHandshakeFailedError << false;
    }
    void offlineErrors()
    {
        QFETCH(QNetworkReply::NetworkError, error);
        QFETCH(bool, offline);
        QCOMPARE(isOfflineError(error), offline);
    }
};

QTEST_GUILESS_MAIN(TstHttpClient)
#include "tst_httpclient.moc"
