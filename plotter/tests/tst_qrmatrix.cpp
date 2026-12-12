#include "core/QrMatrix.h"
#include <QtTest>

class TstQrMatrix : public QObject {
    Q_OBJECT

    // A finder pattern: 7x7 dark ring, light ring, 3x3 dark centre, with its top-left corner at (x, y).
    static bool finderAt(const QrMatrix& m, int x, int y)
    {
        for (int dy = 0; dy < 7; ++dy)
            for (int dx = 0; dx < 7; ++dx) {
                const bool ring = dx == 0 || dy == 0 || dx == 6 || dy == 6;
                const bool centre = dx >= 2 && dx <= 4 && dy >= 2 && dy <= 4;
                if (m.at(x + dx, y + dy) != (ring || centre))
                    return false;
            }
        return true;
    }

private slots:
    void emptyTextHasNoCode()
    {
        const QrMatrix m = qrMatrix(QString());
        QCOMPARE(m.size, 0);
        QVERIFY(m.modules.isEmpty());
    }
    void urlMakesAValidSymbol()
    {
        const QrMatrix m = qrMatrix(QStringLiteral("https://www.google.com/device"));
        QVERIFY(m.size >= 21);
        QCOMPARE((m.size - 17) % 4, 0); // a QR version's side is 17 + 4 * version
        QCOMPARE(m.modules.size(), m.size * m.size);
        QVERIFY(finderAt(m, 0, 0));
        QVERIFY(finderAt(m, m.size - 7, 0));
        QVERIFY(finderAt(m, 0, m.size - 7));
        QVERIFY(!finderAt(m, m.size - 7, m.size - 7)); // no finder in the fourth corner
    }
    void sameTextSameSymbol()
    {
        const QString t = QStringLiteral("https://www.google.com/device");
        QCOMPARE(qrMatrix(t).modules, qrMatrix(t).modules);
        QVERIFY(qrMatrix(t).modules != qrMatrix(t + QStringLiteral("x")).modules);
    }
    void tooLongTextHasNoCode()
    {
        // past QR version 40's capacity the encoder throws; QML calls this, so it must not escape
        const QrMatrix m = qrMatrix(QString(5000, QLatin1Char('a')));
        QCOMPARE(m.size, 0);
        QVERIFY(m.modules.isEmpty());
    }
    void outsideIsLight()
    {
        const QrMatrix m = qrMatrix(QStringLiteral("x"));
        QVERIFY(!m.at(-1, 0));
        QVERIFY(!m.at(0, m.size));
    }
};

QTEST_GUILESS_MAIN(TstQrMatrix)
#include "tst_qrmatrix.moc"
