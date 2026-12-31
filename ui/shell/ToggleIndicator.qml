import QtQuick

Rectangle {
    id: toggle
    property bool checked: false
    property bool reduced: false
    implicitWidth: 51
    implicitHeight: 31
    radius: height / 2
    color: checked ? "#248a50" : "#63636c"
    Behavior on color { enabled: !toggle.reduced; ColorAnimation { duration: 160 } }
    Rectangle {
        x: toggle.checked ? toggle.width - width - 2 : 2
        y: 2
        width: toggle.height - 4
        height: width
        radius: height / 2
        color: "white"
        Behavior on x { enabled: !toggle.reduced; NumberAnimation { duration: 220; easing.type: Easing.OutBack; easing.overshoot: 0.45 } }
    }
}
