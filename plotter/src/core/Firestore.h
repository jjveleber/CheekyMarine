#pragma once
#include "core/Catches.h"
#include <QJsonObject>
#include <QList>
#include <QString>
#include <array>
#include <optional>

// Firestore REST JSON for wa-creel catches and track chunks (spec 6.3, 6.5). Pure mapping: no network.
namespace fs {

struct Chunk {
    QString deviceId;
    qint64 start = 0, end = 0;
    QList<std::array<double, 3>> points; // [tSec, lat, lon]
    QString id() const { return deviceId + "-" + QString::number(start); }
    bool operator==(const Chunk&) const = default;
};

// "" / empty optional / empty model are NULL. Live catch: every wa-creel REMOTE_FIELDS key, deleted false.
QJsonObject catchFields(const Catch& c);
// Exactly id, deviceId, updatedAt, deleted true (the REQUEST_TIME transform is added by updateWrite).
QJsonObject tombstoneFields(const Catch& c);
// `doc` is a Firestore document (a GET reply, or the "document" of a runQuery row). serverMs gets serverUpdatedAt.
std::optional<Catch> catchFromDoc(const QJsonObject& doc, qint64* serverMs);
QJsonObject chunkFields(const Chunk& c);
std::optional<Chunk> chunkFromDoc(const QJsonObject& doc, qint64* serverMs);

// A commit "writes" entry. docName is the full "projects/.../documents/..." name.
QJsonObject updateWrite(const QString& docName, const QJsonObject& fields, bool serverTime,
                        std::optional<bool> mustExist = {});
// Increments one integer field; writes no other field.
QJsonObject incrementWrite(const QString& docName, const QString& field, qint64 by);
// runQuery body: where serverUpdatedAt > afterMs, ordered ascending.
QJsonObject sinceQuery(const QString& collection, qint64 afterMs, int limit);

QString timestampText(qint64 ms);
qint64 timestampMs(const QString& rfc3339);

} // namespace fs
