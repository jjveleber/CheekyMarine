#include "core/SyncCore.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <QHash>

namespace {
constexpr int kChunkMax = 1000;
constexpr qint64 kGapSec = 300;

// Same rounding as JS Math.round(x * 1e5) / 1e5.
double round5(double x) { return std::floor(x * 1e5 + 0.5) / 1e5; }
}

Winner resolveCatch(const Catch& local, const Catch& remote)
{
    if (local.deleted && remote.deleted)
        return Winner::Same;
    if (local.deleted)
        return Winner::Local;
    if (remote.deleted)
        return Winner::Remote;
    if (local.updatedAt > remote.updatedAt)
        return Winner::Local;
    if (local.updatedAt < remote.updatedAt)
        return Winner::Remote;
    return Winner::Same;
}

QList<fs::Chunk> makeChunks(const QString& deviceId, const QList<TrackPoint>& points, qint64 afterSec)
{
    QList<std::array<double, 3>> fresh;
    qint64 prev = 0;
    for (const TrackPoint& p : points) {
        const qint64 sec = qint64(std::floor(p.t));
        if (sec <= afterSec)
            continue;
        if (!fresh.isEmpty() && sec == prev)
            continue;
        prev = sec;
        fresh.append({double(sec), round5(p.lat), round5(p.lon)});
    }
    QList<fs::Chunk> out;
    for (qsizetype i = 0; i < fresh.size(); i += kChunkMax) {
        fs::Chunk c;
        c.deviceId = deviceId;
        const qsizetype n = std::min<qsizetype>(kChunkMax, fresh.size() - i);
        c.points = fresh.mid(i, n);
        c.start = qint64(c.points.first()[0]);
        c.end = qint64(c.points.last()[0]);
        out.append(c);
    }
    return out;
}

QList<QList<LatLon>> phoneLines(const QList<RemotePoint>& points)
{
    QList<QString> order; // devices in first-seen order
    QHash<QString, QList<RemotePoint>> byDevice;
    for (const RemotePoint& p : points) {
        if (!byDevice.contains(p.deviceId))
            order.append(p.deviceId);
        byDevice[p.deviceId].append(p);
    }
    QList<QList<LatLon>> out;
    for (const QString& dev : order) {
        QList<RemotePoint>& pts = byDevice[dev];
        std::stable_sort(pts.begin(), pts.end(), [](const RemotePoint& a, const RemotePoint& b) { return a.t < b.t; });
        QList<LatLon> line;
        for (qsizetype i = 0; i < pts.size(); ++i) {
            if (i > 0 && pts[i].t - pts[i - 1].t > kGapSec) {
                if (line.size() > 1)
                    out.append(line);
                line.clear();
            }
            line.append({pts[i].lat, pts[i].lon});
        }
        if (line.size() > 1)
            out.append(line);
    }
    return out;
}
