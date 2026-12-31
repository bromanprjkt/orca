pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic

Item {
    id: control
    required property var host
    required property string title
    required property string symbol
    property int percent: -1
    property bool writable: true
    property string unavailable: "Belum tersedia"
    readonly property bool available: percent >= 0 && percent <= 100
    signal adjusted(int percent)
    implicitWidth: 76
    implicitHeight: 218
    Slider {
        id: slider
        objectName: control.objectName + "Slider"
        width: parent.width
        height: parent.height - 56
        orientation: Qt.Vertical
        from: 0
        to: 100
        stepSize: 1
        enabled: control.available && control.writable
        padding: 1
        touchDragThreshold: 2
        Accessible.name: control.title
        Accessible.description: control.available ? control.percent + "%" + (control.writable ? "" : ", Hanya baca") : control.unavailable
        onMoved: {
            control.adjusted(Math.round(value))
            if (!pressed) value = Math.max(0, control.percent)
        }
        Binding {
            target: slider
            property: "value"
            value: Math.max(0, control.percent)
            when: !slider.pressed
            restoreMode: Binding.RestoreNone
        }
        handle: null
        background: GlassSurface {
            id: track
            host: control.host
            radius: Math.min(width / 2, 29)
            pressed: slider.pressed
            highlighted: slider.visualFocus
            tintStrength: 0.55
            Item {
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                anchors.margins: 1
                height: Math.max(0, (parent.height - 2) * slider.position)
                clip: true
                visible: control.available
                Rectangle {
                    width: parent.width
                    height: track.height - 2
                    y: parent.height - height
                    radius: track.radius - 1
                    color: "#f3f6f8"
                }
            }
            UiSymbol {
                name: control.symbol
                color: control.available && slider.position > 0.23 ? "#31637a" : "#edf3f5"
                width: Math.min(31, parent.width - 24)
                height: width
                anchors.horizontalCenter: parent.horizontalCenter
                anchors.bottom: parent.bottom
                anchors.bottomMargin: 18
            }
            Label {
                anchors.centerIn: parent
                text: control.available ? "" : "?"
                color: "#c4cdd2"
                font.pixelSize: 22
                Accessible.ignored: true
            }
        }
    }
    Label {
        anchors.top: slider.bottom
        anchors.topMargin: 7
        width: parent.width
        text: control.title + (control.available ? control.writable ? "" : "\nHanya baca" : "\n" + control.unavailable)
        color: "#e2e9ec"
        font.pixelSize: control.host.largeText ? 13 : 11
        horizontalAlignment: Text.AlignHCenter
        wrapMode: Text.WordWrap
        maximumLineCount: 3
    }
}
