#pragma once
#include <QObject>

// Reports offline -> online changes of the network (spec 6.5), from Qt's
// QNetworkInformation reachability (the NetworkManager backend in the bundle).
class NetworkWatch : public QObject {
    Q_OBJECT
public:
    explicit NetworkWatch(QObject* parent = nullptr);

    // Loads a backend with the Reachability feature and takes the current state
    // as the starting state, without emitting. False (logged once) when none loads.
    bool start();
    // What the backend's reachabilityChanged feeds; public for tests.
    void setOnline(bool online);

signals:
    void cameOnline(); // only on offline -> online

private:
    bool m_online = false;
};
