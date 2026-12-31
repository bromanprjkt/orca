pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

Flickable {
    id: center
    required property var host
    readonly property var radios: host.connectivity.radios
    readonly property var report: radios.state
    readonly property bool compact: height < 500
    readonly property real unitWidth: (width - 36) / 4
    objectName: "controlCenter"
    contentWidth: width
    contentHeight: content.implicitHeight + 20
    clip: true
    boundsBehavior: Flickable.StopAtBounds
    ScrollBar.vertical: ScrollBar {}
    onMovingChanged: if (host.frameTiming) host.frameTiming.scrolling(center, moving)
    function refreshLevels(): void {
        host.deviceKeys?.refreshVolume()
        host.displayBrightness?.refresh()
    }
    Component.onCompleted: refreshLevels()
    Timer {
        interval: 2000
        repeat: true
        running: center.visible && center.host.foreground && center.host.panel === "controls"
        onTriggered: center.refreshLevels()
    }
    function showControl(control: Item): void {
        const top = control.mapToItem(content, 0, 0).y
        if (top < contentY) contentY = top
        else if (top + control.height > contentY + height) contentY = top + control.height - height
    }
    component RadioTile: Button {
        id: tile
        required property string radio
        required property string symbol
        required property string title
        required property string section
        property bool wide: false
        readonly property bool available: !!center.report[radio + "Available"]
        readonly property bool powered: available && !!center.report[radio + "On"]
        readonly property string detail: !available ? "Belum tersedia" : powered ? "Aktif" : "Mati"
        Layout.fillWidth: true
        Layout.preferredWidth: 1
        Layout.preferredHeight: (wide ? 72 : 108) + (center.host.largeText ? 14 : 0)
        padding: 0
        Accessible.name: title + ", " + detail + ". Buka pengaturan"
        onClicked: center.host.showNetwork(section)
        onActiveFocusChanged: if (activeFocus) center.showControl(this)
        Keys.onReturnPressed: click()
        background: GlassSurface {
            host: center.host
            radius: tile.wide ? 29 : 30
            pressed: tile.down
            highlighted: tile.visualFocus
            motionOffset: center.contentY
        }
        contentItem: Item {
            Button {
                id: power
                objectName: tile.radio + "QuickPower"
                width: 48
                height: 48
                x: 12
                y: tile.wide ? (parent.height - height) / 2 : 9
                enabled: tile.available && !center.radios.busy
                Accessible.name: (tile.powered ? "Matikan " : "Aktifkan ") + tile.title
                Accessible.description: center.report[tile.radio + "Status"] || tile.detail
                background: GlassSurface {
                    host: center.host
                    radius: 24
                    pressed: power.down
                    selected: tile.powered
                    highlighted: power.visualFocus
                    motionOffset: center.contentY
                }
                contentItem: UiSymbol {
                    name: tile.symbol
                    color: tile.powered ? "#102f45" : "white"
                    anchors.centerIn: parent
                    width: 26
                    height: 26
                }
                onClicked: center.radios.power(tile.radio, !tile.powered)
                Keys.onReturnPressed: click()
            }
            Column {
                x: tile.wide ? 73 : 17
                y: tile.wide ? (parent.height - height) / 2 : parent.height - height - 13
                width: parent.width - x - 11
                spacing: 2
                Label { text: tile.title; color: "white"; font.pixelSize: center.host.largeText ? 17 : 15; font.weight: Font.DemiBold }
                Label { text: tile.detail; color: "#d0d8db"; font.pixelSize: center.host.largeText ? 14 : 12; width: parent.width; wrapMode: Text.WordWrap }
            }
        }
    }
    component Action: Button {
        id: action
        required property string key
        required property string symbol
        property bool selected: false
        property bool wide: false
        property string note: ""
        objectName: key + "Toggle"
        Layout.fillWidth: true
        Layout.preferredWidth: 1
        Layout.preferredHeight: (wide ? 134 : 72) + (center.host.largeText ? 24 : 0)
        padding: 0
        Accessible.name: text + (note ? ", " + note : "")
        onActiveFocusChanged: if (activeFocus) center.showControl(this)
        Keys.onReturnPressed: click()
        onClicked: {
            if (key === "settings") center.host.launch("Pengaturan")
            else if (key === "lock") center.host.screenLock.lock()
            else center.host.toggle(key)
        }
        background: GlassSurface {
            host: center.host
            radius: action.wide ? 30 : 27
            pressed: action.down
            selected: action.selected
            highlighted: action.visualFocus
            motionOffset: center.contentY
        }
        contentItem: Item {
            id: actionBody
            readonly property color ink: action.selected ? "#1a292d" : "white"
            UiSymbol {
                x: action.wide ? 18 : 0
                y: action.wide ? 19 : (parent.height - height) / 2
                anchors.horizontalCenter: action.wide ? undefined : parent.horizontalCenter
                name: action.symbol
                color: parent.ink
                width: action.wide ? 31 : 26
                height: width
            }
            Column {
                visible: action.wide
                x: 18
                width: parent.width - 32
                y: parent.height - height - 18
                spacing: 4
                Label { text: action.text; color: actionBody.ink; width: parent.width; font.pixelSize: 18; font.weight: Font.DemiBold; wrapMode: Text.WordWrap }
                Label { text: action.note; color: actionBody.ink; font.pixelSize: 13; visible: !!text }
            }
        }
    }
    ColumnLayout {
        id: content
        width: center.width
        spacing: 12
        RowLayout {
            Layout.fillWidth: true
            spacing: 12
            RadioTile { objectName: "networkToggle"; radio: "wifi"; symbol: "wifi"; title: "Wi-Fi"; section: "wifi"; wide: true }
            RadioTile { objectName: "cellularToggle"; radio: "cell"; symbol: "cellular"; title: "Seluler"; section: "cell"; wide: true }
        }
        RowLayout {
            Layout.fillWidth: true
            Layout.alignment: Qt.AlignTop
            spacing: 12
            ColumnLayout {
                spacing: 12
                Layout.preferredWidth: center.unitWidth * 2 + 12
                Layout.fillHeight: true
                RadioTile { objectName: "bluetoothToggle"; radio: "bt"; symbol: "bluetooth"; title: "Bluetooth"; section: "bt"; wide: true }
                Action {
                    key: "quiet"; symbol: "focus"; text: "Jangan Ganggu"; wide: true
                    selected: center.host.quiet; note: selected ? "Aktif" : "Mati"
                    Accessible.checkable: true; Accessible.checked: selected
                    Layout.fillHeight: true
                }
            }
            VerticalControl {
                objectName: "brightnessControl"
                host: center.host
                title: "Kecerahan"
                symbol: "sun"
                percent: center.host.displayBrightness?.percent ?? -1
                writable: center.host.displayBrightness?.writable ?? false
                Layout.preferredWidth: center.unitWidth
                Layout.preferredHeight: 218 + (center.host.largeText ? 38 : 0)
                Layout.alignment: Qt.AlignTop
                onAdjusted: percent => center.host.displayBrightness?.setPercent(percent)
            }
            VerticalControl {
                objectName: "volumeControl"
                host: center.host
                title: "Volume"
                symbol: "speaker"
                percent: center.host.deviceKeys?.volumePercent ?? -1
                Layout.preferredWidth: center.unitWidth
                Layout.preferredHeight: 218 + (center.host.largeText ? 38 : 0)
                Layout.alignment: Qt.AlignTop
                onAdjusted: percent => center.host.deviceKeys?.setVolume(percent)
            }
        }
        Label {
            objectName: "brightnessMessage"
            Layout.fillWidth: true
            Layout.leftMargin: 8
            Layout.rightMargin: 8
            text: center.host.displayBrightness?.message || ""
            visible: !!text
            color: "#e0e7e8"
            font.pixelSize: center.host.largeText ? 15 : 13
            textFormat: Text.PlainText
            wrapMode: Text.WordWrap
        }
        Label {
            objectName: "volumeMessage"
            Layout.fillWidth: true
            Layout.leftMargin: 8
            Layout.rightMargin: 8
            text: center.host.deviceKeys?.volumeBusy ? "Memeriksa audio…" : center.host.deviceKeys?.volumeStatus || ""
            visible: !!text
            color: "#e0e7e8"
            font.pixelSize: center.host.largeText ? 15 : 13
            textFormat: Text.PlainText
            wrapMode: Text.WordWrap
        }
        RowLayout {
            Layout.fillWidth: true
            spacing: 12
            Action { key: "theme"; symbol: "contrast"; text: center.host.dark ? "Gunakan tema terang" : "Gunakan tema gelap" }
            Action { key: "lock"; symbol: "lock"; text: "Kunci layar"; visible: !!center.host.screenLock?.ready }
        }
        Button {
            id: settings
            objectName: "settingsToggle"
            Layout.fillWidth: true
            Layout.preferredHeight: 56
            text: "Buka Pengaturan"
            leftPadding: 18
            onClicked: { center.host.about = false; center.host.networkPage = false; center.host.pinPage = false; center.host.zonePage = false; center.host.launch("Pengaturan") }
            onActiveFocusChanged: if (activeFocus) center.showControl(this)
            Keys.onReturnPressed: click()
            background: GlassSurface { host: center.host; radius: 23; pressed: settings.down; highlighted: settings.visualFocus; motionOffset: center.contentY }
            contentItem: Row {
                spacing: 12
                UiSymbol { name: "gear"; width: 23; height: parent.height }
                Label { text: settings.text; color: "white"; font.pixelSize: 16; height: parent.height; verticalAlignment: Text.AlignVCenter }
            }
        }
        Label {
            Layout.fillWidth: true
            Layout.leftMargin: 8
            Layout.rightMargin: 8
            Layout.topMargin: 4
            text: center.radios.busy ? "Memproses perubahan radio…" : center.radios.message || "Ketuk ikon radio untuk mengaktifkan. Ketuk namanya untuk membuka rincian."
            textFormat: Text.PlainText
            color: "#e0e7e8"
            font.pixelSize: 13
            wrapMode: Text.WordWrap
        }
    }
}
