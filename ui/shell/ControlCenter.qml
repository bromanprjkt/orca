pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

Flickable {
    id: center
    onMovingChanged: if (center.host.frameTiming) center.host.frameTiming.scrolling(center, moving)
    required property var host
    readonly property bool compact: height < 510 || width < 310
    readonly property int pad: compact ? 12 : 16
    readonly property color panel: host.opaque ? "#163454" : "#cc183758"
    readonly property color mint: "#69f4dc"
    objectName: "controlCenter"
    clip: true
    contentWidth: width
    contentHeight: content.implicitHeight + 4
    boundsBehavior: Flickable.StopAtBounds
    ScrollBar.vertical: ScrollBar {}

    component Action: Button {
        id: action
        required property string key
        required property string symbol
        property bool selected: false
        property bool shortcut: false
        property bool compactRow: shortcut && key !== "network"
        objectName: key + "Toggle"
        Layout.fillWidth: true
        Layout.preferredWidth: 1
        Layout.preferredHeight: compactRow ? 56 : center.compact ? 92 : 102
        padding: 0
        focusPolicy: Qt.StrongFocus
        Accessible.name: text
        Accessible.checkable: !shortcut
        Accessible.checked: selected
        Keys.onReturnPressed: click()
        onClicked: {
            if (key === "settings") {
                center.host.about = false
                center.host.pinPage = false
                center.host.networkPage = false
                center.host.zonePage = false
                center.host.launch("Pengaturan")
            }
            else if (key === "network") center.host.showNetwork()
            else if (key === "lock") center.host.screenLock.lock()
            else center.host.toggle(key)
        }
        onActiveFocusChanged: if (activeFocus) center.showControl(this)
        background: Rectangle {
            radius: action.compactRow ? 16 : 23
            color: action.down ? "#335679" : action.selected ? "#e8fbff" : center.panel
            border.color: action.visualFocus ? center.mint : "#3bd2f5ff"
            border.width: action.visualFocus ? 3 : 1
        }
        contentItem: Item {
            readonly property color foreground: action.selected && !action.down ? "#092741" : "white"
            Rectangle {
                id: disc
                x: center.pad
                y: action.compactRow ? (parent.height - height) / 2 : center.compact ? 10 : 14
                width: action.compactRow ? 26 : center.compact ? 32 : 39
                height: width; radius: width / 2
                color: action.compactRow ? "transparent" : action.selected ? "#006b70" : "#365675"
                Image {
                    anchors.centerIn: parent
                    width: action.compactRow ? 24 : disc.width * 0.62
                    height: width
                    source: "art/" + action.symbol + ".svg"
                }
            }
            Label {
                visible: !action.compactRow
                anchors.right: parent.right
                anchors.rightMargin: center.pad
                anchors.verticalCenter: disc.verticalCenter
                color: parent.foreground
                text: action.shortcut ? "›" : action.selected ? "Aktif" : "Mati"
                font.pixelSize: 13
                font.weight: Font.Medium
            }
            Label {
                x: action.compactRow ? disc.x + disc.width + 7 : center.pad
                width: parent.width - x - (action.compactRow ? 6 : center.pad)
                y: action.compactRow ? (parent.height - height) / 2 : disc.y + disc.height + 2
                height: action.compactRow ? 40 : parent.height - y - 5
                text: action.text
                color: parent.foreground
                verticalAlignment: Text.AlignVCenter
                font.weight: Font.DemiBold
                font.pixelSize: action.shortcut || center.compact ? 14 : 16
                minimumPixelSize: 12
                fontSizeMode: Text.Fit
                wrapMode: Text.WordWrap
                maximumLineCount: 2
            }
        }
    }
    function showControl(control: Item): void {
        const top = control.mapToItem(content, 0, 0).y
        if (top < contentY) contentY = top
        else if (top + control.height > contentY + height) contentY = top + control.height - height
    }
    ColumnLayout {
        id: content
        width: center.width
        spacing: center.compact ? 9 : 13
        RowLayout {
            spacing: content.spacing
            Action { key: "network"; symbol: "wifi"; text: "Jaringan"; shortcut: true }
            Action { key: "quiet"; text: "Jangan Ganggu"; symbol: "focus"; selected: center.host.quiet }
        }
        RowLayout {
            spacing: content.spacing
            Action { key: "settings"; symbol: "settings"; text: "Pengaturan"; shortcut: true }
            Action {
                key: "lock"; symbol: "lock"; text: "Kunci layar"; shortcut: true
                visible: !!center.host.screenLock?.ready
            }
        }
    }
}
