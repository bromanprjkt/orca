pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

Flickable {
    id: network
    onMovingChanged: if (network.host.frameTiming) network.host.frameTiming.scrolling(network, moving)
    required property var host
    readonly property var connection: host.connectivity
    readonly property string ethernet: connection.ethernet
    readonly property bool linked: ethernet === "connected"
    readonly property bool working: ethernet === "connecting" || ethernet === "disconnecting"
    objectName: "networkPage"
    clip: true
    boundsBehavior: Flickable.StopAtBounds
    contentWidth: width
    contentHeight: sections.implicitHeight + 12
    ScrollBar.vertical: ScrollBar {}

    Timer {
        interval: network.working ? 250 : 1500
        running: network.visible && network.host.foreground && !network.host.panel
        repeat: true
        triggeredOnStart: true
        onTriggered: network.connection.refresh()
    }

    function radioDetail(state: string): string {
        switch (state) {
        case "hard-blocked": return "Radio diblokir perangkat keras."
        case "soft-blocked": return "Radio diblokir perangkat lunak."
        case "connected": return "Wi-Fi tersambung. Akses internet belum diperiksa."
        case "detected": return "Adaptor terdeteksi. Pengaturan koneksi belum tersedia."
        default: return "Adaptor tidak terdeteksi."
        }
    }

    component Copy: Label {
        Layout.fillWidth: true
        color: network.host.ink
        font.pixelSize: network.host.font.pixelSize
        textFormat: Text.PlainText
        wrapMode: Text.WordWrap
    }

    component Detail: RowLayout {
        id: detail
        required property string label
        required property string note
        spacing: 12
        ColumnLayout {
            Layout.fillWidth: true
            spacing: 4
            Copy { text: detail.label; font.weight: Font.DemiBold }
            Copy { text: detail.note; color: network.host.muted; font.pixelSize: network.host.font.pixelSize - 2 }
        }
    }

    ColumnLayout {
        id: sections
        width: network.width
        spacing: 14
        Rectangle {
            Layout.fillWidth: true
            visible: network.ethernet !== "unavailable"
            implicitHeight: ethernetBox.implicitHeight + 32
            radius: 20
            color: network.host.surface
            ColumnLayout {
                id: ethernetBox
                anchors.fill: parent
                anchors.margins: 16
                spacing: 10
                Copy { text: "Ethernet virtual"; font.weight: Font.DemiBold }
                Copy {
                    objectName: "ethernetStatus"
                    color: network.host.muted
                    font.pixelSize: network.host.font.pixelSize - 2
                    text: {
                        switch (network.ethernet) {
                        case "connected": return "Terhubung ke jaringan QEMU.\nAlamat IP " + network.connection.ipv4
                        case "connecting": return "Meminta alamat IP…"
                        case "disconnecting": return "Memutus sambungan…"
                        case "off": return "Terputus. Sambungkan untuk meminta alamat IP."
                        case "error": return "Koneksi gagal. Coba sambungkan lagi."
                        default: return "Adaptor tidak tersedia. Untuk QEMU, jalankan pratinjau dengan --network."
                        }
                    }
                }
                Button {
                    id: ethernetButton
                    objectName: "ethernetButton"
                    Layout.fillWidth: true
                    Layout.minimumHeight: 48
                    visible: network.ethernet !== "unavailable"
                    enabled: !network.working
                    text: network.linked ? "Putuskan" : "Sambungkan"
                    Accessible.name: text + " Ethernet virtual"
                    Keys.onReturnPressed: click()
                    onClicked: network.connection.setEthernet(!network.linked)
                    background: Rectangle {
                        radius: 12
                        color: ethernetButton.down ? network.host.pressed : network.host.base
                        border.color: ethernetButton.visualFocus ? network.host.accent : "transparent"
                        border.width: 2
                    }
                    contentItem: Label {
                        text: ethernetButton.text
                        color: ethernetButton.enabled ? network.host.accent : network.host.muted
                        font.pixelSize: network.host.font.pixelSize
                        font.weight: Font.DemiBold
                        verticalAlignment: Text.AlignVCenter
                        horizontalAlignment: Text.AlignHCenter
                    }
                }
            }
        }
        Rectangle {
            Layout.fillWidth: true
            implicitHeight: radios.implicitHeight + 32
            radius: 20
            color: network.host.surface
            ColumnLayout {
                id: radios
                anchors.fill: parent
                anchors.margins: 16
                spacing: 12
                Detail { Layout.fillWidth: true; label: "Wi-Fi"; note: network.radioDetail(network.connection.wifi) }
                Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: network.host.muted; opacity: 0.18 }
                Detail {
                    Layout.fillWidth: true; label: "Seluler"
                    note: network.connection.cellular < 0 ? "Data sinyal belum tersedia."
                          : "Kualitas sinyal " + network.connection.cellular + "%"
                }
                Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: network.host.muted; opacity: 0.18 }
                Detail { Layout.fillWidth: true; label: "Bluetooth"; note: network.radioDetail(network.connection.bluetooth) }
            }
        }
        Copy {
            Layout.leftMargin: 6
            Layout.rightMargin: 6
            visible: network.ethernet !== "unavailable"
            text: "Jaringan uji ini terisolasi dari internet."
            color: network.host.muted
            font.pixelSize: 13
        }
    }
}
