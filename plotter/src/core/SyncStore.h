#pragma once
#include "core/Catches.h"
#include "core/SyncCore.h"
#include "core/Tracks.h"
#include <QList>
#include <QString>
#include <QStringList>
#include <optional>

class Store;

// Sync state in plotter.db (schema 1.4.0): sync_state key/values, the per-catch and per-track sent
// marks, and the phone tracks in remote_track_points. Every write is one statement or one
// transaction, committed on return; a failed write is logged and returns false.
//
// sync_state keys: uid, lastCatchPull, lastTrackPull, clearedBefore. Values are TEXT (the pull
// cursors are exact RFC 3339 text, not ms).
class SyncStore {
public:
    explicit SyncStore(Store& store);

    QString value(const QString& key) const; // "" when unset
    bool setValue(const QString& key, const QString& v);

    // Catches with updated_at > synced_updated_at, or synced_updated_at NULL. Tombstones included.
    QList<Catch> pendingCatches();
    // Sets synced_updated_at = NULL so the row is pending again (a local win over an older remote copy must be
    // pushed back). False for an unknown id.
    bool markCatchUnsent(const QString& id);
    // Sets synced_updated_at = updatedAt only WHERE updated_at = updatedAt: false when the catch was
    // edited since (or is unknown), so it stays pending.
    bool markCatchSynced(const QString& id, qint64 updatedAt);
    // Upserts a catch that came from the account and sets synced_updated_at = c.updatedAt, so it is
    // not sent back. Unlike CatchStore::save it may turn a live row into a tombstone. When the local row
    // is already a tombstone and `c` is live it returns false and changes nothing: a tombstone never
    // comes back (wa-creel resolveCatch never applies a live remote over a local tombstone, so the
    // caller should not get here; this is the backstop).
    bool applyRemoteCatch(const Catch& c);
    // Account switch: deletes outright (no tombstone) every catch whose device_id is not deviceId.
    bool deleteCatchesNotFrom(const QString& deviceId);
    // Account switch: ids of the catches deleteCatchesNotFrom(deviceId) removes, plus any catch with a photo version.
    QStringList catchIdsToReset(const QString& deviceId);
    // Account switch: the remaining (boat) catches lose has_photo, photo_version and photo_removed, and every
    // photoTries:* and photoMiss:* key goes, in one transaction. Repeating it changes nothing.
    bool clearPhotoOfOwn(const QString& deviceId);
    // Account switch: every catch and every track becomes unsent.
    bool markAllUnsent();
    // Every row pendingCatches() returns (any device) plus track points not yet uploaded (the tracks
    // table holds only the boat's tracks).
    int pendingCount();

    QList<TrackInfo> tracksOldestFirst(); // by started, then id
    std::optional<double> uploadedTo(qint64 trackId);
    // The track's points with t > afterT, ordered by t ascending.
    QList<TrackPoint> pointsAfter(qint64 trackId, double afterT);
    bool setUploadedTo(qint64 trackId, double t);

    // Adds (replacing the same device and second), then keeps only the newest keepNewest points, in one transaction.
    bool addRemotePoints(const QList<RemotePoint>& pts, int keepNewest = 10000);
    QList<RemotePoint> remotePoints(); // by t ascending
    bool dropRemoteUpTo(qint64 tSec);  // deletes points with t <= tSec
    bool clearRemote();

private:
    bool run(const QString& sql, const QVariantList& args, int* affected = nullptr);
    Store& m_store;
};
