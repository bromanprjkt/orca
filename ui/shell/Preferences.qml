pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic

Flickable {
    id: settings
    onMovingChanged: if (settings.host.frameTiming) settings.host.frameTiming.scrolling(settings, moving)
    required property var host
    readonly property string query: search.text.trim().toLowerCase()
    objectName: "preferences"
    contentWidth: width
    contentHeight: rows.implicitHeight + 16
    boundsBehavior: Flickable.StopAtBounds
    clip: true
    ScrollBar.vertical: ScrollBar {}
    onQueryChanged: contentY = 0
    bottomMargin: keyboard.height
    Loader {
        id: keyboard
        parent: settings
        anchors.bottom: parent.bottom
        width: settings.width
        height: active ? 180 : 0
        z: 2
        active: false
        sourceComponent: SearchKeys { host: settings.host; field: search; onDone: keyboard.active = false }
    }
    function reveal(item: Item): void {
        const y = item.mapToItem(rows, 0, 0).y
        if (y < contentY) contentY = y
        else if (y + item.height > contentY + height) contentY = y + item.height - height
    }
    component Heading: Label {
        width: rows.width - 10
        x: 6; topPadding: 17; bottomPadding: 7
        color: settings.host.muted
        font.pixelSize: 14; font.weight: Font.DemiBold
    }
    component Group: Rectangle {
        id: group
        width: rows.width
        radius: 19; color: settings.host.surface
        implicitHeight: items.implicitHeight
        visible: items.children.some(option => option.matches)
        default property alias options: items.data
        property Column itemsColumn: Column { id: items; parent: group; width: group.width }
    }
    component Option: Button {
        id: option
        required property string key
        required property string symbol
        property color tint: "#1769a5"
        property string keywords: ""
        property bool available: true
        property bool selected: false
        property bool toggle: true
        property string detail: ""
        objectName: key
        width: rows.width
        readonly property bool matches: available && (!settings.query || (text + " " + keywords).toLowerCase().includes(settings.query))
        visible: matches
        implicitHeight: Math.max(56, labels.implicitHeight + 21)
        padding: 0
        Accessible.name: text + (detail ? ", " + detail : "")
        Accessible.checkable: toggle
        Accessible.checked: selected
        Keys.onReturnPressed: click()
        onClicked: if (toggle) settings.host.toggle(key)
        onActiveFocusChanged: if (activeFocus) settings.reveal(this)
        background: Rectangle {
            color: option.down ? settings.host.pressed : "transparent"
            radius: 16
            border.color: option.visualFocus ? settings.host.accent : "transparent"
            border.width: 2
            Rectangle {
                visible: option.y > 0
                x: 56; width: parent.width - x - 12; height: 1
                color: settings.host.muted; opacity: 0.17
            }
        }
        contentItem: Item {
            Rectangle {
                x: 13; anchors.verticalCenter: parent.verticalCenter
                width: 32; height: 32; radius: 10
                color: option.tint
                Image { anchors.centerIn: parent; width: 21; height: 21; source: "art/" + option.symbol + ".svg" }
            }
            Column {
                id: labels
                spacing: 4
                x: 56
                width: parent.width - x - (option.toggle ? 72 : 22)
                anchors.verticalCenter: parent.verticalCenter
                Label {
                    width: parent.width; text: option.text; color: settings.host.ink
                    font.pixelSize: settings.host.font.pixelSize; font.weight: Font.Medium
                    wrapMode: Text.WordWrap
                }
                Label {
                    width: parent.width; text: option.detail; textFormat: Text.PlainText; visible: !!text; color: settings.host.muted
                    font.pixelSize: settings.host.font.pixelSize - 3; wrapMode: Text.WordWrap
                }
            }
            Rectangle {
                visible: option.toggle
                width: 45; height: 27; radius: 14
                anchors.right: parent.right; anchors.rightMargin: 13
                anchors.verticalCenter: parent.verticalCenter
                color: option.selected ? "#087d79" : settings.host.dark ? "#566f86" : "#8393a5"
                Rectangle {
                    y: 3; x: option.selected ? 21 : 3; width: 21; height: 21; radius: 11
                    color: "white"
                    Behavior on x { enabled: !settings.host.reduced; NumberAnimation { duration: 130; easing.type: Easing.OutCubic } }
                }
            }
        }
    }
    Column {
        id: rows
        width: settings.width
        TextField {
            id: search
            objectName: "settingsSearch"
            width: parent.width; height: 46
            placeholderText: "Cari pengaturan"
            Accessible.name: placeholderText
            font.pixelSize: settings.host.font.pixelSize
            maximumLength: 64
            color: settings.host.ink; placeholderTextColor: settings.host.muted
            leftPadding: 43; rightPadding: 44
            onActiveFocusChanged: {
                if (activeFocus) settings.contentY = 0
                else keyboard.active = false
            }
            TapHandler { onTapped: { search.forceActiveFocus(); settings.contentY = 0; keyboard.active = true } }
            onAccepted: keyboard.active = false
            Keys.onEscapePressed: event => { event.accepted = keyboard.active; keyboard.active = false }
            background: Rectangle {
                color: settings.host.surface; radius: 14
                border.color: search.activeFocus ? settings.host.accent : "transparent"
                border.width: 2
                Image {
                    x: 13; width: 20; height: 20; anchors.verticalCenter: parent.verticalCenter
                    source: "art/search.svg"
                    visible: settings.host.dark
                }
                Rectangle {
                    visible: !settings.host.dark
                    x: 14; y: 14; width: 14; height: 14; radius: 7; color: "transparent"
                    border.width: 2; border.color: settings.host.muted
                    Rectangle { x: 10; y: 13; width: 9; height: 2; rotation: 45; color: settings.host.muted }
                }
            }
            Button {
                objectName: "clearSearch"
                anchors.right: parent.right
                width: 46; height: 46
                visible: search.text.length > 0
                Accessible.name: "Kosongkan pencarian"
                onClicked: { search.clear(); search.forceActiveFocus() }
                Keys.onReturnPressed: click()
                text: "×"; font.pixelSize: 22
                palette.buttonText: settings.host.ink
                flat: true
            }
        }
        Item { width: 1; height: 12; visible: deviceGroup.visible }
        Group {
            id: deviceGroup
            Option {
                key: "aboutPhone"; symbol: "info"; text: "Tentang ponsel"; toggle: false; tint: "#1668a5"
                keywords: "sistem versi orca perangkat hp kernel model board prosesor linux log boot"
                detail: settings.host.systemInfo.model || settings.host.systemInfo.kernel
                onClicked: settings.host.showAbout()
            }
            Option {
                key: "networkSettings"; symbol: "network"; text: "Jaringan"; toggle: false; tint: "#00796f"
                keywords: "wi-fi wifi ethernet bluetooth koneksi seluler sinyal sim kartu data"
                detail: "Wi-Fi, Bluetooth, data seluler dan SIM"
                onClicked: settings.host.showNetwork()
            }
        }
        Heading { text: "Keamanan"; visible: securityGroup.visible }
        Group {
            id: securityGroup
            Option {
                key: "pinSettingsLink"; symbol: "lock"; text: "PIN dan sidik jari"; toggle: false; tint: "#425b8a"
                available: !!settings.host.screenLock
                keywords: "kunci sesi fingerprint sidik jari keamanan privasi"
                detail: settings.host.screenLock?.configured ? "Aktif" : "Atur kunci layar ORCA"
                onClicked: settings.host.showPin()
            }
        }
        Heading { text: "Tampilan dan waktu"; visible: displayGroup.visible }
        Group {
            id: displayGroup
            Option { key: "theme"; symbol: "contrast"; text: "Tema gelap"; selected: settings.host.dark; keywords: "layar terang tampilan"; tint: "#385482" }
            Option { key: "format"; symbol: "clock"; text: "Format 24 jam"; selected: settings.host.twentyFour; keywords: "tampilan waktu 12 jam" }
            Option {
                key: "zoneSettings"; symbol: "clock"; text: "Zona waktu"; toggle: false; tint: "#375777"
                keywords: "lokasi jam waktu utc gmt kota wib wita wit"
                detail: settings.host.zoneName
                onClicked: settings.host.zonePage = true
            }
            Option { key: "largeText"; symbol: "banner"; text: "Perbesar teks"; selected: settings.host.largeText; keywords: "aksesibilitas ukuran huruf" }
        }
        Heading { text: "Aksesibilitas"; visible: effectsGroup.visible }
        Group {
            id: effectsGroup
            Option { key: "motion"; symbol: "motion"; text: "Kurangi gerakan"; selected: settings.host.motionSetting; keywords: "aksesibilitas animasi"; tint: "#00796f" }
            Option { key: "opacity"; symbol: "layers"; text: "Kurangi transparansi"; selected: settings.host.opacitySetting; keywords: "aksesibilitas efek"; tint: "#00796f" }
        }
        Heading { text: "Notifikasi"; visible: alertsGroup.visible }
        Group {
            id: alertsGroup
            Option { key: "quiet"; symbol: "focus"; text: "Jangan Ganggu"; selected: settings.host.quiet; keywords: "notifikasi fokus senyap"; tint: "#5a55a7" }
            Option {
                key: "banners"; symbol: "bell"; text: "Tampilkan banner"; keywords: "notifikasi spanduk"; selected: settings.host.banners; tint: "#b63c51"
                detail: settings.host.quiet ? "Disembunyikan saat Jangan Ganggu aktif." : ""
            }
            Option {
                key: "testNotice"; symbol: "banner"; text: "Kirim notifikasi uji"; toggle: false
                detail: settings.host.quiet || !settings.host.banners ? "Lihat hasil di Notifikasi." : ""
                onClicked: settings.host.tryNotice()
            }
        }
        Heading { text: "Sistem"; visible: guideGroup.visible }
        Group {
            id: guideGroup
            Option {
                id: batteryOption
                key: "batteryDetails"; symbol: "sun"; text: "Baterai dan pengisian"; toggle: false; tint: "#097563"
                keywords: "daya baterai pengisian charging persentase voltase siklus"
                property bool expanded: false
                readonly property var cell: settings.host.battery
                detail: (cell.percent >= 0 ? cell.percent + "% · " : "") + cell.status
                        + (expanded ? "\nTegangan " + (cell.millivolts >= 0 ? cell.millivolts + " mV" : "belum terbaca")
                         + "\nSiklus " + (cell.cycles >= 0 ? String(cell.cycles) : "belum terbaca") : "")
                onClicked: { expanded = !expanded; cell.sample(); Qt.callLater(() => settings.reveal(batteryOption)) }
            }
            Option {
                key: "controlsLink"; symbol: "sliders"; text: "Pusat Kontrol"; toggle: false; tint: "#156a86"
                keywords: "sistem akses cepat jaringan jangan ganggu"
                detail: "Akses cepat ke jaringan dan Jangan Ganggu."
                onClicked: settings.host.openPanel("controls")
            }
            Option {
                id: guide
                key: "gestureHelp"; symbol: "hand"; text: "Panduan gestur"; toggle: false; keywords: "sistem usap kontrol navigasi bantuan"
                property bool expanded: false
                detail: expanded ? "Tarik dari kiri atas untuk notifikasi atau kanan atas untuk Pusat Kontrol. Usap dari bawah untuk ke Beranda, lalu tahan jika ingin melihat aplikasi terbaru. Usap bilah bawah ke samping untuk berganti aplikasi. Usap dari tepi kiri untuk kembali." : "Ketuk untuk melihat cara navigasi."
                onClicked: { expanded = !expanded; Qt.callLater(() => settings.reveal(guide)) }
            }
        }
        Label {
            width: parent.width; topPadding: 36
            visible: !deviceGroup.visible && !securityGroup.visible && !displayGroup.visible && !effectsGroup.visible && !alertsGroup.visible && !guideGroup.visible
            objectName: "noSettings"
            text: "Pengaturan tidak ditemukan. Coba kata lain."
            font.pixelSize: settings.host.font.pixelSize
            color: settings.host.muted; wrapMode: Text.WordWrap
            horizontalAlignment: Text.AlignHCenter
        }
    }
}
