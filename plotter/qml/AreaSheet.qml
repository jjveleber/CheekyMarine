import QtQuick
import QtQuick.Controls.Basic

// The tapped fishing area's sheet (spec 6.6): name and place, the call's color and word, the bottom
// speed large, then bait, depth, best time today and distance, and the day strip (one cell per step,
// a tick at the step being looked at). `call` is FishingCall; the sheet shows while `areaId` is not
// "". An in-page item, not a Popup, so the touch lock stays above. The page places it (right edge,
// between the bars, at most half the chart wide). The space under the strip is left empty for the
// coming Day chart button.
Rectangle {
    id: sheet
    objectName: "areaSheet"
    property var call: null
    property string areaId: ""
    signal closed()

    // Re-read when the area, the chosen time or the call changes.
    property var info: ({})
    function refresh() { info = sheet.call !== null && areaId !== "" ? sheet.call.sheet(areaId) : ({}) }
    onAreaIdChanged: refresh()
    onCallChanged: refresh()
    Connections {
        target: sheet.call
        ignoreUnknownSignals: true
        function onChanged() { sheet.refresh() }
        function onTimeChanged() { sheet.refresh() }
    }

    readonly property real pad: Units.mm(3)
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
        objectName: "areaCloseButton"
        anchors { top: parent.top; right: parent.right; margins: sheet.pad }
        text: "X"
        onClicked: sheet.closed()
    }

    Column {
        id: column
        anchors { left: parent.left; right: parent.right; top: parent.top; margins: sheet.pad }
        spacing: Units.mm(1.5)
        Label {
            objectName: "areaTitle"
            width: column.width - Units.mm(12) - sheet.pad
            text: sheet.info.title !== undefined ? sheet.info.title : ""
            wrapMode: Text.WordWrap
            color: Theme.text
            font.pixelSize: Units.mm(5)
            font.bold: true
        }
        Label {
            objectName: "areaSubtitle"
            width: column.width
            visible: text !== ""
            text: sheet.info.subtitle !== undefined ? sheet.info.subtitle : ""
            wrapMode: Text.WordWrap
            color: Theme.text
            font.pixelSize: Units.mm(4)
        }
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
        Label {
            width: column.width
            visible: sheet.info.bottom !== undefined && sheet.info.bottom !== ""
            text: "Bottom speed"
            color: Theme.text
            font.pixelSize: Units.mm(3.5)
        }
        Label {
            objectName: "areaBottom"
            width: column.width
            visible: sheet.info.bottom !== undefined && sheet.info.bottom !== ""
            text: sheet.info.bottom !== undefined ? sheet.info.bottom : ""
            wrapMode: Text.WordWrap
            color: Theme.text
            font.pixelSize: Units.mm(7)
            font.bold: true
        }
        Repeater {
            model: [["areaBait", "Bait", "bait"], ["areaDepth", "Depth", "depth"],
                    ["areaBest", "Best today", "best"], ["areaDistance", "Distance", "distance"]]
            Label {
                required property var modelData
                objectName: modelData[0]
                width: column.width
                visible: sheet.info[modelData[2]] !== undefined && sheet.info[modelData[2]] !== ""
                text: modelData[1] + ": " + (sheet.info[modelData[2]] !== undefined ? sheet.info[modelData[2]] : "")
                wrapMode: Text.WordWrap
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
