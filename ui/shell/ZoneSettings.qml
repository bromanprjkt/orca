pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic

Item {
    id: page
    required property var host
    TextField {
        id: filter
        objectName: "zoneSearch"
        width: parent.width; height: 48
        color: page.host.ink; placeholderTextColor: page.host.muted
        placeholderText: "Kota atau UTC+05:45"
        Accessible.name: "Cari zona waktu"
        maximumLength: 80
        onTextChanged: list.positionViewAtBeginning()
        onAccepted: keys.active = false
        Keys.onEscapePressed: event => { event.accepted = keys.active; keys.active = false }
        TapHandler { onTapped: { filter.forceActiveFocus(); keys.active = true } }
        background: GlassSurface { host: page.host; light: !page.host.dark; tintStrength: 0.72; radius: 14; border.color: filter.activeFocus ? page.host.accent : "transparent" }
    }
    ListView {
        id: list
        objectName: "zones"
        width: parent.width
        anchors.top: filter.bottom; anchors.topMargin: 10
        anchors.bottom: keys.top
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: ScrollBar {}
        model: (filter.text.trim() === "" ? [""] : []).concat(page.host.zones.search(filter.text))
        delegate: Button {
            id: zone
            required property string modelData
            readonly property bool chosen: page.host.timezone === modelData
            objectName: "zone-" + modelData
            width: list.width
            height: 60
            text: (modelData ? modelData.replace(/_/g, " ") : "Ikuti sistem")
            Accessible.name: text + (chosen ? ", dipilih" : "")
            onClicked: page.host.chooseZone(modelData)
            Keys.onReturnPressed: click()
            background: Rectangle {
                radius: 12
                color: zone.down || zone.chosen ? page.host.pressed : page.host.surface
                border.color: zone.visualFocus ? page.host.accent : "transparent"
                anchors.fill: parent; anchors.bottomMargin: 2
            }
            contentItem: Column {
                leftPadding: 7
                Label {
                    text: zone.text; width: zone.availableWidth - 12
                    font.pixelSize: page.host.font.pixelSize
                    elide: Text.ElideRight; color: page.host.ink
                }
                Label {
                    text: page.host.zones.format(page.host.now.getTime(), zone.modelData, "offset") + (zone.chosen ? "  ·  Dipilih" : "")
                    font.pixelSize: 13; color: zone.chosen ? page.host.accent : page.host.muted
                }
            }
        }
        Label {
            anchors.centerIn: parent
            visible: list.count === 0
            width: parent.width - 12; wrapMode: Text.WordWrap
            horizontalAlignment: Text.AlignHCenter
            text: "Zona tidak ditemukan. Coba nama kota atau selisih waktu dari UTC."
            color: page.host.muted
        }
    }
    KeyboardPanel {
        id: keys
        host: page.host
        field: filter
        width: page.width
        panelHeight: Math.min(244, Math.max(176, page.height - 58))
        anchors.bottom: parent.bottom
        active: false
        onDone: active = false
        onDismissed: active = false
    }
}
