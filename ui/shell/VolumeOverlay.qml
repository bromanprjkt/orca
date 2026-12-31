pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic

Item {
    id: overlay
    required property var host
    readonly property var keys: host.deviceKeys
    readonly property int percent: keys?.volumePercent ?? -1
    readonly property bool available: percent >= 0 && percent <= 100
    property bool shown: false
    property bool compact: false
    property int presses: 0
    property real entrance: shown ? 1 : 0
    property real narrow: compact ? 1 : 0
    readonly property bool animating: entranceMotion.running || widthMotion.running || levelMotion.running
    objectName: "volumeNotice"
    visible: entrance > 0 && !host.screenOff && host.panel !== "controls"
    width: 56 - narrow * 42
    height: 174 - narrow * 42
    x: Math.round(12 - (1 - entrance) * 78)
    y: Math.round(Math.max(72, host.height * 0.22))
    opacity: entrance
    Accessible.role: Accessible.Indicator
    readonly property string status: keys?.volumeBusy ? "Memeriksa audio…"
        : keys?.volumeStatus || "Audio belum tersedia. Pengendali volume belum ditemukan."
    Accessible.name: available ? "Volume " + percent + "%" : status

    function present(fromKey: bool): void {
        if (host.screenOff || host.panel === "controls") return
        if (!shown) { compact = false; presses = 0 }
        shown = true
        hideDelay.restart()
        if (fromKey) {
            presses++
            if (presses >= 3 && burst.running) compact = true
            burst.restart()
            if (keys?.volumeHeld && !compact && !holdDelay.running) holdDelay.start()
        }
    }
    Behavior on entrance {
        enabled: !overlay.host.reduced
        NumberAnimation { id: entranceMotion; duration: overlay.shown ? 220 : 180; easing.type: Easing.BezierSpline; easing.bezierCurve: overlay.host.motion.curve }
    }
    Behavior on narrow {
        enabled: !overlay.host.reduced
        NumberAnimation { id: widthMotion; duration: 300; easing.type: Easing.BezierSpline; easing.bezierCurve: overlay.host.motion.curve }
    }
    GlassSurface {
        id: capsule
        anchors.fill: parent
        host: overlay.host
        radius: Math.min(width / 2, 22)
        tintStrength: 0.7
        motionOffset: overlay.entrance + overlay.narrow
        property real level: overlay.available ? overlay.percent / 100 : 0
        Behavior on level {
            enabled: !overlay.host.reduced
            NumberAnimation { id: levelMotion; duration: 100; easing.type: Easing.OutCubic }
        }
        Item {
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            anchors.margins: 1
            height: Math.max(0, (parent.height - 2) * capsule.level)
            clip: true
            visible: overlay.available
            Rectangle {
                width: parent.width
                height: capsule.height - 2
                y: parent.height - height
                radius: capsule.radius - 1
                color: "#f3f6f8"
            }
        }
        UiSymbol {
            name: "speaker"
            width: 26
            height: 26
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.bottom: parent.bottom
            anchors.bottomMargin: 15
            color: overlay.available && capsule.level > 0.25 ? "#31637a" : "white"
            opacity: 1 - overlay.narrow
            visible: opacity > 0
        }
        Label {
            anchors.centerIn: parent
            text: "?"
            color: "#c4cdd2"
            visible: !overlay.available && overlay.narrow < 0.6
            font.pixelSize: 20
            Accessible.ignored: true
        }
    }
    GlassSurface {
        host: overlay.host
        x: overlay.width + 10
        y: (overlay.height - height) / 2
        width: Math.min(190, overlay.host.width - overlay.width - 48)
        height: message.implicitHeight + 22
        radius: 18
        tintStrength: 0.86
        visible: !overlay.available
        Label {
            id: message
            objectName: "volumeUnavailableMessage"
            anchors.fill: parent
            anchors.margins: 11
            text: overlay.status
            color: "white"
            font.pixelSize: 13
            textFormat: Text.PlainText
            wrapMode: Text.WordWrap
        }
    }
    Timer { id: hideDelay; interval: overlay.available ? 1600 : 3000; onTriggered: { if (overlay.keys?.volumeHeld) restart(); else overlay.shown = false } }
    Timer { id: holdDelay; interval: 520; onTriggered: if (overlay.shown && overlay.keys?.volumeHeld) overlay.compact = true }
    Timer { id: burst; interval: 600; onTriggered: overlay.presses = 0 }
    Connections {
        target: overlay.keys
        function onVolumeRequested() { overlay.present(true) }
        function onVolumeMessageChanged() { if (overlay.keys?.volumeMessage) overlay.present(false) }
        function onVolumeHeldChanged() {
            if (!overlay.keys.volumeHeld) { holdDelay.stop(); if (overlay.shown) hideDelay.restart() }
        }
    }
}
