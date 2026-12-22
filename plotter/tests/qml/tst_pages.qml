import QtQuick
import QtTest
import CheekyMarine
import "Helpers.js" as H

// Pages construct without warnings at both panel sizes, every BigButton is at least 12 mm both
// ways, the no-data banner text, slot digit size, the chart and cell pages drawing the shown view.
TestCase {
    id: testCase
    name: "Pages"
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
        readonly property var fullLegend: [{ abbr: "Blds", meaning: "boulders", kind: "type" },
                                           { abbr: "Cb", meaning: "cobbles", kind: "type" },
                                           { abbr: "Sh", meaning: "shells", kind: "type" },
                                           { abbr: "bk", meaning: "broken", kind: "qualifier" }]
        property var legend: fullLegend
        property string palette: "day"
        property string spriteBase: ""
        property var legendCategories: [] // set in init()
        property var aisSelection: ({})
        property var selected: [] // selectAt calls: {x, y, r}
        property var targetPoint: null // targetAt resolves a target within r of this point only
        function targetAt(p, r) {
            return targetPoint && Math.abs(p.x - targetPoint.x) < r && Math.abs(p.y - targetPoint.y) < r
                   ? { mmsi: "367000001" } : undefined
        }
        function selectAt(p, r) { selected.push({ x: p.x, y: p.y, r: r }) }
        function clearTarget() { aisSelection = ({}) }
        function zoomIn() {}
        function zoomOut() {}
        property var zooms: [] // zoomBy calls: log2 deltas
        function zoomBy(d) { zooms.push(d) }
        function recenter() { follow = true }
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
            property real panX: 0 // moveBy deltas, summed
            property real panY: 0
            onUserGesture: gestures++
            function moveBy(p) { moves++; panX += p.x; panY += p.y }
            function scaleBy(f, p) { scales.push(f) }
        }
    }
    Component { id: chartPageComp; ChartPage {} }
    Component { id: cellPageComp; CellPage {} }
    Component { id: aboutPageComp; AboutPage {} }
    Component { id: recoveryComp; RecoveryScreen {} }
    Component { id: bannerComp; NoDataBanner {} }
    Component { id: slotComp; SlotView {} }
    Component { id: settingsComp; SettingsPage {} }
    Component { id: tracksComp; TracksPage {} }
    Component { id: spyComp; SignalSpy {} }
    Component { id: aisSheetComp; AisSheet {} }

    // A legend row as ChartController.legendCategories gives it, with `extra` over the blank fields.
    function legendRow(kind, label, extra) {
        return Object.assign({ label: label, note: "", kind: kind, color: "", sprite: "", tint: "", iconSize: 1,
                               dash: [], width: 0, text: "", depthFrom: "", depthTo: "", layers: [] }, extra || {})
    }
    function fullCategories() {
        return [
            { id: "ais", title: "AIS targets", needsPack: false, rows: [
                legendRow("overlay", "Class A", { sprite: "cm-ais-a" }),
                legendRow("line", "Course vector", { color: "#000000", width: 1.5 }) ] },
            { id: "lights", title: "Lights", needsPack: true, rows: [] },
            { id: "hazards", title: "Hazards", needsPack: false, rows: [
                legendRow("sprite", "Rock", { note: "Underwater or awash rock.", sprite: "hazard-rock-day" }),
                legendRow("sprite", "Restricted area ticks", { sprite: "resare-tick", tint: "#C040C0", iconSize: 0.8 }),
                legendRow("line", "Hazard area edge", { color: "#444444", width: 1, dash: [1, 2] }) ] },
            { id: "depths", title: "Depths, areas and lines", needsPack: false, rows: [
                legendRow("swatch", "Very shallow", { color: "#73B6E6", depthFrom: "0", depthTo: "shallow" }),
                legendRow("swatch", "Shallow", { color: "#98C5F2", depthFrom: "shallow", depthTo: "safety" }),
                legendRow("swatch", "Medium", { color: "#BAD5E1", depthFrom: "safety", depthTo: "deep" }),
                legendRow("swatch", "Deep", { color: "#FFFFFF", depthFrom: "deep", depthTo: "" }),
                legendRow("swatch", "Land", { color: "#E0D0A0" }),
                legendRow("text", "Sounding, shallow", { color: "#000000", text: "8" }) ] },
            { id: "seabed", title: "Seabed", needsPack: false,
              rows: chartStub.fullLegend.map(e => legendRow("seabed", e.meaning, { text: e.abbr })) }
        ]
    }

    readonly property string twoColumns: "2x2:0,0,1,2;1,0,1,2"
    readonly property string quad: "2x2:0,0,1,1;1,0,1,1;0,1,1,1;1,1,1,1"
    readonly property string tallLeft: "2x3:0,0,1,3;1,0,1,1;1,1,1,1;1,2,1,1"

    function init() {
        failOnWarning(/.*/)
        fixture.reset()
        chartStub.legend = chartStub.fullLegend
        chartStub.legendCategories = fullCategories()
        chartStub.follow = true
        chartStub.noPosition = false
        chartStub.fishAvailable = true
        chartStub.mode = "nav"
        chartStub.selected = []
        chartStub.aisSelection = ({})
        chartStub.targetPoint = null
        chartStub.zooms = []
        Units.windowWidth = 1280
        Units.windowHeight = 800
        Units.diagonalIn = 10.1
    }

    function makeChart(props) {
        const chart = createTemporaryObject(chartPageComp, testCase, Object.assign({
            width: 1280 - Units.mm(17), height: 800,
            chart: chartStub, chartMap: createTemporaryObject(mapStub, testCase), draft: fixture.draft,
            settings: fixture.settings }, props || {}))
        verify(chart, "ChartPage")
        // No legend images: the stub provider's empty image is the only one the tests ask for.
        H.byName(chart, "legendSheet").imageBase = ""
        return chart
    }
    function makeCells(props) {
        const page = createTemporaryObject(cellPageComp, testCase, Object.assign({
            width: 1200, height: 800, draft: fixture.draft }, props || {}))
        verify(page, "CellPage")
        return page
    }
    // Loads a stored view into the fixture's draft, as Main does for the current view.
    function showView(id) { fixture.draft.loadJson(fixture.views.viewJson(id)) }
    function spy(target, signalName) {
        return createTemporaryObject(spyComp, testCase, { target: target, signalName: signalName })
    }
    function where(it, ref) { const b = H.box(it, ref); return it.objectName + " " + [b.x, b.y, b.w, b.h].map(Math.round).join(",") }

    // The tallest run of image rows with ink against the background at mid-height: the digit of a
    // slot (the label is shorter and a gap apart, the unit sits beside it). The whole slot is
    // grabbed: the value text item's box reaches above the slot, so a grab of it alone is cut off.
    function inkRows(item) {
        const img = grabImage(item)
        const bg = img.pixel(0, Math.floor(img.height / 2))
        let rows = 0, run = 0
        for (let y = 0; y < img.height; ++y) {
            let ink = false
            for (let x = 0; x < img.width && !ink; ++x) {
                const c = img.pixel(x, y)
                ink = Math.abs(c.r - bg.r) + Math.abs(c.g - bg.g) + Math.abs(c.b - bg.b) > 0.3
            }
            run = ink ? run + 1 : 0
            rows = Math.max(rows, run)
        }
        return rows
    }

    function test_pagesConstruct_data() { return H.sizes() }
    function test_pagesConstruct(data) {
        Units.windowWidth = data.w
        Units.windowHeight = data.h
        Units.diagonalIn = data.diagIn
        const props = { width: data.w - Units.mm(17), height: data.h }
        H.checkBigButtons(testCase, Units, makeChart(props))
        showView("shipped-big")
        H.checkBigButtons(testCase, Units, makeCells(props))
        const about = createTemporaryObject(aboutPageComp, testCase, Object.assign({ appInfo: fixture.appInfo }, props))
        verify(about, "AboutPage")
        H.checkBigButtons(testCase, Units, about)
        const rec = createTemporaryObject(recoveryComp, testCase, { width: data.w, height: data.h, recovery: fixture.recovery })
        verify(rec, "RecoveryScreen")
        compare(H.checkBigButtons(testCase, Units, rec), 2) // Start fresh, and Try again for an Io error
    }

    function test_aisSheet() {
        const chart = makeChart()
        const sheet = H.byName(chart, "aisSheet")
        verify(sheet, "aisSheet")
        verify(!sheet.visible)
        chartStub.aisSelection = { mmsi: "367000001", name: "SEA QUEEN", cls: "A", sog: "10.0", cog: "090",
                                   range: "1.0", bearing: "307", posAge: "12 s" }
        verify(sheet.visible)
        const values = H.findAll(sheet, it => it.objectName === "aisValue").map(it => it.text)
        verify(values.indexOf("Name: SEA QUEEN") >= 0, "name")
        verify(values.indexOf("MMSI: 367000001") >= 0, "mmsi")
        compare(values.length, 8)
        compare(H.checkBigButtons(testCase, Units, sheet), 3) // Close and the two page buttons
        const close = H.byName(sheet, "aisCloseButton")
        verify(close)
        close.clicked()
        verify(!sheet.visible)
    }

    // The shown legend rows, top to bottom.
    function shownRows(sheet) {
        waitForRendering(sheet)
        return H.findAll(sheet, it => it.objectName === "legendRow" && it.visible)
            .sort((a, b) => H.box(a, sheet).y - H.box(b, sheet).y)
    }
    function openLegend(chart) {
        H.byName(chart, "legendButton").clicked()
        const sheet = H.byName(chart, "legendSheet")
        verify(sheet.visible)
        return sheet
    }
    function tapHeader(sheet, id) {
        const h = H.byName(sheet, "legendHeader-" + id)
        verify(h, "legendHeader-" + id)
        waitForRendering(h)
        mouseClick(h)
    }

    function test_legendSheet() {
        const chart = makeChart()
        const sheet = H.byName(chart, "legendSheet")
        verify(sheet, "legendSheet")
        verify(!sheet.visible)
        const open = H.byName(chart, "legendButton")
        verify(open && open.isBigButton)
        open.clicked()
        verify(sheet.visible)
        compare(H.byName(sheet, "legendTitle").text, "Legend")
        // One header per category, in order, with its row count; each a 12 mm touch target.
        const headers = ["ais", "lights", "hazards", "depths", "seabed"].map(id => H.byName(sheet, "legendHeader-" + id))
        waitForRendering(sheet)
        compare(headers.map(h => h.text), ["AIS targets (2)", "Lights (0)", "Hazards (3)",
                                           "Depths, areas and lines (6)", "Seabed (4)"])
        for (let i = 0; i < headers.length; ++i) {
            verify(headers[i].height >= Units.mm(12) - 0.5, "header height")
            if (i > 0) verify(H.box(headers[i], sheet).y > H.box(headers[i - 1], sheet).y, "header order")
        }
        fixture.settings.legendOpenIds = ["seabed"]
        const rows = shownRows(sheet)
        compare(rows.length, chartStub.legend.length)
        for (const r of rows)
            verify(r.height >= Units.mm(12), "row height")
        compare(rows.map(r => r.sampleText).sort(), ["Blds", "Cb", "Sh", "bk"])
        H.checkBigButtons(testCase, Units, sheet)
        const close = H.byName(sheet, "legendCloseButton")
        verify(close)
        close.clicked()
        verify(!sheet.visible)
    }

    // All start closed; a tap on a header opens it and stores its id, a second tap closes it.
    function test_legendCollapsed() {
        const chart = makeChart()
        const sheet = openLegend(chart)
        compare(shownRows(sheet).length, 0)
        tapHeader(sheet, "hazards")
        compare(shownRows(sheet).map(r => r.label), ["Rock", "Restricted area ticks", "Hazard area edge"])
        compare(fixture.settings.legendOpenIds, ["hazards"])
        tapHeader(sheet, "hazards")
        compare(shownRows(sheet).length, 0)
        compare(fixture.settings.legendOpenIds, [])
    }

    // Nav depth bands read in the user's depth unit, from the depth settings, and follow them.
    function test_legendDepthNotes() {
        fixture.settings.setDepths(1.8288, 3.048, 9.144)
        fixture.settings.depthUnit = "ft"
        fixture.settings.legendOpenIds = ["depths"]
        const chart = makeChart()
        const sheet = openLegend(chart)
        const notes = () => shownRows(sheet).slice(0, 4).map(r => r.noteText)
        compare(notes(), ["0 to 6 ft", "6 to 10 ft", "10 to 30 ft", "deeper than 30 ft"])
        fixture.settings.depthUnit = "m"
        compare(notes(), ["0 to 1.8 m", "1.8 to 3.0 m", "3.0 to 9.1 m", "deeper than 9.1 m"])
        fixture.settings.setDepths(2, 4, 12)
        compare(notes(), ["0 to 2.0 m", "2.0 to 4.0 m", "4.0 to 12.0 m", "deeper than 12.0 m"])
    }

    // Fish bands are survey depths: the label is the range in the user's unit, the note a fixed sentence.
    function test_legendFishBands() {
        chartStub.legendCategories = [
            { id: "depths", title: "Depths", needsPack: false, rows: [
                legendRow("swatch", "", { note: "Fish chart depth band, not a safety depth.", color: "#8EC3E6", depthFrom: "0", depthTo: "9.144" }),
                legendRow("swatch", "", { note: "Fish chart depth band, not a safety depth.", color: "#F4EEE2", depthFrom: "54.864", depthTo: "" }) ] } ]
        fixture.settings.depthUnit = "ft"
        fixture.settings.legendOpenIds = ["depths"]
        const chart = makeChart()
        const sheet = openLegend(chart)
        const rows = () => shownRows(sheet)
        compare(rows().map(r => r.label), ["0 to 30 ft", "Deeper than 180 ft"])
        compare(rows().map(r => r.noteText), ["Fish chart depth band, not a safety depth.", "Fish chart depth band, not a safety depth."])
        fixture.settings.depthUnit = "m"
        compare(rows().map(r => r.label), ["0 to 9.1 m", "Deeper than 54.9 m"])
    }

    function test_legendNeedsPack() {
        const chart = makeChart()
        const sheet = openLegend(chart)
        verify(!H.byName(sheet, "legendNeedsPack-lights").visible)
        tapHeader(sheet, "lights")
        const line = H.byName(sheet, "legendNeedsPack-lights")
        verify(line.visible)
        compare(line.text, "Needs a charts pack")
    }

    // A sprite whose image comes back empty (missing or unreadable sheet) keeps its row and label.
    function test_legendRowWithoutImage() {
        fixture.settings.legendOpenIds = ["hazards"]
        const chart = makeChart()
        const sheet = H.byName(chart, "legendSheet")
        sheet.imageBase = "image://legend/"
        openLegend(chart)
        const rows = shownRows(sheet)
        compare(rows.map(r => r.label), ["Rock", "Restricted area ticks", "Hazard area edge"])
        const rock = rows[0]
        const img = H.byName(rock, "legendImage")
        verify(img, "the sprite row asks for its image")
        // Once loaded, the image pins its size so a HiDPI screen re-requests at full resolution.
        tryVerify(() => img.sourceSize.width > 0, 3000)
        compare(img.source.toString(), "image://legend/sprite/hazard-rock-day/none")
        compare(H.byName(rows[1], "legendImage").source.toString(), "image://legend/sprite/resare-tick/C040C0")
        verify(H.byName(rock, "legendLabel").visible)
        compare(H.byName(rock, "legendLabel").text, "Rock")
    }

    // A tap on the chart (mouse, and touch as on the panel) reaches selectAt with the point in map
    // area coordinates, the ones the map's pixelForCoordinate uses, and an 8 mm radius. The Top and
    // Left bars are on, so the map area is offset from the page and page coordinates would differ.
    function test_chartTapSelectsAtMapAreaPoint() {
        fixture.draft.setSlot("Top", true, "time", 8)
        fixture.draft.setSlot("Left", true, "stw", 14)
        const chart = makeChart()
        waitForRendering(chart)
        const map = H.byName(chart, "mapArea")
        verify(map.x > 0 && map.y > 0, "map area offset by the bars")
        mouseClick(map, 300, 250)
        touchEvent(map).press(0, map, 400, 350).commit()
        touchEvent(map).release(0, map, 400, 350).commit()
        const want = [{ x: 300, y: 250 }, { x: 400, y: 350 }]
        compare(chartStub.selected.length, want.length)
        for (let i = 0; i < want.length; ++i) {
            const got = chartStub.selected[i], what = JSON.stringify(got)
            verify(Math.abs(got.x - want[i].x) < 1 && Math.abs(got.y - want[i].y) < 1, what)
            fuzzyCompare(got.r, Units.mm(8), 1e-6)
        }
    }

    // A tap that resolves to a target selects it and is not a plain tap; a tap on empty chart is
    // both (selectAt leaves the selection alone on a miss) and fires plainTap once.
    function test_plainTapOnlyWhenNoTarget() {
        chartStub.targetPoint = { x: 300, y: 250 }
        const chart = makeChart()
        waitForRendering(chart)
        const plain = spy(chart, "plainTap")
        const map = H.byName(chart, "mapArea")
        mouseClick(map, 300, 250)
        compare(chartStub.selected.length, 1)
        compare(plain.count, 0, "a tap on a target is not a plain tap")
        mouseClick(map, 600, 500)
        compare(chartStub.selected.length, 2, "selectAt still runs")
        compare(plain.count, 1)
    }

    // R25: wheel and pinch while following zoom through the controller (about the boat) and keep
    // follow; not following, they scale the map about the point. Only a pan ends follow.
    function test_chartZoomGesturesKeepFollow() {
        const mapItem = createTemporaryObject(mapStub, testCase)
        const chart = makeChart({ chartMap: mapItem })
        waitForRendering(chart)
        const map = H.byName(chart, "mapArea")
        mouseWheel(map, 300, 300, 0, 120)
        compare(chartStub.zooms.length, 1)
        fuzzyCompare(chartStub.zooms[0], 0.5, 1e-9)
        touchEvent(map).press(0, map, 300, 300).press(1, map, 400, 300).commit()
        for (let i = 1; i <= 10; ++i)
            touchEvent(map).move(0, map, 300 - 10 * i, 300).move(1, map, 400 + 10 * i, 300).commit()
        touchEvent(map).release(0, map, 200, 300).release(1, map, 500, 300).commit()
        verify(chartStub.zooms.length > 1, "pinch zooms through the controller")
        verify(chartStub.zooms.slice(1).every(d => d > 0), "spreading fingers zooms in")
        compare(mapItem.gestures, 0)
        compare(mapItem.scales.length, 0)

        chartStub.follow = false
        const n = chartStub.zooms.length
        mouseWheel(map, 300, 300, 0, -120)
        compare(mapItem.scales.length, 1)
        fuzzyCompare(mapItem.scales[0], Math.pow(2, -0.5), 1e-9)
        compare(chartStub.zooms.length, n)

        chartStub.follow = true
        mouseDrag(map, 300, 300, 120, 0)
        compare(mapItem.gestures, 1, "a pan ends follow")
        verify(mapItem.moves > 0)
    }

    // #116: a pinch that ends one finger at a time does not pan. The finger left down has moved
    // far from its press during the pinch; a pan from that press would jump the view, and drop
    // follow. The left finger jitters a little, then lifts. Following and not.
    function test_pinchEndingOneFingerFirstDoesNotPan_data() {
        return [ { tag: "following", follow: true }, { tag: "not following", follow: false } ]
    }
    function test_pinchEndingOneFingerFirstDoesNotPan(data) {
        chartStub.follow = data.follow
        const mapItem = createTemporaryObject(mapStub, testCase)
        const chart = makeChart({ chartMap: mapItem })
        waitForRendering(chart)
        const map = H.byName(chart, "mapArea")
        touchEvent(map).press(0, map, 300, 300).press(1, map, 400, 300).commit()
        for (let i = 1; i <= 10; ++i)
            touchEvent(map).move(0, map, 300 - 10 * i, 300).move(1, map, 400 + 10 * i, 300).commit()
        touchEvent(map).stationary(0).release(1, map, 500, 300).commit()
        for (let i = 1; i <= 5; ++i) touchEvent(map).move(0, map, 200 + i, 300 + i).commit()
        touchEvent(map).release(0, map, 205, 305).commit()
        compare(mapItem.panX, 0, "the view does not jump")
        compare(mapItem.moves, 0, "the view does not move")
        compare(mapItem.gestures, 0, "no pan gesture, follow kept")

        // A one-finger pan right after still pans, by the finger's travel.
        touchEvent(map).press(0, map, 300, 300).commit()
        for (let i = 1; i <= 10; ++i) touchEvent(map).move(0, map, 300 + 10 * i, 300).commit()
        touchEvent(map).release(0, map, 400, 300).commit()
        compare(mapItem.gestures, 1, "the next drag pans")
        fuzzyCompare(mapItem.panX, 100, 1)
        fuzzyCompare(mapItem.panY, 0, 1)

        // A mouse press clears it too: pinch again, then a mouse drag pans.
        touchEvent(map).press(0, map, 300, 300).press(1, map, 400, 300).commit()
        for (let i = 1; i <= 10; ++i)
            touchEvent(map).move(0, map, 300 - 10 * i, 300).move(1, map, 400 + 10 * i, 300).commit()
        touchEvent(map).release(0, map, 200, 300).release(1, map, 500, 300).commit()
        mouseDrag(map, 300, 300, 120, 0)
        compare(mapItem.gestures, 2, "a mouse drag after a pinch pans")
        verify(mapItem.panX > 100, "the mouse drag moved the view")
    }

    // A legend with no rows at all: no button that would open a blank sheet. Without a pack the
    // AIS rows still show it.
    function test_legendButtonHiddenWhenLegendEmpty() {
        const chart = makeChart()
        const button = H.byName(chart, "legendButton")
        verify(button.visible)
        chartStub.legend = []
        chartStub.legendCategories = [fullCategories()[0], { id: "lights", title: "Lights", needsPack: true, rows: [] }]
        verify(button.visible, "AIS rows without a pack")
        chartStub.legendCategories = [{ id: "lights", title: "Lights", needsPack: true, rows: [] }]
        verify(!button.visible)
    }

    // The AIS sheet rows, long names, and every on slot at its default size (spec 6, #41).
    readonly property var aisFull: ({ mmsi: "367000001", name: "MOTOR VESSEL SEA QUEEN OF TACOMA", cls: "A", sog: "10.0",
                                      cog: "090", range: "1.0", bearing: "307", posAge: "12 s" })
    function chartWithAllSlotsOn(data) {
        Units.windowWidth = data.w
        Units.windowHeight = data.h
        Units.diagonalIn = data.diagIn
        const ids = ["TL", "TR", "BL", "BR", "Top", "Bottom", "Left", "Right"]
        const fields = ["depth", "sog", "cog", "wtemp", "time", "stw", "hdg", "depth"]
        const sizes = [25, 25, 14, 14, 8, 8, 14, 14]
        for (let i = 0; i < ids.length; ++i)
            fixture.draft.setSlot(ids[i], true, fields[i], sizes[i])
        chartStub.follow = false
        const chart = makeChart({ width: data.w, height: data.h, rightInset: Units.mm(17) })
        waitForRendering(chart)
        return chart
    }
    function aisRowTexts(sheet) {
        return H.findAll(sheet, it => it.objectName === "aisValue" && it.visible).map(it => it.text)
    }

    // Each size with every slot on, then rows with the top or bottom corners off (the sheet's band
    // then reaches the top-center chips or Recenter) and no position (the chip shows).
    function test_aisSheetNeverCoversASlot_data() {
        const rows = H.sizes()
        for (const s of H.sizes()) {
            rows.push(Object.assign({}, s, { tag: s.tag + " top corners off, no position", off: ["TL", "TR"], noPosition: true }))
            rows.push(Object.assign({}, s, { tag: s.tag + " bottom corners off", off: ["BL", "BR"] }))
        }
        return rows
    }
    function test_aisSheetNeverCoversASlot(data) {
        const chart = chartWithAllSlotsOn(data)
        for (const id of data.off || [])
            fixture.draft.setSlot(id, false, "depth", 25)
        chartStub.noPosition = data.noPosition === true // chartWithAllSlotsOn leaves follow off: Recenter shows
        chartStub.aisSelection = aisFull
        waitForRendering(chart)
        const sheet = H.byName(chart, "aisSheet")
        verify(sheet.visible)
        const b = H.box(sheet, chart)
        verify(b.x >= -0.5 && b.y >= -0.5 && b.x + b.w <= chart.width - chart.rightInset + 0.5 && b.y + b.h <= chart.height + 0.5,
               "sheet inside the page: " + where(sheet, chart))
        const free = chart.aisFreeRect
        verify(b.x >= free.x - 0.5 && b.y >= free.y - 0.5 && b.x + b.w <= free.x + free.width + 0.5 && b.y + b.h <= free.y + free.height + 0.5,
               "sheet inside the free rectangle " + JSON.stringify(free) + ": " + where(sheet, chart))
        const controls = ["recenterButton", "zoomInButton", "zoomOutButton", "noPositionChip", "noFishChip"]
                             .map(n => H.byName(chart, n)).filter(it => it.visible)
        verify(controls.some(it => it.objectName === "recenterButton"), "Recenter shows")
        if (data.noPosition) verify(controls.some(it => it.objectName === "noPositionChip"), "the chip shows")
        for (const s of H.findAll(chart, it => it.objectName.startsWith("slot-") && it.visible).concat(controls))
            verify(!H.overlaps(sheet, s, chart), where(sheet, chart) + " overlaps " + where(s, chart))
        H.checkBigButtons(testCase, Units, sheet)
    }

    // The footer and the shown rows draw inside the sheet's own box (the slot test checks the sheet's
    // box only). Every corner at 25 mm on the smallest window, where the slot clamp still leaves a
    // band of several rows; then the sheet alone in a band shorter than one row plus the footer,
    // where it keeps that floor (and may cover a slot only then).
    function test_aisSheetFooterAndRowsStayInsideTheSheet() {
        const chart = chartWithAllSlotsOn({ w: 1024, h: 600, diagIn: 10.1 })
        for (const id of ["TL", "TR", "BL", "BR"])
            fixture.draft.setSlot(id, true, "depth", 25)
        chartStub.aisSelection = aisFull
        waitForRendering(chart)
        const tight = createTemporaryObject(aisSheetComp, testCase, { freeRect: Qt.rect(0, 0, Units.mm(90), Units.mm(15)),
                                                                     info: aisFull })
        verify(tight, "AisSheet")
        waitForRendering(tight)
        for (const sheet of [H.byName(chart, "aisSheet"), tight]) {
            verify(sheet.visible)
            const b = H.box(sheet, testCase)
            const inside = it => {
                const q = H.box(it, testCase)
                return q.x >= b.x - 0.5 && q.y >= b.y - 0.5 && q.x + q.w <= b.x + b.w + 0.5 && q.y + q.h <= b.y + b.h + 0.5
            }
            const rows = H.findAll(sheet, it => it.objectName === "aisValue" && it.visible)
            verify(rows.length >= 1, "at least one row shows")
            for (const it of rows.concat([H.byName(sheet, "aisCloseButton"), H.byName(sheet, "aisNext")]))
                verify(inside(it), where(it, testCase) + " outside " + where(sheet, testCase))
        }
    }

    function test_aisSheetPagesReachEveryRow() {
        Units.windowWidth = 1024
        Units.windowHeight = 600
        const chart = chartWithAllSlotsOn({ w: 1024, h: 600, diagIn: 10.1 })
        chartStub.aisSelection = aisFull
        waitForRendering(chart)
        const sheet = H.byName(chart, "aisSheet")
        const next = H.byName(sheet, "aisNext"), prev = H.byName(sheet, "aisPrev")
        verify(sheet.pageCount >= 2, "pages: " + sheet.pageCount)
        verify(!prev.enabled, "prev disabled on page 1")
        let seen = []
        for (let guard = 0; guard < 20; ++guard) {
            seen = seen.concat(aisRowTexts(sheet))
            if (!next.enabled) break
            next.clicked()
        }
        const labels = ["Name", "MMSI", "Class", "SOG (kn)", "COG (deg)", "Range (nm)", "Bearing (deg)", "Position age"]
        for (const l of labels)
            compare(seen.filter(t => t.startsWith(l + ": ")).length, 1, l)
        compare(seen.length, 8)
        verify(next.enabled === false)
        for (let guard = 0; guard < 20 && prev.enabled; ++guard) prev.clicked()
        compare(sheet.page, 0)
        compare(H.byName(sheet, "aisPageLabel").text, "1 of " + sheet.pageCount)
    }

    function test_aisSheetWrapsALongValue() {
        const chart = makeChart()
        chartStub.aisSelection = Object.assign({}, aisFull, { name: "MOTOR VESSEL SEA QUEEN OF TACOMA WA" })
        const sheet = H.byName(chart, "aisSheet")
        const rows = H.findAll(sheet, it => it.objectName === "aisValue")
        const one = rows.filter(r => r.text.startsWith("MMSI"))[0]
        const name = rows.filter(r => r.text.startsWith("Name"))[0]
        verify(name.height > one.height * 1.5, "name " + name.height + " vs one line " + one.height)
    }

    // The shipped Navigation view: depth and SOG in the top corners at 25 mm, the rest off.
    function test_chartPageRendersDraftSlots_data() { return H.sizes() }
    function test_chartPageRendersDraftSlots(data) {
        Units.windowWidth = data.w
        Units.windowHeight = data.h
        Units.diagonalIn = data.diagIn
        fixture.setVessel(8 * 0.3048, 0)
        const chart = makeChart({ width: data.w, height: data.h, rightInset: Units.mm(17) })
        waitForRendering(chart)
        const shown = H.findAll(chart, it => it.objectName.startsWith("slot-") && it.visible).map(it => it.objectName)
        compare(shown.sort(), ["slot-TL", "slot-TR"])
        const tl = H.byName(chart, "slot-TL")
        compare(tl.formatted, "8.0")
        compare(tl.sizeMm, 25)
        const want = Units.mm(25)
        const rows = inkRows(tl)
        verify(rows >= want * 0.95, "8 is " + rows + " px tall, want " + want * 0.95)
        verify(rows <= want * 1.1, "8 is " + rows + " px tall, want about " + want)
    }

    // TR and BR both large: the least room for the zoom column between them. The last row puts the
    // live two-line position in TR over a large BR: less room between the right corners than the
    // column needs, so it has to go beside them. Every slot is drawn at the clamped size, so none
    // overlaps another or leaves the page, whatever the stored sizes.
    function test_allSlotsOnFitWithoutOverlap_data() {
        const both = [25, 25, 14, 25, 8, 8, 14, 14]
        const fields = ["depth", "sog", "cog", "wtemp", "time", "pos", "stw", "hdg"]
        return H.sizes().map(s => Object.assign({ fields: fields, sizes: both }, s)).concat([
            { tag: "1024x600 position in TR", w: 1024, h: 600, diagIn: 10.1, position: true,
              fields: ["depth", "pos", "cog", "wtemp", "time", "sog", "stw", "hdg"], sizes: both.map((z, i) => i === 1 ? 14 : z) }])
    }
    function test_allSlotsOnFitWithoutOverlap(data) {
        Units.windowWidth = data.w
        Units.windowHeight = data.h
        Units.diagonalIn = data.diagIn
        if (data.position) fixture.setPosition(47.98, -122.23)
        const ids = ["TL", "TR", "BL", "BR", "Top", "Bottom", "Left", "Right"]
        for (let i = 0; i < ids.length; ++i)
            fixture.draft.setSlot(ids[i], true, data.fields[i], data.sizes[i])
        // Every chart control on: recenter (not following) and the no-position chip too (not with a
        // live position).
        chartStub.follow = false
        chartStub.noPosition = !data.position
        const chart = makeChart({ width: data.w, height: data.h, rightInset: Units.mm(17) })
        waitForRendering(chart)
        const right = chart.width - chart.rightInset
        const inside = it => {
            const b = H.box(it, chart)
            return b.x >= -0.5 && b.y >= -0.5 && b.x + b.w <= right + 0.5 && b.y + b.h <= chart.height + 0.5
        }
        const slots = H.findAll(chart, it => it.objectName.startsWith("slot-") && it.visible)
        compare(slots.length, 8)
        for (let a = 0; a < slots.length; ++a) {
            verify(inside(slots[a]), where(slots[a], chart) + " is outside the page")
            for (let b = a + 1; b < slots.length; ++b)
                verify(!H.overlaps(slots[a], slots[b], chart), where(slots[a], chart) + " overlaps " + where(slots[b], chart))
        }
        // The chart's controls clear every slot and each other, and stay inside the page.
        const controls = H.findAll(chart, it => it.isBigButton === true && it.visible && !it.objectName.startsWith("slot-"))
                         .concat([H.byName(chart, "noPositionChip")].filter(it => it.visible))
        compare(controls.map(c => c.objectName).sort(),
                ["legendButton"].concat(data.position ? [] : ["noPositionChip"],
                                        ["recenterButton", "zoomInButton", "zoomOutButton"]))
        for (let a = 0; a < controls.length; ++a) {
            verify(inside(controls[a]), where(controls[a], chart) + " is outside the page")
            for (const s of slots)
                verify(!H.overlaps(controls[a], s, chart), where(controls[a], chart) + " overlaps " + where(s, chart))
            for (let b = a + 1; b < controls.length; ++b)
                verify(!H.overlaps(controls[a], controls[b], chart), where(controls[a], chart) + " overlaps " + where(controls[b], chart))
        }
        // Bars shrink the viewport: the map area lies between them.
        const map = H.byName(chart, "mapArea")
        const top = H.byName(chart, "slot-Top"), left = H.byName(chart, "slot-Left")
        verify(map.y >= top.height - 0.5, "map below the top bar")
        verify(map.x >= left.width - 0.5, "map right of the left bar")
    }

    // A 7 in panel (many px per mm, so few mm of page) with every slot at 25 mm: the side bars stay
    // between the banners and no slot overlaps another or leaves the page.
    // R66 is isolated in C++ (tst_slotclamp: bannerWidthFitsThePage, barHeightFitsThePage,
    // sideBarFitsBetweenTheBanners); this is the end-to-end check on the page.
    function test_sideBarsClearTheBannersOnASmallPanel_data() { return H.sizes() }
    function test_sideBarsClearTheBannersOnASmallPanel(data) {
        Units.windowWidth = data.w
        Units.windowHeight = data.h
        Units.diagonalIn = 7
        const ids = ["TL", "TR", "BL", "BR", "Top", "Bottom", "Left", "Right"]
        const fields = ["depth", "sog", "cog", "wtemp", "time", "pos", "stw", "hdg"]
        for (let i = 0; i < ids.length; ++i)
            fixture.draft.setSlot(ids[i], true, fields[i], 25)
        const chart = makeChart({ width: data.w, height: data.h, rightInset: Units.mm(17) })
        waitForRendering(chart)
        const slots = H.findAll(chart, it => it.objectName.startsWith("slot-") && it.visible)
        compare(slots.length, 8)
        for (const side of ["slot-Left", "slot-Right"])
            for (const banner of ["slot-Top", "slot-Bottom"]) {
                const a = H.byName(chart, side), b = H.byName(chart, banner)
                verify(!H.overlaps(a, b, chart), where(a, chart) + " overlaps " + where(b, chart))
            }
        const right = chart.width - chart.rightInset
        for (let a = 0; a < slots.length; ++a) {
            const b = H.box(slots[a], chart)
            verify(b.x >= -0.5 && b.y >= -0.5 && b.x + b.w <= right + 0.5 && b.y + b.h <= chart.height + 0.5,
                   where(slots[a], chart) + " is outside the page")
            for (let c = a + 1; c < slots.length; ++c)
                verify(!H.overlaps(slots[a], slots[c], chart), where(slots[a], chart) + " overlaps " + where(slots[c], chart))
        }
    }

    // Review Focus 2: a stored size too big for the page is drawn clamped, and the stored size stays.
    function drawnTopCorners(w, h) {
        Units.windowWidth = w
        Units.windowHeight = h
        const chart = makeChart({ width: w, height: h, rightInset: Units.mm(17) })
        waitForRendering(chart)
        const tl = H.byName(chart, "slot-TL"), tr = H.byName(chart, "slot-TR"), area = H.byName(chart, "cornerArea")
        verify(!H.overlaps(tl, tr, chart), where(tl, chart) + " overlaps " + where(tr, chart))
        const a = H.box(area, chart)
        for (const s of [tl, tr]) {
            const b = H.box(s, chart)
            verify(b.x >= a.x - 0.5 && b.y >= a.y - 0.5 && b.x + b.w <= a.x + a.w + 0.5 && b.y + b.h <= a.y + a.h + 0.5,
                   where(s, chart) + " is outside the corner area " + where(area, chart))
            compare(s.sizeMm, 90)
            verify(s.drawnMm >= 6 && s.drawnMm < 90, s.objectName + " drawn at " + s.drawnMm)
            compare(H.byName(s, "slotValue").font.pixelSize, Units.digitPixelSize(s.drawnMm))
        }
        // Both stored at 90: the row is shared by one factor, so they draw at the same size (R64).
        verify(Math.abs(tl.drawnMm - tr.drawnMm) <= 0.1 + 1e-9, "TL " + tl.drawnMm + " vs TR " + tr.drawnMm)
        return { mm: [tl.drawnMm, tr.drawnMm], px: [Units.mm(tl.drawnMm), Units.mm(tr.drawnMm)] }
    }
    function test_storedSizeAboveTheCeilingIsClampedNotRewritten() {
        fixture.draft.setSlot("TL", true, "depth", 90)
        fixture.draft.setSlot("TR", true, "sog", 90)
        const small = drawnTopCorners(1024, 600)
        const big = drawnTopCorners(1280, 800)
        const stored = fixture.draft.toJson().slots.filter(s => s.id === "TL" || s.id === "TR").map(s => s.sizeMm)
        compare(stored, [90, 90])
        // Both panels are 10.1 in, and 1280x800 is the narrower one in mm, so a width-bound slot is
        // drawn a little smaller in mm there; on screen (in pixels) it is drawn larger.
        verify(big.px[0] > small.px[0] && big.px[1] > small.px[1], "1280x800 " + big.px + " px vs 1024x600 " + small.px + " px")
    }

    // The bars and the corner area stop at the strip; the map runs under it.
    function test_barsStopAtTheInset() {
        fixture.draft.setSlot("Top", true, "time", 8)
        const chart = makeChart({ width: 1200, height: 800, rightInset: 80 })
        waitForRendering(chart)
        const top = H.byName(chart, "slot-Top")
        verify(top.visible)
        compare(top.width, chart.width - 80)
        compare(H.byName(chart, "mapArea").width, chart.width)
        const area = H.byName(chart, "cornerArea")
        verify(area.x + area.width <= chart.width - 80 - Units.mm(1.5) + 0.5, where(area, chart))
        fixture.draft.setSlot("Right", true, "hdg", 14)
        const right = H.byName(chart, "slot-Right")
        verify(right.visible)
        fuzzyCompare(right.x + right.width, chart.width - 80, 0.5)
        verify(area.x + area.width <= right.x - Units.mm(1.5) + 0.5, where(area, chart) + " runs into " + where(right, chart))
    }

    // Review Focus 1: a Fishing view with no bathy pack says so; there is no mode button.
    function test_fishWithoutBathyShowsChip() {
        chartStub.fishAvailable = false
        showView("shipped-fish")
        const chart = makeChart()
        const chip = H.byName(chart, "noFishChip")
        verify(chip.visible)
        compare(chip.text, "No fishing chart installed")
        chartStub.fishAvailable = true
        verify(!chip.visible)
        chartStub.fishAvailable = false
        showView("shipped-nav")
        verify(!chip.visible, "only a fishing view")
        compare(H.byName(chart, "modeButton"), null)
    }

    function test_editingOutlinesAndTapsEmitSlotId() {
        const chart = makeChart({ width: 1200, height: 800 })
        chart.editing = true
        const slots = H.findAll(chart, it => it.objectName.startsWith("slot-") && it.visible)
        compare(slots.length, 8)
        for (const s of slots) {
            verify(s.background.border.width > 0, s.objectName + " outlined")
            const name = H.byName(s, "slotPosition")
            if (s.on) {
                verify(!name.visible, s.objectName)
            } else {
                verify(name.visible, s.objectName)
                compare(name.text, s.slotId)
            }
        }
        const tapped = spy(chart, "slotTapped")
        mouseClick(H.byName(chart, "slot-BL"))
        compare(tapped.count, 1)
        compare(tapped.signalArguments[0][0], "BL")
    }

    // A slot box is never bigger than its coefficients say at the drawn size (the clamp's model of
    // it), and with the widest value it is that size within 1 mm.
    function test_slotBoxWithinItsCoefficients_data() {
        let out = []
        for (const s of H.sizes())
            for (const c of [{ id: "TL", field: "depth", label: "Depth", unit: "ft", sample: "9999", mm: 25 },
                             { id: "BR", field: "wtemp", label: "Water temp", unit: "°F", sample: "999.9", mm: 6 },
                             { id: "TR", field: "pos", label: "Position", unit: "", sample: "89°59.999'N\n122°59.999'W", mm: 14 },
                             { id: "Top", field: "pos", label: "Position", unit: "", sample: "89°59.999'N\n122°59.999'W", mm: 8 },
                             { id: "Left", field: "stw", label: "STW", unit: "kn", sample: "99.9", mm: 14 }])
                out.push(Object.assign({ tag: s.tag + " " + c.id + " " + c.field, w: s.w, h: s.h, diagIn: s.diagIn }, c))
        return out
    }
    function test_slotBoxWithinItsCoefficients(data) {
        Units.windowWidth = data.w
        Units.windowHeight = data.h
        Units.diagonalIn = data.diagIn
        const slot = createTemporaryObject(slotComp, testCase, {
            slotId: data.id, on: true, field: data.field, fieldLabel: data.label, sizeMm: data.mm,
            formatted: data.sample, unit: data.unit, widestSample: data.sample })
        waitForRendering(slot)
        const w = (slot.fixedWMm + slot.wPerMm * slot.drawnMm) * Units.pxPerMm
        const h = (slot.fixedHMm + slot.hPerMm * slot.drawnMm) * Units.pxPerMm
        verify(slot.implicitWidth <= w + 0.5 && slot.implicitWidth >= w - Units.mm(1),
               "width " + slot.implicitWidth + " px, coefficients say " + w)
        verify(slot.implicitHeight <= h + 0.5 && slot.implicitHeight >= h - Units.mm(1),
               "height " + slot.implicitHeight + " px, coefficients say " + h)
    }

    // Big numbers: two columns, the quad and the tall-left 2x3, 1 mm gaps, the strip left free.
    function test_cellPageLaysOutTheLayout_data() { return H.sizes() }
    function test_cellPageLaysOutTheLayout(data) {
        Units.windowWidth = data.w
        Units.windowHeight = data.h
        Units.diagonalIn = data.diagIn
        showView("shipped-big")
        compare(fixture.draft.layout, twoColumns)
        const page = makeCells({ width: data.w, height: data.h, rightInset: Units.mm(17) })
        const g = Units.mm(1), W = page.width - page.rightInset, H2 = page.height
        const cells = () => H.findAll(page, it => it.objectName.startsWith("cell-") && it.visible)
                            .sort((a, b) => a.objectName.localeCompare(b.objectName))
        const near = (a, b, what) => verify(Math.abs(a - b) <= 1, what + ": " + a + " vs " + b)

        let c = cells()
        compare(c.length, 2)
        for (const cell of c) {
            near(cell.width, (W - 3 * g) / 2, cell.objectName + " width")
            near(cell.height, H2 - 2 * g, cell.objectName + " height")
        }
        near(c[0].x, g, "left gap")
        near(c[1].y, c[0].y, "side by side")
        near(c[1].x, c[0].x + c[0].width + g, "gap between")
        near(c[1].x + c[1].width, W - g, "right edge at the strip")

        fixture.draft.layout = quad
        c = cells()
        compare(c.length, 4)
        for (const cell of c) {
            near(cell.width, (W - 3 * g) / 2, cell.objectName + " width")
            near(cell.height, (H2 - 3 * g) / 2, cell.objectName + " height")
        }
        near(c[0].y, c[1].y, "first row")
        near(c[2].y, c[3].y, "second row")
        near(c[2].y, c[0].y + c[0].height + g, "rows a gap apart")
        near(c[2].x, c[0].x, "columns")

        fixture.draft.layout = tallLeft
        c = cells()
        compare(c.length, 4)
        near(c[0].height, H2 - 2 * g, "cell-0 full height")
        near(c[0].width, (W - 3 * g) / 2, "cell-0 width")
        for (let i = 1; i < 4; ++i) {
            near(c[i].x, c[0].x + c[0].width + g, c[i].objectName + " on the right")
            near(c[i].height, (H2 - 4 * g) / 3, c[i].objectName + " height")
            if (i > 1) near(c[i].y, c[i - 1].y + c[i - 1].height + g, c[i].objectName + " stacked")
        }
    }

    function test_cellPageDigitsFollowVesselAndUnits() {
        showView("shipped-big")
        const page = makeCells()
        const c0 = H.byName(page, "cell-0"), c1 = H.byName(page, "cell-1")
        compare(c0.fieldLabel, "Depth")
        compare(c1.fieldLabel, "SOG")
        compare(c0.formatted, "--")
        fixture.setVessel(3 * 0.3048, 0)
        compare(c0.formatted, "3.0")
        compare(c0.unit, "ft")
        fixture.settings.depthUnit = "m"
        compare(c0.formatted, "0.9")
        compare(c0.unit, "m")
        compare(c1.unit, "kn")
    }

    function test_cellEditingTapsEmitIndex() {
        showView("shipped-big")
        const page = makeCells({ rightInset: 80 })
        const tapped = spy(page, "cellTapped"), plain = spy(page, "plainTap")
        const c1 = H.byName(page, "cell-1")
        mouseClick(c1)
        compare(tapped.count, 0)
        compare(plain.count, 1, "a cell tap while not editing is a plain tap")
        page.editing = true
        verify(c1.background.border.width >= 2, "outlined")
        mouseClick(c1)
        compare(tapped.count, 1)
        compare(tapped.signalArguments[0][0], 1)
        compare(plain.count, 1)
        page.editing = false
        mouseClick(page, page.width - 40, page.height / 2) // the background under the strip
        compare(plain.count, 2)
    }

    // The QML faces of Tilings.h and favoriteCapacity.
    function test_layoutsAndCapacityForQml() {
        const g = Layouts.gallery()
        compare(g.length, 72)
        compare(g[0].cells, 1)
        compare(g[0].rects, Layouts.rects(g[0].key))
        verify(g.every((e, i) => i === 0 || e.cells >= g[i - 1].cells), "ordered by cell count")
        compare(Layouts.rects(twoColumns), [{ x: 0, y: 0, w: 0.5, h: 1 }, { x: 0.5, y: 0, w: 0.5, h: 1 }])
        compare(Layouts.rects("not a layout"), [])
        compare(PanelMath.favoriteCapacity(110), 4)
        compare(PanelMath.favoriteCapacity(40), 0)
    }

    // The charts line tells "nothing installed" from "installed but refused" (the About page lists
    // refusals with reasons).
    Component { id: splashComp; Splash {} }
    QtObject {
        id: appInfoStub
        property string appVersion: "0.1.0"
        property var packsInUse: []
        property var packNotices: []
        property var dataNotices: []
        property bool bcInstalled: false
        property var packModes: ({})
        property var packs: []
        property string daemonVersion: ""
        property string setVersion: ""
    }
    function test_aboutShowsSetVersion() {
        appInfoStub.setVersion = "0.1.0"
        const about = createTemporaryObject(aboutPageComp, testCase, { width: 1024, height: 600, appInfo: appInfoStub })
        compare(H.byName(about, "aboutSet").text, "Set: cheekymarine 0.1.0")
    }
    function test_aboutShowsNoSet() {
        appInfoStub.setVersion = ""
        const about = createTemporaryObject(aboutPageComp, testCase, { width: 1024, height: 600, appInfo: appInfoStub })
        compare(H.byName(about, "aboutSet").text, "Set: none (not installed from a set)")
    }
    readonly property string chsNotice:
        "This product was made by the CheekyMarine project and contains intellectual property of the Canadian Hydrographic Service (CHS) of the Department of Fisheries and Oceans.\n\n"
        + "This product does not meet the requirements of the Navigation Safety Regulations, 2020 under the Canada Shipping Act, 2001. Charts and publications issued by or on the authority of CHS must be used to meet the requirements of those regulations.\n\n"
        + "The copyright in the data are and remain the property of His Majesty the King in Right of Canada and shall not be sold, licensed, leased, assigned or given to a third party.\n\n"
        + "The incorporation of CHS data in this product does not constitute an endorsement or an approval of this product by the Canadian Hydrographic Service, the Department of Fisheries and Oceans or His Majesty the King in Right of Canada."
    function test_aboutShowsDataNotices() {
        appInfoStub.dataNotices = chsNotice.split("\n\n") // paragraphs, as the controller gives them
        const about = createTemporaryObject(aboutPageComp, testCase, { width: 1024, height: 600, appInfo: appInfoStub })
        const t = H.byName(about, "dataNotices")
        verify(t, "dataNotices item")
        for (const para of chsNotice.split("\n\n"))
            verify(t.text.indexOf(para) >= 0, "missing: " + para)
        appInfoStub.dataNotices = []
    }
    function test_aboutHidesSectionWhenEmpty() {
        appInfoStub.dataNotices = []
        const about = createTemporaryObject(aboutPageComp, testCase, { width: 1024, height: 600, appInfo: appInfoStub })
        verify(H.byName(about, "dataNotices") === null || !H.byName(about, "dataNotices").visible)
    }
    function test_splashBcLineFollowsNoticeSetting() {
        const line = "BC: not for navigation. See About for the CHS notice."
        appInfoStub.packs = []
        appInfoStub.packsInUse = packs("charts", 2, "")
        appInfoStub.dataNotices = [chsNotice]
        appInfoStub.bcInstalled = false // data notices alone (an ETOPO-only pack) do not make the BC line
        let splash = createTemporaryObject(splashComp, testCase, { width: 1024, height: 600, appInfo: appInfoStub })
        compare(H.byName(splash, "splashNotice").text, "")
        appInfoStub.bcInstalled = true
        splash = createTemporaryObject(splashComp, testCase, { width: 1024, height: 600, appInfo: appInfoStub })
        compare(H.byName(splash, "splashNotice").text, line)
        splash = createTemporaryObject(splashComp, testCase, { width: 1024, height: 600, appInfo: appInfoStub, noticeShown: false })
        compare(H.byName(splash, "splashNotice").text, "")
        appInfoStub.packsInUse = packs("charts", 2, "charts notice")
        splash = createTemporaryObject(splashComp, testCase, { width: 1024, height: 600, appInfo: appInfoStub })
        compare(H.byName(splash, "splashNotice").text, "charts notice\n" + line)
        appInfoStub.bcInstalled = false
        splash = createTemporaryObject(splashComp, testCase, { width: 1024, height: 600, appInfo: appInfoStub })
        compare(H.byName(splash, "splashNotice").text, "charts notice")
        appInfoStub.dataNotices = []
        appInfoStub.packsInUse = packs("charts", 2, "")
        splash = createTemporaryObject(splashComp, testCase, { width: 1024, height: 600, appInfo: appInfoStub })
        compare(H.byName(splash, "splashNotice").text, "")
    }
    function test_splashChartsLine_data() {
        const ok = { kind: "charts", region: "puget-north", version: "1.0.0", notice: "", refused: "", inUse: true }
        const bad = { kind: "charts", region: "puget-north", version: "2.0.0", notice: "", refused: "styles/nav-day.json: bad", inUse: false }
        const bathy = { kind: "bathy", region: "puget-north", version: "1.0.0", notice: "", refused: "", inUse: false }
        return [
            { tag: "in use", charts: ok, packs: [ok, bad], want: "Charts: single, puget-north 1.0.0" },
            { tag: "all refused", charts: ({}), packs: [bad, bathy], want: "Charts pack refused: see Settings, About" },
            { tag: "none", charts: ({}), packs: [bathy], want: "No charts pack installed" },
            { tag: "no packs", charts: ({}), packs: [], want: "No charts pack installed" }
        ]
    }
    function test_splashChartsLine(data) {
        appInfoStub.packNotices = []
        appInfoStub.packsInUse = data.charts.kind !== undefined ? [data.charts] : []
        appInfoStub.packs = data.packs
        const splash = createTemporaryObject(splashComp, testCase, { width: 1024, height: 600, appInfo: appInfoStub })
        compare(H.byName(splash, "splashCharts").text, data.want)
    }
    // The same for the fishing chart: a refused bathy pack is not "not installed".
    function test_splashBathyLine_data() {
        const ok = { kind: "bathy", region: "puget-north", version: "1.0.0", notice: "", refused: "", inUse: true }
        const bad = { kind: "bathy", region: "puget-north", version: "2.0.0", notice: "", refused: "styles/fish-day.json: bad", inUse: false }
        const charts = { kind: "charts", region: "puget-north", version: "1.0.0", notice: "", refused: "", inUse: true }
        return [
            { tag: "in use", bathy: ok, packs: [charts, ok, bad], want: "Bathy: single, puget-north 1.0.0" },
            { tag: "refused", bathy: ({}), packs: [charts, bad], want: "Bathy pack refused: see Settings, About" },
            { tag: "none", bathy: ({}), packs: [charts], want: "No fishing chart installed" }
        ]
    }
    function test_splashBathyLine(data) {
        appInfoStub.packNotices = []
        appInfoStub.packsInUse = data.bathy.kind !== undefined ? [data.bathy] : []
        appInfoStub.packs = data.packs
        const splash = createTemporaryObject(splashComp, testCase, { width: 1024, height: 600, appInfo: appInfoStub })
        compare(H.byName(splash, "splashBathy").text, data.want)
    }

    function packs(kind, n, notice) {
        return Array.from({ length: n }, (_, i) => ({ kind: kind, region: "r" + i, version: i === 2 ? "1.10.0" : "1.9.0",
                                                      notice: i === 0 ? notice : "", refused: "", inUse: true }))
    }
    function test_splashSeveralPacks() {
        appInfoStub.packNotices = []
        appInfoStub.packs = []
        appInfoStub.packsInUse = packs("charts", 6, "").concat(packs("bathy", 6, ""))
        appInfoStub.packModes = { charts: "merged", bathy: "merged-stale" }
        const splash = createTemporaryObject(splashComp, testCase, { width: 1024, height: 600, appInfo: appInfoStub })
        compare(H.byName(splash, "splashCharts").text, "Charts: merged, 6 packs, 1.10.0")
        compare(H.byName(splash, "splashBathy").text, "Bathy: merged, 6 packs, 1.10.0")
        appInfoStub.packModes = ({})
    }
    readonly property var twoNotices: [
        "Charts: san-juan shows 1.0.0, 1.1.0 is installed. Run sudo cheekymarine install again.",
        "Bathy: merged files are missing or damaged. Showing sound-central only; other areas have no depth. Run sudo cheekymarine install again."]
    function test_splashShowsPackNotices() {
        appInfoStub.packs = []
        appInfoStub.packsInUse = packs("charts", 2, "charts notice")
        appInfoStub.packNotices = twoNotices
        let splash = createTemporaryObject(splashComp, testCase, { width: 1024, height: 600, appInfo: appInfoStub })
        compare(H.byName(splash, "splashNotice").text, "charts notice\n" + twoNotices.join("\n"))
        appInfoStub.packsInUse = packs("charts", 2, "")
        splash = createTemporaryObject(splashComp, testCase, { width: 1024, height: 600, appInfo: appInfoStub })
        compare(H.byName(splash, "splashNotice").text, twoNotices.join("\n"))
        appInfoStub.packNotices = []
    }
    function test_splashPackNoticesIgnoreChartNoticeSetting() {
        appInfoStub.packs = []
        appInfoStub.packsInUse = packs("charts", 2, "charts notice")
        appInfoStub.packNotices = twoNotices
        const splash = createTemporaryObject(splashComp, testCase, { width: 1024, height: 600, appInfo: appInfoStub, noticeShown: false })
        compare(H.byName(splash, "splashNotice").text, twoNotices.join("\n"))
        verify(H.byName(splash, "splashNotice").visible)
        appInfoStub.packNotices = []
    }
    function test_splashSingleSaysSingle() {
        appInfoStub.packNotices = []
        appInfoStub.packs = []
        appInfoStub.packsInUse = [{ kind: "charts", region: "a", version: "1.0.0", notice: "", onDisk: true },
                                  { kind: "bathy", region: "sound-central", version: "1.2.0", notice: "", onDisk: true }]
        appInfoStub.packModes = { charts: "single", bathy: "single-fallback" }
        const splash = createTemporaryObject(splashComp, testCase, { width: 1024, height: 600, appInfo: appInfoStub })
        compare(H.byName(splash, "splashCharts").text, "Charts: single, a 1.0.0")
        compare(H.byName(splash, "splashBathy").text, "Bathy: single, sound-central 1.2.0")
        appInfoStub.packModes = ({})
    }
    // A gone merged member has no notice: the disclaimer comes from the first charts pack on disk that has one.
    function test_splashDisclaimerSkipsGoneMember() {
        appInfoStub.packNotices = []
        appInfoStub.packs = []
        appInfoStub.packsInUse = [{ kind: "charts", region: "a", version: "1.0.0", notice: "", onDisk: false },
                                  { kind: "charts", region: "b", version: "1.0.0", notice: "", onDisk: true },
                                  { kind: "charts", region: "c", version: "1.0.0", notice: "charts notice", onDisk: true }]
        appInfoStub.packModes = { charts: "merged" }
        const splash = createTemporaryObject(splashComp, testCase, { width: 1024, height: 600, appInfo: appInfoStub })
        compare(H.byName(splash, "splashNotice").text, "charts notice")
        appInfoStub.packModes = ({})
    }
    function test_aboutShowsPackNotices() {
        appInfoStub.packNotices = twoNotices
        let about = createTemporaryObject(aboutPageComp, testCase, { width: 1024, height: 600, appInfo: appInfoStub })
        const lines = H.findAll(about, o => o.objectName === "aboutPackNotice").reverse() // findAll visits last first
        compare(lines.map(l => l.text), twoNotices)
        appInfoStub.packNotices = []
        about = createTemporaryObject(aboutPageComp, testCase, { width: 1024, height: 600, appInfo: appInfoStub })
        compare(H.findAll(about, o => o.objectName === "aboutPackNotice").length, 0)
    }
    function test_aboutShowsModes() {
        appInfoStub.packs = []
        appInfoStub.packsInUse = [{ kind: "charts", region: "a", version: "1.0.0", notice: "", onDisk: true },
                                  { kind: "charts", region: "b", version: "1.1.0", notice: "", onDisk: false },
                                  { kind: "bathy", region: "a", version: "1.0.0", notice: "", onDisk: true }]
        appInfoStub.packModes = { charts: "merged-stale", bathy: "single-fallback" }
        const about = createTemporaryObject(aboutPageComp, testCase, { width: 1024, height: 600, appInfo: appInfoStub })
        compare(H.findAll(about, o => o.objectName === "aboutPackMode").reverse().map(l => l.text),
                ["Charts: merged", "Bathy: single"])
        compare(H.findAll(about, o => o.objectName === "aboutPackLine").reverse().map(l => l.text),
                ["charts a 1.0.0", "charts b 1.1.0 (pack removed)", "bathy a 1.0.0"])
        appInfoStub.packModes = { charts: "merged", bathy: "single" }
        compare(H.findAll(about, o => o.objectName === "aboutPackMode").reverse().map(l => l.text),
                ["Charts: merged", "Bathy: single"])
        appInfoStub.packModes = ({})
        appInfoStub.packsInUse = []
    }
    function test_aboutListsEveryPack() {
        appInfoStub.packs = []
        appInfoStub.packsInUse = packs("charts", 6, "").concat(packs("bathy", 6, ""))
        const about = createTemporaryObject(aboutPageComp, testCase, { width: 1024, height: 600, appInfo: appInfoStub })
        const lines = H.findAll(about, o => o.objectName === "aboutPackLine").reverse() // findAll visits last first
        compare(lines.length, 12)
        compare(lines[0].text, "charts r0 1.9.0")
        compare(lines[11].text, "bathy r5 1.9.0")
    }
    function test_aboutNoPacks() {
        appInfoStub.packs = []
        appInfoStub.packsInUse = []
        const about = createTemporaryObject(aboutPageComp, testCase, { width: 1024, height: 600, appInfo: appInfoStub })
        compare(H.findAll(about, o => o.objectName === "aboutPackLine").length, 0)
    }

    function test_noDataBanner() {
        const banner = createTemporaryObject(bannerComp, testCase, { width: 1000, live: false })
        verify(banner.visible)
        compare(banner.text, "No data from N2K")
        banner.schemaMismatch = true
        compare(banner.text, "Daemon too new or too old")
        banner.live = true
        verify(!banner.visible)
    }

    // The digit ratio is measured on the loaded bold face, not a fallback or a synthesized bold.
    FontMetrics { id: boldMetrics; font.family: Units.fontFamily; font.bold: true; font.pixelSize: 200 }
    function test_digitRatioMeasuredOnLoadedFonts() {
        compare(Units.regularFont.status, FontLoader.Ready)
        compare(Units.boldFont.status, FontLoader.Ready)
        verify(Units.fontsReady)
        compare(Units.boldFont.name, Units.fontFamily) // one family: Bold is its bold face
        fuzzyCompare(Units.digitRatio, boldMetrics.tightBoundingRect("8").height / 200, 1e-9)
        verify(Units.digitRatio > 0.68 && Units.digitRatio < 0.75, "Noto Sans Bold 8 is about 0.71 em: " + Units.digitRatio)
    }

    // Width per mm of digit height, on the same face; a two-line text takes its wider line.
    function test_textWidthPerDigitMm() {
        const per = text => boldMetrics.advanceWidth(text) / (200 * Units.digitRatio)
        fuzzyCompare(Units.textWidthPerDigitMm("9999.9"), per("9999.9"), 1e-9)
        verify(Units.textWidthPerDigitMm("9999.9") > Units.textWidthPerDigitMm("99.9"))
        fuzzyCompare(Units.textWidthPerDigitMm("89°59.999'N\n122°59.999'W"), per("122°59.999'W"), 1e-9)
        compare(Units.digitMm, undefined)
        compare(Units.slotDigitMm, undefined)
    }

    // A slot's "8" is drawn at its digit height in mm (95 to 110 %), at both panel sizes.
    function test_slotDigitHeight_data() {
        let out = []
        for (const s of H.sizes())
            for (const mm of [8, 14, 25])
                out.push({ tag: s.tag + " " + mm + " mm", w: s.w, h: s.h, diagIn: s.diagIn, mm: mm })
        return out
    }
    function test_slotDigitHeight(data) {
        Units.windowWidth = data.w
        Units.windowHeight = data.h
        Units.diagonalIn = data.diagIn
        const want = Units.mm(data.mm)
        const slot = createTemporaryObject(slotComp, testCase, {
            x: 20, y: 20, slotId: "TL", on: true, field: "depth", fieldLabel: "Depth", sizeMm: data.mm,
            formatted: "8", unit: "ft", widestSample: "9999" })
        verify(H.byName(slot, "slotValue"))
        compare(slot.drawnMm, data.mm)
        waitForRendering(slot)
        const rows = inkRows(slot)
        verify(rows >= want * 0.95, "8 is " + rows + " px tall, want " + want * 0.95)
        verify(rows <= want * 1.1, "8 is " + rows + " px tall, want about " + want)
    }

    function makeSettings() {
        const page = createTemporaryObject(settingsComp, testCase, { width: 1200, height: 800, settings: fixture.settings })
        verify(page, "SettingsPage")
        return page
    }
    // Scrolls every Flickable above `item` so the item is on screen, then clicks it.
    function tap(item) {
        reveal(item)
        mouseClick(item)
    }
    function reveal(item) {
        verify(item, "nothing to tap")
        for (let a = item.parent; a; a = a.parent) {
            if (a.contentItem !== undefined && a.contentY !== undefined) {
                const p = item.mapToItem(a, 0, 0)
                if (p.y < 0 || p.y + item.height > a.height)
                    a.contentY = Math.max(0, Math.min(a.contentHeight - a.height, a.contentY + p.y - Units.mm(2)))
            }
        }
    }
    function pick(page, row, choice) {
        tap(H.byName(page, row))
        waitForRendering(H.byName(page, "settingsList")) // the list lays out on the next frame
        tap(H.byName(page, "choice-" + choice))
    }

    function test_settingsConstructs_data() { return H.sizes() }
    function test_settingsConstructs(data) {
        Units.windowWidth = data.w
        Units.windowHeight = data.h
        Units.diagonalIn = data.diagIn
        const page = createTemporaryObject(settingsComp, testCase, { width: data.w - Units.mm(17), height: data.h, settings: fixture.settings })
        verify(page, "SettingsPage")
        H.checkBigButtons(testCase, Units, page)
        verify(H.byName(page, "aboutButton"))
        compare(H.byName(page, "editOverlaysButton"), null)
        compare(H.byName(page, "row-touchLock"), null)
    }

    // ---- account section and phone tracks (account sync) ----
    QtObject {
        id: accountStub
        property string state: "signedOut"
        property string email: ""
        property string userCode: ""
        property string verificationUrl: ""
        property string message: ""
        property int signIns: 0
        property int cancels: 0
        property int signOuts: 0
        function signIn() { signIns++ }
        function cancelSignIn() { cancels++ }
        function signOut() { signOuts++; state = "signedOut" }
    }
    QtObject {
        id: syncStub
        property string status: "Last sync: 2:20 PM"
        property int pending: 0
        property bool running: false
        property var phoneSummary: ({ count: 0, firstMs: 0, lastMs: 0 })
        property int syncs: 0
        function syncNow() { syncs++ }
        function pendingForSignOut() { return pending }
    }
    function makeAccountSettings(w, h) {
        accountStub.state = "signedOut"
        accountStub.message = ""
        accountStub.signOuts = 0
        syncStub.pending = 0
        const page = createTemporaryObject(settingsComp, testCase,
            { width: w || 1200, height: h || 800, settings: fixture.settings, account: accountStub, sync: syncStub })
        verify(page, "SettingsPage")
        return page
    }
    function shown(page, name) {
        const it = H.byName(page, name)
        return it !== null && it.visible
    }

    function test_accountStates() {
        const page = makeAccountSettings()
        verify(shown(page, "accountHeader"))
        compare(H.byName(page, "accountHeader").text, "Account")
        // signed out: Sign in, and the message only when there is one
        verify(shown(page, "accountSignIn"))
        verify(!shown(page, "accountMessage"))
        verify(!shown(page, "accountCode"))
        verify(!shown(page, "accountSignOut"))
        accountStub.message = "Account sign-in is not set up in this build."
        verify(shown(page, "accountMessage"))
        compare(H.byName(page, "accountMessage").text, "Account sign-in is not set up in this build.")
        tap(H.byName(page, "accountSignIn"))
        compare(accountStub.signIns, 1)
        // waiting for the code
        accountStub.state = "waitingForCode"
        accountStub.verificationUrl = "https://www.google.com/device"
        accountStub.userCode = "ABCD-EFGH"
        verify(!shown(page, "accountSignIn"))
        compare(H.byName(page, "accountGoTo").text, "Scan, or go to https://www.google.com/device, and enter")
        compare(H.byName(page, "accountCode").text, "ABCD-EFGH")
        // a QR code of the address, so the phone need not type it; at least 25 mm across
        const qr = H.byName(page, "accountQr")
        verify(shown(page, "accountQr"))
        compare(qr.text, "https://www.google.com/device")
        verify(qr.modules >= 21)
        verify(qr.width >= Units.mm(25) - 1 && qr.height === qr.width)
        // drawn to scale: every module is its cell size within 1 px, and modules tile with no gap or overlap
        // (the Canvas draws module i from edge(i) to edge(i + 1); grabImage does not see Canvas paint offscreen)
        const cell = qr.width / (qr.modules + 8)
        compare(qr.edge(-4), 0)
        compare(qr.edge(qr.modules + 4), Math.round(qr.width))
        for (let i = -4; i < qr.modules + 4; ++i)
            verify(Math.abs(qr.edge(i + 1) - qr.edge(i) - cell) <= 1, "module " + i)
        // 8 mm cap height: the font is at least 8 mm / 0.7 tall
        verify(H.byName(page, "accountCode").font.pixelSize >= Units.mm(8) / 0.7 - 1)
        tap(H.byName(page, "accountCancel"))
        compare(accountStub.cancels, 1)
        // signed in
        accountStub.state = "signedIn"
        accountStub.email = "jeremy@example.com"
        verify(!shown(page, "accountCode"))
        compare(H.byName(page, "accountSignedInAs").text, "Signed in as jeremy@example.com")
        compare(H.byName(page, "accountStatus").text, "Last sync: 2:20 PM")
        verify(!shown(page, "accountPending")) // nothing waiting
        syncStub.pending = 3
        verify(shown(page, "accountPending"))
        compare(H.byName(page, "accountPending").text, "3 items waiting")
        syncStub.pending = 1
        compare(H.byName(page, "accountPending").text, "1 item waiting")
        tap(H.byName(page, "accountSyncNow"))
        compare(syncStub.syncs, 1)
        syncStub.pending = 0
    }

    function test_accountControlsKeepTheFloor_data() { return H.sizes() }
    function test_accountControlsKeepTheFloor(data) {
        Units.windowWidth = data.w
        Units.windowHeight = data.h
        Units.diagonalIn = data.diagIn
        for (const st of ["signedOut", "waitingForCode", "signedIn"]) {
            const page = makeAccountSettings(data.w - Units.mm(17), data.h)
            accountStub.state = st
            H.checkBigButtons(testCase, Units, page)
            const section = H.byName(page, "accountSection")
            verify(section.visible)
            const buttons = H.findAll(section, it => it.isBigButton === true && it.visible)
            verify(buttons.length >= 1, st)
        }
    }

    function test_signOutConfirm() {
        const page = makeAccountSettings()
        accountStub.state = "signedIn"
        accountStub.email = "jeremy@example.com"
        // nothing waiting: signs out at once, no confirm
        syncStub.pending = 0
        tap(H.byName(page, "accountSignOut"))
        compare(accountStub.signOuts, 1)
        verify(!shown(page, "signOutConfirm"))
        // 3 waiting: asks first
        accountStub.state = "signedIn"
        syncStub.pending = 3
        tap(H.byName(page, "accountSignOut"))
        verify(shown(page, "signOutConfirm"))
        compare(H.byName(page, "signOutConfirmText").text, "3 items haven't synced yet. Sign out anyway?")
        compare(accountStub.signOuts, 1)
        tap(H.byName(page, "signOutConfirmNo"))
        verify(!shown(page, "signOutConfirm"))
        compare(accountStub.signOuts, 1)
        // one waiting: singular, and Sign out goes through
        syncStub.pending = 1
        tap(H.byName(page, "accountSignOut"))
        compare(H.byName(page, "signOutConfirmText").text, "1 item hasn't synced yet. Sign out anyway?")
        tap(H.byName(page, "signOutConfirmYes"))
        compare(accountStub.signOuts, 2)
        verify(!shown(page, "signOutConfirm"))
        syncStub.pending = 0
    }

    function test_accountProjectLongPress() {
        const page = makeAccountSettings()
        fixture.settings.accountProject = "wa-creel"
        verify(!shown(page, "settingsList"))
        reveal(H.byName(page, "accountHeader"))
        mouseClick(H.byName(page, "accountHeader")) // a tap does not open it
        verify(!shown(page, "settingsList"))
        mousePress(H.byName(page, "accountHeader"))
        wait(1200)
        mouseRelease(H.byName(page, "accountHeader"))
        verify(shown(page, "settingsList"))
        tap(H.byName(page, "choice-wa-creel-staging"))
        compare(fixture.settings.accountProject, "wa-creel-staging")
        fixture.settings.accountProject = "wa-creel"
    }

    function test_accountHiddenWithoutASession() {
        const page = createTemporaryObject(settingsComp, testCase, { width: 1200, height: 800, settings: fixture.settings })
        verify(!shown(page, "accountSection"))
    }

    function test_phoneTracksRow() {
        const page = createTemporaryObject(tracksComp, testCase,
            { width: 1200, height: 800, tracks: fixture.tracksController, settings: fixture.settings, sync: syncStub })
        verify(page, "TracksPage")
        syncStub.phoneSummary = ({ count: 0, firstMs: 0, lastMs: 0 })
        verify(!shown(page, "phoneTracksRow"))
        syncStub.phoneSummary = ({ count: 1234, firstMs: new Date(2026, 11, 6, 14, 20).getTime(),
                                   lastMs: new Date(2026, 11, 6, 16, 5).getTime() })
        verify(shown(page, "phoneTracksRow"))
        const text = rowTexts(H.byName(page, "phoneTracksRow"))
        verify(text.indexOf("Phone tracks") >= 0, text)
        verify(text.indexOf("1234 points") >= 0, text)
        verify(text.indexOf("2:20 PM") >= 0 && text.indexOf("4:05 PM") >= 0, text)
        syncStub.phoneSummary = ({ count: 1, firstMs: new Date(2026, 11, 6, 14, 20).getTime(),
                                   lastMs: new Date(2026, 11, 6, 14, 20).getTime() })
        const one = rowTexts(H.byName(page, "phoneTracksRow"))
        verify(one.indexOf("1 point,") >= 0 && one.indexOf("1 points") < 0, one)
        // no Delete button on the phone row, and Show or Hide follows the setting
        compare(H.findAll(H.byName(page, "phoneTracksRow"), it => it.text === "Delete").length, 0)
        fixture.settings.phoneTracksVisible = true
        compare(H.byName(page, "phoneTracksToggle").text, "Hide")
        tap(H.byName(page, "phoneTracksToggle"))
        compare(fixture.settings.phoneTracksVisible, false)
        compare(H.byName(page, "phoneTracksToggle").text, "Show")
        fixture.settings.phoneTracksVisible = true
    }

    function test_lineToggles() {
        const page = makeSettings()
        const h = H.byName(page, "row-showHeadingLine")
        const c = H.byName(page, "row-showCogLine")
        compare(h.text, "Heading line: On")
        tap(h)
        compare(fixture.settings.showHeadingLine, false)
        compare(h.text, "Heading line: Off")
        compare(c.text, "COG line: On")
        tap(c)
        compare(fixture.settings.showCogLine, false)
        compare(c.text, "COG line: Off")
        tap(c)
        compare(fixture.settings.showCogLine, true)
    }

    function test_cogLineMinStepper() {
        const page = makeSettings()
        compare(fixture.settings.cogLineMin, 1)
        compare(H.byName(page, "row-cogLineMin").text, "COG line time: 1 min")
        tap(H.byName(page, "cogLineMinMinus"))
        compare(fixture.settings.cogLineMin, 1)
        for (let i = 0; i < 3; ++i) tap(H.byName(page, "cogLineMinPlus"))
        compare(fixture.settings.cogLineMin, 4)
        fixture.settings.cogLineMin = 60
        tap(H.byName(page, "cogLineMinPlus"))
        compare(fixture.settings.cogLineMin, 60)
        compare(H.byName(page, "row-cogLineMin").text, "COG line time: 60 min")
    }

    function test_cogLineMinHoldRepeats() {
        const page = makeSettings()
        const plus = H.byName(page, "cogLineMinPlus")
        tap(plus) // scroll into view
        compare(fixture.settings.cogLineMin, 2)
        mousePress(plus)
        tryVerify(() => fixture.settings.cogLineMin >= 4, 3000)
        mouseRelease(plus)
    }

    function test_trackLineTypeList() {
        const page = makeSettings()
        compare(H.byName(page, "row-trackLineType").text, "Track line: Dashed")
        pick(page, "row-trackLineType", "dotted")
        compare(fixture.settings.trackLineType, "dotted")
        compare(H.byName(page, "row-trackLineType").text, "Track line: Dotted")
        pick(page, "row-trackLineType", "dashdot")
        compare(H.byName(page, "row-trackLineType").text, "Track line: Dash-dot")
    }

    function test_trackColorSheet() {
        fixture.settings.trackColor = "#FF0000"
        const page = makeSettings()
        const sheet = H.byName(page, "trackColorSheet")
        verify(!sheet.visible)
        tap(H.byName(page, "row-trackColor"))
        verify(sheet.visible)
        waitForRendering(sheet)
        const hue = H.byName(page, "trackColorHue")
        verify(hue.height >= Units.mm(12) || hue.width >= Units.mm(12))
        // A drag previews live but writes the setting once, on release (each write is an fsync).
        const spy = createTemporaryQmlObject('import QtTest; SignalSpy { target: fixture.settings; signalName: "trackColorChanged" }', testCase)
        mousePress(hue, hue.width / 2, hue.height * 0.5)
        for (let i = 1; i <= 6; ++i) mouseMove(hue, hue.width / 2, hue.height * (0.5 + 0.03 * i))
        compare(spy.count, 0)
        compare(H.byName(page, "trackColorPreview").lineColor.toString() !== "#ff0000", true)
        mouseRelease(hue, hue.width / 2, hue.height * 0.7)
        compare(spy.count, 1)
        spy.destroy()
        verify(/^#[0-9a-fA-F]{6}$/.test(fixture.settings.trackColor), fixture.settings.trackColor)
        verify(fixture.settings.trackColor.toLowerCase() !== "#ff0000", "hue drag changed it")
        // A cancelled drag (the touch grab is lost) writes the last preview too.
        const area = H.byName(page, "trackColorHueArea")
        const before = fixture.settings.trackColor
        mousePress(hue, hue.width / 2, hue.height * 0.2)
        mouseMove(hue, hue.width / 2, hue.height * 0.3)
        area.visible = false // drops the grab: the area emits canceled
        area.visible = true
        compare(fixture.settings.trackColor.toLowerCase(), H.byName(page, "trackColorPreview").lineColor.toString())
        verify(fixture.settings.trackColor !== before, "cancel wrote the preview")
        mouseRelease(hue, hue.width / 2, hue.height * 0.3)
        const sv = H.byName(page, "trackColorSv")
        mousePress(sv, sv.width * 0.5, sv.height * 0.5)
        mouseRelease(sv, sv.width * 0.5, sv.height * 0.5)
        verify(/^#[0-9a-fA-F]{6}$/.test(fixture.settings.trackColor), fixture.settings.trackColor)
        compare(H.byName(page, "trackColorPreview").lineColor.toString(), fixture.settings.trackColor.toLowerCase())
        mouseClick(H.byName(page, "trackColorDefault"))
        compare(fixture.settings.trackColor, "#444444")
        mouseClick(H.byName(page, "trackColorDone"))
        verify(!sheet.visible)
    }

    function test_settingsInvalidDepthShowsReasonAndIsNotSaved() {
        const page = makeSettings()
        const deep = fixture.settings.deepM
        verify(fixture.settings.setDepths(1.8288, deep - 0.3048, deep)) // safety is deep minus 1 ft
        const before = fixture.settings.safetyM
        verify(!H.byName(page, "depthError").visible)
        tap(H.byName(page, "safetyPlus"))
        compare(fixture.settings.safetyM, before)
        verify(H.byName(page, "depthError").visible)
        compare(H.byName(page, "depthError").text, "Safety must be less than deep.")
        tap(H.byName(page, "safetyMinus"))
        verify(fixture.settings.safetyM < before)
        verify(!H.byName(page, "depthError").visible)
    }

    function test_settingsDepthStepFollowsUnit() {
        const page = makeSettings()
        compare(H.byName(page, "shallowValue").text, "6 ft")
        tap(H.byName(page, "shallowPlus"))
        compare(H.byName(page, "shallowValue").text, "7 ft")
        fuzzyCompare(fixture.settings.shallowM, 7 * 0.3048, 1e-6)
        pick(page, "row-depthUnit", "m")
        compare(fixture.settings.depthUnit, "m")
        verify(H.byName(page, "safetyValue").text.endsWith(" m"), H.byName(page, "safetyValue").text)
        const m0 = fixture.settings.deepM
        tap(H.byName(page, "deepPlus"))
        fuzzyCompare(fixture.settings.deepM, m0 + 0.5, 1e-6)
        pick(page, "row-depthUnit", "fm")
        verify(H.byName(page, "safetyValue").text.endsWith(" fm"))
        const f0 = fixture.settings.deepM
        tap(H.byName(page, "deepMinus"))
        fuzzyCompare(fixture.settings.deepM, f0 - 0.9144, 1e-6)
    }

    // At a limit a further step is refused, and the reason is worded in the page's depth unit.
    function test_settingsDepthLimits_data() {
        return [{ tag: "ft", unit: "ft", min: "2 ft", max: "197 ft" },
                { tag: "m", unit: "m", min: "0.5 m", max: "60.0 m" },
                { tag: "fm", unit: "fm", min: "0.3 fm", max: "32.8 fm" }]
    }
    function test_settingsDepthLimits(data) {
        const page = makeSettings()
        fixture.settings.depthUnit = data.unit
        verify(fixture.settings.setDepths(0.5, 1.0, 60.0))
        const error = H.byName(page, "depthError")
        tap(H.byName(page, "deepPlus"))
        compare(fixture.settings.deepM, 60.0)
        verify(error.visible)
        compare(error.text, "Depths must be at most " + data.max + ".")
        compare(H.byName(page, "deepValue").text, data.max)
        tap(H.byName(page, "deepMinus"))
        verify(!error.visible)
        tap(H.byName(page, "shallowMinus"))
        compare(fixture.settings.shallowM, 0.5)
        verify(error.visible)
        compare(error.text, "Depths must be at least " + data.min + ".")
        compare(H.byName(page, "shallowValue").text, data.min)
    }

    // A step that would pass a limit lands on it, so 60 m and 0.5 m are reachable in feet.
    function test_settingsDepthStepClampsToLimit() {
        const page = makeSettings()
        verify(fixture.settings.setDepths(2 * 0.3048, 3.048, 196 * 0.3048))
        compare(H.byName(page, "deepValue").text, "196 ft")
        tap(H.byName(page, "deepPlus"))
        compare(fixture.settings.deepM, 60.0)
        compare(H.byName(page, "deepValue").text, "197 ft")
        verify(!H.byName(page, "depthError").visible)
        tap(H.byName(page, "shallowMinus"))
        compare(fixture.settings.shallowM, 0.5)
        compare(H.byName(page, "shallowValue").text, "2 ft")
        verify(!H.byName(page, "depthError").visible)
    }

    // Switching units only changes the words: the stored metres stay, and ft to m to fm to ft
    // shows the same values again.
    function test_settingsDepthUnitRoundTrip() {
        const page = makeSettings()
        const texts = () => ["shallowValue", "safetyValue", "deepValue"].map(n => H.byName(page, n).text)
        compare(texts(), ["6 ft", "10 ft", "30 ft"])
        pick(page, "row-depthUnit", "m")
        compare(texts(), ["1.8 m", "3.0 m", "9.1 m"])
        pick(page, "row-depthUnit", "fm")
        compare(texts(), ["1.0 fm", "1.7 fm", "5.0 fm"])
        pick(page, "row-depthUnit", "ft")
        compare(texts(), ["6 ft", "10 ft", "30 ft"])
        compare([fixture.settings.shallowM, fixture.settings.safetyM, fixture.settings.deepM], [1.8288, 3.048, 9.144])
    }

    function test_settingsChoiceRows_data() {
        return [
            { row: "row-speedUnit", choice: "kmh", key: "speedUnit", want: "kmh" },
            { row: "row-tempUnit", choice: "C", key: "tempUnit", want: "C" },
            { row: "row-orientation", choice: "north", key: "orientation", want: "north" },
            { row: "row-orientation", choice: "course", key: "orientation", want: "course" },
            { row: "row-paletteMode", choice: "night", key: "paletteMode", want: "night" },
            { row: "row-tabBarHide", choice: "15", key: "tabBarHideS", want: 15,
              labels: ["Off", "5 s", "8 s", "15 s", "30 s"], rowText: "Hide tab bar after: 15 s" },
            { row: "row-tabBarHide", choice: "0", key: "tabBarHideS", want: 0 },
            { row: "row-trackInterval", choice: "30", key: "trackIntervalS", want: 30 },
            { row: "row-trackDistance", choice: "25", key: "trackMinDistanceM", want: 25 }
        ]
    }
    function test_settingsChoiceRows(data) {
        const page = makeSettings()
        if (data.labels) {
            tap(H.byName(page, data.row))
            const list = H.byName(page, "settingsList")
            compare(list.choices.map(c => c.label), data.labels)
            mouseClick(H.byName(page, "listDone"))
        }
        pick(page, data.row, data.choice)
        compare(fixture.settings[data.key], data.want)
        verify(!H.byName(page, "settingsList").visible)
        if (data.rowText) compare(H.byName(page, data.row).text, data.rowText)
    }

    function test_settingsOffsetToggleAndDiagonal() {
        const page = makeSettings()
        const on = fixture.settings.applyDepthOffset
        tap(H.byName(page, "row-applyOffset"))
        compare(fixture.settings.applyDepthOffset, !on)
        compare(H.byName(page, "diagonalValue").text, "10.1 in")
        tap(H.byName(page, "diagonalPlus"))
        compare(fixture.settings.panelDiagonalIn, 10.2)
        tap(H.byName(page, "diagonalMinus"))
        tap(H.byName(page, "diagonalMinus"))
        compare(fixture.settings.panelDiagonalIn, 10.0)
        fixture.settings.panelDiagonalIn = 7.0
        tap(H.byName(page, "diagonalMinus"))
        compare(fixture.settings.panelDiagonalIn, 7.0)
        fixture.settings.panelDiagonalIn = 15.0
        tap(H.byName(page, "diagonalPlus"))
        compare(fixture.settings.panelDiagonalIn, 15.0)
    }

    function test_settingsChartNoticeToggle() {
        const page = makeSettings()
        const row = H.byName(page, "row-chartNotice")
        verify(row, "row-chartNotice")
        compare(row.text, "Chart notice: On")
        tap(row)
        verify(!fixture.settings.showChartNotice)
        compare(row.text, "Chart notice: Off")
        tap(row)
        verify(fixture.settings.showChartNotice)
        compare(row.text, "Chart notice: On")
        const hide = H.byName(page, "row-tabBarHide")
        const kids = hide.parent.children
        let i = 0
        while (kids[i] !== hide) ++i
        compare(kids[i + 1], row, "right after the Hide tab bar row")
    }

    // The Full screen row: reads the window's live visibility and switches it in and out.
    Component {
        id: windowStubComp
        QtObject {
            property int visibility: Window.FullScreen
            function showFullScreen() { visibility = Window.FullScreen }
            function showNormal() { visibility = Window.Windowed }
        }
    }
    function makeFullscreenSettings(win) {
        const page = createTemporaryObject(settingsComp, testCase, { width: 1200, height: 800, settings: fixture.settings, window: win })
        verify(page, "SettingsPage")
        return page
    }

    function test_settingsFullscreenToggle() {
        const win = createTemporaryObject(windowStubComp, testCase)
        const page = makeFullscreenSettings(win)
        const row = H.byName(page, "row-fullscreen")
        verify(row, "row-fullscreen")
        verify(row.visible)
        compare(row.text, "Full screen: On")
        tap(row)
        compare(win.visibility, Window.Windowed)
        compare(row.text, "Full screen: Off")
        tap(row)
        compare(win.visibility, Window.FullScreen)
        compare(row.text, "Full screen: On")
        const notice = H.byName(page, "row-chartNotice")
        const kids = notice.parent.children
        let i = 0
        while (kids[i] !== notice) ++i
        compare(kids[i + 1], row, "right after the Chart notice row")
    }

    // A drag or the desktop takes the window out of full screen: the row follows at once.
    function test_settingsFullscreenFollowsWindow() {
        const win = createTemporaryObject(windowStubComp, testCase)
        const page = makeFullscreenSettings(win)
        const row = H.byName(page, "row-fullscreen")
        verify(row, "row-fullscreen")
        win.visibility = Window.Maximized
        compare(row.text, "Full screen: Off")
        tap(row)
        compare(win.visibility, Window.FullScreen)
        compare(row.text, "Full screen: On")
        win.visibility = Window.Windowed
        compare(row.text, "Full screen: Off")
    }

    function test_settingsFullscreenHiddenWithoutWindow() {
        const page = makeSettings()
        const row = H.byName(page, "row-fullscreen")
        verify(!row || !row.visible, "no row without a window")
    }

    // The Fishing call block (spec 6.7): last check, the call's time, Update now with its result
    // line, and the base URL behind the keyboard.
    QtObject {
        id: callFetcherStub
        property string lastResult: "No change"
        property var lastCheck: new Date(2026, 9, 25, 16, 7)
        property int updates: 0
        property bool busy: false
        function updateNow() { updates++ }
    }
    QtObject {
        id: callInfoStub
        property var generated: new Date(2026, 9, 25, 15, 39)
    }
    function resetCallStubs() {
        callFetcherStub.lastResult = "No change"
        callFetcherStub.lastCheck = new Date(2026, 9, 25, 16, 7)
        callFetcherStub.updates = 0
        callFetcherStub.busy = false
        callInfoStub.generated = new Date(2026, 9, 25, 15, 39)
        fixture.settings.callBaseUrl = "https://wa-creel.jeremyveleber.com"
    }
    function test_settingsCallBlock() {
        resetCallStubs()
        const page = createTemporaryObject(settingsComp, testCase,
                                           { width: 1200, height: 800, settings: fixture.settings,
                                             call: callInfoStub, fetcher: callFetcherStub })
        verify(page, "SettingsPage")
        verify(H.findAll(page, it => it.text === "Fishing call" && it.visible).length === 1, "the block title")
        compare(H.byName(page, "callLastCheck").text, "Last check: Oct 25 4:07 PM")
        compare(H.byName(page, "callGenerated").text, "Call from: Oct 25 3:39 PM")
        compare(H.byName(page, "callResult").text, "No change")
        callFetcherStub.lastCheck = new Date(2026, 9, 25, 0, 30)
        callInfoStub.generated = new Date(2026, 9, 25, 12, 30)
        compare(H.byName(page, "callLastCheck").text, "Last check: Oct 25 12:30 AM")
        compare(H.byName(page, "callGenerated").text, "Call from: Oct 25 12:30 PM")
        callFetcherStub.lastCheck = new Date(2026, 9, 25, 16, 7)
        callInfoStub.generated = new Date(2026, 9, 25, 15, 39)
        callFetcherStub.lastResult = "Could not reach wa-creel"
        compare(H.byName(page, "callResult").text, "Could not reach wa-creel")

        tap(H.byName(page, "callUpdateNow"))
        compare(callFetcherStub.updates, 1)

        const row = H.byName(page, "row-callBaseUrl")
        compare(row.text, "Base URL: https://wa-creel.jeremyveleber.com")
        tap(row)
        const kb = H.byName(page, "keyboard")
        verify(kb.visible, "the keyboard")
        compare(kb.title, "Base URL")
        compare(kb.text, "https://wa-creel.jeremyveleber.com")
        kb.text = "http://10.0.0.5"
        mouseClick(H.byName(kb, "key-done"))
        verify(!kb.visible)
        compare(fixture.settings.callBaseUrl, "http://10.0.0.5")
        compare(row.text, "Base URL: http://10.0.0.5")
    }
    function test_callCheckingShowsAndBlocks() {
        resetCallStubs()
        const page = createTemporaryObject(settingsComp, testCase,
                                           { width: 1200, height: 800, settings: fixture.settings,
                                             call: callInfoStub, fetcher: callFetcherStub })
        const btn = H.byName(page, "callUpdateNow")
        compare(btn.text, "Update now")
        verify(btn.enabled)
        callFetcherStub.busy = true
        compare(btn.text, "Checking...")
        verify(!btn.enabled, "no taps while a check runs")
        tap(btn)
        compare(callFetcherStub.updates, 0)
        callFetcherStub.busy = false
        compare(btn.text, "Update now")
        verify(btn.enabled)
    }
    function test_callBaseUrlRefusedShowsWhy() {
        resetCallStubs()
        const page = createTemporaryObject(settingsComp, testCase,
                                           { width: 1200, height: 800, settings: fixture.settings,
                                             call: callInfoStub, fetcher: callFetcherStub })
        const err = H.byName(page, "callBaseUrlError")
        verify(!err.visible)
        tap(H.byName(page, "row-callBaseUrl"))
        const kb = H.byName(page, "keyboard")
        kb.text = "ftp//nope"
        ignoreWarning(new RegExp("rejected value for \"callBaseUrl\""))
        mouseClick(H.byName(kb, "key-done"))
        compare(fixture.settings.callBaseUrl, "https://wa-creel.jeremyveleber.com")
        verify(err.visible)
        compare(err.text, "Not a valid http or https URL")
        tap(H.byName(page, "row-callBaseUrl"))
        kb.text = "http://10.0.0.5"
        mouseClick(H.byName(kb, "key-done"))
        compare(fixture.settings.callBaseUrl, "http://10.0.0.5")
        verify(!err.visible)
    }
    // A URL typed key by key: letters on the letter page, ":" "/" "." on the ?123 page (#160).
    function test_callBaseUrlTypedOnTheKeyboard() {
        resetCallStubs()
        const page = createTemporaryObject(settingsComp, testCase,
                                           { width: 1024, height: 600, settings: fixture.settings,
                                             call: callInfoStub, fetcher: callFetcherStub })
        tap(H.byName(page, "row-callBaseUrl"))
        const kb = H.byName(page, "keyboard")
        verify(kb.visible, "the keyboard")
        waitForRendering(kb)
        while (kb.text.length > 0) mouseClick(H.byName(kb, "key-backspace"))
        compare(kb.shift, false, "opened with text: no shift")
        const url = "https://example.com/a"
        for (const ch of url) {
            const letter = ch >= "a" && ch <= "z"
            if (letter === kb.symbols) {
                mouseClick(H.byName(kb, "key-symbols"))
                waitForRendering(kb) // the swapped row is laid out on the next frame
            }
            mouseClick(H.byName(kb, "key-" + (letter ? ch.toUpperCase() : ch)))
        }
        compare(kb.text, url)
        mouseClick(H.byName(kb, "key-done"))
        verify(!kb.visible)
        compare(fixture.settings.callBaseUrl, url)
        verify(!H.byName(page, "callBaseUrlError").visible)
    }
    function test_callBaseUrlLongShownInFull() {
        resetCallStubs()
        const page = createTemporaryObject(settingsComp, testCase,
                                           { width: 1200, height: 800, settings: fixture.settings,
                                             call: callInfoStub, fetcher: callFetcherStub })
        const url = "https://wa-creel.example-long-hostname.jeremyveleber.com:8443/some/long/path/segments/that/keep/going/and/going/until/it/is/over"
        fixture.settings.callBaseUrl = url
        const row = H.byName(page, "row-callBaseUrl")
        compare(row.text, "Base URL: " + url)
        const labels = H.findAll(row, it => it.text === row.text && it.truncated !== undefined)
        verify(labels.length > 0, "row label")
        verify(labels[0].lineCount > 1, "a long URL wraps")
        verify(!labels[0].truncated, "the whole URL is readable")
        verify(row.height >= Units.mm(12) - 0.5, "finger-sized")
    }
    function test_callBaseUrlReset() {
        resetCallStubs()
        const page = createTemporaryObject(settingsComp, testCase,
                                           { width: 1200, height: 800, settings: fixture.settings,
                                             call: callInfoStub, fetcher: callFetcherStub })
        fixture.settings.callBaseUrl = "http://"
        const reset = H.byName(page, "callBaseUrlDefault")
        verify(reset, "the Default button")
        verify(reset.width >= Units.mm(12) - 0.5 && reset.height >= Units.mm(12) - 0.5, "12 mm touch floor")
        tap(reset)
        compare(fixture.settings.callBaseUrl, "https://wa-creel.jeremyveleber.com")
        compare(H.byName(page, "row-callBaseUrl").text, "Base URL: https://wa-creel.jeremyveleber.com")
    }
    function test_settingsCallBlockNoCallYet() {
        resetCallStubs()
        const page = createTemporaryObject(settingsComp, testCase,
                                           { width: 1200, height: 800, settings: fixture.settings,
                                             call: callInfoStub, fetcher: callFetcherStub })
        callInfoStub.generated = new Date(NaN)
        callFetcherStub.lastCheck = new Date(NaN)
        compare(H.byName(page, "callLastCheck").text, "Last check: Never")
        compare(H.byName(page, "callGenerated").text, "Call from: None yet")
    }
    function test_settingsNoCallBlockWithoutFetcher() {
        const page = makeSettings()
        verify(!H.byName(page, "callUpdateNow").visible, "no Fishing call block")
    }

    function test_settingsShowsChartDepthNote() {
        const page = makeSettings()
        verify(H.findAll(page, it => it.text === "Chart depths are in feet").length === 1)
    }

    function makeTracks(w, h) {
        const page = createTemporaryObject(tracksComp, testCase,
                                           { width: w, height: h, tracks: fixture.tracksController, settings: fixture.settings })
        verify(page, "TracksPage")
        return page
    }
    function rowTexts(row) {
        return H.findAll(row, it => it.text !== undefined && it.visible).map(it => it.text).join(" | ")
    }

    function test_tracksConstructsEmptyAndWithRows_data() { return H.sizes() }
    function test_tracksConstructsEmptyAndWithRows(data) {
        Units.windowWidth = data.w
        Units.windowHeight = data.h
        Units.diagonalIn = data.diagIn
        const page = makeTracks(data.w - Units.mm(17), data.h)
        verify(H.byName(page, "recordButton"))
        verify(H.byName(page, "noTracks").visible, "empty state")
        fixture.addTrack(1.7e9)
        fixture.addTrack(1.7e9 + 86400)
        compare(H.findAll(page, it => it.objectName === "trackRow").length, 2)
        verify(!H.byName(page, "noTracks").visible)
        H.checkBigButtons(testCase, Units, page)
    }

    function test_tracksRecordButtonTogglesTheSetting() {
        const page = makeTracks(1200, 800)
        const b = H.byName(page, "recordButton")
        compare(fixture.settings.trackRecording, false)
        compare(b.text, "Start recording")
        mouseClick(b)
        compare(fixture.settings.trackRecording, true)
        compare(b.text, "Stop recording")
        mouseClick(b)
        compare(fixture.settings.trackRecording, false)
    }

    function test_tracksRowShowsNameDurationAndNauticalMiles() {
        const page = makeTracks(1200, 800)
        fixture.addTrack(1.7e9) // 10 minutes, about 1112 m = 0.6 nm
        const row = H.byName(page, "trackRow")
        verify(row, "row")
        const text = rowTexts(row)
        verify(text.indexOf("0.6 nm") >= 0, text)
        verify(text.indexOf("10 min") >= 0, text)
        verify(/\d{4}-\d{2}-\d{2} \d{1,2}:\d{2} (AM|PM)/.test(text), text)
    }

    function test_tracksShowHideToggle() {
        const page = makeTracks(1200, 800)
        const id = fixture.addTrack(1.7e9)
        const toggle = H.byName(page, "trackToggle")
        compare(toggle.text, "Hide")
        mouseClick(toggle)
        compare(fixture.tracksController.tracks[0].visible, false)
        compare(fixture.tracksController.tracks[0].id, id)
        compare(H.byName(page, "trackToggle").text, "Show")
        mouseClick(H.byName(page, "trackToggle"))
        compare(fixture.tracksController.tracks[0].visible, true)
    }

    function test_tracksDeleteAsksFirstInPage() {
        const page = makeTracks(1200, 800)
        fixture.addTrack(1.7e9)
        const confirm = H.byName(page, "confirmDelete")
        verify(!confirm.visible)
        mouseClick(H.byName(page, "trackDelete"))
        verify(confirm.visible, "confirm shown")
        verify(H.byName(confirm, "confirmYes").width >= Units.mm(12) - 0.5)
        mouseClick(H.byName(confirm, "confirmNo"))
        verify(!confirm.visible)
        compare(fixture.tracksController.tracks.length, 1)
        mouseClick(H.byName(page, "trackDelete"))
        mouseClick(H.byName(confirm, "confirmYes"))
        verify(!confirm.visible)
        compare(fixture.tracksController.tracks.length, 0)
        verify(H.byName(page, "noTracks").visible)
    }

    function test_tracksDeleteConfirmClosesWhenThePageHides() {
        const page = makeTracks(1200, 800)
        fixture.addTrack(1.7e9)
        const confirm = H.byName(page, "confirmDelete")
        mouseClick(H.byName(page, "trackDelete"))
        verify(confirm.visible)
        page.visible = false // a tab switch
        page.visible = true
        verify(!confirm.visible, "the confirm does not survive a page switch")
        compare(fixture.tracksController.tracks.length, 1)
    }
}

