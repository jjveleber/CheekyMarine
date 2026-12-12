#pragma once
#include "core/Catches.h"
#include "core/Firestore.h"
#include "core/Geo.h"
#include "core/Tracks.h"
#include <QList>
#include <QString>

// Pure sync rules ported from wa-creel sync-core.js and track.js. No network, no database.
enum class Winner { Local, Remote, Same };

// Both deleted: Same. A deleted side wins. Else the higher updatedAt wins, equal is Same.
Winner resolveCatch(const Catch& local, const Catch& remote);

// Points with whole second > afterSec, a repeat of the previous whole second skipped, split at 1000.
// Times are floored to whole seconds, coordinates rounded to 5 decimals, id is <deviceId>-<startSec>.
QList<fs::Chunk> makeChunks(const QString& deviceId, const QList<TrackPoint>& points, qint64 afterSec);

struct RemotePoint {
    QString deviceId;
    qint64 t = 0; // epoch seconds
    double lat = 0, lon = 0;
};

// One list of lines per call: per device, sorted by t, split where the gap is > 300 s.
// A line of a single point is dropped (wa-creel segments()).
QList<QList<LatLon>> phoneLines(const QList<RemotePoint>& points);
