#include "core/QrMatrix.h"
#include "qrcodegen.hpp"

QrMatrix qrMatrix(const QString& text)
{
    QrMatrix m;
    if (text.isEmpty())
        return m;
    const QByteArray utf8 = text.toUtf8();
    qrcodegen::QrCode qr = qrcodegen::QrCode::encodeText("", qrcodegen::QrCode::Ecc::MEDIUM);
    try {
        qr = qrcodegen::QrCode::encodeText(utf8.constData(), qrcodegen::QrCode::Ecc::MEDIUM);
    } catch (const qrcodegen::data_too_long&) {
        return m; // more than a version 40 code holds: no code rather than an exception into QML
    }
    m.size = qr.getSize();
    m.modules.reserve(m.size * m.size);
    for (int y = 0; y < m.size; ++y)
        for (int x = 0; x < m.size; ++x)
            m.modules.append(qr.getModule(x, y));
    return m;
}
