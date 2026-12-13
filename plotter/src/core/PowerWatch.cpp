#include "PowerWatch.h"
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QtDebug>

namespace {
QString readTrimmed(const QString& path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return {};
    return QString::fromUtf8(f.readAll()).trimmed();
}
}

PowerWatch::PowerWatch(QString root, QObject* parent)
    : QObject(parent)
    , m_root(std::move(root))
{
    m_timer.setInterval(kPollMs);
    connect(&m_timer, &QTimer::timeout, this, &PowerWatch::poll);
}

bool PowerWatch::readOnPower(const QString& root)
{
    static bool logged = false;
    const QDir dir(root);
    if (!dir.exists() || !QFileInfo(root).isReadable()) {
        if (!logged) {
            logged = true;
            qInfo() << "PowerWatch: power supply root missing or unreadable, treating as battery:" << root;
        }
        return false;
    }
    bool anyBattery = false;
    for (const QString& name : dir.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        const QString base = root + "/" + name;
        const QString type = readTrimmed(base + "/type");
        if (type == QLatin1String("Battery"))
            anyBattery = true;
        else if (type == QLatin1String("Mains") && readTrimmed(base + "/online") == QLatin1String("1"))
            return true;
    }
    return !anyBattery;
}

void PowerWatch::start()
{
    poll();
    m_timer.start();
}

void PowerWatch::poll()
{
    const bool now = readOnPower(m_root);
    const bool changed = m_known && now != m_onPower;
    m_onPower = now;
    m_known = true;
    if (changed)
        emit onPowerChanged(now);
}
