pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic

FocusScope {
    id: screen
    required property var host
    readonly property var lock: host.screenLock
    readonly property bool compact: height < 540
    property bool entering: !lock.ready
    property real pinReveal: entering ? 1 : 0
    Behavior on pinReveal {
        enabled: !screen.host.reduced
        NumberAnimation {
            duration: 300
            easing.type: Easing.BezierSpline
            easing.bezierCurve: screen.host.motion.curve
            onRunningChanged: screen.host.secureAnimating = running
        }
    }
    Component.onDestruction: if (host) host.secureAnimating = false
    objectName: "lockScreen"
    focus: true
    function reveal(destination = ""): void {
        if (!lock.ready || lock.screenOff) return
        host.unlockDestination = destination
        if (lock.configured) entering = true
        else lock.dismiss()
    }
    function cancelPin(): void {
        host.unlockDestination = ""
        entering = false
    }
    Keys.onEscapePressed: if (lock.ready && !lock.busy) cancelPin()
    Wallpaper { anchors.fill: parent; soft: screen.entering }
    Rectangle {
        anchors.fill: parent
        color: screen.entering ? (screen.host.opaque ? "#263537" : "#88242b2e") : "transparent"
        gradient: screen.entering ? null : shade
        Gradient {
            id: shade
            GradientStop { position: 0; color: "#71000e16" }
            GradientStop { position: 0.43; color: "#08000e16" }
            GradientStop { position: 1; color: "#65000e16" }
        }
    }
    StatusStrip { host: screen.host; width: screen.width; secure: true }
    Item {
        anchors.fill: parent
        visible: screen.pinReveal < 1
        enabled: !screen.entering
        opacity: 1 - screen.pinReveal
        transform: Translate { y: Math.round(-55 * screen.pinReveal) }
        DragHandler {
            target: null
            xAxis.enabled: false
            property bool opening: false
            onActiveTranslationChanged: if (activeTranslation.y < -48) opening = true
            onActiveChanged: {
                if (active) opening = false
                else if (opening) { opening = false; screen.reveal() }
            }
        }
        ClockFace {
            host: screen.host
            width: parent.width
            y: screen.compact ? 52 : Math.round(screen.height * 0.09)
            showLock: true
            compact: screen.compact
            timeName: "lockTime"
        }
        Label {
            visible: screen.host.battery.charging && screen.host.battery.percent >= 0
            anchors.horizontalCenter: parent.horizontalCenter
            y: screen.compact ? 213 : screen.height * 0.35
            text: "Mengisi daya · " + screen.host.battery.percent + "%"
            font.pixelSize: 15
            font.weight: Font.Medium
            color: "white"
        }
        component LockAction: Button {
            id: action
            required property string symbol
            width: 52
            height: 52
            anchors.bottom: parent.bottom
            anchors.bottomMargin: screen.compact ? 73 : 102
            background: GlassSurface {
                host: screen.host
                radius: 26
                pressed: action.down
                highlighted: action.visualFocus
                tintStrength: 0.3
            }
            contentItem: UiSymbol { name: action.symbol; anchors.centerIn: parent; width: 25; height: 25 }
            Keys.onReturnPressed: click()
        }
        LockAction {
            objectName: "lockQuiet"
            symbol: "focus"
            anchors.left: parent.left
            anchors.leftMargin: screen.compact ? 24 : 35
            Accessible.name: screen.host.quiet ? "Matikan Jangan Ganggu" : "Aktifkan Jangan Ganggu"
            Accessible.checkable: true
            Accessible.checked: screen.host.quiet
            onClicked: screen.host.toggle("quiet")
            Rectangle { visible: screen.host.quiet; anchors.right: parent.right; width: 9; height: 9; radius: 5; color: "#98e5c2" }
        }
        LockAction {
            objectName: "lockCamera"
            symbol: "camera-glyph"
            anchors.right: parent.right
            anchors.rightMargin: screen.compact ? 24 : 35
            Accessible.name: "Buka kunci untuk Kamera"
            onClicked: screen.reveal("Kamera")
        }
        Button {
            id: open
            objectName: "unlockAction"
            anchors.bottom: parent.bottom
            anchors.bottomMargin: 25
            anchors.horizontalCenter: parent.horizontalCenter
            width: parent.width - 32
            height: 48
            focus: visible
            text: screen.lock.configured ? "Usap ke atas untuk memasukkan PIN" : "Usap ke atas untuk membuka"
            Accessible.name: screen.lock.configured ? "Masukkan PIN" : "Buka layar"
            background: Rectangle { color: "transparent"; radius: 12; border.color: open.visualFocus ? "white" : "transparent" }
            contentItem: Label {
                text: open.text
                color: "white"
                font.weight: Font.Medium
                font.pixelSize: screen.compact ? 13 : 14
                horizontalAlignment: Text.AlignHCenter
                verticalAlignment: Text.AlignVCenter
                wrapMode: Text.WordWrap
            }
            onClicked: screen.reveal()
            Keys.onReturnPressed: click()
        }
    }
    Loader {
        anchors.fill: parent
        anchors.topMargin: 48
        active: screen.entering || screen.pinReveal > 0
        enabled: screen.entering
        focus: screen.entering
        opacity: screen.pinReveal
        transform: Translate { y: Math.round(70 * (1 - screen.pinReveal)) }
        sourceComponent: UnlockPad { host: screen.host; onCancel: screen.cancelPin() }
    }
    Rectangle {
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 10
        width: Math.min(134, parent.width * 0.36)
        height: 5
        radius: 3
        color: "white"
    }
}
