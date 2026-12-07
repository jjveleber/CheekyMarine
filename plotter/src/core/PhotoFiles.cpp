#include "core/PhotoFiles.h"
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>

PhotoFiles::PhotoFiles(QString dir) : m_dir(std::move(dir)) {}

bool PhotoFiles::safe(const QString& name)
{
    return !name.isEmpty() && name != QLatin1String(".") && name != QLatin1String("..") && !name.contains(QLatin1Char('/'))
           && !name.contains(QLatin1Char('\\')) && !name.contains(QLatin1Char('\0'));
}

QString PhotoFiles::path(const QString& catchId, const QString& version) const
{
    if (m_dir.isEmpty() || !safe(catchId) || !safe(version))
        return {};
    return m_dir + QLatin1Char('/') + catchId + QLatin1Char('/') + version + QStringLiteral(".jpg");
}

bool PhotoFiles::has(const QString& catchId, const QString& version) const
{
    const QString p = path(catchId, version);
    return !p.isEmpty() && QFileInfo::exists(p);
}

bool PhotoFiles::write(const QString& catchId, const QString& version, const QByteArray& jpeg)
{
    const QString p = path(catchId, version);
    if (p.isEmpty() || !QDir().mkpath(m_dir + QLatin1Char('/') + catchId))
        return false;
    QSaveFile f(p);
    if (!f.open(QIODevice::WriteOnly) || f.write(jpeg) != jpeg.size() || !f.commit())
        return false;
    const QString keep = version + QStringLiteral(".jpg");
    QDir d(m_dir + QLatin1Char('/') + catchId);
    for (const QString& name : d.entryList(QDir::Files | QDir::Hidden))
        if (name != keep)
            QFile::remove(d.filePath(name));
    return true;
}

void PhotoFiles::removeCatch(const QString& catchId)
{
    if (m_dir.isEmpty() || !safe(catchId))
        return;
    QDir d(m_dir + QLatin1Char('/') + catchId);
    if (!d.exists())
        return;
    for (const QString& name : d.entryList(QDir::Files | QDir::Hidden))
        QFile::remove(d.filePath(name));
    QDir(m_dir).rmdir(catchId); // not recursive: fails if something else is in it
}
