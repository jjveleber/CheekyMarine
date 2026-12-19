#include "core/NetworkWatch.h"
#include <QSignalSpy>
#include <QtTest>

class TstNetworkWatch : public QObject {
    Q_OBJECT
private slots:
    void offlineToOnlineEmits()
    {
        NetworkWatch w;
        QSignalSpy spy(&w, &NetworkWatch::cameOnline);
        w.setOnline(true);
        QCOMPARE(spy.count(), 1);
    }
    void onlineToOfflineQuiet()
    {
        NetworkWatch w;
        QSignalSpy spy(&w, &NetworkWatch::cameOnline);
        w.setOnline(true);
        w.setOnline(false);
        QCOMPARE(spy.count(), 1);
    }
    void repeatedOnlineQuiet()
    {
        NetworkWatch w;
        QSignalSpy spy(&w, &NetworkWatch::cameOnline);
        w.setOnline(true);
        w.setOnline(true);
        QCOMPARE(spy.count(), 1);
    }
    void reconnectEmitsAgain()
    {
        NetworkWatch w;
        QSignalSpy spy(&w, &NetworkWatch::cameOnline);
        w.setOnline(true);
        w.setOnline(false);
        w.setOnline(true);
        QCOMPARE(spy.count(), 2);
    }
};

QTEST_GUILESS_MAIN(TstNetworkWatch)
#include "tst_networkwatch.moc"
