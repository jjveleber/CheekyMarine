# Plotter sync timing: network up, catch Done, catch window, on power

Status: APPROVED by owner 2026-12-12. Issues #173 (sync on network up) and #179 (sync more often on power), designed together because both change when an account sync pass runs. Builds on the account sync design (`2026-12-06-plotter-account-sync-design.md`, section 6.2 "When a pass runs").

## 1. Intent

The owner often takes a catch photo on the phone right after a catch. Today the photo reaches the Dell (CapnButts) up to 15 minutes later, because the plotter checks the account only every 15 minutes. The owner wants the photo tied to the catch and showing on both devices as soon as possible (owner, 2026-12-12: "catches should sync as soon as possible").

The phone side is already fast: On Water pushes about 2 seconds after an edit (adding a photo is an edit), syncs when the app becomes visible, and when the browser comes online (`static/js/on-water/sync.js`, `on-water.js:1154-1161` in wa-creel). The slow link is the plotter's pull. This design changes only the plotter.

Typical sequence: Fish tap on the Dell, catch sheet, Done; owner opens On Water on the phone (pulls the catch), adds a photo (pushed 2 s later); the Dell pulls the photo.

## 2. Goals

1. Network up (#173): when the plotter gets a connection (phone hotspot or home Wi-Fi, any connection), run one account sync pass and one fishing call fetch right away.
2. Done on the catch sheet: closing the catch sheet runs a pass at once (no delay). Edits made while the sheet is open do not each schedule a pass (owner: "wait until the done button is pushed for a forced sync").
3. Catch window: after a catch on either device, pass every 30 seconds for 10 minutes, so a phone photo shows on the Dell within about 30 s.
4. On power (#179): while on external power, the regular period is 1 minute instead of 15.
5. Stay well inside the Firestore no-cost daily quota.

## 3. Non-goals

- Any wa-creel (phone) change.
- Live listeners (Firestore REST has no listen; the gRPC Listen stream is out of scope).
- Changing the fishing call's own 15 minute cadence beyond the network-up fetch.
- The pinch zoom fix #116: same release, own branch and PR.

## 4. Anti-goals

- A catch half filled in on the account because a pass ran between the Fish tap and Done, when the owner did not leave the sheet open. (see 6.7: after 2 minutes a pass may send it as it stands)
- Sync timing that drains the boat battery or loops with no network: offline passes must not get faster.
- Burning the free quota: the idle cost must be measured, not guessed.

## 5. Approaches

Considered (owner picked C, 2026-12-12):

- **A. Faster on power only.** Period 1 minute while plugged in. Photo within about 1 minute; phone-logged catches too. Needs power detection; on battery nothing changes.
- **B. Catch window only.** After a catch on either device, pass every 30 s for 10 minutes. Aimed at the photo case, works on battery, no power detection. A phone catch with its photo already attached still waits for the next regular pass to arrive.
- **C. Both, plus network up and Done.** Fastest; most logic. **Picked by the owner.** Network up (#173) and a forced pass on Done are part of C.

## 6. Design

### 6.1 Triggers (replaces "When a pass runs" in the account sync spec)

| Trigger | What runs | Owner or my call |
|---|---|---|
| App start, sign-in | a pass | unchanged |
| Sync now | a pass | unchanged |
| After a failed pass | retry 60 s, doubling to 15 min | unchanged |
| Network goes Online | a pass and `CallFetcher::updateNow()` | owner (#173) |
| Catch sheet closes | a pass now (delay 0) | owner |
| Catch edit or delete outside an open sheet | a pass after 2 s | unchanged |
| Catch window active | a pass every 30 s | owner (C); 30 s and 10 min my call |
| Regular period | 1 min on power, 15 min on battery | owner (C); 1 min my call |

One pass at a time and a trigger during a pass queues one more, as today (`SyncEngine::schedule`, `m_queued`). Signed out: nothing runs.

### 6.2 Catch sheet Done

- Today `CatchLog::edited()` (create, species, outcome, delete) schedules a pass after `kEditDelayMs` (2 s).
- New: a **sheet hold**. While it is on, `edited()` schedules nothing. When it turns off, one pass is scheduled with delay 0.
- The hold is on while a catch sheet is open and shown: `ChartPage.sheetCatch` is not "" and the chart page is the visible page. Every way the sheet goes away turns it off: Done, delete, the catch vanishing, a chart tap that closes it, `openArea`, catches turned off (`onCatchesOnChanged`), and leaving the chart page (Home, Settings, a view with no chart). My call: drive it from that state, not from `CatchSheet.closed()`, which fires only for Done and a vanished catch. A pin tap that switches the sheet to another catch keeps the hold on; the pass at close sends both.
- The Fish tap: `ChartPage.logCatch()` calls `catchLog.logCatch()` (which emits `edited()`) before `openCatch(id)`. The hold must be on before `logCatch()` runs, and turned off again (with its delay 0 pass skipped, since nothing changed) when `logCatch()` returns "" and no sheet opens.
- Passes while the hold is on: see 6.7.
- Sign out clears the hold. The hold is never saved: an app restart starts without it.

### 6.3 Catch window

- Starts (or restarts, full 10 minutes) on:
  - a catch created on the plotter (Fish tap; the `logCatch` create, even while held by 6.2);
  - a catch pulled from the account that the plotter did not have before (new id, any other device). My call: a pulled edit to a catch already on the plotter does not start it, to avoid a photo update restarting the window forever.
- While active: the next pass is scheduled 30 s after the previous pass ends (not a fixed 30 s clock, so a slow pass never stacks). After a Fish tap the first window pass is the delay 0 pass at sheet close (6.2), not a pass at the tap. My calls: 30 s, 10 min, measured from the last start.
- When it ends, the regular period takes over.
- See 6.8 for what an Offline or failed pass does to the window.
- The window is in memory only; an app restart ends it (the start pass covers that case).

### 6.4 On power

- Source: Linux sysfs `/sys/class/power_supply/*`. On power when any supply of `type` `Mains` reports `online` 1. `USB` supplies are ignored: a phone on USB-C for tethering could read online. Checked on CapnButts 2026-12-12 with the charger in USB-C port 2: `AC type=Mains online=1`, `BAT0 type=Battery`, `ucsi-source-psy-USBC000:002 type=USB online=1`, port 1 `online=0`. The Mains entry follows the USB-C charger, so Mains alone is enough. (Unplugged reading not taken yet: the plan's first CapnButts check confirms `AC online=0`.) No supply of `type` `Battery` at all counts as on power (a future always-on 12 V install). My call: sysfs, read on a timer every 30 s (cheap file reads), not UPower over D-Bus (no new dependency, no bus permission questions).
- If `/sys/class/power_supply` is missing or unreadable: treat as on battery (today's 15 min), log once.
- Regular period: 1 minute on power, 15 minutes on battery (`kPeriodMs`). See 6.8 for Offline and failed passes. A change of power state restarts the periodic timer with the new interval; going on power also runs a pass if the last pass is older than 1 minute (my call; keeps the switch from waiting a full minute).
- Behind a small interface (a power source with `onPower()` and a change signal) so tests use a fake.

### 6.5 Network up (#173)

- Watch reachability with Qt `QNetworkInformation` (Linux backend: NetworkManager plugin). On a change to `Online`: one sync pass (normal trigger) and `CallFetcher::updateNow()`.
- Any connection counts (home Wi-Fi, phone hotspot).
- Online to Offline, and a repeated Online, trigger nothing.
- If no backend loads: log once and keep the timers; nothing else changes.
- Behind a small interface (reachability source) so tests use a fake.
- Bundle the plugin: add `networkinformation/libqnetworkmanager.so` (that file only: the directory also holds `libqglib.so`, which would pull in `libgio-2.0` and `libgobject-2.0`) to `PLUGINS` in `scripts/bundle-plotter.sh` and cover it in `scripts/tests/test_bundle_plotter.sh`. The plugin is in the build prefix (`~/Qt/6.8.3/gcc_64/plugins/networkinformation/`). Check `THIRD_PARTY_NOTICES` (LGPL Qt, likely already covered); check that the NetworkManager plugin needs only `libQt6DBus` (already in `LIB_ALLOW`).

### 6.6 Cost

- Firestore: wa-creel prod is on Blaze with billing on; the (default) database has the free tier (50,000 reads, 20,000 writes, 20,000 deletes per day). Last 7 days of prod use (Cloud Monitoring): about 137 reads and 95 writes.
- Idle pass, measured against the Firestore emulator (`idlePassCost` in `tst_sync_emulator.cpp`, nothing to push or pull), requests by kind:
  - Full pass (Sync now, sign-in, network up, first of a run, every 15 minutes): 1 document GET (user), 2 runQuery (catches, track chunks), 1 PATCH or commit (user `lastSeenAt`), 0 other. Billed: 3 reads (one per query even when empty) and 1 write.
  - Light pass (scheduled, inside the 15 minute full cadence): 1 document GET (user), 1 runQuery (catches), 0 PATCH or commit, 0 other. Billed: 2 reads and 0 writes. Under the stop rule of 10 reads.
- Worst case all day on power: 1,440 passes, of which 96 are full and 1,344 light: about 2,976 reads (96 x 3 + 1,344 x 2) and 96 writes. A catch window adds at most 20 light passes (40 reads).
- My call: the user `lastSeenAt` PATCH is written on full passes only (every 15 minutes, plus Sync now, sign-in and network up); a light pass still does the user GET (it reads `trackClearedBefore` for the phone Clear). That cuts idle writes to about 100 a day.
- Tracks: `TrackRecorder` stores a point every 30 s, so while a track records every pass would commit a small chunk plus the `trackPointCount` increment (2 writes), about 2,880 writes a day on power, and 15 times more chunk docs for the phone to read. My call: the track steps (6 push, 7 pull) run on a 15 minute cadence (and on app start, sign-in, Sync now, network up); fast passes (window, on-power period, sheet close) run steps 1 to 5 only. Track upload stays as fast as today.
- The App Check function runs about once an hour regardless (token life 1 h): unchanged.

### 6.7 Passes while the sheet is open (owner, 2026-12-12)

Owner picked: pause syncing while the sheet is open, for up to 2 minutes.
- While the sheet hold is on, no pass starts from a timer or trigger: the window, the regular period, the 2 s edit delay, network up and the backoff retry all wait. What came due while paused runs as one pass when the hold turns off (the delay 0 pass of 6.2 covers it). The network-up call fetch (`CallFetcher::updateNow()`) is not paused: it does not touch catches.
- 2 minutes after the hold turned on, the pause ends even if the sheet is still open (the owner fighting a fish): one pass runs at once and the normal timers go on. My call: the 2 minutes count from when the hold turned on and do not restart on a pin tap that switches catches.
- **Sync now** is never paused: the owner asked for it.
- A pass already running when the hold turns on finishes as usual.

### 6.8 Offline and failed passes

My call, from anti-goal "offline passes must not get faster":
- After an Offline pass the window and the 1 minute period pause: the next pass is the network-up trigger, or 15 minutes, whichever comes first. The window keeps running on the wall clock and resumes after the next OK pass if any of its 10 minutes are left.
- After a failed pass the existing backoff (60 s doubling to 15 min) wins over the window and the period. Today `schedule()` lets the earliest request win, so the fast cadences must not be scheduled while backing off.
- So the App Check function is not called every 30 s by a failing pass (`AccountSession::withHeaders` refreshes the token on a failure).

### 6.9 Photo retry budget

`fetchPhotos` gives a photo version `kPhotoTries` = 20 tries on a 404 (phone not uploaded yet), counted in `photoTries:<id>:<version>`. At 15 minutes that is about 5 hours; at 30 s it would be 10 minutes, and a slow phone upload would be dropped for good. My call: make the budget time-based: stop trying a version 5 hours after its first 404 (store the first 404 time in the same key). A 200 that is not a JPEG still counts as a failed try in that time.

### 6.10 Status

No new UI. `Last sync: 2:20 PM` in Settings, Account updates on every pass as today. My call: a status-only change per pass is fine at 30 s.

## 7. Testing

Fakes for the clock, reachability and power, following the existing `tst_sync*` pattern and the step hook seam (`SyncEngine::setStepHook`).

- Network: Offline to Online triggers a pass and a call fetch; Online to Offline and a repeated Online do not; signed out does not sync; no backend keeps the timers.
- Done: edits while the hold is on schedule nothing; every close path (Done, chart tap, openArea, catches off, page change) schedules delay 0; the Fish tap create is held; a failed `logCatch()` leaves no hold; edits with no sheet open keep the 2 s delay; sign out clears the hold.
- Offline and failed: the window and period pause after Offline; backoff wins after a failure.
- Sheet pause: no pass from timers or network up while the hold is on; one pass at close; one pass at 2 minutes with the sheet still open, then normal timers; Sync now runs during the pause; the call fetch is not paused.
- Tracks: fast passes skip steps 6 and 7; the 15 minute pass runs them.
- Photos: a 404 photo is tried again until 5 hours after its first 404, not 20 passes.
- Window: Fish tap starts it; a pulled new catch starts it; a pulled edit does not; passes are 30 s apart after each pass ends; it ends after 10 min; restart extends it; app restart ends it.
- Power: Mains online gives a 1 min period; battery gives 15 min; no battery supply counts as on power; missing sysfs counts as battery; a power change restarts the period; a fake sysfs tree in a temp dir drives the reader.
- lastSeenAt: written on the first pass and then at most every 15 min.
- Emulator: count reads and writes of one idle pass (6.6).
- Bundle test: the networkinformation plugin is in the bundle.

## 8. Owed on CapnButts after a release

- Join the phone hotspot: a sync starts within a few seconds (Last sync time) and the call updates.
- Fish tap, Done, add a photo on the phone: photo on the Dell within about 30 s.
- Unplug: period back to 15 min (check by Last sync times or the log); plug in: 1 min.
- Log check: the log shows `NetworkWatch: backend "networkmanager" online ...` (the dev Qt loads glib; confirm the release bundle does too).

## 9. Left to the builder

- Where the sheet hold lives (SyncEngine vs CatchLog) and how QML sets it.
- The names and shape of the reachability and power interfaces.
- How the periodic timer and the window share `m_next` / `m_periodic` (one scheduler is fine, as long as the earliest request wins as `schedule()` does today).
- Logging wording.
- Spec update: the account sync spec's "When a pass runs" points to this design's 6.1.
