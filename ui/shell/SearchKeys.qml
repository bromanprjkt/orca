pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic

// Shared touch keyboard. The target field controls echo and maximum length.
Rectangle {
    id: keys
    required property var host
    required property TextField field
    signal done()
    objectName: "searchKeys"
    property bool numbers: false
    property bool shift: false
    color: host.base
    readonly property real unit: width / 10
    function typeKey(key: string): void {
        if (key === "Selesai") { done(); return }
        if (key === "123" || key === "ABC") { numbers = !numbers; shift = false; return }
        if (key === "⇧" || key === "⇩" || key === "#+=" || key === "123+") { shift = !shift; return }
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
            model: keys.numbers ? (keys.shift ? ["[]{}#%^*+=", "_\\|~<>€£¥", "&;\"'\u0060$?"]
                                              : ["1234567890", "-/:;()$&@", ".,?!'+="])
                                : (keys.shift ? ["QWERTYUIOP", "ASDFGHJKL", "ZXCVBNM"] : ["qwertyuiop", "asdfghjkl", "zxcvbnm"])
            delegate: Row {
                id: line
                required property string modelData
                required property int index
                anchors.horizontalCenter: parent.horizontalCenter
                Key {
                    visible: line.index === 2
                    text: keys.numbers ? (keys.shift ? "123+" : "#+=") : (keys.shift ? "⇩" : "⇧")
                    width: keys.unit * 1.5
                    Accessible.name: keys.numbers ? "Ganti simbol" : "Ganti huruf besar atau kecil"
                }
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
