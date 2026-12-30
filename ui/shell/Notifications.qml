pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

ColumnLayout {
    id: inbox
    required property var host
    readonly property bool compact: height < 390
    readonly property color panel: host.opaque ? "#163454" : "#df183554"
    spacing: compact ? 6 : 13

    component SmallButton: Button {
        id: action
        implicitHeight: 46
        horizontalPadding: 13
        Keys.onReturnPressed: click()
        background: Rectangle {
            radius: 17
            color: action.down ? "#3a6385" : action.highlighted ? "#b1f1e6" : inbox.panel
            border.color: action.visualFocus ? "white" : "#37d2f5ff"
        }
        contentItem: Label {
            text: action.text
            color: action.highlighted && !action.down ? "#092741" : "#e2fbff"
            font.pixelSize: 14; font.weight: Font.DemiBold
            horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter
        }
    }
    RowLayout {
        Layout.fillWidth: true
        SmallButton {
            objectName: "inboxQuiet"
            text: "Jangan Ganggu"
            highlighted: inbox.host.quiet
            Accessible.checkable: true
            Accessible.checked: inbox.host.quiet
            Accessible.name: inbox.host.quiet ? "Matikan Jangan Ganggu" : "Aktifkan Jangan Ganggu"
            onClicked: inbox.host.toggle("quiet")
        }
        Item { Layout.fillWidth: true }
        SmallButton {
            objectName: "clearNotices"
            visible: list.count > 0
            text: "Hapus semua"
            onClicked: inbox.host.notices.clear()
        }
        SmallButton {
            visible: list.count === 0
            text: "Pengaturan"
            onClicked: inbox.host.launch("Pengaturan")
        }
    }
    Label {
        visible: inbox.host.quiet && !inbox.compact
        Layout.fillWidth: true
        color: "#dbf3ff"; font.pixelSize: 14; wrapMode: Text.WordWrap
        text: "Jangan Ganggu aktif. Notifikasi tetap masuk tanpa banner."
    }
    ListView {
        id: list
        onMovingChanged: if (inbox.host.frameTiming) inbox.host.frameTiming.scrolling(list, moving)
        objectName: "noticeList"
        Layout.fillHeight: true; Layout.fillWidth: true
        clip: true; spacing: 9
        model: inbox.host.notices
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: ScrollBar {}
        delegate: Rectangle {
            id: notice
            required property int index
            required property string origin
            required property string destination
            required property string summary
            required property double created
            width: list.width
            height: Math.max(85, copy.implicitHeight + 30)
            radius: 22
            color: open.down ? inbox.host.pressed : inbox.host.surface
            border.color: open.visualFocus ? inbox.host.accent : "transparent"
            border.width: 2
            Rectangle {
                x: 13; y: 16
                width: inbox.width < 300 ? 30 : 38; height: width
                id: logo
                property bool systemAlert: notice.destination === "Pusat Kontrol"
                color: systemAlert ? "#156a86" : "transparent"; radius: 11
                Image {
                    anchors.centerIn: parent
                    width: logo.systemAlert ? 23 : logo.width; height: width
                    source: inbox.host.icon(notice.destination)
                }
            }
            Column {
                id: copy
                x: logo.x + logo.width + 11
                y: 14
                width: notice.width - x - 54
                spacing: 5
                RowLayout {
                    width: parent.width
                    Label {
                        Layout.fillWidth: true; text: notice.origin; color: inbox.host.ink
                        font.pixelSize: 15; font.weight: Font.Bold; wrapMode: Text.WordWrap
                    }
                    Label {
                        color: inbox.host.muted; font.pixelSize: 12
                        text: Qt.formatTime(new Date(notice.created), inbox.host.twentyFour ? "HH:mm" : "h:mm AP")
                    }
                }
                Label {
                    text: notice.summary; textFormat: Text.PlainText; wrapMode: Text.Wrap
                    width: parent.width; color: inbox.host.ink; font.pixelSize: inbox.host.font.pixelSize - 1
                }
            }
            Button {
                id: open
                objectName: "notice-" + notice.index
                anchors.fill: parent; anchors.rightMargin: 52
                flat: true; background: null
                Accessible.name: notice.origin + ", " + notice.summary + ". Buka " + notice.destination
                onClicked: inbox.host.openNotice(notice.index)
                Keys.onReturnPressed: click()
                MouseArea {
                    id: swipe
                    anchors.fill: parent
                    property point start
                    property real dx: 0
                    onPressed: mouse => start = mapToItem(list, mouse.x, mouse.y)
                    onPositionChanged: mouse => {
                        const point = mapToItem(list, mouse.x, mouse.y)
                        dx = start.x - point.x > Math.abs(point.y - start.y) ? point.x - start.x : 0
                    }
                    onCanceled: dx = 0
                    onReleased: mouse => {
                        const end = mapToItem(list, mouse.x, mouse.y)
                        const distance = start.x - end.x
                        dx = 0
                        if (distance > notice.width * 0.35 && distance > Math.abs(end.y - start.y))
                            inbox.host.notices.remove(notice.index)
                        else if (Math.hypot(distance, end.y - start.y) < 9) open.click()
                    }
                }
            }
            transform: Translate { x: swipe.dx }
            Button {
                id: dismiss
                objectName: "removeNotice-" + notice.index
                anchors.right: parent.right; anchors.rightMargin: 4; y: 2
                height: 46; width: 46
                Accessible.name: "Hapus notifikasi " + notice.origin
                Keys.onReturnPressed: click()
                onClicked: inbox.host.notices.remove(notice.index)
                background: Rectangle { radius: 23; color: dismiss.down || dismiss.visualFocus ? inbox.host.pressed : "transparent" }
                contentItem: Label {
                    text: "×"; color: inbox.host.muted; font.pixelSize: 24
                    horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter
                }
            }
        }
        Column {
            objectName: "emptyNotifications"
            visible: !list.count
            width: parent.width
            y: Math.max(0, (parent.height - height) * 0.36)
            spacing: inbox.compact ? 9 : 15
            Rectangle {
                visible: !inbox.compact
                anchors.horizontalCenter: parent.horizontalCenter
                width: 76; height: width; radius: 38
                color: inbox.panel
                Image { anchors.centerIn: parent; width: 38; height: 38; sourceSize: Qt.size(38, 38); source: "art/bell.svg" }
            }
            Label {
                anchors.horizontalCenter: parent.horizontalCenter
                text: "Tidak ada notifikasi"; color: "white"; font.pixelSize: 21; font.weight: Font.Bold
            }
            Label {
                width: Math.min(parent.width, 272); anchors.horizontalCenter: parent.horizontalCenter
                text: "Kabar dari sistem dan aplikasi akan muncul di sini."
                color: "#f1f7ff"; font.pixelSize: 15; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.WordWrap
            }
            SmallButton {
                objectName: "tryNotice"
                anchors.horizontalCenter: parent.horizontalCenter
                text: "Kirim notifikasi uji"
                onClicked: inbox.host.tryNotice()
            }
        }
    }
}
