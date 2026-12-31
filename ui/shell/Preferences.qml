pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic

Flickable {
    id: settings
    required property var host
    readonly property var radios: host.connectivity.radios.state
    readonly property string query: search.text.trim().toLowerCase()
    objectName: "preferences"
    contentWidth: width
    contentHeight: rows.implicitHeight + 24
    boundsBehavior: Flickable.StopAtBounds
    clip: true
    ScrollBar.vertical: ScrollBar {}
    onQueryChanged: contentY = 0
    onMovingChanged: if (host.frameTiming) host.frameTiming.scrolling(settings, moving)
    bottomMargin: keyboard.height
    KeyboardPanel {
        id: keyboard
        host: settings.host
        field: search
        parent: settings
        anchors.bottom: parent.bottom
        width: settings.width
        panelHeight: Math.min(244, Math.max(176, settings.height - 62))
        z: 2
        active: false
        onDone: active = false
        onDismissed: active = false
    }
    function reveal(item: Item): void {
        const top = item.mapToItem(rows, 0, 0).y
        if (top < contentY) contentY = top
        else if (top + item.height > contentY + height) contentY = top + item.height - height
    }
    component Heading: Label {
        width: rows.width - 24
        x: 12
        topPadding: 26
        bottomPadding: 8
        color: settings.host.muted
        font.pixelSize: 13
    }
    component Group: GlassSurface {
        id: group
        host: settings.host
        light: !settings.host.dark
        tintStrength: 0.72
        motionOffset: settings.contentY
        width: rows.width
        radius: 13
        implicitHeight: items.implicitHeight
        visible: items.children.some(option => option.matches)
        default property alias options: items.data
        property Column itemsColumn: Column { id: items; parent: group; width: group.width }
    }
    component Option: Button {
        id: option
        required property string key
        required property string symbol
        property color tint: "#1675d1"
        property string keywords: ""
        property bool available: true
        property bool selected: false
        property bool toggle: true
        property bool large: false
        property bool inlineDetail: !toggle && detail.length < 19
        property string detail: ""
        readonly property bool matches: available && (!settings.query || (text + " " + keywords).toLowerCase().includes(settings.query))
        objectName: key
        width: rows.width
        visible: matches
        implicitHeight: Math.max(large ? 88 : 53, labels.implicitHeight + (large ? 28 : 23))
        padding: 0
        Accessible.name: text + (detail ? ", " + detail : "")
        Accessible.checkable: toggle
        Accessible.checked: selected
        onClicked: if (toggle) settings.host.toggle(key)
        onActiveFocusChanged: if (activeFocus) settings.reveal(this)
        Keys.onReturnPressed: click()
        background: Rectangle {
            radius: 12
            color: option.down ? settings.host.pressed : "transparent"
            border.color: option.visualFocus ? settings.host.accent : "transparent"
            border.width: option.visualFocus ? 2 : 0
            Rectangle {
                visible: option.y > 0
                x: 56
                width: parent.width - x
                height: 1
                color: settings.host.separator
            }
        }
        contentItem: Item {
            Rectangle {
                id: tile
                x: 13
                anchors.verticalCenter: parent.verticalCenter
                width: option.large ? 50 : 29
                height: width
                radius: option.large ? 15 : 7
                color: option.large ? "#314b51" : settings.host.dark ? "#28282d" : Qt.darker(option.tint, 1.4)
                border.color: settings.host.dark && !option.large ? "#45454c" : "transparent"
                UiSymbol {
                    anchors.centerIn: parent
                    name: option.symbol
                    width: option.large ? 29 : 21
                    height: width
                    color: settings.host.dark && !option.large ? option.tint : "white"
                }
            }
            Column {
                id: labels
                spacing: 3
                x: option.large ? 77 : 56
                width: parent.width - x - (option.toggle ? 77 : option.inlineDetail ? Math.min(128, value.implicitWidth + 36) : 27)
                anchors.verticalCenter: parent.verticalCenter
                Label {
                    width: parent.width
                    text: option.text
                    color: settings.host.ink
                    font.pixelSize: settings.host.font.pixelSize + (option.large ? 5 : 0)
                    font.weight: option.large ? Font.DemiBold : Font.Normal
                    wrapMode: Text.WordWrap
                }
                Label {
                    visible: !!text && !option.inlineDetail
                    width: parent.width
                    text: option.detail
                    textFormat: Text.PlainText
                    color: settings.host.muted
                    font.pixelSize: settings.host.font.pixelSize - 3
                    wrapMode: Text.WordWrap
                }
            }
            ToggleIndicator {
                visible: option.toggle
                checked: option.selected
                reduced: settings.host.reduced
                anchors.right: parent.right
                anchors.rightMargin: 14
                anchors.verticalCenter: parent.verticalCenter
            }
            Label {
                id: value
                visible: !option.toggle && option.inlineDetail
                anchors.right: chevron.left
                anchors.rightMargin: 6
                anchors.verticalCenter: parent.verticalCenter
                width: Math.min(105, implicitWidth)
                text: option.detail
                textFormat: Text.PlainText
                font.pixelSize: settings.host.font.pixelSize - 1
                color: settings.host.muted
                horizontalAlignment: Text.AlignRight
                elide: Text.ElideRight
            }
            UiSymbol {
                id: chevron
                visible: !option.toggle
                name: "chevron-left"
                rotation: 180
                width: 12
                height: 18
                anchors.right: parent.right
                anchors.rightMargin: 11
                anchors.verticalCenter: parent.verticalCenter
                color: settings.host.muted
            }
        }
    }
    Column {
        id: rows
        width: settings.width
        Label {
            visible: !settings.query
            width: parent.width
            bottomPadding: 13
            text: "Pengaturan"
            font.pixelSize: settings.host.largeText ? 36 : 33
            font.weight: Font.Bold
            font.letterSpacing: -0.8
            color: settings.host.ink
        }
        TextField {
            id: search
            objectName: "settingsSearch"
            width: parent.width
            height: 44
            placeholderText: "Cari pengaturan"
            Accessible.name: placeholderText
            maximumLength: 64
            font.pixelSize: settings.host.font.pixelSize
            color: settings.host.ink
            placeholderTextColor: settings.host.muted
            leftPadding: 35
            rightPadding: 44
            onActiveFocusChanged: {
                if (activeFocus) settings.contentY = 0
                else keyboard.active = false
            }
            TapHandler {
                onTapped: {
                    search.forceActiveFocus()
                    keyboard.active = true
                    settings.contentY = Math.max(0, search.y + search.height + 8 - (settings.height - keyboard.panelHeight))
                }
            }
            onAccepted: keyboard.active = false
            Keys.onEscapePressed: event => { event.accepted = keyboard.active; keyboard.active = false }
            background: GlassSurface {
                host: settings.host
                light: !settings.host.dark
                tintStrength: 0.72
                radius: 10
                highlighted: search.activeFocus
                UiSymbol { x: 11; y: 12; width: 19; height: 19; name: "search"; color: settings.host.muted }
            }
            Button {
                objectName: "clearSearch"
                anchors.right: parent.right
                width: 44
                height: 44
                visible: !!search.text
                text: "×"
                font.pixelSize: 22
                palette.buttonText: settings.host.muted
                Accessible.name: "Kosongkan pencarian"
                onClicked: { search.clear(); search.forceActiveFocus() }
                Keys.onReturnPressed: click()
                flat: true
            }
        }
        Item { width: 1; height: 18; visible: deviceGroup.visible }
        Group {
            id: deviceGroup
            Option {
                key: "aboutPhone"; symbol: "fin"; text: "ORCA"; toggle: false; large: true; inlineDetail: false
                keywords: "tentang ponsel sistem versi orca perangkat hp kernel model board prosesor linux log boot"
                detail: settings.host.systemInfo.model || settings.host.systemInfo.kernel
                onClicked: settings.host.showAbout()
            }
        }
        Heading { text: "Koneksi"; visible: networkGroup.visible }
        Group {
            id: networkGroup
            Option {
                key: "networkSettings"; symbol: "wifi"; text: "Wi-Fi"; toggle: false; tint: "#4daaff"
                keywords: "jaringan wifi ethernet koneksi"
                detail: settings.radios.wifiAvailable ? settings.radios.wifiOn
                    ? settings.host.connectivity.wifi === "connected" ? "Terhubung" : "Aktif" : "Mati"
                    : settings.radios.wifiStatus || ({connected: "Terhubung", detected: "Terdeteksi", "soft-blocked": "Mati", "hard-blocked": "Diblokir", unknown: "Status belum terbaca"})[settings.host.connectivity.wifi] || "Tidak tersedia"
                onClicked: settings.host.showNetwork("wifi")
            }
            Option {
                key: "bluetoothSettings"; symbol: "bluetooth"; text: "Bluetooth"; toggle: false; tint: "#4daaff"
                keywords: "jaringan nirkabel koneksi perangkat"
                detail: settings.radios.btAvailable ? settings.radios.btOn ? "Aktif" : "Mati"
                    : settings.radios.btStatus || ({detected: "Terdeteksi", "soft-blocked": "Mati", "hard-blocked": "Diblokir", unknown: "Status belum terbaca"})[settings.host.connectivity.bluetooth] || "Tidak tersedia"
                onClicked: settings.host.showNetwork("bt")
            }
            Option {
                key: "cellularSettings"; symbol: "cellular"; text: "Seluler"; toggle: false; tint: "#58d883"
                keywords: "jaringan sim kartu data sinyal apn"
                detail: settings.host.connectivity.sim
                onClicked: settings.host.showNetwork("cell")
            }
        }
        Heading { text: "Keamanan"; visible: securityGroup.visible }
        Group {
            id: securityGroup
            Option {
                key: "pinSettingsLink"; symbol: "lock"; text: "PIN dan sidik jari"; toggle: false; tint: "#e98a73"
                available: !!settings.host.screenLock
                keywords: "kunci sesi fingerprint keamanan privasi"
                detail: settings.host.screenLock?.configured ? "Aktif" : "Atur PIN"
                onClicked: settings.host.showPin()
            }
        }
        Heading { text: "Tampilan dan waktu"; visible: displayGroup.visible }
        Group {
            id: displayGroup
            Option { key: "theme"; symbol: "contrast"; text: "Tema gelap"; selected: settings.host.dark; keywords: "layar terang tampilan"; tint: "#9ab4d3" }
            Option { key: "format"; symbol: "clock"; text: "Format 24 jam"; selected: settings.host.twentyFour; keywords: "tampilan waktu 12 jam"; tint: "#9ab4d3" }
            Option {
                key: "zoneSettings"; symbol: "clock"; text: "Zona waktu"; toggle: false; tint: "#9ab4d3"; inlineDetail: false
                keywords: "lokasi jam waktu utc gmt kota wib wita wit"
                detail: settings.host.zoneName
                onClicked: settings.host.zonePage = true
            }
            Option { key: "largeText"; symbol: "banner"; text: "Perbesar teks"; selected: settings.host.largeText; keywords: "aksesibilitas ukuran huruf"; tint: "#4daaff" }
        }
        Heading { text: "Aksesibilitas"; visible: effectsGroup.visible }
        Group {
            id: effectsGroup
            Option { key: "motion"; symbol: "motion"; text: "Kurangi gerakan"; selected: settings.host.motionSetting; keywords: "aksesibilitas animasi"; tint: "#4daaff" }
            Option { key: "opacity"; symbol: "layers"; text: "Kurangi transparansi"; selected: settings.host.opacitySetting; keywords: "aksesibilitas efek"; tint: "#4daaff" }
        }
        Heading { text: "Notifikasi"; visible: alertsGroup.visible }
        Group {
            id: alertsGroup
            Option { key: "quiet"; symbol: "focus"; text: "Jangan Ganggu"; selected: settings.host.quiet; keywords: "notifikasi fokus senyap"; tint: "#c2a7ed" }
            Option {
                key: "banners"; symbol: "bell"; text: "Tampilkan banner"; selected: settings.host.banners; keywords: "notifikasi spanduk"; tint: "#ff8c8c"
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
                key: "batteryDetails"; symbol: "sun"; text: "Baterai dan pengisian"; toggle: false; tint: "#58d883"; inlineDetail: false
                keywords: "daya baterai pengisian charging persentase voltase siklus"
                property bool expanded: false
                readonly property var cell: settings.host.battery
                detail: cell.busy && cell.percent < 0 ? "Membaca baterai…"
                        : (cell.percent >= 0 ? cell.percent + "% · " : "") + (cell.message || cell.status)
                        + (expanded ? "\nTegangan " + (cell.millivolts >= 0 ? cell.millivolts + " mV" : "belum terbaca")
                         + "\nSiklus " + (cell.cycles >= 0 ? String(cell.cycles) : "belum terbaca") : "")
                onClicked: { expanded = !expanded; cell.sample(); Qt.callLater(() => settings.reveal(batteryOption)) }
            }
            Option {
                key: "controlsLink"; symbol: "sliders"; text: "Pusat Kontrol"; toggle: false; tint: "#b3bbc3"
                keywords: "sistem akses cepat jaringan jangan ganggu"
                onClicked: settings.host.openPanel("controls")
            }
            Option {
                id: guide
                key: "gestureHelp"; symbol: "hand"; text: "Panduan gestur"; toggle: false; inlineDetail: false
                keywords: "sistem usap kontrol navigasi bantuan"
                property bool expanded: false
                detail: expanded ? "Tarik dari kiri atas untuk notifikasi atau kanan atas untuk Pusat Kontrol. Usap dari bawah untuk ke Beranda, lalu tahan untuk aplikasi terbaru. Usap bilah bawah ke samping untuk berganti aplikasi. Usap dari tepi kiri untuk kembali." : "Ketuk untuk melihat cara navigasi."
                onClicked: { expanded = !expanded; Qt.callLater(() => settings.reveal(guide)) }
            }
        }
        Label {
            width: parent.width
            topPadding: 36
            visible: !deviceGroup.visible && !networkGroup.visible && !securityGroup.visible && !displayGroup.visible && !effectsGroup.visible && !alertsGroup.visible && !guideGroup.visible
            objectName: "noSettings"
            text: "Pengaturan tidak ditemukan. Coba kata lain."
            font.pixelSize: settings.host.font.pixelSize
            color: settings.host.muted
            wrapMode: Text.WordWrap
            horizontalAlignment: Text.AlignHCenter
        }
    }
}
