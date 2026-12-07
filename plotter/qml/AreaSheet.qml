import QtQuick
import QtQuick.Controls.Basic

// The tapped fishing area's sheet (spec 6.6): name and place, the call's color and word, the bottom
// speed large, then bait, depth, best time today and distance, and the day strip (one cell per step,
// a tick at the step being looked at). `call` is FishingCall; the sheet shows while `areaId` is not
// "". An in-page item, not a Popup, so the touch lock stays above. The page places it (right edge,
// between the bars, at most half the chart wide). The title and subtitle sit beside the X on every
// page; the rows under them that do not fit are laid in pages that the footer's tap buttons step
// through, as in the AIS sheet (tap only, no scrolling). The footer leaves room for the coming Day
// chart button.
Rectangle {
    id: sheet
    objectName: "areaSheet"
    property var call: null
    property string areaId: ""
    property int page: 0
    readonly property int pageCount: pageStarts.length
    signal closed()

    // Re-read when the area, the chosen time or the call changes.
    property var info: ({})
    function refresh() { info = sheet.call !== null && areaId !== "" ? sheet.call.sheet(areaId) : ({}) }
    onAreaIdChanged: {
        page = 0
        refresh()
    }
    onCallChanged: refresh()
    Connections {
        target: sheet.call
        ignoreUnknownSignals: true
        function onChanged() { sheet.refresh() }
        function onTimeChanged() { sheet.refresh() }
    }

    readonly property real pad: Units.mm(3)
    readonly property real gap: Units.mm(1.5)
    readonly property real footerHeight: Units.mm(12)
    // The y of the first row of each page in the body: the rows that fit the body's height (a row
    // taller than that gets a page of its own, its text cut to the body's height with "...").
    // Laid out again after every pass of the rows' Column, so a refresh that moves rows without
    // changing the total height still moves the pages.
    property var pageStarts: [0]
    function paginate() {
        const rows = []
        for (let i = 0; i < column.children.length; ++i) {
            const c = column.children[i]
            if (c.visible && c.height > 0) rows.push(c)
        }
        rows.sort((a, b) => a.y - b.y)
        const starts = [0]
        for (const c of rows) {
            const start = starts[starts.length - 1]
            if (c.y > start && c.y + c.height - start > body.height + 0.5) starts.push(c.y)
        }
        if (starts.join() !== pageStarts.join()) pageStarts = starts
    }
    onPageCountChanged: if (page >= pageCount) page = pageCount - 1
    readonly property var strip: info.strip !== undefined ? info.strip : []
    readonly property int stripIndex: info.stripIndex !== undefined ? info.stripIndex : -1

    visible: areaId !== ""
    color: Theme.background
    border.color: Theme.buttonBorder
    radius: Units.mm(1.5)
    z: 10
    // Swallow touches so the chart underneath does not pan or pick another area.
    MouseArea { anchors.fill: parent; onWheel: (w) => w.accepted = true }

    BigButton {
        id: closeButton
        objectName: "areaCloseButton"
        anchors { top: parent.top; right: parent.right; margins: sheet.pad }
        text: "X"
        onClicked: sheet.closed()
    }

    Column {
        id: header
        anchors { left: parent.left; top: parent.top; margins: sheet.pad }
        width: sheet.width - 3 * sheet.pad - closeButton.width
        spacing: sheet.gap
        Label {
            objectName: "areaTitle"
            width: header.width
            text: sheet.info.title !== undefined ? sheet.info.title : ""
            wrapMode: Text.WordWrap
            color: Theme.text
            font.pixelSize: Units.mm(5)
            font.bold: true
        }
        Label {
            objectName: "areaSubtitle"
            width: header.width
            visible: text !== ""
            text: sheet.info.subtitle !== undefined ? sheet.info.subtitle : ""
            wrapMode: Text.WordWrap
            color: Theme.text
            font.pixelSize: Units.mm(4)
        }
    }

    // The rows, under the title and the X, the shown page's rows only.
    Item {
        id: body
        objectName: "areaBody"
        anchors {
            left: parent.left
            right: parent.right
            top: parent.top
            bottom: footer.top
            leftMargin: sheet.pad
            rightMargin: sheet.pad
            topMargin: sheet.pad + Math.max(header.height, closeButton.height) + sheet.gap
            bottomMargin: sheet.gap
        }
        onHeightChanged: sheet.paginate()

        // The shown page, cut at the next page's first row, so no row shows in part.
        Item {
            objectName: "areaPage"
            readonly property int shown: Math.min(sheet.page, sheet.pageCount - 1)
            width: body.width
            height: shown + 1 < sheet.pageCount ? Math.min(body.height, sheet.pageStarts[shown + 1] - sheet.pageStarts[shown])
                                                : body.height
            clip: true

            Column {
                id: column
                width: body.width
                y: -sheet.pageStarts[parent.shown]
                spacing: sheet.gap
                onPositioningComplete: sheet.paginate()
                Row {
                    spacing: Units.mm(2)
                    Rectangle {
                        objectName: "areaSwatch"
                        anchors.verticalCenter: parent.verticalCenter
                        width: Units.mm(6)
                        height: width
                        radius: Units.mm(1)
                        color: sheet.info.color !== undefined ? sheet.info.color : "transparent"
                        border.color: Theme.buttonBorder
                    }
                    Label {
                        objectName: "areaWord"
                        anchors.verticalCenter: parent.verticalCenter
                        text: sheet.info.word !== undefined ? sheet.info.word : ""
                        color: Theme.text
                        font.pixelSize: Units.mm(5)
                        font.bold: true
                    }
                }
                // The label and the speed on one page.
                Column {
                    width: column.width
                    visible: sheet.info.bottom !== undefined && sheet.info.bottom !== ""
                    Label {
                        id: bottomLabel
                        width: column.width
                        text: "Bottom speed"
                        color: Theme.text
                        font.pixelSize: Units.mm(3.5)
                    }
                    Label {
                        id: bottomValue
                        objectName: "areaBottom"
                        width: column.width
                        text: sheet.info.bottom !== undefined ? sheet.info.bottom : ""
                        wrapMode: Text.WordWrap
                        // No taller than the body with the label above it; past that it ends in "...".
                        maximumLineCount: Math.max(1, Math.floor((body.height - bottomLabel.height) / Math.ceil(bottomMetrics.lineSpacing)))
                        elide: Text.ElideRight
                        FontMetrics { id: bottomMetrics; font: bottomValue.font }
                        color: Theme.text
                        font.pixelSize: Units.mm(7)
                        font.bold: true
                    }
                }
                Repeater {
                    model: [["areaBait", "Bait", "bait"], ["areaDepth", "Depth", "depth"],
                            ["areaBest", "Best today", "best"], ["areaDistance", "Distance", "distance"]]
                    Label {
                        id: rowLabel
                        required property var modelData
                        objectName: modelData[0]
                        width: column.width
                        visible: sheet.info[modelData[2]] !== undefined && sheet.info[modelData[2]] !== ""
                        text: modelData[1] + ": " + (sheet.info[modelData[2]] !== undefined ? sheet.info[modelData[2]] : "")
                        wrapMode: Text.WordWrap
                        // No taller than the body; past that it ends in "...".
                        maximumLineCount: Math.max(1, Math.floor(body.height / Math.ceil(rowMetrics.lineSpacing)))
                        elide: Text.ElideRight
                        FontMetrics { id: rowMetrics; font: rowLabel.font }
                        color: Theme.text
                        font.pixelSize: Units.mm(4)
                    }
                }
                // The day strip: one cell per step; the tick under the cell being looked at.
                Item {
                    objectName: "areaStrip"
                    width: column.width
                    height: Units.mm(8)
                    Row {
                        id: cells
                        width: parent.width
                        height: Units.mm(5)
                        Repeater {
                            model: sheet.strip
                            Rectangle {
                                required property var modelData
                                width: cells.width / sheet.strip.length
                                height: cells.height
                                color: modelData
                            }
                        }
                    }
                    Rectangle {
                        objectName: "areaStripTick"
                        visible: sheet.stripIndex >= 0 && sheet.strip.length > 0
                        width: Math.max(2, Units.mm(0.6))
                        height: Units.mm(8)
                        x: sheet.strip.length > 0 ? (sheet.stripIndex + 0.5) * cells.width / sheet.strip.length - width / 2 : 0
                        color: Theme.text
                    }
                }
            }
        }
    }

    Item {
        id: footer
        anchors { left: parent.left; right: parent.right; bottom: parent.bottom; margins: sheet.pad }
        height: sheet.footerHeight
        Row {
            spacing: Units.mm(1)
            visible: sheet.pageCount > 1
            BigButton {
                objectName: "areaPrev"
                text: "<"
                enabled: sheet.page > 0
                onClicked: sheet.page = Math.max(0, sheet.page - 1)
            }
            Label {
                objectName: "areaPageLabel"
                anchors.verticalCenter: parent.verticalCenter
                text: (sheet.page + 1) + " of " + sheet.pageCount
                color: Theme.text
                font.pixelSize: Units.mm(3.5)
            }
            BigButton {
                objectName: "areaNext"
                text: ">"
                enabled: sheet.page < sheet.pageCount - 1
                onClicked: sheet.page = Math.min(sheet.pageCount - 1, sheet.page + 1)
            }
        }
    }
}
