# Fishing Call Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Show wa-creel's On Water fishing call (shelf-edge areas colored by score, a day bar, an area sheet, three slot fields) on the plotter's chart views as a per-view setting, from files downloaded when the tablet is online.

**Architecture:** Pure C++ in `plottercore` parses and validates wa-creel's two files, ports wa-creel's sheet and day-bar helpers, caches the files atomically, and fetches them on a 15 min schedule through an injectable HTTP interface. A `FishingCall` QObject owns the cached call and the chosen time and answers the UI and the slot fields. `ChartController` draws the areas as one GeoJSON source whose features carry every step's score, so moving the time changes one paint expression instead of the data. QML adds a Setup section, a day bar with scrub buttons, an age chip and an area sheet.

**Tech Stack:** Qt 6.5+ (Core, Network, Quick), C++23 (`std::expected`), QMapLibre, Qt Test and QuickTest.

**Spec:** `docs/superpowers/specs/2026-12-06-plotter-fishing-call-design.md` (approved by the owner 2026-12-06). Read it before any task; section numbers below refer to it. wa-creel sources it ports are in `~/projects/wa-creel` (read only; never change wa-creel).

## Global Constraints

- No GPL code or assets. No new third-party dependency.
- No em-dash anywhere: code, comments, UI copy, commit messages.
- US English in new text (color, center, favorite, meter).
- Sizes in mm through `Units`; 12 mm control floor; 15 mm tabs.
- Live views are tap-only except drag on the day bar (owner-approved exception).
- Bars shrink the chart viewport; they never cover it.
- No network in tests. Every new C++ model or store change has Qt Test cases; QML through the stub map.
- Screenshots at 1024x600 and 1280x800 at the final checkpoint.
- Base URL default `https://wa-creel.jeremyveleber.com`; state at `/api/onwater/state`, areas at `/static/data/onwater_areas.json`.
- Stale after 7 h (`STALE_AFTER_S = 7 * 3600`) or when the file says `stale: true`.
- The plotter never recomputes the model: it uses the file's `score` and `state`.
- None views (Big numbers) get nothing: no Setup section, no call fields in cells.
- Commit attribution lines from the session's system reminder end every commit message.

## Review Focus

1. **The clock runs past the end of the call while the tablet sits offline** (overnight, a day with no hotspot). Areas go grey, the chip says "No call for this time" and fields say "No call"; nothing wraps or reuses an old step. Test: Task 6 `pastEndOfCall`.
2. **A download is cut off, or the server answers 200 with an HTML error page.** The old cached call stays and keeps drawing; the result line says the call could not be read. Tests: Task 4 `badBodyKeepsOld`, Task 5 `htmlBodyKeepsOld`.
3. **wa-creel rebuilds its areas** (ids change) while the tablet has the old outlines. The next check refetches the outlines; until then unknown ids are skipped, nothing crashes, and known areas still color. Tests: Task 5 `unknownIdRefetchesAreas`, Task 6 `unknownIdsSkipped`.
4. **No position, or the boat between areas, or the boat in two overlapping rings.** Area field says "No position", "Open water" with or without a nearest, or the first containing area, never an empty slot. Test: Task 6 `areaFieldCases`.
5. **Daylight saving change days** (2026-11-01, 2027-03-14 in Seattle). The day window, dawn and dusk and every HH:mm label use local time on those days. Test: Task 3 `dstDays`.

---

### Task 1: Call file parsing and fixtures

**Files:**
- Create: `plotter/src/core/CallData.h`, `plotter/src/core/CallData.cpp`
- Create: `plotter/tests/tst_calldata.cpp`
- Create: `plotter/tests/fixtures/call/state.json`, `plotter/tests/fixtures/call/areas.json`, `plotter/tests/fixtures/call/README.md`
- Modify: `plotter/CMakeLists.txt` (add sources to `plottercore`; `plotter_add_test(tst_calldata tests/tst_calldata.cpp)`)

**Interfaces:**
- Produces:
```cpp
struct CallArea {
    QString id, name, side;
    int depthMinFt = 0, depthMaxFt = 0;
    QList<LatLon> ring;      // the Polygon's outer ring, GeoJSON order (lon, lat) converted to LatLon
    LatLon centroid;         // centroid_lat, centroid_lon
};
struct CallSeries {
    QList<double> speedKt, fed, score;
    QStringList state;       // fish, fair, marginal, none
};
struct CallState {
    QDateTime generatedAt;
    int stepMinutes = 15;
    QList<QDateTime> times;  // with their UTC offsets as sent
    bool stale = false;
    QHash<QString, CallSeries> series; // by area id
};
std::expected<CallState, QString> parseCallState(const QByteArray& json);
std::expected<QList<CallArea>, QString> parseCallAreas(const QByteArray& geojson);
```

- [ ] **Step 1: Build the fixtures.** From `~/projects/wa-creel/wdfw_creel_data/onwater/latest.json` and `~/projects/wa-creel/static/data/onwater_areas.json`, keep the areas whose centroid is within lat 47.72 to 47.78, lon -122.49 to -122.43 (Jeff Head), plus one area id present in the areas file and absent from latest.json (there are six). Write `state.json` with the same top-level keys plus `"available": true, "stale": false` and `wb` removed (the server drops it), and `areas.json` as a FeatureCollection of the kept features. README.md says where they came from and the command used. Keep both under 200 KB.
- [ ] **Step 2: Write the failing tests** in `tst_calldata.cpp`:
  - `parsesFixtureState`: `times.size()` equals the fixture's, `stepMinutes == 15`, every series has four arrays of `times.size()`, `generatedAt` equals the fixture's `generated_at`.
  - `parsesFixtureAreas`: count equals the fixture's; one known id has its `name`, `side`, depths and a ring of more than 3 points with `ring[0].lat` near 47.7.
  - `rejectsShortArray` (one `score` array one entry short): error.
  - `rejectsUnevenTimes` (one time moved 5 min): error.
  - `rejectsEmptyTimes`, `rejectsMalformedJson`, `rejectsUnavailable` (`"available": false`): error.
  - `rejectsAreaWithoutId`: error.
- [ ] **Step 3: Run** `ctest --test-dir build-plotter -R tst_calldata --output-on-failure`. Expected: FAIL (does not build).
- [ ] **Step 4: Implement** both functions with `QJsonDocument`. Error strings are short English sentences (logged, not shown).
- [ ] **Step 5: Run** the same command. Expected: PASS.
- [ ] **Step 6: Commit** `feat(plotter): parse wa-creel call state and areas`.

### Task 2: Sheet and color helpers (port of wa-creel `state-model.js`)

**Files:**
- Create: `plotter/src/core/CallModel.h`, `plotter/src/core/CallModel.cpp`, `plotter/tests/tst_callmodel.cpp`
- Modify: `plotter/CMakeLists.txt`

**Interfaces:**
- Consumes: Task 1 `CallArea`, `CallSeries`; `UnitPrefs`, `unitLabel` from `Fields.h`.
- Produces:
```cpp
QColor scoreColor(double score);                 // wa-creel RAMP, clamped to [0,1]
QString callWord(const QString& state);          // "Fish now", "Fair", "Marginal", else "Nothing yet"
QString strengthWord(double fed);                // strong >= 0.66, moderate >= 0.33, light > 0.1, else none
struct BestWindow { QDateTime start, end, peakAt; QString tier; };
struct AreaInfo {
    double speedKt = 0; QString trend;           // easing, building, steady (0.05 kt dead band)
    double fed = 0; bool pushing = false; std::optional<QDateTime> lastPush;
    QString state; double score = 0;
    std::optional<BestWindow> best;              // over BEST_HORIZON_STEPS = 48
};
AreaInfo areaAt(const CallSeries& s, int idx, const QList<QDateTime>& times);
struct SheetLines { QString verdict, bottom, bait, best, depth; };
SheetLines sheetLines(const AreaInfo& info, const CallArea& area, const UnitPrefs& units);
QList<int> fishCounts(const QList<const CallSeries*>& series, int idxA, int idxB); // state == "fish" only
```

- [ ] **Step 1: Write the failing tests.** Port every case in `~/projects/wa-creel/static/js/on-water/state-model.test.js` that covers `scoreColor`, `strengthWord`, `areaAt` and `lines`, and the `fishCounts` cases in `day-window.test.js`, as Qt Test functions with the same inputs and expected values. Add:
  - `rampStops`: `scoreColor(0) == #5b6b7b`, `0.1 == #f08c3c`, `0.25 == #f0c34c`, `0.5 == #a8d94c`, `0.75 == #35d07f`, `1 == #5effa8`, `-1` clamps to `#5b6b7b`.
  - `sheetLinesUnits`: with knots and feet the strings equal wa-creel's `lines()` output except the unit label is `unitLabel` (`kn` for knots); with meters the depth line reads in m.
  - `baitWording`: exactly "No bait memory", "Moderate, pushing up now", "Moderate, last push 09:40", "Moderate, fading" for the matching inputs.
- [ ] **Step 2: Run** `ctest --test-dir build-plotter -R tst_callmodel --output-on-failure`. Expected: FAIL.
- [ ] **Step 3: Implement** by porting the JS function by function. `sheetLines` formats times as local `HH:mm`, speed with one decimal in the user's speed unit, depths rounded in the user's depth unit, and omits wa-creel's `sub` line (the sheet builds its own name and distance lines).
- [ ] **Step 4: Run** the same command. Expected: PASS.
- [ ] **Step 5: Commit** `feat(plotter): port wa-creel sheet and color helpers`.

### Task 3: Day window (port of wa-creel `day-window.js`)

**Files:**
- Create: `plotter/src/core/CallDay.h`, `plotter/src/core/CallDay.cpp`, `plotter/tests/tst_callday.cpp`
- Modify: `plotter/CMakeLists.txt`

**Interfaces:**
- Consumes: `sunEvents(QDate utcDate, double lat, double lon)` from `Sun.h`.
- Produces:
```cpp
QDateTime floor15(const QDateTime& t);
QDateTime ceil15(const QDateTime& t);
struct DayWindow { QDateTime start, end, dawn, dusk; bool tomorrow = false; };
// Local calendar day of `now` at `at`: start = floor15(civil dawn - 240 min), end = ceil15(civil dusk + 240 min).
// Once now >= end, the window is tomorrow's and tomorrow = true.
DayWindow dayWindow(const QDateTime& now, LatLon at);
int stepIndex(const QList<QDateTime>& times, const QDateTime& t); // index of t (floored to 15 min), -1 outside
QString lookingAtCopy(const QDateTime& chosen, const QDateTime& now, const DayWindow& day); // port of lookingAtCopy
```

- [ ] **Step 1: Write the failing tests.** Port every case in `day-window.test.js` for `floor15`, `ceil15`, `dayWindow`, `stepIndex`, `lookingAtCopy`. Add:
  - `seattle20261019`: at 47.6 N, 122.3 W, 2026-10-19 12:00 local, dawn 07:03 and dusk 18:47 within 2 min, window 03:00 to 22:45.
  - `flipsToTomorrow`: one minute after `end`, `tomorrow == true` and `start` is on the next local date.
  - `dstDays`: 2026-11-01 and 2027-03-14 at Seattle give windows on the right local date, `end > start`, and labels in local time.
- [ ] **Step 2: Run** `ctest --test-dir build-plotter -R tst_callday --output-on-failure`. Expected: FAIL.
- [ ] **Step 3: Implement.** `sunEvents` takes a UTC date: pick the civil dawn and dusk whose local date is the target day from the UTC dates before, of and after it.
- [ ] **Step 4: Run** the same command. Expected: PASS.
- [ ] **Step 5: Commit** `feat(plotter): day window for the fishing call`.

### Task 4: Call cache

**Files:**
- Create: `plotter/src/core/CallStore.h`, `plotter/src/core/CallStore.cpp`, `plotter/tests/tst_callstore.cpp`
- Modify: `plotter/CMakeLists.txt`

**Interfaces:**
- Consumes: Task 1 parsers.
- Produces:
```cpp
class CallStore {
public:
    explicit CallStore(QString dir); // creates dir; files state.json, areas.json, meta.json
    struct Meta { QString etag, lastModified; QDateTime areasCheckedAt, lastCheckAt; };
    std::optional<QByteArray> state() const;
    std::optional<QByteArray> areas() const;
    Meta meta() const;
    bool saveState(const QByteArray& body, const QString& etag);        // parseCallState first; QSaveFile; false keeps old
    bool saveAreas(const QByteArray& body, const QString& lastModified); // parseCallAreas first; same rule
    void saveMeta(const Meta& meta);
};
```

- [ ] **Step 1: Write the failing tests** (in a `QTemporaryDir`):
  - `roundTrip`: save fixture state and areas, a new `CallStore` on the same dir returns the same bytes and the etag and lastModified given.
  - `badBodyKeepsOld`: after a good save, `saveState` with half the fixture's bytes, and again with `<html>502</html>`, returns false and `state()` is still the good bytes.
  - `emptyDir`: `state()` and `areas()` are `std::nullopt`, `meta()` is empty.
  - `metaSurvives`: `saveMeta` then a new store reads the same four values.
- [ ] **Step 2: Run** `ctest --test-dir build-plotter -R tst_callstore --output-on-failure`. Expected: FAIL.
- [ ] **Step 3: Implement** with `QSaveFile` (atomic replace) and a small JSON `meta.json`.
- [ ] **Step 4: Run** the same command. Expected: PASS.
- [ ] **Step 5: Commit** `feat(plotter): cache for the fishing call files`.

### Task 5: Fetcher and base URL setting

**Files:**
- Create: `plotter/src/core/CallFetcher.h`, `plotter/src/core/CallFetcher.cpp`, `plotter/tests/tst_callfetcher.cpp`
- Modify: `plotter/src/core/Settings.h`, `plotter/src/core/Settings.cpp` (key `callBaseUrl`, default `https://wa-creel.jeremyveleber.com`, valid when it matches `\Ahttps?://`), `plotter/tests/tst_settings.cpp`, `plotter/CMakeLists.txt`

**Interfaces:**
- Consumes: Task 4 `CallStore`; Task 1 parsers.
- Produces:
```cpp
class HttpGetter {
public:
    struct Reply { int status = 0; QByteArray body; QHash<QByteArray, QByteArray> headers; QString error; };
    virtual ~HttpGetter() = default;
    virtual void get(const QUrl& url, const QHash<QByteArray, QByteArray>& headers, std::function<void(Reply)> done) = 0;
};
class QtHttpGetter : public HttpGetter { /* QNetworkAccessManager; lets Qt add Accept-Encoding so it inflates gzip */ };
class CallFetcher : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString lastResult READ lastResult NOTIFY lastResultChanged)
    Q_PROPERTY(QDateTime lastCheck READ lastCheck NOTIFY lastResultChanged)
public:
    static constexpr int kIntervalMs = 15 * 60 * 1000;
    CallFetcher(HttpGetter& http, CallStore& store, std::function<QDateTime()> now, QObject* parent = nullptr);
    void setBaseUrl(const QUrl& base);
    void start();               // one check now, then every kIntervalMs
    Q_INVOKABLE void updateNow(); // a check now; ignored while one is running
    QString lastResult() const;
signals:
    void callChanged();         // a new state or areas file was saved
    void lastResultChanged();
};
```
- Result lines (exact): "New call from HH:MM" (local time of `generated_at`), "No change", "Could not reach wa-creel", "wa-creel sent a call the plotter could not read".

- [ ] **Step 1: Write the failing tests** with a fake `HttpGetter` that records requests and answers from a queue:
  - `firstCheckFetchesBoth`: empty store: GET state, then GET areas; both saved; `callChanged` once; result "New call from HH:MM".
  - `sendsEtag`: second check sends `If-None-Match` with the stored ETag; a 304 gives "No change" and no `callChanged`.
  - `htmlBodyKeepsOld`: 200 with `<html>` body: old state kept, result "wa-creel sent a call the plotter could not read".
  - `networkError`: fake error: result "Could not reach wa-creel", store untouched.
  - `unknownIdRefetchesAreas`: a new state naming an id not in cached areas triggers an areas GET in the same check.
  - `areasDailyWithIfModifiedSince`: areas are refetched when `areasCheckedAt` is over 24 h old, with `If-Modified-Since` from the stored `Last-Modified`; a 304 updates only `areasCheckedAt`.
  - `oneAtATime`: `updateNow()` during a running check sends nothing more.
  - `interval`: the timer interval equals `kIntervalMs`.
  - In `tst_settings`: `callBaseUrl` default and that `ftp://x` is refused.
- [ ] **Step 2: Run** `ctest --test-dir build-plotter -R "tst_callfetcher|tst_settings" --output-on-failure`. Expected: FAIL.
- [ ] **Step 3: Implement.** Order per check: state first; areas when missing, when the new state has an unknown id, or when the daily check is due.
- [ ] **Step 4: Run** the same command. Expected: PASS.
- [ ] **Step 5: Commit** `feat(plotter): fetch the fishing call when online`.

### Task 6: FishingCall object

**Files:**
- Create: `plotter/src/core/FishingCall.h`, `plotter/src/core/FishingCall.cpp`, `plotter/tests/tst_fishingcall.cpp`
- Modify: `plotter/CMakeLists.txt`

**Interfaces:**
- Consumes: Tasks 1 to 4; `VesselModel`, `Settings::unitPrefs()`, `distanceM` from `Geo.h`.
- Produces:
```cpp
class FishingCall : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool hasCall READ hasCall NOTIFY changed)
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
    void reload();                                   // from the store; connect to CallFetcher::callChanged
    Q_INVOKABLE void choose(qint64 msSinceEpoch);    // snapped to 15 min, clamped to the day window
    Q_INVOKABLE void stepBy(int steps);
    Q_INVOKABLE void backToNow();
    Q_INVOKABLE QString areaAt(double lat, double lon) const;   // first containing area id, "" if none
    Q_INVOKABLE QString areaForSheet() const;                    // own ship's area, else nearest within 2 nm, else ""
    Q_INVOKABLE QVariantMap sheet(const QString& areaId) const;  // title, subtitle, word, color, bottom, bait,
                                                                 // depth, best, distance, strip: [color...], stripIndex
    QJsonObject areasGeoJson() const;   // features: geometry, properties {id, s: [score per step, -1 when none]}
    QString fieldValue(Field f) const;  // Area, Call, BottomSpeed
    QString fieldUnit(Field f) const;
signals:
    void changed();      // a new call loaded
    void timeChanged();  // chosen time, now tick, or vessel position moved fields
};
```
- Chip texts (exact), first that applies: no call ever loaded "No fishing call yet: connect to a network"; chosen time outside `times` "No call for this time"; stale "Call from HH:MM is old"; else "Call from HH:MM, good to HH:MM" (good to = last time in `times`).
- Field texts (exact): Area value is the area's `side`; outside every area value "Open water" and unit "Nearest: <side>, 0.2 nm" for the nearest centroid within 2 nm, else unit ""; no position value "No position". Call value "Fish now, 66" (word, score x 100 rounded); none "No call". Bottom speed value one decimal in the speed unit, unit from `unitLabel`; none "--". Fields use the chosen time only while `barOpen`; otherwise now.

- [ ] **Step 1: Write the failing tests** with the Task 1 fixtures in a `CallStore`, a fake clock and a `VesselModel`:
  - `pastEndOfCall`: now after the last time: `step == -1`, chip "No call for this time", `chipAlert`, Call field "No call", `areasGeoJson()` features keep their `s` arrays.
  - `staleAt7h`: now = generated + 7 h 1 min gives "Call from HH:MM is old"; the file's `stale: true` gives the same.
  - `missing`: empty store gives "No fishing call yet: connect to a network" and `hasCall == false`.
  - `areaFieldCases`: no position; inside a fixture area; 0.2 nm outside (nearest shown); 5 nm outside ("Open water", empty unit); a point inside two overlapping test rings returns the first.
  - `unknownIdsSkipped`: a state with an extra id not in areas loads, logs once, and the other areas color.
  - `missingSeriesGrey`: the fixture area with no series has `s` all -1 and its sheet word "No call".
  - `chosenFollowsBarOpen`: `choose` a later time with `barOpen` true moves fields; `setBarOpen(false)` returns to now.
  - `stepBySnaps`: `stepBy(1)` adds 15 min; clamps at the window ends.
  - `sheetContents`: for one fixture area at one step, every key of `sheet()` against values computed from Task 2 helpers.
  - `dayCounts`: `day.steps[i].count` equals `fishCounts` for the same index; steps outside the call have `inCall == false`.
- [ ] **Step 2: Run** `ctest --test-dir build-plotter -R tst_fishingcall --output-on-failure`. Expected: FAIL.
- [ ] **Step 3: Implement.** A one-minute timer re-evaluates now. Point in ring is wa-creel's `pointInRing`; nearest is by centroid distance (`nearestArea`).
- [ ] **Step 4: Run** the same command. Expected: PASS.
- [ ] **Step 5: Commit** `feat(plotter): FishingCall model for the UI and fields`.

### Task 7: Per-view call settings

**Files:**
- Modify: `plotter/src/core/Views.h`, `plotter/src/core/Views.cpp`, `plotter/src/core/ViewDraft.h`, `plotter/src/core/ViewDraft.cpp`, `plotter/tests/tst_views.cpp`, `plotter/tests/tst_viewsmodel.cpp`

**Interfaces:**
- Produces:
```cpp
struct ViewCall {
    bool on = false;
    QString areas = "show", fill = "medium", night = "dim", bar = "bottom", barMode = "tap", barCounts = "on",
            chip = "always";
    bool operator==(const ViewCall&) const = default;
};
// View gains: ViewCall call;  JSON key "call": {on, areas, fill, night, bar, barMode, barCounts, chip}.
// ViewDraft gains:
Q_PROPERTY(QVariantMap call READ call NOTIFY callChanged)
Q_INVOKABLE void setCall(const QString& key, const QVariant& value); // unknown key or value: logged, ignored
```
- Allowed values: areas show/hide; fill light/medium/strong; night dim/red/hide; bar bottom/top; barMode tap/always; barCounts on/off; chip always/stale.
- A view JSON with no `call` reads defaults with `on = (id == "shipped-fish")`. This gives the spec's 6.1 migration result without a schema bump; `shippedViews` writes `call.on = true` for `shipped-fish` explicitly.

- [ ] **Step 1: Write the failing tests:**
  - `callRoundTrip`: a view with every non-default value survives `viewToJson`/`viewFromJson`.
  - `callDefaults`: no `call` key on `shipped-fish` gives `on == true`, on any other id `on == false`, other keys at defaults.
  - `callBadValues`: `fill: "huge"` reads `medium`; unknown keys inside `call` are kept through a round trip.
  - `draftSetCall`: `setCall("bar", "top")` sets dirty and `call()["bar"] == "top"`; `setCall("bar", "left")` changes nothing.
- [ ] **Step 2: Run** `ctest --test-dir build-plotter -R "tst_views|tst_viewsmodel" --output-on-failure`. Expected: FAIL.
- [ ] **Step 3: Implement**, following how `slots` keeps unknown keys in `extra`.
- [ ] **Step 4: Run** the same command. Expected: PASS.
- [ ] **Step 5: Commit** `feat(plotter): per-view fishing call settings`.

### Task 8: Area, Call and Bottom speed fields

**Files:**
- Modify: `plotter/src/core/Fields.h`, `plotter/src/core/Fields.cpp`, `plotter/src/core/Slots.h`, `plotter/src/core/Slots.cpp`, `plotter/src/core/ViewDraft.h`, `plotter/src/core/ViewDraft.cpp`, `plotter/tests/tst_fields.cpp`, `plotter/tests/tst_slots.cpp`, `plotter/tests/tst_viewsmodel.cpp`

**Interfaces:**
- Consumes: Task 6 `FishingCall::fieldValue`, `fieldUnit`, signals.
- Produces:
  - `Field` gains `Area, Call, BottomSpeed` at the end. JSON names `area`, `call`, `bspd`. Labels "Area", "Call", "Bottom speed". `widestSample`: "southeast flank (2)", "Nothing yet, 100", "0.0".
  - `formatValue` for them returns "--" (no call data on that path).
  - `QVariantList fieldChoices(bool chartView = true);` with `chartView == false` leaving out the three. `DraftCellsModel` uses `false`; `ViewDraft::setCellField` refuses them (logged).
  - `QString fieldRoleText(Field, FieldText, const VesselModel&, const Settings&, const FishingCall* call = nullptr);` routes the three to `call` (or "--" with no call).
  - `ViewDraft::setFishingCall(FishingCall* call)` passes it to `DraftSlotsModel`, which refreshes its rows on `changed` and `timeChanged`.

- [ ] **Step 1: Write the failing tests:**
  - `callFieldNames`: names and labels round-trip; `fieldFromName("bspd") == Field::BottomSpeed`.
  - `cellChoicesExcludeCall`: `fieldChoices(false)` has none of the three; `fieldChoices()` has all.
  - `cellRefusesCallField`: `setCellField(0, "area")` leaves the cell unchanged.
  - `slotShowsCall`: a draft slot set to `area` with a `FishingCall` on the fixtures and a position inside an area has `formatted` equal to the area's side; after a vessel move outside, "Open water".
- [ ] **Step 2: Run** `ctest --test-dir build-plotter -R "tst_fields|tst_slots|tst_viewsmodel" --output-on-failure`. Expected: FAIL.
- [ ] **Step 3: Implement.**
- [ ] **Step 4: Run** the same command. Expected: PASS.
- [ ] **Step 5: Commit** `feat(plotter): Area, Call and Bottom speed slot fields`.

### Task 9: Areas on the map

**Files:**
- Modify: `plotter/src/core/ChartMap.h`, `plotter/src/app/MapLibreChartMap.h`, `plotter/src/app/MapLibreChartMap.cpp`, `plotter/src/core/ChartController.h`, `plotter/src/core/ChartController.cpp`, `plotter/src/core/Overlays.h`, `plotter/tests/tst_chartcontroller.cpp`

**Interfaces:**
- Consumes: Task 6 `areasGeoJson()`, `step`.
- Produces:
```cpp
// ChartMap
virtual void addLayer(const QJsonObject& layer, const QString& beforeId) = 0; // "" = on top; existing one-arg form calls it with ""
virtual LatLon toCoordinate(QPointF px) const = 0;                            // QMapLibre coordinateForPixel
// OverlayIds: kCallSource "cm-call", layers "cm-call-fill", "cm-call-line", "cm-call-sel"
// ChartController
void setCallAreas(const QJsonObject& featureCollection); // kept and re-added after every style load
Q_INVOKABLE void setCallStep(int step);                  // -1 = no call: grey
Q_INVOKABLE void setCallStyle(const QVariantMap& viewCall); // the view's call map; on=false or areas=hide removes the layers' visibility
Q_INVOKABLE void setCallSelected(const QString& areaId);    // "" = none
Q_INVOKABLE QVariantMap coordinateAt(QPointF px) const;     // {lat, lon}
```
- Paint: `fill-color` is `["interpolate", ["linear"], ["at", STEP, ["get", "s"]], 0, "#5b6b7b", 0.1, "#f08c3c", 0.25, "#f0c34c", 0.5, "#a8d94c", 0.75, "#35d07f", 1, "#5effa8"]` wrapped in a `case` that gives grey (`#9aa3ab`, night `#1a0000`) when the score is below 0. A step change only re-sets `fill-color` and `line-color` with the new STEP literal. `setCallStep(-1)` sets the plain grey.
- Opacity: day and dusk 0.35, 0.62, 0.85 for light, medium, strong. Night `dim`: 0.45 x that, line opacity 0.5. Night `red`: `fill-color` `["rgba", 255, ["*", 40, S], 0, ["+", 0.12, ["*", 0.6, S]]]` with `fill-opacity` 1. Night `hide`: visibility none.
- Line 1.5 px in the fill color. `cm-call-sel` filters on `id` with 4 px in the palette ink: day `#000000`, dusk `#e0e0e0`, night `#c00000`.
- Layers go before the style layer `seabed-cmecs` (present in all six fixture styles, above depth areas and contours, below soundings, navaids, lights and hazards); if it is missing, on top of the style and below the runtime overlays.

- [ ] **Step 1: Write the failing tests** in `tst_chartcontroller.cpp` (extend `FakeChartMap` to record `beforeId` and implement `toCoordinate` as the inverse of its `toScreen`):
  - `callLayersBeforeSeabed`: after `setCallAreas` and a style load of `nav-day.json` and `fish-day.json`, the three call layers were added with `beforeId == "seabed-cmecs"`.
  - `callStepChangesPaintOnly`: `setCallStep(5)` issues `setPaintProperty` for fill and line color containing `["at", 5, ...]` and no `setGeoJson`.
  - `callNightModes`: palette night with `night` dim, red, hide gives the opacities, expression and visibility above.
  - `callSurvivesStyleReload`: a palette change re-adds the source and layers once.
  - `callOffHides`: `setCallStyle({on:false})` sets visibility none on all three.
  - `coordinateAtRoundTrip`: `coordinateAt(toScreen(p))` is within 1e-6 of p.
- [ ] **Step 2: Run** `ctest --test-dir build-plotter -R tst_chartcontroller --output-on-failure`. Expected: FAIL.
- [ ] **Step 3: Implement**, including the QMapLibre port (`map().addLayer(id, params, before)`, `coordinateForPixel`).
- [ ] **Step 4: Run** the same command. Expected: PASS. Then build the app and time a step change with all areas in view at 1280x800 on the Dell (log it; target one frame).
- [ ] **Step 5: Commit** `feat(plotter): draw fishing call areas on the chart`.

### Task 10: Setup section

**Files:**
- Modify: `plotter/qml/SetupSheet.qml`, `plotter/tests/qml/tst_editor.qml`

**Interfaces:**
- Consumes: Task 7 `draft.call`, `draft.setCall(key, value)`.

- [ ] **Step 1: Write the failing QML tests** in `tst_editor.qml`:
  - `test_callSectionHiddenForNone`: chart `none` hides the `Heading` "Fishing call" and every `call-*` row.
  - `test_callRows`: on a Fish draft the rows exist in this order with these `objectName`s and button texts: `call-on` (On, Off), `call-areas` (Show, Hide), `call-fill` (Light, Medium, Strong), `call-night` (Real colors dimmed, Red strength, Hide), `call-bar` (Bottom, Top), `call-barMode` (When tapped, Always), `call-barCounts` (On, Off), `call-chip` (Always, Only when stale).
  - `test_callPickWrites`: clicking Top in `call-bar` gives `draft.call.bar == "top"`.
  - `test_callOffGreys`: with On off, every other `call-*` row is disabled and keeps its highlighted value.
- [ ] **Step 2: Run** `ctest --test-dir build-plotter -R tst_qml --output-on-failure`. Expected: FAIL.
- [ ] **Step 3: Implement** a "Fishing call" `Heading` after the Chart row and its Layout button, rows of `BigButton` like the Chart row, visible when `draft.chart !== "none"`.
- [ ] **Step 4: Run** the same command. Expected: PASS.
- [ ] **Step 5: Commit** `feat(plotter): Fishing call section in view Setup`.

### Task 11: Day bar, scrub buttons and age chip

**Files:**
- Create: `plotter/qml/DayBar.qml`, `plotter/qml/CallChip.qml`
- Modify: `plotter/qml/ChartPage.qml`, `plotter/qml/Main.qml`, `plotter/CMakeLists.txt` (QML module files), `plotter/tests/qml/tst_views.qml`

**Interfaces:**
- Consumes: Task 6 `FishingCall` (QML property `call` on `ChartPage`, passed from `Main.qml`), Task 7 `draft.call`.
- Produces: `DayBar { property var call; property string place /* "bottom" | "top" */; property bool counts; property int hideAfterMs: 20000; property int scrubHideAfterMs: 10000; signal hidden() }`; `ChartPage` property `callBarHeight` (0 when the bar is hidden or the call is off).
- Layout: bar height `Units.mm(22)`. Stacking from the screen edge: day bar, notice bar, slot bar (`ChartPage` insets add `callBarHeight` first). Clock button 12 mm round, on the chart side of the bar edge. Scrub row `<`, now, `>` (12 mm each) on the chart side of the bar: above it when `place == "bottom"`, below when `"top"`. The now button shows an icon from `Icons`; until the owner picks one at Task 13, use the bundled set's closest "clock with return arrow" icon.
- Behavior: tap or drag on the track calls `call.choose(ms)`; tapping "Looking at" calls `backToNow()`; `<` and `>` call `stepBy(-1)`/`stepBy(1)`; `barMode == "tap"`: closed until the clock button, then hides after `hideAfterMs` with no touch on it and emits `hidden()` (ChartPage sets `call.barOpen = false`); a Hide button closes it at once. Scrub buttons appear on a tap on the track and hide after `scrubHideAfterMs`. `barMode == "always"`: no clock button, no Hide, bar stays. Bars draw `day.steps[i].count` in `#35d07f` when `counts` (night: `dim` at 0.45 opacity, `red` in `#c00000`, `hide` no bars); steps with `inCall == false` draw as empty marks. Chip at top center inside the chart area; shown when `chip == "always"` or `call.chipAlert`; alert look uses `Theme.noticeBackground`/`noticeText`.
- `Main.qml`: on every view switch call `call.backToNow()`.

- [ ] **Step 1: Write the failing QML tests** in `tst_views.qml` with a stub `call` object:
  - `test_barTapMode`: Fish view with call on: no bar, clock button present; click it: bar visible, `callBarHeight > 0`, chart inset grows by it; after `hideAfterMs` (set to 50 ms in the test) the bar hides and `call.barOpen == false`.
  - `test_barAlwaysTop`: `bar: "top"`, `barMode: "always"`: bar at the top, no clock button, top slots below it.
  - `test_scrubButtons`: tap on the track shows `<`, now and `>` above a bottom bar; `>` calls `stepBy(1)`; they hide after `scrubHideAfterMs`.
  - `test_dragMovesTime`: a drag along the track calls `choose` with increasing times.
  - `test_chipShown`: `chip: "stale"` hides a fresh chip and shows an alert one.
  - `test_callOffNothing`: call off: no bar, no clock button, no chip, `callBarHeight == 0`.
  - `test_viewSwitchBackToNow`: switching views calls `backToNow`.
- [ ] **Step 2: Run** `ctest --test-dir build-plotter -R tst_qml --output-on-failure`. Expected: FAIL.
- [ ] **Step 3: Implement.**
- [ ] **Step 4: Run** the same command. Expected: PASS. Then, on the Dell at 1024x600, try landing taps on single 15 min steps with a wet finger; note the result for the Task 13 checkpoint. Spec 6.5's 4 h zoom is added only if the owner asks after that checkpoint (the scrub buttons now give fine control).
- [ ] **Step 5: Commit** `feat(plotter): day bar, scrub buttons and call chip`.

### Task 12: Area sheet and taps

**Files:**
- Create: `plotter/qml/AreaSheet.qml`
- Modify: `plotter/qml/ChartPage.qml`, `plotter/CMakeLists.txt`, `plotter/tests/qml/tst_views.qml`

**Interfaces:**
- Consumes: Task 6 `areaAt`, `areaForSheet`, `sheet`; Task 9 `coordinateAt`, `setCallSelected`.
- Produces: `AreaSheet { property var call; property string areaId; signal closed() }`.
- Layout: from the right, full height between the bars, width `Units.mm(90)` clamped to at most half the chart width. Lines in order: title and subtitle (name split at the last comma), color swatch and call word, "Bottom speed" with the value large, Bait, Depth, Best today, Distance ("You are here" or "0.4 nm"), the day strip (one cell per step, tick at `stripIndex`). An X button (12 mm). Empty space at the bottom for the coming Day chart button.
- Taps on the chart (existing `TapHandler`): AIS target first (unchanged). Else, with the call on and areas shown, `call.areaAt(coordinateAt(p))`: a hit opens the sheet and does not call `plainTap()`; a miss is a plain tap as today. A tap on the chart outside an open sheet closes it (and is otherwise not consumed). Touch lock blocks all of it as today.
- Area slot: a plain tap whose position is inside a live slot showing the `area` field opens the sheet for `call.areaForSheet()` (if not ""); holds still go to the slot editor.

- [ ] **Step 1: Write the failing QML tests:**
  - `test_tapAreaOpensSheet`: stub `areaAt` returns an id: sheet visible with that id; `plainTap` not emitted; `setCallSelected` called with the id.
  - `test_tapWaterIsPlainTap`: `areaAt` returns "": `plainTap` emitted, no sheet.
  - `test_aisBeatsArea`: a stub AIS target at the tap point: AIS selection, no sheet.
  - `test_tapOutsideCloses` and `test_xCloses`: sheet closes and `setCallSelected("")`.
  - `test_areaSlotTap`: tap inside a slot with field `area` opens the sheet for `areaForSheet()`; a hold opens the slot editor as before.
  - `test_sheetWidth1024`: at 1024x600 the sheet is no wider than half the chart.
  - `test_hiddenAreasNoTap`: `areas: "hide"`: area taps are plain taps; the Area slot tap still opens the sheet.
- [ ] **Step 2: Run** `ctest --test-dir build-plotter -R tst_qml --output-on-failure`. Expected: FAIL.
- [ ] **Step 3: Implement.**
- [ ] **Step 4: Run** the same command. Expected: PASS.
- [ ] **Step 5: Commit** `feat(plotter): area sheet and area taps`.

### Task 13: Settings block, app wiring and screenshot checkpoint

**Files:**
- Modify: `plotter/src/app/main.cpp`, `plotter/qml/SettingsPage.qml`, `plotter/qml/Main.qml`, `plotter/tests/qml/tst_pages.qml`

**Interfaces:**
- Consumes: everything above.

- [ ] **Step 1: Write the failing QML test** `test_settingsCallBlock` in `tst_pages.qml`: a "Fishing call" block shows last check time, the call's generated time, an Update now button that calls `fetcher.updateNow()`, the `lastResult` line, and a base URL row that opens the keyboard.
- [ ] **Step 2: Run** `ctest --test-dir build-plotter -R tst_qml --output-on-failure`. Expected: FAIL.
- [ ] **Step 3: Implement the block, then wire `main.cpp`:** `CallStore` in a `fishing-call` folder beside `plotter.db`; `QtHttpGetter`; `CallFetcher` with `Settings::callBaseUrl` (re-set on change) and `start()`; `FishingCall` with `reload()` on `callChanged`; `draft.setFishingCall`; `ChartController::setCallAreas(call.areasGeoJson())` on `changed`, `setCallStep(call.step)` on `timeChanged`, `setCallStyle(draft.call)` on view and palette change; pass `call` and `fetcher` to QML with the other initial properties.
- [ ] **Step 4: Run the full suite** `ctest --test-dir build-plotter --output-on-failure`. Expected: all PASS.
- [ ] **Step 5: Screenshot checkpoint.** With the cached fixture call copied into the app's `fishing-call` folder and a position at Jeff Head, take `--screenshot` grabs of the Fishing view at 1024x600 and 1280x800: bar bottom open with scrub buttons, bar top, bar hidden with clock button, sheet open, day, dusk, and night with each night setting. Include two or three candidate now icons from the bundled set in one grab. Stop and show the owner; apply the owner's icon pick before the commit.
- [ ] **Step 6: Commit** `feat(plotter): wire the fishing call into the app`.
