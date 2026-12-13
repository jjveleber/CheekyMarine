#include "NetworkWatch.h"
#include <QNetworkInformation>
#include <QtDebug>

NetworkWatch::NetworkWatch(QObject* parent)
    : QObject(parent)
{
}

bool NetworkWatch::start()
{
    static bool logged = false;
    if (!QNetworkInformation::loadBackendByFeatures(QNetworkInformation::Feature::Reachability)) {
        if (!logged) {
            logged = true;
            qInfo() << "NetworkWatch: no network information backend with reachability; no sync on network up";
        }
        return false;
    }
    QNetworkInformation* info = QNetworkInformation::instance();
    m_online = info->reachability() == QNetworkInformation::Reachability::Online;
    connect(info, &QNetworkInformation::reachabilityChanged, this,
        [this](QNetworkInformation::Reachability r) { setOnline(r == QNetworkInformation::Reachability::Online); });
    qInfo() << "NetworkWatch: backend" << info->backendName() << "online" << m_online;
    return true;
}

void NetworkWatch::setOnline(bool online)
{
    const bool was = m_online;
    m_online = online;
    if (online && !was)
        emit cameOnline();
}
