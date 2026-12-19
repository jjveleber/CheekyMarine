# plotter: wa-creel account sync (catches, photos, tracks), design

Date: 2026-12-06
Status: approved by owner (2026-12-06)
Scope: project 3 of 3 in bringing wa-creel On Water to the plotter. Project 1 (fishing call) merged in PR #150, project 2 (catch log) in PR #170. This project signs the plotter in to the owner's wa-creel account and syncs with it. It touches two repos: a small function in wa-creel, and the sync client in the plotter.
Facts: wa-creel at eb18aa1 (`firestore.rules`, `storage.rules`, `static/js/on-water/sync-core.js`, `sync.js`, `firebase-remote.js`, `auth.js`, `functions/`, `docs/superpowers/specs/2026-10-26-accounts-sync-design.md`); plotter at bbcf49e (`Catches.h`, `Tracks.h`, `CallFetcher.h`, `Settings.h`, `SettingsPage.qml`, `TracksPage.qml`, `CatchSheet.qml`).

Owner decisions are marked "owner". Everything else is my call, marked "my call".

## 1. Intent

The owner wants one catch log shared by the phone and the boat, "for fishing and for model validation" (owner). Project 2 made the log on the plotter in wa-creel's record shape. This project connects it: the plotter signs in to the owner's wa-creel account, sends its catches and tracks up, and brings the phone's catches, photos and tracks down, so either device shows the whole picture.

The owner is the only user (owner, standing). The plotter is a native Linux app on the Dell (CapnButts), online only on the phone's hotspot or home Wi-Fi.

## 2. Goals

1. Sign in to the wa-creel account from the helm with Google, without typing a password on the tablet (owner: Google, device-code style flow).
2. Catches sync both ways, with wa-creel's merge rule (owner: catch sync both ways).
3. Phone photos show on the plotter's catch sheet (owner: photo sync, download only).
4. The boat's tracks reach the account, so the phone can show them (owner: track upload).
5. The phone's tracks show on the plotter (owner: show phone tracks on plotter).
6. The plotter shows up in the account's device list (owner: device record).
7. wa-creel's spend and abuse guards hold for the plotter too (owner: spend/abuse guards honored).
8. Sign out keeps the boat's data and only stops syncing (owner).

## 3. Non-goals

- Taking or uploading photos (owner: the plotter cannot take photos).
- Deleting the account from the plotter (owner: skip).
- Porting wa-creel's track recording; the plotter's named tracks stay (owner).
- Email and password sign-in. My call: Google only; the owner signs in to wa-creel with Google, and a device-code flow has no password field.
- A catch list page. My call: still out, as in project 2; phone catches arrive as pins.
- Sign-in for anyone but the owner (section 6.1 allow list).

## 4. Anti-goals

- A record the phone cannot read, or one that breaks a wa-creel rule. Every write goes through wa-creel's `firestore.rules` unchanged.
- A delete coming back to life, on either device.
- A Clear on the phone wiping the boat's own tracks (owner, section 6.6).
- Weakening wa-creel's App Check for everyone so the plotter can get in (owner picked the token function over turning App Check off).
- Sync work stalling the chart: no network or database wait on the render path.
- A sign-in that leaks: the stored tokens open the whole account.

## 5. Approaches

### 5.1 Getting past App Check (owner)

wa-creel enforces App Check (reCAPTCHA Enterprise) on Firebase Auth, Firestore and Storage (`PRODUCTION_SETUP.md:923-927`, `docs/dev/ACCOUNTS_TESTING.md:58-83`). A native app cannot produce a reCAPTCHA proof, so every plain REST call from the plotter is refused.

1. **Token function (chosen, owner).** A small HTTP function in wa-creel takes a Google ID token from the plotter's device-code sign-in, checks it is the owner's account, and returns an App Check token for a plotter app (App Check custom provider). The plotter then calls Firebase REST directly, under the same rules as the phone. About 50 lines in wa-creel.
2. **Turn App Check enforcement off.** No code, but anyone with the public API key can script the API again; that is the abuse guard App Check was added for.
3. **A wa-creel proxy for sync.** New wa-creel endpoints run sync for the plotter. More wa-creel code, and the admin SDK skips `firestore.rules`, so every rule must be redone in the proxy and kept in step. The plotter still needs its own queue, cursor and merge, so it barely shrinks. The owner asked whether the existing wa-creel APIs could do it: they serve only public data (call state, areas, currents, regulations), so this would be new endpoints.

### 5.2 The plotter client (my call)

1. **Port wa-creel's sync logic to C++ over Firebase REST (chosen).** The same pass order, cursor, merge rule and tombstone shape as `sync-core.js`, with its state in plotter.db.
2. **Firebase C++ SDK.** No Linux desktop support for Firestore, and it still cannot get past App Check.
3. **A helper process in Python or Node with the Firebase SDK.** A second runtime to install and update on the boat, for a REST surface this small.

## 6. Design

### 6.1 Sign-in and tokens

**Owner console steps (once, before release):**
- In the wa-creel Google Cloud project, create an OAuth client of type "TVs and Limited Input devices". Its client ID goes in `AccountTargets.h`. Its secret goes in at build time, never into git (owner, 2026-12-12: the repo is public, and GitHub secret scanning knows the `GOCSPX-` format): `plotter/account-secrets.cmake` (git-ignored) for local builds, the `CM_TV_SECRET_STAGING` and `CM_TV_SECRET_PROD` Actions secrets for releases. A build without the secret shows "Account sign-in is not set up in this build." Google treats this secret as not confidential (installed app), so it still ships inside the program.
- Publish the OAuth consent screen ("In production"). In "Testing", Google refresh tokens expire after 7 days and the plotter would lose sync weekly. `openid email` are non-sensitive scopes, so publishing needs no verification review. (Builder check.)
- Check the web API key's restrictions. The plotter calls Identity Toolkit and Secure Token with `?key=` and sends no browser Referer. Staging's key works from curl (`docs/dev/ACCOUNTS_TESTING.md:62-64`); if prod's key is referrer-restricted, create a separate plotter API key limited to those two APIs. (Builder check.)
- Register a Firebase app for the plotter (a Web app named "CheekyMarine plotter") and use its App ID for App Check. My call: a Web app entry, because App Check custom tokens are issued per registered app and the plotter needs no platform SDK.
- Deploy the function with the allow list set (below).
- Do all of this on `wa-creel-staging` first; the plotter's account target is picked by a Settings value (section 6.9).

**wa-creel function `plotter_app_check` (new, `functions/main.py`, Python, us-west1):**
- `POST` with JSON `{"idToken": "<Google ID token>"}`.
- Verifies the token with `google.oauth2.id_token.verify_oauth2_token`, audience = the TV client ID.
- Requires `email_verified` and an email in the `PLOTTER_ALLOWED_EMAILS` environment value (comma list; the owner's address). Else 403 with a short reason.
- Returns `{"token": "<App Check token>", "expiresAt": <epoch ms>}`, a token for the plotter App ID with a 1 hour lifetime. The Python Admin SDK has no `create_token` for App Check, so the function signs the custom token itself and calls App Check's `exchangeCustomToken` REST method (the builder confirms the exact call against the docs; see section 8).
- No other wa-creel code changes. `firestore.rules` and `storage.rules` stay as they are.

**Plotter sign-in flow (Google OAuth device flow):**
1. Settings, Account, **Sign in**: POST `https://oauth2.googleapis.com/device/code` with scope `openid email`.
2. The section shows `Go to google.com/device and enter KQX-WPLM` (the returned `verification_url` and `user_code`, in large type) and polls the token endpoint at the returned interval until the code expires (then "Code expired. Sign in again.").
3. The Google reply gives an ID token and a Google refresh token.
4. Call `plotter_app_check` with the ID token; keep the App Check token.
5. Call Identity Toolkit `accounts:signInWithIdp` (with `X-Firebase-AppCheck`) using the Google ID token, provider `google.com`. Keep the Firebase ID token, its refresh token and the `localId` (uid).
6. The section turns to `Signed in as <email>` with **Sign out** and **Sync now**.

**Refresh:**
- Firebase ID token (1 h): refreshed through the Secure Token API with the Firebase refresh token, about 5 minutes before expiry or on a 401.
- App Check token (1 h): refreshed by getting a new Google ID token from the Google refresh token, then calling `plotter_app_check` again. Same timing.
- A refresh that fails with an auth error (revoked, account disabled, email off the allow list) ends the session the same way as sign-out, and the section says why ("Sign-in expired. Sign in again.").

**Token storage (my call):** the two refresh tokens, the uid and the email live in one file, `account.json`, in the plotter's data directory, written with mode 0600 and replaced atomically (write a temp file, then rename). Not in plotter.db and not in Settings, so a settings export or a database copy never carries them. Short-lived tokens stay in memory only.

### 6.2 Sync engine

A `SyncEngine` (`plotter/src/core/Sync*.{h,cpp}`) runs passes on the main thread with async network calls, like `CallFetcher`. Database work is single small statements and transactions, like the catch log today.

**Pass order** (same as wa-creel's `sync.js:298-340`, minus the steps the plotter does not do):
1. Touch the user doc (`lastSeenAt`, merge write). When the doc does not exist yet, also set `createdAt`, `trackPointCount: 0` and `trackClearedBefore: 0`, as wa-creel does (`firebase-remote.js:48-52`), in case the plotter is the first device on an account.
2. Touch the device doc, once per run of the app (section 6.7).
3. Pull the user doc: `trackClearedBefore` (section 6.6).
4. Pull catches, push catches.
5. Fetch photos.
6. Push the boat's track points, enforce the account cap.
7. Pull other devices' track points.

**When a pass runs (my call):** (Superseded by section 6.1 of `2026-12-12-plotter-sync-timing-design.md`: power, the catch window, network-up and the sheet hold change this list.)
- At start and at sign-in.
- Every 15 minutes while signed in (the fishing call's cadence).
- 2 seconds after a catch create, edit or delete (one pass for a burst of edits, like wa-creel).
- **Sync now** in Settings.
- After a failed pass: retry at 60 s, doubling to 15 minutes (wa-creel's backoff).
- One pass at a time; a trigger during a pass queues one more.

**Each request** carries `Authorization: Bearer <Firebase ID token>` and `X-Firebase-AppCheck: <token>`, times out at 20 s, and is safe to repeat (wa-creel's writes are all idempotent). Errors are per step, as in wa-creel (`sync.js:287-297`, `320-332`): a failed user or device touch ends the pass; a failure in any later step is recorded and the pass goes on to the next step, so a stuck photo cannot hold back track upload. Offline (no network) ends the pass and is shown as "Offline", not as an error. My call, unlike wa-creel: offline does not grow the backoff; the next pass runs on the normal 15 minute timer or the next trigger.

**Status in Settings, Account:** `Last sync: 2:20 PM` (12-hour, owner standing preference), or the last error in plain words, and `N items waiting` when there are unsynced catches or track points.

**State (plotter.db, migration 1.4.0, my call):**

```
sync_state(key TEXT PRIMARY KEY, value TEXT)
  -- uid, lastCatchPull (ms), lastTrackPull (ms), clearedBefore (ms), deviceTouched
catches: + synced_updated_at INTEGER  -- the updated_at last pushed or pulled; pending when updated_at > it (or NULL)
tracks:  + uploaded_to REAL           -- time of the last point sent; NULL = none
remote_track_points(device_id TEXT, t INTEGER, lat REAL, lon REAL, PRIMARY KEY(device_id, t))
photos:  files under <data dir>/photos/<catchId>/<photoVersion>.jpg
```

### 6.3 Catches

**Field mapping** (snake_case columns to wa-creel camelCase keys, values unchanged): `id, time, lat, lon, accuracy, species, outcome, hasPhoto, deviceId, updatedAt, photoVersion, model {areaId, score, state, modelTime}, deleted`, plus `serverUpdatedAt` as a `REQUEST_TIME` field transform on every write (the rules require it). `photoRemoved` is sent exactly as stored (the `keepsRemoval` rule). NULL columns are sent as Firestore `nullValue`, so a full write matches the phone's `setDoc`.

**Pull:** a `runQuery` on `users/{uid}/catches` where `serverUpdatedAt > lastCatchPull`, ordered by `serverUpdatedAt`, in pages. For each remote record, wa-creel's `resolveCatch`: a deleted side wins, else the higher `updatedAt` wins, else no change. When the remote wins, its fields replace the local row (a remote tombstone turns the local row into a tombstone and hides the pin), and `synced_updated_at` takes its `updatedAt`. The cursor moves to the largest `serverUpdatedAt` seen. `photoRemoved` from the server is applied whichever side is newer (wa-creel `sync.js:123-136`), and the local `photo_version` and file go when they equal it.

**Push:** every row with `updated_at > synced_updated_at` (or NULL). A live catch is a full document write (`commit` with an `update` write, no mask) plus the `REQUEST_TIME` transform. A tombstone is written with only `id, deviceId, updatedAt, deleted: true` and the transform (the `validTombstone` keys); the local tombstone row keeps its other columns, as project 2 decided. On success, `synced_updated_at = updated_at` (only if the row was not edited during the request; compare before setting).

**An edit that hits a remote tombstone:** the push is refused (permission denied: a tombstone cannot be updated back to live). The engine then reads that document; when it is a tombstone, the local row becomes a tombstone too (delete wins) and is marked synced. Any other refusal is logged with the catch id and leaves the row pending, without blocking the rest of the pass.

**Phone catches on the plotter:** they land in `catches` like any other row and show as pins, with the same sheet. The sheet's "logged on" line can stay as is; `device_id` already says which device recorded it.

**Catches made before the first sign-in:** all are pending (no `synced_updated_at`), so the first pass uploads them, as wa-creel does on a first sign-in.

### 6.4 Photos (download only)

- A live catch with `has_photo` and a `photo_version` with no local file is queued. The fetch is a GET on `https://firebasestorage.googleapis.com/v0/b/<bucket>/o/<url-encoded users/{uid}/catches/{id}/{ver}.jpg>?alt=media` with both headers.
- A 404 is retried on the next pass, up to 20 passes per version (wa-creel: the phone may not have uploaded yet), then left until the version changes.
- Files are written to a temp name and renamed. When a catch's version changes, is removed, or the catch is deleted, its other files are deleted.
- `CatchSheet.qml` shows the photo when the file is there: a thumbnail that opens full screen on tap, closing on tap. No photo, no space taken.
- `uploadsOff` in `config/spend` does not affect downloads, so the plotter does not read it.

### 6.5 The boat's tracks (upload)

- Chunk shape is wa-creel's: document id `<deviceId>-<startSec>`, `{deviceId, start, end, n, points, serverUpdatedAt}` with `points` a flat list `[tSec, lat, lon, ...]`, whole seconds, coordinates rounded to 5 decimals, at most 1000 points.
- Each pass sends the stored points after `tracks.uploaded_to` for every track, oldest first, split at 1000 points. A point whose whole second equals the last sent second is skipped (wa-creel dedupes on whole seconds). Points in the active track's unwritten buffer wait for the store.
- Each chunk is one `commit`: create the chunk with a "must not exist" precondition, plus an `increment` of `users/{uid}.trackPointCount` by `n`. Then move `uploaded_to` to the chunk's `end`. A failed precondition means a chunk with that id is already there (an earlier pass got through but the reply was lost). The active track may have grown since, so the existing chunk can hold fewer points than this one: GET it and move `uploaded_to` only to its `end`, then go on from there, as wa-creel does (`firebase-remote.js:103`, `sync.js:249-256`). (Builder check.)
- Points at or before `clearedBefore` are never sent.
- **Account cap:** after uploading, when `trackPointCount > 500000`, delete the oldest chunks (by `start`, 50 at a time) with a matching decrement, like wa-creel's `enforceCap`. That can delete the boat's old chunks from the account; the boat's own tracks are unaffected (section 6.6).
- **All tracks at first sign-in (my call):** every stored track uploads, oldest first, like wa-creel's first sign-in. The cap keeps the account bounded.

### 6.6 Phone tracks on the plotter, and Clear (owner)

**The owner's rule: the boat keeps its own.** The plotter uploads its tracks so the phone can see them, but the plotter's tracks stay the plotter's. A phone Clear removes them from the account and the phone, never from the plotter. Deleting a track on the plotter removes only the plotter's copy. Phone tracks show on the plotter as one "Phone tracks" item to show or hide, and a phone Clear removes those.

- **Pull:** chunks from devices other than this one. The first pull takes the newest chunks until 10,000 points (wa-creel's `recentChunks`); later pulls take chunks with `serverUpdatedAt > lastTrackPull`. Points go into `remote_track_points`. My call: keep at most the newest 10,000 points there, like the phone's buffer.
- **Drawing:** each device's points are its own line, split at a gap of more than 5 minutes (wa-creel's segment rule), never joined to the boat's tracks. My call: they draw with the existing track line style in a fixed second color, and the color picker stays for the boat's tracks only.
- **Tracks page:** a "Phone tracks" row at the top with the point count, the time span, and Show or Hide. No delete button. Hidden or shown, it is remembered.
- **Clear on the phone:** when the user doc's `trackClearedBefore` is newer than the stored `clearedBefore`, the plotter deletes `remote_track_points` at or before it, stores it, and stops sending boat points at or before it. The boat's `tracks` and `track_points` are not touched.
- **Delete on the plotter:** local only. Chunks already sent stay in the account until a phone Clear or the cap removes them.

### 6.7 Device record

`users/{uid}/devices/{deviceId}` with the plotter's existing `Settings::deviceId`: the first write sets `{firstSeen, lastSeen, label: "CheekyMarine plotter"}`, later writes set `lastSeen` (merge writes, numbers in epoch ms, as the rules expect). Once per run of the app.

### 6.8 Sign out (owner)

- **Sign out** first counts what has not synced. When anything is waiting: "3 items haven't synced yet. Sign out anyway?" with Sign out and Cancel (wa-creel's rule 1).
- Signing out deletes `account.json` and the in-memory tokens and stops the timer. It keeps every catch, photo, track, `remote_track_points` and the sync state (owner: keep the boat's data, only stop syncing). Pins and phone tracks stay on the chart.
- Signing in again with the same uid carries on from the stored cursors.
- **Signing in with a different account (my call):** the stored sync state is for another uid, so it is reset: cursors cleared, `remote_track_points` and downloaded photos deleted, and catches recorded on other devices (`device_id` not the plotter's) deleted outright, with no tombstone, so the old account's phone data never goes into the new one (wa-creel wipes another account's data for the same reason, `sync.js:404-407`). The boat's own catches and every boat track are marked unsent and upload to the new account (owner: sign out keeps the boat's data). With one owner this should not happen; the allow list makes it near impossible.

### 6.9 Settings and staging

- Settings gains `accountProject` (`wa-creel` or `wa-creel-staging`, default `wa-creel`), shown under the Account section only in a long-press "advanced" spot, not on the main list (my call: no one should flip it by accident). It picks the project id, API key, bucket, plotter App ID, TV client ID and function URL from a compiled-in table. Project id, bucket and (unless a plotter key is made, section 6.1) API key come from wa-creel's `static/js/firebase-config.js`; the plotter App ID, TV client and function URL come from the owner's console steps.
- Changing it while signed in signs out first.

## 7. Testing

- **wa-creel function:** pytest with a fake token verifier and a fake App Check exchange: allowed email, other email, unverified email, wrong audience, expired token, missing body.
- **Plotter, unit (ctest, fake HTTP):** the HTTP seam grows a POST (today `HttpGetter` only gets). Tests cover the Firestore value mapper both ways, the merge rule table (wa-creel's `sync-core.test.js` cases ported), tombstone shape, an edit hitting a remote tombstone, the chunker (1000-point split, whole-second dedupe, rounding, ids), the cursor, `clearedBefore`, sign-out keeping data, a different-uid sign-in reset, token refresh timing, offline vs error, and photo 404 retry counting.
- **Plotter, against the Firebase emulators (my call: required locally before the PR, optional in CI):** start wa-creel's emulators (`firebase.json`, demo project, App Check not enforced there) with wa-creel's real `firestore.rules` and `storage.rules`, and run the plotter's engine against them: create, edit, delete, tombstone, chunk create, cap, a phone-written record (written by the test through the emulator as the phone would). This is the check that every write passes wa-creel's rules.
- **Staging, by hand:** sign in on the laptop against `wa-creel-staging`, sync a catch each way with the phone page, photo download, Clear on the phone.
- **Owed on CapnButts after release:** sign in at the helm (code readable, phone entry), a catch from the boat reaching the phone, a phone catch with a photo reaching the plotter, phone tracks showing, power cut mid-sync.

## 8. Risks and things to confirm early

1. **Firebase accepting the TV client's ID token.** `signInWithIdp` must accept a Google ID token whose audience is the new TV client. Same-project OAuth clients are normally accepted; if not, the client ID goes on the Google provider's safelist in the Firebase console. Confirm on staging first, in the first plan task.
2. **App Check custom tokens from Python.** Confirm the exchange call and the token lifetime setting on staging before building on it.
3. **App Check on the Secure Token API.** If refreshing the Firebase ID token also needs the App Check header, send it (the engine has one).
4. **Phone buffer crowding.** The phone keeps 10,000 points from all devices together, so a long boat track can push older phone points out of the phone's view. That is wa-creel's existing behavior with two devices; noted, not changed.

## 9. Left to the builder

- Class and file split in the plotter (`SyncEngine`, the Firestore mapper, the auth session), and how the Settings section is laid out within the existing page.
- The exact REST endpoints and body shapes, within the behavior above.
- Where the TV client ID and secret live in the build config.
- The second color for phone tracks, from the existing palette, in day and night.
