#pragma once
#include <QByteArray>
#include <QDateTime>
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

    // Return false and keep the old file when the body does not parse or cannot be written.
    bool saveState(const QByteArray& body, const QString& etag);
    bool saveAreas(const QByteArray& body, const QString& lastModified);
    void saveMeta(const Meta& meta);

private:
    std::optional<QByteArray> read(const QString& name) const;
    bool write(const QString& name, const QByteArray& body) const;
    QString m_dir;
};
