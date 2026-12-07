# Account Sync Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Sign the plotter in to the owner's wa-creel account with Google (device code), and sync catches both ways, download phone photos, upload the boat's tracks and show the phone's tracks, under wa-creel's rules unchanged.

**Architecture:** One new wa-creel HTTP function turns a Google ID token from an allowed account into an App Check token. In the plotter, pure C++ in `plottercore` maps records to Firestore REST documents and ports wa-creel's merge and chunk rules. `AccountSession` owns sign-in and the four tokens. `SyncEngine` runs wa-creel's pass order over an injectable `HttpClient`. Sync state lives in plotter.db (schema 1.4.0) and photos sit next to it on disk. QML adds an Account section in Settings, a photo on the catch sheet, and a "Phone tracks" row and line.

**Tech Stack:** Qt 6.5+ (Core, Network, Sql, Quick), C++23, Qt Test and QuickTest; wa-creel functions in Python 3.12 (firebase-functions 0.6.0, firebase-admin 7.7.0, google-auth), pytest; Firebase emulators (firebase CLI in wa-creel's `node_modules/.bin`).

**Spec:** `docs/superpowers/specs/2026-12-06-plotter-account-sync-design.md` (approved by the owner 2026-12-06). Read it before any task; "spec 6.x" below refers to its sections. The wa-creel sources it ports are in `~/projects/wa-creel`. Only Task 1 changes wa-creel, and only in its own worktree and branch.

## Global Constraints

- No GPL code or assets. No new third-party dependency in the plotter (Qt only). In wa-creel, only `google-auth` and `requests` may be added to `functions/requirements.txt`, and only if they are not already pulled in by firebase-admin.
- No em-dash anywhere: code, comments, UI copy, commit messages.
- US English in new text. Times in the UI use the 12-hour clock ("2:20 PM").
- Sizes in mm through `Units`, with a 12 mm control floor.
- No network in plotter unit tests: everything goes through `FakeHttpClient`. The emulator test (Task 14) talks only to localhost.
- `firestore.rules` and `storage.rules` never change.
- Every catch or chunk write carries `serverUpdatedAt` as a `REQUEST_TIME` field transform.
- A tombstone is written with exactly `id, deviceId, updatedAt, deleted: true` plus the transform.
- Request timeout is 20 s. Retry starts at 60 s and doubles to 900 s. The timer runs every 15 min. A catch edit triggers a pass 2 s later.
- Chunks hold at most 1000 points: whole seconds, coordinates rounded to 5 decimals, id `<deviceId>-<startSec>`. The account cap is 500000 points; trim 50 chunks per scan.
- Phone tracks: the first pull takes up to 10000 points, the store keeps the newest 10000, and lines split at a gap of more than 300 s.
- A photo 404 is retried for 20 passes per version.
- The device label is `CheekyMarine plotter`.
- `account.json` is written with mode 0600 and replaced atomically. Refresh tokens never go in plotter.db, in Settings, or in a log line.
- Commit attribution lines from the session's system reminder end every commit message.
- **Plotter branch:** `account-sync` from `account-sync-spec` (which holds the spec and this plan), in a worktree at `.worktrees/account-sync`. **wa-creel branch:** `plotter-app-check` from wa-creel `origin/main`, in a worktree. Follow wa-creel's `CLAUDE.md` worktree rules; wa-creel's main checkout has local changes that must not be touched.

## Review Focus

1. **Wi-Fi drops in the middle of a pass** (the hotspot fades on the way out of the marina). Nothing is half applied. A catch stays pending until its write is confirmed. A chunk whose reply was lost is not sent twice and does not skip points. The next pass carries on. Tests: Task 8 `lostReplyKeepsPending`, Task 10 `lostChunkReplyResumesAtEnd`.
2. **An edit on the plotter crosses a delete on the phone.** The delete wins on both devices, the pin goes, and the plotter does not retry forever. Test: Task 8 `editHitsRemoteTombstone`.
3. **The tablet is off for a week, then signs back in.** An expired App Check token or Firebase token refreshes on the first 401 without asking the owner. Only a revoked Google refresh token or an email off the allow list asks for a new sign-in. Tests: Task 6 `refreshOn401`, `revokedEndsSession`.
4. **The owner hits Clear on the phone while the boat is still recording.** Phone tracks before the cutoff go from the plotter. The boat's own tracks stay. Boat points before the cutoff are never sent. Test: Task 11 `clearKeepsBoatTracks`.
5. **The power is cut while a photo or `account.json` is being written.** A restart never sees a half file: no broken thumbnail and no unreadable account. Tests: Task 9 `partialPhotoIgnored`, Task 6 `accountFileAtomic`.

---

### Task 1: wa-creel `plotter_app_check` function and console runbook

**Files (in the wa-creel worktree):**
- Create: `functions/plotter_app_check.py`
- Modify: `functions/main.py` (register the HTTP function), `functions/requirements.txt` (only if needed)
- Create: `tests/functions/test_plotter_app_check.py`
- Modify: `PRODUCTION_SETUP.md` (new "Plotter sign-in" section after the Accounts runbook, around line 954)

**Interfaces:**
- Produces: `POST <function URL>` with body `{"idToken": "..."}`. It answers `200 {"token": str, "expiresAt": int ms}`, `400 {"error": "bad request"}`, or `403 {"error": "not allowed"}`.
- Produces (Python, pure): `plotter_token(body: dict, *, verify, exchange, allowed: set[str], audience: str, now_ms: int) -> tuple[int, dict]`.
  - `verify(token, audience)` returns the Google claims or raises `ValueError`.
  - `exchange()` returns `(token, ttl_seconds)`.

- [ ] **Step 1: Confirm the token call.** Check whether `firebase_admin.app_check` in 7.7.0 has `create_token`.
  - If it does not, the exchange signs an App Check custom token and POSTs it to `https://firebaseappcheck.googleapis.com/v1/projects/{projectNumber}/apps/{appId}:exchangeCustomToken`.
    - Sign it with the function's service account through `google.auth` IAM signing.
    - Claims: `iss` and `sub` the service account email, `aud` `https://firebaseappcheck.googleapis.com/google.firebase.appcheck.v1.TokenExchangeService`, `iat`, `exp` (+300 s), `app_id`, `ttl` `"3600s"`.
  - Check the current Firebase docs for each claim. Write what you confirmed in the module docstring.
- [ ] **Step 2: Write the failing tests** in `tests/functions/test_plotter_app_check.py`. Use fake `verify` and `exchange`.
  - `test_allowed_email_gets_token`: returns `200` with `{"token": "t", "expiresAt": now_ms + 3600_000}`.
  - `test_other_email_refused`: `403`.
  - `test_unverified_email_refused`: claims have `email_verified: False`, so `403`.
  - `test_bad_token_refused`: `verify` raises `ValueError`, so `403`.
  - `test_missing_id_token_is_bad_request`: `{}` gives `400`.
  - `test_allow_list_is_case_insensitive_and_trimmed`: `allowed` is parsed from `" A@x.com, b@y.com "`.
- [ ] **Step 3: Run** `pytest tests/functions/test_plotter_app_check.py --no-cov`. Expected: FAIL (module missing).
- [ ] **Step 4: Implement `plotter_token`, and `parse_allowed(s: str) -> set[str]`.** Register the function in `main.py`:
  - `@https_fn.on_request(region='us-west1')` `def plotter_app_check(req)`, POST only.
  - It reads `PLOTTER_ALLOWED_EMAILS`, `PLOTTER_TV_CLIENT_ID` and `PLOTTER_APP_ID` from the environment.
  - `verify` uses `google.oauth2.id_token.verify_oauth2_token`.
  - Log `{"event": "plotter_app_check", "ok": bool}` with no email and no token.
- [ ] **Step 5: Run** the new tests and the existing `pytest tests/functions --no-cov`. Expected: all PASS.
- [ ] **Step 6: Write the runbook in `PRODUCTION_SETUP.md`.** It holds the owner's console steps from spec 6.1, for staging first and then prod:
  1. Create the TV OAuth client.
  2. Publish the consent screen.
  3. Check the API key restrictions.
  4. Register the "CheekyMarine plotter" web app and set App Check's token lifetime to 1 h.
  5. Deploy with the three environment values.
  6. Give the function's service account `roles/iam.serviceAccountTokenCreator` on itself, if the IAM signer needs it.
- [ ] **Step 7: Commit, push the branch, open a wa-creel PR** titled "Plotter sign-in: App Check token function". The PR body names the CheekyMarine spec.

### Task 2: `HttpClient` with any method and a body

**Files:**
- Create: `plotter/src/core/HttpClient.h`, `plotter/src/core/HttpClient.cpp`, `plotter/tests/FakeHttpClient.h`
- Modify: `plotter/src/core/CallFetcher.cpp` (use the shared `isOfflineError`; no other change), `plotter/CMakeLists.txt`
- Test: `plotter/tests/tst_httpclient.cpp`

**Interfaces:**
- Produces:
```cpp
struct HttpRequest { QByteArray method; QUrl url; QHash<QByteArray, QByteArray> headers; QByteArray body; };
class HttpClient { public: virtual ~HttpClient() = default;
    virtual void send(const HttpRequest& req, std::function<void(HttpGetter::Reply)> done) = 0; };
class QtHttpClient : public HttpClient { /* QNetworkAccessManager::sendCustomRequest, 20 s transfer timeout */ };
bool isOfflineError(QNetworkReply::NetworkError e); // moved from CallFetcher.cpp unchanged
// tests/FakeHttpClient.h: scripted replies matched by method + URL prefix, in order; records every request.
class FakeHttpClient : public HttpClient { public:
    void expect(QByteArray method, QString urlPrefix, HttpGetter::Reply reply);
    QList<HttpRequest> sent; bool allUsed() const; };
```

- [ ] **Step 1: Write failing tests in `tst_httpclient.cpp`.**
  - `fakeMatchesInOrder`: two `POST` expectations on the same prefix answer in order.
  - `fakeUnexpectedFails`: an unscripted request gets `Reply{error: "unexpected"}`, and `allUsed()` stays true for the scripted ones.
  - `fakeRecordsBody`: the body and headers are kept in `sent`.
- [ ] **Step 2: Run** `ctest -R tst_httpclient`. Expected: FAIL (does not build).
- [ ] **Step 3: Implement `QtHttpClient`, `FakeHttpClient` and `isOfflineError`.** Map the reply the same way `QtHttpGetter` does, so a non-2xx status is an answer and not an error.
- [ ] **Step 4: Run** `ctest -R "tst_httpclient|tst_callfetcher"`. Expected: PASS.
- [ ] **Step 5: Commit** `feat(plotter): HttpClient for sync requests`.

### Task 3: Firestore REST mapping

**Files:**
- Create: `plotter/src/core/Firestore.h`, `plotter/src/core/Firestore.cpp`
- Test: `plotter/tests/tst_firestore.cpp`

**Interfaces:**
- Consumes: `Catch` (`core/Catches.h`).
- Produces (namespace `fs`):
```cpp
struct Chunk { QString deviceId; qint64 start = 0, end = 0; QList<std::array<double, 3>> points; // [tSec, lat, lon]
    QString id() const; /* deviceId + "-" + start */ };
QJsonObject catchFields(const Catch& c);        // live catch, every REMOTE_FIELDS key, NULL as nullValue, deleted false
QJsonObject tombstoneFields(const Catch& c);    // exactly id, deviceId, updatedAt, deleted true
std::optional<Catch> catchFromDoc(const QJsonObject& doc, qint64* serverMs); // a document from GET or runQuery
QJsonObject chunkFields(const Chunk& c);
std::optional<Chunk> chunkFromDoc(const QJsonObject& doc, qint64* serverMs);
QJsonObject updateWrite(const QString& docName, const QJsonObject& fields, bool serverTime,
                        std::optional<bool> mustExist = {}); // a commit "writes" entry; serverTime adds the REQUEST_TIME transform
QJsonObject incrementWrite(const QString& docName, const QString& field, qint64 by);
QJsonObject sinceQuery(const QString& collection, qint64 afterMs, int limit); // runQuery body, where serverUpdatedAt > after, ordered asc
QString timestampText(qint64 ms); qint64 timestampMs(const QString& rfc3339);
}
```
- Typing:
  - `updatedAt`, `start`, `end`, `n`, and the `tSec` items in `points` are `integerValue`.
  - `lat`, `lon`, `accuracy`, `model.score`, and the point coordinates are `doubleValue`.
  - On decode, either number type is accepted for any number.

- [ ] **Step 1: Write failing tests.**
  - `liveCatchRoundTrip`: a full `Catch` with a model goes to `catchFields`, then into a doc, then back through `catchFromDoc`, and compares equal.
  - `nullsAreNullValue`: an empty species gives `{"nullValue": null}`.
  - `tombstoneHasOnlyRuleKeys`: the keys are exactly `{id, deviceId, updatedAt, deleted}` (the transform is added by `updateWrite`).
  - `photoRemovedCarried`: a stored `photoRemoved` is sent unchanged.
  - `integerTyping`: `updatedAt` is `integerValue` as a string, and `lat` 48.0 is `doubleValue`.
  - `chunkFieldsShape`: `n == points.size()`, and the flat `points` holds 3 x n items.
  - `phoneDocDecodes`: a fixture doc as the phone writes it decodes, with `serverUpdatedAt` returned in ms. Copy the fixture shape from wa-creel `tests/firebase` or the emulator.
  - `updateWriteTransform`: `serverTime` adds `updateTransforms: [{fieldPath: "serverUpdatedAt", setToServerValue: "REQUEST_TIME"}]`, and `mustExist=false` adds `currentDocument: {exists: false}`.
  - `sinceQueryBody`: the field filter uses `GREATER_THAN` with a `timestampValue`, and the order is `ASCENDING`.
- [ ] **Step 2: Run** `ctest -R tst_firestore`. Expected: FAIL.
- [ ] **Step 3: Implement** in `Firestore.cpp`. The full document name is `projects/{p}/databases/(default)/documents/users/{uid}/...`; callers pass it in.
- [ ] **Step 4: Run** `ctest -R tst_firestore`. Expected: PASS.
- [ ] **Step 5: Commit** `feat(plotter): Firestore REST mapping for catches and chunks`.

### Task 4: Sync rules (port of `sync-core.js`)

**Files:**
- Create: `plotter/src/core/SyncCore.h`, `plotter/src/core/SyncCore.cpp`
- Test: `plotter/tests/tst_synccore.cpp`

**Interfaces:**
- Consumes: `fs::Chunk`, `TrackPoint`, `Catch`.
- Produces:
```cpp
enum class Winner { Local, Remote, Same };
Winner resolveCatch(const Catch& local, const Catch& remote); // both deleted Same; a deleted side wins; else higher updatedAt; else Same
// Points with whole second > afterSec, a repeat of the previous whole second skipped, split at 1000.
QList<fs::Chunk> makeChunks(const QString& deviceId, const QList<TrackPoint>& points, qint64 afterSec);
struct RemotePoint { QString deviceId; qint64 t = 0; double lat = 0, lon = 0; };
QList<QList<LatLon>> phoneLines(const QList<RemotePoint>& points); // per device, split where the gap is > 300 s, sorted by t
```

- [ ] **Step 1: Write failing tests.**
  - `resolveTable`: port every case of wa-creel's `static/js/on-water/sync-core.test.js` for `resolveCatch`.
  - `chunksSplitAt1000`: 2500 points give chunks of 1000, 1000 and 500, with the right ids.
  - `chunksRoundAndFloor`: t 100.9 gives 100, and lat 47.1234567 gives 47.12346.
  - `chunksSkipSameSecond`: points at 100.1 and 100.7 give one point.
  - `chunksAfter`: nothing at or before `afterSec`.
  - `phoneLinesSplitOnGap`: a 301 s gap gives two lines, and 300 s gives one.
  - `phoneLinesPerDevice`: two devices never join.
- [ ] **Step 2: Run** `ctest -R tst_synccore`. Expected: FAIL.
- [ ] **Step 3: Implement.**
- [ ] **Step 4: Run** `ctest -R tst_synccore`. Expected: PASS.
- [ ] **Step 5: Commit** `feat(plotter): sync merge and chunk rules from wa-creel`.

### Task 5: Schema 1.4.0 and `SyncStore`

**Files:**
- Modify: `plotter/src/core/Store.h` (`kSchemaVersion{1, 4, 0}`), `plotter/src/core/Store.cpp` (new migration after 1.3.0)
- Modify: `plotter/src/core/Catches.h/.cpp` (`CatchLog::reload()` slot, `edited()` signal)
- Create: `plotter/src/core/SyncStore.h`, `plotter/src/core/SyncStore.cpp`
- Test: `plotter/tests/tst_syncstore.cpp`; extend `plotter/tests/tst_store.cpp` (migration from 1.3.0) and `tst_catches.cpp`

**Interfaces:**
- Migration 1.4.0:
  - `ALTER TABLE catches ADD COLUMN synced_updated_at INTEGER`
  - `ALTER TABLE tracks ADD COLUMN uploaded_to REAL`
  - `CREATE TABLE sync_state(key TEXT PRIMARY KEY, value TEXT NOT NULL)`
  - `CREATE TABLE remote_track_points(device_id TEXT NOT NULL, t INTEGER NOT NULL, lat REAL NOT NULL, lon REAL NOT NULL, PRIMARY KEY(device_id, t))`
- Produces:
```cpp
class SyncStore { public: explicit SyncStore(Store& store);
    QString value(const QString& key) const; bool setValue(const QString& key, const QString& v); // keys: uid, lastCatchPull, lastTrackPull, clearedBefore
    QList<Catch> pendingCatches();                        // updated_at > synced_updated_at or NULL, tombstones included
    bool markCatchSynced(const QString& id, qint64 updatedAt); // only WHERE updated_at = ?; false when edited meanwhile
    bool applyRemoteCatch(const Catch& c);                // upsert, tombstone allowed over live, synced_updated_at = c.updatedAt
    bool deleteCatchesNotFrom(const QString& deviceId);   // account switch: rows from other devices, no tombstone
    bool markAllUnsent();                                 // synced_updated_at = NULL, uploaded_to = NULL
    int pendingCount(const QString& deviceId);            // pending catches + unsent boat track points
    QList<TrackInfo> tracksOldestFirst(); std::optional<double> uploadedTo(qint64 trackId);
    QList<TrackPoint> pointsAfter(qint64 trackId, double afterT); bool setUploadedTo(qint64 trackId, double t);
    bool addRemotePoints(const QList<RemotePoint>& pts, int keepNewest = 10000);
    QList<RemotePoint> remotePoints(); bool dropRemoteUpTo(qint64 tSec); bool clearRemote();
};
// CatchLog: emits edited() after logCatch/setSpecies/setOutcome/remove (not after reload); reload() re-reads live and emits catchesChanged.
```

- [ ] **Step 1: Write failing tests.**
  - `tst_store` `migrates130to140`: a 1.3.0 file with one catch and one track opens at 1.4.0, with its rows kept and the new columns NULL.
  - `tst_syncstore`:
    - `pendingAndMark`: a new catch is pending. `markCatchSynced` with its `updatedAt` clears it. A second edit makes it pending again. `markCatchSynced` with the old value returns false.
    - `remoteTombstoneOverLive`: it is applied, and `CatchStore::get` shows deleted.
    - `remoteCapKeepsNewest`: 10005 points keep the newest 10000.
    - `dropRemoteUpTo`.
    - `pendingCountCounts`.
    - `deleteCatchesNotFrom`.
  - `tst_catches` `editedOnlyOnUserEdits`: `reload()` emits `catchesChanged` but not `edited`.
- [ ] **Step 2: Run** `ctest -R "tst_store|tst_syncstore|tst_catches"`. Expected: FAIL.
- [ ] **Step 3: Implement.** Each write is one statement or one transaction.
- [ ] **Step 4: Run** the same ctest line. Expected: PASS.
- [ ] **Step 5: Commit** `feat(plotter): sync state in plotter.db (schema 1.4.0)`.

### Task 6: Account targets and `AccountSession`

**Files:**
- Create: `plotter/src/core/AccountTargets.h`, `plotter/src/core/AccountSession.h`, `plotter/src/core/AccountSession.cpp`
- Modify: `plotter/src/core/Settings.h/.cpp` (`accountProject`, default `"wa-creel"`; `phoneTracksVisible`, default true)
- Test: `plotter/tests/tst_accountsession.cpp`

**Interfaces:**
- Consumes: `HttpClient`.
- Produces:
```cpp
struct AccountTarget { QString projectId, projectNumber, apiKey, bucket, appId, tvClientId, tvClientSecret, functionUrl; };
const AccountTarget* accountTarget(const QString& project); // "wa-creel", "wa-creel-staging"; nullptr otherwise
class AccountSession : public QObject { Q_OBJECT
    Q_PROPERTY(QString state READ state NOTIFY changed)      // "signedOut", "waitingForCode", "signedIn"
    Q_PROPERTY(QString email READ email NOTIFY changed)
    Q_PROPERTY(QString userCode READ userCode NOTIFY changed)
    Q_PROPERTY(QString verificationUrl READ verificationUrl NOTIFY changed)
    Q_PROPERTY(QString message READ message NOTIFY changed)  // "", "Code expired. Sign in again.", "Sign-in expired. Sign in again.", "This account is not allowed."
public:
    AccountSession(HttpClient& http, QString accountFile, std::function<qint64()> nowMs, QObject* parent = nullptr);
    void setTarget(const AccountTarget* t);  // signs out first when signed in and the target changes
    Q_INVOKABLE void signIn(); Q_INVOKABLE void cancelSignIn();
    void signOut();                          // deletes accountFile, keeps all data
    QString uid() const;
    // Calls back with the two headers ("authorization", "x-firebase-appcheck"), refreshing first when a token
    // expires within 300 s; with {} when the session ended. A 401 from a sync call: call invalidate() then retry once.
    void withHeaders(std::function<void(QHash<QByteArray, QByteArray>)> use); void invalidate();
signals: void changed(); void signedIn(QString uid); void signedOut(); };
```
- Fixed values:
  - Device code: `POST https://oauth2.googleapis.com/device/code` with `client_id`, `scope=openid email`.
  - Poll `https://oauth2.googleapis.com/token` with `grant_type=urn:ietf:params:oauth:grant-type:device_code` at the returned interval. On `slow_down`, add 5 s. On `expired_token`, show the "Code expired" message.
  - Then POST the function with `{"idToken"}`.
  - Then `https://identitytoolkit.googleapis.com/v1/accounts:signInWithIdp?key=<apiKey>` with `X-Firebase-AppCheck` and body `{"postBody": "id_token=<t>&providerId=google.com", "requestUri": "http://localhost", "returnSecureToken": true}`.
  - Firebase refresh: `https://securetoken.googleapis.com/v1/token?key=<apiKey>` with `grant_type=refresh_token`, also sending the App Check header.
  - Google refresh: the token endpoint with `grant_type=refresh_token`.
- `account.json` is `{project, uid, email, googleRefresh, firebaseRefresh}`. Write it with `QSaveFile`, then `setPermissions(ReadOwner|WriteOwner)` before `commit()`.

- [ ] **Step 1: Write failing tests** against a scripted `FakeHttpClient` and a fake clock.
  - `deviceFlowHappyPath`: the states go signedOut, waitingForCode (with userCode and url), signedIn. `uid` and `email` are set and `account.json` exists.
  - `codeExpires`.
  - `slowDownBacksOff`.
  - `notAllowedMessage`: the function answers 403.
  - `accountFileMode0600`.
  - `accountFileAtomic`: a leftover temp file from a cut write is ignored, and the old file still loads.
  - `restoresOnStart`: a new session on the same file is signedIn without network, and the first `withHeaders` refreshes.
  - `refreshBeforeExpiry`: at 1 h minus 299 s, a refresh happens before the callback.
  - `refreshOn401`: `invalidate()` then `withHeaders` refreshes both tokens.
  - `revokedEndsSession`: Google answers `invalid_grant`, so the state is signedOut with the "Sign-in expired" message.
  - `signOutKeepsNothingSecret`: the file is gone and the tokens are cleared.
  - `targetChangeSignsOut`.
  - `noTokenInLogs`: capture `qInstallMessageHandler` across the happy path and assert no refresh token or ID token text appears.
- [ ] **Step 2: Run** `ctest -R tst_accountsession`. Expected: FAIL.
- [ ] **Step 3: Implement.**
  - `AccountTargets.h` holds a constexpr table.
    - From wa-creel `static/js/firebase-config.js`: the project ids, buckets and API keys.
    - From the owner's console steps: `appId`, `tvClientId`, `tvClientSecret`, `functionUrl` and `projectNumber`. Until then these are empty strings, and `signIn()` with an empty `tvClientId` sets the message "Account sign-in is not set up in this build." and stays signedOut.
  - Settings `accountProject` change calls `setTarget`.
- [ ] **Step 4: Run** `ctest -R "tst_accountsession|tst_settings"`. Expected: PASS.
- [ ] **Step 5: Commit** `feat(plotter): Google device sign-in and account tokens`.

### Task 7: `SyncEngine` pass loop, user and device touch

**Files:**
- Create: `plotter/src/core/SyncEngine.h`, `plotter/src/core/SyncEngine.cpp`
- Test: `plotter/tests/tst_syncengine.cpp` (grows in Tasks 8 to 12)

**Interfaces:**
- Consumes: `AccountSession`, `HttpClient`, `SyncStore`, `CatchStore`, `CatchLog`, `TrackStore`, `Settings`, `fs::*`, `SyncCore`.
- Produces:
```cpp
class SyncEngine : public QObject { Q_OBJECT
    Q_PROPERTY(bool running READ running NOTIFY statusChanged)
    Q_PROPERTY(QString status READ status NOTIFY statusChanged)        // "Last sync: 2:20 PM", "Offline", or the last error in plain words
    Q_PROPERTY(int pending READ pending NOTIFY statusChanged)
public:
    SyncEngine(AccountSession& account, HttpClient& http, SyncStore& sync, CatchStore& catches, CatchLog& log,
               TrackStore& tracks, Settings& settings, QString photoDir, std::function<qint64()> nowMs,
               QObject* parent = nullptr);
    Q_INVOKABLE void syncNow();
    void schedule(int delayMs);   // coalesces; a trigger during a pass queues exactly one more
signals: void statusChanged(); void phoneTracksChanged(); void photosChanged(); };
```
- Steps run in the order of spec 6.2, each as a member taking a continuation.
  - A failed touch ends the pass. A failure in a later step is recorded and the pass moves on.
  - Offline ends the pass with status "Offline" and no backoff growth.
- Triggers:
  - `AccountSession::signedIn` runs a pass now.
  - The 15 min timer.
  - `CatchLog::edited` schedules a pass in 2000 ms.
  - Failure retries run 60 s, then 120 s, and so on, up to 900 s.
- The user doc touch: GET the doc. On 404, commit `createdAt`, `lastSeenAt`, `trackPointCount: 0` and `trackClearedBefore: 0`. Otherwise PATCH with `updateMask=lastSeenAt`. Keep the `trackClearedBefore` it read for Task 11.
- The device doc touch happens once per engine lifetime. PATCH `lastSeen` with the mask. On first sight, also set `firstSeen` and `label` = `CheekyMarine plotter`.

- [ ] **Step 1: Write failing tests.**
  - `passOrder`: the requests go in the order user, device, catches pull, then the rest. Later steps are scripted as empty answers.
  - `deviceTouchedOncePerRun`.
  - `newUserDocGetsDefaults`.
  - `touchFailEndsPass`.
  - `laterStepFailureContinues`: a 403 on the photo step still sends the track chunk.
  - `offlineNoBackoffGrowth`.
  - `backoffDoubles`: the delays are 60, 120, 240, 480, 900, 900 s.
  - `editDebounce`: three edits within 2 s give one pass.
  - `queuedDuringPass`.
  - `statusTwelveHour`: a pass at 14:20 local says "Last sync: 2:20 PM".
  - `notSignedInDoesNothing`.
- [ ] **Step 2: Run** `ctest -R tst_syncengine`. Expected: FAIL.
- [ ] **Step 3: Implement.**
- [ ] **Step 4: Run** `ctest -R tst_syncengine`. Expected: PASS.
- [ ] **Step 5: Commit** `feat(plotter): sync pass loop with wa-creel's order and backoff`.

### Task 8: Catch pull and push

**Files:**
- Modify: `plotter/src/core/SyncEngine.cpp`
- Test: `plotter/tests/tst_syncengine.cpp`

**Interfaces:** spec 6.3, built on Tasks 3, 4 and 5.
- **Pull:**
  - `POST .../documents/users/{uid}:runQuery` with `fs::sinceQuery("catches", lastCatchPull, 300)`, paged until a page comes back short.
  - Each doc is merged with `resolveCatch`. When the remote wins, `applyRemoteCatch`.
  - `photoRemoved` is applied whichever side wins; when it equals the local `photo_version`, clear that version and delete its file.
  - Set `lastCatchPull` to the max `serverUpdatedAt`, then call `CatchLog::reload()`.
- **Push:**
  - Each pending catch is one `commit` with `fs::updateWrite(name, catchFields|tombstoneFields, true)`.
  - On 200, call `markCatchSynced`.
  - On 403, GET the doc. When it is a tombstone, `applyRemoteCatch` it and reload. Otherwise log the id and keep it pending.

- [ ] **Step 1: Write failing tests.**
  - `pullAppliesNewer`.
  - `pullKeepsNewerLocal`: the local row stays pending.
  - `pullTombstoneHidesPin`: `CatchLog::live()` loses it.
  - `pullCursorMoves`.
  - `photoRemovedApplied`.
  - `pushLiveAndTombstone`: check the exact write bodies.
  - `editDuringPushStaysPending`.
  - `editHitsRemoteTombstone`: a 403, then the GET returns a tombstone, so the local row is a tombstone and no longer pending.
  - `otherRefusalStaysPending`.
  - `lostReplyKeepsPending`: the commit gets an offline error, so the next pass sends it again.
  - `firstSignInUploadsAll`.
- [ ] **Step 2: Run** `ctest -R tst_syncengine`. Expected: the new cases FAIL.
- [ ] **Step 3: Implement.**
- [ ] **Step 4: Run** `ctest -R tst_syncengine`. Expected: PASS.
- [ ] **Step 5: Commit** `feat(plotter): catches sync both ways`.

### Task 9: Photo download and the catch sheet photo

**Files:**
- Create: `plotter/src/core/PhotoFiles.h`, `plotter/src/core/PhotoFiles.cpp`
- Modify: `plotter/src/core/SyncEngine.cpp`, `plotter/src/core/Catches.h/.cpp` (`setPhotoDir`, `info()` adds `photo`), `plotter/qml/CatchSheet.qml`
- Test: `plotter/tests/tst_photofiles.cpp`, `tst_syncengine.cpp`, `tst_catches.cpp`, `plotter/tests/qml/tst_pages.qml`

**Interfaces:**
```cpp
class PhotoFiles { public: explicit PhotoFiles(QString dir);
    QString path(const QString& catchId, const QString& version) const; // <dir>/<catchId>/<version>.jpg
    bool has(const QString& catchId, const QString& version) const;
    bool write(const QString& catchId, const QString& version, const QByteArray& jpeg); // QSaveFile; removes the catch's other files after
    void removeCatch(const QString& catchId); };
// CatchLog::info(id) gains "photo": a file:// URL when the shown version's file exists, else "".
```
- Fetch:
  - `GET https://firebasestorage.googleapis.com/v0/b/<bucket>/o/<percent-encoded path>?alt=media` with both headers.
  - Try counts are kept in `sync_state` under the key `photoTries:<catchId>:<version>`. Stop at 20.
  - A body that is not a JPEG (no `FF D8` start) is not written.
- Sheet:
  - A photo area at the top of the first page, only when `info.photo` is not "". It is 30 mm tall and keeps its aspect.
  - A tap opens a full-screen view, and a tap closes it.

- [ ] **Step 1: Write failing tests.**
  - `tst_photofiles`:
    - `writeThenHas`.
    - `partialPhotoIgnored`: a leftover `.jpg.XXXX` temp file is not reported by `has`.
    - `newVersionRemovesOld`.
  - `tst_syncengine`:
    - `fetchesShownVersion`.
    - `notFoundRetries20`: the 21st pass sends no request.
    - `deletedCatchRemovesFiles`.
    - `notJpegIgnored`.
  - `tst_catches` `infoPhotoUrl`.
  - `tst_pages.qml` `catchSheetPhoto`: an info with a photo shows the image item, and one without it takes no height.
- [ ] **Step 2: Run** `ctest -R "tst_photofiles|tst_syncengine|tst_catches|tst_qml"`. Expected: the new cases FAIL.
- [ ] **Step 3: Implement.**
- [ ] **Step 4: Run** the same ctest line. Expected: PASS.
- [ ] **Step 5: Commit** `feat(plotter): phone photos on the catch sheet`.

### Task 10: Boat track upload and the account cap

**Files:**
- Modify: `plotter/src/core/SyncEngine.cpp`
- Test: `plotter/tests/tst_syncengine.cpp`

**Interfaces:** spec 6.5.
- For each track, oldest first:
  - `afterSec` = floor(max(`uploaded_to`, `clearedBefore`/1000)).
  - Build the chunks with `makeChunks`.
  - Each chunk is one `commit`: `fs::updateWrite(chunkName, chunkFields, true, false)` plus `fs::incrementWrite(userDoc, "trackPointCount", n)`.
  - On 200, `setUploadedTo(end)`.
  - On a failed precondition (`409`, or `400 FAILED_PRECONDITION`), GET the chunk, then `setUploadedTo(existing.end)` and rebuild from there in the same pass.
- The active track's buffered points are not in the store, so they wait for a later pass on their own.
- Cap: when the `trackPointCount` read in the user touch, plus what was sent, is over 500000:
  - `runQuery` the oldest 50 chunks by `start` (all devices).
  - Delete them in one `commit` with a matching negative `incrementWrite`, until under.

- [ ] **Step 1: Write failing tests.**
  - `uploadsInChunks`: 2500 stored points give 3 commits with the counts.
  - `resumesFromUploadedTo`.
  - `skipsBeforeCleared`.
  - `lostChunkReplyResumesAtEnd`: the first commit's reply is lost. The next pass gets a precondition failure, then a GET with `end` = the 200th point, then a new chunk from point 201.
  - `capTrimsOldest`.
  - `localDeleteNoRemoteCall`: `TracksController::remove` sends nothing.
- [ ] **Step 2: Run** `ctest -R tst_syncengine`. Expected: the new cases FAIL.
- [ ] **Step 3: Implement.**
- [ ] **Step 4: Run** `ctest -R tst_syncengine`. Expected: PASS.
- [ ] **Step 5: Commit** `feat(plotter): upload the boat's tracks to the account`.

### Task 11: Phone tracks pull and Clear

**Files:**
- Modify: `plotter/src/core/SyncEngine.cpp`
- Test: `plotter/tests/tst_syncengine.cpp`

**Interfaces:** spec 6.6.
- **First pull** (`lastTrackPull` empty): `runQuery` on `trackChunks` ordered by `serverUpdatedAt` descending, pages of 50, until 10000 points from other devices.
- **Later pulls:** `fs::sinceQuery("trackChunks", lastTrackPull, 50)`, paged.
- Chunks whose `deviceId` is this device are skipped. Points at or before `clearedBefore` are skipped. The rest go into `addRemotePoints`.
- **Clear:** when the user doc's `trackClearedBefore` is greater than the stored `clearedBefore`:
  - `dropRemoteUpTo(cutoff/1000)` and store the new cutoff.
  - Never touch `tracks` or `track_points`.
- Emit `phoneTracksChanged` when anything changed.

- [ ] **Step 1: Write failing tests.**
  - `firstPullStopsAt10000`.
  - `ownChunksSkipped`.
  - `laterPullUsesCursor`.
  - `clearKeepsBoatTracks`: after a Clear, the remote points before the cutoff are gone, `TrackStore::list()` is unchanged, and the next upload skips the boat points before the cutoff.
- [ ] **Step 2: Run** `ctest -R tst_syncengine`. Expected: the new cases FAIL.
- [ ] **Step 3: Implement.**
- [ ] **Step 4: Run** `ctest -R tst_syncengine`. Expected: PASS.
- [ ] **Step 5: Commit** `feat(plotter): pull the phone's tracks and honor Clear`.

### Task 12: Sign out, account switch, pending count

**Files:**
- Modify: `plotter/src/core/SyncEngine.h/.cpp`
- Test: `plotter/tests/tst_syncengine.cpp`

**Interfaces:**
- `Q_INVOKABLE int pendingForSignOut()` returns `SyncStore::pendingCount(deviceId)`.
- On `AccountSession::signedIn(uid)`, when the stored `sync_state.uid` is set and differs:
  - `deleteCatchesNotFrom(deviceId)`, `clearRemote()`, then remove the photo dir's contents through `PhotoFiles::removeCatch` for each catch that had one (no `rm -rf` of a computed path).
  - `markAllUnsent()`, then clear `lastCatchPull`, `lastTrackPull` and `clearedBefore`.
  - Store the new uid, then call `CatchLog::reload()`.
- On `signedOut`: stop the timer, keep every row, and set status "".

- [ ] **Step 1: Write failing tests.**
  - `signOutKeepsData`.
  - `sameUidKeepsCursors`.
  - `otherUidResets`: the phone catches are gone, the boat catches are pending, and the remote points are cleared.
  - `pendingForSignOutCounts`.
- [ ] **Step 2: Run** `ctest -R tst_syncengine`. Expected: the new cases FAIL.
- [ ] **Step 3: Implement.**
- [ ] **Step 4: Run** `ctest -R tst_syncengine`. Expected: PASS.
- [ ] **Step 5: Commit** `feat(plotter): sign out keeps the boat's data; account switch reset`.

### Task 13: UI: Account section, phone tracks on chart and Tracks page, app wiring

**Files:**
- Modify: `plotter/qml/SettingsPage.qml` (Account section after "Fishing call"), `plotter/qml/TracksPage.qml`
- Modify: `plotter/src/core/Overlays.h` (`kPhoneTracksSource = "cm-tracks-phone"`), `plotter/src/core/ChartController.h/.cpp` (`setPhoneTracks(const QList<QList<LatLon>>&)`, layer `cm-tracks-phone-line` added like `cm-tracks-line` at `ChartController.cpp:75`, visibility from `Settings::phoneTracksVisible`)
- Modify: `plotter/src/core/PaletteController.cpp` or the style source for the second color, day and night
- Modify: `plotter/src/app/main.cpp` (construct `QtHttpClient`, `AccountSession`, `SyncStore`, `SyncEngine`; photo dir `<AppDataLocation>/photos`; `account.json` in `AppDataLocation`; context properties `account`, `sync`; connect `phoneTracksChanged` to `chart.setPhoneTracks(phoneLines(sync.remotePoints()))`)
- Test: `plotter/tests/tst_chartcontroller.cpp`, `plotter/tests/qml/tst_pages.qml`

**Interfaces:**
- The Account section, by state:
  - signedOut: `Account` with a **Sign in** button, and `account.message` under it when it is not "".
  - waitingForCode: `Go to <verificationUrl> and enter` with `userCode` in large type (at least 8 mm cap height), and **Cancel**.
  - signedIn: `Signed in as <email>`, `sync.status`, `N items waiting` when `sync.pending` > 0, **Sync now** and **Sign out**.
- Sign out confirm, when pending > 0: "N items haven't synced yet. Sign out anyway?" with **Sign out** and **Cancel**. Use "1 item hasn't synced yet." for one.
- Staging: a long press (1 s) on the "Account" header opens a two-choice list, `wa-creel` and `wa-creel-staging`, bound to `settings.accountProject`.
- Tracks page: a first row "Phone tracks" with the point count and time span when there are remote points, and Show or Hide bound to `settings.phoneTracksVisible`. No Delete button.

- [ ] **Step 1: Write failing tests.**
  - `tst_chartcontroller`:
    - `phoneTracksSource`: two lines give a FeatureCollection of 2 LineStrings in `cm-tracks-phone`.
    - `phoneTracksHidden`: the layer visibility is `none` when the setting is off.
  - `tst_pages.qml`:
    - `accountStates`: a stub `account` object steps through the three states and the visible texts match.
    - `signOutConfirm`: pending 3 gives the confirm text, and pending 0 gives none.
    - `phoneTracksRow`: there is no Delete button.
- [ ] **Step 2: Run** `ctest -R "tst_chartcontroller|tst_qml"`. Expected: the new cases FAIL.
- [ ] **Step 3: Implement**, then build and launch the app (skill `run`). Take screenshots of Settings, Account in all three states (with a stub session if needed) and the Tracks page at 1024x600 and 1280x800.
- [ ] **Step 4: Run the full `ctest`.** Expected: all PASS.
- [ ] **Step 5: Commit** `feat(plotter): account settings, phone tracks on the chart`.

### Task 14: Emulator test against wa-creel's real rules

**Files:**
- Create: `plotter/tests/tst_sync_emulator.cpp` (skipped with `QSKIP` unless `CM_FIREBASE_EMULATOR=1`), `plotter/tools/sync-emulator-test.sh`
- Modify: `plotter/CMakeLists.txt` (`plotter_add_test(tst_sync_emulator ...)`)

**Interfaces:**
- The script runs `cd ~/projects/wa-creel && npx firebase emulators:exec --project demo-wa-creel --only auth,firestore,storage "<build>/tst_sync_emulator"` with `CM_FIREBASE_EMULATOR=1`. It never writes outside the build dir.
- The test points the engine at:
  - `http://localhost:9099/identitytoolkit.googleapis.com/...` and `http://localhost:8085/v1/...` (the target hosts can be overridden for this test only)
  - storage at `localhost:9199`.
- It signs in with `signInWithIdp` and a fake unsigned Google ID token (the Auth emulator accepts one), so the `google.com` provider passes `isOwner`.
- The App Check header is a fixed dummy; the emulator does not enforce it.

- [ ] **Step 1: Write the test.** It must cover:
  - create, edit and delete a catch (the tombstone has to pass `validTombstone`)
  - an edit after a phone-style tombstone, written by the test with the same user and another `deviceId`
  - a phone-style live catch pulled in
  - a 1500-point track pushed as 2 chunks, then pushed again with no duplicate
  - the cap trim with a lowered cap. A test-only `SyncEngine::setCapForTest(int)` is the one seam allowed.
  - a phone Clear (the test sets `trackClearedBefore` and deletes chunks as wa-creel does)
  - a photo download (the test uploads a JPEG to storage as the phone would, after writing the catch).
- [ ] **Step 2: Run** `plotter/tools/sync-emulator-test.sh`. Expected: PASS, with every write accepted by wa-creel's rules. Fix the mapping until it does. Never touch the rules.
- [ ] **Step 3: Run the full `ctest`.** Expected: PASS, with `tst_sync_emulator` reported as skipped.
- [ ] **Step 4: Commit** `test(plotter): sync against wa-creel's rules in the emulators`.

### Task 15: Staging check and handoff

**Files:**
- Modify: `plotter/src/core/AccountTargets.h` (the staging values from the owner's console steps)
- Modify: `docs/superpowers/specs/2026-12-06-plotter-account-sync-design.md` (only if something the staging check found changes behavior)

- [ ] **Step 1: Hand the owner Task 1's runbook for staging.** Post the ask on the plotter PR and wait for the values: TV client ID and secret, plotter App ID, project number, function URL. Do not invent or guess them.
- [ ] **Step 2: Confirm spec section 8, items 1 to 3, on staging** with the laptop build:
  - Sign-in works from the TV client. If not, put the client ID on the Google provider's safelist (owner).
  - An App Check token is returned with a 1 h lifetime.
  - Secure Token refresh works with or without the header.

  Record what you found on the PR.
- [ ] **Step 3: Run the manual staging checks** from spec 7 with the owner's phone on the staging page:
  - a catch each way
  - a phone photo reaching the plotter
  - a Clear on the phone
  - sign out and sign back in.
- [ ] **Step 4: Commit the staging values.** Push the branch and open the plotter PR. Its body lists what is still owed on CapnButts (spec 7) and the prod console steps.
- [ ] **Step 5: Prod values wait.** The `wa-creel` entry in `AccountTargets.h` stays empty, so sign-in shows "Account sign-in is not set up in this build." It is filled in a follow-up commit before any plotter release, after the owner does the prod console steps and the wa-creel PR is merged and deployed.
