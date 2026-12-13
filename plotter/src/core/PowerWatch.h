#pragma once
#include <QObject>
#include <QString>
#include <QTimer>

// Reports whether the boat computer is on wall power (spec 6.4), read from
// /sys/class/power_supply. Polls every kPollMs once started.
class PowerWatch : public QObject {
    Q_OBJECT
public:
    static constexpr int kPollMs = 30'000;
    explicit PowerWatch(QString root = QStringLiteral("/sys/class/power_supply"), QObject* parent = nullptr);

    // The 6.4 rule, one read: on power when any Mains supply is online; USB
    // supplies are ignored; no Battery supply at all counts as on power; a
    // missing or unreadable root counts as battery.
    static bool readOnPower(const QString& root);

    bool onPower() const { return m_onPower; }
    void start(); // reads now, then every kPollMs
    void poll(); // one read; emits onPowerChanged when the answer changed

signals:
    void onPowerChanged(bool onPower);

private:
    QString m_root;
    bool m_onPower = false;
    bool m_known = false;
    QTimer m_timer;
};
