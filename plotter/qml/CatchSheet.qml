import QtQuick
import QtQuick.Controls.Basic

// A logged catch's sheet (spec 6.4): its title, position and area line, then the species (one
// button each, the chosen one highlighted; a species can be changed but not cleared, like wa-creel),
// the outcome (Retained or Released; a second tap on the chosen one clears it) and Delete, which
// asks "Delete this catch?" first. Every tap writes at once through `log` (CatchLog); the sheet
// shows while `catchId` is not "" and closes itself when the catch is gone. An in-page item like
// AreaSheet, not a Popup, so the touch lock stays above; the page places it. Tap only: the rows
// that do not fit are laid in pages that the footer's buttons step through. Done closes it and
// keeps the catch, even with empty fields.
// The phone photo, when its file is on disk, tops the first page (spec 6.4); a tap opens it full screen.
Rectangle {
    id: sheet
    objectName: "catchSheet"
    property var log: null
    property string catchId: ""
    property int page: 0
    readonly property int pageCount: pageStarts.length
    property bool confirming: false // "Delete this catch?" shows
    // While set, each paginate shows the page the confirm row is on (its Flow settles its height
    // after the first one); a step by hand or the end of the question ends it.
    property bool seekConfirm: false
    onConfirmingChanged: if (!confirming) seekConfirm = false
    signal closed()

    // Re-read when the catch, the log or any catch changes; a catch that is gone closes the sheet.
    property var info: ({})
    function refresh() {
        info = sheet.log !== null && catchId !== "" ? sheet.log.info(catchId) : ({})
        if (catchId !== "" && info.id === undefined) sheet.closed()
    }
    onCatchIdChanged: {
        viewer.visible = false
        page = 0
        confirming = false
        refresh()
    }
    onLogChanged: refresh()
    Connections {
        target: sheet.log
        ignoreUnknownSignals: true
        function onCatchesChanged() { sheet.refresh() }
    }

    readonly property real pad: Units.mm(3)
    readonly property real gap: Units.mm(1.5)
    readonly property real footerHeight: Units.mm(12)
    // The y of the first row of each page in the body (the AreaSheet pattern).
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
        // Delete's confirm row can wrap onto the next page: show its page at once.
        if (seekConfirm && confirmRow.visible) {
            let k = 0
            for (let i = 0; i < starts.length; ++i) if (starts[i] <= confirmRow.y + 0.5) k = i
            page = k
        }
    }
    onPageCountChanged: if (page >= pageCount) page = pageCount - 1

    visible: catchId !== ""
    color: Theme.background
    border.color: Theme.buttonBorder
    radius: Units.mm(1.5)
    z: 10
    // Swallow touches so the chart underneath does not pan or pick a pin or an area.
    MouseArea { anchors.fill: parent; onWheel: (w) => w.accepted = true }

    Label {
        id: title
        objectName: "catchTitle"
        anchors { left: parent.left; right: parent.right; top: parent.top; margins: sheet.pad }
        text: sheet.info.title !== undefined ? sheet.info.title : ""
        wrapMode: Text.WordWrap
        color: Theme.text
        font.pixelSize: Units.mm(5)
        font.bold: true
    }

    // The rows, under the title, the shown page's rows only.
    Item {
        id: body
        anchors {
            left: parent.left
            right: parent.right
            top: title.bottom
            bottom: footer.top
            leftMargin: sheet.pad
            rightMargin: sheet.pad
            topMargin: sheet.gap
            bottomMargin: sheet.gap
        }
        onHeightChanged: sheet.paginate()

        // The shown page, cut at the next page's first row, so no row shows in part.
        Item {
            objectName: "catchPage"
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
                // The phone's photo, when its file is here: 30 mm tall, aspect kept. A tap opens it full screen.
                Item {
                    objectName: "catchPhoto"
                    width: column.width
                    visible: sheet.info.photo !== undefined && sheet.info.photo !== ""
                    height: visible ? Units.mm(30) : 0
                    Image {
                        anchors.fill: parent
                        source: sheet.info.photo !== undefined ? sheet.info.photo : ""
                        fillMode: Image.PreserveAspectFit
                        horizontalAlignment: Image.AlignLeft
                        asynchronous: true
                        sourceSize.height: 600
                    }
                    MouseArea { anchors.fill: parent; onClicked: viewer.visible = true }
                }
                Label {
                    objectName: "catchPosition"
                    width: column.width
                    text: sheet.info.position !== undefined ? sheet.info.position : ""
                    wrapMode: Text.WordWrap
                    color: Theme.text
                    font.pixelSize: Units.mm(4)
                }
                Label {
                    objectName: "catchArea"
                    width: column.width
                    visible: text !== ""
                    text: sheet.info.area !== undefined ? sheet.info.area : ""
                    wrapMode: Text.WordWrap
                    color: Theme.text
                    font.pixelSize: Units.mm(4)
                }
                Label {
                    width: column.width
                    text: "Species"
                    color: Theme.text
                    font.pixelSize: Units.mm(4)
                    font.bold: true
                }
                Flow {
                    width: column.width
                    spacing: Units.mm(1.5)
                    Repeater {
                        model: sheet.log !== null ? sheet.log.speciesList : []
                        BigButton {
                            required property string modelData
                            objectName: "catchSpecies-" + modelData
                            text: modelData
                            highlighted: sheet.info.species === modelData
                            // Never cleared once set: the chosen one takes no second write.
                            onClicked: if (!highlighted) sheet.log.setSpecies(sheet.catchId, modelData)
                        }
                    }
                }
                Label {
                    width: column.width
                    text: "Outcome"
                    color: Theme.text
                    font.pixelSize: Units.mm(4)
                    font.bold: true
                }
                Flow {
                    width: column.width
                    spacing: Units.mm(1.5)
                    Repeater {
                        model: [["retained", "Retained"], ["released", "Released"]]
                        BigButton {
                            required property var modelData
                            objectName: "catchOutcome-" + modelData[0]
                            text: modelData[1]
                            highlighted: sheet.info.outcome === modelData[0]
                            onClicked: sheet.log.setOutcome(sheet.catchId, highlighted ? "" : modelData[0])
                        }
                    }
                }
                BigButton {
                    objectName: "catchDelete"
                    visible: !sheet.confirming
                    text: "Delete"
                    onClicked: {
                        sheet.confirming = true
                        sheet.seekConfirm = true
                    }
                }
                // In Delete's place while it asks.
                Flow {
                    id: confirmRow
                    width: column.width
                    visible: sheet.confirming
                    spacing: Units.mm(1.5)
                    Label {
                        objectName: "catchDeleteQuestion"
                        visible: sheet.confirming
                        height: Units.mm(12)
                        verticalAlignment: Text.AlignVCenter
                        text: "Delete this catch?"
                        color: Theme.text
                        font.pixelSize: Units.mm(4)
                    }
                    BigButton {
                        objectName: "catchDeleteYes"
                        text: "Delete"
                        onClicked: {
                            sheet.confirming = false
                            sheet.log.remove(sheet.catchId)
                        }
                    }
                    BigButton {
                        objectName: "catchDeleteNo"
                        text: "Cancel"
                        onClicked: sheet.confirming = false
                    }
                }
            }
        }
    }

    // The photo full screen (the chart page behind the sheet): a tap anywhere closes it.
    Rectangle {
        id: viewer
        objectName: "catchPhotoFull"
        parent: sheet.parent
        anchors.fill: parent
        z: sheet.z + 10
        visible: false
        color: "black"
        Image {
            id: full
            anchors.fill: parent
            source: viewer.visible && sheet.info.photo !== undefined ? sheet.info.photo : ""
            fillMode: Image.PreserveAspectFit
            asynchronous: true
            sourceSize: Qt.size(1920, 1920)
        }
        MouseArea { anchors.fill: parent; onClicked: viewer.visible = false }
    }

    Item {
        id: footer
        anchors { left: parent.left; right: parent.right; bottom: parent.bottom; margins: sheet.pad }
        height: sheet.footerHeight
        Row {
            spacing: Units.mm(1)
            visible: sheet.pageCount > 1
            BigButton {
                objectName: "catchPrev"
                text: "<"
                enabled: sheet.page > 0
                onClicked: {
                    sheet.seekConfirm = false
                    sheet.page = Math.max(0, sheet.page - 1)
                }
            }
            Label {
                objectName: "catchPageLabel"
                anchors.verticalCenter: parent.verticalCenter
                text: (sheet.page + 1) + " of " + sheet.pageCount
                color: Theme.text
                font.pixelSize: Units.mm(3.5)
            }
            BigButton {
                objectName: "catchNext"
                text: ">"
                enabled: sheet.page < sheet.pageCount - 1
                onClicked: {
                    sheet.seekConfirm = false
                    sheet.page = Math.min(sheet.pageCount - 1, sheet.page + 1)
                }
            }
        }
        BigButton {
            objectName: "catchDone"
            anchors.right: parent.right
            text: "Done"
            onClicked: sheet.closed()
        }
    }
}
