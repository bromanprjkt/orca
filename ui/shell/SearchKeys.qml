pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic

// The diskless preview has a pointer and no keyboard device.
Rectangle {
    id: keys
    required property var host
    required property TextField field
    signal done()
    objectName: "searchKeys"
    property bool numbers: false
    color: host.base
    readonly property real unit: width / 10
    function typeKey(key: string): void {
        if (key === "Selesai") { done(); return }
        if (key === "123" || key === "ABC") { numbers = !numbers; return }
        const erase = key === "Hapus"
        if (field.selectedText.length) field.remove(field.selectionStart, field.selectionEnd)
        else if (erase && field.cursorPosition) field.remove(field.cursorPosition - 1, field.cursorPosition)
        if (!erase) field.insert(field.cursorPosition, key === "Spasi" ? " " : key)
    }
    component Key: Button {
        id: key
        objectName: "key-" + text
        width: keys.unit; height: keys.height / 4
        focusPolicy: Qt.NoFocus
        onClicked: keys.typeKey(text)
        padding: 0
        background: Rectangle {
            anchors.fill: parent; anchors.margins: 2; radius: 8
            color: key.down ? keys.host.pressed : key.text === "Selesai" ? "#056ab5" : keys.host.surface
        }
        contentItem: Label {
            text: key.text; color: key.text === "Selesai" && !key.down ? "white" : keys.host.ink
            horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter
            font.pixelSize: text.length === 1 ? 18 : 14
        }
    }
    Column {
        width: parent.width
        Repeater {
            model: [keys.numbers ? "1234567890" : "qwertyuiop", "asdfghjkl", "zxcvbnm"]
            delegate: Row {
                id: line
                required property string modelData
                anchors.horizontalCenter: parent.horizontalCenter
                Repeater {
                    model: line.modelData.split("")
                    delegate: Key { required property string modelData; text: modelData }
                }
            }
        }
        Row {
            Key { text: keys.numbers ? "ABC" : "123"; width: keys.unit * 2 }
            Key { text: "Spasi"; width: keys.unit * 3 }
            Key { text: "Hapus"; width: keys.unit * 2.25 }
            Key { text: "Selesai"; width: keys.unit * 2.75 }
        }
    }
}
