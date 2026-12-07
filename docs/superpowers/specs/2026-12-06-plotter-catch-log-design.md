# plotter: the catch log (wa-creel catches on the helm), design

Date: 2026-12-06
Status: builder check done; owner said "make your own calls, change later" (2026-12-06), so this is not waiting on approval
Scope: project 2 of 3 in bringing wa-creel On Water to the plotter. Project 1 (fishing call) merged in PR #150. Project 3 (wa-creel account sign-in and two-way sync, photo download) gets its own design.
Facts: wa-creel catch model and plotter storage survey, `.superpowers/followups-batch/catch-log-prep.md` (local).

Owner decisions are marked "owner". Everything else is my call, marked "my call".

## 1. Intent

The owner wants one catch log shared by the phone and the boat, "for fishing and for model validation" (owner). On the boat, logging a fish must be one tap at the helm, with the details filled in after. Each catch carries a stamp of what the fishing call said at that spot and time, so catches can later be compared with the model. This project makes the log on the plotter, in a form that project 3 can sync to wa-creel's account with no reshaping.

## 2. Goals

1. Fish button: one tap logs a catch at the boat's position and the current time, stamped with the fishing call (owner: "fish button", "model stamp").
2. Catch details: species and retained or released, the same fields and values as wa-creel (owner: "same fields as wa-creel").
3. Catch pins on the chart; a tap on a pin opens the catch to view, edit or delete (owner: "catch pins").
4. Records stored so project 3 can sync them both ways with wa-creel's Firestore rules unchanged (owner: sync both ways; my call: match the wa-creel record now).

## 3. Non-goals

- Sign-in, sync, track upload, photo download (project 3).
- Taking photos (owner: the plotter cannot take photos).
- Size, weight or notes fields: wa-creel has none, and adding them would break "same fields".
- A catch list page or export. My call: pins plus the sheet cover the boat; a list can come with sync, when phone catches show up too.
- Editing a catch's position or time (wa-creel does not allow it either).

## 4. Anti-goals

- A catch logged at a stale or missing position. Better no catch than a pin in the wrong place.
- A catch lost to a crash or power cut right after the tap.
- Records project 3 has to reshape or migrate to fit wa-creel's rules.
- A stamp that uses the day bar's chosen time instead of the real time of the catch.

## 5. Approaches

1. **Mirror wa-creel's record in plotter.db (chosen, my call).** A `catches` table with wa-creel's fields, a device id, `updated_at` on every edit, and delete as a tombstone. Sync later is a straight copy plus wa-creel's own merge rule (delete wins, else newer `updatedAt`).
2. **Store catches as plotter marks.** A general marks or waypoints table with a "catch" kind. Useful later for waypoints, but every sync then maps between two shapes, and marks have no species or stamp.
3. **Keep catches in a JSON file next to the call cache.** Simple, but loses the crash safety plotter.db already has (WAL, synchronous=FULL) and needs its own write-ahead logic.

Option 1 fits the owner's "one log on phone and boat" with the least risk. Waypoints, when they come, get their own table.

## 6. Design

### 6.1 Storage (my call)

Migration 1.3.0 in `Store.cpp` adds:

```
catches(
  id TEXT PRIMARY KEY,        -- UUID v4, lower case (QUuid)
  time TEXT NOT NULL,         -- ISO 8601 UTC with Z, millisecond precision, the tap time
  lat REAL NOT NULL, lon REAL NOT NULL,
  accuracy REAL,              -- meters; NULL on the plotter (section 6.2)
  species TEXT,               -- NULL or one of wa-creel's list
  outcome TEXT,               -- NULL, 'retained' or 'released'
  has_photo INTEGER NOT NULL DEFAULT 0,
  photo_version TEXT,         -- NULL until project 3 downloads a photo
  photo_removed TEXT,         -- NULL; wa-creel's photoRemoved (a removed photoVersion), set only by its server, carried unchanged by sync
  device_id TEXT NOT NULL,
  updated_at INTEGER NOT NULL, -- epoch ms, set on create and every edit
  model TEXT,                 -- JSON {areaId, score, state, modelTime} or NULL
  deleted INTEGER NOT NULL DEFAULT 0
)
```

- Species list, exactly wa-creel's: Chinook, Coho, Chum, Pink, Sockeye, Lingcod, Halibut, Other. Outcome values exactly `retained` and `released`; UI words "Retained" and "Released".
- Device id: a UUID made once and kept in `settings` under `deviceId` (my call). wa-creel caps it at 64 chars.
- Delete writes a tombstone (`deleted = 1`, `updated_at` bumped) and hides the pin. My call: wa-creel hard-deletes when signed out, but the plotter will sync later and a tombstone lets the delete reach the phone. Tombstones never come back to life (wa-creel rule). The tombstone row keeps its other columns (`time`, `lat` and `lon` are NOT NULL); project 3's mapper sends a tombstone with only wa-creel's `validTombstone` keys (`id`, `deviceId`, `updatedAt`, `deleted`, plus the server's `serverUpdatedAt`), or the rule rejects the write.
- Each create and edit is one committed write before the UI confirms, so a power cut after the toast keeps the catch.

### 6.2 When the fish button works (my call)

wa-creel needs a fix no older than 60 s with accuracy of 50 m or better. The plotter's `VesselState` has position and `gnssTime` but no accuracy. Rule: the button works exactly when the chart has a position (`ChartController::noPosition` is false); otherwise it is grayed and says "No position". That is already strict: n2kd sends `pos` as null once the fix is older than 5 s (`kNavMaxAge`), and the plotter clears the vessel state 3 s after the stream stops (N2kClient `staleMs`). No new timer. `accuracy` is stored as NULL; wa-creel's Firestore rule does not require it, so NULL syncs. (My call, after the builder check.)

### 6.3 Model stamp

At the tap, from `FishingCall` at the real current time (not the day bar time): `{areaId, score, state, modelTime}` for the area containing the boat, matching wa-creel's `getModelStamp`: the step is `floor` of now to 15 min; `modelTime` is that step's time as an ISO string with the offset the call file gave it (wa-creel copies `data.times[idx]` verbatim), like `2026-12-06T14:15:00-08:00`; `state` is one of `fish`, `fair`, `marginal`, `none`. NULL when the boat is in no area, there is no call, or no step covers now. The stamp is never changed after creation.

### 6.4 Fish button and catch sheet

- Where: chart views whose fishing call is on (the per-view call setting from project 1). My call: the catch log belongs to fishing, and views without the call stay as they are. A view setting "Catches: Show / Hide" in the call block of the Setup sheet, default Show, controls both the button and the pins on that view.
- The button: a BigButton with a fish icon, at least 12 mm. Not in the right-edge zoom column: that column only just fits zoom + and - between two large corner slots at 1024x600. The builder places it within the helm screen priority rules (runtime slots stay clear under way), and shows the spot in a 1024x600 screenshot. Hidden while editing a view, like the zoom column.
- One tap: write the catch (species prefilled with the last species picked, outcome empty), show a toast "Catch logged 2:20 PM" (12-hour), and open the catch sheet.
- The catch sheet, an in-page sheet like AreaSheet (tap only, paginated, no scrolling):
  - Title "Catch at 2:20 PM" (12-hour; date added when not today, "Dec 5, 2:20 PM").
  - Position in the plotter's position format, and the area name from the stamp if any, with its call word.
  - Species: one tap target per species, the chosen one highlighted. A species can be changed but not cleared once set, like wa-creel (my call).
  - Outcome: "Retained" and "Released"; tapping the chosen one again clears it.
  - "Delete" with a confirm "Delete this catch?" (Delete, Cancel).
  - "Done" closes the sheet. Closing keeps the catch even with empty fields.
  - Every change writes at once and bumps `updated_at`. Picking a species also sets the sticky species (setting `catchSpecies`).

### 6.5 Pins

- A GeoJSON source `cm-catches` with one point per live catch (all ages, like wa-creel), and a symbol layer with a fish icon drawn by `Icons.cpp`, magenta like wa-creel's pin with a thin white outline, above tracks and call areas, below own ship and AIS.
- Night palette: real colors dimmed, like navaids and call areas (owner rule for navaids, my call here).
- Tap: hit test in C++ like AIS targets (8 mm), checked after AIS and before call areas. A pin hit opens the catch sheet for that catch.
- The source is rebuilt only when catches change, not on vessel updates (standing CPU goal).

## 7. Constraints

- Qt 6.8, QML, C++, MapLibre as today; no new dependencies; nothing GPL.
- 1024x600 touch screen; tap targets at least 12 mm; UI times 12-hour; US English; no em-dash anywhere.
- Field names and values must pass wa-creel's Firestore rules (firestore.rules lines 46-100, including `keepsRemoval`) when project 3 maps snake_case columns to wa-creel's camelCase keys.

## 8. Left to the builder

- Exact placement of the fish button and toast within ChartPage's current layout.
- The fish icon drawing.
- Sheet pagination if the species row does not fit one page.
- Test structure, following the existing tst_* pattern (store migration, catch model, stamp, QML sheet and button).
