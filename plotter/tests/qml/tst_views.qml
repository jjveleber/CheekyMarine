import QtQuick
import QtTest
import CheekyMarine
import "Helpers.js" as H

// The app shell over the saved views: the favorite tabs and the house tab, the Home page of
// tiles and its tile menu, the pages beside the bar, and the shell tests that need Main (lock,
// banner, record dot).
TestCase {
    id: testCase
    name: "Views"
    width: 1280
    height: 800
    visible: true // TestCase is invisible by default, and so would be everything created in it
    when: windowShown

    QtObject {
        id: chartStub
        property bool follow: true
        property bool fishAvailable: true
        property string mode: "nav"
        property string notice: "NOAA ENC data. Not certified for navigation."
        property bool noPosition: false
        property var legend: [{ abbr: "Blds", meaning: "boulders", kind: "type" }]
        property string palette: "day"
        property string spriteBase: ""
        property var legendCategories: [{ id: "seabed", title: "Seabed", needsPack: false,
                                          rows: [{ label: "boulders", note: "", kind: "seabed", text: "Blds" }] }]
        property var aisSelection: ({})
        property var zooms: [] // zoomBy calls: log2 deltas
        property var target: undefined // what targetAt resolves
        function targetAt(p, r) { return target }
        function selectAt(p, r) { selects++ }
        function clearTarget() { aisSelection = ({}) }
        property int selects: 0 // selectAt calls
        property var callSelected: [] // setCallSelected calls: area ids
        function setCallSelected(id) { callSelected.push(id) }
        function coordinateAt(p) { return { lat: 48.0 + p.y / 1000, lon: -122.0 + p.x / 1000 } }
        function zoomIn() {}
        function zoomOut() {}
        function zoomBy(d) { zooms.push(d) }
        function recenter() { follow = true }
        property string catchHit: ""   // what catchAt answers
        property var catchAts: []      // catchAt calls: radius in px
        function catchAt(p, r) { catchAts.push(r); return catchHit }
    }
    QtObject {
        id: paletteStub
        property string palette: "day"
    }
    Component {
        id: mapStub
        Item {
            signal userGesture()
            property int gestures: 0
            property int moves: 0
            property var scales: [] // scaleBy factors
            onUserGesture: gestures++
            function moveBy(p) { moves++ }
            function scaleBy(f, p) { scales.push(f) }
        }
    }
    // The FishingCall surface the chart page reads (Task 6): a day from 05:00 to 21:00 in 15 min
    // steps, the call covering 06:00 to 18:00; the invokables record their calls.
    QtObject {
        id: callStub
        property bool hasCall: true
        property int step: 4
        property var chosen: new Date(2026, 5, 1, 9, 0)
        property bool atNow: true
        property bool barOpen: false
        property var day: ({})
        property string chip: "Call from 6:12 AM, good to 9:30 PM"
        property bool chipAlert: false
        property var chooses: []
        property var stepsBy: []
        property int backToNows: 0
        function choose(ms) { chooses.push(ms) }
        function stepBy(n) { stepsBy.push(n) }
        function backToNow() { backToNows++ }
        property string areaHit: ""      // what areaAt answers
        property string sheetArea: ""    // what areaForSheet answers
        property var areaAts: []         // areaAt calls: [lat, lon]
        function areaAt(lat, lon) { areaAts.push([lat, lon]); return areaHit }
        function areaForSheet() { return sheetArea }
        signal changed()                 // a new call loaded
        signal timeChanged()             // the chosen time or the fields moved
        property var sheetPatch: ({})    // fields sheet() answers in place of its own
        function sheet(id) {
            return Object.assign({ title: "Area " + id, subtitle: "Edmonds", word: "Fish", color: "#2e9c4b", bottom: "1.2 kn, rising",
                     bait: "Strong, fading", depth: "40 to 90 ft east", best: "6:00 AM to 9:00 AM, peak 7:30 AM",
                     distance: "0.4 nm", strip: ["#2e9c4b", "#aaaaaa", "#2e9c4b", "#c44", "#2e9c4b"], stripIndex: 2 }, sheetPatch)
        }
        function reset() {
            areaHit = ""
            sheetArea = ""
            areaAts = []
            sheetPatch = ({})
            const start = new Date(2026, 5, 1, 5, 0).getTime()
            const steps = []
            for (let i = 0; i <= 64; ++i) {
                const t = start + i * 15 * 60000
                const inCall = i >= 4 && i <= 52
                steps.push({ t: t, label: Qt.formatTime(new Date(t), "HH:mm"), count: inCall ? i % 7 : 0, inCall: inCall })
            }
            day = { start: start, end: start + 64 * 15 * 60000, dawn: start + 30 * 60000, dusk: start + 15 * 3600000,
                    tomorrow: false, nowIndex: 16, steps: steps, lookingAt: "Now \u00B7 9:00 AM" }
            chosen = new Date(2026, 5, 1, 9, 0)
            barOpen = false
            chip = "Call from 6:12 AM, good to 9:30 PM"
            chipAlert = false
            chooses = []
            stepsBy = []
            backToNows = 0
        }
    }
    // The CatchLog surface the chart page reads (catch log Task 6): logCatch answers nextId and keeps
    // a record for it; edits record [kind, id, value]; info answers {} for an unknown or removed id.
    QtObject {
        id: catchStub
        readonly property var speciesList: ["Chinook", "Coho", "Chum", "Pink", "Sockeye", "Lingcod", "Halibut", "Other"]
        property string nextId: "c1"
        property int logs: 0           // logCatch calls
        property var records: ({})     // id: { species, outcome }
        property string photo: ""      // the info.photo every record answers
        property var edits: []
        property var removed: []
        property bool sheetOpen: false
        property var holds: []         // setSheetOpen calls
        function setSheetOpen(v) { holds.push(v); sheetOpen = v }
        signal catchesChanged()
        function add(id) { records[id] = { species: "", outcome: "" } }
        function logCatch() {
            logs++
            if (nextId !== "") {
                add(nextId)
                setSheetOpen(true) // like C++ CatchLog::logCatch: the hold is on before the sheet opens
            }
            return nextId
        }
        function info(id) {
            const r = records[id]
            if (r === undefined) return ({})
            return { id: id, title: "Catch at 2:20 PM", logged: "2:20 PM", position: "47 44.730 N, 122 26.376 W",
                     area: "Jeff Head, east flank: Fish now", species: r.species, outcome: r.outcome, photo: photo }
        }
        function setSpecies(id, v) {
            edits.push(["species", id, v])
            if (v === "") return false
            records[id].species = v
            catchesChanged()
            return true
        }
        function setOutcome(id, v) {
            edits.push(["outcome", id, v])
            records[id].outcome = v
            catchesChanged()
            return true
        }
        function remove(id) {
            removed.push(id)
            delete records[id]
            catchesChanged()
            return true
        }
        property string newest: ""
        function newestId() { return newest }
        function reset() {
            nextId = "c1"
            logs = 0
            records = ({})
            photo = ""
            edits = []
            removed = []
            newest = ""
            sheetOpen = false
            holds = []
        }
    }
    Component { id: mainComp; Main {} }
    Component { id: splashComp; Splash {} }

    function init() {
        failOnWarning(/.*/)
        fixture.reset()
        chartStub.follow = true
        chartStub.mode = "nav"
        chartStub.zooms = []
        chartStub.target = undefined
        chartStub.selects = 0
        chartStub.callSelected = []
        chartStub.fishAvailable = true
        chartStub.aisSelection = ({})
        chartStub.noPosition = false
        chartStub.catchHit = ""
        chartStub.catchAts = []
        callStub.reset()
        catchStub.reset()
        Units.windowWidth = 1280
        Units.windowHeight = 800
        Units.diagonalIn = 10.1
    }

    function cleanup() { Theme.palette = "day" }

    function makeMain(w, h, call, catchLog, extra) {
        const main = createTemporaryObject(mainComp, testCase, Object.assign({
            width: w, height: h, call: call === undefined ? null : call,
            catchLog: catchLog === undefined ? null : catchLog,
            chart: chartStub, chartMap: createTemporaryObject(mapStub, testCase), paletteController: paletteStub,
            settings: fixture.settings, vessel: fixture.vessel, appInfo: fixture.appInfo,
            views: fixture.views, draft: fixture.draft,
            touchLock: fixture.touchLock, tracksController: fixture.tracksController
        }, extra === undefined ? {} : extra))
        verify(main, "Main")
        tryCompare(main, "width", w)
        H.byName(main.contentItem, "splash").visible = false
        waitForRendering(main.contentItem) // the tab column lays out its tabs on the next frame
        return main
    }
    function item(main, name) {
        const it = H.byName(main.contentItem, name)
        verify(it, name)
        return it
    }
    function viewTabs(main) {
        return H.findAll(main.contentItem, it => it.isBigButton === true && it.objectName.startsWith("tab-view-"))
    }
    function tiles(main) {
        return H.findAll(item(main, "homePage"), it => it.isBigButton === true && it.objectName.startsWith("tile-"))
    }
    function goHome(main) {
        mouseClick(item(main, "tab-home"))
        compare(main.page, "home")
        const home = item(main, "homePage")
        verify(home.visible)
        waitForRendering(home)
        return home
    }
    // Scrolls every Flickable above `it` so it is on screen, then clicks it.
    function tap(it) {
        verify(it, "nothing to tap")
        for (let a = it.parent; a; a = a.parent) {
            if (a.contentItem !== undefined && a.contentY !== undefined) {
                const p = it.mapToItem(a, 0, 0)
                if (p.y < 0 || p.y + it.height > a.height)
                    a.contentY = Math.max(0, Math.min(a.contentHeight - a.height, a.contentY + p.y - Units.mm(2)))
            }
        }
        mouseClick(it)
    }
    // A mouse hold on `it` until `done()` holds (the hold is 0.6 s; up to 3 s allowed), then release.
    function hold(it, done) {
        verify(it, "nothing to hold")
        mousePress(it)
        tryVerify(done, 3000, "the hold took effect")
        mouseRelease(it)
    }
    // The tile menu open for the view `id`.
    function menuFor(main, id) {
        const menu = item(main, "tileMenu")
        if (!(menu.visible && menu.viewId === id)) {
            if (menu.visible) mouseClick(H.byName(menu, "menu-close"))
            hold(item(main, "tile-" + id), () => menu.visible)
        }
        verify(menu.visible, "menu open")
        compare(menu.viewId, id)
        compare(main.page, "home", "a hold is not a tap")
        waitForRendering(menu)
        return menu
    }
    function viewOrder() {
        const out = []
        for (const id of ["shipped-nav", "shipped-fish", "shipped-big"]) out[fixture.views.indexOf(id)] = id
        return out
    }

    function test_mainConstructs_data() { return H.sizes() }
    function test_mainConstructs(data) {
        fixture.settings.panelDiagonalIn = data.diagIn
        const main = makeMain(data.w, data.h)
        compare(Units.windowWidth, data.w)
        compare(Units.windowHeight, data.h)
        fuzzyCompare(Units.pxPerMm, data.ppm, 0.001)
        compare(main.pages, ["home", "view", "tracks", "settings", "about"])
        // All pages exist in the stack, so the walk covers them.
        for (const n of ["homePage", "chartPage", "cellPage", "tracksPage", "settingsPage", "aboutPage", "tabBar", "splash"])
            verify(H.byName(main.contentItem, n), n)
        H.checkBigButtons(testCase, Units, main.contentItem)
        const bar = item(main, "tabBar")
        tryVerify(() => {
            const b = H.box(bar, main.contentItem)
            return b.x >= -0.5 && b.y >= -0.5 && Math.abs(b.x + b.w - main.width) < 0.5 && b.y + b.h <= main.height + 0.5
        }, 1000, "tab bar inside the window, on the right edge")
        compare(viewTabs(main).map(t => t.objectName).sort(),
                ["tab-view-shipped-big", "tab-view-shipped-fish", "tab-view-shipped-nav"])
        verify(item(main, "tab-home").isBigButton)
    }

    // Five favorites fit at both sizes on the 10.1 in panel (eight on the 13 in one: more mm of
    // height); one more is a plain view whose tile says so.
    function test_favoriteTabsFollowCapacity_data() { return H.sizes() }
    function test_favoriteTabsFollowCapacity(data) {
        fixture.settings.panelDiagonalIn = data.diagIn
        const main = makeMain(data.w, data.h)
        const cap = data.diagIn > 10.1 ? 8 : 5
        compare(fixture.views.favoriteCapacity, cap)
        for (let i = 0; i < cap - 3; ++i) fixture.views.setFavorite(fixture.views.add(), true)
        compare(viewTabs(main).length, cap)
        const sixth = fixture.views.add()
        fixture.views.setFavorite(sixth, true)
        compare(viewTabs(main).length, cap)
        compare(H.byName(main.contentItem, "tab-view-" + sixth), null)
        verify(!fixture.views.onTabBar(sixth))
        const bar = item(main, "tabBar")
        waitForRendering(bar)
        for (const b of H.findAll(bar, it => it.isBigButton === true)) {
            const p = H.box(b, main.contentItem)
            verify(p.y >= -0.5 && p.y + p.h <= main.height + 0.5,
                   b.objectName + " at " + Math.round(p.y) + ".." + Math.round(p.y + p.h) + ", window " + main.height)
        }
        goHome(main)
        const note = H.byName(item(main, "tile-" + sixth), "tileNote")
        verify(note && note.visible, "the note on the sixth tile")
        compare(note.text, "Not on tab bar (full)")
        for (const id of ["shipped-nav", "shipped-fish", "shipped-big"])
            verify(!H.byName(item(main, "tile-" + id), "tileNote").visible, id + " is on the tab bar")
    }

    // A small panel diagonal leaves the column fewer favorite tabs; every tab and control stays
    // inside the window at full size.
    function test_tabBarFitsTheWindow_data() {
        let out = []
        for (const s of H.sizes())
            for (const d of [7, 10.1])
                out.push({ tag: s.tag + " " + d + " in", w: s.w, h: s.h, diag: d })
        return out
    }
    function test_tabBarFitsTheWindow(data) {
        fixture.settings.panelDiagonalIn = data.diag
        const main = makeMain(data.w, data.h)
        compare(Units.diagonalIn, data.diag)
        const bar = item(main, "tabBar")
        waitForRendering(bar)
        const capacity = PanelMath.favoriteCapacity(bar.height / Units.pxPerMm)
        compare(fixture.views.favoriteCapacity, capacity)
        compare(viewTabs(main).length, Math.min(3, capacity))
        const buttons = H.findAll(bar, it => it.isBigButton === true)
        compare(buttons.length, Math.min(3, capacity) + 3)
        H.checkBigButtons(testCase, Units, bar)
        for (const t of buttons.filter(b => b.objectName.startsWith("tab-")))
            verify(t.width >= Units.mm(15) - 0.5 && t.height >= Units.mm(15) - 0.5, t.objectName)
        for (const b of buttons) {
            const p = b.mapToItem(main.contentItem, 0, 0)
            verify(p.y >= 0 && p.y + b.height <= main.height + 0.5,
                   b.objectName + " at " + Math.round(p.y) + ".." + Math.round(p.y + b.height) + ", window " + main.height)
        }
    }

    function test_tabsAre15mmAndShowIconAndShortName() {
        const main = makeMain(1024, 600)
        const want = { "shipped-nav": ["compass", "Nav"], "shipped-fish": ["fish", "Fish"], "shipped-big": ["hash", "Big #"] }
        const tabs = viewTabs(main).concat([item(main, "tab-home")])
        compare(tabs.length, 4)
        for (const t of tabs) {
            verify(Math.abs(t.width - Units.mm(15)) < 0.5 && Math.abs(t.height - Units.mm(15)) < 0.5,
                   t.objectName + " is " + t.width + "x" + t.height)
            const icons = H.findAll(t, it => it.sourceSize !== undefined && it.name !== undefined)
            compare(icons.length, 1, t.objectName + " has one icon")
            tryCompare(icons[0], "status", Image.Ready)
            if (t.objectName === "tab-home") {
                compare(icons[0].name, "home")
                continue
            }
            const w = want[t.objectName.slice("tab-view-".length)]
            compare(icons[0].name, w[0])
            fuzzyCompare(icons[0].width, Units.mm(6.5), 0.5)
            const labels = H.findAll(t, it => it.text === w[1] && it.font !== undefined && it.isBigButton !== true)
            compare(labels.length, 1, t.objectName + " shows " + w[1])
            fuzzyCompare(labels[0].font.pixelSize, Units.mm(2.9), 0.5)
            verify(icons[0].mapToItem(t, 0, 0).y + icons[0].height <= labels[0].mapToItem(t, 0, 0).y + 0.5, "icon over the name")
        }
        const bar = item(main, "tabBar")
        tryVerify(() => Math.abs(bar.mapToItem(main.contentItem, 0, 0).x + bar.width - main.width) < 0.5,
                  1000, "tab bar on the right edge")
    }

    function test_tapTabShowsView() {
        const main = makeMain(1024, 600)
        mouseClick(item(main, "tab-view-shipped-big"))
        compare(main.page, "view")
        compare(fixture.views.currentId, "shipped-big")
        verify(item(main, "cellPage").visible)
        verify(item(main, "tab-view-shipped-big").highlighted)
        verify(!item(main, "tab-view-shipped-nav").highlighted)
        verify(!item(main, "tab-home").highlighted)
        mouseClick(item(main, "tab-view-shipped-fish"))
        compare(chartStub.mode, "fish")
        verify(item(main, "chartPage").visible)
        verify(item(main, "tab-view-shipped-fish").highlighted)
        verify(!item(main, "tab-view-shipped-big").highlighted)
    }

    function test_tabHoldEmitsViewHeldNotSelected() {
        const main = makeMain(1024, 600)
        const bar = item(main, "tabBar")
        const held = createTemporaryObject(spyComp, testCase, { target: bar, signalName: "viewHeld" })
        const selected = createTemporaryObject(spyComp, testCase, { target: bar, signalName: "viewSelected" })
        const touched = createTemporaryObject(spyComp, testCase, { target: bar, signalName: "touched" })
        hold(item(main, "tab-view-shipped-fish"), () => held.count > 0)
        compare(held.count, 1)
        compare(held.signalArguments[0][0], "shipped-fish")
        compare(selected.count, 0)
        mouseClick(item(main, "editorCancel")) // the hold opened the editor (test_holdFavoriteTabOpensEditor)
        mouseClick(item(main, "tab-home"))
        mouseClick(item(main, "paletteButton"))
        compare(touched.count, 3, "every bar button press")
    }
    Component { id: spyComp; SignalSpy {} }

    // Hold a favorite tab 0.6 s: the editor on that view (spec 6.9); a plain tap still just shows it.
    function test_holdFavoriteTabOpensEditor() {
        const main = makeMain(1024, 600)
        compare(fixture.views.currentId, "shipped-nav")
        const tab = item(main, "tab-view-shipped-fish")
        const t0 = Date.now()
        mousePress(tab)
        verify(!main.editing, "not before the hold time")
        tryVerify(() => main.editing, 3000, "the 0.6 s hold opens the editor")
        verify(Date.now() - t0 >= 590, "after the hold time: " + (Date.now() - t0))
        mouseRelease(tab)
        verify(main.editing, "the editor")
        compare(fixture.views.currentId, "shipped-fish")
        compare(fixture.draft.id, "shipped-fish")
        compare(main.page, "view")
        verify(!item(main, "setupSheet").visible, "a hold opens the editor, not Setup")
        mouseClick(item(main, "editorCancel"))
        compare(main.editing, false)

        mouseClick(item(main, "tab-view-shipped-big"))
        compare(fixture.views.currentId, "shipped-big")
        compare(main.page, "view")
        compare(main.editing, false, "a tap just shows it")
        mouseClick(item(main, "tab-view-shipped-fish"))
        compare(fixture.views.currentId, "shipped-fish")
        compare(main.editing, false)
    }

    // A drag that starts on a view tab and runs over the map neither pans the map (Follow stays on)
    // nor presses the tab: the map's handlers never take over from an item.
    function test_dragFromTabDoesNotPanTheMap() {
        const main = makeMain(1024, 600)
        compare(main.page, "view")
        compare(fixture.views.currentId, "shipped-nav")
        verify(item(main, "tabBar").shown)
        const tab = item(main, "tab-view-shipped-fish")
        const x0 = tab.width / 2, y0 = tab.height / 2
        mousePress(tab, x0, y0)
        for (let i = 1; i <= 15; ++i)
            mouseMove(tab, x0 - Units.mm(i), y0, 10, Qt.LeftButton)
        wait(100)
        mouseRelease(tab, x0 - Units.mm(15), y0)
        compare(main.chartMap.moves, 0, "no pan")
        compare(main.chartMap.gestures, 0, "no gesture")
        compare(chartStub.follow, true, "Follow stays on")
        compare(main.page, "view")
        compare(fixture.views.currentId, "shipped-nav", "the tab was not pressed")
        verify(!main.editing)
    }

    // The touch version of the same drag.
    function test_touchDragFromTabDoesNotPanTheMap() {
        const main = makeMain(1024, 600)
        compare(main.page, "view")
        compare(fixture.views.currentId, "shipped-nav")
        verify(item(main, "tabBar").shown)
        const tab = item(main, "tab-view-shipped-fish")
        const x0 = tab.width / 2, y0 = tab.height / 2
        touchEvent(main).press(0, tab, x0, y0).commit()
        for (let i = 1; i <= 15; ++i)
            touchEvent(main).move(0, tab, x0 - Units.mm(i), y0).commit()
        wait(100)
        touchEvent(main).release(0, tab, x0 - Units.mm(15), y0).commit()
        compare(main.chartMap.moves, 0, "no pan")
        compare(main.chartMap.gestures, 0, "no gesture")
        compare(chartStub.follow, true, "Follow stays on")
        compare(main.page, "view")
        compare(fixture.views.currentId, "shipped-nav", "the tab was not pressed")
        verify(!main.editing)
    }

    function test_nonFavoriteViewHighlightsHouse() {
        const main = makeMain(1024, 600)
        const id = fixture.views.add()
        goHome(main)
        verify(item(main, "tab-home").highlighted, "Home highlights the house")
        tap(item(main, "tile-" + id))
        compare(main.page, "view")
        compare(fixture.views.currentId, id)
        verify(item(main, "tab-home").highlighted)
        for (const t of viewTabs(main)) verify(!t.highlighted, t.objectName)
        mouseClick(item(main, "tab-view-shipped-nav"))
        verify(!item(main, "tab-home").highlighted)
    }

    function test_homeTilesInOrder_data() { return H.sizes() }
    function test_homeTilesInOrder(data) {
        fixture.settings.panelDiagonalIn = data.diagIn
        const main = makeMain(data.w, data.h)
        const home = goHome(main)
        const order = ["tile-shipped-nav", "tile-shipped-fish", "tile-shipped-big", "tile-new", "tile-tracks", "tile-settings", "tile-about"]
        const all = tiles(main)
        compare(all.map(t => t.objectName).sort(), order.slice().sort())
        const boxes = order.map(n => H.box(item(main, n), home))
        for (let i = 1; i < boxes.length; ++i) {
            const a = boxes[i - 1], b = boxes[i]
            verify((Math.abs(a.y - b.y) < 0.5 && b.x > a.x) || b.y >= a.y + a.h - 0.5, order[i] + " comes after " + order[i - 1])
        }
        const cols = 3 // at both sizes on the 10.1 in panel
        compare(home.columns, cols)
        compare(boxes.filter(b => Math.abs(b.y - boxes[0].y) < 0.5).length, cols, "tiles in the first row")
        for (let i = 0; i < boxes.length; ++i) {
            verify(boxes[i].w >= Units.mm(40) - 0.5 && boxes[i].h >= Units.mm(30) - 0.5,
                   order[i] + " is " + Math.round(boxes[i].w / Units.pxPerMm) + "x" + Math.round(boxes[i].h / Units.pxPerMm) + " mm")
            verify(boxes[i].x + boxes[i].w <= home.width - home.rightInset + 0.5, order[i] + " clear of the bar")
        }
        for (const n of order.slice(0, 3)) {
            const thumb = H.byName(item(main, n), "viewThumb")
            verify(thumb && thumb.visible, n + " thumb")
            verify(thumb.height >= Units.mm(12) - 0.5, n + " thumb is " + thumb.height)
        }
        const stars = order.slice(0, 3).map(n => H.byName(item(main, n), "tileStar"))
        verify(stars.every(s => s && s.visible && s.name === "star"), "the shipped views are favorites")
        compare(H.findAll(item(main, "tile-tracks"), it => it.name === "map").length, 1)
        compare(H.findAll(item(main, "tile-settings"), it => it.name === "settings").length, 1)
        compare(item(main, "tile-new").text, "+ New view")
    }

    // A page with less than 3 x 40 mm free beside the bar (no shipped window and diagonal gives one:
    // even 7 in at 1024x600 leaves 43 mm a column) lays the tiles out in two columns.
    Component { id: homeComp; HomePage {} }
    function test_homeTwoColumnsWhenNarrow_data() { return H.sizes() }
    function test_homeTwoColumnsWhenNarrow(data) {
        Units.windowWidth = data.w
        Units.windowHeight = data.h
        Units.diagonalIn = data.diagIn
        const home = createTemporaryObject(homeComp, testCase, {
            width: Units.mm(17 + 6 + 110), height: data.h, rightInset: Units.mm(17), views: fixture.views })
        verify(home, "HomePage")
        waitForRendering(home)
        compare(home.columns, 2)
        const order = ["tile-shipped-nav", "tile-shipped-fish", "tile-shipped-big", "tile-new"]
        const boxes = order.map(n => H.box(H.byName(home, n), home))
        verify(Math.abs(boxes[0].y - boxes[1].y) < 0.5 && boxes[1].x > boxes[0].x, "first row: two tiles")
        verify(boxes[2].y >= boxes[0].y + boxes[0].h - 0.5 && Math.abs(boxes[2].x - boxes[0].x) < 0.5, "third tile starts row two")
        for (let i = 0; i < boxes.length; ++i) {
            verify(boxes[i].w >= Units.mm(40) - 0.5, order[i] + " is " + boxes[i].w)
            verify(boxes[i].x + boxes[i].w <= home.width - home.rightInset + 0.5, order[i] + " clear of the bar")
        }
    }

    // A view switch loads the draft once.
    function test_viewSwitchLoadsDraftOnce() {
        const main = makeMain(1024, 600)
        const loads = createTemporaryObject(spyComp, testCase, { target: fixture.draft, signalName: "idChanged" })
        mouseClick(item(main, "tab-view-shipped-fish"))
        compare(fixture.draft.id, "shipped-fish")
        compare(loads.count, 1, "tab")
        goHome(main)
        tap(item(main, "tile-shipped-big"))
        compare(fixture.draft.id, "shipped-big")
        compare(loads.count, 2, "tile")
        goHome(main)
        tap(item(main, "tile-new"))
        compare(loads.count, 3, "new view")
    }

    // The thumbnail draws the view: a chart kind's on slots over its chart colour, a cell view's cells.
    function test_viewThumbDrawsTheView() {
        const main = makeMain(1024, 600)
        goHome(main)
        const nav = H.byName(item(main, "tile-shipped-nav"), "viewThumb")
        compare(nav.color, Theme.thumbNav)
        compare(H.findAll(nav, it => it.objectName === "thumbSlot" && it.visible).length, 2) // TL and TR
        compare(H.byName(item(main, "tile-shipped-fish"), "viewThumb").color, Theme.thumbFish)
        const big = H.byName(item(main, "tile-shipped-big"), "viewThumb")
        compare(big.color, Theme.background)
        const cells = H.findAll(big, it => it.objectName === "thumbCell" && it.visible)
        compare(cells.length, 2)
        verify(Math.abs(cells[0].width - (big.width - 6) / 2) < 1, "two columns, 2 px gaps: " + cells[0].width)
    }

    function test_homeTileTapShowsView() {
        const main = makeMain(1024, 600)
        goHome(main)
        tap(item(main, "tile-shipped-fish"))
        compare(main.page, "view")
        compare(fixture.views.currentId, "shipped-fish")
        compare(chartStub.mode, "fish")
        verify(item(main, "chartPage").visible)
        verify(item(main, "tab-view-shipped-fish").highlighted)
        verify(!item(main, "tab-home").highlighted)
    }

    function test_homeTilesOpenTracksSettingsAbout() {
        const main = makeMain(1024, 600)
        goHome(main)
        tap(item(main, "tile-tracks"))
        compare(main.page, "tracks")
        verify(item(main, "tracksPage").visible)
        verify(item(main, "recordButton").visible)
        goHome(main)
        tap(item(main, "tile-settings"))
        compare(main.page, "settings")
        verify(item(main, "settingsPage").visible)
        waitForRendering(item(main, "settingsPage"))
        tap(item(main, "aboutButton"))
        compare(main.page, "about")
        goHome(main)
        tap(item(main, "tile-about"))
        compare(main.page, "about")
        verify(item(main, "aboutPage").visible)
        mouseClick(item(main, "aboutBack"))
        compare(main.page, "home")
    }

    function test_tileMenuActions() {
        const main = makeMain(1024, 600)
        goHome(main)
        let menu = menuFor(main, "shipped-fish")
        H.checkBigButtons(testCase, Units, menu)
        mouseClick(H.byName(menu, "menu-moveRight"))
        compare(viewOrder(), ["shipped-nav", "shipped-big", "shipped-fish"])

        menu = menuFor(main, "shipped-fish")
        const fav = H.byName(menu, "menu-favorite")
        compare(fav.text, "Favorite off")
        mouseClick(fav)
        verify(!fixture.views.viewJson("shipped-fish").favorite)
        verify(!H.byName(item(main, "tile-shipped-fish"), "tileStar").visible, "star gone")
        compare(H.byName(main.contentItem, "tab-view-shipped-fish"), null)
        menu = menuFor(main, "shipped-fish")
        compare(H.byName(menu, "menu-favorite").text, "Favorite on")

        mouseClick(H.byName(menu, "menu-duplicate"))
        compare(fixture.views.count, 4)
        const dup = tiles(main).filter(t => t.name === "Fishing 2")
        compare(dup.length, 1, "a tile named Fishing 2")
        const dupId = dup[0].objectName.slice("tile-".length)

        menu = menuFor(main, dupId)
        mouseClick(H.byName(menu, "menu-delete"))
        const ask = H.byName(menu, "menu-deleteQuestion")
        verify(ask.visible)
        compare(ask.text, "Delete Fishing 2?")
        mouseClick(H.byName(menu, "menu-keep"))
        compare(fixture.views.count, 4)
        verify(H.byName(main.contentItem, "tile-" + dupId), "still there")

        menu = menuFor(main, dupId)
        mouseClick(H.byName(menu, "menu-delete"))
        mouseClick(H.byName(menu, "menu-deleteYes"))
        compare(fixture.views.count, 3)
        compare(fixture.views.indexOf(dupId), -1)
        compare(H.byName(main.contentItem, "tile-" + dupId), null)
        verify(!menu.visible)
        compare(main.page, "home")
    }

    // A tap outside the menu closes it and does nothing else.
    function test_tileMenuClosesOnOutsideTap() {
        const main = makeMain(1024, 600)
        const home = goHome(main)
        const menu = menuFor(main, "shipped-nav")
        mouseClick(home, Units.mm(2), Units.mm(2))
        verify(!menu.visible)
        compare(main.page, "home")
    }

    // Review Focus 4: there is always at least one view.
    function test_lastViewCannotBeDeleted() {
        verify(fixture.views.remove("shipped-fish"))
        verify(fixture.views.remove("shipped-big"))
        compare(fixture.views.count, 1)
        const main = makeMain(1024, 600)
        goHome(main)
        const menu = menuFor(main, "shipped-nav")
        const del = H.byName(menu, "menu-delete")
        verify(!del.enabled)
        compare(del.text, "Can't delete the last view")
        mouseClick(del)
        compare(fixture.views.count, 1)
        verify(!H.byName(menu, "menu-deleteQuestion").visible)
    }

    function test_newViewTileAddsAndShows() {
        const main = makeMain(1024, 600)
        goHome(main)
        tap(item(main, "tile-new"))
        compare(fixture.views.count, 4)
        compare(fixture.views.viewJson(fixture.views.currentId).name, "View 4")
        compare(fixture.draft.name, "View 4")
        compare(main.page, "view")
        verify(item(main, "chartPage").visible)
    }

    // A New whose insert fails opens no editor: the shown view stays and nothing can delete it.
    function test_newViewInsertFailureOpensNoEditor() {
        const main = makeMain(1024, 600)
        goHome(main)
        fixture.failViewInserts(true)
        ignoreWarning(/views: insert failed/)
        tap(item(main, "tile-new"))
        fixture.failViewInserts(false)
        compare(fixture.views.count, 3)
        compare(fixture.views.currentId, "shipped-nav")
        verify(!main.editing, "no editor")
        verify(!main.editingNew)
        compare(main.page, "home")
    }

    // Every page keeps its controls left of the bar.
    function test_pagesHonourRightInset_data() {
        let out = []
        for (const s of H.sizes())
            for (const p of [["tracks", "tracksPage"], ["settings", "settingsPage"], ["about", "aboutPage"], ["home", "homePage"]])
                out.push({ tag: s.tag + " " + p[0], w: s.w, h: s.h, diagIn: s.diagIn, page: p[0], item: p[1] })
        return out
    }
    function test_pagesHonourRightInset(data) {
        fixture.addTrack(1.7e9)
        fixture.settings.panelDiagonalIn = data.diagIn
        const main = makeMain(data.w, data.h)
        main.page = data.page
        const page = item(main, data.item)
        verify(page.visible)
        waitForRendering(page)
        const bar = item(main, "tabBar")
        fuzzyCompare(page.rightInset, bar.width, 0.5)
        fuzzyCompare(page.width, main.width, 0.5)
        const right = page.width - page.rightInset
        const buttons = H.findAll(page, it => it.isBigButton === true)
        verify(buttons.length > 0)
        for (const b of buttons) {
            const p = H.box(b, page)
            verify(p.x + p.w <= right + 0.5, b.objectName + " (" + b.text + ") ends at " + Math.round(p.x + p.w) + ", bar at " + Math.round(right))
        }
    }

    function test_tabsSwitchPagesAndPaletteCycles() {
        const main = makeMain(1024, 600)
        compare(main.page, "view")
        verify(H.byName(main.contentItem, "tab-tracks") === null, "no Tracks tab")
        mouseClick(item(main, "tab-home"))
        compare(main.page, "home")
        mouseClick(item(main, "tab-view-shipped-nav"))
        compare(main.page, "view")
        verify(item(main, "chartPage").visible)
        compare(fixture.settings.paletteMode, "auto")
        const pal = item(main, "paletteButton")
        mouseClick(pal)
        compare(fixture.settings.paletteMode, "day")
        mouseClick(pal)
        mouseClick(pal)
        compare(fixture.settings.paletteMode, "night")
        mouseClick(pal)
        compare(fixture.settings.paletteMode, "auto")
    }

    function test_mainShowsCellPageForNoneViews() {
        const main = makeMain(1024, 600)
        const chart = item(main, "chartPage"), cells = item(main, "cellPage")
        verify(chart.visible)
        verify(!cells.visible)
        compare(chartStub.mode, "nav")
        fixture.views.currentId = "shipped-big"
        compare(fixture.draft.chart, "none")
        verify(cells.visible)
        verify(!chart.visible)
        fixture.views.currentId = "shipped-nav"
        verify(chart.visible)
        verify(!cells.visible)
        compare(chartStub.mode, "nav")
        fixture.views.currentId = "shipped-fish"
        verify(chart.visible)
        compare(chartStub.mode, "fish")
    }

    function test_mainBannerFollowsSchemaMismatch() {
        const main = makeMain(1024, 600)
        const banner = item(main, "noDataBanner")
        verify(banner.visible)
        compare(banner.text, "No data from N2K")
        fixture.appInfo.setSchemaMismatch(2)
        compare(banner.text, "Daemon too new or too old")
        fixture.setVessel(3, 2)
        verify(!banner.visible)
    }

    function test_lockSwallowsTouchesAndLongPressUnlocks() {
        const main = makeMain(1024, 600)
        const overlay = item(main, "lockOverlay")
        verify(!overlay.visible, "no overlay while unlocked")
        mouseClick(item(main, "lockButton"))
        verify(fixture.touchLock.locked, "the Lock button locks")
        verify(overlay.visible)
        mouseClick(item(main, "tab-home"))
        compare(main.page, "view")
        mouseClick(item(main, "paletteButton"))
        compare(fixture.settings.paletteMode, "auto")
        // A mouse drag and a wheel turn on the chart stop at the lock too.
        const map = item(main, "mapArea")
        mouseDrag(map, 300, 300, 120, 0)
        mouseWheel(map, 300, 300, 0, 120)
        compare(main.chartMap.gestures, 0, "no pan while locked")
        compare(main.chartMap.moves, 0)
        compare(main.chartMap.scales.length, 0)
        compare(chartStub.zooms.length, 0, "no zoom while locked")

        const holdTarget = H.byName(overlay, "lockHold")
        mousePress(holdTarget)
        fixture.advance(1000)
        verify(fixture.touchLock.holdProgress > 0.6 && fixture.touchLock.holdProgress < 0.7, "ring at " + fixture.touchLock.holdProgress)
        mouseRelease(holdTarget)
        compare(fixture.touchLock.holdProgress, 0)
        verify(fixture.touchLock.locked, "a short press does not unlock")

        mousePress(holdTarget)
        fixture.advance(1500)
        mouseRelease(holdTarget)
        verify(!fixture.touchLock.locked, "1.5 s unlocks")
        verify(!overlay.visible)
        mouseWheel(map, 300, 300, 0, 120)
        compare(chartStub.zooms.length, 1, "the wheel zooms once unlocked")
        mouseDrag(map, 300, 300, 120, 0)
        compare(main.chartMap.gestures, 1, "the drag pans once unlocked")
        mouseClick(item(main, "tab-home"))
        compare(main.page, "home")
    }

    // A finger tap at the item's centre: the touch path, as on the panel (not the mouse path).
    function touchTap(it) {
        verify(it, "nothing to tap")
        touchEvent(it).press(0, it, it.width / 2, it.height / 2).commit()
        touchEvent(it).release(0, it, it.width / 2, it.height / 2).commit()
    }
    function pinchOut(it) {
        const cx = it.width / 2, cy = it.height / 2
        touchEvent(it).press(0, it, cx - 50, cy).press(1, it, cx + 50, cy).commit()
        for (let i = 1; i <= 10; ++i)
            touchEvent(it).move(0, it, cx - 50 - 10 * i, cy).move(1, it, cx + 50 + 10 * i, cy).commit()
        touchEvent(it).release(0, it, cx - 150, cy).release(1, it, cx + 150, cy).commit()
    }

    // The same through touch: taps on the tabs and palette, a pinch and a wheel turn on the chart
    // all stop at the lock; a finger hold on the padlock unlocks, and then they all work.
    function test_lockSwallowsTouchPinchAndWheel() {
        const main = makeMain(1024, 600)
        const map = item(main, "mapArea")
        waitForRendering(main.contentItem)
        touchTap(item(main, "lockButton"))
        verify(fixture.touchLock.locked, "a tap on Lock locks")
        touchTap(item(main, "tab-home"))
        compare(main.page, "view")
        touchTap(item(main, "paletteButton"))
        compare(fixture.settings.paletteMode, "auto")
        pinchOut(map)
        compare(chartStub.zooms.length, 0, "no pinch zoom while locked")
        mouseWheel(map, map.width / 2, map.height / 2, 0, 120)
        compare(chartStub.zooms.length, 0, "no wheel zoom while locked")
        touchEvent(map).press(0, map, 300, 300).commit()
        for (let i = 1; i <= 10; ++i)
            touchEvent(map).move(0, map, 300 + 12 * i, 300).commit()
        touchEvent(map).release(0, map, 420, 300).commit()
        compare(main.chartMap.gestures, 0, "no pan while locked: follow stays on")
        compare(main.chartMap.moves, 0)
        compare(main.chartMap.scales.length, 0)

        const holdTarget = item(main, "lockHold")
        touchEvent(holdTarget).press(0, holdTarget, holdTarget.width / 2, holdTarget.height / 2).commit()
        fixture.advance(1500)
        touchEvent(holdTarget).release(0, holdTarget, holdTarget.width / 2, holdTarget.height / 2).commit()
        verify(!fixture.touchLock.locked, "a 1.5 s finger hold unlocks")

        touchTap(item(main, "paletteButton"))
        compare(fixture.settings.paletteMode, "day")
        mouseWheel(map, map.width / 2, map.height / 2, 0, 120)
        compare(chartStub.zooms.length, 1, "the wheel zooms once unlocked")
        pinchOut(map)
        verify(chartStub.zooms.length > 1, "the pinch zooms once unlocked")
        touchTap(item(main, "tab-home"))
        compare(main.page, "home")
        touchTap(item(main, "tab-view-shipped-fish"))
        compare(main.page, "view")
        compare(fixture.views.currentId, "shipped-fish")
    }

    // The overlay is invisible while unlocked: it must not hold the key focus or eat keys then.
    function test_lockOverlayTakesNoKeysWhileUnlocked() {
        const main = makeMain(1024, 600)
        const overlay = item(main, "lockOverlay")
        waitForRendering(main.contentItem)
        keyClick(Qt.Key_B)
        compare(overlay.swallowed, 0, "a key before any lock")
        verify(!overlay.activeFocus, "no key focus before any lock")

        fixture.touchLock.lockNow()
        verify(overlay.activeFocus, "the overlay takes the key focus on lock")
        keyClick(Qt.Key_B)
        compare(overlay.swallowed, 1, "a key while locked")

        const holdTarget = item(main, "lockHold")
        mousePress(holdTarget)
        fixture.advance(1500)
        mouseRelease(holdTarget)
        verify(!fixture.touchLock.locked)
        const n = overlay.swallowed
        keyClick(Qt.Key_B)
        keyClick(Qt.Key_Tab)
        compare(overlay.swallowed, n, "keys after unlock")
        verify(!overlay.activeFocus, "no key focus after unlock")
    }

    // Every input the lock stops pulses the padlock (owner: the screen is locked, not dead): a tap,
    // a wheel turn, a pinch and a key press. The unlock hold does not count. A key reaches nothing.
    function test_lockPulsesOnEverySwallowedInputAndTakesKeys() {
        const main = makeMain(1024, 600)
        const map = item(main, "mapArea")
        const overlay = item(main, "lockOverlay")
        waitForRendering(main.contentItem)
        fixture.touchLock.lockNow()
        compare(overlay.swallowed, 0)
        verify(overlay.activeFocus, "the overlay holds the key focus while locked")
        verify(!overlay.pulsing)

        touchTap(map)
        compare(overlay.swallowed, 1, "a tap")
        verify(overlay.pulsing, "the tap pulses the padlock")
        mouseWheel(map, map.width / 2, map.height / 2, 0, 120)
        compare(overlay.swallowed, 2, "a wheel turn")
        const n = overlay.swallowed
        pinchOut(map)
        verify(overlay.swallowed > n, "a pinch")
        const k = overlay.swallowed
        keyClick(Qt.Key_Plus)
        keyClick(Qt.Key_Escape)
        compare(overlay.swallowed, k + 2, "key presses")
        compare(chartStub.zooms.length, 0, "nothing reached the chart")
        compare(main.chartMap.gestures, 0)
        compare(main.chartMap.scales.length, 0)
        compare(main.page, "view")
        verify(overlay.activeFocus, "still focused after the inputs")

        const holdTarget = item(main, "lockHold")
        const before = overlay.swallowed
        mousePress(holdTarget)
        fixture.advance(1500)
        mouseRelease(holdTarget)
        verify(!fixture.touchLock.locked, "the hold still unlocks")
        compare(overlay.swallowed, before, "the hold is not a swallowed input")
        tryVerify(() => !overlay.pulsing, 1000, "the pulse ends")
        mouseWheel(map, map.width / 2, map.height / 2, 0, 120)
        compare(chartStub.zooms.length, 1, "the wheel zooms once unlocked")
    }

    function test_lockHoldTargetIsOverTheLockButton() {
        const main = makeMain(1024, 600)
        fixture.touchLock.lockNow()
        const holdTarget = item(main, "lockHold")
        const button = item(main, "lockButton")
        tryVerify(() => {
            const a = holdTarget.mapToItem(main.contentItem, 0, 0), b = button.mapToItem(main.contentItem, 0, 0)
            return Math.abs(a.x - b.x) < 1 && Math.abs(a.y - b.y) < 1
        }, 1000, "hold over the button")
        verify(holdTarget.width >= Units.mm(12) - 0.5 && holdTarget.height >= Units.mm(12) - 0.5)
    }

    // The bar on the view's right edge, or slid off it.
    function barShown(main) {
        const bar = item(main, "tabBar")
        return Math.abs(bar.x - (main.width - bar.width)) < 0.5
    }
    function barHidden(main) { return item(main, "tabBar").x >= main.width - 1 }
    // Shows the view `id` from its tab, then waits for the bar to slide off (hideDelayMs is short).
    function hideBarOn(main, id) {
        mouseClick(item(main, "tab-view-" + id))
        compare(main.page, "view")
        tryVerify(() => barHidden(main), 1000, "the bar slid off")
        verify(!item(main, "tabBar").shown)
    }

    function test_barHidesAfterDelayAndPlainTapShowsIt() {
        const main = makeMain(1024, 600)
        const bar = item(main, "tabBar")
        main.hideDelayMs = 200
        mouseClick(item(main, "tab-view-shipped-nav"))
        verify(barShown(main))
        tryVerify(() => barHidden(main), 1000, "hidden after the delay and the slide: x " + bar.x)
        main.hideDelayMs = 2000 // long enough to see it back
        const map = item(main, "mapArea")
        mouseClick(map, map.width / 2, map.height / 2)
        verify(bar.shown)
        tryVerify(() => barShown(main), 1500, "back after the 150 ms slide")

        main.hideDelayMs = 200
        hideBarOn(main, "shipped-big")
        main.hideDelayMs = 2000
        const cells = item(main, "cellPage")
        verify(cells.visible)
        mouseClick(item(main, "cell-0"))
        verify(bar.shown, "a cell tap shows the bar")
        tryVerify(() => barShown(main), 1500)
        main.hideDelayMs = 200
        hideBarOn(main, "shipped-big")
        mouseClick(cells, 1, 1) // the gap round the cells
        verify(bar.shown, "a background tap shows the bar")
        tryVerify(() => barShown(main), 1500)
    }

    // The view's own buttons do their job and leave the bar hidden.
    function test_establishedButtonsLeaveTheBarHidden() {
        const main = makeMain(1024, 600)
        const bar = item(main, "tabBar")
        main.hideDelayMs = 200
        hideBarOn(main, "shipped-nav")
        const stillHidden = what => {
            verify(!bar.shown, what + " leaves the bar hidden")
            verify(barHidden(main), what)
        }
        verify(!item(main, "zoomInButton").visible, "+ hides with the bar")
        verify(!item(main, "legendButton").visible, "Legend hides with the bar")
        chartStub.follow = false
        const recenter = item(main, "recenterButton")
        waitForRendering(recenter)
        mouseClick(recenter)
        verify(chartStub.follow, "recentered")
        stillHidden("Recenter")
        chartStub.target = { mmsi: 1 }
        const map = item(main, "mapArea")
        mouseClick(map, map.width / 2, map.height / 2)
        stillHidden("an AIS target")

        chartStub.target = undefined
        chartStub.fishAvailable = false
        fixture.views.currentId = "shipped-fish" // the tab is off screen with the bar
        stillHidden("the view switch")
        const chip = item(main, "noFishChip")
        verify(chip.visible)
        const plain = createTemporaryObject(spyComp, testCase, { target: item(main, "chartPage"), signalName: "plainTap" })
        mouseClick(chip)
        compare(plain.count, 0, "the chip takes its own tap")
        stillHidden("the No fishing chart chip")
    }

    // The hide slides the slots to the right edge with the bar (TR, BR, Right, Top and Bottom
    // follow it; TL, BL, Recenter and the chip stay put) and hides +, - and Legend; drawn sizes do
    // not change. The bar's return puts everything back.
    function test_slotsFollowTheBarAndTheButtonsHide() {
        chartStub.fishAvailable = false
        chartStub.follow = false
        const main = makeMain(1024, 600)
        main.hideDelayMs = 0 // never, until the boxes are recorded
        mouseClick(item(main, "tab-view-shipped-fish"))
        compare(main.page, "view")
        for (const [id, field, mm] of [["BL", "cog", 8], ["BR", "stw", 8], ["Top", "time", 6], ["Bottom", "pos", 5], ["Right", "hdg", 8]])
            fixture.draft.setSlot(id, true, field, mm)
        const page = item(main, "chartPage")
        const map = item(main, "mapArea")
        waitForRendering(page)
        const slots = H.findAll(page, it => it.slotId !== undefined && it.drawnMm !== undefined && it.visible)
        const slot = id => slots.find(s => s.slotId === id)
        for (const id of ["TL", "TR", "BL", "BR", "Top", "Bottom", "Right"]) verify(slot(id), id + " shown")
        const fixed = ["recenterButton", "noFishChip"].map(n => item(main, n))
        const hidden = ["zoomInButton", "zoomOutButton", "legendButton"].map(n => item(main, n))
        for (const it of fixed.concat(hidden)) verify(it.visible, it.objectName)
        const boxOf = it => H.box(it, main.contentItem)
        const watched = slots.concat(fixed, hidden)
        const before = watched.map(boxOf)
        const drawn = slots.map(s => s.drawnMm)
        const mapWidth = map.width
        const margin = Units.mm(1.5)

        main.hideDelayMs = 200
        // barHidden() is true a fraction of a pixel before the slide ends; the widths below are exact.
        tryVerify(() => item(main, "tabBar").x >= main.width - 0.01, 1500, "the bar slid all the way off")
        const right = boxOf(slot("Right"))
        fuzzyCompare(right.x + right.w, main.width, 1)
        for (const id of ["TR", "BR"]) {
            const b = boxOf(slot(id))
            fuzzyCompare(b.x + b.w, right.x - margin, 1, id + " at the edge, clear of the Right bar")
        }
        for (const id of ["Top", "Bottom"]) compare(boxOf(slot(id)).w, main.width, id)
        for (const it of [slot("TL"), slot("BL")].concat(fixed))
            compare(boxOf(it), before[watched.indexOf(it)], it.objectName || it.slotId)
        for (const it of hidden) verify(!it.visible, it.objectName + " hidden with the bar")
        compare(map.width, mapWidth, "the map keeps its width")
        fuzzyCompare(boxOf(map).x + map.width, right.x, 1, "the map runs up to the Right bar, at the edge")
        compare(slots.map(s => s.drawnMm), drawn, "drawn sizes unchanged")

        main.hideDelayMs = 2000 // long enough to see it back
        mouseClick(map, map.width / 2, map.height / 2)
        verify(item(main, "tabBar").shown)
        tryVerify(() => barShown(main) && JSON.stringify(watched.map(boxOf)) === JSON.stringify(before), 1500,
                  "every box back: " + JSON.stringify(watched.map(boxOf)))
        for (const it of hidden) verify(it.visible, it.objectName + " back with the bar")
        compare(slots.map(s => s.drawnMm), drawn)
        compare(map.width, mapWidth, "the map keeps its width with the bar back")

        // With no Right bar the map runs under the strip, shown or hidden.
        fixture.draft.setSlot("Right", false, "hdg", 8)
        compare(map.width, main.width)
        main.hideDelayMs = 200
        tryVerify(() => barHidden(main), 1500, "the bar slid off again")
        compare(map.width, main.width)
    }

    // A None view's cells widen into the strip when the bar slides off and come back exactly when it
    // shows; heights never change, digits never get smaller (they may refit larger, issue #35).
    function test_cellsFollowTheBar_data() { return H.sizes() }
    function test_cellsFollowTheBar(data) {
        fixture.settings.panelDiagonalIn = data.diagIn
        const main = makeMain(data.w, data.h)
        main.hideDelayMs = 0
        mouseClick(item(main, "tab-view-shipped-big"))
        compare(main.page, "view")
        const page = item(main, "cellPage")
        waitForRendering(page)
        const cells = H.findAll(page, it => it.objectName.startsWith("cell-") && it.visible)
                          .sort((a, b) => a.objectName.localeCompare(b.objectName))
        compare(cells.length, 2)
        const boxOf = it => H.box(it, main.contentItem)
        const before = cells.map(boxOf)
        const digits = () => cells.map(c => H.byName(c, "cellValue").fontInfo.pixelSize)
        const digitsBefore = digits()
        const gap = page.gap

        main.hideDelayMs = 200
        tryVerify(() => item(main, "tabBar").x >= main.width - 0.01, 1500, "the bar slid all the way off")
        const after = cells.map(boxOf)
        for (let i = 0; i < cells.length; ++i) {
            compare(after[i].y, before[i].y, "cell-" + i + " y")
            compare(after[i].h, before[i].h, "cell-" + i + " height")
            fuzzyCompare(after[i].w, (main.width - 3 * gap) / 2, 1, "cell-" + i + " half of the full width")
        }
        compare(after[0].x, before[0].x, "cell-0 stays at the left edge")
        fuzzyCompare(after[1].x + after[1].w, main.width - gap, 1, "cell-1 reaches the right edge")
        const digitsAfter = digits()
        for (let i = 0; i < cells.length; ++i) verify(digitsAfter[i] >= digitsBefore[i] - 0.01, "digits never smaller: " + digitsBefore + " to " + digitsAfter)

        main.hideDelayMs = 2000
        mouseClick(cells[0], cells[0].width / 2, cells[0].height / 2) // a plain tap brings the bar back
        verify(item(main, "tabBar").shown)
        tryVerify(() => barShown(main) && JSON.stringify(cells.map(boxOf)) === JSON.stringify(before), 1500,
                  "every cell back: " + JSON.stringify(cells.map(boxOf)))
        compare(digits(), digitsBefore, "digits back to their size")
    }

    // The legend sheet follows the bar: once it slides off, the sheet covers the strip too, so
    // none of the slots that moved into it shows beside the sheet.
    function test_legendSheetCoversTheStripWhenTheBarHides() {
        const main = makeMain(1024, 600)
        main.hideDelayMs = 0
        mouseClick(item(main, "tab-view-shipped-nav"))
        const page = item(main, "chartPage")
        const sheet = item(main, "legendSheet")
        mouseClick(item(main, "legendButton"))
        verify(sheet.visible)
        main.hideDelayMs = 200
        tryVerify(() => barHidden(main), 1500, "the bar slid off")
        tryVerify(() => Math.abs(H.box(sheet, page).x + sheet.width - page.width) < 1, 1500,
                  "the sheet runs to the page's edge: " + JSON.stringify(H.box(sheet, page)))
    }

    function test_barNeverHidesOnHomeTracksSettingsAbout() {
        const main = makeMain(1024, 600)
        main.hideDelayMs = 100
        for (const p of ["home", "tracks", "settings", "about"]) {
            main.page = p
            wait(300)
            verify(item(main, "tabBar").shown, p)
            verify(barShown(main), p)
        }
    }

    function test_offNeverHides() {
        fixture.settings.tabBarHideS = 0
        const main = makeMain(1024, 600)
        compare(main.hideDelayMs, 0)
        mouseClick(item(main, "tab-view-shipped-nav"))
        wait(300)
        verify(item(main, "tabBar").shown)
        verify(barShown(main))
    }

    // A bar button press starts the delay again; so does a tap on the bar between its buttons.
    function test_barTapRestartsTheDelay() {
        const main = makeMain(1024, 600)
        const bar = item(main, "tabBar")
        // Each check is past the deadline before it (so only a restart keeps the bar) and 800 ms
        // before its own (so a slow wait cannot fail it).
        main.hideDelayMs = 2000
        mouseClick(item(main, "tab-view-shipped-nav"))
        wait(1200)
        mouseClick(item(main, "paletteButton"))
        wait(1200)
        verify(bar.shown, "2400 ms after the tab tap, 1200 ms after the palette")
        mouseClick(bar, bar.width / 2, bar.height - Units.mm(0.5)) // the bottom margin, under the buttons
        wait(1200)
        verify(bar.shown, "2400 ms after the palette, 1200 ms after a tap between the buttons")
        tryVerify(() => barHidden(main), 5000, "then it hides")
    }

    // A tap on the strip while the bar slides shows it, and presses nothing under the finger.
    function test_tapDuringTheSlideShows() {
        const main = makeMain(1024, 600)
        const bar = item(main, "tabBar")
        const home = item(main, "tab-home")
        const p = home.mapToItem(main.contentItem, home.width / 2, home.height / 2)
        bar.shown = false // the slide starts
        mouseClick(main.contentItem, p.x, p.y)
        verify(bar.shown)
        compare(main.page, "view", "the house tab under the finger was not pressed")
        tryVerify(() => barShown(main), 1500)
    }

    function test_lockShowsTheBarFirst() {
        const main = makeMain(1024, 600)
        const bar = item(main, "tabBar")
        main.hideDelayMs = 200
        hideBarOn(main, "shipped-nav")
        fixture.touchLock.lockNow()
        verify(bar.shown, "locking shows the bar")
        const holdTarget = item(main, "lockHold")
        const button = item(main, "lockButton")
        tryVerify(() => {
            const a = holdTarget.mapToItem(main.contentItem, 0, 0), b = button.mapToItem(main.contentItem, 0, 0)
            return barShown(main) && Math.abs(a.x - b.x) < 1 && Math.abs(a.y - b.y) < 1
        }, 1000, "hold over the shown Lock button")
        wait(400)
        verify(barShown(main), "the bar stays while locked")
    }

    function test_tabBarRecordIndicatorFollowsTheSetting() {
        const main = makeMain(1024, 600)
        const ind = item(main, "recordIndicator")
        verify(!ind.visible)
        fixture.settings.trackRecording = true
        verify(ind.visible)
        const tab = item(main, "tab-home")
        verify(ind.width < Units.mm(4) && ind.height < Units.mm(4))
        const a = ind.mapToItem(main.contentItem, 0, 0), t = tab.mapToItem(main.contentItem, 0, 0)
        verify(a.x >= t.x && a.x + ind.width <= t.x + tab.width && a.y >= t.y && a.y + ind.height <= t.y + tab.height,
               "indicator sits inside the house tab: it adds no height to the tab column")
    }

    // The house tab draws an Icon: Qt Svg loads in the test process (no image format warning).
    function test_houseTabIconLoads() {
        const main = makeMain(1024, 600)
        const icons = H.findAll(item(main, "tab-home"), it => it.sourceSize !== undefined && it.name === "home")
        compare(icons.length, 1)
        tryCompare(icons[0], "status", Image.Ready)
        verify(icons[0].width >= Units.mm(6), "a visible icon")
        waitForRendering(main.contentItem)
    }

    function test_splashShowsTheLogo_data() {
        return [
            { tag: "1024x600", w: 1024, h: 600 },
            { tag: "1280x800", w: 1280, h: 800 }
        ]
    }
    // The logo fills the splash (cropped, never stretched); the info lines sit along the bottom in
    // the space left and right of the emblem (version and packs left, the notice right), white by day
    // and dusk, the night red at night.
    function test_splashShowsTheLogo(data) {
        const splash = createTemporaryObject(splashComp, testCase, { width: data.w, height: data.h, appInfo: fixture.appInfo })
        verify(splash, "splash")
        compare(splash.minimumMs, 5000)
        const logo = H.byName(splash, "splashLogo")
        verify(logo, "splashLogo")
        tryCompare(logo, "status", Image.Ready)
        waitForRendering(splash)
        compare(H.box(logo, splash), { x: 0, y: 0, w: splash.width, h: splash.height })
        compare(logo.fillMode, Image.PreserveAspectCrop)
        compare(logo.sourceSize.width, 1408)
        compare(logo.sourceSize.height, 768)
        const version = H.findAll(splash, it => it.text !== undefined && it.text.startsWith("Plotter "))
        compare(version.length, 1)
        // The emblem spans the middle half of the image; the crop takes the same off each side.
        const drawnW = 1408 * Math.max(splash.width / 1408, splash.height / 768)
        fuzzyCompare(splash.emblemLeft, 0.25 * drawnW - (drawnW - splash.width) / 2, 0.5)
        fuzzyCompare(splash.emblemRight, splash.width - splash.emblemLeft, 0.5)
        verify(splash.emblemLeft > Units.mm(30), "a band left of the emblem: " + splash.emblemLeft)
        const left = [version[0]].concat(["splashCharts", "splashBathy"].map(n => H.byName(splash, n)))
        const notice = H.byName(splash, "splashNotice")
        const lines = left.concat([notice])
        let prevTop = -1
        for (const l of lines) {
            verify(l && l.visible, l ? l.text : "line")
            const b = H.box(l, splash)
            verify(b.y >= 0 && b.y + b.h <= splash.height, l.text + " inside the splash")
            if (l === notice) verify(b.x >= splash.emblemRight && b.x + b.w <= splash.width, "notice right of the emblem: " + JSON.stringify(b))
            else verify(b.x >= 0 && b.x + b.w <= splash.emblemLeft, l.text + " left of the emblem: " + JSON.stringify(b))
            verify(l.paintedWidth <= l.width + 0.5, l.text + " wraps inside its band")
            compare(l.style, Text.Outline, l.text + " outlined, so it reads over the logo")
            verify(b.y >= splash.height * 0.6, l.text + " along the bottom: top " + b.y)
            if (l !== notice) {
                verify(b.y > prevTop, l.text + " below the line before it")
                prevTop = b.y
            }
        }
        for (const p of ["day", "dusk", "night"]) {
            Theme.palette = p
            const want = p === "night" ? Theme.text : "#ffffff"
            verify(Qt.colorEqual(splash.infoColor, want), p + ": " + splash.infoColor)
            for (const l of lines) verify(Qt.colorEqual(l.color, want), p + ": " + l.text)
            compare(logo.opacity, p === "night" ? 0.3 : 1)
        }
    }

    // The chart notice setting: off, the notice line goes from the chart (the Bottom bar and the
    // corner area take its room) and from the boot splash; on again, it is back.
    function test_chartNoticeFollowsTheSetting() {
        const main = makeMain(1024, 600)
        mouseClick(item(main, "tab-view-shipped-nav"))
        fixture.draft.setSlot("Bottom", true, "pos", 5)
        const page = item(main, "chartPage")
        const bar = item(main, "noticeBar")
        const area = item(main, "cornerArea")
        const splash = item(main, "splash")
        waitForRendering(page)
        verify(bar.visible && bar.height > 0)
        verify(splash.noticeShown)
        fixture.settings.showChartNotice = false
        verify(!bar.visible, "the notice bar hides")
        compare(bar.height, 0)
        const bottom = H.byName(page, "slot-Bottom")
        verify(bottom.visible)
        fuzzyCompare(bottom.y + bottom.height, page.height, 0.5, "Bottom on the page's bottom edge")
        fixture.draft.setSlot("Bottom", false, "pos", 5)
        fuzzyCompare(area.y + area.height, page.height - Units.mm(1.5), 0.5, "the corner area down to the bottom margin")
        verify(!splash.noticeShown, "the splash leaves the notice out too")
        fixture.settings.showChartNotice = true
        verify(bar.visible && bar.height > 0)
        verify(splash.noticeShown)
    }

    function test_splashNoticeFollowsNoticeShown() {
        const off = createTemporaryObject(splashComp, testCase, { width: 1024, height: 600, appInfo: fixture.appInfo, noticeShown: false })
        const notice = H.byName(off, "splashNotice")
        compare(notice.text, "") // the pack's own notice is hidden by the setting
        verify(!notice.visible)
        off.noticeShown = true
        verify(notice.text !== "", "the pack has a notice")
        verify(notice.visible)
    }

    // The Fishing view (call on, bar at the bottom, tap mode) shown, with the call and catch stubs.
    function fishMain(w, h) {
        const main = makeMain(w, h, callStub, catchStub)
        mouseClick(item(main, "tab-view-shipped-fish"))
        compare(fixture.draft.id, "shipped-fish")
        verify(fixture.draft.call.on)
        return main
    }
    // The chart page y of `it`'s top and bottom.
    function ys(it, main) {
        const p = it.mapToItem(item(main, "chartPage"), 0, 0)
        return { top: p.y, bottom: p.y + it.height }
    }

    function test_barTapMode_data() { return H.sizes().slice(0, 2) }
    function test_barTapMode(data) {
        const main = fishMain(data.w, data.h)
        const page = item(main, "chartPage")
        const bar = item(main, "dayBar")
        const map = item(main, "mapArea")
        const clock = item(main, "callClockButton")
        verify(!bar.visible, "tap mode: closed")
        compare(page.callBarHeight, 0)
        verify(clock.visible, "the clock button opens it")
        verify(clock.width >= Units.mm(12) - 0.5 && clock.height >= Units.mm(12) - 0.5)
        const clockIcons = H.findAll(clock, it => it.sourceSize !== undefined && it.name !== undefined)
        compare(clockIcons.length, 1, "the clock button is an icon")
        compare(clockIcons[0].name, "clock")
        tryCompare(clockIcons[0], "status", Image.Ready)
        verify(ys(clock, main).bottom <= ys(item(main, "noticeBar"), main).top + 0.5, "clock on the chart side")
        const mapBottom = ys(map, main).bottom
        bar.hideAfterMs = 60000 // long enough to look at it
        mouseClick(clock)
        verify(callStub.barOpen)
        verify(bar.visible)
        const dawnDusk = H.findAll(bar, it => typeof it.text === "string" && it.visible
                                              && /^\d{1,2}:\d{2} (AM|PM)$/.test(it.text))
        verify(dawnDusk.length >= 2, "dawn and dusk labels read like 6:12 AM")
        verify(!clock.visible)
        verify(page.callBarHeight > 0)
        fuzzyCompare(bar.height, Units.mm(22), 0.5)
        fuzzyCompare(ys(bar, main).bottom, page.height, 0.5, "the day bar at the screen edge")
        fuzzyCompare(ys(item(main, "noticeBar"), main).bottom, ys(bar, main).top, 0.5, "the notice above the day bar")
        fuzzyCompare(ys(map, main).bottom, mapBottom - page.callBarHeight, 0.5, "the chart inset grows by the bar")
        H.checkBigButtons(testCase, Units, bar)
        verify(item(main, "dayBarHide").visible, "a Hide button in tap mode")
        bar.hideAfterMs = 50
        tryCompare(callStub, "barOpen", false, 2000, "hidden after hideAfterMs with no touch")
        verify(!bar.visible)
        compare(page.callBarHeight, 0)
        fuzzyCompare(ys(map, main).bottom, mapBottom, 0.5)

        bar.hideAfterMs = 60000
        mouseClick(clock)
        verify(bar.visible)
        mouseClick(item(main, "dayBarHide"))
        verify(!callStub.barOpen, "Hide closes it at once")
        verify(!bar.visible)
    }

    function test_barAlwaysTop() {
        const main = fishMain(1024, 600)
        fixture.draft.setCall("bar", "top")
        fixture.draft.setCall("barMode", "always")
        fixture.draft.setSlot("Top", true, "time", 8)
        const page = item(main, "chartPage")
        const bar = item(main, "dayBar")
        verify(bar.visible, "always mode: shown")
        verify(callStub.barOpen, "an always-on bar keeps the chosen time")
        verify(!item(main, "callClockButton").visible, "no clock button")
        verify(!item(main, "dayBarHide").visible, "no Hide button")
        fuzzyCompare(ys(bar, main).top, 0, 0.5, "the day bar at the top edge")
        fuzzyCompare(page.callBarHeight, Units.mm(22), 0.5)
        const top = H.byName(page, "slot-Top")
        verify(top.visible)
        fuzzyCompare(ys(top, main).top, ys(bar, main).bottom, 0.5, "the Top slot bar under the day bar")
        verify(ys(H.byName(page, "slot-TL"), main).top >= ys(top, main).bottom - 0.5, "TL below both")
        verify(ys(item(main, "mapArea"), main).top >= ys(top, main).bottom - 0.5, "the chart below both")
        bar.hideAfterMs = 50
        wait(200)
        verify(bar.visible, "always mode does not hide")
        verify(callStub.barOpen)
    }

    function test_scrubButtons() {
        const main = fishMain(1024, 600)
        const bar = item(main, "dayBar")
        mouseClick(item(main, "callClockButton"))
        const back = item(main, "scrubBack"), now = item(main, "scrubNow"), fwd = item(main, "scrubForward")
        verify(!fwd.visible, "hidden until a tap on the track")
        bar.scrubHideAfterMs = 60000
        const track = item(main, "dayBarTrack")
        mouseClick(track, track.width / 2, track.height / 2)
        compare(callStub.chooses.length, 1, "a tap on the track picks a time")
        for (const b of [back, now, fwd]) {
            verify(b.visible, b.objectName)
            verify(b.width >= Units.mm(12) - 0.5 && b.height >= Units.mm(12) - 0.5, b.objectName)
            verify(ys(b, main).bottom <= ys(bar, main).top + 0.5, b.objectName + " above a bottom bar")
            verify(ys(b, main).bottom <= ys(item(main, "noticeBar"), main).top + 0.5, b.objectName + " on the chart side")
        }
        verify(back.x < now.x && now.x < fwd.x, "<, now, > in a row")
        const icons = H.findAll(now, it => it.sourceSize !== undefined && it.name !== undefined)
        compare(icons.length, 1, "now is an icon")
        compare(icons[0].name, "history")
        tryCompare(icons[0], "status", Image.Ready)
        mouseClick(fwd)
        compare(callStub.stepsBy, [1])
        mouseClick(back)
        compare(callStub.stepsBy, [1, -1])
        const nows = callStub.backToNows // the view switch went back to now too
        mouseClick(now)
        compare(callStub.backToNows, nows + 1)
        bar.scrubHideAfterMs = 50
        mouseClick(fwd) // a touch restarts the timer at the new length
        tryVerify(() => !fwd.visible, 2000, "they hide after scrubHideAfterMs")
        verify(bar.visible, "the bar stays")
        mouseClick(item(main, "lookingAtButton"))
        compare(callStub.backToNows, nows + 2, "Looking at goes back to now")
    }

    function test_dragMovesTime() {
        const main = fishMain(1280, 800)
        mouseClick(item(main, "callClockButton"))
        const track = item(main, "dayBarTrack")
        const y = track.height / 2
        mousePress(track, track.width * 0.2, y)
        for (let f = 0.3; f <= 0.81; f += 0.1) mouseMove(track, track.width * f, y)
        mouseRelease(track, track.width * 0.8, y)
        const c = callStub.chooses
        verify(c.length >= 5, "choose on the press and every move: " + c.length)
        for (let i = 1; i < c.length; ++i) verify(c[i] >= c[i - 1], "times increase")
        verify(c[c.length - 1] > c[0])
        const d = callStub.day
        verify(c[0] >= d.start && c[c.length - 1] <= d.end, "inside the day window")
        verify(chartStub.follow, "the drag did not pan the map")
    }

    // An empty mark for every step outside the call and none inside it (the stub: steps 4 to 52 of 0 to 64).
    function test_barEmptyMarks() {
        const main = fishMain(1024, 600)
        item(main, "dayBar").hideAfterMs = 60000
        mouseClick(item(main, "callClockButton"))
        const bar = item(main, "dayBar")
        compare(H.findAll(bar, it => it.objectName === "dayBarEmpty" && it.visible).length, 16)
    }

    // The count bars: green by day; at night dimmed, red or hidden by the view's night setting; none
    // with counts off.
    function test_barCountsAndNight() {
        const main = fishMain(1024, 600)
        item(main, "dayBar").hideAfterMs = 60000
        mouseClick(item(main, "callClockButton"))
        const bar = item(main, "dayBar")
        const shown = () => H.findAll(bar, it => it.objectName === "dayBarCount" && it.visible)
        let n = 0
        for (let i = 4; i <= 52; ++i) if (i % 7 > 0) ++n // the stub's in-call steps with a count
        compare(shown().length, n)
        for (const b of shown()) verify(Qt.colorEqual(b.color, "#35d07f") && b.opacity === 1, "day: green")
        Theme.palette = "night"
        for (const b of shown()) verify(Qt.colorEqual(b.color, "#35d07f") && Math.abs(b.opacity - 0.45) < 0.001, "dim")
        fixture.draft.setCall("night", "red")
        compare(shown().length, n)
        for (const b of shown()) verify(Qt.colorEqual(b.color, "#c00000") && b.opacity === 1, "red strength")
        fixture.draft.setCall("night", "hide")
        compare(shown().length, 0, "hidden at night")
        verify(bar.visible, "the bar itself stays")
        Theme.palette = "day"
        compare(shown().length, n, "hide applies at night only")
        fixture.draft.setCall("barCounts", "off")
        compare(shown().length, 0, "counts off")
        compare(H.findAll(bar, it => it.objectName === "dayBarEmpty" && it.visible).length, 16, "empty marks stay")
    }

    // A top bar puts the scrub row under it, on the chart side, and under a top-center chip.
    function test_scrubTop() {
        const main = fishMain(1024, 600)
        fixture.draft.setCall("bar", "top")
        fixture.draft.setCall("barMode", "always")
        fixture.draft.setCall("chip", "stale")
        const bar = item(main, "dayBar")
        bar.scrubHideAfterMs = 60000
        const track = item(main, "dayBarTrack")
        mouseClick(track, track.width / 2, track.height / 2)
        const chip = item(main, "callChip")
        verify(!chip.visible)
        const page = item(main, "chartPage")
        for (const n of ["scrubBack", "scrubNow", "scrubForward"]) {
            const b = item(main, n)
            verify(b.visible, n)
            verify(ys(b, main).top >= ys(bar, main).bottom - 0.5, n + " below a top bar")
            verify(ys(b, main).top >= ys(item(main, "cornerArea"), main).top - 0.5, n + " on the chart side")
        }
        callStub.chip = "Call from 6:12 AM is old"
        callStub.chipAlert = true
        verify(chip.visible)
        for (const n of ["scrubBack", "scrubNow", "scrubForward"]) // the chips column lays out on the next polish
            tryVerify(() => ys(item(main, n), main).top >= ys(chip, main).bottom - 0.5, 1000, n + " below the chip")
    }

    function test_chipShown() {
        const main = fishMain(1024, 600)
        const chip = item(main, "callChip")
        item(main, "dayBar").hideAfterMs = 60000
        const map = item(main, "mapArea")
        mouseClick(map, map.width / 2, map.height / 2)
        verify(chip.visible, "chip always: a fresh chip shows after a touch")
        compare(chip.text, "Call from 6:12 AM, good to 9:30 PM")
        verify(!chip.alert)
        fixture.draft.setCall("chip", "stale")
        verify(!chip.visible, "only when stale: a fresh chip hides")
        callStub.chip = "Call from 6:12 AM is old"
        callStub.chipAlert = true
        verify(chip.visible, "an alert chip shows")
        verify(chip.alert)
        compare(chip.color, Theme.noticeBackground)
        compare(chip.text, "Call from 6:12 AM is old")
        const page = item(main, "chartPage")
        const c = H.box(chip, page), area = H.box(item(main, "cornerArea"), page)
        verify(c.y >= area.y - 0.5 && c.y + c.h <= area.y + area.h, "inside the chart area")
    }

    // Issue #161: with Call chip Always, a fresh chip shows only after a touch on the screen and hides
    // again after the day bar's idle time with no touch; an old call's chip shows with no touch.
    function test_chipAfterTouch() {
        const main = fishMain(1024, 600)
        const chip = item(main, "callChip")
        const bar = item(main, "dayBar")
        compare(fixture.draft.call.chip, "always")
        verify(!chip.visible, "hidden until a touch")
        bar.hideAfterMs = 60000
        const map = item(main, "mapArea")
        mouseClick(map, map.width / 2, map.height / 2)
        verify(chip.visible, "a tap on the chart shows it")
        bar.hideAfterMs = 100
        tryVerify(() => !chip.visible, 2000, "hidden after the bar's idle time")
        bar.hideAfterMs = 300
        mouseDrag(map, map.width / 2, map.height / 2, Units.mm(10), 0)
        verify(chip.visible, "a pan shows it too")
        wait(150)
        mouseDrag(map, map.width / 2, map.height / 2, Units.mm(10), 0)
        wait(200)
        verify(chip.visible, "a touch starts the idle time again")
        tryVerify(() => !chip.visible, 2000)

        // A finger held on the chart (still, then panning) keeps it up past the idle time; the
        // idle time starts when it lifts.
        bar.hideAfterMs = 200
        mousePress(map, map.width / 2, map.height / 2)
        verify(chip.visible, "shown at the press")
        wait(400)
        verify(chip.visible, "still shown while the finger is down")
        mouseMove(map, map.width / 2 + Units.mm(10), map.height / 2)
        wait(400)
        verify(chip.visible, "still shown during a slow pan")
        mouseRelease(map, map.width / 2 + Units.mm(10), map.height / 2)
        wait(100)
        verify(chip.visible, "the idle time starts at the release")
        tryVerify(() => !chip.visible, 2000)

        callStub.chip = "Call from 6:12 AM is old"
        callStub.chipAlert = true
        verify(chip.visible, "an old call shows with no touch")
        bar.hideAfterMs = 50
        wait(200)
        verify(chip.visible, "and stays")
    }

    function test_callOffNothing() {
        const main = fishMain(1024, 600)
        fixture.draft.setCall("on", false)
        callStub.barOpen = true
        const page = item(main, "chartPage")
        verify(!item(main, "dayBar").visible)
        verify(!item(main, "callClockButton").visible)
        verify(!item(main, "callChip").visible)
        compare(page.callBarHeight, 0)
        fixture.draft.setCall("barMode", "always")
        verify(!item(main, "dayBar").visible)
        compare(page.callBarHeight, 0)
    }

    function test_viewSwitchBackToNow() {
        const main = makeMain(1024, 600, callStub)
        mouseClick(item(main, "tab-view-shipped-fish"))
        const n = callStub.backToNows
        verify(n >= 1, "a view switch goes back to now")
        mouseClick(item(main, "tab-view-shipped-big"))
        compare(callStub.backToNows, n + 1)
        mouseClick(item(main, "tab-view-shipped-nav"))
        compare(callStub.backToNows, n + 2)
    }

    // Area sheet and area taps (spec 6.6).
    function areaPoint(main) {
        const map = item(main, "mapArea")
        return Qt.point(map.width / 4, map.height / 2)
    }
    function tapMap(main) {
        const p = areaPoint(main)
        mouseClick(item(main, "mapArea"), p.x, p.y)
    }
    function plainSpy(main) {
        return createTemporaryObject(spyComp, testCase, { target: item(main, "chartPage"), signalName: "plainTap" })
    }

    function test_tapAreaOpensSheet() {
        const main = fishMain(1024, 600)
        const plain = plainSpy(main)
        const sheet = item(main, "areaSheet")
        verify(!sheet.visible)
        callStub.areaHit = "a1"
        tapMap(main)
        verify(sheet.visible)
        compare(sheet.areaId, "a1")
        compare(plain.count, 1, "an area hit also brings back the tab bar (#182)")
        compare(callStub.areaAts.length, 1)
        compare(chartStub.callSelected, ["a1"])
        compare(item(main, "areaTitle").text, "Area a1")
        compare(item(main, "areaSubtitle").text, "Edmonds")
        compare(item(main, "areaWord").text, "Fish")
        compare(item(main, "areaBottom").text, "1.2 kn, rising")
        compare(item(main, "areaDistance").text, "Distance: 0.4 nm")
        compare(H.findAll(item(main, "areaStrip"), it => it.modelData !== undefined).length, 5, "one cell per step")
        verify(item(main, "areaStripTick").visible)
    }

    // #182: a tap on an area opens its sheet and brings back the tab bar, which then hides again
    // on its normal timer.
    function test_tapAreaShowsTabBar() {
        const main = fishMain(1024, 600)
        const bar = item(main, "tabBar")
        main.hideDelayMs = 200
        tryVerify(() => barHidden(main), 1000, "the bar slid off")
        main.hideDelayMs = 2000 // long enough to see it back
        callStub.areaHit = "a1"
        tapMap(main)
        verify(item(main, "areaSheet").visible, "the sheet still opens")
        verify(bar.shown)
        tryVerify(() => barShown(main), 1500, "back after the 150 ms slide")
        main.hideDelayMs = 200
        tryVerify(() => barHidden(main), 1000, "hidden again after the delay")
        verify(item(main, "areaSheet").visible, "the bar hiding leaves the sheet open")
    }

    function test_tapWaterIsPlainTap() {
        const main = fishMain(1024, 600)
        const plain = plainSpy(main)
        callStub.areaHit = ""
        tapMap(main)
        compare(plain.count, 1)
        verify(!item(main, "areaSheet").visible)
        compare(chartStub.callSelected, [])
    }

    function test_aisBeatsArea() {
        const main = fishMain(1024, 600)
        const plain = plainSpy(main)
        callStub.areaHit = "a1"
        chartStub.target = { mmsi: 1 }
        tapMap(main)
        compare(chartStub.selects, 1, "the AIS target is selected")
        verify(!item(main, "areaSheet").visible)
        compare(plain.count, 0)
        compare(callStub.areaAts.length, 0)
    }

    function test_tapOutsideCloses() {
        const main = fishMain(1024, 600)
        const sheet = item(main, "areaSheet")
        callStub.areaHit = "a1"
        tapMap(main)
        verify(sheet.visible)
        callStub.areaHit = ""
        tapMap(main)
        verify(!sheet.visible)
        compare(chartStub.callSelected, ["a1", ""])
    }

    function test_xCloses() {
        const main = fishMain(1024, 600)
        const sheet = item(main, "areaSheet")
        callStub.areaHit = "a1"
        tapMap(main)
        verify(sheet.visible)
        const x = item(main, "areaCloseButton")
        verify(x.width >= Units.mm(12) - 0.5 && x.height >= Units.mm(12) - 0.5)
        mouseClick(x)
        verify(!sheet.visible)
        compare(chartStub.callSelected, ["a1", ""])
    }

    function test_areaSlotTap() {
        const main = fishMain(1024, 600)
        fixture.draft.setSlot("TL", true, "area", 8)
        const page = item(main, "chartPage")
        const slot = item(main, "slot-TL")
        waitForRendering(page)
        const sheet = item(main, "areaSheet")
        callStub.sheetArea = ""
        mouseClick(slot)
        verify(!sheet.visible, "no area for the sheet: nothing opens")
        callStub.sheetArea = "a7"
        mouseClick(slot)
        verify(sheet.visible)
        compare(sheet.areaId, "a7")
        compare(chartStub.callSelected, ["a7"])
        mouseClick(item(main, "areaCloseButton"))
        verify(!sheet.visible)
        const held = createTemporaryObject(spyComp, testCase, { target: page, signalName: "slotHeld" })
        hold(slot, () => held.count > 0)
        compare(held.count, 1, "a hold still goes to the slot editor")
        verify(!sheet.visible, "a hold does not open the sheet")
    }

    function test_sheetWidth1024() {
        const main = fishMain(1024, 600)
        callStub.areaHit = "a1"
        tapMap(main)
        const sheet = item(main, "areaSheet")
        const page = item(main, "chartPage")
        const map = item(main, "mapArea")
        verify(sheet.visible)
        verify(sheet.width <= map.width / 2 + 0.5, "at most half the chart")
        verify(sheet.width <= Units.mm(90) + 0.5)
        const b = H.box(sheet, page), n = H.box(item(main, "noticeBar"), page), m = H.box(map, page)
        verify(b.x + b.w <= main.width - item(main, "tabBar").width + 0.5 || item(main, "tabBar").x >= main.width - 0.5, "left of the tab bar")
        verify(b.y >= m.y - 0.5)
        verify(b.y + b.h <= n.y + 0.5 || item(main, "noticeBar").height === 0, "above the notice")
        const strip = H.box(item(main, "areaStrip"), sheet)
        verify(strip.y + strip.h <= sheet.height, "content inside the sheet")
    }

    function test_hiddenAreasNoTap() {
        const main = fishMain(1024, 600)
        fixture.draft.setCall("areas", "hide")
        const plain = plainSpy(main)
        callStub.areaHit = "a1"
        tapMap(main)
        compare(plain.count, 1, "areas hidden: a plain tap")
        compare(callStub.areaAts.length, 0)
        verify(!item(main, "areaSheet").visible)
        fixture.draft.setSlot("TL", true, "area", 8)
        waitForRendering(item(main, "chartPage"))
        callStub.sheetArea = "a7"
        mouseClick(item(main, "slot-TL"))
        verify(item(main, "areaSheet").visible, "the Area slot still opens it")
        compare(item(main, "areaSheet").areaId, "a7")
    }

    // Areas at night: Hide draws no areas at night, so a tap there is a plain tap.
    function test_nightHiddenAreasNoTap() {
        const main = fishMain(1024, 600)
        fixture.draft.setCall("night", "hide")
        Theme.palette = "night"
        const plain = plainSpy(main)
        callStub.areaHit = "a1"
        tapMap(main)
        compare(plain.count, 1, "night hide: a plain tap")
        compare(callStub.areaAts.length, 0)
        verify(!item(main, "areaSheet").visible)
        Theme.palette = "day"
        tapMap(main)
        verify(item(main, "areaSheet").visible, "by day the areas take taps again")
    }

    // Issue #155: the subtitle wraps clear of the X, as the title does.
    function test_subtitleClearOfX_data() { return H.sizes().slice(0, 2) }
    function test_subtitleClearOfX(data) {
        const main = fishMain(data.w, data.h)
        callStub.sheetPatch = { subtitle: "south flank of the bank by the old ferry dock, east side" }
        callStub.areaHit = "a1"
        tapMap(main)
        const sheet = item(main, "areaSheet")
        verify(sheet.visible)
        waitForRendering(sheet)
        const x = item(main, "areaCloseButton")
        verify(!H.overlaps(item(main, "areaTitle"), x, sheet), "title clear of the X")
        verify(!H.overlaps(item(main, "areaSubtitle"), x, sheet), "subtitle clear of the X")
    }

    // Issue #155: with the day bar open and Top and Bottom slot bars on, long strings do not run out
    // of the sheet: the rows go on pages that the footer's tap buttons step through, and each row is
    // whole on one of them. The title and subtitle stay on every page.
    function test_sheetPagesLongContent_data() { return H.sizes().slice(0, 2) }
    function test_sheetPagesLongContent(data) {
        const main = fishMain(data.w, data.h)
        fixture.draft.setCall("barMode", "always")
        fixture.draft.setSlot("Top", true, "time", 8)
        fixture.draft.setSlot("Bottom", true, "time", 8)
        const longText = "pushing up now, then fading off the flank by the old ferry dock as the ebb builds"
        callStub.sheetPatch = { title: "Edge 48.998N 123.193W", subtitle: "south flank of the bank", bottom: "1.2 kn, rising to 1.8 kn",
                                bait: longText, depth: longText, best: longText, distance: longText }
        callStub.areaHit = "a1"
        tapMap(main)
        const sheet = item(main, "areaSheet")
        verify(sheet.visible)
        waitForRendering(sheet)
        const body = item(main, "areaBody")
        const v = H.box(body, sheet)
        verify(v.y >= 0 && v.y + v.h <= sheet.height + 0.5, "the body inside the sheet")
        for (const n of ["areaTitle", "areaSubtitle"]) {
            const t = H.box(item(main, n), sheet)
            verify(t.y >= 0 && t.y + t.h <= v.y + 0.5, n + " above the body")
        }
        const pages = walkPages(main, sheet)
        if (data.w === 1024) verify(pages > 1, "the case: more than one page at 1024x600")
        const f = H.box(item(main, "areaNext"), sheet)
        verify(f.y + f.h <= sheet.height + 0.5, "the footer inside the sheet")
        // A new area starts on its first page.
        callStub.areaHit = "a2"
        item(main, "chartPage").closeArea()
        tapMap(main)
        compare(item(main, "areaPageLabel").text, "1 of " + pages)
    }
    // Steps the open sheet through its pages from the first: each row whole on a page, none shown
    // cut at a page's foot. Returns the page count.
    function walkPages(main, sheet) {
        while (item(main, "areaPrev").enabled && item(main, "areaPrev").visible) mouseClick(item(main, "areaPrev"))
        waitForRendering(sheet)
        const v = H.box(item(main, "areaBody"), sheet)
        const names = ["areaSwatch", "areaBottom", "areaBait", "areaDepth", "areaBest", "areaDistance", "areaStrip"]
        const seen = {}
        let pages = 0
        for (let i = 0; i < 10; ++i) {
            ++pages
            const shown = H.box(item(main, "areaPage"), sheet)
            for (const n of names) {
                const r = H.box(item(main, n), sheet)
                if (r.y >= v.y - 0.5 && r.y + r.h <= v.y + v.h + 0.5) seen[n] = true
                // No row shows cut in half at the page's foot.
                if (r.y < shown.y + shown.h - 0.5 && shown.y < r.y + r.h - 0.5)
                    verify(r.y >= shown.y - 0.5 && r.y + r.h <= shown.y + shown.h + 0.5, n + " whole or not shown on page " + pages)
            }
            const next = item(main, "areaNext")
            if (!next.visible || !next.enabled) break
            mouseClick(next)
            waitForRendering(sheet)
        }
        compare(Object.keys(seen).sort(), names.slice().sort(), "every row whole on a page")
        return pages
    }

    // Issue #155: the pages follow a refresh that moves the rows but keeps the total height (a long
    // Bait and a short Depth trade places).
    function test_sheetPagesFollowRefresh() {
        const main = fishMain(1024, 600)
        fixture.draft.setCall("barMode", "always")
        fixture.draft.setSlot("Top", true, "time", 8)
        fixture.draft.setSlot("Bottom", true, "time", 8)
        const longText = "pushing up now, then fading off the flank by the old ferry dock as the ebb builds"
        callStub.sheetPatch = { bait: longText, depth: "40 ft" }
        callStub.areaHit = "a1"
        tapMap(main)
        const sheet = item(main, "areaSheet")
        waitForRendering(sheet)
        const height = item(main, "areaPage").children[0].height
        const starts = sheet.pageStarts.join()
        walkPages(main, sheet)
        callStub.sheetPatch = { bait: "Strong", depth: longText }
        callStub.timeChanged()
        waitForRendering(sheet)
        fuzzyCompare(item(main, "areaPage").children[0].height, height, 0.5, "the case: the same total height")
        verify(sheet.pageStarts.join() !== starts, "the pages moved with the rows")
        walkPages(main, sheet)
    }

    // Issue #155: a row taller than the body (its own page) ends in "..." at the body's foot rather
    // than being cut there.
    function test_sheetTallRowElides() {
        const main = fishMain(1024, 600)
        fixture.draft.setCall("barMode", "always")
        fixture.draft.setSlot("Top", true, "time", 8)
        fixture.draft.setSlot("Bottom", true, "time", 8)
        callStub.sheetPatch = { distance: "far off the flank by the old ferry dock as the ebb builds ".repeat(12) }
        callStub.areaHit = "a1"
        tapMap(main)
        const sheet = item(main, "areaSheet")
        waitForRendering(sheet)
        const row = item(main, "areaDistance"), body = item(main, "areaBody")
        verify(row.height <= body.height + 0.5, "the row fits the body: " + row.height + " vs " + body.height)
        verify(row.truncated, "the row ends in an ellipsis")
    }

    // Issue #155: a tap or a hold on the sheet body, here over a covered Area slot, reaches no map
    // or page handler: no plain tap, no AIS pick, no area opened, no slot hold. Mouse and touch.
    function test_sheetBodySwallowsTaps_data() { return H.sizes().slice(0, 2) }
    function test_sheetBodySwallowsTaps(data) {
        const main = fishMain(data.w, data.h)
        const page = item(main, "chartPage")
        fixture.draft.setSlot("BR", true, "area", 8)
        waitForRendering(page)
        callStub.areaHit = "a1"
        tapMap(main)
        const sheet = item(main, "areaSheet")
        verify(sheet.visible)
        waitForRendering(sheet)
        const slot = item(main, "slot-BR")
        verify(H.overlaps(slot, sheet, page), "the case: the sheet over the Area slot")
        const plain = plainSpy(main)
        const held = createTemporaryObject(spyComp, testCase, { target: page, signalName: "slotHeld" })
        callStub.areaHit = "a2"
        callStub.sheetArea = "a7"
        chartStub.target = { mmsi: 1 }
        const ats = callStub.areaAts.length, selects = chartStub.selects
        // A point on the slot and inside the sheet, on none of the sheet's buttons; and one mid-body.
        const s = H.box(slot, page), b = H.box(sheet, page)
        const points = [sheet.mapFromItem(page, Math.max(s.x, b.x) + Units.mm(2), s.y + s.h / 2),
                        Qt.point(Units.mm(4), sheet.height / 2)]
        const onSlot = sheet.mapToItem(slot, points[0].x, points[0].y)
        verify(onSlot.x >= 0 && onSlot.x < slot.width && onSlot.y >= 0 && onSlot.y < slot.height, "the first point is on slot-BR")
        const buttons = H.findAll(sheet, it => it.isBigButton === true && it.visible)
        for (const p of points) {
            for (const bt of buttons) {
                const q = H.box(bt, sheet)
                verify(!(p.x >= q.x && p.x < q.x + q.w && p.y >= q.y && p.y < q.y + q.h), "the point is on no button")
            }
            mouseClick(sheet, p.x, p.y)
            touchEvent(main).press(0, sheet, p.x, p.y).commit()
            touchEvent(main).release(0, sheet, p.x, p.y).commit()
            mousePress(sheet, p.x, p.y)
            wait(1000)
            mouseRelease(sheet, p.x, p.y)
            touchEvent(main).press(0, sheet, p.x, p.y).commit()
            wait(1000)
            touchEvent(main).release(0, sheet, p.x, p.y).commit()
        }
        compare(plain.count, 0, "no plain tap")
        compare(held.count, 0, "no slot hold")
        compare(callStub.areaAts.length, ats, "no area lookup")
        compare(chartStub.selects, selects, "no AIS pick")
        verify(sheet.visible)
        compare(sheet.areaId, "a1", "no other area opened")
        compare(chartStub.callSelected, ["a1"])
        // The control: the same touch tap on water outside the sheet reaches the map.
        callStub.areaHit = ""
        chartStub.target = undefined
        const w = areaPoint(main), map = item(main, "mapArea")
        touchEvent(main).press(0, map, w.x, w.y).commit()
        touchEvent(main).release(0, map, w.x, w.y).commit()
        compare(plain.count, 1, "a touch tap on water is a plain tap")
        verify(!sheet.visible, "and closes the sheet")
    }

    // Issue #155: Areas: Hide closes an open sheet, as the areas leave the chart.
    function test_hideAreasClosesSheet() {
        const main = fishMain(1024, 600)
        callStub.areaHit = "a1"
        tapMap(main)
        const sheet = item(main, "areaSheet")
        verify(sheet.visible)
        fixture.draft.setCall("areas", "hide")
        verify(!sheet.visible)
        compare(chartStub.callSelected, ["a1", ""])
        // Areas at night: Hide, and night falls.
        fixture.draft.setCall("areas", "show")
        fixture.draft.setCall("night", "hide")
        tapMap(main)
        verify(sheet.visible)
        Theme.palette = "night"
        verify(!sheet.visible, "night hides the areas and closes the sheet")
        compare(chartStub.callSelected, ["a1", "", "a1", ""])
    }

    // Issue #155: the open sheet reads the call again on changed (a new call) and timeChanged (the
    // chosen time or own ship moved), and not otherwise.
    function test_sheetRefreshes() {
        const main = fishMain(1024, 600)
        callStub.areaHit = "a1"
        tapMap(main)
        compare(item(main, "areaWord").text, "Fish")
        callStub.sheetPatch = { word: "Fair" }
        compare(item(main, "areaWord").text, "Fish", "the sheet reads on the signals only")
        callStub.changed()
        compare(item(main, "areaWord").text, "Fair")
        callStub.sheetPatch = { word: "Slow", distance: "1.1 nm" }
        callStub.timeChanged()
        compare(item(main, "areaWord").text, "Slow")
        compare(item(main, "areaDistance").text, "Distance: 1.1 nm")
    }

    // Spec 6.6: turning the call Off closes a tap-mode bar, so the fields go back to now.
    function test_callOffClosesBar() {
        const main = fishMain(1024, 600)
        item(main, "dayBar").hideAfterMs = 60000
        mouseClick(item(main, "callClockButton"))
        verify(callStub.barOpen)
        fixture.draft.setCall("on", false)
        verify(!callStub.barOpen, "Off closes the bar and returns the chosen time to now")
    }

    // Issue #154: a tap-mode bar left open does not show open on the next view, nor after an
    // always-mode view: every view switch closes it (an always-mode view keeps it open).
    function test_viewSwitchClosesTapBar() {
        const main = makeMain(1024, 600, callStub)
        mouseClick(item(main, "tab-view-shipped-nav"))
        fixture.draft.setCall("on", true)
        fixture.views.saveJson(fixture.draft.toJson())
        mouseClick(item(main, "tab-view-shipped-fish"))
        const bar = item(main, "dayBar")
        bar.hideAfterMs = 60000
        mouseClick(item(main, "callClockButton"))
        verify(callStub.barOpen)
        mouseClick(item(main, "tab-view-shipped-nav"))
        verify(fixture.draft.call.on, "nav has the call on too")
        verify(!callStub.barOpen, "the tap bar does not follow to the next view")
        verify(!bar.visible)
        verify(item(main, "callClockButton").visible)

        fixture.draft.setCall("barMode", "always")
        fixture.views.saveJson(fixture.draft.toJson())
        verify(callStub.barOpen, "always mode keeps it open")
        mouseClick(item(main, "tab-view-shipped-fish"))
        mouseClick(item(main, "callClockButton"))
        verify(callStub.barOpen)
        mouseClick(item(main, "tab-view-shipped-nav"))
        verify(callStub.barOpen && bar.visible, "an always-mode view shows the bar")
        mouseClick(item(main, "tab-view-shipped-fish"))
        verify(!callStub.barOpen, "back on a tap view the bar is closed, not the stored true")
        verify(!bar.visible)
    }

    // Issue #154: tap bar open, then Always, then the call Off: the bar closes, so the call slots
    // follow now.
    function test_alwaysThenOffClosesBar() {
        const main = fishMain(1024, 600)
        item(main, "dayBar").hideAfterMs = 60000
        mouseClick(item(main, "callClockButton"))
        verify(callStub.barOpen)
        fixture.draft.setCall("barMode", "always")
        verify(callStub.barOpen)
        fixture.draft.setCall("on", false)
        verify(!callStub.barOpen, "Off closes it")
        fixture.draft.setCall("on", true)
        verify(callStub.barOpen, "Always again opens it")
        fixture.draft.setCall("barMode", "tap")
        verify(!callStub.barOpen, "leaving Always closes it")
    }

    // Issue #154: a drag on the track keeps a tap-mode bar up, as a press does.
    function test_dragKeepsBarUp() {
        const main = fishMain(1024, 600)
        const bar = item(main, "dayBar")
        mouseClick(item(main, "callClockButton"))
        verify(callStub.barOpen)
        bar.hideAfterMs = 400
        bar.scrubHideAfterMs = 400
        const track = item(main, "dayBarTrack")
        const y = track.height / 2
        mousePress(track, track.width * 0.1, y)
        for (let i = 1; i <= 8; ++i) {
            wait(100)
            mouseMove(track, track.width * (0.1 + i * 0.05), y)
            verify(callStub.barOpen, "still open after " + (i * 100) + " ms of dragging")
            verify(item(main, "scrubNow").visible, "the scrub row too")
        }
        mouseRelease(track, track.width * 0.5, y)
        verify(callStub.barOpen)
        tryCompare(callStub, "barOpen", false, 3000, "hides after the delay once the finger is up")
    }

    // Issue #154: the editor (or a hold's slot sheet) closes a tap-mode bar, so its track takes no
    // touches while editing.
    function test_editorClosesTapBar() {
        const main = fishMain(1024, 600)
        const bar = item(main, "dayBar")
        bar.hideAfterMs = 60000
        mouseClick(item(main, "callClockButton"))
        verify(callStub.barOpen)
        main.editView("shipped-fish", false)
        verify(main.editing)
        verify(!callStub.barOpen, "the editor closes the tap bar")
        verify(!bar.visible)
        mouseClick(item(main, "editorCancel"))
        verify(!main.editing)

        fixture.draft.setSlot("TL", true, "sog", 8)
        waitForRendering(item(main, "chartPage"))
        mouseClick(item(main, "callClockButton"))
        verify(callStub.barOpen)
        hold(item(main, "slot-TL"), () => item(main, "chartPage").selectedSlot !== "")
        verify(!callStub.barOpen, "a hold's slot sheet closes it too")
    }

    // Issue #154: the scrub row is centered on Recenter (the shown corner area), also with a Left
    // or Right slot bar on.
    function test_scrubCenteredOnRecenter_data() { return H.sizes().slice(0, 2) }
    function test_scrubCenteredOnRecenter(data) {
        const main = fishMain(data.w, data.h)
        fixture.draft.setSlot("Left", true, "sog", 8)
        chartStub.follow = false
        const page = item(main, "chartPage")
        waitForRendering(page)
        const bar = item(main, "dayBar")
        bar.hideAfterMs = 60000
        bar.scrubHideAfterMs = 60000
        mouseClick(item(main, "callClockButton"))
        const track = item(main, "dayBarTrack")
        mouseClick(track, track.width / 2, track.height / 2)
        const now = H.box(item(main, "scrubNow"), page), rec = H.box(item(main, "recenterButton"), page)
        fuzzyCompare(now.x + now.w / 2, rec.x + rec.w / 2, 0.5, "scrub row centered on Recenter")
    }

    // Issue #154: the scrub row draws over the area and AIS sheets and takes the touch there.
    function test_scrubOverSheets() {
        const main = fishMain(1024, 600)
        const page = item(main, "chartPage")
        chartStub.follow = false
        const bar = item(main, "dayBar")
        bar.hideAfterMs = 60000
        bar.scrubHideAfterMs = 60000
        mouseClick(item(main, "callClockButton"))
        callStub.areaHit = "a1"
        tapMap(main)
        const sheet = item(main, "areaSheet")
        verify(sheet.visible)
        chartStub.aisSelection = { mmsi: "367000001", name: "SEA QUEEN", cls: "A", sog: "10.0", cog: "090",
                                   range: "1.0", bearing: "307", posAge: "12 s" }
        const ais = item(main, "aisSheet")
        verify(ais.visible)
        const track = item(main, "dayBarTrack")
        mouseClick(track, track.width / 2, track.height / 2)
        const fwd = item(main, "scrubForward"), back = item(main, "scrubBack")
        verify(H.overlaps(fwd, sheet, page) || H.overlaps(fwd, ais, page), "the case: a sheet over >")
        verify(H.overlaps(back, ais, page), "the case: the AIS sheet over <")
        mouseClick(fwd)
        mouseClick(back)
        compare(callStub.stepsBy, [1, -1], "the scrub buttons take the touch")
        legendSheetCovers(main)
    }
    // The legend sheet still covers the day bar.
    function legendSheetCovers(main) {
        item(main, "chartPage").openLegend()
        const n = callStub.chooses.length
        const track = item(main, "dayBarTrack")
        mouseClick(track, track.width / 2, track.height / 2)
        compare(callStub.chooses.length, n, "the legend sheet takes the touch")
    }

    // Issue #154: the clock button stays clear of a wide bottom-left Area slot.
    function test_clockClearOfWideBottomSlot_data() { return H.sizes().slice(0, 2) }
    function test_clockClearOfWideBottomSlot(data) {
        const main = fishMain(data.w, data.h)
        const page = item(main, "chartPage")
        fixture.draft.setSlot("BL", true, "area", 8)
        const bl = item(main, "slot-BL")
        bl.formatted = "Open water"
        bl.unit = "Nearest: west flank, 0.3 nm"
        for (const follow of [true, false]) {
            chartStub.follow = follow
            waitForRendering(page)
            const clock = item(main, "callClockButton")
            verify(clock.visible)
            const tag = follow ? "following: " : "Recenter shown: "
            verify(!H.overlaps(clock, bl, page), tag + JSON.stringify(H.box(clock, page)) + " vs " + JSON.stringify(H.box(bl, page)))
            if (!follow) verify(!H.overlaps(clock, item(main, "recenterButton"), page), tag + "clear of Recenter")
            const c = H.box(clock, page), a = H.box(item(main, "cornerArea"), page)
            verify(c.y >= a.y - 0.5 && c.y + c.h <= a.y + a.h + 0.5, tag + "inside the corner area")
        }
        // A tall bottom slot (a large two-line position) does not lift it out of the corner area or
        // onto the top corner, the chip or the zoom buttons.
        fixture.draft.setSlot("BL", true, "pos", 25)
        fixture.draft.setSlot("TL", true, "depth", 25)
        chartStub.follow = true
        waitForRendering(page)
        const tall = item(main, "slot-BL")
        tall.height = item(main, "cornerArea").height * 0.95 // taller than any clamp gives, the worst case
        waitForRendering(page)
        const clock = item(main, "callClockButton")
        verify(clock.visible)
        const c = H.box(clock, page), a = H.box(item(main, "cornerArea"), page)
        verify(c.y >= a.y - 0.5 && c.y + c.h <= a.y + a.h + 0.5, "tall slot: inside the corner area: " + JSON.stringify(c))
        for (const n of ["slot-TL", "callChip", "zoomInButton", "zoomOutButton"])
            verify(!H.overlaps(clock, item(main, n), page), "tall slot: clear of " + n + ": " + JSON.stringify(c)
                   + " vs " + JSON.stringify(H.box(item(main, n), page)))
    }

    // Issue #154: Recenter rises above a bottom corner slot that reaches under it (floored below the
    // top corners and the chips); with no slot or a short one it stays at the corner area's bottom.
    // The clock button stays left of it and clear.
    function test_recenterLift_data() { return H.sizes().slice(0, 2) }
    function test_recenterLift(data) {
        const main = fishMain(data.w, data.h)
        const page = item(main, "chartPage")
        const margin = Units.mm(1.5)
        chartStub.follow = false
        waitForRendering(page)
        const rec = item(main, "recenterButton"), clock = item(main, "callClockButton")
        const area = () => H.box(item(main, "cornerArea"), page)
        const r = () => H.box(rec, page)
        const unchanged = tag => {
            fuzzyCompare(r().y + r().h, area().y + area().h, 0.5, tag + ": Recenter at the corner area's bottom")
        }
        const clockClear = tag => {
            verify(clock.visible, tag + ": clock")
            const c = H.box(clock, page)
            verify(c.x + c.w <= r().x - margin + 0.5, tag + ": clock left of Recenter")
            verify(!H.overlaps(clock, rec, page), tag + ": clock clear of Recenter")
        }
        unchanged("no slot")
        clockClear("no slot")

        fixture.draft.setSlot("BL", true, "sog", 8)
        waitForRendering(page)
        verify(!H.overlaps(rec, item(main, "slot-BL"), page))
        unchanged("short BL")

        const wide = id => {
            fixture.draft.setSlot(id, true, "area", 8)
            const s = item(main, "slot-" + id)
            s.formatted = "Open water"
            s.unit = "Nearest: southeast flank (2), 10.3 nm"
            waitForRendering(page)
            return s
        }
        const bl = wide("BL")
        verify(H.box(bl, page).x + bl.width > r().x, "the case: BL reaches under Recenter")
        verify(!H.overlaps(rec, bl, page), "wide BL: clear " + JSON.stringify(r()) + " vs " + JSON.stringify(H.box(bl, page)))
        fuzzyCompare(r().y + r().h, H.box(bl, page).y - margin, 0.5, "wide BL: just above it")
        clockClear("wide BL")
        // The scrub row and the AIS free area follow the lifted Recenter.
        const bar = item(main, "dayBar")
        bar.hideAfterMs = 60000
        bar.scrubHideAfterMs = 60000
        mouseClick(clock)
        verify(bar.visible)
        verify(!H.overlaps(rec, bl, page), "bar open: still clear of BL")
        const track = item(main, "dayBarTrack")
        mouseClick(track, track.width / 2, track.height / 2)
        const now = item(main, "scrubNow")
        verify(now.visible)
        const row = now.parent // the scrub row: its buttons may be shorter than the row
        fuzzyCompare(H.box(row, page).y + row.height, r().y - margin, 0.5, "the scrub row just above the lifted Recenter")
        verify(page.aisFreeRect.y + page.aisFreeRect.height <= r().y - margin + 0.5, "the AIS free area above it")
        mouseClick(item(main, "dayBarHide"))
        verify(!bar.visible)

        fixture.draft.setSlot("BL", false, "area", 8)
        const br = wide("BR")
        verify(H.box(br, page).x < r().x + r().w, "the case: BR reaches under Recenter")
        verify(!H.overlaps(rec, br, page), "wide BR: clear " + JSON.stringify(r()) + " vs " + JSON.stringify(H.box(br, page)))
        fuzzyCompare(r().y + r().h, H.box(br, page).y - margin, 0.5, "wide BR: just above it")
        clockClear("wide BR")

        // Too tall to clear: floored inside the corner area, below the top corner, the chip and clear
        // of the zoom buttons.
        fixture.draft.setSlot("BR", false, "area", 8)
        const tall = wide("BL")
        fixture.draft.setSlot("TL", true, "depth", 25)
        waitForRendering(page)
        tall.height = area().h * 0.95
        waitForRendering(page)
        const t = r(), a = area()
        verify(t.y >= a.y - 0.5 && t.y + t.h <= a.y + a.h + 0.5, "tall: inside the corner area " + JSON.stringify(t))
        page.wakeChip() // as a touch does
        verify(item(main, "callChip").visible, "the chip shows, so its floor counts")
        for (const n of ["slot-TL", "callChip", "zoomInButton", "zoomOutButton"])
            verify(!H.overlaps(rec, item(main, n), page), "tall: clear of " + n)
        clockClear("tall")
    }

    // Issue #154: "Tomorrow" sits in the label row, clear of the shading, the bars and the other labels.
    function test_tomorrowLabelClear_data() { return H.sizes().slice(0, 2) }
    function test_tomorrowLabelClear(data) {
        const d = callStub.day
        d.tomorrow = true
        callStub.day = d
        const main = fishMain(data.w, data.h)
        const bar = item(main, "dayBar")
        bar.hideAfterMs = 60000
        mouseClick(item(main, "callClockButton"))
        const track = item(main, "dayBarTrack")
        waitForRendering(track)
        const labels = H.findAll(track, it => typeof it.text === "string" && it.visible && it.text !== "")
        const tomorrow = labels.filter(l => l.text === "Tomorrow")
        compare(tomorrow.length, 1)
        const t = H.box(tomorrow[0], track)
        verify(t.y >= track.height - track.labelsHeight - 0.5, "under the bars and shading: " + JSON.stringify(t))
        verify(t.x >= -0.5 && t.y + t.h <= track.height + Units.mm(1) + 0.5, "inside the bar")
        for (const l of labels) {
            if (l === tomorrow[0]) continue
            verify(!H.overlaps(tomorrow[0], l, track), "clear of " + l.text)
        }
    }

    // Issue #154: the chip fits with day words on both times, clear of the zoom buttons.
    function test_chipTomorrowFits_data() { return H.sizes().slice(0, 2) }
    function test_chipTomorrowFits(data) {
        callStub.chip = "Call from yesterday 12:59 PM, good to tomorrow 12:59 PM"
        const main = fishMain(data.w, data.h)
        const page = item(main, "chartPage")
        const chip = item(main, "callChip")
        page.wakeChip() // as a touch does
        verify(chip.visible)
        waitForRendering(page)
        const c = H.box(chip, page), a = H.box(item(main, "cornerArea"), page)
        verify(c.x >= a.x - 0.5 && c.x + c.w <= a.x + a.w + 0.5, "inside the chart area: " + JSON.stringify(c))
        for (const n of ["zoomInButton", "zoomOutButton"]) verify(!H.overlaps(chip, item(main, n), page), "clear of " + n)
    }

    // Catch log (spec 6.4): the fish button, the toast, the catch sheet and pin taps.
    // The fish button, laid out (its column places it on the next polish, under Legend till then).
    function fishButton(main) {
        const b = item(main, "catchButton")
        waitForRendering(item(main, "chartPage"))
        return b
    }
    // The catch sheet open for c1 from a tap on the fish button.
    function logOne(main) {
        mouseClick(fishButton(main))
        const sheet = item(main, "catchSheet")
        verify(sheet.visible)
        waitForRendering(sheet)
        return sheet
    }
    // `it` whole on the catch sheet's shown page.
    function onShownPage(main, sheet, it) {
        const shown = H.box(item(main, "catchPage"), sheet), r = H.box(it, sheet)
        return it.visible && r.y >= shown.y - 0.5 && r.y + r.h <= shown.y + shown.h + 0.5
    }
    // Steps the catch sheet to the page that shows `name`, from the first, and clicks it.
    function catchTap(main, name) {
        const sheet = item(main, "catchSheet")
        while (item(main, "catchPrev").visible && item(main, "catchPrev").enabled) mouseClick(item(main, "catchPrev"))
        const it = item(main, name)
        for (let i = 0; i < 10 && !onShownPage(main, sheet, it); ++i) {
            verify(item(main, "catchNext").visible && item(main, "catchNext").enabled, name + " on no page")
            mouseClick(item(main, "catchNext"))
            waitForRendering(sheet)
        }
        verify(onShownPage(main, sheet, it), name + " shown")
        mouseClick(it)
    }

    function test_fishButtonPlacement_data() { return H.sizes().slice(0, 2) }
    function test_fishButtonPlacement(data) {
        chartStub.follow = false
        const main = fishMain(data.w, data.h)
        const page = item(main, "chartPage")
        page.wakeChip() // as a touch does
        waitForRendering(page)
        const b = fishButton(main)
        verify(b.visible)
        verify(b.enabled)
        verify(b.width >= Units.mm(12) - 0.5 && b.height >= Units.mm(12) - 0.5, "12 mm: " + b.width + "x" + b.height)
        compare(H.findAll(b, it => it.name === "fish").length, 1, "the fish icon")
        const c = H.box(b, page), a = H.box(item(main, "cornerArea"), page)
        verify(c.x >= a.x - 0.5 && c.y >= a.y - 0.5 && c.x + c.w <= a.x + a.w + 0.5 && c.y + c.h <= a.y + a.h + 0.5,
               "inside the corner area: " + JSON.stringify(c))
        const others = H.findAll(page, it => it.objectName.startsWith("slot-") && it.visible)
        verify(others.length > 0, "the view has slots")
        for (const n of ["zoomInButton", "zoomOutButton", "legendButton", "recenterButton", "callClockButton",
                         "callChip", "noPositionChip", "noFishChip"]) {
            const it = item(main, n)
            if (it.visible) others.push(it)
        }
        verify(others.some(it => it.objectName === "legendButton"), "Legend shows")
        verify(others.some(it => it.objectName === "recenterButton"), "Recenter shows")
        verify(others.some(it => it.objectName === "callChip"), "the chip shows")
        for (const o of others)
            verify(!H.overlaps(b, o, page), JSON.stringify(c) + " overlaps " + o.objectName + " " + JSON.stringify(H.box(o, page)))
    }

    // Legend shows only with the tab bar; the fish button stays put when it comes and goes.
    function test_fishButtonStaysPut_data() { return H.sizes().slice(0, 2) }
    function test_fishButtonStaysPut(data) {
        const main = fishMain(data.w, data.h)
        const page = item(main, "chartPage")
        const b = fishButton(main), legend = item(main, "legendButton")
        verify(legend.visible)
        const shown = H.box(b, page)
        main.hideDelayMs = 200
        hideBarOn(main, "shipped-fish")
        verify(!legend.visible, "Legend hides with the bar")
        waitForRendering(page)
        const hidden = H.box(b, page)
        verify(b.visible)
        compare(hidden.x, shown.x)
        compare(hidden.y, shown.y, "the fish button does not move")
    }

    function test_fishButtonHidden() {
        const main = fishMain(1024, 600)
        const b = fishButton(main)
        verify(b.visible)
        fixture.draft.setCall("catches", "hide")
        verify(!b.visible, "Catches: Hide")
        fixture.draft.setCall("catches", "show")
        verify(b.visible)
        fixture.draft.setCall("on", false)
        verify(!b.visible, "the call off")
        fixture.draft.setCall("on", true)
        verify(b.visible)
        main.hideDelayMs = 200
        hideBarOn(main, "shipped-fish")
        verify(b.visible, "one tap at the helm with the tab bar hidden")
        main.hideDelayMs = 0
        main.editView("shipped-fish", false)
        verify(main.editing)
        verify(!b.visible, "the editor open")
    }

    function test_fishButtonNoPosition() {
        chartStub.noPosition = true
        const main = fishMain(1024, 600)
        const b = fishButton(main)
        verify(b.visible)
        verify(!b.enabled)
        const label = item(main, "catchNoPosition")
        verify(label.visible)
        compare(label.text, "No position")
        const l = H.box(label, b)
        verify(l.x >= -0.5 && l.y >= -0.5 && l.x + l.w <= b.width + 0.5 && l.y + l.h <= b.height + 0.5, "inside the button")
        // The grayed button swallows the tap: nothing reaches the chart under it.
        const plain = plainSpy(main)
        callStub.areaHit = "a1"
        chartStub.catchHit = "c7"
        catchStub.add("c7")
        mouseClick(b)
        compare(catchStub.logs, 0)
        verify(!item(main, "catchSheet").visible)
        verify(!item(main, "areaSheet").visible, "no area sheet under the button")
        compare(plain.count, 0, "no plain tap")
        compare(chartStub.selects, 0, "no AIS pick")
        chartStub.noPosition = false
        verify(b.enabled)
        verify(!label.visible)
    }

    function test_fishTapLogsAndOpens() {
        const main = fishMain(1024, 600)
        const sheet = logOne(main)
        compare(catchStub.logs, 1)
        const toast = item(main, "catchToast")
        verify(toast.visible)
        compare(toast.text, "Catch logged 2:20 PM")
        verify(!toast.alert)
        compare(sheet.catchId, "c1")
        compare(item(main, "catchTitle").text, "Catch at 2:20 PM")
        compare(item(main, "catchArea").text, "Jeff Head, east flank: Fish now")
        verify(item(main, "catchPosition").text !== "")
        item(main, "chartPage").catchToastMs = 50
        tryCompare(toast, "visible", false, 1000, "the toast hides")
        verify(sheet.visible, "the sheet stays")
    }

    function test_fishTapFailure() {
        catchStub.nextId = ""
        const main = fishMain(1024, 600)
        mouseClick(fishButton(main))
        compare(catchStub.logs, 1)
        const toast = item(main, "catchToast")
        verify(toast.visible)
        compare(toast.text, "Catch not logged")
        verify(toast.alert, "the alert look")
        verify(!item(main, "catchSheet").visible)
    }

    // A species can be changed but not cleared (spec 6.4): the chosen one does nothing on a second tap.
    function test_speciesToggles() {
        const main = fishMain(1024, 600)
        logOne(main)
        catchTap(main, "catchSpecies-Coho")
        compare(catchStub.edits, [["species", "c1", "Coho"]])
        verify(item(main, "catchSpecies-Coho").highlighted)
        verify(!item(main, "catchSpecies-Chinook").highlighted)
        catchTap(main, "catchSpecies-Coho")
        compare(catchStub.edits, [["species", "c1", "Coho"]], "no second edit: a species is never cleared")
        verify(item(main, "catchSpecies-Coho").highlighted)
        catchTap(main, "catchSpecies-Chinook")
        compare(catchStub.edits[1], ["species", "c1", "Chinook"], "changed")
        verify(item(main, "catchSpecies-Chinook").highlighted)
        verify(!item(main, "catchSpecies-Coho").highlighted)
    }

    function test_outcomeToggles() {
        const main = fishMain(1024, 600)
        logOne(main)
        for (const v of ["retained", "released"]) {
            catchStub.edits = []
            const n = "catchOutcome-" + v
            catchTap(main, n)
            compare(catchStub.edits, [["outcome", "c1", v]])
            verify(item(main, n).highlighted)
            catchTap(main, n)
            compare(catchStub.edits, [["outcome", "c1", v], ["outcome", "c1", ""]], "a second tap clears it")
            verify(!item(main, n).highlighted)
        }
        compare(item(main, "catchOutcome-retained").text, "Retained")
        compare(item(main, "catchOutcome-released").text, "Released")
    }

    function test_deleteConfirms() {
        const main = fishMain(1024, 600)
        const sheet = logOne(main)
        const question = item(main, "catchDeleteQuestion")
        verify(!question.visible)
        catchTap(main, "catchDelete")
        verify(question.visible)
        compare(question.text, "Delete this catch?")
        compare(item(main, "catchDeleteYes").text, "Delete")
        compare(item(main, "catchDeleteNo").text, "Cancel")
        catchTap(main, "catchDeleteNo")
        compare(catchStub.removed, [])
        verify(!question.visible)
        verify(sheet.visible)
        catchTap(main, "catchDelete")
        catchTap(main, "catchDeleteYes")
        compare(catchStub.removed, ["c1"])
        verify(!sheet.visible)
        compare(item(main, "chartPage").sheetCatch, "")
    }

    // Every button on the catch sheet shows its whole label (CapnButts showed "Dele..." and "Canc...").
    // Plus CapnButts as it runs: Wayland at scale 1.333 gives a 1440x960 window, panel set to 13.3".
    function test_catchButtonsNotElided_data() {
        return H.sizes().concat([{ tag: "1440x960 13.3in", w: 1440, h: 960, diagIn: 13.3 }])
    }
    function test_catchButtonsNotElided(data) {
        fixture.settings.panelDiagonalIn = data.diagIn
        // No clicks: on a real Wayland window a synthesized click can miss, so the sheet opens
        // the --sheet catch way and the confirm row is set directly.
        fixture.views.currentId = "shipped-fish"
        catchStub.add("c3")
        catchStub.newest = "c3"
        const main = makeMain(data.w, data.h, callStub, catchStub, { sheet: "catch" })
        const sheet = item(main, "catchSheet")
        tryVerify(() => sheet.visible)
        sheet.confirming = true
        waitForRendering(sheet)
        const buttons = H.findAll(sheet, it => it.isBigButton === true && it.visible && it.text !== "")
        const names = buttons.map(b => b.objectName)
        verify(names.includes("catchDeleteYes") && names.includes("catchDeleteNo"), "the case: the confirm row is shown")
        verify(names.includes("catchOutcome-released"), "the case: the outcome buttons are shown")
        for (const b of buttons)
            verify(!b.contentItem.truncated, b.objectName + " \"" + b.text + "\" elided at width " + b.width
                   + " (needs " + b.implicitWidth + ")")
    }

    // --sheet catch (dev aid): the newest catch's sheet opens once the Fishing view loads.
    function test_sheetCatchOpensNewest() {
        fixture.views.currentId = "shipped-fish"
        catchStub.add("c3")
        catchStub.newest = "c3"
        const main = makeMain(1024, 600, callStub, catchStub, { sheet: "catch" })
        const sheet = item(main, "catchSheet")
        tryVerify(() => sheet.visible)
        compare(sheet.catchId, "c3")
    }
    function test_sheetCatchWithNoCatchOpensNothing() {
        fixture.views.currentId = "shipped-fish"
        const main = makeMain(1024, 600, callStub, catchStub, { sheet: "catch" })
        wait(200)
        verify(!item(main, "catchSheet").visible)
    }

    function test_doneKeepsCatch() {
        const main = fishMain(1024, 600)
        const sheet = logOne(main)
        mouseClick(item(main, "catchDone"))
        verify(!sheet.visible)
        compare(catchStub.removed, [])
        compare(catchStub.edits, [])
    }

    // The sync hold (sync timing spec 6.2): the catch sheet open on the visible chart page.
    function test_sheetHoldFollowsSheet() {
        const main = fishMain(1024, 600)
        logOne(main)
        compare(catchStub.sheetOpen, true)
        mouseClick(item(main, "catchDone"))
        compare(catchStub.sheetOpen, false)
    }

    function test_sheetHoldChartTapReleases() {
        const main = fishMain(1024, 600)
        logOne(main)
        compare(catchStub.sheetOpen, true)
        tapMap(main)
        compare(catchStub.sheetOpen, false)
    }

    function test_sheetHoldPageChangeReleases() {
        const main = fishMain(1024, 600)
        logOne(main)
        compare(catchStub.sheetOpen, true)
        main.page = "settings"
        compare(catchStub.sheetOpen, false)
        main.page = "view"
        compare(catchStub.sheetOpen, true)
    }

    function test_sheetHoldNoPosition() {
        catchStub.nextId = ""
        const main = fishMain(1024, 600)
        mouseClick(fishButton(main))
        compare(catchStub.sheetOpen, false)
    }

    // logCatch with the chart page hidden: the sheet is not on screen, so the settle call must
    // drop the hold the stub (like C++) turned on.
    function test_sheetHoldSettlesWhenNoSheetShows() {
        const main = fishMain(1024, 600)
        main.page = "settings"
        item(main, "chartPage").logCatch()
        compare(catchStub.sheetOpen, false)
    }

    function test_sheetHoldPinSwitchKeeps() {
        const main = fishMain(1024, 600)
        logOne(main)
        catchStub.add("c7")
        chartStub.catchHit = "c7"
        catchStub.holds = []
        tapMap(main)
        compare(item(main, "catchSheet").catchId, "c7")
        compare(catchStub.holds.indexOf(false), -1, "no release during the switch")
        compare(catchStub.sheetOpen, true)
    }

    function test_pinTapOpensSheet() {
        const main = fishMain(1024, 600)
        const plain = plainSpy(main)
        const sheet = item(main, "catchSheet")
        catchStub.add("c7")
        chartStub.catchHit = "c7"
        callStub.areaHit = "a1"
        tapMap(main)
        verify(sheet.visible)
        compare(sheet.catchId, "c7")
        compare(chartStub.catchAts, [Units.mm(8)])
        compare(callStub.areaAts.length, 0, "no area check")
        compare(plain.count, 0, "a pin hit is not a plain tap")
        verify(!item(main, "areaSheet").visible)
        item(main, "chartPage").closeCatch()
        verify(!sheet.visible)
        chartStub.target = { mmsi: 1 }
        tapMap(main)
        verify(!sheet.visible, "AIS first")
        compare(chartStub.catchAts.length, 1)
    }

    function test_pinsHiddenNoPinTap() {
        const main = fishMain(1024, 600)
        fixture.draft.setCall("catches", "hide")
        const plain = plainSpy(main)
        catchStub.add("c7")
        chartStub.catchHit = "c7"
        tapMap(main)
        compare(chartStub.catchAts.length, 0)
        compare(plain.count, 1)
        verify(!item(main, "catchSheet").visible)
    }

    function test_oneSheetAtATime() {
        const main = fishMain(1024, 600)
        const area = item(main, "areaSheet"), sheet = item(main, "catchSheet")
        callStub.areaHit = "a1"
        tapMap(main)
        verify(area.visible)
        catchStub.add("c7")
        chartStub.catchHit = "c7"
        tapMap(main)
        verify(!area.visible, "the pin closes the area sheet")
        verify(sheet.visible)
        chartStub.catchHit = ""
        tapMap(main)
        verify(area.visible)
        verify(!sheet.visible, "the area closes the catch sheet")
        callStub.areaHit = ""
        chartStub.catchHit = "c7"
        tapMap(main)
        verify(sheet.visible)
        chartStub.catchHit = ""
        tapMap(main)
        verify(!sheet.visible, "a tap that opens nothing closes it")
        verify(!area.visible)
        // Catches going off closes it.
        chartStub.catchHit = "c7"
        tapMap(main)
        verify(sheet.visible)
        fixture.draft.setCall("catches", "hide")
        verify(!sheet.visible)
    }

    // An open AIS sheet closes when a catch or area sheet opens (one sheet at a time).
    function test_catchAndAreaCloseAis() {
        const main = fishMain(1024, 600)
        const ais = item(main, "aisSheet")
        chartStub.aisSelection = { mmsi: 1 }
        verify(ais.visible)
        logOne(main)
        verify(!ais.visible, "the fish button closes the AIS sheet")
        item(main, "chartPage").closeCatch()
        chartStub.aisSelection = { mmsi: 1 }
        catchStub.add("c7")
        chartStub.catchHit = "c7"
        tapMap(main)
        verify(item(main, "catchSheet").visible)
        verify(!ais.visible, "a pin tap closes the AIS sheet")
        chartStub.catchHit = ""
        chartStub.aisSelection = { mmsi: 1 }
        callStub.areaHit = "a1"
        tapMap(main)
        verify(item(main, "areaSheet").visible)
        verify(!ais.visible, "an area tap closes the AIS sheet")
    }

    // The toast after a fish tap stays clear of the catch sheet it opens.
    function test_catchToastClearOfSheet_data() { return H.sizes().slice(0, 2) }
    function test_catchToastClearOfSheet(data) {
        const main = fishMain(data.w, data.h)
        const page = item(main, "chartPage")
        page.wakeChip() // the call chip shows too
        const sheet = logOne(main)
        const toast = item(main, "catchToast")
        verify(toast.visible)
        waitForRendering(page)
        verify(!H.overlaps(toast, sheet, page), JSON.stringify(H.box(toast, page)) + " overlaps the sheet "
               + JSON.stringify(H.box(sheet, page)))
        const t = H.box(toast, page), a = H.box(item(main, "cornerArea"), page)
        verify(t.x >= a.x - 0.5 && t.y >= a.y - 0.5, "inside the corner area: " + JSON.stringify(t))
        const slots = H.findAll(page, it => it.objectName.startsWith("slot-") && it.visible)
        verify(slots.length > 0, "the view has slots")
        for (const o of slots.concat([item(main, "catchButton"), item(main, "callChip")]))
            if (o.visible)
                verify(!H.overlaps(toast, o, page), JSON.stringify(t) + " overlaps " + o.objectName + " " + JSON.stringify(H.box(o, page)))
    }

    // Delete's confirm row on the next page shows that page at once. A sheet 76 mm wide (narrower
    // than the 1024x600 one) wraps the confirm row, so it starts a page of its own.
    function test_deleteConfirmShowsItsPage() {
        const main = fishMain(1024, 600)
        fixture.draft.setCall("barMode", "always")
        fixture.draft.setSlot("Top", true, "time", 8)
        fixture.draft.setSlot("Bottom", true, "time", 8)
        const sheet = logOne(main)
        sheet.width = Units.mm(76)
        waitForRendering(sheet)
        verify(sheet.pageCount > 1, "the case: more than one page")
        const pages = sheet.pageCount
        catchTap(main, "catchDelete")
        waitForRendering(sheet)
        verify(sheet.pageCount > pages, "the case: the confirm row starts a new page")
        for (const n of ["catchDeleteQuestion", "catchDeleteYes", "catchDeleteNo"])
            verify(onShownPage(main, sheet, item(main, n)), n + " shown")
        mouseClick(item(main, "catchDeleteYes"))
        compare(catchStub.removed, ["c1"])
    }

    // A photo shows 30 mm tall at the top of the first page and opens full screen on a tap; none takes no height.
    function test_catchSheetPhoto() {
        const main = fishMain(1280, 800)
        let sheet = logOne(main)
        verify(!item(main, "catchPhoto").visible, "no photo, no item")
        compare(item(main, "catchPhoto").height, 0)
        const posNoPhoto = H.box(item(main, "catchPosition"), sheet).y
        catchStub.photo = Qt.resolvedUrl("photo.png")
        sheet.refresh() // the sheet re-reads info when shown or when a catch changes
        waitForRendering(sheet)
        const photo = item(main, "catchPhoto")
        verify(photo.visible)
        fuzzyCompare(photo.height, Units.mm(30), 0.5)
        const posPhoto = H.box(item(main, "catchPosition"), sheet).y
        fuzzyCompare(posPhoto - posNoPhoto, Units.mm(30) + Units.mm(1.5), 1)
        verify(!item(main, "catchPhotoFull").visible)
        mouseClick(photo)
        verify(item(main, "catchPhotoFull").visible, "a tap opens it")
        mouseClick(item(main, "catchPhotoFull"))
        verify(!item(main, "catchPhotoFull").visible, "a tap closes it")
    }

    // The sheet a deleted catch would show closes itself.
    function test_catchSheetClosesOnRemoval() {
        const main = fishMain(1024, 600)
        const sheet = logOne(main)
        catchStub.remove("c1")
        verify(!sheet.visible)
        compare(item(main, "chartPage").sheetCatch, "")
    }

    // The day bar open and Top and Bottom slot bars on leave a short sheet: its rows go on pages.
    function test_catchSheetPages1024() {
        const main = fishMain(1024, 600)
        fixture.draft.setCall("barMode", "always")
        fixture.draft.setSlot("Top", true, "time", 8)
        fixture.draft.setSlot("Bottom", true, "time", 8)
        const page = item(main, "chartPage")
        const sheet = logOne(main)
        verify(sheet.pageCount > 1, "the case: more than one page")
        const b = H.box(sheet, page)
        verify(b.x >= -0.5 && b.y >= -0.5 && b.x + b.w <= page.width - item(main, "tabBar").width + 0.5
               && b.y + b.h <= page.height + 0.5, "inside the page: " + JSON.stringify(b))
        H.checkBigButtons(testCase, Units, sheet)
        const names = catchStub.speciesList.map(s => "catchSpecies-" + s)
                      .concat(["catchOutcome-retained", "catchOutcome-released", "catchDelete"])
        const seen = {}
        while (item(main, "catchPrev").visible && item(main, "catchPrev").enabled) mouseClick(item(main, "catchPrev"))
        for (let i = 0; i < 10; ++i) {
            waitForRendering(sheet)
            for (const n of names) if (onShownPage(main, sheet, item(main, n))) seen[n] = true
            const done = H.box(item(main, "catchDone"), sheet)
            verify(item(main, "catchDone").visible && done.y + done.h <= sheet.height + 0.5, "Done inside the sheet")
            const next = item(main, "catchNext")
            if (!next.visible || !next.enabled) break
            mouseClick(next)
        }
        for (const n of names) verify(seen[n], n + " on a page")
    }
}
