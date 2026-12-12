#pragma once
#include <QByteArray>
#include <QString>

// The phone's catch photos on disk (spec 6.4): <dir>/<catchId>/<version>.jpg. A file is there only when it
// was written whole: write() goes through a temp name and a rename, and has() looks at the final name.
// A catch id or version that is empty or could leave the catch's directory is refused.
class PhotoFiles {
public:
    explicit PhotoFiles(QString dir);
    QString path(const QString& catchId, const QString& version) const; // "" for an unsafe name
    bool has(const QString& catchId, const QString& version) const;
    // Writes the file, then deletes the catch's other files (older versions, leftover temp files).
    bool write(const QString& catchId, const QString& version, const QByteArray& jpeg);
    // Deletes the catch's files one by one, then its directory.
    void removeCatch(const QString& catchId);

private:
    static bool safe(const QString& name);
    QString m_dir;
};
