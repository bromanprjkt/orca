pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic

Item {
    id: strip
    required property var host
    property bool secure: false
    readonly property color ink: !secure && host.page && !host.panel && !host.cover ? host.ink : "white"
    height: 48
    objectName: secure ? "lockedStatus" : "statusStrip"
    component Target: Button {
        id: button
        required property string panel
        height: 48
        width: Math.floor(strip.width * 0.42)
        visible: !strip.secure
        padding: 0
        background: Rectangle {
            color: "transparent"
            radius: 14
            border.color: button.visualFocus ? strip.ink : "transparent"
        }
        Keys.onReturnPressed: click()
        onClicked: strip.host.panel === panel ? strip.host.closePanel() : strip.host.openPanel(panel)
    }
    Row {
        id: leading
        x: strip.width < 340 ? 10 : 17
        height: strip.height
        spacing: 6
        Label {
            objectName: "statusTime"
            anchors.verticalCenter: parent.verticalCenter
            text: strip.secure ? "ORCA" : strip.host.clock
            color: strip.ink
            font.pixelSize: strip.secure ? 12 : 15
            font.letterSpacing: strip.secure ? 1.7 : 0
            font.weight: Font.Bold
        }
        Rectangle {
            objectName: "noticeCount"
            visible: !strip.secure && strip.host.unread > 0
            anchors.verticalCenter: parent.verticalCenter
            width: 5; height: 5; radius: 3
            color: strip.ink
        }
    }
    Target {
        objectName: "openNotifications"
        panel: "notifications"
        anchors.left: parent.left
        Accessible.name: "Notifikasi, " + strip.host.unread + " belum dibaca" + (strip.host.quiet ? ", Jangan Ganggu aktif" : "")
    }
    Row {
        anchors.right: level.visible ? level.left : cell.left
        anchors.rightMargin: 7
        anchors.verticalCenter: parent.verticalCenter
        spacing: 6
        Item {
            id: signalBars
            objectName: "cellularStatus"
            width: 18; height: 18
            readonly property int quality: strip.host.connectivity.cellular
            Accessible.role: Accessible.Indicator
            Accessible.name: quality < 0 ? "Sinyal tidak tersedia" : "Sinyal " + quality + "%"
            Repeater {
                model: 4
                Rectangle {
                    required property int index
                    x: index * 5; width: 3; height: 4 + index * 3; radius: 1
                    y: 15 - height
                    color: strip.ink
                    opacity: signalBars.quality > index * 25 ? 1 : 0.36
                }
            }
            Slash { visible: signalBars.quality < 0 }
        }
        Item {
            id: wifi
            width: 18; height: 18
            objectName: "wifiStatus"
            readonly property bool linked: strip.host.connectivity.wifi === "connected"
            Accessible.role: Accessible.Indicator
            Accessible.name: linked ? "Wi-Fi terhubung" : "Wi-Fi tidak terhubung"
            Button {
                anchors.fill: parent
                padding: 0; focusPolicy: Qt.NoFocus
                background: null
                icon.source: "art/wifi.svg"
                icon.color: strip.ink
                icon.width: 18; icon.height: 18
                opacity: wifi.linked ? 1 : 0.36
                Accessible.ignored: true
            }
            Slash { visible: !wifi.linked }
        }
    }
    component Slash: Rectangle {
        width: 20; height: 1.6; radius: 1
        anchors.centerIn: parent
        rotation: 45
        color: strip.ink
    }
    Label {
        id: level
        objectName: "batteryLevel"
        anchors.right: cell.left
        anchors.rightMargin: 4
        anchors.verticalCenter: parent.verticalCenter
        visible: strip.host.battery.percent >= 0
        color: strip.ink
        font.pixelSize: strip.width < 360 ? 12 : 14
        font.weight: Font.DemiBold
        text: visible ? strip.host.battery.percent + "%" : ""
        Accessible.name: (strip.host.battery.charging ? "Mengisi " : "Baterai ") + text
    }
    Rectangle {
        id: cell
        objectName: "batteryIcon"
        width: 23; height: 13; radius: 4
        anchors.right: parent.right
        anchors.rightMargin: strip.width < 340 ? 14 : 20
        anchors.verticalCenter: parent.verticalCenter
        color: "transparent"; border.color: strip.ink
        Rectangle { x: 24; y: 4; width: 2; height: 5; radius: 1; color: strip.ink }
        Rectangle {
            x: 2; y: 2; height: 9; radius: 2
            width: Math.round(19 * Math.max(0, strip.host.battery.percent) / 100)
            color: strip.host.battery.charging ? "#19c58a" : strip.host.battery.percent <= 20 ? "#fa606b" : strip.ink
        }
        Label {
            visible: !level.visible
            anchors.centerIn: parent
            text: "?"
            Accessible.name: "Data baterai tidak tersedia"
            font.pixelSize: 10; font.bold: true; color: strip.ink
        }
    }
    Target {
        objectName: "openControls"
        panel: "controls"
        anchors.right: parent.right
        Accessible.name: "Pusat Kontrol"
    }
}
