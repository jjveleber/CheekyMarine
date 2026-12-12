# plotter: the fishing call (wa-creel On Water on the helm), design

Date: 2026-12-06
Status: draft, awaiting owner approval
Scope: project 1 of 3 in bringing wa-creel On Water to the plotter. Project 2 is the catch log on the boat, project 3 is the wa-creel account and sync. Each gets its own design.
Owner picks: feature picker https://claude.ai/artifact/H3LgES8ubPrSRthR2ep9zw and mockup https://claude.ai/artifact/YagLMPFnk4WdXyPmg4Gg7s (the Setup section there holds the defaults below).

Owner decisions are marked "owner". Everything else is my call, marked "my call".

## 1. Intent

wa-creel's On Water tab answers one question on the boat: stay here, or run to that spot later today? It colors shelf-edge areas by a fishability score built from SSCOFS bottom current and a fading memory of bait pushed up by upwelling. Today it lives on a phone. The owner wants it on the helm tablet, over the plotter's own chart, as a customization of a chart view: "Picking and choosing what should be shown and how would be awesome. Things like the day bar placement and if it hides or not are wanted" (owner).

The plotter does not compute the call. wa-creel does, every 6 h, in the cloud. The plotter downloads the result when it has a network and works from the last copy when it does not.

## 2. Goals

1. Areas: wa-creel's shelf-edge polygons drawn on the chart, filled by score at the chosen time with wa-creel's color ramp (owner).
2. Day bar: civil dawn minus 4 h to civil dusk plus 4 h in 15 min steps, with fish-count bars, dawn and dusk marked, tap or drag to move the time; areas, slots and sheet follow the chosen time (owner).
3. Area sheet: tap an area for name, call word, bottom speed in the lead, bait, depth band, best window today, distance, and the area's day strip (owner).
4. Slot fields: Area, Call and Bottom speed, usable in the slots of chart views (Nav and Fish) like the existing fields (owner).
5. Call age: when the call was made and how far it reaches, always visible by default, and a clear state when there is no call for the chosen time (owner).
6. Download: automatic whenever the tablet is online, plus Update now in Settings (owner).
7. All of it is a per-view setting in the view's Setup sheet, with eight settings (owner, section 6.1).

## 3. Non-goals

- Computing the model on the tablet (owner picked downloading wa-creel's files; fetching SSCOFS is about 50 MB a run).
- Per-area day chart. Next, "later but not much later" (owner); the sheet leaves room for its button (section 6.5) but this build does not add one.
- NOAA current station curve (owner: later).
- Catch log, model stamp, sign-in and sync (projects 2 and 3).
- Swirl or convergence as a bait source (owner: skip; it belongs to wa-creel's model).
- Any change to wa-creel. The plotter reads what wa-creel already serves.
- Garmin waypoints (owner: out of scope).

## 4. Anti-goals

- A color painted that wa-creel did not compute. Past the end of the call, or with no call at all, areas go grey and say so. Never extrapolate, never reuse yesterday's call for today's times.
- Anything that waits on the network to draw. The chart, areas and sheet run from the cached copy; a download never blocks the UI.
- A call that looks current when it is old. The age is on screen by default and gets louder when stale.
- A dead or broken download leaving the plotter without its last good call. A new file replaces the old one only after it parses and checks out.
- Taps meant for AIS targets or the chart's existing gestures landing on areas instead.
- Hurting the plotter's existing rules: 12 mm control floor, 15 mm tabs, bars shrink the chart viewport rather than cover it, touch lock, tap-only controls on live views, with one owner-approved exception: drag on the day bar (section 6.5).

## 5. Constraints

- Plotter: Qt 6 and C++ core (`plottercore`), QML UI, MapLibre Native through QMapLibre, SQLite store (`plotter.db`). Qt6::Network is already linked.
- No GPL (owner rule). No new third-party dependency is expected; if one is, check its license first.
- Sizes in mm through `Units`; both 1024x600 and 1280x800, screenshots at both at every checkpoint (views design, goal 9).
- Test rules of the plotter design: C++ unit tests for every model and store change, QML tests through the stub map, no network in tests.
- Views store keeps unknown keys (R34); schema changes bump the version with a migration.
- Night palette: the UI keeps its reds-only rule (`tst_theme.qml`). Areas at night are an owner-approved exception like navaids, which keep real colors (owner, 2026-11-06 and this design).
- wa-creel source of truth: `app/routes/onwater_routes.py`, `static/js/on-water/state-model.js`, `static/js/on-water/day-window.js`, `static/js/on-water/on-water.js`, and the specs `2026-10-18-on-water-tab-design.md`, `2026-10-19-onwater-day-slider-design.md`, `docs/walkthroughs/2026-10-22-jeff-head/decisions.md` in `~/projects/wa-creel`.

## 6. Decisions

### 6.1 Per-view settings (owner)

A new **Fishing call** section in the Setup sheet of chart views (Nav and Fish), under Chart. None views (Big numbers) get nothing from this design: no Setup section, no fields in their cells. "Big Numbers doesn't have a chart at all so this functionality isn't needed for it at all" (owner, 2026-12-06). Each pick writes into the draft, so the view beside the sheet follows at once, as Setup does today.

| Setting | Choices | Default |
|---|---|---|
| Fishing call | On, Off | On for the shipped Fishing view; Off for every other view, including new ones (my call) |
| Areas on the chart | Show, Hide | Show |
| Area fill | Light, Medium, Strong | Medium |
| Areas at night | Real colors dimmed, Red strength, Hide | Real colors dimmed |
| Day bar | Bottom, Top | Bottom |
| Day bar shows | When tapped, Always | When tapped |
| Fish count bars in the day bar | On, Off | On |
| Call age chip | After a touch, Only when stale | After a touch |

**Turning it all off (owner, 2026-12-06: "The notion of disabling all of this should be there too, when editing a chart").** The Fishing call row is that switch, and it comes first in the section. Off means the view shows none of the call: no areas, no day bar, no clock button, no age chip, no area taps, and the chosen time stays at now. The view looks exactly as it did before this feature. With Fishing call Off, the other rows are greyed and keep their values, so turning it back on restores the view's choices (my call). Hide areas keeps the slots, the sheet (reached from the Area slot, section 6.5) and the day bar working.

Data shape (my call): a `call` object on the view, `{on, areas, fill, night, bar, barMode, barCounts, chip}` with string values as above. A view without `call` reads the defaults. The migration adds `call: {on: true}` to the view whose id is the shipped Fishing view and nothing to the others.

### 6.2 Getting the call (owner: download wa-creel's files, automatically when online)

Two files from `https://wa-creel.jeremyveleber.com` (base URL a setting in `plotter.db`, my call, so staging can be used):

- **State:** `GET /api/onwater/state`. JSON with `generated_at`, `window_start`, `step_minutes`, `times`, `model`, `stale`, `available`, and per area id arrays `speed`, `fed`, `score`, `state`. The server sends gzip when asked and an ETag; send `If-None-Match` and accept 304. About 410 KB gzipped from the live server (builder check, 2026-12-06).
- **Areas:** `GET /static/data/onwater_areas.json`. GeoJSON, about 640 KB, features with `id`, `name`, `side`, `depth_min_ft`, `depth_max_ft`, `aspect_deg`, `centroid_lat`, `centroid_lon`.

Why download the areas rather than ship them in a pack (owner picked this): wa-creel rebuilds areas now and then (the Eagle Point smoothing changed every id), and the ids in the state file must match the outlines. Refetch the areas when the state names an area id the cached areas do not have, and otherwise with a conditional GET (`If-Modified-Since`; the route sends `Last-Modified` and no ETag) at most once a day (my call).

When: whenever the plotter has a network (Qt's `QNetworkInformation` reachability, or simply trying), check the state every 15 min (my call; wa-creel makes a new call every 6 h and the 304 makes checks cheap). Update now in Settings checks at once and reports the result in words ("New call from 06:12", "No change", "Could not reach wa-creel"). No background retries faster than every 15 min.

Storing: write to a temp file, parse, validate (section 6.3), then atomically replace the cached copy in the app data directory, the same place packs live. Keep exactly one good copy of each file. A failed fetch or a file that fails validation is logged and leaves the old copy in place.

No sign-in. Both files are public.

### 6.3 Reading the call (my call, matching wa-creel)

- Validate: `times` non-empty and evenly spaced by `step_minutes`; every area array has `times.length` entries; ids present in the areas file. Areas in the state with no outline are skipped and counted in the log, never drawn from a guess. Outlines with no series in the state (wa-creel's `build_payload` drops areas with missing current data, `app/onwater/pipeline.py:70-73`) are drawn grey with "No call" (my call).
- Use the server's `score` and `state` per step. Do not recompute the model.
- Fill color: wa-creel's continuous ramp `RAMP` from `state-model.js` (score 0 `#5b6b7b`, 0.1 `#f08c3c`, 0.25 `#f0c34c`, 0.5 `#a8d94c`, 0.75 `#35d07f`, 1 `#5effa8`). Call words from `STATE_META`: Fish now, Fair, Marginal, Nothing yet.
- Port the pure helpers wa-creel uses for the sheet and the bar: `areaAt` (trend easing, building or steady with the 0.05 kt dead band; bait pushing and last push), `lines()` for the sheet wording (bait reads "Moderate, last push 09:40", "Moderate, pushing up now", "Moderate, fading" or "No bait memory"; the mockup's "Pushed up 09:40, fading" was a placeholder), the best-window wording over `BEST_HORIZON_STEPS` (12 h), `fishCounts` per step, and `day-window.js` (window, step index, tomorrow flip). Port them as C++ with unit tests built from wa-creel's own test cases (`state-model.test.js`, `day-window.test.js`), so the plotter and the phone say the same thing for the same file.
- Time: the chosen time is a step index into `times`. A chosen time outside `times` has no call.

### 6.4 The chart

- Areas are a GeoJSON source with a fill layer and an outline layer, drawn above the chart's depth areas and contours and below hazards, navaids, tracks, AIS and own ship (my call: hazards and navaids must stay readable over a fill). `ChartMap::addLayer` only adds on top today (`src/core/ChartMap.h:27`), so it needs an insert-below form (builder check).
- Fill opacity by setting: Light 0.35, Medium 0.62, Strong 0.85 (from the mockup). The outline uses the fill color at full opacity, 1.5 px; the selected area gets a 4 px outline in the palette's ink.
- Coloring per step: the builder picks between MapLibre feature-state and rewriting a per-feature color property; either way, moving the time must not rebuild the source or flicker. Target: a step change redraws within one frame at 1280x800 with all areas in view (measure on the Dell and note it for the Pi).
- Night, by setting: Real colors dimmed (owner default) draws the ramp colors at 45% of the day opacity with outlines at half opacity; Red strength draws `rgba(255, 40 x score, 0, 0.12 + 0.6 x score)`; Hide draws no areas at night. Dusk uses the day colors at day opacity.
- No call for the chosen time: areas grey (`#9aa3ab` day and dusk, `#1a0000` night) and the age chip says "No call for this time".

### 6.5 Screens

Matching the mockup:

- **Day bar.** A full-width strip, 120 px at 1280x800 scaled by `Units` (my call: about 22 mm), at the bottom or top by setting. When shown it shrinks the chart viewport; slots move with the chart edge. Left: "Looking at HH:MM" and "Now", "in 1h 15m" or "45m ago". Track: the day window, night shading before dawn and after dusk, dawn, dusk and now labels, the thumb. Bars: count of areas in view that are Fish now at each step, as wa-creel's `fishCounts` does (green; at night by the night setting). The mockup stacked Fair on top; matching the phone wins (my call). Steps outside the call are drawn as empty marks. Tap or drag on the track moves the time; the thumb snaps to 15 min. Drag is an owner-approved exception to the tap-only rule ("Drag is worth a try", owner 2026-12-06). Tapping "Looking at" jumps back to now.
- **Scrub buttons (owner).** "I often zoom with + and - buttons because a rolling boat makes 2 finger zooms difficult. Panning can also be difficult for fine control" (owner). A tap on the strip also shows three buttons, `<`, now and `>`, in a row on the chart side of the bar (above it when the bar is at the bottom, below it when at the top). `<` and `>` move the time one 15 min step each tap; now returns to now. Now is an icon, not the word: the builder proposes two or three from the bundled MIT/Apache icon set (for example a clock with a return arrow) and the owner picks at the screenshot checkpoint. 12 mm floor each. The buttons hide after 10 s with no touch on them or on the strip (my call: shorter than the bar's 20 s, so they go first).
- **When tapped mode.** A round clock button (12 mm floor) near the bar's edge opens the bar. It hides after 20 s without a touch on it, and a Hide button closes it at once. While hidden the chosen time returns to now after the 20 s (my call: a hidden bar must not leave the map showing a future time without saying so). **Always mode** keeps the bar and the chosen time until changed.
- **Zoom.** wa-creel's 4 h pocket zoom exists because a phone gives 4 px per step. At 1280 px the bar gives about 12 px per step and about 9 px at 1024. The builder measures thumb landing with a wet finger at both sizes; if 15 min steps are not reliably hittable at 1024, add wa-creel's 4 h zoom (`2026-10-19-onwater-day-slider-design.md` section 5). Otherwise leave it out.
- **Tomorrow.** After the day window ends, the bar shows tomorrow's window, as wa-creel does. Usually there is no call that far ahead and the bar shows it.
- **Age chip.** Top center of the chart: "Call from 06:12, good to 21:30" (times in local time). Stale when `stale` is true or the call is older than 7 h (wa-creel's `STALE_AFTER_S`): notice look, "Call from 06:12 is old". No call ever downloaded: "No fishing call yet: connect to a network". "After a touch" (stored value `always`; issue #161) shows a fresh chip only after a touch on the chart (a tap, pan or pinch) and hides it again 20 s after the finger lifts (the day bar's auto-hide time); a stale, missing or "No call for this time" chip shows with no touch. "Only when stale" hides the chip unless stale or missing.
- **Area sheet.** Tap an area: a sheet from the right, the full height between the bars, covering the chart there, width about 90 mm clamped to leave half the chart visible (my call; the AIS sheet is a centered card and is not the model here). Name (feature `name`, split at the last comma onto two lines; about 80% of names are coordinate names like "Edge 48.998N 123.193W, south flank", which split the same way), call word with a color swatch, Bottom speed large with units, Bait ("Pushed up 09:40, fading" from `areaAt`), Depth band from the feature in the user's depth unit, Best today from the best-window helper, Distance from own ship in nm or "You are here", the day strip (one cell per step, a tick at the chosen time). Close with an X button (12 mm floor) or a tap on the chart outside the sheet. Leave room at the bottom for the coming Day chart button.
- **Tap priority.** AIS target, then area. A tap on an area opens its sheet and also brings back the tab bar, as a tap on water outside the areas does; the bar then hides again on its normal timer (owner, 2026-12-12, #182; this reverses the first rule, which kept the bar hidden on an area tap). Own ship has no tap action today and gets none. Taps are ignored while touch lock is on, as for everything else.
- **Area slot tap.** Live slots take no touches today (`SlotView.qml`, `enabled: editing || selected`) and a hold opens the slot editor. Keep that: the chart page tests whether a plain tap landed inside the Area slot's rectangle, and if so opens the sheet for the area own ship is in, or the nearest one. A hold still opens the slot editor. This is how the sheet is reached with areas hidden (my call).
- **Stacking at the screen edge.** The day bar sits at the screen edge, then the notice bar, then the slot bar, each shrinking the chart inset in that order (my call).

### 6.6 Slot fields (owner: three fields)

Add to `Field`, offered in the field picker of chart-view slots only, not in the cell picker of None views (owner):

- **Area:** the area own ship is inside (polygon test), shown as its side words, for example "south flank". Outside every area: "Open water" and "Nearest: east flank, 0.2 nm" for the nearest within 2 nm (my call), else "Open water". No position: "No position".
- **Call:** the call word and score for that area at the chosen time ("Fish now, 66"), "No call" when there is none.
- **Bottom speed:** that area's bottom speed at the chosen time in the user's speed unit.

On a view whose day bar is open they follow the chosen time, so a scrub shows what the boat's spot will be. Everywhere else (call Off, bar hidden) they show now (my call: a number on screen must never silently show a future time). The chosen time is one app-wide value; switching views returns it to now. With Fishing call Off on the view the fields still work (the field is the user's choice), using the cached call.

Names: the field shows the side words ("south flank") as its value under the fixed label "Area"; the full name is in the sheet (my call: coordinate names do not fit a slot, and the slot size clamp assumes a fixed label).

### 6.7 Settings page

A Fishing call block: last check time, the call's generated time, Update now with its result line, and the base URL (dockside, behind the existing keyboard). No per-view settings here; those are in Setup.

## 7. Approaches considered

How the call reaches the tablet:

- **Download wa-creel's own state and area files on the hotspot.** Picked (owner). Outlines and state always match; no pack release when wa-creel rebuilds areas; no server change.
- Ship the outlines in a chart pack and download only the state. Works offline from day one, but every area rebuild needs a pack release and a mismatch paints wrong colors.
- Run the model on the tablet. About 50 MB from NOAA per run over the hotspot and a second copy of a model that is tuned in wa-creel. Rejected.

Where the call lives in the UI:

- **A switch per chart view, with every part a per-view setting.** Picked (owner).
- Always on in Fish views. No setting, but no call over the Nav chart and no choices.
- Its own chart type beside Nav, Fish and None. Copies the Fish chart and every Fish change has to be kept in step.

## 8. Testing

- Unit: state and areas parsing and validation (good file, short arrays, uneven times, unknown ids, empty), the swap-in that keeps the old copy on failure, ramp colors at the stops and between, call words, `areaAt` and best-window results against wa-creel's test cases, day window and tomorrow flip, step index for times inside and outside the call, staleness at 7 h and from the `stale` flag, the fetch scheduler (15 min, 304, ETag stored, failure keeps old copy) against a fake network, view `call` read and default and migration, the three slot fields including open water, nearest and no position.
- QML through the stub map: Setup section rows and greying, the day bar in both places and both modes (open, auto-hide after 20 s with a fake clock, Hide, snap, jump to now), chip texts for fresh, stale, missing and past the end, sheet contents and close, tap priority with an AIS target over an area.
- Fixtures: a trimmed real `latest.json` and a matching slice of `onwater_areas.json` (a few Jeff Head flanks) committed under the plotter's test data, plus synthetic files for the edge cases.
- Screenshots at 1024x600 and 1280x800: bar bottom and top, open and hidden, sheet open, each palette, each night setting.

## 9. Left to the builder

- Feature-state versus property rewrite for per-step colors, and the measured redraw time.
- Exact layer position among the Fish and Nav style layers.
- Where the cache files live inside the app data directory, and the log lines.
- Whether the areas route sends validators; the daily refresh rule follows from that.
- Whether the 4 h zoom is needed at 1024x600 (section 6.5).
- Sheet width at 1024x600, following the AIS sheet.
