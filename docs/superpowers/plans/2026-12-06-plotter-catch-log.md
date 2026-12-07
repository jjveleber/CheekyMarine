# Catch Log Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** One tap at the helm logs a catch at the boat's position, stamped with the fishing call, stored in plotter.db in wa-creel's record shape, shown as a pin that opens a sheet to set species and outcome or delete it.

**Architecture:** Migration 1.3.0 adds a `catches` table that mirrors wa-creel's record. Pure C++ in `plottercore` holds the record (`Catch`), its SQL store (`CatchStore`, one committed statement per write, tombstones never revive) and a `CatchLog` QObject that QML calls (log, edit, delete, sheet texts); `FishingCall` gains `modelStamp` (port of wa-creel `modelStamp`). `ChartController` draws the pins as one GeoJSON source pushed only when catches change and hit-tests them like AIS targets. QML adds a fish button and toast on `ChartPage`, a tap-only `CatchSheet`, and a per-view "Catches" row in the Setup call block.

**Tech Stack:** Qt 6.8 (Core, Sql, Gui, Quick), C++23, QMapLibre, Qt Test and QuickTest.

**Spec:** `docs/superpowers/specs/2026-12-06-plotter-catch-log-design.md` (the authority; section numbers below refer to it). wa-creel facts: `.superpowers/followups-batch/catch-log-prep.md` in the main checkout; wa-creel source in `~/projects/wa-creel` (read only; never change wa-creel).

## Spec corrections

1. Spec 6.3 says the stamp matches wa-creel's `getModelStamp`. The function is `modelStamp(features, data, lat, lon, now)` in `static/js/on-water/state-model.js:174`; `getModelStamp` is only the catch UI's callback name (`catch-ui.js:34`). No behavior change: Task 2 ports `modelStamp`.

Notes (not corrections, decisions this plan makes where the spec meets existing code):

- Spec 6.5 (pins in real colors dimmed at night) conflicts with `tst_palette.cpp` `nightIconsAreAmber`, which requires every `chartIcons()` image to be amber at night. Fix: the pin image is the same in every palette, dimmed at night by the layer's `icon-opacity` 0.45 (the call areas' dim factor), and that test skips `cm-catch` (Task 5).
- Spec 6.3 wants `modelTime` as the call file wrote it, but `CallState.times` keeps parsed `QDateTime`s, not the text. `QDateTime::toString(Qt::ISODate)` gives back wa-creel's Pacific strings exactly (`2026-10-25T16:00:00-07:00`); Task 2 pins that against every fixture time. A file using `+00:00` would come back as `Z`; wa-creel never writes that.
- Spec 6.4 lets a second tap on the chosen species clear it. wa-creel cannot clear a species once set (`catch-ui.js:216-226`), but `null` passes its rules, so the record shape is unchanged. Clearing does not change the sticky species.

## Global Constraints

- No em-dash character anywhere: code, comments, UI copy, commit messages, this plan's follow-ups.
- US English in new text (color, center, gray, meter).
- UI times on the 12-hour clock, like "2:20 PM" (use `clock12` from `CallDay.h`); never 14:20.
- Qt 6.8, QML, C++, MapLibre as today. No new dependency; nothing GPL. The fish icon is the bundled Tabler `fish.svg` (MIT, already in the module).
- Tap targets at least 12 mm at 1024x600 (every control is a `BigButton`; `H.checkBigButtons` in QML tests). Sheets are tap-only and paginated, no scrolling.
- Field names and values pass wa-creel's Firestore rules (`~/projects/wa-creel/firestore.rules:46-100`): species one of Chinook, Coho, Chum, Pink, Sockeye, Lingcod, Halibut, Other or NULL; outcome `retained`, `released` or NULL; `time` ISO UTC with Z, ms precision; `device_id` at most 64 chars; `model` keys only `areaId, score, state, modelTime`.
- Better no catch than a pin in the wrong place: the button works only while `ChartController::noPosition` is false, and `CatchLog::logCatch` refuses without a vessel lat and lon.
- Every create and edit is committed before the UI confirms (one statement, no open transaction).
- The pin source is rebuilt only when catches change, never on vessel updates (standing CPU goal).
- No network in tests. Every C++ change has Qt Test cases; QML through stubs in `tst_views.qml`.
- Build and test from the worktree root, always with the env prefix:
  - `env -u LD_LIBRARY_PATH PATH=$HOME/.local/bin:/usr/local/bin:/usr/bin:/bin cmake -S . -B build-plotter -G Ninja -DCM_BUILD_PLOTTER=ON -DCMAKE_PREFIX_PATH="$HOME/Qt/6.8.3/gcc_64;$HOME/.local/maplibre-qt"`
  - `env -u LD_LIBRARY_PATH PATH=$HOME/.local/bin:/usr/local/bin:/usr/bin:/bin cmake --build build-plotter -j8`
  - `env -u LD_LIBRARY_PATH PATH=$HOME/.local/bin:/usr/local/bin:/usr/bin:/bin ctest --test-dir build-plotter --output-on-failure`
  - A pass counts only from ctest's own exit status of a fresh run (no pipes, no old output files). Below, "Run X" means this env prefix plus X.
- Every commit message ends with these two lines:

```
Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>
Claude-Session: https://claude.ai/code/session_017rZaDrXotEywbEyTCwXk6U
```

## Review Focus

1. **The clock steps back between edits** (GPS or NTP corrects the tablet clock after a cold start). `updated_at` must still grow, or project 3's newer-wins merge drops the edit. Test: Task 3 `updatedAtNeverGoesBack`.
2. **The fix drops in the instant of the tap** (button still enabled, vessel state just cleared). Nothing is written, no pin, and the toast says "Catch not logged". Tests: Task 3 `logNeedsPosition`, Task 6 `test_fishTapFailure`.
3. **`modelTime` text differs from the call file's** (reformatting, seconds, offset form). The stamp equals the file's string at every step. Test: Task 2 `stampModelTimeVerbatim`.
4. **wa-creel rebuilds its areas after a catch was stamped**, so the stamp's `areaId` is not in the new areas file. The sheet shows the id with the call word; nothing crashes; the stamp is unchanged. Test: Task 3 `infoUnknownArea`.
5. **A catch viewed on a later day** (logged 11:58 PM, opened after midnight). The title carries the date ("Catch at Oct 25, 11:58 PM"); today's catches show the time only. Test: Task 3 `infoTexts`.

---

### Task 1: Migration 1.3.0, the catches table

**Files:**
- Modify: `plotter/src/core/Store.h:16` (`kSchemaVersion{1, 3, 0}`), `plotter/src/core/Store.cpp:33-71` (`std::array<Migration, 4>`, new entry)
- Test: `plotter/tests/tst_store.cpp`

**Interfaces:**
- Produces: table `catches` exactly as spec 6.1 (column order and types as written there): `id TEXT PRIMARY KEY, time TEXT NOT NULL, lat REAL NOT NULL, lon REAL NOT NULL, accuracy REAL, species TEXT, outcome TEXT, has_photo INTEGER NOT NULL DEFAULT 0, photo_version TEXT, photo_removed TEXT, device_id TEXT NOT NULL, updated_at INTEGER NOT NULL, model TEXT, deleted INTEGER NOT NULL DEFAULT 0`. No index.

- [ ] **Step 1: Write the failing tests** in `tst_store.cpp`:
  - `catchesTableAt130`: fresh open: `schemaVersion() == QVersionNumber(1, 3, 0)`; `PRAGMA table_info(catches)` lists the 14 columns in spec order with the types above; `notnull` is 1 for time, lat, lon, has_photo, device_id, updated_at, deleted; `dflt_value` is `0` for has_photo and deleted.
  - `a120FileGetsCatches`: open, then `rawExec` `DROP TABLE catches` and `UPDATE schema_version SET minor=2` (a 1.2.0 file); reopen: version 1.3.0, `SELECT count(*) FROM catches` is 0, views JSON unchanged (as in `a120FileIsLeftAlone`).
  - Update the existing asserts that name 1.2.0 as the current version (`createsSchemaWalFull` :137 and :143, `plan3DatabaseIsMigrated` :171-172, `favouriteKeyBecomesFavoriteAt120` :193) to `Store::kSchemaVersion` and `"1.3.0"`. `newerMinorOpensAndIsNotLowered` writes `minor=4` and expects 1.4.0; `severalSchemaVersionRowsUseTheHighest` inserts and deletes `(1, 4, 0)` and expects 1.4.0 (they must stay newer than current).
- [ ] **Step 2: Run** `cmake --build build-plotter -j8 && ctest --test-dir build-plotter -R tst_store --output-on-failure`. Expected: FAIL (`catchesTableAt130`, `a120FileGetsCatches`).
- [ ] **Step 3: Implement** the `{QVersionNumber(1, 3, 0), ...}` migration with `execAll` and the one `CREATE TABLE`; bump `kSchemaVersion`.
- [ ] **Step 4: Run** the same command. Expected: PASS. Then `ctest --test-dir build-plotter -R tst_appshell --output-on-failure`: PASS (it compares with `Store::kSchemaVersion`).
- [ ] **Step 5: Commit** `feat(plotter): catches table in plotter.db (schema 1.3.0)`.

### Task 2: Model stamp on FishingCall

**Files:**
- Modify: `plotter/src/core/FishingCall.h:60-75`, `plotter/src/core/FishingCall.cpp`
- Test: `plotter/tests/tst_fishingcall.cpp`

**Interfaces:**
- Consumes: `containing`, `series`, `area` (private, existing); `stepIndex`, `floor15` (`CallDay.h`).
- Produces:
```cpp
// Port of wa-creel modelStamp (state-model.js:174): {areaId, score, state, modelTime} for the first area
// holding (lat, lon) at step floor15(now); modelTime is that step's time as ISO 8601 with its UTC offset
// (toString(Qt::ISODate)). Empty when there is no call, no containing area, no series for it, or no step
// covers now. Never reads the chosen time.
QJsonObject modelStamp(double lat, double lon, const QDateTime& now) const;
// The area's name ("Jeff Head, east flank"); "" when the areas file has no such id.
Q_INVOKABLE QString areaName(const QString& id) const;
```

- [ ] **Step 1: Write the failing tests** with the existing `Rig` (`r.now = pdt(10, 25, 16, 7)` is step 28):
  - `stampInsideArea`: at `r.area(kEast).centroid`: keys exactly `areaId, score, state, modelTime`; `areaId == kEast`; `score == r.state().series[kEast].score[28]`; `state == r.state().series[kEast].state[28]` (`"none"`); `modelTime == "2026-10-25T16:00:00-07:00"`.
  - `stampUsesNowNotChosen`: `setBarOpen(true)`, `choose(pdt(10, 25, 18, 0).toMSecsSinceEpoch())`; the stamp at `r.now` still has `modelTime` `"2026-10-25T16:00:00-07:00"`.
  - `stampNullCases`: empty for (47.60, -122.35) (outside every area); for `r.area(kLone).centroid` (no series); for now `pdt(10, 26, 22, 0)` (past the last time); for `Rig({}, {})` (no call).
  - `stampModelTimeVerbatim`: for every index i of `stateObject()["times"]`, now = that time + 14 min at the east centroid gives `modelTime` equal to the fixture string i.
  - `areaNameKnown`: `areaName(kEast) == r.area(kEast).name`; `areaName("nope") == ""`.
- [ ] **Step 2: Run** `cmake --build build-plotter -j8 && ctest --test-dir build-plotter -R tst_fishingcall --output-on-failure`. Expected: FAIL (does not build).
- [ ] **Step 3: Implement** both. `score` is the raw double from the series, `state` the raw string.
- [ ] **Step 4: Run** the same command. Expected: PASS.
- [ ] **Step 5: Commit** `feat(plotter): model stamp from the fishing call`.

### Task 3: Catch record, store and CatchLog

**Files:**
- Create: `plotter/src/core/Catches.h`, `plotter/src/core/Catches.cpp`, `plotter/tests/tst_catches.cpp`
- Modify: `plotter/src/core/Settings.h`, `plotter/src/core/Settings.cpp:54-89` (two keys), `plotter/tests/tst_settings.cpp`, `plotter/CMakeLists.txt` (`src/core/Catches.cpp` in `plottercore`; `plotter_add_test(tst_catches tests/tst_catches.cpp)`)

**Interfaces:**
- Consumes: Task 1 table; Task 2 `modelStamp`, `areaName`; `clock12` (`CallDay.h`); `callWord` (`CallModel.h`); `formatValue(Field::Position, ...)` (`Fields.h`).
- Produces:
```cpp
// Settings (no Q_PROPERTY, no NOTIFY, like lastPosition):
QString deviceId() const;  void setDeviceId(const QString&);        // "" or a lower-case UUID; default ""
QString catchSpecies() const;  void setCatchSpecies(const QString&); // "" or one of the eight species; default ""

// Catches.h
inline const QStringList kCatchSpecies{"Chinook", "Coho", "Chum", "Pink", "Sockeye", "Lingcod", "Halibut", "Other"};
inline const QStringList kCatchOutcomes{"retained", "released"};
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
    std::optional<Catch> get(const QString& id);   // tombstones too
    QList<Catch> live();                            // deleted = 0, by time ascending
};
QJsonObject catchesGeoJson(const QList<Catch>& live); // a Point [lon, lat] per catch, properties {id}

class CatchLog : public QObject {
    Q_OBJECT
    Q_PROPERTY(QStringList speciesList READ speciesList CONSTANT)
public:
    // References outlive the log; `call` may be null (no stamps). Makes Settings::deviceId once
    // (QUuid, WithoutBraces) when it is "". Reads the live catches once.
    CatchLog(CatchStore& store, Settings& settings, VesselModel& vessel, const FishingCall* call,
             std::function<QDateTime()> now, QObject* parent = nullptr);
    QStringList speciesList() const { return kCatchSpecies; }
    QList<Catch> live() const;
    Q_INVOKABLE QString logCatch();   // the new id; "" with no vessel lat/lon or a failed write (nothing kept)
    // {id, title, logged, position, area, species, outcome}; {} for an unknown or deleted id.
    Q_INVOKABLE QVariantMap info(const QString& id) const;
    Q_INVOKABLE bool setSpecies(const QString& id, const QString& species); // "" clears; a species also sets catchSpecies
    Q_INVOKABLE bool setOutcome(const QString& id, const QString& outcome); // "" clears
    Q_INVOKABLE bool remove(const QString& id);                             // tombstone
    Q_INVOKABLE QString newestId() const;                                   // "" when none
signals:
    void catchesChanged(); // after every committed create, edit or delete
};
```
- Values: new catch `species` = `catchSpecies()`, `outcome` "", `model` = `call->modelStamp(lat, lon, now())`. Each edit sets `updatedAt = max(now ms, previous + 1)`; an edit to the same value writes nothing and returns true; an unknown species or outcome, or an unknown or deleted id, returns false and writes nothing.
- `info` texts: `logged` = `clock12(time)`; `title` = "Catch at " + `logged` when the local date is now's, else "Catch at " + `QLocale::c()` "MMM d, " + `logged`; `position` = `formatValue(Field::Position, state with lat and lon, {})` with "\n" replaced by ", "; `area` = (`call->areaName(areaId)`, or `areaId` when that is "") + ": " + `callWord(state)`, or "" without a stamp.

- [ ] **Step 1: Write the failing tests.** `tst_catches.cpp` sets `TZ=America/Los_Angeles` like `tst_fishingcall.cpp:20`, and has a rig with a `Store`, `Settings`, `VesselModel`, a `CallStore` on the call fixtures, `FishingCall`, `CatchStore`, `CatchLog` and a settable clock at `2026-10-25 16:07 -07:00`:
  - `logNeedsPosition`: no position: `logCatch() == ""`, `live()` empty, no `catchesChanged`, table empty.
  - `logWritesRecord`: at the east area centroid: id matches `^[0-9a-f]{8}-[0-9a-f]{4}-4[0-9a-f]{3}-[89ab][0-9a-f]{3}-[0-9a-f]{12}$`; `get(id)` has time `"2026-10-25T23:07:00.000Z"`, the lat and lon, no accuracy, species "", outcome "", hasPhoto false, deviceId equal to `settings.deviceId()` (a UUID), updatedAt the clock's ms, model equal to `call.modelStamp(lat, lon, now)`, deleted false; SQL shows `accuracy`, `species`, `outcome`, `photo_version`, `photo_removed` IS NULL; `catchesChanged` once.
  - `logCommittedOnReturn`: right after `logCatch`, a second `QSQLITE` connection to the same plotter.db counts 1 row.
  - `noStampOutsideAreas`: at (47.60, -122.35): `model` IS NULL in SQL, `info(id)["area"] == ""`.
  - `stickySpecies`: `setSpecies(a, "Coho")` sets `catchSpecies() == "Coho"`; the next `logCatch` has species "Coho"; `setSpecies(b, "")` clears b and the sticky stays "Coho".
  - `badValuesRefused`: `setSpecies(id, "Trout")`, `setOutcome(id, "kept")`, `setSpecies("nope", "Coho")` are false and change nothing.
  - `editBumpsUpdatedAt`: clock + 1 min, `setOutcome(id, "retained")`: updatedAt is the new ms; `setOutcome(id, "")`: outcome IS NULL; the same value twice writes once (updatedAt unchanged).
  - `updatedAtNeverGoesBack`: clock - 10 min, `setOutcome(id, "released")`: updatedAt == previous + 1.
  - `deleteIsTombstone`: `remove(id)`: `live()` lacks it, `get(id)->deleted`, updatedAt bumped, `info(id)` empty, `setSpecies(id, "Coho")` false; `CatchStore::save` of the old live copy returns false and the row stays deleted.
  - `deviceIdMadeOnce`: deviceId "" before the first `CatchLog`, a UUID after; a second `CatchLog` keeps it.
  - `infoTexts`: title "Catch at 4:07 PM", logged "4:07 PM", position as built above, area `r.area(kEast).name + ": Nothing yet"`; a catch logged at 23:58 local and viewed with the clock at 00:10 next day has title "Catch at Oct 25, 11:58 PM".
  - `infoUnknownArea`: a stored catch whose model `areaId` is `"99.0000_123.0000"`, state `fish`: area `"99.0000_123.0000: Fish now"`.
  - `geoJsonPoints`: two catches give two Point features with `[lon, lat]` and `properties.id`.
  - `newestId`: "" when empty; the later of two catches.
  - In `tst_settings.cpp`, `catchKeys`: both default ""; `setCatchSpecies("Trout")` and `setDeviceId("x")` are refused; good values survive a new `Settings` on the same store.
- [ ] **Step 2: Run** the configure line from Global Constraints (new test target), then `cmake --build build-plotter -j8 && ctest --test-dir build-plotter -R "tst_catches|tst_settings" --output-on-failure`. Expected: FAIL.
- [ ] **Step 3: Implement.** Settings keys in `defs()`: `deviceId` with `matches("\\A([0-9a-f]{8}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{12})?\\z")`, `catchSpecies` with `oneOf({"", "Chinook", ...})` (literal list; Settings does not include Catches.h). `CatchLog` keeps `m_live` and changes it only after a successful `save`.
- [ ] **Step 4: Run** the same command. Expected: PASS.
- [ ] **Step 5: Commit** `feat(plotter): catch records, store and CatchLog`.

### Task 4: Per-view Catches setting

**Files:**
- Modify: `plotter/src/core/Views.h:34-43`, `plotter/src/core/Views.cpp:13-14,81-107,140-149`, `plotter/src/core/ViewDraft.cpp:232-236`, `plotter/qml/SetupSheet.qml:177-186`
- Test: `plotter/tests/tst_views.cpp`, `plotter/tests/tst_viewsmodel.cpp`, `plotter/tests/qml/tst_editor.qml:974-1032`

**Interfaces:**
- Produces: `ViewCall` gains `QString catches = "show"` (declared after `chip`, before `extra`, so the 8-value aggregate in `callRoundTrip` still compiles); allowed `show`, `hide`; JSON key `"catches"`; `ViewDraft::call()` carries `"catches"`. Setup row `call-catches` with heading "Catches" and buttons Show, Hide, right after the `areas` row; grayed with the others when On is off.

- [ ] **Step 1: Write the failing tests:**
  - `tst_views.cpp`: `callRoundTrip` sets `catches = "hide"` and round-trips it; `callDefaults` expects `catches == "show"` (no key); `callBadValues` with `"catches":"maybe"` reads `show`.
  - `tst_viewsmodel.cpp` `draftSetCall`: `setCall("catches", "hide")` gives `call()["catches"] == "hide"` and dirty; `setCall("catches", "maybe")` changes nothing.
  - `tst_editor.qml`: add `["call-catches", ["Show", "Hide"]]` after `call-areas` in the `test_callRows` list and `"call-catches": "Show"` to the defaults map; `test_callOffGrays` then covers it.
- [ ] **Step 2: Run** `cmake --build build-plotter -j8 && ctest --test-dir build-plotter -R "tst_views|tst_viewsmodel|tst_qml" --output-on-failure`. Expected: FAIL.
- [ ] **Step 3: Implement**: `kKnownCallKeys`, a `kEntries` line, `viewToJson`, `ViewDraft::call()`, the Setup model line `["catches", "Catches", [["show", "Show"], ["hide", "Hide"]]]`.
- [ ] **Step 4: Run** the same command. Expected: PASS.
- [ ] **Step 5: Commit** `feat(plotter): per-view Catches setting`.

### Task 5: Pins on the chart

**Files:**
- Modify: `plotter/src/core/Overlays.h:10-24`, `plotter/src/app/Icons.h`, `plotter/src/app/Icons.cpp:113-123`, `plotter/src/core/ChartController.h`, `plotter/src/core/ChartController.cpp` (`onStyleLoaded` :534, `applyCallStyle` :811, `setCallStyle` :839, next to `targetAt` :648)
- Test: `plotter/tests/tst_chartcontroller.cpp`, `plotter/tests/tst_palette.cpp`

**Interfaces:**
- Consumes: Task 3 `Catch`, `catchesGeoJson`; Task 4 `catches` in the view call map.
- Produces:
```cpp
// OverlayIds
inline constexpr const char* kCatchesSource = "cm-catches";
inline constexpr const char* kCatchLayer = "cm-catch-icon";
inline constexpr const char* kCatchImage = "cm-catch";
// ChartController
// Catch pins (catch log spec 6.5): kept, pushed now (if the style is loaded) and after every style load.
// The only path that rebuilds cm-catches.
void setCatches(const QList<Catch>& live);
// Id of the nearest pin within radiusPx of px (item pixels); "" when none or while pins are hidden.
Q_INVOKABLE QString catchAt(QPointF px, double radiusPx) const;
```
- Layer: `{"id":"cm-catch-icon","type":"symbol","source":"cm-catches","layout":{"icon-image":"cm-catch","icon-allow-overlap":true,"icon-ignore-placement":true,"visibility":...},"paint":{"icon-opacity":...}}`, added with `beforeId` `"cm-ais-vector"` (above tracks and call areas, below AIS and own ship). Visible when the view call map has `on` true and `catches` not `"hide"` (set through the existing `setCallStyle`; nothing before the first call). `icon-opacity` 0.45 at night, else 1.
- Image `cm-catch`: wa-creel's `FISH_PATH` (`M2 9C6 2.5 17 1.5 22.5 9 17 16.5 6 15.5 2 9ZM22 9 29 3V15Z`, a 30 x 18 box) scaled to 8 mm long on a square canvas, fill `#e0119d`, white outline `max(1.0, 0.25 * pxPerMm)` px. The same image in every palette.

- [ ] **Step 1: Write the failing tests:**
  - `tst_chartcontroller.cpp` `catchLayerBetweenTracksAndAis`: after a style load, `setCallAreas`, and `setCatches` of two catches: `layerBefore["cm-catch-icon"] == "cm-ais-vector"`; in `layerIds` it is above `cm-track-active-line` and `cm-call-fill` and below `cm-ais-icon` and `cm-own-boat`; the source has 2 features.
  - `catchesNotPushedOnVessel`: count `geojson:cm-catches` in `calls`; 50 vessel updates that move the boat leave the count unchanged; another `setCatches` with the same list adds none (hash skip), a changed list adds one.
  - `catchesSurviveStyleReload`: a palette change re-adds the source with the same features and the layer once; night `icon-opacity` 0.45, day 1.
  - `catchesFollowCallStyle`: `setCallStyle({on: true})` visibility visible; `{on: true, catches: "hide"}` none; `{on: false}` none; `catchAt` returns "" while hidden.
  - `catchAtNearest`: two catches 5 px apart on the fake screen; a tap 2 px from the second returns its id at radius 8; a tap 20 px away returns "".
  - `tst_palette.cpp`: `iconSizes` expects 6 icons and `kCatchImage` 32 x 32 at 4 px/mm; `nightIconsAreAmber` counts 6 and skips `kCatchImage` (comment: catch pins keep real colors, dimmed by the layer, spec 6.5); new `catchPinColors`: the canvas center pixel is within 8 per channel of `#e0119d` and at least one opaque pixel is near white.
- [ ] **Step 2: Run** `cmake --build build-plotter -j8 && ctest --test-dir build-plotter -R "tst_chartcontroller|tst_palette" --output-on-failure`. Expected: FAIL.
- [ ] **Step 3: Implement.** `onStyleLoaded` pushes `cm-catches` (even empty) and adds the layer after the runtime layers; `applyCallStyle` also sets the catch layer's visibility; `catchAt` walks the kept catches with `m_map.toScreen` like `targetAt`. Update the `chartIcons` doc comment.
- [ ] **Step 4: Run** the same command. Expected: PASS.
- [ ] **Step 5: Commit** `feat(plotter): catch pins on the chart`.

### Task 6: Fish button, toast, catch sheet and pin taps

**Files:**
- Create: `plotter/qml/CatchSheet.qml`
- Modify: `plotter/qml/ChartPage.qml` (properties near :40-90, map `TapHandler` :257, legend button :544, sheets :563), `plotter/qml/Main.qml:205-216` (`catchLog` property, passed to `ChartPage`), `plotter/CMakeLists.txt` (`qml/CatchSheet.qml` in `QML_FILES`)
- Test: `plotter/tests/qml/tst_views.qml`

**Interfaces:**
- Consumes: Task 3 `CatchLog` (`logCatch`, `info`, `setSpecies`, `setOutcome`, `remove`, `speciesList`, `catchesChanged`); Task 4 `draft.call.catches`; Task 5 `chart.catchAt`.
- Produces:
  - `CatchSheet { property var log; property string catchId; signal closed() }`: an in-page Rectangle like `AreaSheet` (z 10, swallows touches, tap-only, paginated with the AreaSheet `paginate` pattern, footer `<`, "n of m", `>` and Done). Rows: title (`catchTitle`), position (`catchPosition`), area line (`catchArea`, hidden when ""), heading "Species" and a Flow of 8 BigButtons `catchSpecies-<Name>` (chosen one highlighted; tapping it again sets ""), heading "Outcome" and `catchOutcome-retained` "Retained", `catchOutcome-released` "Released" (same toggle), `catchDelete` "Delete" which shows `catchDeleteQuestion` "Delete this catch?" with `catchDeleteYes` "Delete" and `catchDeleteNo` "Cancel". Done is `catchDone`. Re-reads `log.info(catchId)` on `catchesChanged`; closes itself when `info` comes back empty.
  - `ChartPage`: `property QtObject catchLog: null`; `readonly property bool catchesOn: callOn && catchLog !== null && draft.call.catches !== "hide"`; `property string sheetCatch: ""`, `openCatch(id)` (closes the area sheet first), `closeCatch()`; `openArea` closes the catch sheet first (one sheet at a time); `catchesOn` going false closes it; `property int catchToastMs: 3000`.
  - Fish button `catchButton`: a BigButton with `Icon { name: "fish" }` (7 mm); visible when `catchesOn && !editing && selectedSlot === ""` (not tied to `barShown`: one tap at the helm even with the tab bar hidden); `enabled: !chart.noPosition`, and while disabled it also shows the label "No position". Placement: a left Column (`leftColumn`) holding `catchButton` then the existing `legendButton`, mirroring the zoom column: when `blTop - tlBottom >= height` it sits at `cornerArea.x`, centered in that gap; else right of the TL and BL corners at `Math.max(tlRight, blRight) + margin` (add `tlRight` with a Binding like `blRight`). The legend keeps its objectName and visibility rule and loses its own anchors.
  - Tap: `const id = catchLog.logCatch()`; a non-empty id shows the toast "Catch logged " + `info(id).logged` and opens the sheet; "" shows "Catch not logged". Toast `catchToast`: a chip in `chipsColumn` (alert look for the failure), hidden after `catchToastMs`.
  - Map taps (`TapHandler` :257): AIS first (unchanged); else, when `catchesOn`, `chart.catchAt(p, Units.mm(8))`, a hit opens the catch sheet (no area check, no plainTap); else the area path as today. Any tap that opens nothing closes an open catch sheet.

- [ ] **Step 1: Write the failing QML tests** in `tst_views.qml`. Add a `catchStub` (`speciesList`, `nextId` answered by `logCatch`, per-id records, `edits` as `[kind, id, value]`, `removed`, `info(id)` giving title "Catch at 2:20 PM", logged "2:20 PM", position, area "Jeff Head, east flank: Fish now" and the record's species and outcome, `signal catchesChanged()`); `chartStub` gains `catchHit` and `catchAt(p, r)` recording calls; `makeMain` takes the catch log as a fourth argument and `fishMain` passes `catchStub`.
  - `test_fishButtonPlacement` (1024x600, 1280x800, `chartStub.follow = false`): `catchButton` visible, at least 12 mm, its icon name "fish", inside the corner area, overlapping no visible slot, zoom button, `legendButton`, `recenterButton`, `callClockButton` or chip.
  - `test_fishButtonHidden`: hidden while the editor is open, with `catches: "hide"`, with the call off; visible after the tab bar hides.
  - `test_fishButtonNoPosition`: `chartStub.noPosition = true`: disabled, a visible "No position" label inside it, a click logs nothing.
  - `test_fishTapLogsAndOpens`: click: `logCatch` called once, `catchToast` text "Catch logged 2:20 PM", `catchSheet` visible with `catchId == "c1"`, `catchTitle` "Catch at 2:20 PM"; with `catchToastMs` 50 the toast hides.
  - `test_fishTapFailure`: `nextId = ""`: toast "Catch not logged", no sheet.
  - `test_speciesToggles`: `catchSpecies-Coho` records `["species", "c1", "Coho"]` and is highlighted; a second click records `["species", "c1", ""]`.
  - `test_outcomeToggles`: same for `catchOutcome-retained` and `-released`.
  - `test_deleteConfirms`: `catchDelete` shows "Delete this catch?"; Cancel removes nothing; Delete then `catchDeleteYes` calls `remove("c1")` and closes the sheet.
  - `test_doneKeepsCatch`: Done closes the sheet; nothing removed.
  - `test_pinTapOpensSheet`: `catchHit = "c7"`: a map tap opens the catch sheet for c7, `areaAt` not called, `plainTap` not emitted; with an AIS `target` set, no catch sheet.
  - `test_pinsHiddenNoPinTap`: `draft.setCall("catches", "hide")`: a map tap never calls `catchAt` and is a plain tap.
  - `test_oneSheetAtATime`: area sheet open, pin tap: area sheet closed, catch sheet open; then an area tap: the reverse.
  - `test_catchSheetPages1024`: at 1024x600 the sheet lies inside the page, `H.checkBigButtons` passes on it, and stepping `catchNext` through every page reaches all 8 species, both outcomes, Delete and Done.
- [ ] **Step 2: Run** `cmake --build build-plotter -j8 && ctest --test-dir build-plotter -R tst_qml --output-on-failure`. Expected: FAIL.
- [ ] **Step 3: Implement** `CatchSheet.qml` and the `ChartPage` and `Main.qml` changes.
- [ ] **Step 4: Run** the same command. Expected: PASS, including the existing `tst_pages.qml` control-clearance tests after the legend move.
- [ ] **Step 5: Commit** `feat(plotter): fish button and catch sheet`.

### Task 7: App wiring, --sheet catch and screenshot checkpoint

**Files:**
- Modify: `plotter/src/app/main.cpp` (after `FishingCall call` :295; chart wiring near :373-399; `sheets` list :214 and `sheetOpt` help :158; `setInitialProperties` :416-431), `plotter/qml/Main.qml:113` (`Component.onCompleted`)
- Test: `plotter/tests/qml/tst_views.qml`

**Interfaces:**
- Consumes: everything above.

- [ ] **Step 1: Write the failing QML test** `test_sheetCatchOpensNewest`: `makeMain` with `sheet: "catch"` (an extra-properties argument) and `catchStub.newestId()` answering "c3": the catch sheet shows c3 once the view loads; with `newestId()` "" no sheet opens.
- [ ] **Step 2: Run** `cmake --build build-plotter -j8 && ctest --test-dir build-plotter -R tst_qml --output-on-failure`. Expected: FAIL.
- [ ] **Step 3: Implement.** `main.cpp`: `CatchStore catchStore(*store);` and `CatchLog catchLog(catchStore, settings, vessel, &call, [] { return QDateTime::currentDateTime(); });` after `call`; after `chart` exists, `chart.setCatches(catchLog.live())` and connect `CatchLog::catchesChanged` to the same; add `{"catchLog", QVariant::fromValue(&catchLog)}`; `"catch"` in `sheets` and the `--sheet` help. `Main.qml`: `property QtObject catchLog: null`, and in `Component.onCompleted` after `showCurrentView()`, when `sheet === "catch"` and `catchLog`, open `chartPage.openCatch(catchLog.newestId())` if it is not "".
- [ ] **Step 4: Run the full suite** (configure, build, `ctest --test-dir build-plotter --output-on-failure`). Expected: every test PASS, judged by ctest's exit status.
- [ ] **Step 5: Screenshot checkpoint.** In a fresh scratch data dir: copy `plotter/tests/fixtures/call/state.json` and `areas.json` into `<dir>/fishing-call/`, start the app once with `--data <dir> --exit-after-ms 3000` to create plotter.db, then insert one catch at the east flank centroid with `python3 -I` and the stdlib `sqlite3` module (species Coho, outcome retained, a stamp). Grab, at `--window 1024x600` and `--window 1280x800`, with `--data <dir> --no-call-fetch --view Fish --position 47.7455,-122.4396 --screenshot <png> --screenshot-after-ms 6000`: the fish button (grayed "No position", as there is no fix) and the pin, then with `--sheet catch` the sheet, in `--palette day` and `--palette night`. Stop and show the owner the button spot and the sheet; apply the owner's changes before the commit. Owed on CapnButts after release (vcan replay recipe): the enabled button, one real tap, the toast and a power cut right after a tap.
- [ ] **Step 6: Commit** `feat(plotter): wire the catch log into the app`.
