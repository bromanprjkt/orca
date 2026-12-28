pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

FocusScope {
    id: sheet
    required property var host
    readonly property bool recent: host.shownPanel === "recent"
    readonly property bool compact: height < 535
    readonly property color glass: host.opaque ? "#183455" : "#b5143154"
    readonly property color rim: "#70c3e0ff"
    Rectangle {
        anchors.fill: parent
        color: sheet.host.opaque ? "#071831" : "#98031432"
        opacity: sheet.host.cover
        MouseArea { anchors.fill: parent; onClicked: sheet.host.closePanel() }
    }
    ColumnLayout {
        id: tray
        anchors.horizontalCenter: parent.horizontalCenter
        width: Math.min(460, parent.width - (sheet.compact ? 28 : 36))
        height: parent.height - (sheet.compact ? 86 : 98)
        spacing: sheet.compact ? 8 : 14
        y: (sheet.compact ? 48 : 56) + (sheet.recent ? 80 : -height) * (1 - sheet.host.cover)
           - sheet.host.lift * 0.6
        opacity: sheet.host.cover
        RowLayout {
            Layout.fillWidth: true
            Label {
                Layout.fillWidth: true
                text: sheet.recent ? "Aplikasi terbaru" : sheet.host.shownPanel === "controls" ? "Pusat Kontrol" : "Notifikasi"
                color: "white"
                font.weight: Font.DemiBold
                font.pixelSize: sheet.compact ? 23 : 29
                minimumPixelSize: 17
                fontSizeMode: Text.HorizontalFit
            }
            Button {
                id: dismiss
                objectName: "dismissPanel"
                focus: true
                Layout.preferredHeight: 46
                Layout.preferredWidth: 46
                Accessible.name: "Tutup panel"
                background: Rectangle {
                    radius: 23
                    color: dismiss.down ? "#406283" : sheet.glass
                    border.color: dismiss.visualFocus ? "white" : sheet.rim
                }
                contentItem: Label {
                    text: "×"
                    color: "white"
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                    font.pixelSize: 27
                }
                Keys.onReturnPressed: click()
                onClicked: sheet.host.closePanel()
            }
        }
        Loader {
            Layout.fillWidth: true
            Layout.fillHeight: true
            sourceComponent: sheet.recent ? recentPage : sheet.host.shownPanel === "controls" ? controls : notices
        }
    }
    Component { id: controls; ControlCenter { host: sheet.host } }
    Component { id: notices; Notifications { host: sheet.host } }
    Component {
        id: recentPage
        ColumnLayout {
            spacing: tray.spacing
            Label {
                visible: sheet.host.recents.length === 0
                text: "Belum ada aplikasi yang dibuka."
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                color: "#e1f5ff"
                font.pixelSize: 16
            }
            GridLayout {
                columns: 2
                Layout.fillWidth: true
                rowSpacing: tray.spacing
                columnSpacing: tray.spacing
                Repeater {
                    model: sheet.host.recents
                    Button {
                        id: card
                        required property string modelData
                        objectName: "recent-" + modelData
                        Layout.preferredHeight: Math.min(sheet.compact ? 88 : 193, (sheet.height - 240) / 2 + 16)
                        Layout.preferredWidth: (tray.width - tray.spacing) / 2
                        Accessible.name: modelData
                        background: Rectangle {
                            radius: sheet.compact ? 23 : 32
                            color: card.down ? "#1f5586" : sheet.glass
                            border.color: card.visualFocus ? "white" : sheet.rim
                            border.width: card.visualFocus ? 2 : 1
                        }
                        contentItem: Item {
                            Column {
                                anchors.centerIn: parent
                                spacing: sheet.compact ? 3 : 12
                                Image {
                                    anchors.horizontalCenter: parent.horizontalCenter
                                    width: sheet.compact ? 40 : 72
                                    height: width
                                    source: sheet.host.icon(card.modelData)
                                }
                                Label {
                                    anchors.horizontalCenter: parent.horizontalCenter
                                    text: card.modelData
                                    color: "white"
                                    font.pixelSize: sheet.compact ? 14 : 17
                                    font.weight: Font.Medium
                                }
                            }
                        }
                        Keys.onReturnPressed: click()
                        onClicked: sheet.host.launch(modelData)
                        MouseArea {
                            anchors.fill: parent
                            property point start
                            property real dy: 0
                            onPressed: mouse => start = mapToItem(sheet, mouse.x, mouse.y)
                            onPositionChanged: mouse => dy = Math.min(0, mapToItem(sheet, mouse.x, mouse.y).y - start.y)
                            onReleased: mouse => {
                                const end = mapToItem(sheet, mouse.x, mouse.y)
                                dy = 0
                                if (start.y - end.y > 60 && start.y - end.y > Math.abs(end.x - start.x))
                                    sheet.host.recents = sheet.host.recents.filter(name => name !== card.modelData)
                                else if (Math.hypot(end.x - start.x, end.y - start.y) < 9) card.click()
                            }
                            onCanceled: dy = 0
                            id: dismissGesture
                        }
                        transform: Translate { y: dismissGesture.dy }
                    }
                }
            }
            Label {
                Layout.fillWidth: true
                visible: sheet.host.recents.length > 0
                text: "Usap kartu ke atas untuk menyembunyikannya."
                wrapMode: Text.WordWrap
                color: "#eff9ff"
                font.pixelSize: sheet.compact ? 13 : 15
            }
            Item { Layout.fillHeight: true }
        }
    }
}
