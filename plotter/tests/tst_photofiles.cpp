#include "core/PhotoFiles.h"
#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QtTest>

namespace {
const QByteArray kJpeg("\xFF\xD8\xFF\xE0 jpeg", 9);
}

class TstPhotoFiles : public QObject {
    Q_OBJECT
private slots:
    void writeThenHas()
    {
        QTemporaryDir d;
        PhotoFiles p(d.path() + "/photos");
        QVERIFY(!p.has("c1", "v1"));
        QVERIFY(p.write("c1", "v1", kJpeg));
        QVERIFY(p.has("c1", "v1"));
        QCOMPARE(p.path("c1", "v1"), d.path() + "/photos/c1/v1.jpg");
        QFile f(p.path("c1", "v1"));
        QVERIFY(f.open(QIODevice::ReadOnly));
        QCOMPARE(f.readAll(), kJpeg);
        QVERIFY(!p.has("c1", "v2"));
        QVERIFY(!p.has("c2", "v1"));
    }
    void partialPhotoIgnored()
    {
        QTemporaryDir d;
        PhotoFiles p(d.path());
        QVERIFY(QDir().mkpath(d.path() + "/c1"));
        QFile tmp(d.path() + "/c1/v1.jpg.AbC123");
        QVERIFY(tmp.open(QIODevice::WriteOnly));
        tmp.write(kJpeg);
        tmp.close();
        QVERIFY(!p.has("c1", "v1"));
    }
    void newVersionRemovesOld()
    {
        QTemporaryDir d;
        PhotoFiles p(d.path());
        QVERIFY(p.write("c1", "v1", kJpeg));
        QVERIFY(p.write("c2", "v1", kJpeg));
        QVERIFY(p.write("c1", "v2", kJpeg));
        QVERIFY(!p.has("c1", "v1"));
        QVERIFY(p.has("c1", "v2"));
        QVERIFY(p.has("c2", "v1")); // another catch is untouched
        p.removeCatch("c1");
        QVERIFY(!p.has("c1", "v2"));
        QVERIFY(!QDir(d.path() + "/c1").exists());
        QVERIFY(p.has("c2", "v1"));
    }
    void unsafeNamesRefused()
    {
        QTemporaryDir d;
        PhotoFiles p(d.path() + "/photos");
        QVERIFY(!p.write("../x", "v1", kJpeg));
        QVERIFY(!p.write("c1", "a/b", kJpeg));
        QVERIFY(!p.write("", "v1", kJpeg));
        QVERIFY(!p.has("c1", ""));
        p.removeCatch(".."); // must not touch anything
        QVERIFY(QDir(d.path()).exists());
    }
};

QTEST_GUILESS_MAIN(TstPhotoFiles)
#include "tst_photofiles.moc"
