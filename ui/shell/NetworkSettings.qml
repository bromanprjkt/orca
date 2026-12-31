pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

Flickable {
    id: network
    onMovingChanged: if (network.host.frameTiming) network.host.frameTiming.scrolling(network, moving)
    required property var host
    readonly property var connection: host.connectivity
    readonly property var services: connection.radios
    readonly property var report: services.state
    readonly property var selected: services.selection >= 0 ? report.networks[services.selection] : null
    readonly property string section: host.networkSection
    readonly property bool showWifi: section === "all" || section === "wifi"
    readonly property bool showCell: section === "all" || section === "cell"
    readonly property bool showBluetooth: section === "all" || section === "bt"
    readonly property bool inspecting: host.networkPage && host.foreground && !host.panel && !host.locked
    onSelectedChanged: {
        if (passphrase) passphrase.clear()
        if (keyboard) keyboard.active = false
    }
    bottomMargin: keyboard.height
    function showKeyboard(field: TextField): void {
        keyboard.field = field
        field.forceActiveFocus()
        keyboard.active = true
        const top = field.mapToItem(sections, 0, 0).y
        const gap = Math.min(36, Math.max(4, height - keyboard.panelHeight - field.height - 8))
        contentY = Math.min(Math.max(0, top - gap), Math.max(0, contentHeight + keyboard.panelHeight - height))
    }
    KeyboardPanel {
        id: keyboard
        parent: network
        host: network.host
        field: passphrase
        anchors.bottom: parent.bottom
        width: parent.width
        panelHeight: Math.min(244, Math.max(176, network.height - 64))
        active: false; z: 4
        onDone: active = false
        onDismissed: active = false
    }
    readonly property string ethernet: connection.ethernet
    readonly property bool linked: ethernet === "connected"
    readonly property bool working: ethernet === "connecting" || ethernet === "disconnecting"
    objectName: "networkPage"
    clip: true
    boundsBehavior: Flickable.StopAtBounds
    contentWidth: width
    contentHeight: sections.implicitHeight + 12
    ScrollBar.vertical: ScrollBar {}

    Popup {
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(336, network.width)
        modal: true; focus: true
        padding: 18
        visible: network.inspecting && !!network.services.confirmation
        closePolicy: Popup.NoAutoClose
        background: GlassSurface { host: network.host; light: !network.host.dark; tintStrength: 0.72; radius: 22;  }
        contentItem: ColumnLayout {
            spacing: 14
            Copy { text: "Pasangkan Bluetooth"; font.weight: Font.DemiBold }
            Copy { text: network.services.confirmation }
            RowLayout {
                RadioButtonAction { text: "Tolak"; enabled: true; onClicked: network.services.confirmPair(false) }
                RadioButtonAction { text: "Pasangkan"; enabled: true; onClicked: network.services.confirmPair(true) }
            }
        }
    }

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
        case "detected": return "Adaptor terdeteksi. Menunggu layanan radio."
        case "unknown": return "Status pemblokiran radio tidak dapat dibaca."
        default: return "Adaptor tidak terdeteksi."
        }
    }

    function dataState(value: int): string {
        if (value === 100) return "Tersambung"
        if (value === 120) return "Sambungan gagal"
        if (value === 110) return "Memutus sambungan…"
        if (value >= 40) return "Menyambungkan…"
        return value === 30 ? "Belum tersambung" : "Menunggu perangkat"
    }

    component RadioButtonAction: Button {
        id: action
        Layout.fillWidth: true
        Layout.minimumHeight: 46
        enabled: !network.services.busy
        Keys.onReturnPressed: click()
        background: Rectangle {
            radius: 13; color: action.down ? network.host.pressed : network.host.base
            border.color: action.visualFocus ? network.host.accent : "transparent"
        }
        contentItem: Label {
            text: action.text; textFormat: Text.PlainText; elide: Text.ElideRight
            horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter
            font.weight: Font.Medium; color: action.enabled ? network.host.accent : network.host.muted
        }
    }
    component Power: Switch {
        id: power
        required property string radio
        required property string title
        objectName: radio + "Power"
        visible: !!network.report[radio + "Available"]
        enabled: visible && !network.services.busy && !network.selected
        checked: !!network.report[radio + "On"]
        checkable: false
        Accessible.name: title
        implicitHeight: 48
        implicitWidth: 52
        padding: 0
        indicator: ToggleIndicator { checked: power.checked; reduced: network.host.reduced; anchors.centerIn: parent; opacity: power.enabled ? 1 : 0.5; border.width: power.visualFocus ? 2 : 0; border.color: network.host.accent }
        contentItem: Item {}
        onClicked: network.services.power(radio, !checked)
    }
    component Field: TextField {
        id: input
        Layout.fillWidth: true; Layout.minimumHeight: 48
        color: network.host.ink; placeholderTextColor: network.host.muted
        Accessible.name: placeholderText
        background: Rectangle {
            radius: 12; color: network.host.base
            border.color: input.activeFocus ? network.host.accent : "transparent"
        }
        TapHandler { onTapped: network.showKeyboard(input) }
        onAccepted: keyboard.active = false
        Keys.onEscapePressed: event => { event.accepted = keyboard.active; keyboard.active = false }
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
        GlassSurface {
            host: network.host; light: !network.host.dark; tintStrength: 0.72; motionOffset: network.contentY
            Layout.fillWidth: true
            implicitHeight: introduction.implicitHeight + 40
            radius: 14
            ColumnLayout {
                id: introduction
                x: 20; y: 20; width: parent.width - 40
                spacing: 13
                Rectangle {
                    Layout.alignment: Qt.AlignHCenter
                    Layout.preferredWidth: 58; Layout.preferredHeight: 58; radius: 16
                    color: network.host.dark ? "#242a32" : "#1672c6"
                    border.color: network.host.dark ? "#474750" : "transparent"
                    UiSymbol { anchors.centerIn: parent; name: network.section === "bt" ? "bluetooth" : network.section === "cell" ? "cellular" : "wifi"; color: network.host.dark ? "#4aa6ff" : "white"; width: 36; height: 36 }
                }
                Copy { text: ({wifi: "Wi-Fi", bt: "Bluetooth", cell: "Seluler"})[network.section] || "Jaringan"; horizontalAlignment: Text.AlignHCenter; font.pixelSize: 24; font.weight: Font.Bold }
                Copy {
                    text: network.section === "bt" ? "Pasangkan aksesori dan kelola perangkat yang terhubung."
                          : network.section === "cell" ? "Periksa kartu SIM dan atur sambungan data seluler."
                          : "Pilih jaringan dan kelola sambungan nirkabel perangkat."
                    horizontalAlignment: Text.AlignHCenter
                    font.pixelSize: 15
                    color: network.host.muted
                }
            }
        }
        GlassSurface {
            host: network.host; light: !network.host.dark; tintStrength: 0.72; motionOffset: network.contentY
            Layout.fillWidth: true
            visible: network.showWifi && network.ethernet !== "unavailable"
            implicitHeight: ethernetBox.implicitHeight + 32
            radius: 14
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
        GlassSurface {
            host: network.host; light: !network.host.dark; tintStrength: 0.72; motionOffset: network.contentY
            Layout.fillWidth: true
            implicitHeight: radios.implicitHeight + 32
            radius: 14
            ColumnLayout {
                id: radios
                anchors.fill: parent
                anchors.margins: 16
                spacing: 12
                Copy {
                    objectName: "radioMessage"
                    visible: !!text; color: network.host.accent
                    text: network.services.busy ? "Memproses permintaan…" : network.services.message
                }
                Detail {
                    objectName: "wifiDetails"
                    visible: network.showWifi
                    Layout.fillWidth: true; label: "Wi-Fi"
                    note: !network.report.wifiAvailable ? network.report.wifiStatus || network.radioDetail(network.connection.wifi)
                          : network.report.wifiOn ? network.dataState(network.report.wifiState) : "Mati"
                    Power { radio: "wifi"; title: "Wi-Fi" }
                }
                RadioButtonAction {
                    visible: network.showWifi && !!network.report.wifiOn && !network.selected
                    text: "Cari jaringan"
                    onClicked: network.services.scan(false)
                }
                Repeater {
                    model: !network.showWifi || network.selected ? [] : network.report.networks || []
                    RadioButtonAction {
                        required property int index
                        required property var modelData
                        text: modelData.name + " · " + (modelData.connected ? "Tersambung" : modelData.security === "unsupported" ? "Tidak didukung"
                              : modelData.security === "open" ? "Terbuka" : modelData.security === "sae" ? "WPA3" : "WPA2")
                        enabled: !network.services.busy && (modelData.connected || modelData.security !== "unsupported")
                        onClicked: network.services.selectNetwork(index)
                    }
                }
                Copy { visible: network.showWifi && !!network.selected; text: network.selected?.name || "" }
                Copy {
                    visible: network.showWifi && !!network.report.wifiOn && !network.selected && !(network.report.networks || []).length && !network.services.busy
                    text: "Belum ada jaringan ditemukan. Ketuk Cari jaringan untuk memindai ulang."
                    color: network.host.muted
                    font.pixelSize: 14
                }
                Field {
                    id: passphrase
                    visible: network.showWifi && !!network.selected && !network.selected.connected && network.selected.security !== "open"
                    echoMode: TextInput.Password; passwordMaskDelay: 0
                    maximumLength: 63
                    inputMethodHints: Qt.ImhHiddenText | Qt.ImhSensitiveData | Qt.ImhNoPredictiveText
                    placeholderText: "Kata sandi Wi-Fi"
                }
                Copy {
                    visible: network.showWifi && !!network.selected && !network.selected.connected
                    text: (network.selected?.security === "open" ? "Jaringan terbuka. " : "") + "Sambungan hanya berlaku untuk sesi ini."
                    color: network.host.muted; font.pixelSize: 14
                }
                RowLayout {
                    visible: network.showWifi && !!network.selected
                    RadioButtonAction { text: "Batal"; onClicked: network.services.selectNetwork(-1) }
                    RadioButtonAction {
                        text: network.selected?.connected ? "Putuskan" : "Sambungkan"
                        onClicked: { keyboard.active = false; network.services.join(passphrase.text); passphrase.clear() }
                    }
                }
                Rectangle { visible: network.section === "all"; Layout.fillWidth: true; implicitHeight: 1; color: network.host.separator }
                Detail {
                    objectName: "cellularDetails"
                    visible: network.showCell
                    Layout.fillWidth: true; label: "SIM dan data seluler"
                    note: network.connection.sim + (network.connection.cellular < 0 ? "" : " · Sinyal " + network.connection.cellular + "%")
                          + (network.report.cellAvailable ? "\n" + (network.report.cellOn ? network.dataState(network.report.cellState) : "Radio mati")
                             : network.report.cellStatus ? "\n" + network.report.cellStatus : "")
                    Power { radio: "cell"; title: "Radio seluler" }
                }
                Field {
                    id: apn
                    placeholderText: "APN otomatis"
                    visible: network.showCell && !!network.report.cellOn && network.connection.simReady && network.report.cellState !== 100
                    maximumLength: 99
                }
                RadioButtonAction {
                    visible: network.showCell && !!network.report.cellOn && (network.connection.simReady || network.report.cellState === 100)
                    text: network.report.cellState === 100 ? "Putuskan data" : "Sambungkan data seluler"
                    onClicked: { keyboard.active = false; network.services.data(apn.text) }
                }
                Rectangle { visible: network.section === "all"; Layout.fillWidth: true; implicitHeight: 1; color: network.host.separator }
                Detail {
                    objectName: "bluetoothDetails"
                    visible: network.showBluetooth
                    Layout.fillWidth: true; label: "Bluetooth"
                    note: !network.report.btAvailable ? network.report.btStatus || network.radioDetail(network.connection.bluetooth)
                          : !network.report.btOn ? "Mati" : network.report.discovering ? "Mencari perangkat…" : "Aktif"
                    Power { radio: "bt"; title: "Bluetooth" }
                }
                RadioButtonAction {
                    visible: network.showBluetooth && !!network.report.btOn
                    text: network.report.discovering ? "Hentikan pencarian" : "Cari perangkat"
                    onClicked: network.services.scan(true)
                }
                Repeater {
                    model: network.showBluetooth ? network.report.devices || [] : []
                    RadioButtonAction {
                        required property int index
                        required property var modelData
                        text: (modelData.connected ? "Putuskan " : modelData.paired ? "Sambungkan " : "Pasangkan ") + modelData.name
                        onClicked: network.services.accessory(index)
                    }
                }
            }
        }
        Copy {
            Layout.leftMargin: 6
            Layout.rightMargin: 6
            visible: network.showWifi && network.ethernet !== "unavailable"
            text: "Jaringan uji ini terisolasi dari internet."
            color: network.host.muted
            font.pixelSize: 13
        }
    }
}
