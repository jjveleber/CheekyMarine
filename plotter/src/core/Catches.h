#pragma once
#include "core/Fields.h"
#include <QDateTime>
#include <QJsonObject>
#include <QList>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QVariantMap>
#include <functional>
#include <memory>
#include <optional>

class FishingCall;
class PhotoFiles;
class Settings;
class Store;
class VesselModel;

inline const QStringList kCatchSpecies{"Chinook", "Coho", "Chum", "Pink", "Sockeye", "Lingcod", "Halibut", "Other"};
inline const QStringList kCatchOutcomes{"retained", "released"};

// One row of the catches table (wa-creel field names and values; "" is stored as NULL).
struct Catch {
    QString id, time;                   // UUID v4 lower case; UTC "yyyy-MM-ddTHH:mm:ss.zzzZ" (Qt::ISODateWithMs)
    double lat = 0, lon = 0;
    std::optional<double> accuracy;     // always empty on the plotter (spec 6.2)
    QString species, outcome;           // "" is stored as NULL
    bool hasPhoto = false;
    QString photoVersion, photoRemoved; // "" is stored as NULL; carried unchanged
    QString deviceId;
    qint64 updatedAt = 0;               // epoch ms
    QJsonObject model;                  // empty is stored as NULL, else compact JSON
    bool deleted = false;
    bool operator==(const Catch&) const = default;
};

class CatchStore {
public:
    explicit CatchStore(Store& store);
    // INSERT ... ON CONFLICT(id) DO UPDATE ... WHERE catches.deleted = 0: one statement, committed on
    // return. False on a database error (logged, and put in `error` when given) or when the stored row
    // is a tombstone (it never comes back).
    bool save(const Catch& c, QString* error = nullptr);
    std::optional<Catch> get(const QString& id); // tombstones too
    QList<Catch> live();                          // deleted = 0, by time ascending

private:
    Store& m_store;
};

QJsonObject catchesGeoJson(const QList<Catch>& live); // a Point [lon, lat] per catch, properties {id}

class CatchLog : public QObject {
    Q_OBJECT
    Q_PROPERTY(QStringList speciesList READ speciesList CONSTANT)
    Q_PROPERTY(bool sheetOpen READ sheetOpen NOTIFY sheetOpenChanged)
public:
    // References outlive the log; `call` may be null (no stamps). Makes Settings::deviceId once
    // (QUuid, WithoutBraces) when it is "". Reads the live catches once.
    CatchLog(CatchStore& store, Settings& settings, VesselModel& vessel, const FishingCall* call,
             std::function<QDateTime()> now, QObject* parent = nullptr);
    QStringList speciesList() const { return kCatchSpecies; }
    QList<Catch> live() const { return m_live; }
    Q_INVOKABLE QString logCatch(); // the new id; "" with no vessel lat/lon or a failed write (nothing kept)
    // The folder of the phone's photos (PhotoFiles); "" (the default) means none. Set once at start.
    void setPhotoDir(const QString& dir);
    // {id, title, logged, position, area, species, outcome, photo}; {} for an unknown or deleted id.
    // photo is a file:// URL when the shown photo version's file is on disk, else "".
    Q_INVOKABLE QVariantMap info(const QString& id) const;
    Q_INVOKABLE bool setSpecies(const QString& id, const QString& species); // one of the list ("" is refused); also sets catchSpecies
    Q_INVOKABLE bool setOutcome(const QString& id, const QString& outcome); // "" clears
    Q_INVOKABLE bool remove(const QString& id);                             // tombstone
    Q_INVOKABLE QString newestId() const;                                   // "" when none
    // True while the catch sheet is open: sync holds so a half-filled catch is not pushed.
    // logCatch turns it on; QML turns it off on close.
    bool sheetOpen() const { return m_sheetOpen; }
    Q_INVOKABLE void setSheetOpen(bool open); // emits sheetOpenChanged only on a change
    // Re-reads the live catches from the store (after sync wrote to it) and emits catchesChanged,
    // never edited.
    void reload();

signals:
    void catchesChanged(); // after every committed create, edit or delete, and after reload()
    void sheetOpenChanged();
    void created(const QString& id); // after a logCatch write, before edited()
    void edited();         // after a create, edit or delete by the user (not after reload()): sync trigger

private:
    int indexOf(const QString& id) const;
    bool edit(const QString& id, const std::function<bool(Catch&)>& change); // false: unknown id or refused write

    CatchStore& m_store;
    Settings& m_settings;
    VesselModel& m_vessel;
    const FishingCall* m_call;
    std::function<QDateTime()> m_now;
    QList<Catch> m_live;
    bool m_sheetOpen = false;
    std::shared_ptr<PhotoFiles> m_photos; // null until setPhotoDir
};
