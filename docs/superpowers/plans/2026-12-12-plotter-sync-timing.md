# Plotter Sync Timing Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Account sync passes run when the network comes up, at catch sheet close, every 30 s for 10 min after a catch, and every 1 min on wall power, without pushing half-filled catches or burning the free quota (#173, #179).

**Architecture:** Two small watchers (`PowerWatch` over sysfs, `NetworkWatch` over `QNetworkInformation`) feed `SyncEngine`, which keeps its one-shot `m_next` and repeating `m_periodic` timers and gains: a light/full pass split (light skips the lastSeenAt PATCH and steps 6 and 7), a catch window, a power-dependent period, and a sheet hold read from `CatchLog`. `ChartPage.qml` drives the hold. Photo retries become time-based.

**Tech Stack:** C++17, Qt 6.8.3 (Core, Network, Quick, Test, QuickTest), CMake/ctest, bash bundle scripts.

**Spec:** `docs/superpowers/specs/2026-12-12-plotter-sync-timing-design.md` (read it first; section numbers below refer to it).

## Global Constraints

- No em-dash (U+2014) anywhere: code, comments, commit messages, docs.
- US English in new text (color, center, favorite).
- UI times 12-hour ("2:20 PM").
- Values (spec 6.1, 6.3, 6.4, 6.6, 6.7, 6.9): window step 30 s, window length 10 min, on-power period 1 min, battery period 15 min (`kPeriodMs`), full pass every 15 min, sheet hold cap 2 min, power poll 30 s, photo give-up 5 h after the first miss, edit delay 2 s (`kEditDelayMs`), backoff 60 s doubling to 15 min (unchanged).
- Power rule (6.4): on power when any `/sys/class/power_supply/*` with `type` `Mains` has `online` `1`; `USB` types ignored; no `Battery` type at all counts as on power; root missing or unreadable counts as battery (log once).
- Bundle only `networkinformation/libqnetworkmanager.so`, never `libqglib.so`.
- Sync now is never paused. The network-up call fetch is never paused.
- Each task: TDD, build, run its tests, commit. Build: `cmake --build build-plotter -j` from the worktree root (configure first if missing: `cmake -S . -B build-plotter -DCM_BUILD_PLOTTER=ON -DCM_PLOTTER_TESTS=ON "-DCMAKE_PREFIX_PATH=$HOME/Qt/6.8.3/gcc_64;$HOME/.local/maplibre-qt"`). Full suite: `ctest --test-dir build-plotter --output-on-failure`.
- Commit trailer on every commit:
  ```
  Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>
  Claude-Session: https://claude.ai/code/session_017rZaDpS24cambohe2kcZX5
  ```

## Review Focus

1. Fish tap while offline, then the hotspot comes up with the sheet still open: the network-up pass must wait for close (or the 2 min cap), but the call fetch must not. Test in Task 6.
2. A failing account (500s) with a catch window active on power: no pass faster than the backoff, so no App Check call every 30 s. Test in Task 5.
3. Sheet opened, then the owner switches to Settings and back: leaving the chart page releases the hold (one pass), coming back re-holds with a fresh 2 min. Test in Task 8.
4. Fish tap with no position (`logCatch()` returns ""): no hold left behind, no pass. Test in Tasks 3 and 8.
5. Old `photoTries:*` rows from 0.5.x builds must not make a photo be skipped or retried forever after the upgrade. Test in Task 7.

---

### Task 1: PowerWatch (sysfs)

**Files:**
- Create: `plotter/src/core/PowerWatch.h`, `plotter/src/core/PowerWatch.cpp`
- Modify: `plotter/CMakeLists.txt` (add sources to `plottercore`; `plotter_add_test(tst_powerwatch tests/tst_powerwatch.cpp)`)
- Test: `plotter/tests/tst_powerwatch.cpp`

**Interfaces:**
- Produces:
  ```cpp
  class PowerWatch : public QObject {
      Q_OBJECT
  public:
      static constexpr int kPollMs = 30'000;
      explicit PowerWatch(QString root = QStringLiteral("/sys/class/power_supply"), QObject* parent = nullptr);
      static bool readOnPower(const QString& root); // the 6.4 rule, one read
      bool onPower() const;
      void start();  // reads now, then every kPollMs
      void poll();   // one read; emits onPowerChanged when the answer changed
  signals:
      void onPowerChanged(bool onPower);
  };
  ```

- [ ] **Step 1: Write the failing tests** in `tst_powerwatch.cpp`, each building a fake tree in a `QTemporaryDir` (a helper `supply(dir, name, type, online)` writes `<name>/type` and `<name>/online`):
  - `mainsOnline`: `AC Mains 1`, `BAT0 Battery` (no online file) gives `readOnPower == true`.
  - `mainsOffline`: `AC Mains 0`, `BAT0 Battery` gives `false`.
  - `usbIgnored`: `AC Mains 0`, `BAT0 Battery`, `ucsi-source-psy-USBC000:002 USB 1` gives `false` (the CapnButts layout, spec 6.4).
  - `noBatteryIsOnPower`: an empty root dir gives `true`; a root with only `AC Mains 0` gives `true`.
  - `missingRootIsBattery`: a path that does not exist gives `false`.
  - `pollEmitsOnChange`: `PowerWatch w(root)`; `w.poll()`; flip `AC/online` to `1`; `w.poll()`: one `onPowerChanged(true)`; `w.poll()` again: no second signal (`QSignalSpy`).
- [ ] **Step 2: Run** `cmake --build build-plotter -j && ctest --test-dir build-plotter -R tst_powerwatch --output-on-failure`. Expected: build fails (no `PowerWatch.h`).
- [ ] **Step 3: Implement** `PowerWatch`. Read files with `QFile`, trim. Missing root: `qInfo()` once per process (a static flag), return `false`.
- [ ] **Step 4: Run** the same command. Expected: all `tst_powerwatch` tests PASS.
- [ ] **Step 5: Commit** `feat(plotter): PowerWatch reads wall power from sysfs (#179)`.

### Task 2: NetworkWatch and the bundled NetworkManager plugin

**Files:**
- Create: `plotter/src/core/NetworkWatch.h`, `plotter/src/core/NetworkWatch.cpp`
- Modify: `plotter/CMakeLists.txt` (sources; `plotter_add_test(tst_networkwatch tests/tst_networkwatch.cpp)`), `scripts/bundle-plotter.sh` (`PLUGINS`), `scripts/tests/test_bundle_plotter.sh` (new check (g))
- Test: `plotter/tests/tst_networkwatch.cpp`

**Interfaces:**
- Produces:
  ```cpp
  class NetworkWatch : public QObject {
      Q_OBJECT
  public:
      explicit NetworkWatch(QObject* parent = nullptr);
      bool start();               // loads a QNetworkInformation backend with the Reachability feature; false (logged once) when none
      void setOnline(bool online); // what the backend's reachabilityChanged feeds; public for tests
  signals:
      void cameOnline();          // only on offline -> online
  };
  ```
  `start()` takes the current reachability as the starting state without emitting (the app start pass covers it). `Online` counts as online; `Disconnected`, `Local`, `Site`, `Unknown` count as offline.

- [ ] **Step 1: Write the failing tests** in `tst_networkwatch.cpp` (no backend; drive `setOnline`):
  - `offlineToOnlineEmits`: start state offline (default), `setOnline(true)`: one `cameOnline`.
  - `onlineToOfflineQuiet`: `setOnline(true)`, `setOnline(false)`: one signal total.
  - `repeatedOnlineQuiet`: `setOnline(true)` twice: one signal.
  - `reconnectEmitsAgain`: true, false, true: two signals.
- [ ] **Step 2: Run** `ctest --test-dir build-plotter -R tst_networkwatch --output-on-failure` after building. Expected: build fails.
- [ ] **Step 3: Implement** `NetworkWatch` (`QNetworkInformation::loadBackendByFeatures(QNetworkInformation::Feature::Reachability)`; connect `reachabilityChanged`).
- [ ] **Step 4: Run** it again. Expected: PASS.
- [ ] **Step 5: Bundle.** Add `networkinformation/libqnetworkmanager.so` to `PLUGINS` in `scripts/bundle-plotter.sh` (single file entry, not the directory). Add check (g) to `scripts/tests/test_bundle_plotter.sh` beside (f): `plugins/networkinformation/libqnetworkmanager.so` present and `plugins/networkinformation/libqglib.so` absent. `THIRD_PARTY_NOTICES` lists modules by the bundle MANIFEST (line 53), so no change unless the test or MANIFEST shows a gap.
- [ ] **Step 6: Run** `bash scripts/tests/test_bundle_plotter.sh` (it builds a bundle; see its header for arguments). Expected: `ok: (g)` and exit 0.
- [ ] **Step 7: Commit** `feat(plotter): NetworkWatch and the NetworkManager plugin in the bundle (#173)`.

### Task 3: CatchLog sheet hold and created signal

**Files:**
- Modify: `plotter/src/core/Catches.h` (class `CatchLog`), `plotter/src/core/Catches.cpp`
- Test: `plotter/tests/tst_catches.cpp`

**Interfaces:**
- Produces on `CatchLog`:
  ```cpp
  Q_PROPERTY(bool sheetOpen READ sheetOpen NOTIFY sheetOpenChanged)
  bool sheetOpen() const;
  Q_INVOKABLE void setSheetOpen(bool open); // emits sheetOpenChanged only on a change
  signals:
  void sheetOpenChanged();
  void created(const QString& id);           // after a logCatch write, before edited()
  ```
  `logCatch()` on success: `setSheetOpen(true)` first (the sheet is about to open, spec 6.2), then the write, then `catchesChanged`, `created(id)`, `edited()`. On failure ("" returned): the hold is not turned on (set it only after the position check and a successful save, but before emitting `edited()`).

- [ ] **Step 1: Write the failing tests** in `tst_catches.cpp`:
  - `logCatchHoldsBeforeEdited`: connect `edited` to a lambda that records `log.sheetOpen()`; `logCatch()` with a position: recorded `true`; `QSignalSpy` on `created` has one entry equal to the returned id.
  - `failedLogCatchNoHold`: no vessel position: `logCatch() == ""`, `sheetOpen() == false`, no `sheetOpenChanged`, no `created`.
  - `setSheetOpenEmitsOnChange`: false to true to true to false: two `sheetOpenChanged`.
- [ ] **Step 2: Run** `ctest --test-dir build-plotter -R tst_catches --output-on-failure`. Expected: build fails.
- [ ] **Step 3: Implement.**
- [ ] **Step 4: Run** it again. Expected: PASS.
- [ ] **Step 5: Commit** `feat(plotter): CatchLog sheet hold and created signal`.

### Task 4: Light and full passes

**Files:**
- Modify: `plotter/src/core/SyncEngine.h`, `plotter/src/core/SyncEngine.cpp`
- Test: `plotter/tests/tst_syncengine.cpp`

**Interfaces:**
- Produces on `SyncEngine`:
  ```cpp
  static constexpr int kFullEveryMs = 15 * 60 * 1000;
  bool lastPassFull() const; // test seam: whether the last started pass was full
  ```
  A **full** pass runs all 7 steps with the lastSeenAt PATCH in step 1. A **light** pass runs step 1 with the user GET only (no PATCH; `trackClearedBefore` and `trackPointCount` still read), steps 2 to 5, and skips 6 and 7. A pass is full when started by `syncNow()` (Sync now, sign-in, tests), by `networkUp()` (Task 6), when it is the first pass of this run, or when `m_now() - lastFullStart >= kFullEveryMs`; otherwise light. A queued pass (`m_queued`) is full if any request it absorbed asked for full.

- [ ] **Step 1: Write the failing tests:**
  - `scheduledPassIsLight`: first pass via `triggerScheduled()` is full (user GET, PATCH, device, 2 runQuery); `emit r.log->edited(); e->triggerScheduled();` sends exactly `GET kUser`, `POST kUser:runQuery` (catches); `lastPassFull() == false`.
  - `fullAfter15Minutes`: as above, then `m_now += kFullEveryMs; e->triggerScheduled();` sends the full sequence including the PATCH and the track query.
  - `syncNowIsFull`: two `syncNow()` at the same `m_now`: both full.
  - `queuedKeepsFull`: during a running pass (use `DeferHttp` as `queuedDuringPass` does) call `schedule(0)` then `syncNow()`: the queued pass is full.
- [ ] **Step 2: Run** `ctest --test-dir build-plotter -R tst_syncengine --output-on-failure`. Expected: new tests FAIL.
- [ ] **Step 3: Implement.** Add a helper for the light pass expectations in the test rig: `lightPass(FakeHttpClient&)` = user GET reply (no PATCH) + one empty catch runQuery.
- [ ] **Step 4: Fix existing tests whose passes now run light.** Tests that run a second or later pass through `triggerScheduled()` at the same `m_now` (at least `editDebounce`, `successResetsBackoff`; find the rest from the failures) change only their scripted request sequence to `lightPass`. Do not change any other assertion; if one needs more than the sequence change, stop and report it.
- [ ] **Step 5: Run** the full suite. Expected: all PASS.
- [ ] **Step 6: Commit** `feat(plotter): light sync passes skip lastSeenAt and tracks (#179)`.

### Task 5: Power period, catch window, offline and failed rules

**Files:**
- Modify: `plotter/src/core/SyncEngine.h`, `plotter/src/core/SyncEngine.cpp`
- Test: `plotter/tests/tst_syncengine.cpp`

**Interfaces:**
- Consumes: `CatchLog::created(QString)` (Task 3).
- Produces on `SyncEngine`:
  ```cpp
  static constexpr int kPowerPeriodMs = 60'000;
  static constexpr int kWindowMs = 10 * 60 * 1000;
  static constexpr int kWindowStepMs = 30'000;
  void setOnPower(bool onPower);
  qint64 windowUntilMs() const; // test seam: epoch ms the window ends, 0 when none
  ```
  Rules (spec 6.3, 6.4, 6.8):
  - `m_periodic` interval = `kPowerPeriodMs` when on power and the last pass ended OK (or no pass yet), else `kPeriodMs`. Recompute after every pass and on `setOnPower`. On a change to on power: if no pass ended in the last `kPowerPeriodMs`, and the last pass was OK, `schedule(0)`.
  - The periodic timer fires `triggerScheduled()` (light or full by Task 4), not `syncNow()`.
  - Window starts or restarts (`m_now() + kWindowMs`) on `CatchLog::created` and on a pulled catch new to the plotter (`mergeRemoteCatch`, the `!local` branch when it applied). A pulled edit to a known catch does not.
  - At `finishPass`: if the pass ended OK and `m_now() < windowUntil`, `schedule(kWindowStepMs)`. After Offline: no window step, period 15 min. After a failure: only the backoff (existing `failBackoff`).
  - Sign out: window ends (0).

- [ ] **Step 1: Write the failing tests:**
  - `onPowerPeriodIsOneMinute`: signed in, `setOnPower(true)`, OK pass: `periodicIntervalMs() == 60'000`; `setOnPower(false)`: `900'000`.
  - `powerOnRunsStalePass`: OK pass at `m_now`; `m_now += 120'000; setOnPower(true)`: `pendingDelayMs() == 0`. With `m_now += 30'000` instead: `pendingDelayMs() == -1`.
  - `offlineDropsToFifteen`: on power, Offline pass: `periodicIntervalMs() == 900'000`, `pendingDelayMs() == -1` even with an active window.
  - `failureBackoffBeatsWindowAndPower`: on power, window active, 500 pass: `pendingDelayMs() == 60'000`, `periodicIntervalMs() == 900'000`.
  - `fishTapStartsWindow`: `emit r.log->created("c1")`: `windowUntilMs() == m_now + 600'000`; OK pass: `pendingDelayMs() == 30'000`.
  - `windowEnds`: window started, `m_now += 600'000`, OK pass: `pendingDelayMs() == -1`.
  - `pulledNewCatchStartsWindow`: catch runQuery returns one catch with a new id from another device: after the pass `windowUntilMs() == m_now + 600'000` and `pendingDelayMs() == 30'000`.
  - `pulledEditNoWindow`: the same catch pulled again with a newer `updatedAt`: `windowUntilMs()` unchanged (0 if never started).
  - `signOutEndsWindow`.
- [ ] **Step 2: Run** `tst_syncengine`. Expected: new tests FAIL.
- [ ] **Step 3: Implement.**
- [ ] **Step 4: Run** the full suite. Expected: all PASS.
- [ ] **Step 5: Commit** `feat(plotter): catch window and 1 minute period on power (#179)`.

### Task 6: Sheet hold, 2 minute cap and network up

**Files:**
- Modify: `plotter/src/core/SyncEngine.h`, `plotter/src/core/SyncEngine.cpp`
- Test: `plotter/tests/tst_syncengine.cpp`

**Interfaces:**
- Consumes: `CatchLog::sheetOpen()`, `CatchLog::sheetOpenChanged` (Task 3).
- Produces on `SyncEngine`:
  ```cpp
  static constexpr int kHoldCapMs = 2 * 60 * 1000;
  void networkUp();             // a full pass, unless held (spec 6.5, 6.7)
  bool held() const;            // test seam: sheet open and the cap not reached
  void holdCapReached();        // test seam: what the cap timer does
  ```
  Rules (spec 6.2, 6.7):
  - Hold turns on when `sheetOpen` goes true: start a single-shot cap timer (`kHoldCapMs`); a second true while on (pin switch) does not restart it.
  - `held()` = `sheetOpen && !capReached`.
  - While held, `triggerScheduled()` and the periodic timeout start nothing (edits, window, period, backoff retry, network up all wait). `syncNow()` is not held. A running pass finishes.
  - `networkUp()`: marks the next pass full and `schedule(0)` (so a held one waits).
  - Hold turns off (sheetOpen false): stop the cap timer, clear capReached, `schedule(0)`.
  - Cap reached while still open: capReached = true, then `triggerScheduled()` (one pass now), normal timers after.
  - Sign out: stop the cap timer, clear capReached.

- [ ] **Step 1: Write the failing tests:**
  - `heldEditsSendNothing`: `r.log->setSheetOpen(true)`; `emit r.log->edited(); e->triggerScheduled();`: `http.sent` empty.
  - `closeRunsAtOnce`: then `setSheetOpen(false)`: `pendingDelayMs() == 0`; `triggerScheduled()` sends a pass.
  - `capRunsOnePass`: held, `e->holdCapReached()`: one pass sent; `held() == false`; a later `edited()` + `triggerScheduled()` sends a pass while the sheet is still open.
  - `pinSwitchKeepsCap`: `setSheetOpen(true)` twice: the cap timer is not restarted (seam: compare a `holdCapRemainingMs()` before and after, or check one `holdCapReached` releases it).
  - `syncNowNotHeld`: held, `syncNow()`: a pass is sent.
  - `networkUpWaitsForClose`: held, `networkUp(); triggerScheduled();`: nothing sent; `setSheetOpen(false); triggerScheduled();`: a full pass (PATCH and track query present).
  - `signOutClearsCap`.
- [ ] **Step 2: Run** `tst_syncengine`. Expected: FAIL.
- [ ] **Step 3: Implement.**
- [ ] **Step 4: Run** the full suite. Expected: all PASS.
- [ ] **Step 5: Commit** `feat(plotter): hold sync while the catch sheet is open, up to 2 minutes`.

### Task 7: Time-based photo retries

**Files:**
- Modify: `plotter/src/core/SyncEngine.cpp` (`kPhotoTries`, `fetchPhotoFrom`, the comment above `fetchPhotos`), `plotter/src/core/SyncStore.cpp:140` (account switch delete), `plotter/src/core/SyncStore.h:44` comment
- Test: `plotter/tests/tst_syncengine.cpp`, `plotter/tests/tst_syncstore.cpp`

**Interfaces:**
- New `sync_state` key `photoMiss:<id>:<version>` = epoch ms of the first 404 (or first non-JPEG 200). Skip a version when `m_now() - first >= kPhotoGiveUpMs` (`constexpr qint64 kPhotoGiveUpMs = 5LL * 3600 * 1000`). Old `photoTries:*` keys are ignored by the fetch. The account switch deletes both `photoTries:%` and `photoMiss:%`.

- [ ] **Step 1: Write the failing tests:**
  - Replace `notFoundRetries20` with `notFoundRetriesFiveHours`: 404 at `m_now`; passes at `m_now + 1 h` and `m_now + 4 h 59 min` each GET the photo; at `m_now + 5 h` no GET; `r.sync->value("photoMiss:c1:v1") == QString::number(start)`; a new version `v2` is fetched.
  - `oldTriesKeyIgnored`: seed `photoTries:c1:v1 = "20"`: the next pass still GETs the photo.
  - `notJpegStartsClock`: a 200 non-JPEG sets `photoMiss:c1:v1`.
  - In `tst_syncstore`: the account switch removes `photoMiss:*` keys.
- [ ] **Step 2: Run** `ctest --test-dir build-plotter -R "tst_syncengine|tst_syncstore" --output-on-failure`. Expected: FAIL.
- [ ] **Step 3: Implement.**
- [ ] **Step 4: Run** the full suite. Expected: all PASS.
- [ ] **Step 5: Commit** `fix(plotter): photo retries last 5 hours, not 20 passes`.

### Task 8: Wiring in main.cpp and ChartPage.qml

**Files:**
- Modify: `plotter/src/app/main.cpp` (near the `CallFetcher` block line ~298 and the `SyncEngine` block line ~364), `plotter/qml/ChartPage.qml` (`logCatch()` line ~102, near `sheetCatch` line ~81), `plotter/tests/qml/tst_views.qml` (`catchStub` line ~119, new tests near the fish tests line ~2351)
- Modify: `docs/superpowers/specs/2026-12-06-plotter-account-sync-design.md` (6.2 "When a pass runs": one line pointing to the sync timing spec 6.1)

**Interfaces:**
- Consumes: `PowerWatch` (Task 1), `NetworkWatch` (Task 2), `CatchLog::setSheetOpen` (Task 3), `SyncEngine::setOnPower` (Task 5), `SyncEngine::networkUp` (Task 6).
- `main.cpp`: `PowerWatch power; QObject::connect(&power, &PowerWatch::onPowerChanged, &sync, &SyncEngine::setOnPower); power.start(); sync.setOnPower(power.onPower());` and `NetworkWatch net; connect cameOnline to sync.networkUp() and fetcher.updateNow(); net.start();`.
- `ChartPage.qml`: `readonly property bool sheetHeld: sheetCatch !== "" && visible` (Item `visible` is the effective visibility, so a hidden StackLayout page reads false); `onSheetHeldChanged: if (catchLog) catchLog.setSheetOpen(sheetHeld)`; in `logCatch()`, after the `openCatch(id)` (and in the `id === ""` branch), call `catchLog.setSheetOpen(sheetHeld)` so a hold set by C++ `logCatch()` is released when no sheet opened.

- [ ] **Step 1: Write the failing QML tests** in `tst_views.qml`. Add to `catchStub`: `property bool sheetOpen: false; property var holds: []; function setSheetOpen(v) { holds.push(v); sheetOpen = v }`.
  - `test_sheetHoldFollowsSheet`: `logOne(main)`: `catchStub.sheetOpen === true`; click `catchDone`: `false`.
  - `test_sheetHoldChartTapReleases`: open, tap an empty chart spot (as existing close-by-chart-tap tests do): `false`.
  - `test_sheetHoldPageChangeReleases`: open, set `main.page = "settings"`: `false`; back to the chart view: `true`.
  - `test_sheetHoldNoPosition`: `catchStub.nextId = ""`, click the fish button: `catchStub.sheetOpen === false`.
- [ ] **Step 2: Run** `ctest --test-dir build-plotter -R tst_qml --output-on-failure`. Expected: new tests FAIL.
- [ ] **Step 3: Implement** the QML and `main.cpp` wiring and the account sync spec pointer line.
- [ ] **Step 4: Run** the full suite. Expected: all PASS.
- [ ] **Step 5: Manual check:** run the plotter (`build-plotter/cheekyplotter --data <scratch dir>`), confirm the log shows a NetworkManager backend loaded (or the one-time "no backend" line) and no warnings from `PowerWatch`.
- [ ] **Step 6: Commit** `feat(plotter): wire power, network and sheet hold into sync (#173, #179)`.

### Task 9: Measure an idle pass and record it

**Files:**
- Modify: `plotter/tests/tst_sync_emulator.cpp`, `docs/superpowers/specs/2026-12-12-plotter-sync-timing-design.md` (6.6)

- [ ] **Step 1: Add** `idlePassCost` to `tst_sync_emulator.cpp`: after a first pass, run one full and one light idle pass against the emulator and count requests by kind (document GET, runQuery, PATCH/commit) with a counting `HttpClient` wrapper. `qInfo` the counts; assert light reads <= 10 (spec 6.6 stop rule).
- [ ] **Step 2: Run** `plotter/tools/sync-emulator-test.sh`. Expected: PASS with the counts printed. If light reads > 10, stop and report to the owner.
- [ ] **Step 3: Record** the measured counts in spec 6.6 (replace "from the code" numbers with the measured ones, keep the worst-case lines in step with them). Reword the lastSeenAt line: it is written on full passes only (every 15 min, plus Sync now, sign-in and network up). Also fix spec 4's first anti-goal note to read "(see 6.7: after 2 minutes a pass may send it as it stands)".
- [ ] **Step 4: Commit** `test(plotter): measure idle sync pass cost`.

### After release (owner, CapnButts via FirstMate)

Not code tasks; record results on the release tracking issue.
- Unplugged reading: `AC online=0` with the charger out (spec 6.4).
- Join the phone hotspot: Last sync updates within a few seconds; the call updates.
- Fish tap, Done, photo on the phone: photo on the Dell within about 30 s.
- Unplug: Last sync times 15 min apart; plug in: 1 min apart.
- Log check: the log shows `NetworkWatch: backend "networkmanager" online ...` (the dev Qt loads glib; confirm the release bundle does too).
