#pragma once
#include <QList>
#include <QString>

// The modules of a QR code: size x size, row by row, true = dark. No quiet zone: the drawer adds it.
struct QrMatrix {
    int size = 0;
    QList<bool> modules;
    bool at(int x, int y) const { return x >= 0 && y >= 0 && x < size && y < size && modules[y * size + x]; }
};

// The QR code for `text` (UTF-8, error correction level M); size 0 for empty text or text too long for a QR code.
QrMatrix qrMatrix(const QString& text);
