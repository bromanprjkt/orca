pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

Item {
    id: keys
    required property var host
    property TextField field: null
    property bool inputEnabled: !!field && field.enabled && !field.readOnly
    signal done()
    signal dismissed()
    signal textEntered(string text)
    signal backspace()
    objectName: "searchKeys"
    property bool numbers: false
    property bool shift: false
    property string actionText: "Selesai"
    readonly property bool editable: inputEnabled
    readonly property int toolbarHeight: height >= 220 ? 44 : 0
    readonly property real unit: (width - 4) / 10
    readonly property real rowHeight: (height - toolbarHeight) / 4
    readonly property real modifierWidth: Math.max(44, unit * 1.5)
    implicitHeight: 244
    function typeKey(key: string): void {
        if (key === "Selesai") { done(); return }
        if (!editable) return
        if (key === "123" || key === "ABC") { numbers = !numbers; shift = false; return }
        if (key === "Shift" || key === "#+=" || key === "123+") { shift = !shift; return }
        if (!field) {
            if (key === "Hapus") backspace()
            else textEntered(key === "Spasi" ? " " : key)
            if (!numbers && key !== "Hapus" && key !== "Spasi") shift = false
            return
        }
        field.forceActiveFocus()
        const erase = key === "Hapus"
        if (field.selectionStart !== field.selectionEnd) {
            const start = field.selectionStart
            field.remove(start, field.selectionEnd)
            field.cursorPosition = start
        } else if (erase && field.cursorPosition) {
            const end = field.cursorPosition
            let start = end - 1
            const code = field.text.charCodeAt(start)
            if (code >= 0xdc00 && code <= 0xdfff && start > 0) {
                const previous = field.text.charCodeAt(start - 1)
                if (previous >= 0xd800 && previous <= 0xdbff) start--
            }
            field.remove(start, end)
        }
        if (!erase) field.insert(field.cursorPosition, key === "Spasi" ? " " : key)
        if (!numbers && !erase && key !== "Spasi") shift = false
    }
    GlassSurface {
        anchors.fill: parent
        host: keys.host
        light: !keys.host.dark
        tintStrength: 0.94
        radius: 16
        edgeLighting: false
    }
    RowLayout {
        width: parent.width - 8
        x: 4
        height: keys.toolbarHeight
        visible: height > 0
        spacing: 4
        Button {
            id: selectAll
            objectName: "keyboardSelectAll"
            Layout.preferredWidth: 96
            Layout.fillHeight: true
            focusPolicy: Qt.NoFocus
            text: "Pilih semua"
            visible: !!keys.field
            enabled: keys.editable && !!keys.field && keys.field.length > 0
            font.pixelSize: 13
            palette.buttonText: enabled ? keys.host.ink : keys.host.muted
            background: Rectangle { radius: 10; color: selectAll.down ? keys.host.pressed : "transparent" }
            onClicked: keys.field.selectAll()
        }
        Button {
            id: paste
            objectName: "keyboardPaste"
            Layout.preferredWidth: 68
            Layout.fillHeight: true
            focusPolicy: Qt.NoFocus
            text: "Tempel"
            visible: !!keys.field
            enabled: keys.editable && !!keys.field && keys.field.canPaste
            font.pixelSize: 13
            palette.buttonText: enabled ? keys.host.ink : keys.host.muted
            background: Rectangle { radius: 10; color: paste.down ? keys.host.pressed : "transparent" }
            onClicked: keys.field.paste()
        }
        Item { Layout.fillWidth: true }
        Button {
            id: hide
            objectName: "hideKeyboard"
            Layout.preferredWidth: 44
            Layout.fillHeight: true
            focusPolicy: Qt.NoFocus
            Accessible.name: "Sembunyikan papan ketik"
            background: Rectangle { radius: 10; color: hide.down ? keys.host.pressed : "transparent" }
            contentItem: Item {
                UiSymbol { anchors.centerIn: parent; width: 19; height: 19; name: "chevron-left"; rotation: 270; color: keys.host.ink }
            }
            onClicked: keys.dismissed()
        }
    }
    component Key: Button {
        id: key
        property string keyValue: text
        readonly property bool primary: keyValue === "Selesai"
        readonly property bool modifier: keyValue === "Shift" || keyValue === "Hapus" || keyValue === "123" || keyValue === "ABC" || keyValue === "#+=" || keyValue === "123+"
        objectName: "key-" + keyValue
        width: keys.unit
        height: keys.rowHeight
        focusPolicy: Qt.NoFocus
        enabled: primary || keys.editable
        autoRepeat: keyValue === "Hapus"
        autoRepeatDelay: 380
        autoRepeatInterval: 60
        onClicked: keys.typeKey(keyValue)
        Accessible.name: keyValue === "Shift" ? "Huruf besar" : keyValue === "Hapus" ? "Hapus karakter" : text
        Accessible.checkable: keyValue === "Shift"
        Accessible.checked: keyValue === "Shift" && keys.shift
        padding: 0
        background: Rectangle {
            anchors.fill: parent
            anchors.margins: 2
            anchors.bottomMargin: 5
            radius: 7
            color: key.down ? keys.host.pressed : key.primary ? "#1478cf"
                : key.keyValue === "Shift" && keys.shift ? "#e9f1f7"
                : key.modifier ? (keys.host.dark ? "#3b4a55" : "#c2ccd5")
                : keys.host.dark ? "#596974" : "#f4f7fb"
            border.width: 1
            border.color: keys.host.dark ? "#227e919f" : "#80ffffff"
            scale: key.down ? 0.96 : 1
            Behavior on scale { enabled: !keys.host.reduced; NumberAnimation { duration: 80; easing.type: Easing.OutCubic } }
            Rectangle {
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: parent.bottom
                height: 1
                color: keys.host.dark ? "#70071017" : "#5775828e"
            }
        }
        contentItem: Label {
            text: key.text
            textFormat: Text.PlainText
            color: key.primary ? "white" : key.keyValue === "Shift" && keys.shift ? "#14252f" : keys.host.ink
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
            bottomPadding: 3
            font.pixelSize: key.keyValue === "Shift" || key.keyValue === "Hapus" ? 24 : text.length === 1 ? 21 : 13
            font.weight: key.primary ? Font.DemiBold : Font.Normal
        }
    }
    Column {
        x: 2
        y: keys.toolbarHeight
        width: parent.width - 4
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
                    keyValue: keys.numbers ? (keys.shift ? "123+" : "#+=") : "Shift"
                    text: keys.numbers ? keyValue : "⇧"
                    width: keys.modifierWidth
                    Accessible.name: keys.numbers ? "Ganti simbol" : "Ganti huruf besar atau kecil"
                }
                Repeater {
                    model: line.modelData.split("")
                    delegate: Key {
                        required property string modelData
                        text: modelData
                        width: line.index === 2 ? (line.width - keys.modifierWidth * 2) / line.modelData.length : keys.unit
                    }
                }
                Key { visible: line.index === 2; keyValue: "Hapus"; text: "⌫"; width: keys.modifierWidth }
                width: line.index === 2 ? parent.width : line.modelData.length * keys.unit
            }
        }
        Row {
            width: parent.width
            Key { id: mode; text: keys.numbers ? "ABC" : "123"; width: Math.max(50, keys.unit * 1.5) }
            Key { text: "Spasi"; width: parent.width - mode.width - submit.width }
            Key { id: submit; keyValue: "Selesai"; text: keys.actionText; width: Math.max(64, keys.unit * 2.5) }
        }
    }
}
