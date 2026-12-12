#pragma once
#include "core/QrMatrix.h"
#include <QObject>
#include <QVariantList>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

// QR codes for QML (qml/QrCode.qml): matrix(text) is {size, modules}, modules a size*size list of bools,
// row by row, true = dark.
class QrCodes : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

public:
    using QObject::QObject;
    Q_INVOKABLE QVariantMap matrix(const QString& text) const
    {
        const QrMatrix m = qrMatrix(text);
        QVariantList modules;
        modules.reserve(m.modules.size());
        for (bool b : m.modules)
            modules.append(b);
        return {{"size", m.size}, {"modules", modules}};
    }
};
