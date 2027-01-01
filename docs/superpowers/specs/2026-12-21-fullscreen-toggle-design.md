# Full screen toggle in Settings: design

Date: 2026-12-21. Status: approved by the owner ("Put something in setting").

## Why

The installed launcher (`installer/cheekymarine.sh`, `install_launcher`) always starts the plotter with `--fullscreen`. The owner can take the window out of fullscreen with the desktop, which is fine, but nothing brings it back: the plotter has no in-app control (plan 4 design, section 7: "no in-app toggle"), and the touch tablet (CapnButts) has no keyboard key to press. The owner needs to put the window back into fullscreen from the app.

## Goals

- A Settings row that puts the window into fullscreen, and takes it out again.
- The row shows the window's real state, including a change made by the desktop.

## Non-goals

- Saving the choice in `plotter.db`. Every launch from the launcher is already fullscreen, and dev builds stay windowed unless `--fullscreen` is passed.
- Changing `--fullscreen`, `--window` or the launcher.
- A key binding (F11) or a control on the chart.

## Anti-goals

- Anything new on the chart or helm screen while under way.

## Approaches

1. **Settings row (picked).** One On/Off row with the other display rows. Uses an existing page and existing row style; no new screen space.
2. Floating button on the chart, shown only when windowed. Rejected: it takes helm screen space, which is reserved for what matters under way.
3. F11 key. Rejected: no keyboard on the tablet.

## Design

- `SettingsPage.qml`: a `ChoiceRow` with `objectName: "row-fullscreen"`, placed after `row-chartNotice` in the display group. Text: `"Full screen: On"` when the window's `visibility` is `Window.FullScreen`, otherwise `"Full screen: Off"`.
- The state is read live from the page's window (`Window.window` / the `Window` attached property), so a desktop-made change updates the label.
- Tap: if full screen, `showNormal()`; otherwise `showFullScreen()`.
- Nothing persisted; no `Settings` property.

## Tests

A Qt test opens Settings, taps `row-fullscreen`, and checks the window visibility and the row text change both ways. If the offscreen platform does not report full screen visibility, the test checks the call path the way `tst_appshell` checks `--fullscreen`, and the laptop or CapnButts confirms the real behavior.

## Left to the builder

- How the page reaches its window (attached `Window` property vs a property passed from `Main.qml`).
- Exact test harness choice, following existing Settings page tests.
