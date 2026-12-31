pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic

Item {
    id: panel
    objectName: "keyboardPanel"
    required property var host
    required property TextField field
    property bool active: false
    property real panelHeight: 244
    property string actionText: "Selesai"
    property real progress: active ? 1 : 0
    signal done()
    signal dismissed()
    implicitHeight: Math.round(panelHeight * progress)
    height: implicitHeight
    visible: progress > 0
    enabled: active
    clip: true
    Behavior on progress {
        enabled: !panel.host.reduced
        NumberAnimation {
            duration: panel.host.motion.keyboard
            easing.type: Easing.BezierSpline
            easing.bezierCurve: panel.host.motion.curve
            onRunningChanged: panel.host.keyboardAnimating = running
        }
    }
    Component.onDestruction: if (host) host.keyboardAnimating = false
    Loader {
        width: panel.width
        height: panel.panelHeight
        active: panel.active || panel.progress > 0
        sourceComponent: SearchKeys {
            host: panel.host
            field: panel.field
            actionText: panel.actionText
            onDone: panel.done()
            onDismissed: panel.dismissed()
        }
    }
}
