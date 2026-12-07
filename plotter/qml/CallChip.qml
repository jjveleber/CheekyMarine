import QtQuick
import QtQuick.Controls.Basic

// The fishing call's age chip (spec 6.5): the call's own line, "Call from 06:12, good to 21:30".
// `alert` (stale, missing or no call for this time) gives it the notice look and bold text.
Rectangle {
    id: chip
    property string text
    property bool alert: false

    radius: height / 2
    color: alert ? Theme.noticeBackground : Theme.slotBackground
    border.color: alert ? Theme.noticeText : "transparent"
    border.width: alert ? Math.max(1, Units.mm(0.4)) : 0
    width: label.implicitWidth + Units.mm(6)
    height: label.implicitHeight + Units.mm(2)
    // Takes its own tap, so a tap on it is not a plain tap on the map.
    TapHandler { gesturePolicy: TapHandler.WithinBounds }
    Label {
        id: label
        anchors.centerIn: parent
        text: chip.text
        color: chip.alert ? Theme.noticeText : Theme.slotText
        font.pixelSize: Units.mm(4)
        font.bold: chip.alert
    }
}
