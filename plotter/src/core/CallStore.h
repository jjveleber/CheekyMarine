#pragma once
#include "core/CallData.h"
#include <QByteArray>
#include <QDateTime>
#include <QSet>
#include <QString>
#include <optional>

// Disk cache for the wa-creel call files (spec 6.2): state.json, areas.json, meta.json in one directory.
// A body is parsed before it is stored, so a cut-off download or an HTML error page never replaces a good file.
class CallStore {
public:
    explicit CallStore(QString dir);

    struct Meta {
        QString etag, lastModified;
        QDateTime areasCheckedAt, lastCheckAt;
    };

    std::optional<QByteArray> state() const;
    std::optional<QByteArray> areas() const;
    Meta meta() const;
    // The area ids in each file, none when it is missing or does not parse. Parsed once and kept
    // until this store saves that file again, so a check does not parse the files each time.
    std::optional<QSet<QString>> areaIds() const;
    std::optional<QSet<QString>> stateIds() const;
    // The stored state parsed: the parse its last save used, else the file parsed once. None when
    // it is missing or does not parse.
    std::optional<CallState> parsedState() const;

    // Return false and keep the old file when the body does not parse or cannot be written.
    bool saveState(const QByteArray& body, const QString& etag);
    // For a body the caller has parsed: `parsed` must be parseCallState(body). Kept for parsedState().
    bool saveState(const QByteArray& body, const QString& etag, CallState parsed);
    bool saveAreas(const QByteArray& body, const QString& lastModified);
    void saveMeta(const Meta& meta);

private:
    std::optional<QByteArray> read(const QString& name) const;
    bool write(const QString& name, const QByteArray& body) const;
    QString m_dir;
    mutable std::optional<QSet<QString>> m_areaIds;
    mutable std::optional<CallState> m_state;
};
