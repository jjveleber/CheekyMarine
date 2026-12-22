# Full screen toggle Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** A Settings row that shows whether the plotter window is full screen and switches it in and out.

**Architecture:** `SettingsPage.qml` gets a `window` property (the app's `ApplicationWindow`, passed from `Main.qml`). A new `ChoiceRow` reads `window.visibility` and calls `window.showFullScreen()` or `window.showNormal()`. Nothing is persisted. Tests pass a stub window object.

**Tech Stack:** Qt 6 QML, Qt Quick Test (`tst_qml`, offscreen).

**Spec:** `docs/superpowers/specs/2026-12-21-fullscreen-toggle-design.md`

## Global Constraints

- Row text exactly `"Full screen: On"` / `"Full screen: Off"`.
- Row `objectName: "row-fullscreen"`, directly after `row-chartNotice`.
- No `Settings` property, nothing in `plotter.db`, no change to `--fullscreen`, `--window` or the launcher.
- No em-dash anywhere; US English.

## Review Focus

1. The owner drags the window down out of full screen (or the desktop takes it out) while Settings is open: the row must read Off at once (binding on `visibility`, not a cached flag). Pinned by `test_settingsFullscreenFollowsWindow`.
2. Window maximized or windowed (`Window.Maximized`, `Window.Windowed`): both read Off, tap goes full screen. Pinned by the same test (sets `Window.Maximized`).
3. `SettingsPage` created without a window (every existing test): no row, no error. Pinned by `test_settingsFullscreenHiddenWithoutWindow`.
4. Real window on the tablet: offscreen tests cannot show real full screen; the owner confirms on CapnButts after release.

---

### Task 1: Full screen row

**Files:**
- Modify: `plotter/qml/SettingsPage.qml` (property block near line 10; new row after `row-chartNotice`, near line 233)
- Modify: `plotter/qml/Main.qml:272-280` (pass `window: root`)
- Test: `plotter/tests/qml/tst_pages.qml` (next to `test_settingsChartNoticeToggle`)

**Interfaces:**
- Produces: `SettingsPage.window: var` (default `null`): an object with `visibility` (a `Window.Visibility` value), `showFullScreen()`, `showNormal()`.

- [ ] **Step 1: Write the failing tests** in `tst_pages.qml`. Add a stub component and three tests:

```qml
Component {
    id: windowStubComp
    QtObject {
        property int visibility: Window.FullScreen
        function showFullScreen() { visibility = Window.FullScreen }
        function showNormal() { visibility = Window.Windowed }
    }
}

function test_settingsFullscreenToggle() {
    const win = createTemporaryObject(windowStubComp, testCase)
    const page = createTemporaryObject(settingsComp, testCase, { width: 1200, height: 800, settings: fixture.settings, window: win })
    const row = H.byName(page, "row-fullscreen")
    verify(row, "row-fullscreen")
    compare(row.text, "Full screen: On")
    tap(row)
    compare(win.visibility, Window.Windowed)
    compare(row.text, "Full screen: Off")
    tap(row)
    compare(win.visibility, Window.FullScreen)
    compare(row.text, "Full screen: On")
    // placed right after the chart notice row
    const notice = H.byName(page, "row-chartNotice")
    const kids = notice.parent.children
    let i = 0
    while (kids[i] !== notice) ++i
    compare(kids[i + 1], row)
}

function test_settingsFullscreenFollowsWindow() {
    const win = createTemporaryObject(windowStubComp, testCase)
    const page = createTemporaryObject(settingsComp, testCase, { width: 1200, height: 800, settings: fixture.settings, window: win })
    const row = H.byName(page, "row-fullscreen")
    win.visibility = Window.Maximized   // the desktop took it out
    compare(row.text, "Full screen: Off")
    tap(row)
    compare(win.visibility, Window.FullScreen)
}

function test_settingsFullscreenHiddenWithoutWindow() {
    const page = makeSettings()
    const row = H.byName(page, "row-fullscreen")
    verify(!row || !row.visible, "no row without a window")
}
```

Add `import QtQuick.Window` to the test file only if `Window.FullScreen` does not resolve with the existing imports.

- [ ] **Step 2: Run, confirm they fail**

Run: `cmake --build build-plotter && ctest --test-dir build-plotter -R tst_qml --output-on-failure`
Expected: FAIL in the three new tests (`row-fullscreen` not found / `window` not a property).

- [ ] **Step 3: Implement**

`SettingsPage.qml`: add `property var window: null // the app window: the Full screen row; null hides it` with the other properties. Add after `row-chartNotice`:

```qml
ChoiceRow {
    objectName: "row-fullscreen"
    visible: page.window !== null
    readonly property bool full: page.window !== null && page.window.visibility === Window.FullScreen
    text: "Full screen: " + (full ? "On" : "Off")
    onClicked: full ? page.window.showNormal() : page.window.showFullScreen()
}
```

`Main.qml`: add `window: root` to the `SettingsPage { ... }` block.

- [ ] **Step 4: Run, confirm pass**

Run: `ctest --test-dir build-plotter --output-on-failure`
Expected: all tests pass, exit status 0 (check `echo $?`, not piped output).

- [ ] **Step 5: Commit**

```bash
git add plotter/qml/SettingsPage.qml plotter/qml/Main.qml plotter/tests/qml/tst_pages.qml
git commit -m "feat(plotter): full screen toggle in Settings"
```

- [ ] **Step 6: Real window check**

Run the built `cheekyplotter --fullscreen` on a desktop session (the laptop or CapnButts via its session): open Settings while full screen (row reads On), drag the window down out of full screen with Settings still open, confirm the row turns Off without leaving the page, tap it, confirm the window is full screen and the row reads On; tap again, confirm it leaves full screen. Record the result on the PR.
