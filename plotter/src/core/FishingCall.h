#pragma once
#include "core/CallData.h"
#include "core/CallDay.h"
#include "core/Fields.h"
#include <QDateTime>
#include <QHash>
#include <QJsonObject>
#include <QObject>
#include <QPointF>
#include <QSet>
#include <QTimer>
#include <QVariantMap>
#include <functional>
#include <optional>

class CallStore;
class Settings;
class VesselModel;

struct GeoBox {
    double south, west, north, east;
};
// The box around the four corners of a w x h view, each corner turned into a coordinate by
// toCoordinate (a rotated chart's box is larger than the view); none while the view is under 1 px.
std::optional<GeoBox> viewBox(double w, double h, const std::function<LatLon(QPointF)>& toCoordinate);

// The cached wa-creel call as the UI, the map and the slot fields read it (spec 6.3, 6.5, 6.6).
// The chosen time is one app-wide value; "at now" until choose or stepBy picks a step.
class FishingCall : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool hasCall READ hasCall NOTIFY changed)
    Q_PROPERTY(QDateTime generated READ generated NOTIFY changed) // the call's generated_at, invalid when none
    Q_PROPERTY(int step READ step NOTIFY timeChanged)            // chosen step in times, -1 when none
    Q_PROPERTY(QDateTime chosen READ chosen NOTIFY timeChanged)
    Q_PROPERTY(bool atNow READ atNow NOTIFY timeChanged)
    Q_PROPERTY(bool barOpen READ barOpen WRITE setBarOpen NOTIFY timeChanged) // false returns to now
    Q_PROPERTY(QVariantMap day READ day NOTIFY timeChanged)     // start, end, dawn, dusk (ms), tomorrow, nowIndex,
                                                               // steps: [{t, label, count, inCall}], lookingAt
    Q_PROPERTY(QString chip READ chip NOTIFY timeChanged)
    Q_PROPERTY(bool chipAlert READ chipAlert NOTIFY timeChanged) // stale, missing or no call for this time
public:
    FishingCall(CallStore& store, VesselModel& vessel, Settings& settings, std::function<QDateTime()> now,
                QObject* parent = nullptr);

    bool hasCall() const { return m_state.has_value(); }
    QDateTime generated() const { return m_state ? m_state->generatedAt : QDateTime(); }
    int step() const;
    QDateTime chosen() const;
    bool atNow() const { return !m_chosen.isValid(); }
    bool barOpen() const { return m_barOpen; }
    void setBarOpen(bool open);
    QVariantMap day() const;
    QString chip() const;
    bool chipAlert() const;

    void setCheckOffline(bool offline); // the last check found no network; true until a check says otherwise
    void reload();                                   // from the store; connect to CallFetcher::callChanged
    // The map's visible box: the day bar counts only areas whose box meets it (spec 6.5). Until the
    // first call every area counts. Signals timeChanged only when the set of areas in view changes.
    void setVisibleBounds(double south, double west, double north, double east);
    Q_INVOKABLE void choose(qint64 msSinceEpoch);    // snapped to 15 min, clamped to the day window
    Q_INVOKABLE void stepBy(int steps);
    Q_INVOKABLE void backToNow();
    Q_INVOKABLE QString areaAt(double lat, double lon) const;   // first containing area id, "" if none
    Q_INVOKABLE QString areaForSheet() const;                    // own ship's area, else nearest within 2 nm, else ""
    // title, subtitle, word, color, bottom, bait, depth, best, distance, strip: [color...], stripIndex.
    // Read again on timeChanged, so the distance can be up to a minute behind a moving boat.
    Q_INVOKABLE QVariantMap sheet(const QString& areaId) const;
    // Port of wa-creel modelStamp (state-model.js:174): {areaId, score, state, modelTime} for the first area
    // holding (lat, lon) at step floor15(now); modelTime is that step's time as ISO 8601 with its UTC offset.
    // Empty when there is no call, no containing area, no series for it, or no step covers now.
    // Never reads the chosen time.
    QJsonObject modelStamp(double lat, double lon, const QDateTime& now) const;
    Q_INVOKABLE QString areaName(const QString& id) const; // "" when the areas file has no such id
    QJsonObject areasGeoJson() const;   // features: geometry, properties {id, s: [score per step, -1 when none]}
    QString fieldValue(Field f) const;  // Area, Call, BottomSpeed
    QString fieldUnit(Field f) const;

signals:
    void changed();      // a new call loaded
    void timeChanged();  // chosen time, now tick, or vessel position moved fields

private:
    std::optional<LatLon> ownShip() const;
    DayWindow window() const;
    QList<QDateTime> daySteps(const DayWindow& w) const;
    QDateTime clampToDay(const QDateTime& t) const;
    void setChosen(const QDateTime& t);
    const CallArea* area(const QString& id) const;
    const CallArea* containing(LatLon p) const;
    const CallArea* nearest(LatLon p, double* meters) const;
    const CallSeries* series(const QString& id) const;
    int fieldStep() const;
    QString fieldsKey() const;
    void onVessel();
    std::optional<QSet<QString>> inViewIds() const;

    struct Box {
        double south, west, north, east;
    };

    CallStore& m_store;
    VesselModel& m_vessel;
    Settings& m_settings;
    std::function<QDateTime()> m_now;
    std::optional<CallState> m_state;
    QList<CallArea> m_areas;
    QList<Box> m_boxes;                // each area's ring box, in m_areas order, built on reload
    std::optional<Box> m_view;         // the map's visible box; none = every area is in view
    std::optional<QSet<QString>> m_inView; // ids whose box meets m_view
    bool m_checkOffline = true;
    QDateTime m_chosen; // invalid while at now
    bool m_barOpen = false;
    QString m_fieldsKey;
    // The last containing() answer: the fields ask for the same position four times per update.
    mutable std::optional<LatLon> m_containsAt;
    mutable const CallArea* m_contains = nullptr;
    QTimer m_tick;
};
