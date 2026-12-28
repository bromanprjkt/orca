pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

Flickable {
    id: center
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
        objectName: key + "Toggle"
        Layout.fillWidth: true
        Layout.preferredWidth: 1
        Layout.preferredHeight: shortcut ? 56 : center.compact ? 92 : 102
        padding: 0
        focusPolicy: Qt.StrongFocus
        Accessible.name: text
        Accessible.checkable: !shortcut
        Accessible.checked: selected
        Keys.onReturnPressed: click()
        onClicked: {
            if (key === "settings") {
                center.host.about = false
                center.host.networkPage = false
                center.host.launch("Pengaturan")
            }
            else if (key === "about") center.host.showAbout()
            else if (key === "network") center.host.showNetwork()
            else if (key === "notifications") center.host.openPanel("notifications")
            else center.host.toggle(key)
        }
        onActiveFocusChanged: if (activeFocus) center.showControl(this)
        background: Rectangle {
            radius: action.shortcut ? 16 : 23
            color: action.down ? "#335679" : action.selected ? "#e8fbff" : center.panel
            border.color: action.visualFocus ? center.mint : "#3bd2f5ff"
            border.width: action.visualFocus ? 3 : 1
        }
        contentItem: Item {
            readonly property color foreground: action.selected && !action.down ? "#092741" : "white"
            Rectangle {
                id: disc
                x: center.pad
                y: action.shortcut ? (parent.height - height) / 2 : center.compact ? 10 : 14
                width: action.shortcut ? 26 : center.compact ? 32 : 39
                height: width; radius: width / 2
                color: action.shortcut ? "transparent" : action.selected ? "#006b70" : "#365675"
                Image {
                    anchors.centerIn: parent
                    width: action.shortcut ? 24 : disc.width * 0.62
                    height: width
                    source: "art/" + action.symbol + ".svg"
                }
            }
            Label {
                visible: !action.shortcut
                anchors.right: parent.right
                anchors.rightMargin: center.pad
                anchors.verticalCenter: disc.verticalCenter
                color: parent.foreground
                text: action.selected ? "Aktif" : "Mati"
                font.pixelSize: 13
                font.weight: Font.Medium
            }
            Label {
                x: action.shortcut ? disc.x + disc.width + 7 : center.pad
                width: parent.width - x - (action.shortcut ? 6 : center.pad)
                y: action.shortcut ? (parent.height - height) / 2 : disc.y + disc.height + 2
                height: action.shortcut ? 40 : parent.height - y - 5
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
            Action { key: "quiet"; text: "Jangan Ganggu"; symbol: "focus"; selected: center.host.quiet }
            Action { key: "theme"; text: "Tema gelap"; symbol: "contrast"; selected: center.host.dark }
        }
        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: center.compact ? 81 : 94
            radius: 23
            color: center.panel
            border.color: level.visualFocus ? center.mint : "#3bd2f5ff"
            RowLayout {
                anchors.left: parent.left; anchors.right: parent.right
                anchors.margins: center.pad
                y: center.compact ? 10 : 14
                spacing: 9
                Image { source: "art/sun.svg"; sourceSize.width: 22; sourceSize.height: 22 }
                Label {
                    Layout.fillWidth: true
                    text: "Redupkan tampilan"; color: "white"
                    font.pixelSize: 15; font.weight: Font.DemiBold
                }
                Label { text: center.host.dimming + "%"; color: "#c7f6ff"; font.pixelSize: 15 }
            }
            Slider {
                id: level
                objectName: "dimming"
                Accessible.name: "Redupkan tampilan ORCA"
                anchors.left: parent.left; anchors.right: parent.right; anchors.bottom: parent.bottom
                anchors.leftMargin: center.pad; anchors.rightMargin: center.pad
                anchors.bottomMargin: center.compact ? 2 : 8
                height: 44; padding: 0
                from: 0; to: 45; stepSize: 1
                value: center.host.dimming
                onMoved: center.host.dim(Math.round(value))
                onActiveFocusChanged: if (activeFocus) center.showControl(this)
                background: Rectangle {
                    anchors.verticalCenter: parent.verticalCenter
                    height: 10; radius: 5; width: level.width; color: "#607c98"
                    Rectangle { height: parent.height; width: thumb.x + 12; color: center.mint; radius: 5 }
                }
                handle: Rectangle {
                    id: thumb
                    x: level.visualPosition * (level.width - width)
                    y: (level.height - height) / 2
                    width: 26; height: 26; radius: 13
                    color: level.pressed ? center.mint : "white"
                }
            }
        }
        RowLayout {
            spacing: content.spacing
            Action { key: "motion"; text: "Kurangi gerakan"; symbol: "motion"; selected: center.host.motionSetting }
            Action { key: "opacity"; text: "Kurangi transparansi"; symbol: "layers"; selected: center.host.opacitySetting }
        }
        RowLayout {
            spacing: content.spacing
            Action { key: "network"; symbol: "network"; text: "Jaringan"; shortcut: true }
            Action { key: "about"; symbol: "info"; text: "Tentang ponsel"; shortcut: true }
        }
        RowLayout {
            spacing: content.spacing
            Action { key: "notifications"; symbol: "bell"; text: "Notifikasi"; shortcut: true }
            Action { key: "settings"; symbol: "settings"; text: "Pengaturan"; shortcut: true }
        }
    }
}
