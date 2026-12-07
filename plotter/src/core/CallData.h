#pragma once
#include "core/Geo.h"
#include <QByteArray>
#include <QDateTime>
#include <QHash>
#include <QList>
#include <QString>
#include <QStringList>
#include <expected>

// wa-creel On Water call, as downloaded (spec 6.2, 6.3). Parsing only: the plotter uses the file's score and state.
struct CallArea {
    QString id, name, side;
    int depthMinFt = 0, depthMaxFt = 0;
    QList<LatLon> ring; // the Polygon's outer ring, GeoJSON order (lon, lat) converted to LatLon
    LatLon centroid{0, 0}; // centroid_lat, centroid_lon
};

struct CallSeries {
    QList<double> speedKt, fed, score;
    QStringList state; // fish, fair, marginal, none
};

struct CallState {
    QDateTime generatedAt;
    int stepMinutes = 15;
    QList<QDateTime> times; // with their UTC offsets as sent
    QStringList timeTexts;  // the same times as the file wrote them (the catch stamp's modelTime)
    bool stale = false;
    QHash<QString, CallSeries> series; // by area id
};

// Validates the state file only: times non-empty and evenly spaced by step_minutes, every area array times.size() long.
// Whether the ids exist in the areas file is checked by the caller.
std::expected<CallState, QString> parseCallState(const QByteArray& json);
std::expected<QList<CallArea>, QString> parseCallAreas(const QByteArray& geojson);
