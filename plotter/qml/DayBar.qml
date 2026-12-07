import QtQuick
import QtQuick.Controls.Basic

// The fishing call's day bar (spec 6.5): a full-width strip at the bottom or top of the chart page.
// Left: "Looking at" and the chosen time (a tap goes back to now). Track: the day window in 15 min
// steps, shaded before dawn and after dusk, a bar per step with the count of Fish areas (when
// `counts`), an empty mark for a step outside the call, the dawn, dusk and now labels and the thumb.
// A tap or a drag on the track picks a time (the drag is the owner-approved exception to tap-only)
// and shows the scrub row (<, now, >) on the chart side of the bar, at `scrubEdge` (the row's
// bar-side edge, in the parent's coordinates) and centered on `scrubCenter` (an x in the parent's
// coordinates); the row hides after `scrubHideAfterMs` with no touch
// on it or on the track. In "tap" mode a Hide button closes the bar at once and the bar hides after
// `hideAfterMs` with no touch on it; both emit hidden() (the page closes the bar). "always" mode
// has neither.
Rectangle {
    id: bar
    property var call: null              // FishingCall
    property string place: "bottom"      // "bottom" | "top"
    property string mode: "tap"          // "tap" | "always"
    property bool counts: true
    property string nightMode: "dim"     // the view's night setting: "dim" | "red" | "hide"
    property real scrubEdge: 0
    property real scrubCenter: x + width / 2
    property int hideAfterMs: 20000
    property int scrubHideAfterMs: 10000
    property bool scrubShown: false
    signal hidden()

    objectName: "dayBar"
    height: Units.mm(22)
    color: Theme.slotBackground

    readonly property var day: call ? call.day : ({})
    readonly property var steps: day.steps !== undefined ? day.steps : []
    readonly property real stepMs: 15 * 60000
    readonly property real stepW: steps.length > 0 ? track.width / steps.length : 0
    readonly property real maxCount: Math.max(1, ...steps.map(s => s.count))
    readonly property bool night: Theme.palette === "night"
    readonly property bool barsShown: counts && !(night && nightMode === "hide")

    // The x on the track of the time `ms` (a step's left edge for a step time).
    function xAt(ms) { return steps.length > 0 ? (ms - day.start) / stepMs * stepW : 0 }
    // Any touch on the bar or its scrub row keeps them up for their full delays.
    function touched() {
        if (hideTimer.running) hideTimer.restart()
        if (scrubShown) scrubTimer.restart()
    }

    onVisibleChanged: if (!visible) scrubShown = false

    Timer {
        id: hideTimer
        interval: bar.hideAfterMs
        running: bar.visible && bar.mode === "tap"
        onTriggered: bar.hidden()
    }
    Timer {
        id: scrubTimer
        interval: bar.scrubHideAfterMs
        onTriggered: bar.scrubShown = false
    }

    BigButton {
        id: lookingAt
        objectName: "lookingAtButton"
        anchors { left: parent.left; top: parent.top; bottom: parent.bottom; margins: Units.mm(1.5) }
        width: Units.mm(40)
        padding: Units.mm(1)
        contentItem: Column {
            spacing: Units.mm(0.5)
            Label {
                width: parent.width
                text: "Looking at"
                color: Theme.slotLabel
                font.pixelSize: Units.mm(3)
                horizontalAlignment: Text.AlignHCenter
            }
            Label {
                width: parent.width
                text: bar.day.lookingAt !== undefined ? bar.day.lookingAt : ""
                color: Theme.buttonText
                font.pixelSize: Units.mm(3.4)
                font.bold: true
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.WordWrap
                maximumLineCount: 2
                elide: Text.ElideRight
            }
        }
        onClicked: {
            bar.touched()
            if (bar.call) bar.call.backToNow()
        }
    }

    BigButton {
        id: hideButton
        objectName: "dayBarHide"
        visible: bar.mode === "tap"
        anchors { right: parent.right; verticalCenter: parent.verticalCenter; rightMargin: Units.mm(1.5) }
        text: "Hide"
        onClicked: bar.hidden()
    }

    Item {
        id: track
        objectName: "dayBarTrack"
        anchors {
            left: lookingAt.right
            right: hideButton.visible ? hideButton.left : parent.right
            top: parent.top
            bottom: parent.bottom
            leftMargin: Units.mm(2)
            rightMargin: Units.mm(2)
            topMargin: Units.mm(1.5)
            bottomMargin: Units.mm(1)
        }
        readonly property real labelsHeight: Units.mm(4.5)
        // The labels start right of "Tomorrow" while it shows.
        readonly property real labelsLeft: tomorrowLabel.visible ? tomorrowLabel.width + Units.mm(1) : 0

        // Night before dawn and after dusk.
        Rectangle {
            visible: bar.steps.length > 0
            width: Math.max(0, Math.min(track.width, bar.xAt(bar.day.dawn)))
            height: track.height - track.labelsHeight
            color: "#40000000"
        }
        Rectangle {
            visible: bar.steps.length > 0
            x: Math.max(0, Math.min(track.width, bar.xAt(bar.day.dusk)))
            width: track.width - x
            height: track.height - track.labelsHeight
            color: "#40000000"
        }

        Item {
            id: bars
            width: track.width
            height: track.height - track.labelsHeight
            Repeater {
                model: bar.steps
                Item {
                    required property var modelData
                    required property int index
                    x: index * bar.stepW
                    width: bar.stepW
                    height: bars.height
                    // A step outside the call: an empty mark on the base line.
                    Rectangle {
                        objectName: "dayBarEmpty"
                        visible: !modelData.inCall
                        anchors { bottom: parent.bottom; horizontalCenter: parent.horizontalCenter }
                        width: Math.max(2, parent.width - 2)
                        height: Units.mm(1.2)
                        color: "transparent"
                        border.color: Theme.slotLabel
                        border.width: 1
                    }
                    Rectangle {
                        objectName: "dayBarCount"
                        visible: modelData.inCall && bar.barsShown && modelData.count > 0
                        anchors { bottom: parent.bottom; horizontalCenter: parent.horizontalCenter }
                        width: Math.max(1, parent.width - 1)
                        height: parent.height * modelData.count / bar.maxCount
                        color: bar.night && bar.nightMode === "red" ? "#c00000" : "#35d07f"
                        opacity: bar.night && bar.nightMode === "dim" ? 0.45 : 1
                    }
                }
            }
        }

        // Dawn, dusk, now and tomorrow under the bars.
        Repeater {
            model: bar.steps.length === 0 ? [] : [
                { text: new Date(bar.day.dawn).toLocaleTimeString(Qt.locale("C"), "h:mm AP"), x: bar.xAt(bar.day.dawn) },
                { text: new Date(bar.day.dusk).toLocaleTimeString(Qt.locale("C"), "h:mm AP"), x: bar.xAt(bar.day.dusk) },
                { text: "Now", x: bar.day.nowIndex >= 0 ? (bar.day.nowIndex + 0.5) * bar.stepW : -1 }
            ]
            Label {
                required property var modelData
                visible: modelData.x >= 0 && modelData.x <= track.width
                x: Math.max(track.labelsLeft, Math.min(track.width - width, modelData.x - width / 2))
                y: track.height - track.labelsHeight
                text: modelData.text
                color: Theme.slotLabel
                font.pixelSize: Units.mm(3)
            }
        }
        Label {
            id: tomorrowLabel
            visible: bar.day.tomorrow === true
            y: track.height - track.labelsHeight
            text: "Tomorrow"
            color: Theme.slotText
            font.pixelSize: Units.mm(3)
            font.bold: true
        }

        // The thumb on the chosen step.
        Rectangle {
            readonly property real chosenMs: bar.call && bar.call.chosen ? bar.call.chosen.getTime() : NaN
            readonly property int index: Math.floor((chosenMs - bar.day.start) / bar.stepMs)
            visible: bar.steps.length > 0 && index >= 0 && index < bar.steps.length
            x: (index + 0.5) * bar.stepW - width / 2
            width: Math.max(2, Units.mm(0.8))
            height: track.height - track.labelsHeight
            color: Theme.slotText
            Rectangle {
                anchors { horizontalCenter: parent.horizontalCenter; top: parent.top }
                width: Units.mm(3)
                height: width
                radius: width / 2
                color: Theme.slotText
            }
        }

        // Tap or drag: the step under the finger.
        MouseArea {
            anchors.fill: parent
            preventStealing: true
            property int last: -1
            function pick(x) {
                if (bar.steps.length === 0 || !bar.call) return
                const i = Math.max(0, Math.min(bar.steps.length - 1, Math.floor(x / bar.stepW)))
                if (i === last) return
                last = i
                bar.call.choose(bar.steps[i].t)
            }
            onPressed: (mouse) => {
                last = -1
                pick(mouse.x)
                bar.scrubShown = true
                scrubTimer.restart()
                bar.touched()
            }
            onPositionChanged: (mouse) => {
                if (!pressed) return
                pick(mouse.x)
                bar.touched()
            }
        }
    }

    // <, now and > on the chart side of the bar.
    Row {
        id: scrubRow
        visible: bar.scrubShown
        spacing: Units.mm(3)
        x: bar.scrubCenter - bar.x - width / 2
        y: bar.place === "top" ? bar.scrubEdge - bar.y : bar.scrubEdge - bar.y - height
        BigButton {
            objectName: "scrubBack"
            text: "<"
            font.pixelSize: Units.mm(6)
            onClicked: { bar.touched(); if (bar.call) bar.call.stepBy(-1) }
        }
        BigButton {
            objectName: "scrubNow"
            contentItem: Item {
                Icon { anchors.centerIn: parent; width: Units.mm(7); height: width; name: "history" }
            }
            onClicked: { bar.touched(); if (bar.call) bar.call.backToNow() }
        }
        BigButton {
            objectName: "scrubForward"
            text: ">"
            font.pixelSize: Units.mm(6)
            onClicked: { bar.touched(); if (bar.call) bar.call.stepBy(1) }
        }
    }
}
