import QtQuick
import QtQuick.Controls.Basic

// Every setting on big buttons, no keyboard: choice rows open a big list (a tap applies and
// closes), depth and panel diagonal rows are steppers.
Item {
    id: page
    required property QtObject settings // Settings
    property real rightInset: 0         // the tab bar strip over the page's right edge
    property QtObject call: null        // FishingCall: the cached call's generated time
    property QtObject fetcher: null     // CallFetcher; null: no Fishing call block
    property var window: null           // the app window: the Full screen row; null hides it
    property QtObject account: null     // AccountSession; null: no Account block
    property QtObject sync: null        // SyncEngine
    signal showAbout()

    objectName: "settingsPage"

    readonly property string depthUnit: settings.depthUnit
    readonly property real metresPerStep: depthUnit === "m" ? 0.5 : depthUnit === "fm" ? 0.9144 : 0.3048
    readonly property real metresPerUnit: depthUnit === "m" ? 1 : depthUnit === "fm" ? 1.8288 : 0.3048

    property string depthError: ""
    property string callUrlError: ""

    function choiceLabel(choices, value) {
        for (const c of choices) if (c.value === value) return c.label
        return String(value)
    }
    readonly property var depthUnits: [{ value: "ft", label: "Feet" }, { value: "m", label: "Meters" }, { value: "fm", label: "Fathoms" }]
    readonly property var speedUnits: [{ value: "kn", label: "Knots" }, { value: "mph", label: "mph" }, { value: "kmh", label: "km/h" }]
    readonly property var tempUnits: [{ value: "F", label: "Fahrenheit" }, { value: "C", label: "Celsius" }]
    readonly property var orientations: [{ value: "north", label: "North up" }, { value: "head", label: "Head up" }, { value: "course", label: "Course up" }]
    readonly property var paletteModes: [{ value: "auto", label: "Auto" }, { value: "day", label: "Day" }, { value: "dusk", label: "Dusk" }, { value: "night", label: "Night" }]
    readonly property var tabBarHides: [{ value: 0, label: "Off" }, { value: 5, label: "5 s" }, { value: 8, label: "8 s" }, { value: 15, label: "15 s" }, { value: 30, label: "30 s" }]
    readonly property var trackIntervals: [{ value: 1, label: "1 s" }, { value: 5, label: "5 s" }, { value: 10, label: "10 s" }, { value: 30, label: "30 s" }]
    readonly property var lineTypes: [{ value: "solid", label: "Solid" }, { value: "dashed", label: "Dashed" }, { value: "dotted", label: "Dotted" }, { value: "dashdot", label: "Dash-dot" }]
    readonly property var accountProjects: [{ value: "wa-creel", label: "wa-creel" }, { value: "wa-creel-staging", label: "wa-creel-staging" }]
    readonly property var trackDistances: [{ value: 5, label: "5 m" }, { value: 10, label: "10 m" }, { value: 25, label: "25 m" }]

    // Depth shown in the current depth unit.
    function depthText(m) {
        const v = m / metresPerUnit
        return depthUnit === "ft" ? Math.round(v) + " ft" : v.toFixed(1) + " " + depthUnit
    }
    function round4(x) { return Math.round(x * 10000) / 10000 }

    // "Oct 25 4:07 PM" in local time, or `none` for a missing or invalid time.
    readonly property var monthNames: ["Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"]
    function callTime(d, none) {
        if (!d || isNaN(d.getTime())) return none
        const two = n => (n < 10 ? "0" : "") + n
        return monthNames[d.getMonth()] + " " + d.getDate() + " " + (d.getHours() % 12 || 12) + ":" + two(d.getMinutes())
               + (d.getHours() < 12 ? " AM" : " PM")
    }

    // Why Settings refused the depths (Settings::depthsProblem), worded in the current depth unit.
    function problemText(p) {
        switch (p.code) {
        case "belowMin": return "Depths must be at least " + depthText(p.limitM) + "."
        case "aboveMax": return "Depths must be at most " + depthText(p.limitM) + "."
        case "shallowSafety": return "Shallow must be less than safety."
        case "safetyDeep": return "Safety must be less than deep."
        default: return "The depths could not be saved."
        }
    }

    // which: "shallow", "safety" or "deep"; dir: +1 or -1. A step that would pass the 0.5 or 60 m
    // limit lands on it (whole feet do not land there); a step from the limit itself is refused.
    function stepDepth(which, dir) {
        let d = { shallow: settings.shallowM, safety: settings.safetyM, deep: settings.deepM }
        const old = d[which]
        d[which] = round4(old + dir * metresPerStep)
        let p = settings.depthsProblem(d.shallow, d.safety, d.deep)
        if ((p.code === "belowMin" || p.code === "aboveMax") && old !== p.limitM) {
            d[which] = p.limitM
            p = settings.depthsProblem(d.shallow, d.safety, d.deep)
        }
        if (p.code === undefined && settings.setDepths(d.shallow, d.safety, d.deep)) {
            depthError = ""
            return
        }
        depthError = problemText(p)
    }
    function stepDiagonal(dir) {
        const v = Math.round((settings.panelDiagonalIn + dir * 0.1) * 10) / 10
        if (v >= 7 && v <= 15) settings.panelDiagonalIn = v
    }

    // Opens the big list; apply(value) is called with the tapped choice.
    function openList(title, choices, current, apply) {
        list.title = title
        list.choices = choices
        list.current = current
        list.apply = apply
        list.visible = true
    }

    component Stepper: Item {
        id: st
        property string title: ""
        property string value: ""
        property string valueName: ""
        signal minus()
        signal plus()
        width: column.width
        height: Units.mm(12)
        Label {
            anchors { left: parent.left; verticalCenter: parent.verticalCenter }
            text: st.title
            color: Theme.text
            font.pixelSize: Units.mm(4)
        }
        Row {
            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
            spacing: Units.mm(2)
            BigButton { objectName: st.valueName + "Minus"; width: Units.mm(14); text: "-"; onClicked: st.minus() }
            Label {
                objectName: st.valueName + "Value"
                width: Units.mm(24)
                height: Units.mm(12)
                text: st.value
                color: Theme.text
                font.pixelSize: Units.mm(4.5)
                font.bold: true
                horizontalAlignment: Text.AlignHCenter
                verticalAlignment: Text.AlignVCenter
            }
            BigButton { objectName: st.valueName + "Plus"; width: Units.mm(14); text: "+"; onClicked: st.plus() }
        }
    }
    component ChoiceRow: BigButton {
        property int wrapMode: Text.NoWrap // a long value wraps (up to 3 lines) instead of eliding
        width: column.width
        contentItem: Label {
            text: parent.text
            color: Theme.buttonText
            font: parent.font
            verticalAlignment: Text.AlignVCenter
            elide: Text.ElideRight
            wrapMode: parent.wrapMode
            maximumLineCount: parent.wrapMode === Text.NoWrap ? 1 : 3
        }
    }

    Flickable {
        id: scroller
        objectName: "settingsScroller"
        anchors.fill: parent
        anchors.margins: Units.mm(3)
        anchors.rightMargin: Units.mm(3) + page.rightInset
        contentWidth: width
        contentHeight: column.implicitHeight
        clip: true

        Column {
            id: column
            width: Math.max(Units.mm(100), Math.min(scroller.width, Units.mm(150)))
            spacing: Units.mm(2)

            ChoiceRow {
                objectName: "row-depthUnit"
                text: "Depth unit: " + page.choiceLabel(page.depthUnits, page.settings.depthUnit)
                onClicked: page.openList("Depth unit", page.depthUnits, page.settings.depthUnit, v => { page.settings.depthUnit = v; page.depthError = "" })
            }
            ChoiceRow {
                objectName: "row-speedUnit"
                text: "Speed unit: " + page.choiceLabel(page.speedUnits, page.settings.speedUnit)
                onClicked: page.openList("Speed unit", page.speedUnits, page.settings.speedUnit, v => page.settings.speedUnit = v)
            }
            ChoiceRow {
                objectName: "row-tempUnit"
                text: "Temperature unit: " + page.choiceLabel(page.tempUnits, page.settings.tempUnit)
                onClicked: page.openList("Temperature unit", page.tempUnits, page.settings.tempUnit, v => page.settings.tempUnit = v)
            }
            ChoiceRow {
                objectName: "row-applyOffset"
                text: "Apply transducer offset: " + (page.settings.applyDepthOffset ? "On" : "Off")
                onClicked: page.settings.applyDepthOffset = !page.settings.applyDepthOffset
            }

            Stepper {
                title: "Shallow depth"
                valueName: "shallow"
                value: page.depthText(page.settings.shallowM)
                onMinus: page.stepDepth("shallow", -1)
                onPlus: page.stepDepth("shallow", 1)
            }
            Stepper {
                title: "Safety depth"
                valueName: "safety"
                value: page.depthText(page.settings.safetyM)
                onMinus: page.stepDepth("safety", -1)
                onPlus: page.stepDepth("safety", 1)
            }
            Stepper {
                title: "Deep depth"
                valueName: "deep"
                value: page.depthText(page.settings.deepM)
                onMinus: page.stepDepth("deep", -1)
                onPlus: page.stepDepth("deep", 1)
            }
            Label {
                objectName: "depthError"
                visible: page.depthError !== ""
                width: column.width
                text: page.depthError
                color: Theme.text
                font.pixelSize: Units.mm(4)
                font.bold: true
                wrapMode: Text.WordWrap
            }
            Label {
                width: column.width
                text: "Chart depths are in feet"
                color: Theme.text
                font.pixelSize: Units.mm(3.5)
            }

            ChoiceRow {
                objectName: "row-orientation"
                text: "Orientation: " + page.choiceLabel(page.orientations, page.settings.orientation)
                onClicked: page.openList("Orientation", page.orientations, page.settings.orientation, v => page.settings.orientation = v)
            }
            ChoiceRow {
                objectName: "row-paletteMode"
                text: "Palette: " + page.choiceLabel(page.paletteModes, page.settings.paletteMode)
                onClicked: page.openList("Palette", page.paletteModes, page.settings.paletteMode, v => page.settings.paletteMode = v)
            }
            ChoiceRow {
                objectName: "row-tabBarHide"
                text: "Hide tab bar after: " + page.choiceLabel(page.tabBarHides, page.settings.tabBarHideS)
                onClicked: page.openList("Hide tab bar after", page.tabBarHides, page.settings.tabBarHideS, v => page.settings.tabBarHideS = v)
            }
            ChoiceRow {
                objectName: "row-chartNotice"
                text: "Chart notice: " + (page.settings.showChartNotice ? "On" : "Off")
                onClicked: page.settings.showChartNotice = !page.settings.showChartNotice
            }
            ChoiceRow {
                objectName: "row-fullscreen"
                visible: page.window !== null
                readonly property bool full: page.window !== null && page.window.visibility === Window.FullScreen
                text: "Full screen: " + (full ? "On" : "Off")
                onClicked: full ? page.window.showNormal() : page.window.showFullScreen()
            }
            Stepper {
                title: "Panel diagonal"
                valueName: "diagonal"
                value: page.settings.panelDiagonalIn.toFixed(1) + " in"
                onMinus: page.stepDiagonal(-1)
                onPlus: page.stepDiagonal(1)
            }
            ChoiceRow {
                objectName: "row-trackInterval"
                text: "Track interval: " + page.choiceLabel(page.trackIntervals, page.settings.trackIntervalS)
                onClicked: page.openList("Track interval", page.trackIntervals, page.settings.trackIntervalS, v => page.settings.trackIntervalS = v)
            }
            ChoiceRow {
                objectName: "row-trackDistance"
                text: "Track minimum distance: " + page.choiceLabel(page.trackDistances, page.settings.trackMinDistanceM)
                onClicked: page.openList("Track minimum distance", page.trackDistances, page.settings.trackMinDistanceM, v => page.settings.trackMinDistanceM = v)
            }
            ChoiceRow {
                objectName: "row-showHeadingLine"
                text: "Heading line: " + (page.settings.showHeadingLine ? "On" : "Off")
                onClicked: page.settings.showHeadingLine = !page.settings.showHeadingLine
            }
            ChoiceRow {
                objectName: "row-showCogLine"
                text: "COG line: " + (page.settings.showCogLine ? "On" : "Off")
                onClicked: page.settings.showCogLine = !page.settings.showCogLine
            }
            StepperRow {
                objectName: "row-cogLineMin"
                width: column.width
                title: "COG line time"
                valueName: "cogLineMin"
                value: page.settings.cogLineMin + " min"
                onMinus: page.settings.cogLineMin = Math.max(1, page.settings.cogLineMin - 1)
                onPlus: page.settings.cogLineMin = Math.min(60, page.settings.cogLineMin + 1)
            }
            ChoiceRow {
                objectName: "row-trackLineType"
                text: "Track line: " + page.choiceLabel(page.lineTypes, page.settings.trackLineType)
                onClicked: page.openList("Track line", page.lineTypes, page.settings.trackLineType, v => page.settings.trackLineType = v)
            }
            ChoiceRow {
                objectName: "row-trackColor"
                text: "Track color"
                onClicked: colorSheet.visible = true
                contentItem: Item {
                    Label {
                        anchors { left: parent.left; verticalCenter: parent.verticalCenter }
                        text: "Track color"
                        color: Theme.buttonText
                        font.pixelSize: Units.mm(4)
                    }
                    Rectangle {
                        objectName: "trackColorSwatch"
                        anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                        width: Units.mm(14)
                        height: Units.mm(7)
                        radius: Units.mm(1)
                        color: page.settings.trackColor
                        border.color: Theme.buttonBorder
                    }
                }
            }
            // Fishing call (spec 6.7): the wa-creel download. Per-view settings are in Setup.
            Column {
                visible: page.fetcher !== null
                width: column.width
                spacing: Units.mm(2)
                Label {
                    text: "Fishing call"
                    color: Theme.text
                    font.pixelSize: Units.mm(4.5)
                    font.bold: true
                }
                Label {
                    objectName: "callLastCheck"
                    text: "Last check: " + page.callTime(page.fetcher ? page.fetcher.lastCheck : null, "Never")
                    color: Theme.text
                    font.pixelSize: Units.mm(4)
                }
                Label {
                    objectName: "callGenerated"
                    text: "Call from: " + page.callTime(page.call ? page.call.generated : null, "None yet")
                    color: Theme.text
                    font.pixelSize: Units.mm(4)
                }
                BigButton {
                    objectName: "callUpdateNow"
                    width: Units.mm(40)
                    text: page.fetcher && page.fetcher.busy ? "Checking..." : "Update now"
                    enabled: !(page.fetcher && page.fetcher.busy)
                    onClicked: page.fetcher.updateNow()
                }
                Label {
                    objectName: "callResult"
                    visible: text !== ""
                    width: column.width
                    text: page.fetcher ? page.fetcher.lastResult : ""
                    color: Theme.text
                    font.pixelSize: Units.mm(4)
                    wrapMode: Text.WordWrap
                }
                Row {
                    spacing: Units.mm(2)
                    ChoiceRow {
                        objectName: "row-callBaseUrl"
                        wrapMode: Text.WrapAnywhere
                        width: column.width - urlDefault.width - parent.spacing
                        text: "Base URL: " + page.settings.callBaseUrl
                        onClicked: keyboard.open("Base URL", page.settings.callBaseUrl, 80)
                    }
                    // Puts the shipped URL back.
                    BigButton {
                        id: urlDefault
                        objectName: "callBaseUrlDefault"
                        width: Units.mm(25)
                        text: "Default"
                        onClicked: { page.callUrlError = ""; page.settings.resetCallBaseUrl() }
                    }
                }
                Label {
                    objectName: "callBaseUrlError"
                    visible: page.callUrlError !== ""
                    width: column.width
                    text: page.callUrlError
                    color: Theme.text
                    font.pixelSize: Units.mm(4)
                    font.bold: true
                    wrapMode: Text.WordWrap
                }
            }
            // Account (account sync): sign in with a code, then the catches and tracks sync. A long press
            // on the header opens the project choice (wa-creel or staging), kept off the main list.
            Column {
                objectName: "accountSection"
                visible: page.account !== null
                width: column.width
                spacing: Units.mm(2)
                Item {
                    width: parent.width
                    height: Units.mm(12)
                    Label {
                        objectName: "accountHeader"
                        anchors.verticalCenter: parent.verticalCenter
                        text: "Account"
                        color: Theme.text
                        font.pixelSize: Units.mm(4.5)
                        font.bold: true
                    }
                    MouseArea {
                        anchors.fill: parent
                        onPressed: holdTimer.restart()
                        onReleased: holdTimer.stop()
                        onCanceled: holdTimer.stop()
                    }
                    Timer {
                        id: holdTimer
                        interval: 1000
                        onTriggered: page.openList("Account project", page.accountProjects, page.settings.accountProject,
                                                   v => page.settings.accountProject = v)
                    }
                }
                Column {
                    visible: page.account !== null && page.account.state === "signedOut"
                    width: parent.width
                    spacing: Units.mm(2)
                    BigButton {
                        objectName: "accountSignIn"
                        width: Units.mm(40)
                        text: "Sign in"
                        onClicked: page.account.signIn()
                    }
                    Label {
                        objectName: "accountMessage"
                        visible: text !== ""
                        width: parent.width
                        text: page.account ? page.account.message : ""
                        color: Theme.text
                        font.pixelSize: Units.mm(4)
                        wrapMode: Text.WordWrap
                    }
                }
                Column {
                    visible: page.account !== null && page.account.state === "waitingForCode"
                    width: parent.width
                    spacing: Units.mm(2)
                    Label {
                        objectName: "accountGoTo"
                        width: parent.width
                        text: page.account ? "Scan, or go to " + page.account.verificationUrl + ", and enter" : ""
                        color: Theme.text
                        font.pixelSize: Units.mm(4)
                        wrapMode: Text.WrapAnywhere
                    }
                    Row {
                        // the QR code beside the code, so the section stays short
                        spacing: Units.mm(4)
                        QrCode {
                            // the address only: Google does not take the code in the address
                            objectName: "accountQr"
                            width: Units.mm(30)
                            text: page.account ? page.account.verificationUrl : ""
                        }
                        Column {
                            anchors.verticalCenter: parent.verticalCenter
                            spacing: Units.mm(2)
                            Label {
                                objectName: "accountCode"
                                text: page.account ? page.account.userCode : ""
                                color: Theme.text
                                font.pixelSize: Units.mm(12) // cap height about 8.5 mm
                                font.bold: true
                                font.letterSpacing: Units.mm(1)
                            }
                            BigButton {
                                objectName: "accountCancel"
                                width: Units.mm(40)
                                text: "Cancel"
                                onClicked: page.account.cancelSignIn()
                            }
                        }
                    }
                }
                Column {
                    visible: page.account !== null && page.account.state === "signedIn"
                    width: parent.width
                    spacing: Units.mm(2)
                    Label {
                        objectName: "accountSignedInAs"
                        width: parent.width
                        text: page.account ? "Signed in as " + page.account.email : ""
                        color: Theme.text
                        font.pixelSize: Units.mm(4)
                        wrapMode: Text.WrapAnywhere
                    }
                    Label {
                        objectName: "accountStatus"
                        width: parent.width
                        text: page.sync ? page.sync.status : ""
                        color: Theme.text
                        font.pixelSize: Units.mm(4)
                        wrapMode: Text.WordWrap
                    }
                    Label {
                        objectName: "accountPending"
                        visible: page.sync !== null && page.sync.pending > 0
                        text: page.sync ? page.sync.pending + (page.sync.pending === 1 ? " item waiting" : " items waiting") : ""
                        color: Theme.text
                        font.pixelSize: Units.mm(4)
                    }
                    Row {
                        spacing: Units.mm(2)
                        BigButton {
                            objectName: "accountSyncNow"
                            width: Units.mm(40)
                            text: "Sync now"
                            enabled: page.sync !== null && !page.sync.running
                            onClicked: page.sync.syncNow()
                        }
                        BigButton {
                            objectName: "accountSignOut"
                            width: Units.mm(40)
                            text: "Sign out"
                            onClicked: {
                                const n = page.sync ? page.sync.pendingForSignOut() : 0
                                if (n > 0) {
                                    signOutConfirm.waiting = n
                                    signOutConfirm.visible = true
                                } else {
                                    page.account.signOut()
                                }
                            }
                        }
                    }
                }
            }
            ChoiceRow {
                objectName: "aboutButton"
                text: "About"
                onClicked: page.showAbout()
            }
        }
    }

    // The big list: covers the page while open.
    Rectangle {
        id: list
        objectName: "settingsList"
        property string title: ""
        property var choices: []
        property var current: null
        property var apply: null
        anchors { fill: parent; rightMargin: page.rightInset }
        visible: false
        color: Theme.background

        MouseArea { anchors.fill: parent } // swallow touches

        Label {
            anchors { left: parent.left; verticalCenter: listDone.verticalCenter; leftMargin: Units.mm(3) }
            text: list.title
            color: Theme.text
            font.pixelSize: Units.mm(5)
            font.bold: true
        }
        BigButton {
            id: listDone
            objectName: "listDone"
            anchors { right: parent.right; top: parent.top; margins: Units.mm(2) }
            width: Math.max(implicitWidth, Units.mm(25))
            text: "Done"
            onClicked: list.visible = false
        }
        Flickable {
            anchors { top: listDone.bottom; left: parent.left; right: parent.right; bottom: parent.bottom; margins: Units.mm(2) }
            contentHeight: choiceColumn.implicitHeight
            clip: true
            Column {
                id: choiceColumn
                spacing: Units.mm(1.5)
                Repeater {
                    model: list.choices
                    BigButton {
                        required property var modelData
                        objectName: "choice-" + modelData.value
                        width: Units.mm(60)
                        text: modelData.label
                        highlighted: list.current === modelData.value
                        onClicked: { list.apply(modelData.value); list.visible = false }
                    }
                }
            }
        }
    }

    // The sign out confirm: covers the page while open, like the Tracks page delete confirm.
    Rectangle {
        id: signOutConfirm
        objectName: "signOutConfirm"
        property int waiting: 0
        anchors { fill: parent; rightMargin: page.rightInset }
        visible: false
        color: Theme.background

        MouseArea { anchors.fill: parent } // swallow touches

        Column {
            anchors.centerIn: parent
            width: parent.width - Units.mm(12)
            spacing: Units.mm(4)
            Label {
                objectName: "signOutConfirmText"
                width: parent.width
                horizontalAlignment: Text.AlignHCenter
                text: signOutConfirm.waiting + (signOutConfirm.waiting === 1 ? " item hasn't" : " items haven't")
                      + " synced yet. Sign out anyway?"
                color: Theme.text
                font.pixelSize: Units.mm(5)
                font.bold: true
                wrapMode: Text.WordWrap
            }
            Row {
                anchors.horizontalCenter: parent.horizontalCenter
                spacing: Units.mm(4)
                BigButton {
                    objectName: "signOutConfirmNo"
                    width: Units.mm(35)
                    text: "Cancel"
                    onClicked: signOutConfirm.visible = false
                }
                BigButton {
                    objectName: "signOutConfirmYes"
                    width: Units.mm(35)
                    text: "Sign out"
                    onClicked: {
                        signOutConfirm.visible = false
                        page.account.signOut()
                    }
                }
            }
        }
    }

    Keyboard {
        id: keyboard
        rightInset: page.rightInset
        onAccepted: (text) => {
            const url = text.trim()
            page.settings.callBaseUrl = url
            page.callUrlError = page.settings.callBaseUrl === url ? "" : "Not a valid http or https URL"
        }
    }

    TrackColorSheet {
        id: colorSheet
        settings: page.settings
        lineType: page.settings.trackLineType
        anchors { fill: parent; rightMargin: page.rightInset }
    }
}
