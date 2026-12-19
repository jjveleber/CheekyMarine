import QtQuick
import QtQuick.Controls.Basic

// The chart of the shown view: map, the view's overlay slots, zoom, recenter, the "No position" and
// "No fishing chart installed" chips and the pack notice. The map runs under the tab bar strip on
// the right (rightInset); everything else stops at its edge. When the bar slides off (barInset, 0
// while hidden), the right corners, the Right bar and the ends of Top, Bottom and the notice slide
// to the page's edge with it and back when it returns; slot sizes never change with it, and +, -
// and Legend hide while it is hidden. Bars that are on (Top, Bottom, Left, Right) shrink the chart
// viewport, which never changes with the tab bar: a Right bar takes its own width from the page's
// edge, so the map runs under it while the bar is shown. The corners float over the chart. The
// notice is the bottom line, under a bottom bar (unless Settings turns it off: then it takes no
// room). Each slot is drawn at its clamped size (PanelMath.drawnSizesMm), so no slot leaves the
// page or runs into another; the stored sizes are not changed. In edit mode every slot is shown
// outlined (the layout stays the live one: an off slot is only a faint 12 mm outline, under the on
// slots, and takes no room) and a tap on one emits slotTapped; the selected slot shows its resize
// handle. On a live view a 0.6 s hold on a shown slot emits slotHeld; while a slot is selected
// (editing, or a hold's sheet open) zoom, Legend and Recenter hide, so none lies over its handle.
// With a fishing call (`call`, and the view's call on) the day bar sits at the screen edge, then the
// notice, then the slot bar, each shrinking the chart in that order (spec 6.5); in "tap" mode a
// round clock button on the chart side of that edge opens it. The call's age chip is with the
// top-center chips: with Call chip Always it shows after a touch on the chart and hides after the
// day bar's idle time with no touch; an alert chip (old, missing or no call for this time) always
// shows. A tap on an area (areas shown) or on a live slot showing the Area field opens
// the area sheet on the right; a tap on the chart outside it, or its X, closes it.
// With a catch log (`catchLog`) and the view's catches shown, the fish button (left column, over
// Legend) logs a catch at the boat, shows a toast with the chips and opens the catch sheet on the
// right; a tap on a pin opens that catch's sheet. One sheet at a time: area or catch.
Item {
    id: page
    required property QtObject chart   // ChartController
    required property Item chartMap    // MapLibreChartMap, created in main.cpp
    required property var draft        // ViewDraft
    required property QtObject settings // Settings: the legend's open categories and depths
    property real rightInset: 0        // the tab bar strip over the page's right edge
    property real barInset: rightInset // the part of the strip the bar covers now (0 while hidden)
    property bool barShown: true
    property bool noticeShown: true    // the pack notice line (the showChartNotice setting)
    property bool editing: false
    property string selectedSlot: ""   // the slot whose resize handle shows (the editor's)
    signal slotTapped(string slotId)
    signal slotHeld(string slotId)     // a 0.6 s hold on a shown slot while not editing
    // The selected slot's handle dragged: where its inner corner (or edge midpoint) would be, in
    // page coordinates.
    signal handleDragged(string slotId, real innerX, real innerY)
    signal plainTap()                  // a tap on the chart on water or an area: not an AIS target or catch pin
    property QtObject call: null       // FishingCall, or null: no day bar, clock button or chip
    property QtObject catchLog: null   // CatchLog, or null: no fish button, catch sheet or pin taps

    // The view's call on and a call to show: the day bar, clock button and chip may show.
    readonly property bool callOn: call !== null && draft.call.on === true
    readonly property bool callBarAlways: callOn && draft.call.barMode === "always"
    readonly property bool callBarTop: callOn && draft.call.bar === "top"
    // The room the day bar takes at its edge (0 while it is closed or the call is off).
    readonly property real callBarHeight: dayBar.visible ? dayBar.height : 0
    readonly property real callTop: callBarTop ? callBarHeight : 0
    readonly property real callBottom: callBarTop ? 0 : callBarHeight
    // Area taps on the chart: the call on and its areas shown (not hidden by "Areas at night: Hide").
    readonly property bool areasTappable: callOn && draft.call.areas !== "hide"
                                          && !(Theme.palette === "night" && draft.call.night === "hide")
    // Areas leaving the chart (Areas: Hide, or hidden at night) close an open sheet; the Area slot
    // can still open one after.
    onAreasTappableChanged: if (!areasTappable) closeArea()
    property string sheetArea: ""      // the area whose sheet is open, "" = none
    function openArea(id) {
        if (!callOn || id === "") return
        closeCatch()
        chart.clearTarget() // one sheet at a time: the AIS sheet closes
        sheetArea = id
        chart.setCallSelected(id)
    }
    function closeArea() {
        if (sheetArea === "") return
        sheetArea = ""
        chart.setCallSelected("")
    }
    // The fish button, the catch sheet and pin taps: the call on and the view's catches shown.
    readonly property bool catchesOn: callOn && catchLog !== null && draft.call.catches !== "hide"
    onCatchesOnChanged: if (!catchesOn) closeCatch()
    property string sheetCatch: ""     // the catch whose sheet is open, "" = none
    function openCatch(id) {
        if (!catchesOn || id === "") return
        closeArea()
        chart.clearTarget()
        sheetCatch = id
    }
    function closeCatch() { sheetCatch = "" }
    // Sync holds its full pass while the catch sheet is open on the visible chart page (sync timing
    // spec 6.2). A pin tap switches sheetCatch id to id, so the hold never drops and restarts.
    readonly property bool sheetHeld: sheetCatch !== "" && visible
    onSheetHeldChanged: if (catchLog) catchLog.setSheetOpen(sheetHeld)
    // The toast after a fish button tap, with the chips; hidden after catchToastMs.
    property int catchToastMs: 3000
    property string catchToastText: ""
    property bool catchToastAlert: false
    function showCatchToast(text, alert) {
        catchToastText = text
        catchToastAlert = alert
        catchToastTimer.restart()
    }
    Timer {
        id: catchToastTimer
        interval: page.catchToastMs
        onTriggered: page.catchToastText = ""
    }
    function logCatch() {
        const id = catchLog.logCatch()
        if (id === "") {
            showCatchToast("Catch not logged", true)
            catchLog.setSheetOpen(sheetHeld)
            return
        }
        showCatchToast("Catch logged " + catchLog.info(id).logged, false)
        openCatch(id)
        // C++ logCatch() set the hold before this sheet opened: settle it to what is on screen.
        catchLog.setSheetOpen(sheetHeld)
    }
    // Off also closes a tap-mode bar, so the fields go back to now (spec 6.6).
    onCallOnChanged: if (!callOn) {
        closeArea()
        if (call) call.barOpen = false
    }
    // Leaving Always (another mode or the call Off) closes the bar: the Binding below restores nothing.
    onCallBarAlwaysChanged: if (!callBarAlways && call) call.barOpen = false
    // The editor or a hold's slot sheet closes a tap-mode bar, so its track takes no touches there.
    readonly property bool editorOpen: editing || selectedSlot !== ""
    onEditorOpenChanged: if (editorOpen && call && !callBarAlways) call.barOpen = false

    // The call chip is up after a touch (issue #161): a press on the chart (a tap, pan or pinch, on
    // the map or a live slot) shows it and keeps it up while the finger is down; the idle time, the
    // day bar's auto-hide time, starts when it lifts. A press a button takes does not reach this handler.
    property bool chipAwake: false
    function wakeChip() {
        chipAwake = true
        chipTimer.restart()
    }
    Timer {
        id: chipTimer
        interval: dayBar.hideAfterMs
        onTriggered: page.chipAwake = false
    }
    // Passive: it sees the presses the map's handlers take, and takes none.
    PointHandler {
        onActiveChanged: {
            page.wakeChip()
            if (active) chipTimer.stop()
        }
    }

    // Sizes of the bars that take room from the chart (set by the bar slots themselves).
    property real topInset: 0
    property real bottomInset: 0
    property real leftInset: 0
    property real rightBarInset: 0
    readonly property real margin: Units.mm(1.5)
    // Inner edges of the corner slots (the corner area's edge when a slot is off): the zoom column
    // sits centered between the right ones, or left of them when the gap is too small; the left
    // column likewise between the left ones, or right of them.
    property real trBottom: cornerArea.y
    property real brTop: cornerArea.y + cornerArea.height
    property real tlBottom: cornerArea.y
    property real blTop: cornerArea.y + cornerArea.height
    property real blRight: cornerArea.x
    property real tlRight: cornerArea.x
    property real trLeft: cornerArea.x + cornerArea.width
    property real brLeft: cornerArea.x + cornerArea.width

    // The y of a button `w` wide and `h` tall at `x` that sits at the corner area's bottom: lifted to
    // just above a bottom corner slot that reaches under it, but never above the corner area, the top
    // corners or the chips (a slot too tall to clear is covered instead).
    function liftedY(x, w, h) {
        const bottom = cornerArea.y + cornerArea.height
        const floor = Math.max(cornerArea.y, tlBottom + margin, trBottom + margin,
                               chipsColumn.height > 0 ? chipsColumn.y + chipsColumn.height + margin : 0)
        return Math.max(floor, Math.min(bottom, x < blRight + margin ? blTop - margin : bottom,
                                        x + w > brLeft - margin ? brTop - margin : bottom) - h)
    }

    // The rectangle between the on corner slots (the bars, notice and strip are already outside
    // the corner area), below the top-center chips and above Recenter when they show: where the AIS
    // sheet lives, so it never covers a slot or those controls.
    readonly property rect aisFreeRect: {
        let top = Math.max(tlBottom, trBottom, cornerArea.y) + margin
        if (chipsColumn.height > 0) top = Math.max(top, chipsColumn.y + chipsColumn.height + margin)
        let bottom = Math.min(blTop, brTop, cornerArea.y + cornerArea.height) - margin
        if (recenterButton.visible) bottom = Math.min(bottom, recenterButton.y - margin)
        return Qt.rect(cornerArea.x, top, cornerArea.width, Math.max(0, bottom - top))
    }

    // The drawn digit height of each slot by id, from one clamp over every slot's box. The boxes
    // depend on the slots' text metrics and stored sizes only, never on drawnMm, so this does not
    // loop; it is recomputed when a box, the page size or the inset changes.
    readonly property var drawn: drawnSizes()
    // Every slot's box, each at sizeOf(slot).
    function slotBoxes(sizeOf) {
        const boxes = []
        for (let i = 0; i < slotRepeater.count; ++i) {
            const s = slotRepeater.itemAt(i)
            if (!s) continue
            boxes.push({ id: s.slotId, takesRoom: s.takesRoom, sizeMm: sizeOf(s),
                         fixedWMm: s.fixedWMm, wPerMm: s.wPerMm, fixedHMm: s.fixedHMm, hPerMm: s.hPerMm })
        }
        return boxes
    }
    function clampSpace() {
        return { pageWMm: (page.width - page.rightInset) / Units.pxPerMm, pageHMm: (page.height - noticeBar.height - page.callBarHeight) / Units.pxPerMm }
    }
    function drawnSizes() {
        const boxes = slotBoxes(s => s.sizeMm)
        const sizes = PanelMath.drawnSizesMm(boxes, clampSpace())
        const out = {}
        for (let i = 0; i < boxes.length; ++i) out[boxes[i].id] = sizes[i]
        return out
    }
    // The largest size the slot can take against the other slots at their drawn sizes (the editor's
    // clamp).
    function maxMmFor(slotId) {
        return PanelMath.maxSlotSizeMm(slotId, slotBoxes(s => s.slotId === slotId ? s.sizeMm : s.drawnMm), clampSpace())
    }
    function slotItem(slotId) {
        for (let i = 0; i < slotRepeater.count; ++i) {
            const s = slotRepeater.itemAt(i)
            if (s && s.slotId === slotId) return s
        }
        return null
    }

    objectName: "chartPage"
    readonly property Item cornerAreaItem: cornerArea

    function slotAt(p) {
        for (let i = 0; i < slotRepeater.count; ++i) {
            const s = slotRepeater.itemAt(i)
            if (s && s.visible && p.x >= s.x && p.x < s.x + s.width && p.y >= s.y && p.y < s.y + s.height) return s
        }
        return null
    }
    // The hold shortcut (spec 6.9). On the page, under everything: a live slot takes no touches, and
    // the grab is passive, so a drag that starts on a slot still pans the map. The held slot is the
    // exception while its sheet is open: it takes touches for its handle, so a pan starts beside it.
    TapHandler {
        enabled: !page.editing
        longPressThreshold: 0.6
        gesturePolicy: TapHandler.DragThreshold
        onLongPressed: {
            const s = page.slotAt(point.position)
            if (s) page.slotHeld(s.slotId)
        }
        // A plain tap on a live slot showing the Area field opens the sheet for the own ship's area.
        // Order matters: the map's TapHandler (in mapArea, a child of the page) gets the same tap
        // first, as the live slot takes no touches. On water it closes an open sheet and emits
        // plainTap; this handler runs after it and opens the sheet, so the sheet stays open.
        // test_areaSlotTap pins the order (the other order would open the sheet and close it).
        onTapped: (eventPoint) => {
            const s = page.slotAt(eventPoint.position)
            if (s && s.field === "area" && page.callOn) page.openArea(page.call.areaForSheet())
        }
    }

    Item {
        id: mapArea
        objectName: "mapArea"
        // Under the strip too, and under a Right bar while the tab bar is shown: the width never
        // changes with the tab bar, so the chart does not shift when it slides.
        anchors {
            fill: parent
            topMargin: page.callTop + page.topInset
            bottomMargin: page.callBottom + (page.bottomInset > 0 ? page.bottomInset + noticeBar.height : 0)
            leftMargin: page.leftInset
            rightMargin: page.rightBarInset
        }
        function zoomBy(factor, point) {
            if (page.chart.follow) page.chart.zoomBy(Math.log2(factor))
            else page.chartMap.scaleBy(factor, point)
        }

        Component.onCompleted: {
            page.chartMap.parent = mapArea
            page.chartMap.anchors.fill = mapArea
        }

        // Gestures are ours, not the map item's. Only a pan stops follow mode; while following, zoom
        // goes through the controller so the boat keeps its place, else it scales about the point.
        // Neither takes over from an item (the map item takes no input, a live slot is disabled but
        // for a held one while its sheet is open):
        // a drag that starts on a tab or a chart button stays that button's.
        DragHandler {
            id: panHandler
            target: null
            grabPermissions: PointerHandler.CanTakeOverFromHandlersOfDifferentType | PointerHandler.ApprovesTakeOverByAnything
            minimumPointCount: 1
            maximumPointCount: 1
            property vector2d last: Qt.vector2d(0, 0)
            // Set by a pinch, cleared by the next press: the finger left down when a pinch ends one
            // finger at a time does not pan (#116). Its translation counts from its press before the
            // pinch, so a pan would jump the view, and drop follow.
            property bool afterPinch: false
            onGrabChanged: (transition, point) => {
                if (point.state === EventPoint.Pressed) afterPinch = false
            }
            onActiveChanged: {
                last = Qt.vector2d(0, 0)
                if (active && !afterPinch) page.chartMap.userGesture()
            }
            onActiveTranslationChanged: {
                if (!active || afterPinch) return
                page.chartMap.moveBy(Qt.point(activeTranslation.x - last.x, activeTranslation.y - last.y))
                last = activeTranslation
            }
        }
        // A tap (not a pan) picks the nearest AIS target within 8 mm; a miss changes nothing and is
        // a plain tap, unless it is on a catch pin within 8 mm (catches shown), which opens the catch
        // sheet, or else on a fishing area (areas shown), which opens the area sheet and is a plain
        // tap too, so the tab bar comes back (#182); a tap that opens neither closes an open sheet.
        // A hold as long as the slot hold is no tap.
        TapHandler {
            longPressThreshold: 0.6
            onTapped: (eventPoint) => {
                const target = page.chart.targetAt(eventPoint.position, Units.mm(8))
                if (target === undefined || target === null) {
                    const pin = page.catchesOn ? page.chart.catchAt(eventPoint.position, Units.mm(8)) : ""
                    let area = ""
                    if (pin === "" && page.areasTappable) {
                        const c = page.chart.coordinateAt(eventPoint.position)
                        area = page.call.areaAt(c.lat, c.lon)
                    }
                    if (pin !== "") page.openCatch(pin)
                    else if (area !== "") {
                        page.openArea(area)
                        page.plainTap()
                    } else {
                        page.closeArea()
                        page.closeCatch()
                        page.plainTap()
                    }
                } else {
                    page.closeArea()
                    page.closeCatch()
                }
                page.chart.selectAt(eventPoint.position, Units.mm(8))
            }
        }
        PinchHandler {
            target: null
            grabPermissions: PointerHandler.CanTakeOverFromHandlersOfDifferentType | PointerHandler.ApprovesTakeOverByAnything
            minimumPointCount: 2
            rotationAxis.enabled: false
            property real last: 1
            onActiveChanged: {
                last = 1
                if (active) panHandler.afterPinch = true
            }
            onActiveScaleChanged: {
                if (!active) return
                mapArea.zoomBy(activeScale / last, centroid.position)
                last = activeScale
            }
        }
        WheelHandler {
            target: null
            acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
            onWheel: (event) => mapArea.zoomBy(Math.pow(2, event.angleDelta.y / 240), Qt.point(event.x, event.y))
        }
    }

    // Where corners and chart controls go: between the bars, above the notice when no bottom bar is
    // on, left of the strip.
    Item {
        id: cornerArea
        objectName: "cornerArea"
        anchors {
            top: mapArea.top
            left: mapArea.left
            right: parent.right
            bottom: page.bottomInset > 0 ? mapArea.bottom : noticeBar.top
            topMargin: page.margin
            leftMargin: page.margin
            rightMargin: page.barInset + page.rightBarInset + page.margin
            bottomMargin: page.margin
        }
    }
    // The corner area with the bar shown: Recenter, the chips and the AIS sheet keep their centre
    // on it while the bar is hidden.
    Item {
        id: shownCornerArea
        anchors {
            top: cornerArea.top
            bottom: cornerArea.bottom
            left: cornerArea.left
            right: parent.right
            rightMargin: page.rightInset + page.rightBarInset + page.margin
        }
    }

    Rectangle {
        id: noticeBar
        objectName: "noticeBar"
        anchors { left: parent.left; right: parent.right; bottom: parent.bottom; rightMargin: page.barInset; bottomMargin: page.callBottom }
        visible: page.noticeShown
        height: page.noticeShown ? noticeText.implicitHeight + Units.mm(1) : 0
        color: Theme.noticeBackground
        Label {
            id: noticeText
            anchors.centerIn: parent
            width: Math.min(implicitWidth, parent.width)
            elide: Text.ElideRight
            text: page.chart.notice
            color: Theme.noticeText
            font.pixelSize: Units.mm(2.8)
        }
    }

    Repeater {
        id: slotRepeater
        model: page.draft.slots
        SlotView {
            id: slotView
            // Model roles (not required properties: SlotView declares these names itself).
            slotId: model.slotId
            on: model.on
            field: model.field
            fieldLabel: model.fieldLabel
            sizeMm: model.sizeMm
            formatted: model.formatted
            unit: model.unit
            widestSample: model.widestSample
            drawnMm: page.drawn[slotId] !== undefined ? page.drawn[slotId] : sizeMm
            // Only an on slot takes room, editing or not: the editor's layout is the live one.
            readonly property bool takesRoom: on
            // In edit mode the on slots lie over the off outlines, and an off corner over an off bar.
            z: !editing ? 0 : on ? 2 : horizontalBar || verticalBar ? 0 : 1

            editing: page.editing
            selected: page.selectedSlot === slotId
            onClicked: page.slotTapped(slotId)
            onHandleDragged: (id, innerX, innerY) => page.handleDragged(id, innerX, innerY)

            // The bars span their edge up to the strip (their text clipped there, in SlotView); Left
            // and Right sit between the Top and Bottom bars.
            width: horizontalBar ? Math.max(minimumSize, page.width - page.barInset) : implicitWidth
            height: verticalBar ? Math.max(implicitHeight, page.height - page.callBarHeight - page.topInset - page.bottomInset - noticeBar.height)
                                : implicitHeight
            x: slotId === "Left" ? 0
             : slotId === "Right" ? page.width - page.barInset - width
             : slotId === "TL" || slotId === "BL" ? cornerArea.x
             : slotId === "TR" || slotId === "BR" ? cornerArea.x + cornerArea.width - width
             : 0
            y: slotId === "Top" ? page.callTop
             : slotId === "Bottom" ? noticeBar.y - height
             : verticalBar ? page.callTop + page.topInset
             : slotId === "TL" || slotId === "TR" ? cornerArea.y
             : cornerArea.y + cornerArea.height - height

            Binding { when: slotView.slotId === "Top"; target: page; property: "topInset"; value: slotView.takesRoom ? slotView.height : 0 }
            Binding { when: slotView.slotId === "Bottom"; target: page; property: "bottomInset"; value: slotView.takesRoom ? slotView.height : 0 }
            Binding { when: slotView.slotId === "Left"; target: page; property: "leftInset"; value: slotView.takesRoom ? slotView.width : 0 }
            Binding { when: slotView.slotId === "Right"; target: page; property: "rightBarInset"; value: slotView.takesRoom ? slotView.width : 0 }
            Binding { when: slotView.slotId === "TL"; target: page; property: "tlBottom"; value: slotView.on ? slotView.y + slotView.height : cornerArea.y }
            Binding { when: slotView.slotId === "BL"; target: page; property: "blTop"; value: slotView.on ? slotView.y : cornerArea.y + cornerArea.height }
            Binding { when: slotView.slotId === "BL"; target: page; property: "blRight"; value: slotView.on ? slotView.x + slotView.width : cornerArea.x }
            Binding { when: slotView.slotId === "TL"; target: page; property: "tlRight"; value: slotView.on ? slotView.x + slotView.width : cornerArea.x }
            Binding { when: slotView.slotId === "TR"; target: page; property: "trBottom"; value: slotView.on ? slotView.y + slotView.height : cornerArea.y }
            Binding { when: slotView.slotId === "BR"; target: page; property: "brTop"; value: slotView.on ? slotView.y : cornerArea.y + cornerArea.height }
            Binding { when: slotView.slotId === "TR"; target: page; property: "trLeft"; value: slotView.on ? slotView.x : cornerArea.x + cornerArea.width }
            Binding { when: slotView.slotId === "BR"; target: page; property: "brLeft"; value: slotView.on ? slotView.x : cornerArea.x + cornerArea.width }
        }
    }

    function openLegend() { legendSheet.visible = true }

    DayBar {
        id: dayBar
        z: 11 // its scrub row over the floating items and the AIS and area sheets (z 10); the legend is higher
        anchors { left: parent.left; right: parent.right; rightMargin: page.barInset }
        y: page.callBarTop ? 0 : page.height - height
        visible: page.callOn && (page.callBarAlways || page.call.barOpen)
        call: page.call
        place: page.callBarTop ? "top" : "bottom"
        mode: page.callBarAlways ? "always" : "tap"
        counts: page.callOn && page.draft.call.barCounts === "on"
        nightMode: page.callOn ? page.draft.call.night : "dim"
        // The scrub row's edge: above Recenter (bottom) or below the top-center chips (top).
        scrubEdge: page.callBarTop ? (chipsColumn.height > 0 ? chipsColumn.y + chipsColumn.height + page.margin : cornerArea.y)
                 : recenterButton.visible ? recenterButton.y - page.margin : cornerArea.y + cornerArea.height
        scrubCenter: shownCornerArea.x + shownCornerArea.width / 2 // Recenter's center
        onHidden: page.call.barOpen = false
    }
    // An always-on bar keeps the chosen time: the call reads it while its bar is open.
    Binding {
        when: page.callBarAlways
        target: page.call
        property: "barOpen"
        value: true
        restoreMode: Binding.RestoreNone
    }
    // Tap mode: opens the bar. Round, on the chart side of the bar's edge, clear of Recenter and the
    // chips; at the corner area's bottom it is lifted like Recenter (liftedY).
    BigButton {
        id: callClockButton
        objectName: "callClockButton"
        visible: page.callOn && !page.callBarAlways && !page.call.barOpen && !page.editing && page.selectedSlot === ""
        x: !page.callBarTop && recenterButton.visible ? recenterButton.x - page.margin - width
                                                      : shownCornerArea.x + (shownCornerArea.width - width) / 2
        y: page.callBarTop ? (chipsColumn.height > 0 ? chipsColumn.y + chipsColumn.height + page.margin : cornerArea.y)
                           : page.liftedY(x, width, height)
        contentItem: Item {
            Icon { anchors.centerIn: parent; width: Units.mm(7); height: width; name: "clock" }
        }
        background: Rectangle {
            radius: width / 2
            color: callClockButton.down ? Theme.buttonDown : Theme.button
            border.color: Theme.buttonBorder
            border.width: 1
        }
        onClicked: page.call.barOpen = true
    }

    BigButton {
        id: recenterButton
        objectName: "recenterButton"
        // At the corner area's bottom, above a bottom corner slot that reaches under it.
        anchors.horizontalCenter: shownCornerArea.horizontalCenter
        y: page.liftedY(x, width, height)
        visible: !page.chart.follow && !page.editing && page.selectedSlot === ""
        width: Math.max(implicitWidth, Units.mm(30))
        text: "Recenter"
        onClicked: page.chart.recenter()
    }

    // In the gap between the TR and BR slots. No vertical padding, so each button is 12 mm tall and
    // the column fits between two large corners at 1024x600. A smaller gap (a tall corner, such as
    // the two-line position) puts it left of both corners, at the gap's height inside the area.
    Column {
        readonly property bool fitsGap: page.brTop - page.trBottom >= height
        x: fitsGap ? cornerArea.x + cornerArea.width - width : Math.min(page.trLeft, page.brLeft) - page.margin - width
        y: Math.max(cornerArea.y, Math.min(cornerArea.y + cornerArea.height - height,
                                           page.trBottom + (page.brTop - page.trBottom - height) / 2))
        visible: !page.editing && page.barShown && page.selectedSlot === ""
        spacing: Units.mm(1.5)
        BigButton {
            objectName: "zoomInButton"
            topPadding: 0
            bottomPadding: 0
            font.pixelSize: Units.mm(8)
            text: "+"
            onClicked: page.chart.zoomIn()
        }
        BigButton {
            objectName: "zoomOutButton"
            topPadding: 0
            bottomPadding: 0
            font.pixelSize: Units.mm(8)
            text: "−"
            onClicked: page.chart.zoomOut()
        }
    }

    // Top centre: a Fishing view without a bathy pack says so, then the position chip.
    Column {
        id: chipsColumn // no height when no chip shows
        anchors { horizontalCenter: shownCornerArea.horizontalCenter; top: cornerArea.top }
        spacing: Units.mm(1)
        Rectangle {
            objectName: "noFishChip"
            readonly property string text: fishText.text
            anchors.horizontalCenter: parent.horizontalCenter
            visible: page.draft.chart === "fish" && !page.chart.fishAvailable
            radius: height / 2
            color: Theme.alertBackground
            width: fishText.implicitWidth + Units.mm(6)
            height: fishText.implicitHeight + Units.mm(2)
            // Takes its own tap, so a tap on it is not a plain tap on the map.
            TapHandler { gesturePolicy: TapHandler.WithinBounds }
            Label {
                id: fishText
                anchors.centerIn: parent
                text: "No fishing chart installed"
                color: Theme.alertText
                font.pixelSize: Units.mm(5)
                font.bold: true
            }
        }
        Rectangle {
            objectName: "noPositionChip"
            anchors.horizontalCenter: parent.horizontalCenter
            visible: page.chart.noPosition && !page.editing
            radius: height / 2
            color: Theme.alertBackground
            width: chipText.implicitWidth + Units.mm(6)
            height: chipText.implicitHeight + Units.mm(2)
            Label {
                id: chipText
                anchors.centerIn: parent
                text: "No position"
                color: Theme.alertText
                font.pixelSize: Units.mm(5)
                font.bold: true
            }
        }
        CallChip {
            objectName: "callChip"
            anchors.horizontalCenter: parent.horizontalCenter
            visible: page.callOn && !page.editing
                     && (page.call.chipAlert || (page.draft.call.chip === "always" && page.chipAwake))
            text: page.callOn ? page.call.chip : ""
            alert: page.callOn && page.call.chipAlert
        }
        // After a fish button tap: the logged time, or the alert look when nothing was logged.
        // Centered, or left of the catch sheet when that is open (the sheet would cover it).
        CallChip {
            objectName: "catchToast"
            x: {
                const center = (chipsColumn.width - width) / 2
                if (!catchSheet.visible) return center
                return Math.max(cornerArea.x - chipsColumn.x,
                                Math.min(center, catchSheet.x - page.margin - width - chipsColumn.x))
            }
            visible: page.catchToastText !== ""
            text: page.catchToastText
            alert: page.catchToastAlert
        }
    }

    // Left edge, mirroring the zoom column: the fish button over Legend, in the gap between the TL
    // and BL slots, or right of both corners when the gap is too small (a tall corner), at the gap's
    // height inside the area. Clear of the zoom column (right) and the center buttons. With the fish
    // button shown, Legend's space is kept while Legend hides with the tab bar, so the button stays put.
    Column {
        id: leftColumn
        objectName: "leftColumn"
        readonly property real placeHeight: catchItem.visible ? catchItem.height + spacing + legendButton.height : height
        readonly property bool fitsGap: page.blTop - page.tlBottom >= placeHeight
        x: fitsGap ? cornerArea.x : Math.max(page.tlRight, page.blRight) + page.margin
        y: Math.max(cornerArea.y, Math.min(cornerArea.y + cornerArea.height - placeHeight,
                                           page.tlBottom + (page.blTop - page.tlBottom - placeHeight) / 2))
        spacing: Units.mm(1.5)
        // Not tied to barShown: one tap at the helm with the tab bar hidden. Without a position it
        // is grayed and says so (better no catch than a pin in the wrong place). The MouseArea under
        // it takes the taps the grayed button lets through, so they never reach the chart.
        Item {
            id: catchItem
            visible: page.catchesOn && !page.editing && page.selectedSlot === ""
            width: catchButton.width
            height: catchButton.height
            MouseArea { anchors.fill: parent }
            BigButton {
                id: catchButton
                objectName: "catchButton"
                enabled: !page.chart.noPosition
                contentItem: Column {
                    spacing: Units.mm(0.5)
                    Icon {
                        anchors.horizontalCenter: parent.horizontalCenter
                        width: Units.mm(7)
                        height: width
                        name: "fish"
                        color: catchButton.enabled ? Theme.buttonText : Theme.disabledText
                    }
                    Label {
                        objectName: "catchNoPosition"
                        anchors.horizontalCenter: parent.horizontalCenter
                        visible: !catchButton.enabled
                        text: "No position"
                        color: Theme.disabledText
                        font.pixelSize: Units.mm(3)
                    }
                }
                onClicked: page.logCatch()
            }
        }
        BigButton {
            id: legendButton
            objectName: "legendButton"
            // A legend with no rows would open a blank sheet; AIS rows show even without a pack.
            visible: !page.editing && page.barShown && page.selectedSlot === "" && page.chart.legendCategories.some(c => c.rows.length > 0)
            text: "Legend"
            onClicked: legendSheet.visible = true
        }
    }

    AisSheet {
        id: aisSheet
        // Centered on the shown corner area like the other floating items, kept inside the free rectangle.
        freeRect: page.aisFreeRect
        x: Math.max(page.aisFreeRect.x, Math.min(page.aisFreeRect.x + page.aisFreeRect.width - width,
                                                 shownCornerArea.x + (shownCornerArea.width - width) / 2))
        y: page.aisFreeRect.y
        info: page.chart.aisSelection
        onClosed: page.chart.clearTarget()
    }

    AreaSheet {
        id: areaSheet
        // From the right, between the bars, at most half the chart wide.
        call: page.call
        areaId: page.sheetArea
        width: Math.min(Units.mm(90), (page.width - page.barInset - page.rightBarInset) / 2)
        x: page.width - page.barInset - page.rightBarInset - width
        y: cornerArea.y - page.margin
        height: cornerArea.height + 2 * page.margin
        onClosed: page.closeArea()
    }

    CatchSheet {
        id: catchSheet
        // Where the area sheet goes: from the right, between the bars, at most half the chart wide.
        log: page.catchLog
        catchId: page.sheetCatch
        width: areaSheet.width
        x: areaSheet.x
        y: areaSheet.y
        height: areaSheet.height
        onClosed: page.closeCatch()
    }

    LegendSheet {
        id: legendSheet
        z: 12 // over the day bar
        anchors { fill: parent; rightMargin: page.barInset }
        categories: page.chart.legendCategories
        openIds: page.settings.legendOpenIds
        palette: page.chart.palette
        depthUnit: page.settings.depthUnit
        shallowM: page.settings.shallowM
        safetyM: page.settings.safetyM
        deepM: page.settings.deepM
        onOpenIdsRequested: (ids) => page.settings.legendOpenIds = ids
        visible: false
        onClosed: visible = false
    }
}
