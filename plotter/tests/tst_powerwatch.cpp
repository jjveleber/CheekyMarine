#include "core/PowerWatch.h"
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

namespace {
void put(const QString& path, const QString& text)
{
    QFile f(path);
    QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
    f.write(text.toUtf8() + "\n");
}

// Writes <dir>/<name>/type and, when online >= 0, <dir>/<name>/online.
void supply(const QString& dir, const QString& name, const QString& type, int online = -1)
{
    QVERIFY(QDir().mkpath(dir + "/" + name));
    put(dir + "/" + name + "/type", type);
    if (online >= 0)
        put(dir + "/" + name + "/online", QString::number(online));
}
}

class TstPowerWatch : public QObject {
    Q_OBJECT
private slots:
    void mainsOnline()
    {
        QTemporaryDir d;
        supply(d.path(), "AC", "Mains", 1);
        supply(d.path(), "BAT0", "Battery");
        QVERIFY(PowerWatch::readOnPower(d.path()));
    }
    void mainsOffline()
    {
        QTemporaryDir d;
        supply(d.path(), "AC", "Mains", 0);
        supply(d.path(), "BAT0", "Battery");
        QVERIFY(!PowerWatch::readOnPower(d.path()));
    }
    void usbIgnored()
    {
        QTemporaryDir d;
        supply(d.path(), "AC", "Mains", 0);
        supply(d.path(), "BAT0", "Battery");
        supply(d.path(), "ucsi-source-psy-USBC000:002", "USB", 1);
        QVERIFY(!PowerWatch::readOnPower(d.path()));
    }
    void symlinkedSuppliesLikeSysfs()
    {
        // Real sysfs entries are symlinks to device directories (CapnButts layout).
        QTemporaryDir d;
        const QString dev = d.path() + "/devices";
        const QString root = d.path() + "/power_supply";
        QVERIFY(QDir().mkpath(root));
        supply(dev, "AC", "Mains", 0);
        supply(dev, "BAT0", "Battery");
        supply(dev, "ucsi-source-psy-USBC000:002", "USB", 1);
        for (const QString& n : {QStringLiteral("AC"), QStringLiteral("BAT0"), QStringLiteral("ucsi-source-psy-USBC000:002")})
            QVERIFY(QFile::link(dev + "/" + n, root + "/" + n));
        QVERIFY(!PowerWatch::readOnPower(root));
    }
    void noBatteryIsOnPower()
    {
        QTemporaryDir empty;
        QVERIFY(PowerWatch::readOnPower(empty.path()));
        QTemporaryDir acOnly;
        supply(acOnly.path(), "AC", "Mains", 0);
        QVERIFY(PowerWatch::readOnPower(acOnly.path()));
    }
    void missingRootIsBattery()
    {
        QTemporaryDir d;
        QVERIFY(!PowerWatch::readOnPower(d.path() + "/does-not-exist"));
    }
    void unreadableRootIsBattery()
    {
        QTemporaryDir d;
        QVERIFY(QFile::setPermissions(d.path(), QFileDevice::Permissions()));
        if (QFileInfo(d.path()).isReadable()) {
            QFile::setPermissions(d.path(), QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
            QSKIP("running as a user that can read a 0000 dir");
        }
        const bool on = PowerWatch::readOnPower(d.path());
        QFile::setPermissions(d.path(), QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
        QVERIFY(!on);
    }
    void pollEmitsOnChange()
    {
        QTemporaryDir d;
        supply(d.path(), "AC", "Mains", 0);
        supply(d.path(), "BAT0", "Battery");
        PowerWatch w(d.path());
        w.poll();
        QVERIFY(!w.onPower());
        QSignalSpy spy(&w, &PowerWatch::onPowerChanged);
        put(d.path() + "/AC/online", "1");
        w.poll();
        QCOMPARE(spy.count(), 1);
        QCOMPARE(spy.at(0).at(0).toBool(), true);
        QVERIFY(w.onPower());
        w.poll();
        QCOMPARE(spy.count(), 1);
    }
};

QTEST_GUILESS_MAIN(TstPowerWatch)
#include "tst_powerwatch.moc"
